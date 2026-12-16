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
static void readSocket(int i);
static bool sendFrame(int i, uint8_t opcode, const uint8_t* data, int len);
static void sha1(const uint8_t* data, size_t len, uint8_t out[20]);
static void base64(const uint8_t* in, int len, char* out);

void webBegin(const char* webPage, WebEvents webEvents)
{
    page = webPage;
    events = webEvents;
    server.begin();
}

static void updateSocket(int i)
{
    if(sockets[i].client.connected()) readSocket(i);
    else webClose(i);
}

void webUpdate()
{
    WiFiClient client = server.accept();
    if(client) handleNewClient(client);
    for (int i = 0; i < MAX_SOCKETS; i++) if(sockets[i].open) updateSocket(i);
}

bool webSend(int socket, const uint8_t* data, int len)
{
    if(socket < 0 || socket >= MAX_SOCKETS || !sockets[socket].open) return false;
    if(sendFrame(socket, 0x2, data, len)) return true;
    webClose(socket);
    return false;
}

void webClose(int socket)
{
    Socket& s = sockets[socket];
    if(!s.open) return;
    s.open = false;
    s.client.stop();
    events.disconnected(socket);
}

// =====================================================================
// HTTP: the page, or an upgrade to a WebSocket
// =====================================================================
// The request's headers, up to the blank line after them (for at most a second)
static void readRequest(WiFiClient& client, char* request, int size)
{
    int n = 0;
    unsigned long start = millis();
    while (client.connected() && millis() - start < 1000 && n < size - 1) {
        if(!client.available()) delay(1);
        else request[n++] = client.read();
        if(n >= 4 && memcmp(request + n - 4, "\r\n\r\n", 4) == 0) break;
    }
    request[n] = 0;
}

