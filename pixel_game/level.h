// The map: what each character means, and every level.
// Every part of the game gets this through world.h. Only game.cpp ever uses the levels themselves
// (LEVELS and their rooms), so they're stored only once.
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
const char T_PLAYER     = 'u';   // where players start (see Spawning in game.cpp)
const char T_SPAWN_ALL  = 'U';   // the same, and every gate into its level leads here ('u' then means nothing)
const char T_ENEMY      = 'e';
const char T_CHASER     = 'E';   // walks toward the closest player, hits when next to them
const char T_SILVER     = 'h';   // fires faster, sees ghosts, only its own reflected shot kills it
const char T_GUARD      = 'H';   // red: walks like E, shoots like e. Attacked: turns silver for a while
const char T_PINK       = 'p';   // doesn't move: spreads onto the squares around it. 3 health
const char T_ANGLER     = 'P';   // like an 'e', but it shoots along the pixel line to you, at any angle
const char T_HUNTER     = 'b';   // hunts the nearest player through every room (see hunter.cpp)
const char T_BOSS       = 'B';   // the boss: one in a level at most, and never in the first (see boss.cpp)
const char T_KEY        = 'd';
const char T_KEY_DOOR   = 'D';   // walk into it with a key to open it
const char T_SHOT_DOOR  = 'o';   // looks like a key door: shoot it SHOT_DOOR_HP times and it's gone
const char T_SWITCH     = 'q';   // hit or shoot it, and it's on for SWITCH_ON_MS
const char T_SWITCH_DOOR = 'Q';  // open while every 'q' in its room is on
const char T_POWERUP    = '9';   // a power-up: which one is set in its level's power-up list below
const char T_SWORD      = '8';   // sword upgrade: makes your swing reach more squares
// '9' and '8' are picked up by each player separately. When you die, yours are left in a pile
// only you can see (with your keys, which anyone can take), or come back if nobody plays on.
const char T_MOVER_X    = 'x';   // moving wall, starts right, bounces off walls
const char T_MOVER_Y    = 'y';   // moving wall, starts up, bounces off walls
const char T_PHASER_X   = 'X';   // moving wall, starts right, passes through walls
const char T_PHASER_Y   = 'Y';   // moving wall, starts up, passes through walls
// Doors I J K L M are opened by buttons i j k l m in the same cell.
// Gates '1' to '6' each lead to another level (see Levels below).
const int NUM_GATES = 6;
// Never in a map: what the game turns a 'q' into while it's on, and a 'Q' into while it's open
const char T_SWITCH_ON   = '+';
const char T_SWITCH_OPEN = '_';
// ...and what the boss's body is while touching him kills you, and while he fires lasers
const char T_BOSS_DEATH  = '&';
const char T_BOSS_LASER  = '*';

inline bool isDoor(char t)    { return t >= 'I' && t <= 'M'; }
inline bool isButton(char t)  { return t >= 'i' && t <= 'm'; }
inline bool isEnemy(char t)   { return t == T_ENEMY || t == T_CHASER || t == T_SILVER || t == T_GUARD || t == T_PINK || t == T_ANGLER; }
inline bool hasHealth(char t) { return t == T_ENEMY || t == T_CHASER || t == T_GUARD || t == T_PINK || t == T_ANGLER; }   // can be hurt (silver H: only by reflected shots)
inline bool isSwitch(char t)  { return t == T_SWITCH || t == T_SWITCH_ON; }
constexpr bool isGate(char t)   { return t >= '1' && t < '1' + NUM_GATES; }
constexpr bool isStart(char t)  { return t == T_PLAYER || t == T_SPAWN_ALL; }
constexpr bool isPickup(char t) { return t == T_POWERUP || t == T_SWORD; }
constexpr bool isMover(char t) { return t == T_MOVER_X || t == T_MOVER_Y || t == T_PHASER_X || t == T_PHASER_Y; }
constexpr bool isBossBody(char t) { return t == T_BOSS_DEATH || t == T_BOSS_LASER; }   // (as an H or an h, he's that tile)

