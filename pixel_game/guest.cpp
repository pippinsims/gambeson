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
const unsigned long ANSWER_MS     = 2000;   // how long to wait for the game to answer
const uint16_t HOST_PORTS[2]      = {8080, 80};

static WiFiClient host;
static bool talking = false;                // connected, and the WebSocket handshake is done
static unsigned long retryAt = 0;
static uint8_t msg[4 + 1 + CELL_SIZE * 3];   // a message from the host, as it arrives
static int got = 0;

// Looks for the network until JOIN_WAIT_MS is up. True if it joined.
static bool joinNetwork()
{
    unsigned long start = millis();
    for (;;) {
        wl_status_t status = WiFi.status();
        if(status == WL_CONNECTED) return true;
        if(status == WL_NO_SSID_AVAIL || status == WL_CONNECT_FAILED || millis() - start > JOIN_WAIT_MS) return false;
        delay(100);
    }
}

bool guestSetup()
{
    WiFi.mode(WIFI_STA);
    WiFi.begin(HOTSPOT_NAME, HOTSPOT_PASSWORD);
    if(joinNetwork()) {
        Serial.printf("Joined \"%s\". The game runs on %s; this device is a screen and buttons for it.\n", HOTSPOT_NAME, WiFi.gatewayIP().toString().c_str());
        return true;
    }
    WiFi.disconnect(true);
    Serial.printf("No \"%s\" network here, so this device runs the game and makes it.\n", HOTSPOT_NAME);
    return false;
}

static void hangUp()
{
    host.stop();
    talking = false;
    got = 0;
    setBuzzer(0);
    retryAt = millis() + RETRY_MS;
}

// The game's answer to the handshake: everything up to the blank line. True if it came.
static bool readAnswer()
{
    unsigned long start = millis();
    int lineEnds = 0;
    while (millis() - start < ANSWER_MS && host.connected()) {
        int c = host.available() ? host.read() : -1;
        if(c < 0) delay(1);
        else lineEnds = c == '\n' ? lineEnds + 1 : c == '\r' ? lineEnds : 0;
        if(lineEnds == 2) return true;
    }
    return false;
}

// Asks for a WebSocket, the same way a browser's page does
static bool callPort(IPAddress gateway, uint16_t port)
{
    if(!host.connect(gateway, port)) return false;
    host.setNoDelay(true);
    host.print("GET /ws HTTP/1.1\r\nHost: gambeson\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
               "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\n\r\n");
    if(readAnswer()) return true;
    host.stop();
    return false;
}

// Connects to the game, on whichever of HOST_PORTS answers
static bool callHost()
{
    IPAddress gateway = WiFi.gatewayIP();
    for (uint16_t port : HOST_PORTS) if(callPort(gateway, port)) {
        Serial.printf("Playing on %s:%d\n", gateway.toString().c_str(), port);
        return true;
    }
    return false;
}

static void showHostScreen(const uint8_t* data)
{
    uint32_t pixels[CELL_SIZE];
    for (int i = 0; i < CELL_SIZE; i++) pixels[i] = (uint32_t)data[1 + i * 3] << 16 | (uint32_t)data[2 + i * 3] << 8 | data[3 + i * 3];
    showPixels(pixels);
}

static void gameIsFull()
{
    Serial.printf("The game is full.\n");
    hangUp();
}

// One message from the host: a screen ('F'), a sound ('S', the same values setBuzzer takes),
// or "the game is full" ('X')
static void onHostMessage(const uint8_t* data, int len)
{
    if(len >= 1 + CELL_SIZE * 3 && data[0] == 'F') showHostScreen(data);
    else if(len >= 3 && data[0] == 'S') setBuzzer((int16_t)(data[1] << 8 | data[2]));
    else if(len >= 1 && data[0] == 'X') gameIsFull();
}

// A frame's header: 2 bytes, or 4 when its length needs 2 more
static int headerLength() { return (msg[1] & 0x7F) == 126 ? 4 : 2; }
static int frameLength() { return (msg[1] & 0x7F) == 126 ? (msg[2] << 8 | msg[3]) : (msg[1] & 0x7F); }

// A whole frame has come in: closing (opcode 8), or a message (opcode 2)
static void onFrame()
{
    int opcode = msg[0] & 0x0F;
    got = 0;
    if(opcode == 8) hangUp();
    else if(opcode == 2) onHostMessage(msg + headerLength(), frameLength());
}

// The next byte of a WebSocket frame (the host's aren't masked). A frame longer than anything
// the game sends hangs up.
static void onHostByte(uint8_t c)
{
    msg[got++] = c;
    if(got < 2 || got < headerLength()) return;
    if((msg[1] & 0x7F) == 127 || headerLength() + frameLength() > (int)sizeof(msg)) hangUp();
    else if(got == headerLength() + frameLength()) onFrame();
}

static void readHost()
{
    int c;
    while (talking && host.available() && (c = host.read()) >= 0) onHostByte(c);
}

// A press or release: two bytes, button and up/down, as a browser sends them (masked with zeros)
static void sendButton(int button, bool down)
{
    if(!talking) return;
    const uint8_t frame[8] = {0x82, 0x80 | 2, 0, 0, 0, 0, (uint8_t)button, (uint8_t)down};
    host.write(frame, sizeof(frame));
}

static void lostGame()
{
    Serial.printf("Lost the game. Trying again...\n");
    hangUp();
}

static void callAgain()
{
    talking = callHost();
    if(!talking) retryAt = millis() + RETRY_MS;
}

void guestUpdate()
{
    readButtons(sendButton);
    if(talking){ if(!host.connected()) lostGame(); }
    else if((long)(millis() - retryAt) >= 0) callAgain();
    readHost();
}

#else
bool guestSetup() { return false; }
void guestUpdate() {}
#endif
