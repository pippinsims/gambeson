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
const char T_GUARD      = 'H';   // red: walks like E, shoots like e. Attacked: turns silver for a while
const char T_PINK       = 'p';   // doesn't move: spreads onto the squares around it. 3 health
const char T_HUNTER     = 'b';   // hunts the nearest player through every room (see Hunters in game.cpp)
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
inline bool isEnemy(char t)   { return t == T_ENEMY || t == T_CHASER || t == T_SILVER || t == T_GUARD || t == T_PINK; }
inline bool hasHealth(char t) { return t == T_ENEMY || t == T_CHASER || t == T_GUARD || t == T_PINK; }   // can be hurt (silver H: only by reflected shots)
constexpr bool isPickup(char t) { return t == T_POWERUP || t == T_SWORD; }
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
  {T_GUARD,      LOOK_SOLID,      COLOR_ENEMY},        // silver while its shield is up
  {T_PINK,       LOOK_SOLID,      COLOR_PINK},
  {T_HUNTER,     LOOK_SOLID,      COLOR_HUNTER},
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
    case T_GUARD:
    case T_PINK:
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
  {2, -6,
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"},
  {3, -6,
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"},
  {4, -6,
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"},
  {5, -6,
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"},
  {7, -6,
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nwwwwnnnn"
    "wznnnwwnn"
    "wwnwnnnwn"},
  {8, -6,
    "wnfnfnnn9"
    "wnfnnnfnf"
    "wnnffnfnn"
    "wnfnnnffn"
    "wnfnnfnfn"
    "wnnfnnnfn"
    "wnnfnfnnn"
    "wnfnnffff"
    "wnnnfnnnf"},
  {-2, -5,
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"},
  {-1, -5,
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"},
  {0, -5,
    "nYnYxYnYn"
    "XdnnXnnnX"
    "nnfnnnnnn"
    "XnnnXnnnX"
    "yYnYxYnYy"
    "XnnnXnnnX"
    "nnnnnnhnn"
    "XnnnXnnnX"
    "nYnYnYnYn"},
  {1, -5,
    "fnnnznnnf"
    "fwwwwwwwf"
    "wfnenenfw"
    "wnEnEnnnw"
    "wenEnnnnw"
    "wnEnnnnnn"
    "wennnnnnn"
    "wnnnnnnnw"
    "wfnnnnnfw"},
  {2, -5,
    "fnnnnnnnn"
    "fnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "wnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "wnnnnnnnn"
    "nnnnnnnnn"},
  {5, -5,
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"},
  {6, -5,
    "fwfwfwfwf"
    "wZwywywyw"
    "nnnnnnnnx"
    "wnwwwwwww"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnw"
    "nnnnnnnnn"
    "nnnnnnnnw"},
  {7, -5,
    "nwmwnnnnw"
    "wwwwwwwKn"
    "iwInnnkwn"
    "wnnffwwwn"
    "nnwffdILn"
    "nwnnnwwww"
    "wnnwnifww"
    "nJwfwflMn"
    "wwjnfwfww"},
  {8, -5,
    "wnnnfnnnf"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "wnnnnnnnn"
    "wnnnnnnnn"
    "nnnnnnnnn"
    "wnnnnnnnn"},
  {-2, -4,
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"},
  {0, -4,
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"},
  {1, -4,
    "wfeEndnfw"
    "nwwwwwwwn"
    "nznnznnzn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "fnznnnznf"},
  {3, -4,
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"},
  {4, -4,
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"},
  {5, -4,
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"},
  {6, -4,
    "nnnnnnnnw"
    "nnnnnnnnw"
    "nnnnnnnnw"
    "nnnnnnnnw"
    "nnnnnnnnw"
    "nnnnnnnnw"
    "nnnnnnnnw"
    "nnnnnnnnn"
    "nnnnnnnnn"},
  {7, -4,
    "wnnnnnwww"
    "wnnnnnwnn"
    "wnnnnnwnn"
    "wwnnnzwnn"
    "wznnnwwnn"
    "wnnnnnwnn"
    "snnnnnwnn"
    "nwnnnwnnn"
    "nnwwwnnnn"},
  {8, -4,
    "wnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnHnnnnn"
    "nnnnnnnnn"
    "nnnnnHnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"},
  {-2, -3,
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnHnnnn"
    "nnnnnnnnn"
    "nnnnnHnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"},
  {-1, -3,
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnbnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"},
  {1, -3,
    "fnwnnnwnf"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"},
  {2, -3,
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"},
  {3, -3,
    "nnnnnnnnn"
    "nnnnennnn"
    "nnnnEnnnn"
    "nnnEnEnnn"
    "nnEeneEnn"
    "nEEndeEEh"
    "nnEnEeEnn"
    "nnnEnEnnn"
    "nnnnEnnnn"},
  {6, -3,
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"},
  {7, -3,
    "nnwwwnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"},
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
  {2, -2,
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"},
  {3, -2,
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"},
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
  {6, -1,
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"},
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
    "fnnnfnnnf"},
  {3, 0,
    "JssInnnnn"
    "wzwwwzwww"
    "nnnnnnzwj"
    "nnnnnnwww"
    "nnnnnnnnn"
    "nnnnnnnnd"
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
    "wffnnnffw"
    "wnnnnnnew"
    "wnhnnnEnZ"
    "wf9DnEEnn"
    "wnhnnnEnZ"
    "wnnnnnnew"
    "wffnnnffw"
    "wwwwwwwww"},
  {0, 1,
    "wswwwwwww"
    "wnnnnnnnn"
    "wnnnnnnnn"
    "wnnnnnnnn"
    "snnn9nnnn"
    "wnnn9nnnn"
    "wnnnnnnnn"
    "wnnnnnnnn"
    "wnnnnnnnn"},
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
    "nnnnfnnnf"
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
  {1, 2,
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "EEHEEEHEE"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"},
  {2, 2,
    "nnnnffnnf"
    "nnnnnnnnE"
    "nnnnfefnE"
    "nnnnehenE"
    "EEEEfefnE"
    "nwwwnnnnE"
    "yndnynnnE"
    "nwwwnnnnE"
    "fffffnnnE"},
  {3, 2,
    "fEyEynEEE"
    "nnnnnnnnX"
    "XnnnnnynE"
    "nnXnnnnnE"
    "nXnnnnnXn"
    "nnnnnynnE"
    "XnnnnnnnE"
    "EynnnnnnX"
    "EEEyEEEyE"},
  {4, 2,
    "ynhfefffE"
    "nnnnEnnnE"
    "nynEEEEnE"
    "nnnnEnnnE"
    "nnnnnnnnE"
    "nnnnEnnnE"
    "nnnEEEEnE"
    "nnnnEnnnE"
    "nnhfefffE"},
  {5, 2,
    "wwwwwwwww"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnHnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"},
  {6, 2,
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"},
  {7, 6,
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"},
  {8, 6,
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"
    "nnnnnnnnn"},
  {9, 6,
    "nnnnnnnnn"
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
  {-1, 1, 2, 4, POWER_C},
  {0, -2, 4, 4, POWER_AEGIS},
  {0, 1, 4, 4, POWER_BLAST},
  {0, 1, 4, 5, POWER_IMMACULACY},
  {3, 1, 4, 4, POWER_RUN},
  {4, 0, 4, 1, POWER_IMMACULACY},
  {4, 1, 4, 7, POWER_IMMACULACY},
  {5, 0, 2, 4, POWER_IMMACULACY},
  {5, 1, 2, 1, POWER_LUNGE},
  {8, -6, 8, 0, POWER_IMMACULACY},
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

// How many '9's and '8's the level has. Each gets a number, so every player can
// remember which ones they've taken with one tick each.
constexpr int countPickups() {
  int n = 0;
  for (const Cell& cell : LEVEL) {
    for (char t : cell.map) {
      if (isPickup(t)) n++;
    }
  }
  return n;
}
const int NUM_PICKUPS = countPickups();
static_assert(NUM_PICKUPS <= 255, "A level can have up to 255 '9's and '8's in all");

// How many 'b' the level has. Each one moves on its own (see Hunters in game.cpp).
constexpr int countHunters() {
  int n = 0;
  for (const Cell& cell : LEVEL) {
    for (char t : cell.map) {
      if (t == T_HUNTER) n++;
    }
  }
  return n;
}
const int NUM_HUNTERS = countHunters();

// Entrances: squares on a room's edge where something could ever cross into the
// next room (nothing permanent in the way on either side). 'b' plans its routes
// through these. Sides: 0 = top, 1 = right, 2 = bottom, 3 = left.
constexpr int SIDE_DX[4] = {0, 1, 0, -1};
constexpr int SIDE_DY[4] = {-1, 0, 1, 0};
constexpr int edgeSquare(int side, int k) {
  return side == 0 ? k : side == 1 ? k * WIDTH + WIDTH - 1 : side == 2 ? (HEIGHT - 1) * WIDTH + k : k * WIDTH;
}
constexpr int levelCell(int x, int y) {
  for (int c = 0; c < NUM_CELLS; c++) {
    if (LEVEL[c].x == x && LEVEL[c].y == y) return c;
  }
  return -1;
}
constexpr bool everPassable(char t) { return t != T_WALL && t != T_LASER && t != T_LASER_WAIT && t != T_FIRE; }
constexpr int countEntrances() {
  int n = 0;
  for (int c = 0; c < NUM_CELLS; c++) {
    for (int side = 0; side < 4; side++) {
      int other = levelCell(LEVEL[c].x + SIDE_DX[side], LEVEL[c].y + SIDE_DY[side]);
      if (other < 0) continue;
      for (int k = 0; k < WIDTH; k++) {
        if (everPassable(LEVEL[c].map[edgeSquare(side, k)]) && everPassable(LEVEL[other].map[edgeSquare((side + 2) % 4, k)])) n++;
      }
    }
  }
  return n;
}
const int NUM_ENTRANCES = countEntrances();
