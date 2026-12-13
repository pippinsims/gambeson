// The map: what each character means, and every room.
// Only game.cpp includes this file.
#pragma once
#include "pixel_config.h"

// =====================================================================
// Map characters
// =====================================================================
const char T_EMPTY      = 'n';
const char T_WALL       = 'w';   // emerald wall
const char T_SECRET     = 's';   // looks like a wall, melee it to break it
const char T_LASER      = 'z';   // emerald wall that always shoots every open direction
const char T_LASER_WAIT = 'Z';   // same, but only when someone lines up with it
const char T_FIRE       = 'f';   // kills you
const char T_PLAYER     = 'u';   // where players start (only one in the level)
const char T_ENEMY      = 'e';
const char T_CHASER     = 'E';   // walks toward the closest player, hits when next to them
const char T_SILVER     = 'h';   // fires faster, sees ghosts, only its own reflected shot kills it
const char T_KEY        = 'd';
const char T_KEY_DOOR   = 'D';   // walk into it with a key to open it
const char T_POWERUP    = '9';   // a power-up: which one is set in POWER_UPS below
const char T_SWORD      = '8';   // sword upgrade: makes your swing reach more squares
// '9' and '8' are picked up by each player separately, and come back when you die.
const char T_MOVER_X    = 'x';   // moving wall, starts right, bounces off walls
const char T_MOVER_Y    = 'y';   // moving wall, starts up, bounces off walls
const char T_PHASER_X   = 'X';   // moving wall, starts right, passes through walls
const char T_PHASER_Y   = 'Y';   // moving wall, starts up, passes through walls
// Doors I J K L M are opened by buttons i j k l m in the same cell.

inline bool isDoor(char t)    { return t >= 'I' && t <= 'M'; }
inline bool isButton(char t)  { return t >= 'i' && t <= 'm'; }
inline bool isEnemy(char t)   { return t == T_ENEMY || t == T_CHASER || t == T_SILVER; }
inline bool hasHealth(char t) { return t == T_ENEMY || t == T_CHASER; }   // can be hurt by hits and shots
inline bool isPickup(char t)  { return t == T_POWERUP || t == T_SWORD; }
constexpr bool isMover(char t) { return t == T_MOVER_X || t == T_MOVER_Y || t == T_PHASER_X || t == T_PHASER_Y; }

// =====================================================================
// How each map character looks in the game. Gambeson Level Maker's color preview
// reads this table too, so changing a look here changes it in both.
//   LOOK_SOLID       always this color
//   LOOK_BLINK       this color, then off, switching every BLINK_MS
//   LOOK_FAST_BLINK  the same, every SWORD_BLINK_MS
//   LOOK_FIRE        flickering FIRE_RGB
//   LOOK_EMERALD     shimmering COLOR_EMERALD with the glint
// Anything not listed (like empty floor) is off.
// =====================================================================
enum Look { LOOK_SOLID, LOOK_BLINK, LOOK_FAST_BLINK, LOOK_FIRE, LOOK_EMERALD };
struct TileLook { char c; Look look; uint32_t color; };

const TileLook TILE_LOOKS[] = {
  {T_WALL,       LOOK_EMERALD,    0},
  {T_SECRET,     LOOK_EMERALD,    0},
  {T_LASER,      LOOK_EMERALD,    0},
  {T_LASER_WAIT, LOOK_EMERALD,    0},
  {T_MOVER_X,    LOOK_EMERALD,    0},
  {T_MOVER_Y,    LOOK_EMERALD,    0},
  {T_PHASER_X,   LOOK_EMERALD,    0},
  {T_PHASER_Y,   LOOK_EMERALD,    0},
  {T_FIRE,       LOOK_FIRE,       0},
  {T_PLAYER,     LOOK_SOLID,      PLAYER_COLORS[0]},   // where players join
  {T_ENEMY,      LOOK_SOLID,      COLOR_ENEMY},
  {T_CHASER,     LOOK_SOLID,      COLOR_ENEMY},
  {T_SILVER,     LOOK_SOLID,      COLOR_SILVER},
  {T_KEY,        LOOK_BLINK,      COLOR_KEY},
  {T_KEY_DOOR,   LOOK_SOLID,      COLOR_KEY},
  {T_POWERUP,    LOOK_BLINK,      COLOR_POWERUP},
  {T_SWORD,      LOOK_FAST_BLINK, COLOR_WHITE},
  {'I', LOOK_SOLID, COLOR_DOOR}, {'J', LOOK_SOLID, COLOR_DOOR}, {'K', LOOK_SOLID, COLOR_DOOR},
  {'L', LOOK_SOLID, COLOR_DOOR}, {'M', LOOK_SOLID, COLOR_DOOR},
  {'i', LOOK_BLINK, COLOR_DOOR}, {'j', LOOK_BLINK, COLOR_DOOR}, {'k', LOOK_BLINK, COLOR_DOOR},
  {'l', LOOK_BLINK, COLOR_DOOR}, {'m', LOOK_BLINK, COLOR_DOOR},
};

