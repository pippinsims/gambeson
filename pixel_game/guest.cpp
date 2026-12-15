// The device as a guest of another machine's game (see guest.h).
//
// The machine that made the network is the one running the game, so this
// connects to the network's gateway: on port 8080 (a computer running
// PlayOnComputer), or else port 80 (another device). It speaks the same
// WebSocket messages a browser does (see hotspot.cpp).

#include "guest.h"
#include "pixel_config.h"
#include "pixel_hardware.h"

#if USE_HOTSPOT
#include <WiFi.h>

const unsigned long JOIN_WAIT_MS  = 8000;   // how long to look for the network when it turns on
const unsigned long RETRY_MS      = 2000;   // how often to try reaching the game if it isn't answering
const uint16_t HOST_PORTS[2]      = {8080, 80};

static WiFiClient host;
static bool talking = false;                // connected, and the WebSocket handshake is done
static unsigned long retryAt = 0;
static uint8_t msg[4 + 1 + CELL_SIZE * 3];   // a message from the host, as it arrives
static int got = 0;

bool guestSetup() {
  WiFi.mode(WIFI_STA);
  WiFi.begin(HOTSPOT_NAME, HOTSPOT_PASSWORD);
  unsigned long start = millis();
  for (;;) {
    wl_status_t status = WiFi.status();
    if (status == WL_CONNECTED) break;
    if (status == WL_NO_SSID_AVAIL || status == WL_CONNECT_FAILED || millis() - start > JOIN_WAIT_MS) {
      WiFi.disconnect(true);
      Serial.printf("No \"%s\" network here, so this device runs the game and makes it.\n", HOTSPOT_NAME);
      return false;
    }
    delay(100);
  }
  Serial.printf("Joined \"%s\". The game runs on %s; this device is a screen and buttons for it.\n",
                HOTSPOT_NAME, WiFi.gatewayIP().toString().c_str());
  return true;
}

static void hangUp() {
  host.stop();
  talking = false;
  got = 0;
  setBuzzer(0);
  retryAt = millis() + RETRY_MS;
}

// Connects to the game and asks for a WebSocket, the same way a browser's page does
static bool callHost() {
  IPAddress gateway = WiFi.gatewayIP();
  for (uint16_t port : HOST_PORTS) {
    if (!host.connect(gateway, port)) continue;
    host.setNoDelay(true);
    host.print("GET /ws HTTP/1.1\r\nHost: gambeson\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
               "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\n\r\n");
    unsigned long start = millis();       // its answer: everything up to the blank line
    int lineEnds = 0;
    while (millis() - start < 2000 && host.connected()) {
      int c = host.available() ? host.read() : -1;
      if (c < 0) {
        delay(1);
        continue;
      }
      lineEnds = (c == '\n') ? lineEnds + 1 : (c == '\r' ? lineEnds : 0);
      if (lineEnds == 2) {
        Serial.printf("Playing on %s:%d\n", gateway.toString().c_str(), port);
        return true;
      }
    }
    host.stop();
  }
  return false;
}

// One message from the host: a screen ('F'), a sound ('S'), or "the game is full" ('X')
static void onHostMessage(const uint8_t* data, int len) {
  if (len >= 1 + CELL_SIZE * 3 && data[0] == 'F') {
    uint32_t pixels[CELL_SIZE];
    for (int i = 0; i < CELL_SIZE; i++) {
      pixels[i] = (uint32_t)data[1 + i * 3] << 16 | (uint32_t)data[2 + i * 3] << 8 | data[3 + i * 3];
    }
    showPixels(pixels);
  } else if (len >= 3 && data[0] == 'S') {
    setBuzzer((int16_t)(data[1] << 8 | data[2]));   // the same values setBuzzer takes
  } else if (len >= 1 && data[0] == 'X') {
    Serial.printf("The game is full.\n");
    hangUp();
  }
}

// Reads WebSocket frames as they come (the host's aren't masked)
static void readHost() {
  while (talking && host.available()) {
    int c = host.read();
    if (c < 0) break;
    msg[got++] = c;
    if (got < 2) continue;
    int short_len = msg[1] & 0x7F, head = (short_len == 126) ? 4 : 2;
    if (short_len == 127) {               // far longer than anything the game sends
      hangUp();
      return;
    }
    if (got < head) continue;
    int len = (short_len == 126) ? (msg[2] << 8 | msg[3]) : short_len;
    if (head + len > (int)sizeof(msg)) {
      hangUp();
      return;
    }
    if (got < head + len) continue;
    int opcode = msg[0] & 0x0F;
    got = 0;
    if (opcode == 8) {                    // closing
      hangUp();
      return;
    }
    if (opcode == 2) onHostMessage(msg + head, len);
  }
}

// A press or release: two bytes, button and up/down, as a browser sends them
static void sendButton(int button, bool down) {
  if (!talking) return;
  const uint8_t frame[8] = {0x82, 0x80 | 2, 0, 0, 0, 0, (uint8_t)button, (uint8_t)down};   // masked with zeros
  host.write(frame, sizeof(frame));
}

void guestUpdate() {
  readButtons(sendButton);
  if (talking && !host.connected()) {
    Serial.printf("Lost the game. Trying again...\n");
    hangUp();
  }
  if (!talking && (long)(millis() - retryAt) >= 0) {
    talking = callHost();
    if (!talking) retryAt = millis() + RETRY_MS;
  }
  readHost();
}

#else
bool guestSetup() { return false; }
void guestUpdate() {}
#endif
