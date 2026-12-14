// The WiFi hotspot: each browser that opens the page becomes a player.
//
// Messages to a browser start with one letter:
//   'C' + 12 bytes         sent once at the start, so the page matches pixel_config.h:
//                          NOISE_RATE_US (2), COLOR_EMERALD (r, g, b), COLOR_GLINT (r, g, b),
//                          GLINT_EVERY_MS (2), GLINT_STEP_MS (2)
//   'F' + 81 x (r, g, b)   a new screen, row by row, top-left first
//   'S' + 2 bytes          the buzzer: 0 = off, -1 = static, otherwise a tone in Hz
//   'X'                    the game is full
// Messages from a browser are 2 bytes: a button number, then 1 = pressed or 0 = released.

#include "pixel_config.h"
#include "hotspot.h"

#if USE_HOTSPOT

#include <WiFi.h>
#include "game.h"
#include "websocket.h"
#include "web_page.h"

static int socketPlayer[MAX_SOCKETS];     // which player each browser controls (-1 = none)
static int sentSound[MAX_SOCKETS];        // the last sound each browser was told about
static uint8_t sentFrame[MAX_SOCKETS][1 + CELL_SIZE * 3];   // the last screen each browser got

static void onConnected(int s) {
  socketPlayer[s] = addPlayer();
  if (socketPlayer[s] < 0) {
    const uint8_t full = 'X';
    webSend(s, &full, 1);
    webClose(s);
    return;
  }
  const uint8_t setup[13] = {
    'C', NOISE_RATE_US >> 8, NOISE_RATE_US & 0xFF,
    (uint8_t)(COLOR_EMERALD >> 16), (uint8_t)(COLOR_EMERALD >> 8), (uint8_t)COLOR_EMERALD,
    (uint8_t)(COLOR_GLINT >> 16), (uint8_t)(COLOR_GLINT >> 8), (uint8_t)COLOR_GLINT,
    (uint8_t)(GLINT_EVERY_MS >> 8), (uint8_t)GLINT_EVERY_MS, (uint8_t)(GLINT_STEP_MS >> 8), (uint8_t)GLINT_STEP_MS,
  };
  webSend(s, setup, sizeof(setup));
  sentSound[s] = 0;
  sentFrame[s][0] = 0;                    // nothing sent yet
}

static void onDisconnected(int s) {
  removePlayer(socketPlayer[s]);
  socketPlayer[s] = -1;
}

static void onMessage(int s, const uint8_t* data, int len) {
  if (len == 2) playerButton(socketPlayer[s], data[0], data[1] != 0);
}

void hotspotSetup() {
  for (int s = 0; s < MAX_SOCKETS; s++) socketPlayer[s] = -1;
  WiFi.softAP(HOTSPOT_NAME, HOTSPOT_PASSWORD, 1, 0, MAX_BROWSERS);
#ifndef GAMBESON_SIMULATOR                 // the simulator (PlayOnComputer) prints its own address
  Serial.printf("Join the WiFi \"%s\" (password \"%s\") and open http://%s\n",
                HOTSPOT_NAME, HOTSPOT_PASSWORD, WiFi.softAPIP().toString().c_str());
#endif
  webBegin(WEB_PAGE, {onConnected, onDisconnected, onMessage});
}

void hotspotUpdate() {
  webUpdate();
}

void hotspotSend(bool newFrame) {
  for (int s = 0; s < MAX_SOCKETS; s++) {
    int id = socketPlayer[s];
    if (id < 0) continue;

    int sound = viewSound(id);
    if (sound != sentSound[s]) {
      uint16_t v = (uint16_t)sound;
      const uint8_t msg[3] = {'S', (uint8_t)(v >> 8), (uint8_t)(v & 0xFF)};
      if (!webSend(s, msg, 3)) continue;
      sentSound[s] = sound;
    }

    if (!newFrame) continue;
    uint32_t pixels[CELL_SIZE];
    viewPixels(id, pixels);
    uint8_t msg[1 + CELL_SIZE * 3];
    msg[0] = 'F';
    for (int i = 0; i < CELL_SIZE; i++) {
      msg[1 + i * 3] = pixels[i] >> 16;
      msg[2 + i * 3] = pixels[i] >> 8;
      msg[3 + i * 3] = pixels[i];
    }
    if (memcmp(msg, sentFrame[s], sizeof(msg)) == 0) continue;   // nothing changed
    if (webSend(s, msg, sizeof(msg))) memcpy(sentFrame[s], msg, sizeof(msg));
  }
}

#else   // no hotspot: nothing to do

void hotspotSetup() {}
void hotspotUpdate() {}
void hotspotSend(bool) {}

#endif
