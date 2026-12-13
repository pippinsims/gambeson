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
inline bool isMover(char t)   { return t == T_MOVER_X || t == T_MOVER_Y || t == T_PHASER_X || t == T_PHASER_Y; }

// Squares that stop players, ghosts, and projectiles.
// (Colors for every character are in tileColor() in game.cpp.)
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
// Power-ups: every kind a '9' can give. LevelMaker reads this list, so a new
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

// LEVELMAKER START: LevelMaker's Export replaces everything between these two lines
const Cell LEVEL[] = {
  {-1, -2,
    "wwwwwnnnn"
    "nnnnwwnnn"
    "nnnnnwfnn"
    "nnnnnnwZn"
    "nnndnnwnw"
    "nnnnnnnnw"
    "nnEnnnnnn"
    "nnnnnnnww"
    "nnnnnnnnw"},
  {0, -2,
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnn9ndnn"
    "fnnnnnnnn"
    "swnnnnnnn"
    "nwfnnnnnn"
    "nnwwnnnnn"},
  {-1, -1,
    "nnnnnnnnw"
    "ennnnnnnw"
    "nnnnnnnnw"
    "Enennnnnw"
    "nnnEnnnnw"
    "nEnnennnw"
    "nnnnnnenw"
    "nnEnEnnnw"
    "wwwwwwwww"},
  {0, -1,
    "nxnwfnnnn"
    "nnxnwwndn"
    "nnnxnwfnn"
    "nnnnxnwwn"
    "nnnxnnnwn"
    "nnxnnenwn"
    "nxnnnnnwn"
    "xnnnnnnwh"
    "nnnnnnnww"},
  {1, -1,
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "wwwwwwwww"},
  {2, -1,
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "wwwwwwwww"},
  {3, -1,
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "wwwwwwwww"},
  {4, -1,
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnw"
    "nnnnnnnwj"
    "nnnnwwwwn"
    "nnnnwwwJw"
    "wwwzwwwnw"
    "ssnnnnnnw"},
  {5, -1,
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "wwnnnnnnn"
    "Jnnnnnnnn"
    "wwnnnnnnn"
    "jwnnnnnnn"
    "nwnnnnnnn"},
  {-1, 0,
    "wwwwwwwnw"
    "nLKJIlDyD"
    "nwwwwwwnw"
    "nnnnfkDyD"
    "nnnnwwwnw"
    "nnnnfjDyD"
    "nn8nwwwnw"
    "nnnnfiDyD"
    "ennnwwwnw"},
  {0, 0,
    "wnnnnnnwj"
    "Jnnnnnnww"
    "wnennnnnn"
    "Jnnwnwnnn"
    "wnnnunnnn"
    "Jnnwnwnnn"
    "wnnnnnwnn"
    "Jnnnnnnwn"
    "wnennnnnn"},
  {1, 0,
    "sssssssss"
    "wfwfwfwfw"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnEnn"
    "nnnnnnnnE"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "wzwzwzwzw"},
  {2, 0,
    "nnnnnnnnn"
    "wwwwwwwww"
    "nnnnEnnEn"
    "nnnEnnEnn"
    "nnnnEnnEn"
    "nnnnEnEn8"
    "nnnEnnnEn"
    "nnnnEnEnn"
    "fnnnnnnnf"},
  {3, 0,
    "JssZnnnnn"
    "wzwwwzwww"
    "nnnnnnzwj"
    "nnnnnnwww"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nwwzzwwwn"
    "fwmwmwiwf"},
  {4, 0,
    "Dswwwwwww"
    "wwfn9nfnw"
    "snnnnnnnw"
    "whnnnnnhw"
    "wnnnnnnnw"
    "wwwwDwwww"
    "wnnnnnnnw"
    "wnznnnznw"
    "wnnnnnnnw"},
  {5, 0,
    "nwwwwwwww"
    "nsnnnnnnZ"
    "nwwwwwwws"
    "nwEndnnnn"
    "nw9hnnnnn"
    "nwnnnnnnn"
    "nwwwwwwws"
    "nsnnnnnnZ"
    "nwwwwwwww"},
  {6, 0,
    "nnnnnnnnn"
    "wnnnnnnnn"
    "ewnnnnnnn"
    "nnwnnnnnn"
    "nnnwnnnnn"
    "nnnnwnnnn"
    "nnnnfwnnn"
    "nnnnffwnn"
    "nnnnfwnnn"},
  {-1, 1,
    "wwwwwwwww"
    "nnnnnnnnw"
    "nnnnnnnnw"
    "nnnnnnnnw"
    "nnnnnnnnw"
    "nnnnnnnnw"
    "nnnnnnnnw"
    "nnnnnnnnw"
    "nnnnnnnnw"},
  {0, 1,
    "wswwwwwww"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnn9nnnn"
    "nnnn9nnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"},
  {1, 1,
    "nnnnnnnnn"
    "nnnnnnnnf"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnf"
    "nnnnnnnnn"
    "nnnnnnnnf"
    "nnnnnnnnf"
    "nnnnnnnnn"},
  {2, 1,
    "nnnnnnnnf"
    "fffffffff"
    "nfnfnfnfn"
    "nfnnnfnnn"
    "fnnnnfnfn"
    "nnnfnnnnn"
    "fnfnnfnfn"
    "fnfnffnfn"
    "nnnnffdnf"},
  {3, 1,
    "fssZssssf"
    "fnnnnnnnf"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnn9nnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "fnnnnnnnn"},
  {4, 1,
    "wnnnnnnnw"
    "wnznnnznw"
    "wnnnnnnnw"
    "wnnnnnnnw"
    "nnnnnnnnw"
    "wnznnnznw"
    "wnnnnnnnw"
    "wnfn9nfnw"
    "wwwwwwwss"},
  {5, 1,
    "nwnennnnn"
    "nw9nnnnnn"
    "nznnnnnnn"
    "nwwwwwwff"
    "nnnnnnnwf"
    "wnnzwznnw"
    "nzwnnnwnw"
    "wwwwwwwnw"
    "nnnnnnnnw"},
  {6, 1,
    "nnnnwnnnn"
    "nnnwnnnnn"
    "nnnnnnnnn"
    "fwnnnnnnn"
    "wnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"},
  {2, 2,
    "nnnnffnnf"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"},
  {3, 2,
    "fnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"},
};

// Which power-up each '9' gives: {cell x, cell y, square x, square y, power-up}
const PowerUpSpot POWER_UPS[] = {
  {0, -2, 4, 4, POWER_AEGIS},
  {0, 1, 4, 4, POWER_BLAST},
  {0, 1, 4, 5, POWER_IMMACULACY},
  {3, 1, 4, 4, POWER_RUN},
  {4, 0, 4, 1, POWER_IMMACULACY},
  {4, 1, 4, 7, POWER_IMMACULACY},
  {5, 0, 2, 4, POWER_C},
  {5, 1, 2, 1, POWER_LUNGE},
};
// LEVELMAKER END
const int NUM_CELLS = sizeof(LEVEL) / sizeof(LEVEL[0]);