// =====================================================================
// How each map character looks in the game. Gambeson Level Maker's color preview
// reads this table too, so changing a look here changes it in both.
//   LOOK_SOLID       always this color
//   LOOK_BLINK       this color, then off, switching every BLINK_MS
//   LOOK_FAST_BLINK  the same, every SWORD_BLINK_MS
//   LOOK_FIRE        flickering FIRE_RGB
//   LOOK_EMERALD     shimmering in the level's wall colors (WALL_COLORS), with the glint
//   LOOK_PINK        flickering PINK_RGB, with COLOR_PINK_GLINT sweeping in from any corner
// Anything not listed (like empty floor, or an open 'Q') is off.
// =====================================================================
enum Look { LOOK_SOLID, LOOK_BLINK, LOOK_FAST_BLINK, LOOK_FIRE, LOOK_EMERALD, LOOK_PINK };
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
    {T_PLAYER,     LOOK_SOLID,      PLAYER_COLORS[0]},   // where players join (only the Level Maker shows these two)
    {T_SPAWN_ALL,  LOOK_SOLID,      PLAYER_COLORS[0]},
    {T_ENEMY,      LOOK_SOLID,      COLOR_ENEMY},
    {T_CHASER,     LOOK_SOLID,      COLOR_ENEMY},
    {T_GUARD,      LOOK_SOLID,      COLOR_ENEMY},        // silver while its shield is up
    {T_PINK,       LOOK_PINK,       0},
    {T_ANGLER,     LOOK_SOLID,      COLOR_ANGLER},
    {T_HUNTER,     LOOK_SOLID,      COLOR_HUNTER},
    {T_BOSS,       LOOK_SOLID,      COLOR_BOSS_GUARD},   // (only the Level Maker shows this one: in the game, he has a look
                                                         // for each of his states, see BOSS_TURNS in boss.cpp)
    {T_SILVER,     LOOK_SOLID,      COLOR_SILVER},
    {T_KEY,        LOOK_BLINK,      COLOR_KEY},
    {T_KEY_DOOR,   LOOK_SOLID,      COLOR_KEY},
    {T_SHOT_DOOR,  LOOK_SOLID,      COLOR_KEY},          // exactly like a key door
    {T_SWITCH,     LOOK_BLINK,      COLOR_SWITCH},
    {T_SWITCH_ON,  LOOK_SOLID,      COLOR_SWITCH_ON},
    {T_SWITCH_DOOR, LOOK_SOLID,     COLOR_SWITCH},
    {T_POWERUP,    LOOK_BLINK,      COLOR_POWERUP},
    {T_SWORD,      LOOK_FAST_BLINK, COLOR_WHITE},
    {'I', LOOK_SOLID, COLOR_DOOR}, {'J', LOOK_SOLID, COLOR_DOOR}, {'K', LOOK_SOLID, COLOR_DOOR},
    {'L', LOOK_SOLID, COLOR_DOOR}, {'M', LOOK_SOLID, COLOR_DOOR},
    {'i', LOOK_BLINK, COLOR_DOOR}, {'j', LOOK_BLINK, COLOR_DOOR}, {'k', LOOK_BLINK, COLOR_DOOR},
    {'l', LOOK_BLINK, COLOR_DOOR}, {'m', LOOK_BLINK, COLOR_DOOR},
    {'1', LOOK_SOLID, COLOR_GATE}, {'2', LOOK_SOLID, COLOR_GATE}, {'3', LOOK_SOLID, COLOR_GATE},
    {'4', LOOK_SOLID, COLOR_GATE}, {'5', LOOK_SOLID, COLOR_GATE}, {'6', LOOK_SOLID, COLOR_GATE},
};

