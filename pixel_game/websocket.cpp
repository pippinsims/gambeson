// A tiny web server for the hotspot. It serves one page, and lets that page
// open a WebSocket at /ws for live screens and key presses.
// The WebSocket rules this follows are RFC 6455, kept to what the game needs.

#include "pixel_config.h"
#if USE_HOTSPOT                           // only needed for the hotspot

#include <strings.h>
#include "websocket.h"

struct Socket {
  bool open;
  WiFiClient client;
  uint8_t buf[64];                        // incoming bytes not handled yet
  int len;
};

static WiFiServer server(80);
static const char* page = "";
static WebEvents events;
static Socket sockets[MAX_SOCKETS];

static void handleNewClient(WiFiClient& client);
static bool getHeader(const char* request, const char* name, char* value, int size);
static void upgrade(WiFiClient& client, const char* key);
static void readSocket(int i);
static bool sendFrame(int i, uint8_t opcode, const uint8_t* data, int len);
static void sha1(const uint8_t* data, size_t len, uint8_t out[20]);
static void base64(const uint8_t* in, int len, char* out);

void webBegin(const char* webPage, WebEvents webEvents) {
  page = webPage;
  events = webEvents;
  server.begin();
}

void webUpdate() {
  WiFiClient client = server.accept();
  if (client) handleNewClient(client);
  for (int i = 0; i < MAX_SOCKETS; i++) {
    if (!sockets[i].open) continue;
    if (sockets[i].client.connected()) readSocket(i);
    else webClose(i);
  }
}

bool webSend(int socket, const uint8_t* data, int len) {
  if (socket < 0 || socket >= MAX_SOCKETS || !sockets[socket].open) return false;
  if (sendFrame(socket, 0x2, data, len)) return true;
  webClose(socket);
  return false;
}

void webClose(int socket) {
  Socket& s = sockets[socket];
  if (!s.open) return;
  s.open = false;
  s.client.stop();
  events.disconnected(socket);
}

