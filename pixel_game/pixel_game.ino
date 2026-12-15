// Gambeson: a 9x9 LED adventure that friends can join from their browsers.
//
// When it turns on, the device looks for the game's WiFi network (name and
// password are in pixel_config.h). If something else made it (a computer running
// PlayOnComputer, or another device), that machine runs the game, and this one
// joins it as a screen and buttons (see guest.cpp). Otherwise this device runs
// the game and makes the network: join it, open http://192.168.4.1, and play
// with W A S D to move, J for A, and K for B (or the buttons on a phone). The
// device's own buttons are one more player, who joins with their first press.
// The LED screen shows that player, or the first browser player if nobody is
// using the buttons.
//
// Files:
//   pixel_config.h      pins, hotspot, tuning numbers, colors
//   level.h             what each map character means, and every room
//   game.cpp            the game itself (power-ups are near the top)
//   sounds.h            sound effects
//   font.h              letters for text screens
//   pixel_hardware.cpp  LEDs, buttons, buzzer
//   hotspot.cpp         the WiFi hotspot, and browsers as players
//   guest.cpp           joining another machine's game instead
//   websocket.cpp       a tiny web server
//   web_page.h          the page browsers get
//
// Names like "network.h" or "config.h" are avoided on purpose: the ESP32
// libraries have files with those names, and on Windows they get mixed up.

#include "pixel_config.h"
#include "game.h"
#include "pixel_hardware.h"
#include "hotspot.h"
#include "guest.h"

int devicePlayer = -1;                    // the player using the device's own buttons
bool guest = false;                       // another machine runs the game: this one is a screen and buttons for it

void onDeviceButton(int button, bool down) {
  if (devicePlayer < 0) {                 // the first press joins
    if (down) devicePlayer = addPlayer();
    return;
  }
  playerButton(devicePlayer, button, down);
}

void setup() {
  Serial.begin(115200);
  hardwareSetup();
  guest = guestSetup();
  if (guest) return;
  gameSetup();
  hotspotSetup();
}

void loop() {
  if (guest) {
    guestUpdate();
    return;
  }
  readButtons(onDeviceButton);
  hotspotUpdate();
  bool newFrame = gameUpdate();

  int viewer = (devicePlayer >= 0) ? devicePlayer : firstPlayer();
  setBuzzer(viewSound(viewer));
  if (newFrame) {
    uint32_t pixels[CELL_SIZE];
    viewPixels(viewer, pixels);
    showPixels(pixels);
  }
  hotspotSend(newFrame);
}
