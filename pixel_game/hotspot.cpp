// The WiFi hotspot: each browser that opens the page becomes a player.
//
// Messages to a browser start with one letter:
//   'C' + 18 bytes         sent once at the start, so the page matches pixel_config.h:
//                          NOISE_RATE_US (2), GLINT_EVERY_MS (2), GLINT_STEP_MS (2), FIRE_RGB (r, g, b),
//                          and COLOR_EMERALD, COLOR_EMERALD_DARK, COLOR_GLINT (r, g, b each), so the
//                          page can tell fire and emerald apart (it brightens them its own way)
//   'F' + 81 x (r, g, b)   a new screen, row by row, top-left first
//   'S' + 2 bytes          the buzzer: 0 = off, -1 = static, otherwise a tone in Hz
//   'X'                    the game is full
// Messages from a browser are 2 bytes: a button number, then 1 = pressed or 0 = released.

#include "pixel_config.h"
#include "hotspot.h"

#if USE_HOTSPOT

#include <WiFi.h>
#include "game.h"
static_assert(MAX_CONNECTIONS <= 10, "The ESP32's hotspot lets at most 10 phones (or guests) join at once");
#include "websocket.h"
#include "web_page.h"

static int socketPlayer[MAX_SOCKETS];     // which player each browser controls (-1 = none)
static int sentSound[MAX_SOCKETS];        // the last sound each browser was told about
static uint8_t sentFrame[MAX_SOCKETS][1 + CELL_SIZE * 3];   // the last screen each browser got

// Every player slot is taken (see MAX_CONNECTIONS)
static void tellFull(int s)
{
    const uint8_t full = 'X';
    webSend(s, &full, 1);
    webClose(s);
}

#define RGB_BYTES(c) (uint8_t)((c) >> 16), (uint8_t)((c) >> 8), (uint8_t)(c)
static void sendSetup(int s)
{
    const uint8_t setup[19] = {
        'C', NOISE_RATE_US >> 8, NOISE_RATE_US & 0xFF,
        (uint8_t)(GLINT_EVERY_MS >> 8), (uint8_t)GLINT_EVERY_MS, (uint8_t)(GLINT_STEP_MS >> 8), (uint8_t)GLINT_STEP_MS,
        FIRE_RGB[0], FIRE_RGB[1], FIRE_RGB[2],
        RGB_BYTES(COLOR_EMERALD), RGB_BYTES(COLOR_EMERALD_DARK), RGB_BYTES(COLOR_GLINT),
    };
    webSend(s, setup, sizeof(setup));
}
#undef RGB_BYTES

// sentFrame starts out empty: nothing sent yet
static void onConnected(int s)
{
    socketPlayer[s] = addPlayer();
    if(socketPlayer[s] < 0) {
        tellFull(s);
        return;
    }
    sendSetup(s);
    sentSound[s] = 0;
    sentFrame[s][0] = 0;
}

static void onDisconnected(int s)
{
    removePlayer(socketPlayer[s]);
    socketPlayer[s] = -1;
}

static void onMessage(int s, const uint8_t* data, int len) { if(len == 2) playerButton(socketPlayer[s], data[0], data[1] != 0); }

// The simulator (PlayOnComputer) prints its own address
void hotspotSetup()
{
    for (int s = 0; s < MAX_SOCKETS; s++) socketPlayer[s] = -1;
    WiFi.softAP(HOTSPOT_NAME, HOTSPOT_PASSWORD, 1, 0, MAX_CONNECTIONS);
#ifndef GAMBESON_SIMULATOR
    Serial.printf("Join the WiFi \"%s\" (password \"%s\") and open http://%s\n",
                  HOTSPOT_NAME, HOTSPOT_PASSWORD, WiFi.softAPIP().toString().c_str());
#endif
    webBegin(WEB_PAGE, {onConnected, onDisconnected, onMessage});
}

void hotspotUpdate() { webUpdate(); }

// The sound, when it's changed. False if the browser couldn't be reached.
static bool sendSound(int s, int id)
{
    int sound = viewSound(id);
    if(sound == sentSound[s]) return true;
    const uint8_t msg[3] = {'S', (uint8_t)((uint16_t)sound >> 8), (uint8_t)((uint16_t)sound & 0xFF)};
    if(!webSend(s, msg, 3)) return false;
    sentSound[s] = sound;
    return true;
}

static void screenMessage(int id, uint8_t msg[1 + CELL_SIZE * 3])
{
    uint32_t pixels[CELL_SIZE];
    viewPixels(id, pixels);
    msg[0] = 'F';
    for (int i = 0; i < CELL_SIZE; i++) {
        msg[1 + i * 3] = pixels[i] >> 16;
        msg[2 + i * 3] = pixels[i] >> 8;
        msg[3 + i * 3] = pixels[i];
    }
}

// The screen, unless nothing changed
static void sendScreen(int s, int id)
{
    uint8_t msg[1 + CELL_SIZE * 3];
    screenMessage(id, msg);
    if(memcmp(msg, sentFrame[s], sizeof(msg)) == 0) return;
    if(webSend(s, msg, sizeof(msg))) memcpy(sentFrame[s], msg, sizeof(msg));
}

void hotspotSend(bool newFrame)
{
    for (int s = 0; s < MAX_SOCKETS; s++) if(socketPlayer[s] >= 0 && sendSound(s, socketPlayer[s]) && newFrame) sendScreen(s, socketPlayer[s]);
}

#else   // no hotspot: nothing to do

void hotspotSetup() {}
void hotspotUpdate() {}
void hotspotSend(bool) {}

#endif