// Squares that stop players, ghosts, and projectiles: walls, enemies, doors of every kind,
// switches, and gates
inline bool isBlocking(char t)
{
    switch (t) {
        case T_WALL: case T_SECRET: case T_LASER: case T_LASER_WAIT:
        case T_ENEMY: case T_CHASER: case T_SILVER: case T_GUARD: case T_PINK: case T_ANGLER:
        case T_KEY_DOOR: case T_SHOT_DOOR: case T_SWITCH: case T_SWITCH_ON: case T_SWITCH_DOOR:
        case T_BOSS_DEATH: case T_BOSS_LASER:
            return true;
        default:
            return isDoor(t) || isGate(t);
    }
}

// =====================================================================
// Power-ups: every kind a '9' can give. Gambeson Level Maker reads this list, so a new
// kind added here (plus a case in givePowerUp() in player.cpp) shows up there.
// =====================================================================
enum PowerUp {
    POWER_BLAST,        // letting go of B fires a shot (alongside LIGHTNING's, if it fires too)
    POWER_LUNGE,        // A while holding a direction steps, then swings
    POWER_AEGIS,        // B shields instantly
    POWER_LIGHTNING,    // hold B until your shield is up (at once with AEGIS), let go to fire a steerable lightning shot
    POWER_RUN,          // hold a direction to run
    POWER_C,            // hold A and B together to send out a ghost (your shield stays up over you while it's out)
    POWER_IMMACULACY,   // +1 max health, and heals you fully
};
struct PowerUpSpot { int cellX, cellY, x, y; PowerUp power; };

// =====================================================================
// Levels. A level is rooms ("cells"), each 9 rows of 9 characters at grid position
// (x, y): a cell at x - 1 is to the left, y - 1 is above. Walking off an edge with no
// cell there is blocked. Its rooms are listed top to bottom, then left to right.
//
// Gates: each gate number joins this level to one other (gates[0] for '1', and so on: that
// level's number in LEVELS, or -1), and that level's gate of the same number joins it back.
// No two numbers join the same two levels. A level can have any number of squares of a
// gate: walking into one takes everyone (once they all agree) to the square of that gate in
// the other level that its GateExit names. A gate square with no GateExit is just a wall
// (the Level Maker never makes one).
// The game starts in LEVELS[0]. Only the level being played is copied into RAM; the
// rest stay in the program's storage until a gate loads one.
// Each level has its own wall colors (see WALL_COLORS in pixel_config.h), and can be nightcloaked
// (see COLOR_NIGHT there). A level from before those were here has green walls and isn't.
// =====================================================================
struct Cell { int x, y; char map[CELL_SIZE + 1]; };
// A gate square, and the square it leads to in the other level (rooms by grid position)
struct GateExit { int cellX, cellY, x, y, toCellX, toCellY, toX, toY; };
struct Level {
    const Cell* rooms; int numRooms;
    const PowerUpSpot* powerUps; int numPowerUps;   // which power-up each of its '9's gives
    const GateExit* exits; int numExits;            // where each of its gate squares leads
    int8_t gates[NUM_GATES];                        // which level each gate number joins: gates[0] for '1', and so on
    WallColor walls;
    bool nightcloaked;
};
// How many things an array holds (for the level lists below)
template <typename T, int N> constexpr int lengthOf(const T (&)[N]) { return N; }