// Squares that stop players, ghosts, and projectiles
inline bool blocks(char t) {
  switch (t) {
    case T_WALL:
    case T_SECRET:
    case T_LASER:
    case T_LASER_WAIT:
    case T_ENEMY:
    case T_CHASER:
    case T_SILVER:
    case T_KEY_DOOR:
      return true;
    default:
      return isDoor(t);
  }
}

// =====================================================================
// Power-ups: every kind a '9' can give. Gambeson Level Maker reads this list, so a new
// kind added here (plus a case in collectPowerup() in game.cpp) shows up there.
// =====================================================================
enum PowerUp {
  POWER_BLAST,        // letting go of B fires a shot
  POWER_LUNGE,        // A while holding a direction steps, then swings
  POWER_AEGIS,        // B shields instantly
  POWER_LIGHTNING,    // hold B until your shield is up, let go to fire a steerable lightning shot
  POWER_RUN,          // hold a direction to run
  POWER_C,            // press A + B together to send out a ghost
  POWER_IMMACULACY,   // +1 max health, and heals you fully
};
struct PowerUpSpot { int cellX, cellY, x, y; PowerUp power; };

// =====================================================================
// Level: each cell is 9 rows of 9 characters, at grid position (x, y).
// A cell at x - 1 is to the left, y - 1 is above. Walking off an edge
// with no cell there is blocked. Players join in the cell with the 'u'.
// =====================================================================
struct Cell { int x, y; char map[CELL_SIZE + 1]; };

// LEVELMAKER START: Gambeson Level Maker's Export replaces everything between these two lines
constexpr Cell LEVEL[] = {
  {-1, -1,
    "wwwwwwwww"
    "wnnnnnnnw"
    "wnnnnnnnw"
    "wnnnnnnnw"
    "wnnn9nnnw"
    "wnnnnnnnw"
    "wnnnnnnnw"
    "wnnnnnnnw"
    "wwwwnwwww"},
  {0, -1,
    "wwwwwwwww"
    "wnnnnnnnw"
    "wnEnnnEnw"
    "wnnnnnnnw"
    "wnnn9nnnw"
    "wnnnnnnnw"
    "wnnwnwnnw"
    "wnnnnnnnw"
    "wwwwnwwww"},
  {-1, 0,
    "wwwwDwwww"
    "wnnnnnenw"
    "wnnnnnnnw"
    "wnnwnwnnw"
    "wnnnnnnnn"
    "wnnwnwnnw"
    "wnnnnnnnw"
    "wnhnnnnnw"
    "wwwwwwwww"},
  {0, 0,
    "wwwwnwwww"
    "wdwnnnnnw"
    "wsnnnnniw"
    "wnnwwwnnw"
    "Innnunnnn"
    "wnnwwwnnw"
    "wnennnnnw"
    "wnnnnn8nw"
    "wwwwnwwww"},
  {1, 0,
    "wwwwwwwww"
    "wnnnnnn8w"
    "wnfffffnw"
    "wnnnnnnnw"
    "nnnnxnnnn"
    "wnnnnnnnw"
    "wnfffffnw"
    "wnnn9nnnw"
    "wwwwnwwww"},
  {2, 0,
    "wwwwwwwww"
    "wnnnnnnnw"
    "wnwwwwwnw"
    "wnwn9nwnw"
    "nnwnnnwnw"
    "wnwwnwwnw"
    "wnnnnnnnw"
    "wnnnEnnnw"
    "wwwwwwwww"},
  {0, 1,
    "wwwwnwwww"
    "wnnnnnnnw"
    "wnnnnnnnw"
    "znnnnnnnw"
    "wnnnnnnnw"
    "wnnnnnnnZ"
    "wnnnnnnnw"
    "wnnn9nnnw"
    "wwwwnwwww"},
  {1, 1,
    "wwwwnwwww"
    "wnnnnnnnw"
    "wnnnnnnnw"
    "wnnnnnnnw"
    "wnhnnnnnw"
    "wnnnnnnnw"
    "wnnnnnnnw"
    "wnnnnnn9w"
    "wwwwwwwww"},
  {0, 2,
    "wwwwnwwww"
    "wnnnnnnnw"
    "wnYnnnynw"
    "wnnnnnnnw"
    "wnnwwwnnw"
    "wnnnnnnnw"
    "wnnnnnnnw"
    "wnnn9nnnw"
    "wwwwwwwww"},
};

// Which power-up each '9' gives: {cell x, cell y, square x, square y, power-up}
const PowerUpSpot POWER_UPS[] = {
  {-1, -1, 4, 4, POWER_AEGIS},
  {0, -1, 4, 4, POWER_BLAST},
  {0, 1, 4, 7, POWER_RUN},
  {0, 2, 4, 7, POWER_IMMACULACY},
  {1, 0, 4, 7, POWER_LIGHTNING},
  {1, 1, 7, 7, POWER_C},
  {2, 0, 4, 3, POWER_LUNGE},
};
// LEVELMAKER END
const int NUM_CELLS = sizeof(LEVEL) / sizeof(LEVEL[0]);

// How many moving walls the level has, counted when the sketch is built, so
// there's always room for every one of them
constexpr int countMovers() {
  int n = 0;
  for (const Cell& cell : LEVEL) {
    for (char t : cell.map) {
      if (isMover(t)) n++;
    }
  }
  return n;
}
const int NUM_MOVERS = countMovers();