// =====================================================================
// HTTP: the page, or an upgrade to a WebSocket
// =====================================================================
static void handleNewClient(WiFiClient& client) {
  char request[1024];
  int n = 0;
  unsigned long start = millis();
  while (client.connected() && millis() - start < 1000 && n < (int)sizeof(request) - 1) {
    if (!client.available()) {
      delay(1);
      continue;
    }
    request[n++] = client.read();
    if (n >= 4 && memcmp(request + n - 4, "\r\n\r\n", 4) == 0) break;   // end of the headers
  }
  request[n] = 0;

  char key[64];
  if (strncmp(request, "GET /ws", 7) == 0 && getHeader(request, "Sec-WebSocket-Key", key, sizeof(key))) {
    upgrade(client, key);
    return;
  }
  if (strncmp(request, "GET / ", 6) == 0) {
    int len = strlen(page);
    client.printf("HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nContent-Length: %d\r\n"
                  "Cache-Control: no-store\r\nConnection: close\r\n\r\n", len);
    client.write((const uint8_t*)page, len);
  } else {
    client.print("HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
  }
  client.stop();
}

// Copies a header's value (case doesn't matter in the name). Returns false if it's missing.
static bool getHeader(const char* request, const char* name, char* value, int size) {
  int nameLen = strlen(name);
  for (const char* line = request; line && *line; line = strstr(line, "\r\n")) {
    if (line[0] == '\r') line += 2;
    if (strncasecmp(line, name, nameLen) != 0 || line[nameLen] != ':') continue;
    const char* v = line + nameLen + 1;
    while (*v == ' ') v++;
    int n = 0;
    while (v[n] && v[n] != '\r' && n < size - 1) n++;
    memcpy(value, v, n);
    value[n] = 0;
    return true;
  }
  return false;
}

static void upgrade(WiFiClient& client, const char* key) {
  int free = -1;
  for (int i = 0; i < MAX_SOCKETS && free < 0; i++) {
    if (!sockets[i].open) free = i;
  }
  if (free < 0) {
    client.print("HTTP/1.1 503 Service Unavailable\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
    client.stop();
    return;
  }
  // The browser checks that we hashed its key with this fixed string
  char combined[128];
  snprintf(combined, sizeof(combined), "%s258EAFA5-E914-47DA-95CA-C5AB0DC85B11", key);
  uint8_t hash[20];
  sha1((const uint8_t*)combined, strlen(combined), hash);
  char accept[32];
  base64(hash, 20, accept);
  client.printf("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                "Sec-WebSocket-Accept: %s\r\n\r\n", accept);
  client.setNoDelay(true);                // send screens right away instead of batching them

  Socket& s = sockets[free];
  s.client = client;
  s.len = 0;
  s.open = true;
  events.connected(free);
}

// =====================================================================
// WebSocket frames
// =====================================================================
static void readSocket(int i) {
  Socket& s = sockets[i];
  while (s.client.available() && s.len < (int)sizeof(s.buf)) s.buf[s.len++] = s.client.read();

  while (s.open && s.len >= 2) {
    int opcode = s.buf[0] & 0x0F;
    bool masked = s.buf[1] & 0x80;        // browsers always mask what they send
    int size = s.buf[1] & 0x7F;
    int header = 2;
    if (size == 126) {
      if (s.len < 4) return;
      size = (s.buf[2] << 8) | s.buf[3];
      header = 4;
    }
    int total = header + 4 + size;
    if (!masked || size == 127 || total > (int)sizeof(s.buf)) {   // not something the game sends
      webClose(i);
      return;
    }
    if (s.len < total) return;            // wait for the rest

    uint8_t* mask = s.buf + header;
    uint8_t* data = mask + 4;
    for (int k = 0; k < size; k++) data[k] ^= mask[k % 4];
    if (opcode == 0x8) {                  // the browser is closing
      webClose(i);
      return;
    }
    if (opcode == 0x9) sendFrame(i, 0xA, data, size);                 // ping: answer with pong
    else if (opcode == 0x1 || opcode == 0x2) events.message(i, data, size);
    memmove(s.buf, s.buf + total, s.len - total);
    s.len -= total;
  }
}

static bool sendFrame(int i, uint8_t opcode, const uint8_t* data, int len) {
  uint8_t out[4 + 512];
  if (len > 512) return false;
  int h = 0;
  out[h++] = 0x80 | opcode;               // one complete message
  if (len < 126) {
    out[h++] = len;
  } else {
    out[h++] = 126;
    out[h++] = len >> 8;
    out[h++] = len & 0xFF;
  }
  memcpy(out + h, data, len);
  return sockets[i].client.write(out, h + len) == (size_t)(h + len);
}

// =====================================================================
// SHA-1 and Base64, only used for the WebSocket handshake
// =====================================================================
static uint32_t rotl(uint32_t v, int n) { return (v << n) | (v >> (32 - n)); }

static void sha1(const uint8_t* data, size_t len, uint8_t out[20]) {
  uint32_t h[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
  size_t padded = ((len + 8) / 64 + 1) * 64;
  for (size_t block = 0; block < padded; block += 64) {
    uint32_t w[80];
    for (int t = 0; t < 16; t++) {
      w[t] = 0;
      for (int k = 0; k < 4; k++) {
        size_t pos = block + t * 4 + k;
        uint8_t byte;
        if (pos < len) byte = data[pos];
        else if (pos == len) byte = 0x80;
        else if (pos >= padded - 8) byte = (uint8_t)(((uint64_t)len * 8) >> ((padded - 1 - pos) * 8));
        else byte = 0;
        w[t] = (w[t] << 8) | byte;
      }
    }
    for (int t = 16; t < 80; t++) w[t] = rotl(w[t - 3] ^ w[t - 8] ^ w[t - 14] ^ w[t - 16], 1);
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
    for (int t = 0; t < 80; t++) {
      uint32_t f, k;
      if (t < 20)      { f = (b & c) | (~b & d);           k = 0x5A827999; }
      else if (t < 40) { f = b ^ c ^ d;                    k = 0x6ED9EBA1; }
      else if (t < 60) { f = (b & c) | (b & d) | (c & d);  k = 0x8F1BBCDC; }
      else             { f = b ^ c ^ d;                    k = 0xCA62C1D6; }
      uint32_t temp = rotl(a, 5) + f + e + k + w[t];
      e = d; d = c; c = rotl(b, 30); b = a; a = temp;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
  }
  for (int i = 0; i < 20; i++) out[i] = h[i / 4] >> (24 - (i % 4) * 8);
}

static void base64(const uint8_t* in, int len, char* out) {
  const char* table = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  int o = 0;
  for (int i = 0; i < len; i += 3) {
    uint32_t v = in[i] << 16;
    if (i + 1 < len) v |= in[i + 1] << 8;
    if (i + 2 < len) v |= in[i + 2];
    out[o++] = table[(v >> 18) & 63];
    out[o++] = table[(v >> 12) & 63];
    out[o++] = (i + 1 < len) ? table[(v >> 6) & 63] : '=';
    out[o++] = (i + 2 < len) ? table[v & 63] : '=';
  }
  out[o] = 0;
}

#endif
