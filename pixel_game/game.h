// The game: one shared world, and up to MAX_PLAYERS people in it (browsers and the device's buttons alike).
// Nothing here touches hardware. The sketch feeds in button presses and shows
// each player what they see and hear.
#pragma once
#include "pixel_config.h"

void gameSetup();
bool gameUpdate();                          // call every loop(); true when a new frame is ready

int  addPlayer();                           // a new player id, or -1 if the game is full
void removePlayer(int id);
void playerButton(int id, int button, bool down);
int  firstPlayer();                         // lowest player id in use, or -1

// What a player sees and hears right now. id -1 = nobody (the idle title screen).
void viewPixels(int id, uint32_t pixels[CELL_SIZE]);   // row by row, top-left first
int  viewSound(int id);                     // 0 = silent, NOISE = static, otherwise a tone in Hz
