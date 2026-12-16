// Sound effects and songs: lists of {frequency in Hz, length in ms}.
// 0 = silence, NOISE = static. Only game.cpp includes this file.
#pragma once
#include "pixel_config.h"

struct Note { int freq; int ms; };

const Note SND_MOVE[]       = { {2000, 15} };
const Note SND_EDGE[]       = { {200, 60} };
const Note SND_A[]          = { {880, 90} };
const Note SND_SHOOT[]      = { {NOISE, 60} };
const Note SND_CHARGE[]     = { {400, 50} };
const Note SND_BLOCK[]      = { {1200, 25}, {700, 35} };
const Note SND_SHIELD[]     = { {NOISE, 200} };
const Note SND_DOOR[]       = { {660, 60}, {880, 60}, {1320, 120} };
const Note SND_PICKUP[]     = { {1320, 50}, {1760, 50}, {2640, 90} };
const Note SND_REFLECT[]    = { {1760, 30}, {2640, 50} };
const Note SND_SECRET[]     = { {1047, 70}, {1319, 70}, {1568, 70}, {2093, 160} };
const Note SND_GHOST[]      = { {NOISE, 80}, {1200, 60} };
const Note SND_TELEPORT[]   = { {2093, 40}, {1047, 60} };
const Note SND_HURT[]       = { {300, 40}, {200, 60} };
const Note SND_TICK[]       = { {1568, 60} };
const Note SND_SILVER_DIE[] = { {2637, 60}, {1976, 60}, {1319, 60}, {659, 220} };
const Note SND_DMG[]        = { {600, 6}, {420, 6}, {300, 7}, {210, 8}, {150, 10}, {110, 12}, {80, 15} };
const Note SND_DIE[]        = { {400, 80}, {300, 80}, {200, 80}, {100, 250} };
const Note SND_GATE[]       = { {1047, 50}, {1568, 50}, {2093, 50}, {3136, 140} };
const Note SND_SWITCH[]     = { {1568, 30}, {2093, 50} };

const Note SONG_MAIN[] = {
  {1047, 300}, {0, 100},
  {1047, 300}, {0, 100},
  {1047, 300},
  {NOISE, 300}, {0, 1400},
};