// Copies a header's value (case doesn't matter in the name). Returns false if it's missing.
static bool getHeader(const char* request, const char* name, char* value, int size)
{
    int nameLen = strlen(name);
    for (const char* line = request; line && *line; line = strstr(line, "\r\n")) {
        if(line[0] == '\r') line += 2;
        if(strncasecmp(line, name, nameLen) != 0 || line[nameLen] != ':') continue;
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

static void sendPage(WiFiClient& client)
{
    int len = strlen(page);
    client.printf("HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nContent-Length: %d\r\n"
                  "Cache-Control: no-store\r\nConnection: close\r\n\r\n", len);
    client.write((const uint8_t*)page, len);
}

static int freeSocket()
{
    for (int i = 0; i < MAX_SOCKETS; i++) if(!sockets[i].open) return i;
    return -1;
}

// The browser checks that we hashed its key with this fixed string
static void acceptKey(const char* key, char accept[32])
{
    char combined[128];
    uint8_t hash[20];
    snprintf(combined, sizeof(combined), "%s258EAFA5-E914-47DA-95CA-C5AB0DC85B11", key);
    sha1((const uint8_t*)combined, strlen(combined), hash);
    base64(hash, 20, accept);
}

// Screens are sent right away instead of being batched (setNoDelay)
static void upgrade(WiFiClient& client, const char* key)
{
    int free = freeSocket();
    char accept[32];
    if(free < 0) {
        client.print("HTTP/1.1 503 Service Unavailable\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
        client.stop();
        return;
    }
    acceptKey(key, accept);
    client.printf("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                  "Sec-WebSocket-Accept: %s\r\n\r\n", accept);
    client.setNoDelay(true);
    sockets[free] = {true, client, {}, 0};
    events.connected(free);
}

static void handleNewClient(WiFiClient& client)
{
    char request[1024], key[64];
    readRequest(client, request, sizeof(request));
    if(strncmp(request, "GET /ws", 7) == 0 && getHeader(request, "Sec-WebSocket-Key", key, sizeof(key))) {
        upgrade(client, key);
        return;
    }
    if(strncmp(request, "GET / ", 6) == 0) sendPage(client);
    else client.print("HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
    client.stop();
}

// =====================================================================
// WebSocket frames
// =====================================================================
// A frame's size, and where its mask starts (its header's length). -1 if the whole header
// isn't in yet.
static int frameSize(const Socket& s, int& header)
{
    header = (s.buf[1] & 0x7F) == 126 ? 4 : 2;
    if(s.len < header) return -1;
    return header == 4 ? (s.buf[2] << 8) | s.buf[3] : s.buf[1] & 0x7F;
}

// What a frame says: closing, a ping (answered with a pong), or a message for the game
static void onFrame(int i, int opcode, uint8_t* data, int size)
{
    if(opcode == 0x8) webClose(i);
    else if(opcode == 0x9) sendFrame(i, 0xA, data, size);
    else if(opcode == 0x1 || opcode == 0x2) events.message(i, data, size);
}

// Handles the frame at the start of the buffer, if it's all in. Browsers always mask what
// they send; anything else (unmasked, or longer than the game sends) closes the socket.
// False if there's nothing more to do for now.
static bool takeFrame(int i)
{
    Socket& s = sockets[i];
    int header, size = frameSize(s, header), total = header + 4 + size;
    if(size < 0) return false;
    if(!(s.buf[1] & 0x80) || (s.buf[1] & 0x7F) == 127 || total > (int)sizeof(s.buf)) webClose(i);
    if(!s.open || s.len < total) return false;
    for (int k = 0; k < size; k++) s.buf[header + 4 + k] ^= s.buf[header + k % 4];
    onFrame(i, s.buf[0] & 0x0F, s.buf + header + 4, size);
    memmove(s.buf, s.buf + total, s.len - total);
    s.len -= total;
    return true;
}

static void readSocket(int i)
{
    Socket& s = sockets[i];
    while (s.client.available() && s.len < (int)sizeof(s.buf)) s.buf[s.len++] = s.client.read();
    while (s.open && s.len >= 2 && takeFrame(i)) {}
}

static bool sendFrame(int i, uint8_t opcode, const uint8_t* data, int len)
{
    uint8_t out[4 + 512];
    int h = 0;
    if(len > 512) return false;
    out[h++] = 0x80 | opcode;
    if(len >= 126) out[h++] = 126;
    if(len >= 126) out[h++] = len >> 8;
    out[h++] = len >= 126 ? len & 0xFF : len;
    memcpy(out + h, data, len);
    return sockets[i].client.write(out, h + len) == (size_t)(h + len);
}

// =====================================================================
// SHA-1 and Base64, only used for the WebSocket handshake
// =====================================================================
static uint32_t rotl(uint32_t v, int n) { return (v << n) | (v >> (32 - n)); }

// Byte 'pos' of the message as SHA-1 pads it: the message, a 1 bit, zeros, and its length in bits
static uint8_t paddedByte(const uint8_t* data, size_t len, size_t padded, size_t pos)
{
    if(pos < len) return data[pos];
    if(pos == len) return 0x80;
    if(pos >= padded - 8) return (uint8_t)(((uint64_t)len * 8) >> ((padded - 1 - pos) * 8));
    return 0;
}

static void sha1Schedule(const uint8_t* data, size_t len, size_t padded, size_t block, uint32_t w[80])
{
    for (int t = 0; t < 16; t++) w[t] = 0;
    for (int t = 0; t < 16; t++) for (int k = 0; k < 4; k++) w[t] = (w[t] << 8) | paddedByte(data, len, padded, block + t * 4 + k);
    for (int t = 16; t < 80; t++) w[t] = rotl(w[t - 3] ^ w[t - 8] ^ w[t - 14] ^ w[t - 16], 1);
}

// Round t's mixing function, plus its constant
static uint32_t sha1Mix(int t, uint32_t b, uint32_t c, uint32_t d)
{
    if(t < 20) return ((b & c) | (~b & d)) + 0x5A827999;
    if(t < 40) return (b ^ c ^ d) + 0x6ED9EBA1;
    if(t < 60) return ((b & c) | (b & d) | (c & d)) + 0x8F1BBCDC;
    return (b ^ c ^ d) + 0xCA62C1D6;
}

static void sha1Block(uint32_t h[5], const uint32_t w[80])
{
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
    for (int t = 0; t < 80; t++) {
        uint32_t temp = rotl(a, 5) + sha1Mix(t, b, c, d) + e + w[t];
        e = d; d = c; c = rotl(b, 30); b = a; a = temp;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
}

static void sha1(const uint8_t* data, size_t len, uint8_t out[20])
{
    uint32_t h[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0}, w[80];
    size_t padded = ((len + 8) / 64 + 1) * 64;
    for (size_t block = 0; block < padded; block += 64) {
        sha1Schedule(data, len, padded, block, w);
        sha1Block(h, w);
    }
    for (int i = 0; i < 20; i++) out[i] = h[i / 4] >> (24 - (i % 4) * 8);
}

// Three bytes (or fewer, at the end) as four letters, '=' for the missing ones
static void base64Group(const uint8_t* in, int left, char* out)
{
    const char* table = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    uint32_t v = in[0] << 16 | (left > 1 ? in[1] << 8 : 0) | (left > 2 ? in[2] : 0);
    out[0] = table[(v >> 18) & 63];
    out[1] = table[(v >> 12) & 63];
    out[2] = left > 1 ? table[(v >> 6) & 63] : '=';
    out[3] = left > 2 ? table[v & 63] : '=';
}

static void base64(const uint8_t* in, int len, char* out)
{
    int o = 0;
    for (int i = 0; i < len; i += 3, o += 4) base64Group(in + i, len - i, out + o);
    out[o] = 0;
}

#endif
