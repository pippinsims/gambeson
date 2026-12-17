// Sound effects: lists of {frequency in Hz, length in ms}.
// 0 = silence, NOISE = static. The game's parts get these through world.h, and play them
// with play() and playIn() (see screens.cpp). ("inline" keeps one copy of each, however
// many files use it.)
#pragma once
#include "pixel_config.h"

struct Note { int freq; int ms; };

inline constexpr Note SND_MOVE[]       = { {2000, 15} };
inline constexpr Note SND_EDGE[]       = { {200, 60} };
inline constexpr Note SND_A[]          = { {880, 90} };
inline constexpr Note SND_SHOOT[]      = { {NOISE, 60} };
inline constexpr Note SND_CHARGE[]     = { {400, 50} };
inline constexpr Note SND_BLOCK[]      = { {1200, 25}, {700, 35} };
inline constexpr Note SND_SHIELD[]     = { {NOISE, 200} };
inline constexpr Note SND_DOOR[]       = { {660, 60}, {880, 60}, {1320, 120} };
inline constexpr Note SND_PICKUP[]     = { {1320, 50}, {1760, 50}, {2640, 90} };
inline constexpr Note SND_REFLECT[]    = { {1760, 30}, {2640, 50} };
inline constexpr Note SND_SECRET[]     = { {1047, 70}, {1319, 70}, {1568, 70}, {2093, 160} };
inline constexpr Note SND_GHOST[]      = { {NOISE, 80}, {1200, 60} };
inline constexpr Note SND_TELEPORT[]   = { {2093, 40}, {1047, 60} };
inline constexpr Note SND_HURT[]       = { {300, 40}, {200, 60} };
inline constexpr Note SND_TICK[]       = { {1568, 60} };
inline constexpr Note SND_SILVER_DIE[] = { {2637, 60}, {1976, 60}, {1319, 60}, {659, 220} };
inline constexpr Note SND_DMG[]        = { {600, 6}, {420, 6}, {300, 7}, {210, 8}, {150, 10}, {110, 12}, {80, 15} };
inline constexpr Note SND_DIE[]        = { {400, 80}, {300, 80}, {200, 80}, {100, 250} };
inline constexpr Note SND_GATE[]       = { {1047, 50}, {1568, 50}, {2093, 50}, {3136, 140} };
inline constexpr Note SND_SWITCH[]     = { {1568, 30}, {2093, 50} };
inline constexpr Note SND_LASER[]      = { {3000, 20}, {NOISE, 50} };
inline constexpr Note SND_BOSS_DIE[]   = { {1568, 80}, {1047, 80}, {523, 80}, {262, 120}, {NOISE, 300} };