// LEVELMAKER START: Gambeson Level Maker's Export replaces everything between these two lines
// Level A
constexpr Cell ROOMS_A[] = {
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
        "wnnnnnnnn"
        "wnwwwwwnw"
        "wnwn9nwnw"
        "nnwnnnwnw"
        "wnwwnwwnw"
        "wnnnnnnnw"
        "wnnnEnnnw"
        "wwwwwwwww"},
    {3, 0,
        "wwwwwwwww"
        "nnnnnnnnw"
        "wnnnnnnnw"
        "wnnnnnnnw"
        "wnnnenpnw"
        "wnnnnnnnw"
        "wnHnnnnnw"
        "wnnnnnnnw"
        "wwnwwwnww"},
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
    {3, 1,
        "wwnwwwnww"
        "1nnwnnnnw"
        "wwwwnnnnw"
        "wnnnynnnw"
        "wnnnnnnnw"
        "wnpnnnnnw"
        "wnnnnnenw"
        "wbnnnnnnw"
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
constexpr PowerUpSpot POWER_UPS_A[] = {
    {-1, -1, 4, 4, POWER_AEGIS},
    {0, -1, 4, 4, POWER_BLAST},
    {0, 1, 4, 7, POWER_RUN},
    {0, 2, 4, 7, POWER_IMMACULACY},
    {1, 0, 4, 7, POWER_LIGHTNING},
    {1, 1, 7, 7, POWER_C},
    {2, 0, 4, 3, POWER_LUNGE},
};
// Where each gate square leads: {cell x, cell y, square x, square y,  the same, in the level it joins}
constexpr GateExit EXITS_A[] = {
    {3, 1, 0, 1,  0, 0, 4, 4},
};

// Level B
constexpr Cell ROOMS_B[] = {
    {-2, 0,
        "wwwwwwwww"
        "wnnnnnnnw"
        "wnynnnnnw"
        "wnnnnnnnw"
        "wnnn2nnnn"
        "wnnnnnnnw"
        "wnnnnnnnw"
        "wnnnfnynw"
        "wwwwwwwww"},
    {-1, 0,
        "wwwwwwwww"
        "wnnnennfw"
        "wnnnnnnnw"
        "wwwfnnnnw"
        "nnnnnnnnn"
        "fwwfnnnnw"
        "wnnnnnnnw"
        "wnnnnnnfw"
        "wwwwwwwww"},
    {0, 0,
        "wwwwwwwww"
        "wnnnnnwdJ"
        "wnnnnnwfn"
        "wnnnnnwww"
        "Dnnn1nnnn"
        "wnnnnnwww"
        "wnnnnnwjn"
        "wfnnnnwwn"
        "wwwwwwwww"},
    {1, 0,
        "wwwwwwwww"
        "nEEnnnnfw"
        "nEEnnnenw"
        "wwfnnnnnw"
        "nnnnnnnnw"
        "wwwfnnnnw"
        "nnnnnnnnw"
        "npnnnnnnw"
        "wwwwwwwww"},
};
// Which power-up each '9' gives: {cell x, cell y, square x, square y, power-up}
constexpr PowerUpSpot POWER_UPS_B[] = {
    {0, 0, -1, -1, PowerUp(0)},   // no 9s in this level
};
// Where each gate square leads: {cell x, cell y, square x, square y,  the same, in the level it joins}
constexpr GateExit EXITS_B[] = {
    {-2, 0, 4, 4,  0, 0, 4, 4},
    {0, 0, 4, 4,  3, 1, 0, 1},
};

// Level C
constexpr Cell ROOMS_C[] = {
    {0, 0,
        "nnnnnnnnn"
        "nnwnnnwnn"
        "nwnnnnwwn"
        "wnnnnnnww"
        "wnnn2nnnn"
        "wnnnnnnww"
        "nwnnnnwwn"
        "nnwnnnwnn"
        "nnnnnnnnn"},
    {1, 0,
        "wwwwwwwww"
        "wnnnnnnnw"
        "wnnnBnnnw"
        "wnnnnnnnw"
        "nnnnnnnnw"
        "wnnnnnnnw"
        "wnnnnnnnw"
        "wnnnnnnnw"
        "wwwwwwwww"},
};
// Which power-up each '9' gives: {cell x, cell y, square x, square y, power-up}
constexpr PowerUpSpot POWER_UPS_C[] = {
    {0, 0, -1, -1, PowerUp(0)},   // no 9s in this level
};
// Where each gate square leads: {cell x, cell y, square x, square y,  the same, in the level it joins}
constexpr GateExit EXITS_C[] = {
    {0, 0, 4, 4,  -2, 0, 4, 4},
};

// Every level. The game starts in the first. The list in it is which level each gate number joins
// ('1' first): another level, by its place in this list from 0, or -1. Then its wall colors, and
// whether it's nightcloaked.
constexpr Level LEVELS[] = {
    {ROOMS_A, lengthOf(ROOMS_A), POWER_UPS_A, lengthOf(POWER_UPS_A), EXITS_A, lengthOf(EXITS_A), {1, -1, -1, -1, -1, -1}, WALLS_GREEN, false},   // A: gate 1 to B
    {ROOMS_B, lengthOf(ROOMS_B), POWER_UPS_B, lengthOf(POWER_UPS_B), EXITS_B, lengthOf(EXITS_B), {0, 2, -1, -1, -1, -1}, WALLS_BLUE, true},   // B: gate 1 to A, 2 to C, nightcloaked
    {ROOMS_C, lengthOf(ROOMS_C), POWER_UPS_C, lengthOf(POWER_UPS_C), EXITS_C, lengthOf(EXITS_C), {-1, 1, -1, -1, -1, -1}, WALLS_PURPLE, false},   // C: gate 2 to B
};
// LEVELMAKER END
const int NUM_LEVELS = lengthOf(LEVELS);

// =====================================================================
// Everything below is worked out from the levels when the sketch is built, so the
// game always has room for the biggest of them, however big they get.
// =====================================================================
// Finding a room by its grid position. Rooms are in order (top to bottom, then left
// to right), so each step of the search halves what's left to look through.
constexpr bool roomBefore(const Cell& room, int x, int y) { return room.y < y || (room.y == y && room.x < x); }
constexpr bool roomIs(const Level& level, int c, int x, int y) { return c < level.numRooms && level.rooms[c].x == x && level.rooms[c].y == y; }

constexpr int findRoom(const Level& level, int x, int y)
{
    int low = 0, high = level.numRooms;
    while (low < high) {
        int middle = (low + high) / 2;
        if (roomBefore(level.rooms[middle], x, y)) low = middle + 1;
        else high = middle;
    }
    return roomIs(level, low, x, y) ? low : -1;
}

constexpr bool levelInOrder(const Level& level)
{
    for (int c = 1; c < level.numRooms; c++) if (!roomBefore(level.rooms[c - 1], level.rooms[c].x, level.rooms[c].y)) return false;
    return true;
}

constexpr bool roomsInOrder()
{
    for (const Level& level : LEVELS) if (!levelInOrder(level)) return false;
    return true;
}
static_assert(roomsInOrder(), "Each level's rooms must be in order (top to bottom, then left to right), with no two "
              "in the same place. Gambeson Level Maker's Export always writes them that way.");

// Every gate number joins two different levels both ways, and no two numbers join the same two
constexpr bool joinedByEarlierGate(int k, int g, int to)
{
    for (int other = 0; other < g; other++) if (LEVELS[k].gates[other] == to) return true;
    return false;
}

constexpr bool gateMatches(int k, int g)
{
    int to = LEVELS[k].gates[g];
    return to == -1 || (to >= 0 && to < NUM_LEVELS && to != k && LEVELS[to].gates[g] == k && !joinedByEarlierGate(k, g, to));
}

constexpr bool gatesMatch()
{
    for (int k = 0; k < NUM_LEVELS; k++) for (int g = 0; g < NUM_GATES; g++) if (!gateMatches(k, g)) return false;
    return true;
}
static_assert(gatesMatch(), "A gate number joins a level to one that isn't there, or that level's gate of the same number "
              "doesn't join it back, or two gate numbers join the same two levels");

// What's on a square of a level as it was built, by its room's grid position (0 if there's no such square)
constexpr char builtAt(const Level& level, int cellX, int cellY, int x, int y)
{
    int c = findRoom(level, cellX, cellY);
    return c < 0 || x < 0 || x >= WIDTH || y < 0 || y >= HEIGHT ? 0 : level.rooms[c].map[y * WIDTH + x];
}

// A gate square's exit is from a gate whose number joins a level, to a square of the same gate
// there. (The list's stand-in, in a level with no gates, has x = -1.)
constexpr bool exitMatches(const Level& level, const GateExit& exit)
{
    if (exit.x < 0) return true;
    char t = builtAt(level, exit.cellX, exit.cellY, exit.x, exit.y);
    if (!isGate(t) || level.gates[t - '1'] < 0) return false;
    return builtAt(LEVELS[level.gates[t - '1']], exit.toCellX, exit.toCellY, exit.toX, exit.toY) == t;
}

constexpr bool exitsMatch()
{
    for (const Level& level : LEVELS) for (int e = 0; e < level.numExits; e++) if (!exitMatches(level, level.exits[e])) return false;
    return true;
}
static_assert(exitsMatch(), "A gate square leads somewhere that isn't a square of the same gate, in the level that gate joins");

// Entrances: where something could ever cross from a room into the next, through squares
// on their shared edge with nothing permanent in the way on either side. Side-by-side ones
// are one entrance: a run along the edge, from square 'from' to 'to' (counted along the
// edge, see edgeSquare). 'b' plans its routes through these, and crosses anywhere along one.
// Sides: 0 = top, 1 = right, 2 = bottom, 3 = left.
constexpr int SIDE_DX[4] = {0, 1, 0, -1};
constexpr int SIDE_DY[4] = {-1, 0, 1, 0};
static_assert(WIDTH == HEIGHT, "edgeSquare counts along an edge the same way on every side");
constexpr int edgeSquare(int side, int k) { return side == 0 ? k : side == 1 ? k * WIDTH + WIDTH - 1 : side == 2 ? (HEIGHT - 1) * WIDTH + k : k * WIDTH; }
constexpr bool everPassable(char t) { return t != T_WALL && t != T_LASER && t != T_LASER_WAIT && t != T_FIRE && t != T_SWITCH && !isGate(t); }

// Could something cross from room c (on that side) into 'other' at square k along the edge?
constexpr bool openEdge(const Level& level, int c, int side, int other, int k)
{
    return everPassable(level.rooms[c].map[edgeSquare(side, k)]) && everPassable(level.rooms[other].map[edgeSquare((side + 2) % 4, k)]);
}

// Calls use(room, side, from, to, other room) for each run of open squares along that side
template <typename Use> constexpr void forEachRun(const Level& level, int c, int side, int other, Use& use)
{
    for (int k = 0; k < WIDTH; k++) {
        if (!openEdge(level, c, side, other, k)) continue;
        int from = k;
        while (k + 1 < WIDTH && openEdge(level, c, side, other, k + 1)) k++;
        use(c, side, from, k, other);
    }
}

// Calls use(room, side, from, to, other room) for each of a level's entrances, in order
template <typename Use> constexpr void forEachEntrance(const Level& level, Use use)
{
    for (int c = 0; c < level.numRooms; c++) for (int side = 0; side < 4; side++) {
        int other = findRoom(level, level.rooms[c].x + SIDE_DX[side], level.rooms[c].y + SIDE_DY[side]);
        if (other >= 0) forEachRun(level, c, side, other, use);
    }
}

// How much of everything a level has. The game keeps room for the most of each that
// any level has (LARGEST): moving walls, '9's and '8's, 'b's (each moves on its own,
// see hunter.cpp), bosses, and entrances.
struct LevelSize { int rooms, movers, pickups, hunters, bosses, entrances; };

constexpr void countSquare(LevelSize& size, char t)
{
    size.movers += isMover(t);
    size.pickups += isPickup(t);
    size.hunters += t == T_HUNTER;
    size.bosses += t == T_BOSS;
}

constexpr LevelSize measure(const Level& level)
{
    LevelSize size = {level.numRooms, 0, 0, 0, 0, 0};
    for (int c = 0; c < level.numRooms; c++) for (char t : level.rooms[c].map) countSquare(size, t);
    forEachEntrance(level, [&size](int, int, int, int, int) { size.entrances++; });
    return size;
}

constexpr int most(int a, int b) { return a > b ? a : b; }
constexpr LevelSize larger(LevelSize a, LevelSize b) { return {most(a.rooms, b.rooms), most(a.movers, b.movers), most(a.pickups, b.pickups), most(a.hunters, b.hunters), most(a.bosses, b.bosses), most(a.entrances, b.entrances)}; }

constexpr LevelSize largestLevel()
{
    LevelSize largest = {};
    for (const Level& level : LEVELS) largest = larger(largest, measure(level));
    return largest;
}
constexpr LevelSize LARGEST = largestLevel();
static_assert(LARGEST.pickups <= 255, "A level can have up to 255 '9's and '8's in all");
static_assert(LARGEST.bosses <= 1, "A level can have one boss ('B') at most");
#ifndef GAMBESON_TEST   // (the Level Maker's test tool puts the level being tested first, boss and all)
static_assert(measure(LEVELS[0]).bosses == 0, "The first level (A) can't have a boss ('B')");
#endif

constexpr bool wallsChosen()
{
    for (const Level& level : LEVELS) if(level.walls < 0 || level.walls >= NUM_WALL_COLORS) return false;
    return true;
}
static_assert(wallsChosen(), "Each level's walls need to be one of the WallColors in pixel_config.h");

// Every '9' and '8' in the world has a number, so each player can remember which ones
// they've taken (in any level) with one bit each. A level's are numbered from
// FIRST_PICKUP.at[its number] on, room by room, square by square.
struct PickupStarts { int at[NUM_LEVELS + 1]; };

constexpr PickupStarts firstPickups()
{
    PickupStarts first = {};
    for (int k = 0; k < NUM_LEVELS; k++) first.at[k + 1] = first.at[k] + measure(LEVELS[k]).pickups;
    return first;
}
constexpr PickupStarts FIRST_PICKUP = firstPickups();
const int WORLD_PICKUPS = FIRST_PICKUP.at[NUM_LEVELS];

// What each one is, by its number: a '9' (and which power-up it gives, -1 if none was
// chosen) or an '8'. So a player carrying ones from other levels knows what they are.
struct Pickup { char kind; int8_t power; };
struct PickupList { Pickup at[WORLD_PICKUPS > 0 ? WORLD_PICKUPS : 1]; };

constexpr bool spotIs(const PowerUpSpot& spot, const Cell& room, int square) { return spot.cellX == room.x && spot.cellY == room.y && spot.x == square % WIDTH && spot.y == square / WIDTH; }

constexpr int8_t powerAt(const Level& level, const Cell& room, int square)
{
    for (int s = 0; s < level.numPowerUps; s++) if (spotIs(level.powerUps[s], room, square)) return level.powerUps[s].power;
    return -1;
}

constexpr void listRoomPickups(PickupList& list, int& n, const Level& level, const Cell& room)
{
    for (int i = 0; i < CELL_SIZE; i++) if (isPickup(room.map[i])) list.at[n++] = {room.map[i], powerAt(level, room, i)};
}

constexpr PickupList listPickups()
{
    PickupList list = {};
    int n = 0;
    for (const Level& level : LEVELS) for (int c = 0; c < level.numRooms; c++) listRoomPickups(list, n, level, level.rooms[c]);
    return list;
}
inline constexpr PickupList PICKUPS = listPickups();   // (inline: one copy, however many files use it)
