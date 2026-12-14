// The game: one shared world, and every player in it.
// See game.h for how the rest of the sketch talks to it.

#include "pixel_config.h"
#include "game.h"
#include "level.h"
#include "font.h"
#include "sounds.h"

// Everything in "namespace { }" is private to this file. Only the functions in
// game.h can be used from outside, so nothing here can clash with other code.
namespace {

// Directions: up, right, down, left
const int DIRS[4][2]    = { {0, -1}, {1, 0}, {0, 1}, {-1, 0} };
const int DIR_BUTTON[4] = { UP, RIGHT, DOWN, LEFT };

// The eight squares around you, clockwise from straight up
const int RING[8][2] = { {0, -1}, {1, -1}, {1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1} };

// Shown when you pick up a sword upgrade ('#' = white)
const char* const SWORD_ICON[HEIGHT] = {
  ".........",
  "......##.",
  ".....###.",
  "...####..",
  "....##...",
  "...#.#...",
  "..#......",
  ".#.......",
  ".........",
};

const int MAX_SHOTS  = 128;           // projectiles flying at once, across every room

// =====================================================================
// Types
// =====================================================================
// A moving wall. phases = passes through walls. start* = where it goes back
// to when its room empties.
struct Mover { int cell, x, y, dx, dy; bool phases; int startX, startY, startDx, startDy; };

// fromTile = the enemy square that fired it (-1 if none).
// byPlayer = the player who fired or reflected it (-1 if none); it can't hit them.
enum { SHOT_ENEMY, SHOT_BLAST, SHOT_LIGHTNING, SHOT_REFLECTED };
struct Shot { bool active; int kind, cell, x, y, dx, dy, fromTile, byPlayer; };

// What a player is looking at when they're not playing
enum {
  SCR_PLAY,      // playing
  SCR_TEXT,      // scrolling text: the title, or a power-up's name
  SCR_HEALTH,    // IMMACULACY's health counter
  SCR_PICTURE,   // a still picture, like the sword icon
  SCR_DEAD,      // you died: the scoreboard, or "MOVE" if you're alone
};
const int TEXT_COLUMNS = 256;        // the longest scrolling text, in columns (about 50 letters)

struct Screen {
  int mode;
  const char* const* picture;        // SCR_PICTURE: 9 rows, '#' = white
  uint8_t cols[TEXT_COLUMNS];        // one byte per column, bit 0 = top row
  int width, scroll, shownHp;
  bool thenHealth;                   // IMMACULACY: a press shows the health counter next
  unsigned long lastStep;
};

// A virtual buzzer: one effect at a time, over an optional looping song
struct SoundPlayer {
  const Note* effect; int effectLen, effectIndex; unsigned long effectStart;
  const Note* song;   int songLen, songIndex;     unsigned long songStart;
  int output;                        // what the buzzer is doing: 0, NOISE, or a frequency
};

struct Input {
  bool held[NUM_BUTTONS];
  bool swallowRelease[NUM_BUTTONS];  // ignore this button's next release
  bool pending[NUM_BUTTONS];         // A or B waiting to see if the other joins (ghost combo)
  unsigned long pressedAt[NUM_BUTTONS];
  int heldDir;                       // RUN: direction being held (-1 = none)
  bool running;
  unsigned long lastRunStep;
};

// Everything a player has picked up from '9's and '8's. When they die, they drop what they're
// carrying (if others play on) or the world resets (if not), so nothing is ever just lost.
struct Upgrades {
  bool blast, aegis, lightning, run, ghost, lunge;   // power-ups from '9's
  int nines;                         // how many '9's
  int swords;                        // how many '8's: 0 = hit in front, 1 = spin, 2+ = all eight squares
  bool taken[NUM_PICKUPS > 0 ? NUM_PICKUPS : 1];   // '9's and '8's (by number) whose squares they've used up
  bool holding[NUM_PICKUPS > 0 ? NUM_PICKUPS : 1]; // ...and which ones they're carrying right now
};

struct Player {
  bool inUse;                        // this slot belongs to someone
  bool spawned;                      // in the world (not on the title or death screen)
  int id;
  int cell, x, y, faceX, faceY;
  int hp, maxHp, keys;
  Upgrades up;
  int deaths;                        // since they joined
  int lastScore;                     // their score just before they last died (see score())
  bool shielded, bArmed;             // bArmed: B is being held
  bool shieldShown;                  // the raised shield is on a square (not hidden by something in the way)
  bool shieldWaiting;                // swinging with A and B held: it comes out once the sword's past its square
  int shieldX, shieldY, shieldHits;  // that square, in your room: your own until you point it somewhere
  bool hasPrev;                      // where you were before this square (for knockback),
  int prevCell, prevX, prevY;        // unless you got here by teleporting
  bool ghost;
  int ghostX, ghostY, ghostMoves;
  bool swinging;
  int swingStep, swingFront, swingLength;   // the swing's squares: see swingSquare()
  unsigned long swingStart, hurtAt;
  Input in;
  Screen screen;
  SoundPlayer sound;
};

#define PLAY(player, notes)  playSound((player).sound, notes, sizeof(notes) / sizeof(notes[0]))
#define PLAY_IN(cell, notes) playInRoom(cell, notes, sizeof(notes) / sizeof(notes[0]))
#define PLAY_SONG(player, notes) playSong((player).sound, notes, sizeof(notes) / sizeof(notes[0]))

// =====================================================================
// State
// =====================================================================
char tiles[NUM_CELLS][CELL_SIZE];             // live copy of LEVEL: doors open, enemies die, items go
uint8_t pickupId[NUM_CELLS][CELL_SIZE];       // '9's and '8's, kept apart from tiles (the floor under them is just
                                              // floor): 0 = none, otherwise the pickup's number + 1
char pickupKind[NUM_PICKUPS > 0 ? NUM_PICKUPS : 1];       // '9' or '8', by number
int16_t pickupCell[NUM_PICKUPS > 0 ? NUM_PICKUPS : 1];    // ...and where it came from (for a '9's power-up)
uint8_t pickupSquare[NUM_PICKUPS > 0 ? NUM_PICKUPS : 1];
int8_t enemyHp[NUM_CELLS][CELL_SIZE];

// What a player drops when they die (or leave) while others play on: keys, and
// the '9's and '8's they were carrying (one bit per pickup number)
const int MAX_PILES = 32;
struct Pile { bool active; int cell, square, keys; unsigned long made; uint8_t items[(NUM_PICKUPS + 7) / 8 + 1]; };
Pile piles[MAX_PILES];
unsigned long guardFrom[NUM_CELLS];           // every H in a room has its silver shield up from this time...
unsigned long guardUntil[NUM_CELLS];          // ...until this one (they're always alerted together)
// When each enemy last shot or stepped. Enemies only act in rooms that are awake (with a
// player in them, or an awake 'b'), so there's one set of timers per player and per 'b',
// lent to whichever rooms are awake.
const int MAX_AWAKE = MAX_PLAYERS + NUM_HUNTERS;
unsigned long lastAct[MAX_AWAKE][CELL_SIZE];
int8_t roomSlot[NUM_CELLS];                   // which set of lastAct a room is using (-1 = asleep)
unsigned long pinkSpreadAt[MAX_AWAKE];        // when each awake room's 'p' spread next (by roomSlot)

// 'b': hunters. They aren't map squares: each one moves on its own, from room to room.
struct Hunter {
  bool alive, awake;                  // awake: a player has been in its room (then it never stops)
  int cell, x, y, hp;
  unsigned long nextStep, nextShot, nextSweep;
  bool sweeping;                      // its melee: the four squares around it, one at a time
  unsigned long sweepStart;
  int sweepDone;                      // how many of the four sweep squares it's hit so far
  // Its route (see findRoute): the entrance it leaves this room by (-1 = the goal is
  // in this room, -2 = none planned), planned from which room, toward which, and when
  int routeExit, routeCell, routeGoalCell;
  unsigned long routeAt;
};
unsigned long routesPlanned;                  // how many whole routes have been planned (for testing)
Hunter hunters[NUM_HUNTERS > 0 ? NUM_HUNTERS : 1];
int numHunters;

// Entrances (see countEntrances in level.h), and 'b's route-planning scratch for each:
// the best cost found to reach it, where that came from, and whether it's done.
struct Entrance { int16_t cell; uint8_t square; int16_t across; };
Entrance entrances[NUM_ENTRANCES > 0 ? NUM_ENTRANCES : 1];
uint16_t routeCost[NUM_ENTRANCES + 1];        // the last slot is the goal
int16_t routeFrom[NUM_ENTRANCES + 1];         // -1 = straight from the hunter
int16_t routeHeap[NUM_ENTRANCES + 1];         // entrances still to look at, most promising first
int16_t routeSlot[NUM_ENTRANCES + 1];         // each one's place in routeHeap (-1 = not in it, -2 = done)
uint16_t roomCost[CELL_SIZE];                 // one room's search: cost to each square...
int8_t roomFrom[CELL_SIZE];                   // ...and the square it came from
bool roomAwake[NUM_CELLS];                    // a room only runs while a player is in it

Mover movers[NUM_MOVERS > 0 ? NUM_MOVERS : 1];   // sized to the level (see countMovers() in level.h)
int numMovers = 0;
Shot shots[MAX_SHOTS];
Player players[MAX_PLAYERS];

int startCell, startX, startY;                // where the 'u' is
bool worldReset;                              // everyone died this frame: stop what you're doing
Screen idleScreen;                            // what the device shows when nobody has joined
unsigned long lastFrame, lastMoverStep;

// Textures
int flicker[CELL_SIZE];                       // per-square fire brightness, 0..40
int ghostFlicker = 20;
int lightningIdx = 0;
bool emeraldDark[CELL_SIZE];                  // which of the two emerald shades each square shows
unsigned long emeraldFlipAt[CELL_SIZE];
int glintDiag = -1;                           // which diagonal is glinting (-1 = none)
unsigned long lastGlint;

// =====================================================================
// Contents (everything below, in order)
// =====================================================================
// Power-ups
void collectPowerup(Player& p);
void givePowerUp(Player& p, PowerUp power, bool announce);
const char* powerUpName(PowerUp power);
const PowerUpSpot* powerUpAt(int cell, int x, int y);
// World
void resetWorld();
void resetPlayer(Player& p);
void spawnPlayer(Player& p);
void updateRooms();
void resetIfEmpty();
// Squares
char& tileAt(int cell, int x, int y);
bool inBounds(int x, int y);
int findCell(int cx, int cy);
bool moverAt(int cell, int x, int y);
Player* playerAt(int cell, int x, int y);
char seenAt(const Player& viewer, int cell, int x, int y);
unsigned long& actTimer(int cell, int i);
bool walkable(int cell, int x, int y);
Player* shieldAt(int cell, int x, int y);
bool inWorld(const Player& p);
bool canBeHit(const Player& p);
int sign(int v);
// Input
void buttonEvent(Player& p, int button, bool down);
int buttonDir(int button);
void onPress(Player& p, int button);
void onRelease(Player& p, int button);
void pressAction(Player& p, int button);
void releaseB(Player& p);
void pressDirection(Player& p, int dir, bool aSwings = true);   // aSwings: see pressDirection()
bool steerShots(Player& p, int dir);
int heldDirection(Player& p);
void updatePlayer(Player& p);
int playersInGame();
// Player
void step(Player& p, int dir);
void movePlayer(Player& p, int dir);
void placePlayer(Player& p, int cell, int x, int y);
void stepOn(Player& p);
void hurtPlayer(Player& p, int damage, bool evenIfFlashing = false);   // see hurtPlayer()
void killPlayer(Player& p);
void raiseShield(Player& p);
void pointShield(Player& p);
void shieldHit(Player& p);
void knockBack(Player& p);
void dropBelongings(Player& p);
Pile* pileAt(int cell, int i);
bool pileHas(const Pile& pile, int item);
void takePile(Player& p, Pile& pile);
int score(const Player& p);
// Ghost
void startGhost(Player& p);
void endGhost(Player& p, bool teleport);
void killGhost(Player& p);
void moveGhost(Player& p, int dir);
// Melee
void startSwing(Player& p);
bool swingSquare(const Player& p, int step, int& x, int& y);
bool swordOn(const Player& p, int x, int y);
void updateSwing(Player& p);
void swingHits(Player& p, int x, int y);
// Enemies
void damageEnemy(int cell, int x, int y, int damage);
void updateEnemies(int cell);
int dirTowards(int x, int y, int tx, int ty);
bool shootAtLinedUp(int cell, int i, bool seesGhosts, bool ignoresGhosting);
bool clearShot(int cell, int x, int y, int tx, int ty);
bool anyoneLinedUp(int cell, int i);
bool fireEveryWay(int cell, int i);
bool chase(int cell, int i, bool ignoresGhosting);
bool ghostInRoom(int cell);
bool guardShielded(int cell);
void alertGuards(int cell);
void updateGuards(int cell);
void spreadPink(int cell);
// Hunters ('b')
Hunter* hunterAt(int cell, int x, int y);
void updateHunters();
void updateHunter(Hunter& h);
Player* hunterTarget(const Hunter& h);
void besideTarget(const Player& p, bool goal[CELL_SIZE]);
bool planStep(Hunter& h, int goalCell, const bool goal[CELL_SIZE], int& stepCell, int& stepSquare);
bool findRoute(Hunter& h, int goalCell, const bool goal[CELL_SIZE]);
bool followRoute(const Hunter& h, const bool goal[CELL_SIZE], int& stepCell, int& stepSquare);
void startSweep(Hunter& h);
int hunterCost(int cell, int i);
void searchRoom(int cell, int from);
void predictMovers(int cell, int ticks, uint8_t danger[CELL_SIZE]);
int moverTicksWithin(unsigned long ms);
bool hunterTryStep(Hunter& h, int cell, int square, unsigned long interval);
bool hunterDodge(Hunter& h);
bool shotComing(int cell, int x, int y, int range);
void hunterShoot(Hunter& h);
void hurtHunter(Hunter& h, int damage);
bool pushHunter(Hunter& h, int dx, int dy);
bool pinkCanSpreadTo(int cell, int i);
void moveEnemy(int cell, int from, int to);
// Moving walls
void updateMovers(int cell);
void stepMover(Mover& m);
bool pushEnemy(int cell, int x, int y, int dx, int dy);
bool pushPlayer(Player& p, int dx, int dy);
// Projectiles
void fireShot(int cell, int x, int y, int dx, int dy, int kind, int fromTile, int byPlayer);
void clearShots(int cell);
void moveShots();
void shotHitsTile(Shot& s, char& t);
void shotHitsPeople(Shot& s);
void checkShots(int cell);
// Screens
void showText(Player& p, const char* text, bool thenHealth);
void showPicture(Player& p, const char* const* picture);
void pauseInput(Player& p);
void setText(Screen& s, const char* text, bool thenHealth);
void pressOnScreen(Player& p, int button);
void updateScreen(Player* p, Screen& s);
// Textures and drawing
int flickerStep(int level);
void updateTextures();
uint32_t dim(const uint8_t rgb[3], int level);
uint32_t darker(uint32_t c);
uint32_t fireColor(int x, int y);
uint32_t lightningColor();
uint32_t emeraldColor(int x, int y);
uint32_t tileColor(char t, int x, int y);
uint32_t pileColor(const Pile& pile);
void drawRoom(const Player& viewer, uint32_t out[CELL_SIZE]);
void drawScreen(const Player* viewer, const Screen& s, uint32_t out[CELL_SIZE]);
void drawScores(const Player& viewer, uint32_t out[CELL_SIZE]);
void drawGlyph(uint32_t out[CELL_SIZE], char c, uint32_t color);
const Glyph* findGlyph(char c);
// Sound
void playSound(SoundPlayer& s, const Note* notes, int len);
void playInRoom(int cell, const Note* notes, int len);
[[maybe_unused]] void playSong(SoundPlayer& s, const Note* notes, int len);   // used by PLAY_SONG
void updateSound(SoundPlayer& s);

}  // namespace (private part continues after the public functions)

#ifdef GAMBESON_TEST
#include "test_player.h"   // written by Gambeson Level Maker's test tool: defines applyTestPlayer()
#endif

// =====================================================================
// Talking to the sketch (see game.h)
// =====================================================================
void gameSetup() {
  for (int i = 0; i < CELL_SIZE; i++) flicker[i] = random(10, 31);
  setText(idleScreen, "MOVE", false);
  resetWorld();
}

bool gameUpdate() {
  for (Player& p : players) {
    if (p.inUse) updateSound(p.sound);
  }
  if (millis() - lastFrame < FRAME_MS) return false;
  lastFrame = millis();
  worldReset = false;

  updateTextures();
  updateScreen(nullptr, idleScreen);
  for (Player& p : players) {
    if (p.inUse) updatePlayer(p);
  }
  updateRooms();

  bool moversDue = millis() - lastMoverStep >= MOVER_STEP_MS;
  if (moversDue) lastMoverStep = millis();
  for (int c = 0; c < NUM_CELLS && !worldReset; c++) {
    if (!roomAwake[c]) continue;
    if (moversDue) updateMovers(c);
    if (!worldReset) updateEnemies(c);
  }
  if (!worldReset) updateHunters();
  if (!worldReset) moveShots();
  return true;
}

int addPlayer() {
  for (int id = 0; id < MAX_PLAYERS; id++) {
    Player& p = players[id];
    if (p.inUse) continue;
    p = Player();
    p.inUse = true;
    p.id = id;
    resetPlayer(p);
    showText(p, "MOVE", false);
    return id;
  }
  return -1;
}

void removePlayer(int id) {
  if (id < 0 || id >= MAX_PLAYERS || !players[id].inUse) return;
  if (inWorld(players[id])) dropBelongings(players[id]);   // so nothing is lost to everyone else
  players[id].inUse = false;
  for (Shot& s : shots) {                 // the next player to get this id shouldn't inherit these
    if (s.byPlayer == id) s.byPlayer = -1;
  }
  resetIfEmpty();
}

void playerButton(int id, int button, bool down) {
  if (id < 0 || id >= MAX_PLAYERS || !players[id].inUse) return;
  if (button < 0 || button >= NUM_BUTTONS) return;
  buttonEvent(players[id], button, down);
}

int firstPlayer() {
  for (int id = 0; id < MAX_PLAYERS; id++) {
    if (players[id].inUse) return id;
  }
  return -1;
}

void viewPixels(int id, uint32_t pixels[CELL_SIZE]) {
  if (id < 0 || id >= MAX_PLAYERS || !players[id].inUse) {
    drawScreen(nullptr, idleScreen, pixels);
    return;
  }
  const Player& p = players[id];
  if (p.screen.mode != SCR_PLAY) drawScreen(&p, p.screen, pixels);
  else drawRoom(p, pixels);
}

int viewSound(int id) {
  if (id < 0 || id >= MAX_PLAYERS || !players[id].inUse) return 0;
  return players[id].sound.output;
}

namespace {

// =====================================================================
// Power-ups: what each kind of '9' does. Which '9' gives which one is set
// in Gambeson Level Maker, and stored in the POWER_UPS list in level.h.
// =====================================================================
void collectPowerup(Player& p) {
  const PowerUpSpot* spot = powerUpAt(p.cell, p.x, p.y);
  if (spot) givePowerUp(p, spot->power, true);
}

// What each power-up is called on screen
const char* powerUpName(PowerUp power) {
  switch (power) {
    case POWER_BLAST:      return "BLAST";
    case POWER_LUNGE:      return "LUNGE";
    case POWER_AEGIS:      return "AEGIS";
    case POWER_LIGHTNING:  return "LIGHTNING";
    case POWER_RUN:        return "RUN";
    case POWER_C:          return "C";
    case POWER_IMMACULACY: return "IMMACULACY";
  }
  return "";
}

// What each power-up does. announce: show its name (and pause the player).
void givePowerUp(Player& p, PowerUp power, bool announce) {
  switch (power) {
    case POWER_BLAST:                 // letting go of B fires a shot
      p.up.blast = true;
      break;
    case POWER_LUNGE:                 // A while holding a direction steps, then swings
      p.up.lunge = true;
      break;
    case POWER_AEGIS:                 // B raises your shield instantly
      p.up.aegis = true;
      break;
    case POWER_LIGHTNING:             // let go of B after your shield is up to fire a lightning
      p.up.lightning = true;          // shot. While it's out, arrows steer it.
      break;
    case POWER_RUN:                   // hold a direction to run
      p.up.run = true;
      break;
    case POWER_C:                     // press A + B together to send out a ghost
      p.up.ghost = true;
      break;
    case POWER_IMMACULACY:            // +1 max health, and heals you fully
      if (p.maxHp < MAX_HP) p.maxHp++;
      break;
  }
  if (announce) showText(p, powerUpName(power), power == POWER_IMMACULACY);
}

// Which power-up the '9' on this square gives, or null if it isn't in POWER_UPS
const PowerUpSpot* powerUpAt(int cell, int x, int y) {
  for (const PowerUpSpot& spot : POWER_UPS) {
    if (spot.cellX == LEVEL[cell].x && spot.cellY == LEVEL[cell].y && spot.x == x && spot.y == y) return &spot;
  }
  return nullptr;
}

// =====================================================================
// World
// =====================================================================
// Reloads every room from LEVEL (happens when nobody is left in the world)
void resetWorld() {
  numMovers = 0;
  numHunters = 0;
  int pickupCount = 0;
  for (int c = 0; c < NUM_CELLS; c++) {
    roomAwake[c] = false;
    roomSlot[c] = -1;
    guardFrom[c] = guardUntil[c] = 0;
    for (int i = 0; i < CELL_SIZE; i++) {
      char t = LEVEL[c].map[i];
      int x = i % WIDTH, y = i / WIDTH;
      if (t == T_PLAYER) {
        startCell = c; startX = x; startY = y;
        t = T_EMPTY;
      }
      if (isMover(t)) {
        bool horizontal = (t == T_MOVER_X || t == T_PHASER_X);
        bool phases = (t == T_PHASER_X || t == T_PHASER_Y);
        int dx = horizontal ? 1 : 0, dy = horizontal ? 0 : -1;
        movers[numMovers++] = { c, x, y, dx, dy, phases, x, y, dx, dy };
        t = T_EMPTY;
      }
      pickupId[c][i] = 0;
      if (isPickup(t)) {
        pickupKind[pickupCount] = t;
        pickupCell[pickupCount] = c;
        pickupSquare[pickupCount] = i;
        pickupId[c][i] = ++pickupCount;
        t = T_EMPTY;
      }
      if (t == T_HUNTER) {               // a 'b': it moves on its own, so the square is just floor
        Hunter& h = hunters[numHunters++];
        h = Hunter();
        h.alive = true;
        h.cell = c;
        h.x = i % WIDTH;
        h.y = i / WIDTH;
        h.hp = HUNTER_HP;
        h.routeExit = -2;
        t = T_EMPTY;
      }
      tiles[c][i] = t;
      enemyHp[c][i] = hasHealth(t) ? ENEMY_HP : 0;
    }
  }
  int n = 0;                              // the entrances, in the same order as countEntrances()
  for (int c = 0; c < NUM_CELLS; c++) {
    for (int side = 0; side < 4; side++) {
      int other = levelCell(LEVEL[c].x + SIDE_DX[side], LEVEL[c].y + SIDE_DY[side]);
      if (other < 0) continue;
      for (int k = 0; k < WIDTH; k++) {
        int here = edgeSquare(side, k), there = edgeSquare((side + 2) % 4, k);
        if (!everPassable(LEVEL[c].map[here]) || !everPassable(LEVEL[other].map[there])) continue;
        entrances[n++] = {(int16_t)c, (uint8_t)here, (int16_t)(other * CELL_SIZE + there)};   // across: fixed below
      }
    }
  }
  for (int e = 0; e < NUM_ENTRANCES; e++) {   // across: which entrance is on the other side
    int other = entrances[e].across / CELL_SIZE, there = entrances[e].across % CELL_SIZE;
    for (int f = 0; f < NUM_ENTRANCES; f++) {
      if (entrances[f].cell == other && entrances[f].square == there) entrances[e].across = f;
    }
  }
  clearShots(-1);
  for (Pile& pile : piles) pile.active = false;
  for (Player& p : players) {             // everything comes back, for everyone
    for (bool& taken : p.up.taken) taken = false;
  }
  worldReset = true;
}

// Clears everything a player had, and takes them out of the world
void resetPlayer(Player& p) {
  p.spawned = false;
  p.faceX = 1; p.faceY = 0;
  p.hp = p.maxHp = START_HP;
  p.keys = 0;
  Upgrades fresh = {};                    // they keep which squares they've used up
  memcpy(fresh.taken, p.up.taken, sizeof(fresh.taken));
  p.up = fresh;
  p.shielded = p.bArmed = p.ghost = p.swinging = false;
  p.hurtAt = millis() - HURT_MS;
  p.sound.song = nullptr;
  p.in.heldDir = -1;
  p.in.running = false;
  p.in.pending[BTN_A] = p.in.pending[BTN_B] = false;
}

// Puts a player in the first room, on the free square closest to the 'u'
void spawnPlayer(Player& p) {
  p.cell = startCell;
  p.x = startX;
  p.y = startY;
  for (int dist = 0; dist < WIDTH + HEIGHT; dist++) {
    for (int i = 0; i < CELL_SIZE; i++) {
      int x = i % WIDTH, y = i / WIDTH;
      if (abs(x - startX) + abs(y - startY) != dist) continue;
      if (walkable(startCell, x, y) && tileAt(startCell, x, y) == T_EMPTY && !pickupId[startCell][i] && !pileAt(startCell, i)) {
        p.x = x;
        p.y = y;
        dist = WIDTH + HEIGHT;            // found a spot: stop looking
        break;
      }
    }
  }
  p.spawned = true;
  p.hasPrev = false;
#ifdef GAMBESON_TEST
  applyTestPlayer(p);                     // the Level Maker's test tool: the player you chose
#endif
  // PLAY_SONG(p, SONG_MAIN);             // uncomment for background music
}

// A room runs while someone is in it. Entering an empty room gives you one
// fire cycle before its enemies act. When the last player leaves, its shots
// vanish and its moving walls go back to where they started.
void updateRooms() {
  bool someone[NUM_CELLS] = {};
  for (Player& p : players) {
    if (inWorld(p)) someone[p.cell] = true;
  }
  for (int k = 0; k < numHunters; k++) {  // an awake 'b' keeps its room going
    if (hunters[k].alive && hunters[k].awake) someone[hunters[k].cell] = true;
  }
  for (int c = 0; c < NUM_CELLS; c++) {
    if (someone[c] && !roomAwake[c]) {   // waking up: borrow a free set of enemy timers
      bool used[MAX_AWAKE] = {};
      for (int other = 0; other < NUM_CELLS; other++) {
        if (roomSlot[other] >= 0) used[roomSlot[other]] = true;
      }
      for (int slot = 0; slot < MAX_AWAKE; slot++) {
        if (!used[slot]) {
          roomSlot[c] = slot;
          break;
        }
      }
      for (int i = 0; i < CELL_SIZE; i++) actTimer(c, i) = millis();
      pinkSpreadAt[roomSlot[c]] = millis() + PINK_SPREAD_MS;
    }
    if (!someone[c] && roomAwake[c]) {
      roomSlot[c] = -1;                   // going to sleep: give the timers back
      clearShots(c);
      for (int i = 0; i < numMovers; i++) {
        Mover& m = movers[i];
        if (m.cell != c) continue;
        m.x = m.startX;  m.y = m.startY;
        m.dx = m.startDx; m.dy = m.startDy;
      }
    }
    roomAwake[c] = someone[c];
  }
}

// The world resets once nobody is left in it
void resetIfEmpty() {
  for (Player& p : players) {
    if (inWorld(p)) return;
  }
  resetWorld();
}

// =====================================================================
// Squares
// =====================================================================
char& tileAt(int cell, int x, int y) { return tiles[cell][y * WIDTH + x]; }

bool inBounds(int x, int y) { return x >= 0 && x < WIDTH && y >= 0 && y < HEIGHT; }

int findCell(int cx, int cy) {
  for (int i = 0; i < NUM_CELLS; i++) {
    if (LEVEL[i].x == cx && LEVEL[i].y == cy) return i;
  }
  return -1;
}

bool moverAt(int cell, int x, int y) {
  for (int i = 0; i < numMovers; i++) {
    if (movers[i].cell == cell && movers[i].x == x && movers[i].y == y) return true;
  }
  return false;
}

Player* playerAt(int cell, int x, int y) {
  for (Player& p : players) {
    if (inWorld(p) && p.cell == cell && p.x == x && p.y == y) return &p;
  }
  return nullptr;
}

// What a player sees on a square: the tile, or on empty floor, a '9' or '8' they haven't taken
char seenAt(const Player& viewer, int cell, int x, int y) {
  int i = y * WIDTH + x;
  int id = pickupId[cell][i];
  if (tiles[cell][i] == T_EMPTY && id && !viewer.up.taken[id - 1]) return pickupKind[id - 1];
  return tiles[cell][i];
}

// An enemy's timer (see lastAct). A sleeping room's enemies never act, so a
// placeholder stands in for theirs.
unsigned long& actTimer(int cell, int i) {
  static unsigned long asleep;
  return roomSlot[cell] >= 0 ? lastAct[roomSlot[cell]][i] : asleep;
}

// Can a player step onto this square?
bool walkable(int cell, int x, int y) {
  return !blocks(tileAt(cell, x, y)) && !moverAt(cell, x, y) && !playerAt(cell, x, y) && !shieldAt(cell, x, y)
         && !hunterAt(cell, x, y);
}

// Whose shield (if anyone's) is on this square. While your sword passes over
// your shield's square, the shield pulls back out of its way.
Player* shieldAt(int cell, int x, int y) {
  for (Player& p : players) {
    if (inWorld(p) && p.shielded && p.shieldShown && p.cell == cell && p.shieldX == x && p.shieldY == y
        && !swordOn(p, x, y)) return &p;      // your own sword passing over it: it's out of the way for that moment
  }
  return nullptr;
}

// In the world (not on the title or death screen)
bool inWorld(const Player& p) { return p.inUse && p.spawned; }

// In the world and not paused on a text screen
bool canBeHit(const Player& p) { return inWorld(p) && p.screen.mode == SCR_PLAY; }

int sign(int v) { return (v > 0) - (v < 0); }

// =====================================================================
// Input
// =====================================================================
void buttonEvent(Player& p, int button, bool down) {
  if (p.in.held[button] == down) return;  // not a change
  p.in.held[button] = down;
  if (down) {
    p.in.pressedAt[button] = millis();
    onPress(p, button);
  } else {
    onRelease(p, button);
  }
}

int buttonDir(int button) {
  for (int d = 0; d < 4; d++) {
    if (DIR_BUTTON[d] == button) return d;
  }
  return -1;
}

void onPress(Player& p, int button) {
  if (p.screen.mode != SCR_PLAY) {
    pressOnScreen(p, button);
    return;
  }
  int dir = buttonDir(button);
  if (dir >= 0) {
    pressDirection(p, dir);
    return;
  }
  // A or B. With the C power, wait a moment to see if both are pressed together.
  if (!p.up.ghost) {
    pressAction(p, button);
    return;
  }
  int other = (button == BTN_A) ? BTN_B : BTN_A;
  if (p.in.pending[other]) {
    p.in.pending[other] = false;
    if (p.ghost) endGhost(p, true);
    else startGhost(p);
  } else {
    p.in.pending[button] = true;
  }
}

void onRelease(Player& p, int button) {
  if (p.in.swallowRelease[button]) {
    p.in.swallowRelease[button] = false;
    return;
  }
  if (p.screen.mode != SCR_PLAY) return;

  if (button == BTN_B) {
    if (p.in.pending[BTN_B]) {            // a quick tap that was still waiting on the combo
      p.in.pending[BTN_B] = false;
      pressAction(p, BTN_B);
    }
    if (p.bArmed) releaseB(p);
  } else if (p.in.heldDir >= 0 && buttonDir(button) == p.in.heldDir) {
    p.in.heldDir = -1;                    // RUN: letting go stops running
    p.in.running = false;
  }
}

// A or B pressed on its own
void pressAction(Player& p, int button) {
  if (p.ghost) {                          // jump to the ghost and swing
    endGhost(p, true);
    if (canBeHit(p)) startSwing(p);
  } else if (button == BTN_A) {
    int dir = heldDirection(p);           // LUNGE: holding a direction presses it again first
    if (p.up.lunge && dir >= 0) pressDirection(p, dir, false);
    if (canBeHit(p)) startSwing(p);       // the step might have picked up a 9 or killed you
  } else {
    p.bArmed = true;                      // B: start raising your shield
    if (p.up.aegis) raiseShield(p);
    else if (!p.up.blast) PLAY(p, SND_CHARGE);
  }
}

// Letting go of B lowers your shield. If the shield was up and you have
// LIGHTNING, you fire a lightning shot. Otherwise, with BLAST, a normal shot.
void releaseB(Player& p) {
  bool wasShielded = p.shielded;
  p.bArmed = p.shielded = false;
  int kind;
  if (wasShielded && p.up.lightning) kind = SHOT_LIGHTNING;
  else if (p.up.blast)               kind = SHOT_BLAST;
  else return;
  fireShot(p.cell, p.x, p.y, p.faceX, p.faceY, kind, -1, p.id);
  PLAY(p, SND_SHOOT);
  alertGuards(p.cell);
}

// A direction. aSwings: holding A turns it into a swing that way (with B held
// too, the shield then goes that way, once the sword's past). LUNGE presses the
// held direction for you as A goes down, and that one is a real step.
void pressDirection(Player& p, int dir, bool aSwings) {
  if (p.up.lightning && steerShots(p, dir)) return;   // LIGHTNING: steer instead of moving
  if (aSwings && p.in.held[BTN_A]) {     // holding A: swing that way instead of moving
    p.faceX = DIRS[dir][0];
    p.faceY = DIRS[dir][1];
    startSwing(p);
    if (p.shielded) {                     // holding B too: the shield goes to that side once the sword's done with it
      p.shieldShown = false;
      p.shieldWaiting = true;
    }
    return;
  }
  if (p.bArmed) {                         // holding B: turn instead of moving
    p.faceX = DIRS[dir][0];
    p.faceY = DIRS[dir][1];
    if (p.shielded) pointShield(p);       // the shield goes to the square you're facing
    return;
  }
  step(p, dir);
  if (p.up.run && p.in.heldDir != dir) {  // RUN: keep holding to start running
    p.in.heldDir = dir;
    p.in.running = false;
  }
}

// Points your lightning shots in a new direction. Returns false if none are out.
bool steerShots(Player& p, int dir) {
  bool any = false;
  for (Shot& s : shots) {
    if (s.active && s.kind == SHOT_LIGHTNING && s.byPlayer == p.id) {
      s.dx = DIRS[dir][0];
      s.dy = DIRS[dir][1];
      any = true;
    }
  }
  return any;
}

// The direction button being held, or -1. If several are held, the newest one.
int heldDirection(Player& p) {
  int best = -1;
  for (int d = 0; d < 4; d++) {
    int b = DIR_BUTTON[d];
    if (p.in.held[b] && (best < 0 || p.in.pressedAt[b] > p.in.pressedAt[DIR_BUTTON[best]])) best = d;
  }
  return best;
}

int playersInGame() {
  int n = 0;
  for (Player& p : players) {
    if (p.inUse) n++;
  }
  return n;
}

// Everything about a player that runs on a timer
void updatePlayer(Player& p) {
  if (p.screen.mode != SCR_PLAY) {
    updateScreen(&p, p.screen);
    return;
  }
  if (!inWorld(p)) return;
  unsigned long now = millis();

  // An A or B press resolves once it's clear the other button isn't coming
  for (int b = BTN_A; b <= BTN_B && canBeHit(p); b++) {
    if (p.in.pending[b] && now - p.in.pressedAt[b] >= COMBO_MS) {
      p.in.pending[b] = false;
      pressAction(p, b);
    }
  }
  // A shield waiting for the sword (see pressDirection): out the moment the
  // swing's done with the square in front (the middle of its sweep)
  if (p.shieldWaiting) {
    int step = (now - p.swingStart) / MELEE_FLASH_MS;
    if (!p.shielded) p.shieldWaiting = false;
    else if (!p.swinging || step > (p.swingLength - 1) / 2) {
      p.shieldWaiting = false;
      pointShield(p);
    }
  }

  // Holding B long enough raises the shield until you let go (or it breaks)
  if (p.bArmed && !p.shielded && now - p.in.pressedAt[BTN_B] >= HOLD_MS) raiseShield(p);
  // RUN: after holding a direction for RUN_HOLD_MS, keep moving until released
  if (p.in.heldDir >= 0 && canBeHit(p)) {
    if (!p.in.running && now - p.in.pressedAt[DIR_BUTTON[p.in.heldDir]] >= RUN_HOLD_MS) {
      p.in.running = true;
      p.in.lastRunStep = now - RUN_STEP_MS;
    }
    if (p.in.running && now - p.in.lastRunStep >= RUN_STEP_MS) {
      p.in.lastRunStep = now;
      step(p, p.in.heldDir);
    }
  }
  if (canBeHit(p)) updateSwing(p);
}

// =====================================================================
// Player
// =====================================================================
// Moves you (or your ghost) one square
void step(Player& p, int dir) {
  if (p.ghost) moveGhost(p, dir);
  else movePlayer(p, dir);
}

void movePlayer(Player& p, int dir) {
  int dx = DIRS[dir][0], dy = DIRS[dir][1];
  p.faceX = dx;
  p.faceY = dy;
  int cell = p.cell, x = p.x + dx, y = p.y + dy;
  if (!inBounds(x, y)) {                  // walking off the edge
    cell = findCell(LEVEL[p.cell].x + dx, LEVEL[p.cell].y + dy);
    if (cell < 0) return;
    x = (x + WIDTH) % WIDTH;
    y = (y + HEIGHT) % HEIGHT;
  }
  char& t = tileAt(cell, x, y);
  if (t == T_KEY_DOOR && p.keys > 0) {    // walking into a key door uses a key, and you go through
    p.keys--;
    t = T_EMPTY;
    PLAY_IN(cell, SND_DOOR);
  }
  if (walkable(cell, x, y)) placePlayer(p, cell, x, y);
}

// Puts a player on a square, possibly in another room, and handles what's there
void placePlayer(Player& p, int cell, int x, int y) {
  bool newRoom = (cell != p.cell);
  if (newRoom) p.ghost = false;           // a ghost can't follow you out of its room
  p.shielded = false;                     // moving (or being pushed) takes your shield down
  p.hasPrev = true;                       // remember where you were, for knockback
  p.prevCell = p.cell;
  p.prevX = p.x;
  p.prevY = p.y;
  p.cell = cell;
  p.x = x;
  p.y = y;
  if (newRoom) PLAY(p, SND_EDGE);
  else PLAY(p, SND_MOVE);
  stepOn(p);
  if (inWorld(p)) checkShots(cell);
}

// Handles whatever is on the square you're standing on
void stepOn(Player& p) {
  char& t = tileAt(p.cell, p.x, p.y);
  if (t == T_FIRE) {
    killPlayer(p);
    return;
  }
  if (isButton(t)) {
    char door = t - 'i' + 'I';            // button 'i' opens every 'I' door in the room, etc.
    for (int i = 0; i < CELL_SIZE; i++) {
      if (tiles[p.cell][i] == door) tiles[p.cell][i] = T_EMPTY;
    }
    t = T_EMPTY;
    PLAY_IN(p.cell, SND_DOOR);
  } else if (t == T_KEY) {
    p.keys++;
    t = T_EMPTY;
    PLAY(p, SND_PICKUP);
  }
  int i = p.y * WIDTH + p.x;
  Pile* pile = pileAt(p.cell, i);
  if (pile) {
    takePile(p, *pile);
    return;
  }
  int id = pickupId[p.cell][i];
  if (id && !p.up.taken[id - 1]) {
    p.up.taken[id - 1] = p.up.holding[id - 1] = true;   // gone for this player only
    PLAY(p, SND_PICKUP);
    if (pickupKind[id - 1] == T_POWERUP) {
      p.up.nines++;
      collectPowerup(p);
    } else {
      p.up.swords++;
      showPicture(p, SWORD_ICON);
    }
  }
}

// Loses health, unless your shield is on your own square. Fire and moving walls
// call killPlayer() instead.
void hurtPlayer(Player& p, int damage, bool evenIfFlashing) {
  if (!canBeHit(p) || (!evenIfFlashing && millis() - p.hurtAt < HURT_MS)) return;
  if (shieldAt(p.cell, p.x, p.y) == &p) {   // your shield is on you: it takes the hit
    shieldHit(p);
    return;
  }
  p.hurtAt = millis();
  p.hp -= damage;
  if (p.hp <= 0) killPlayer(p);
  else PLAY(p, SND_HURT);
}

// You go to the death screen to respawn. If others play on, you drop your keys,
// '9's, and '8's in a pile. If not, the whole world (you included) resets.
void killPlayer(Player& p) {
  p.lastScore = score(p);
  p.deaths++;
  for (Player& other : players) {
    if (&other != &p && inWorld(other)) {
      dropBelongings(p);
      break;
    }
  }
  resetPlayer(p);
  PLAY(p, SND_DIE);
  showText(p, "MOVE", false);
  p.screen.mode = SCR_DEAD;
  resetIfEmpty();
}

// Leaves your keys and the '9's and '8's you're carrying in one pile where you
// are, or on the nearest open floor if you're standing on something (like fire)
void dropBelongings(Player& p) {
  bool carrying = false;
  for (bool held : p.up.holding) carrying = carrying || held;
  if (p.keys <= 0 && !carrying) return;
  for (int dist = 0; dist < WIDTH + HEIGHT; dist++) {
    for (int i = 0; i < CELL_SIZE; i++) {
      int x = i % WIDTH, y = i / WIDTH;
      if (abs(x - p.x) + abs(y - p.y) != dist || tiles[p.cell][i] != T_EMPTY || pileAt(p.cell, i)) continue;
      Pile* pile = &piles[0];             // a free pile, or else the oldest one
      for (Pile& other : piles) {
        if (!other.active) {
          pile = &other;
          break;
        }
        if (other.made < pile->made) pile = &other;
      }
      *pile = Pile();
      pile->active = true;
      pile->cell = p.cell;
      pile->square = i;
      pile->keys = p.keys;
      pile->made = millis();
      for (int item = 0; item < NUM_PICKUPS; item++) {
        if (p.up.holding[item]) pile->items[item / 8] |= 1 << (item % 8);
      }
      p.keys = 0;
      return;
    }
  }
}

Pile* pileAt(int cell, int i) {
  for (Pile& pile : piles) {
    if (pile.active && pile.cell == cell && pile.square == i) return &pile;
  }
  return nullptr;
}

bool pileHas(const Pile& pile, int item) { return pile.items[item / 8] & (1 << (item % 8)); }

// Picking up a pile gives you everything in it. The names of any power-ups scroll by.
void takePile(Player& p, Pile& pile) {
  pile.active = false;
  p.keys += pile.keys;
  char names[128] = "";
  bool immaculacy = false, sword = false;
  for (int item = 0; item < NUM_PICKUPS; item++) {
    if (!pileHas(pile, item)) continue;
    p.up.taken[item] = p.up.holding[item] = true;
    if (pickupKind[item] == T_SWORD) {
      p.up.swords++;
      sword = true;
      continue;
    }
    p.up.nines++;
    const PowerUpSpot* spot = powerUpAt(pickupCell[item], pickupSquare[item] % WIDTH, pickupSquare[item] / WIDTH);
    if (!spot) continue;
    givePowerUp(p, spot->power, false);
    immaculacy = immaculacy || spot->power == POWER_IMMACULACY;
    if (names[0]) strncat(names, " ", sizeof(names) - strlen(names) - 1);
    strncat(names, powerUpName(spot->power), sizeof(names) - strlen(names) - 1);
  }
  PLAY(p, SND_PICKUP);
  if (names[0]) showText(p, names, immaculacy);
  else if (sword) showPicture(p, SWORD_ICON);
}

// The scoreboard's number: '9's and '8's you're holding, minus your deaths
int score(const Player& p) {
  return p.up.nines + p.up.swords - p.deaths;
}

// =====================================================================
// Shield (B): a block that starts on your own square
// =====================================================================
// Raised, it covers you from every side. Pressing a direction while holding B
// points it at the square that way (pushing an enemy there, see pointShield).
// If that square is blocked, the shield stays raised but hidden, and shows up
// again as soon as you point it somewhere open: you never have to raise it again.
void raiseShield(Player& p) {
  p.shielded = p.shieldShown = true;
  p.shieldWaiting = false;                // a fresh shield: nothing left over from an earlier swing
  p.shieldX = p.x;
  p.shieldY = p.y;
  p.shieldHits = 0;
  PLAY(p, SND_SHIELD);
}

// Pointed at an enemy, the shield pushes it one square straight away from you,
// then takes its place. If it can't be pushed (something behind it), it takes
// SHIELD_DAMAGE instead, and the shield stays hidden. Either way, that costs the
// shield a hit, like being attacked. Silver enemies can't be pushed or hurt, and
// cost nothing.
void pointShield(Player& p) {
  int x = p.x + p.faceX, y = p.y + p.faceY;
  p.shieldShown = false;
  if (!inBounds(x, y) || moverAt(p.cell, x, y) || playerAt(p.cell, x, y) || shieldAt(p.cell, x, y)) return;
  char t = tileAt(p.cell, x, y);
  Hunter* h = hunterAt(p.cell, x, y);
  bool pushed = false;
  if (h) {
    if (!pushHunter(*h, p.faceX, p.faceY)) {
      hurtHunter(*h, SHIELD_DAMAGE);
      shieldHit(p);
      return;
    }
    pushed = true;
  } else if (isEnemy(t)) {
    bool silver = (t == T_SILVER) || (t == T_GUARD && guardShielded(p.cell));
    int bx = x + p.faceX, by = y + p.faceY;
    bool roomBehind = inBounds(bx, by) && tileAt(p.cell, bx, by) == T_EMPTY && !moverAt(p.cell, bx, by)
                      && !playerAt(p.cell, bx, by) && !shieldAt(p.cell, bx, by) && !pileAt(p.cell, by * WIDTH + bx)
                      && !hunterAt(p.cell, bx, by);
    if (silver || !roomBehind) {
      if (silver) return;
      damageEnemy(p.cell, x, y, SHIELD_DAMAGE);
      shieldHit(p);                       // hurting it costs the shield a hit too
      return;
    }
    moveEnemy(p.cell, y * WIDTH + x, by * WIDTH + bx);
    pushed = true;
  } else if (t != T_EMPTY) {
    return;
  }
  p.shieldShown = true;
  p.shieldX = x;
  p.shieldY = y;
  if (pushed) shieldHit(p);               // a push costs the shield a hit, like being attacked
}

// Something hit your shield. After SHIELD_BREAK_HITS hits it breaks, and you're
// knocked back to the square you were on before this one.
void shieldHit(Player& p) {
  PLAY(p, SND_BLOCK);
  if (++p.shieldHits < SHIELD_BREAK_HITS) return;
  p.shielded = false;
  p.bArmed = false;                       // let go of B to raise a new one
  PLAY(p, SND_HURT);
  knockBack(p);
}

// Not if you teleported here, or if someone or something is on that square now
void knockBack(Player& p) {
  if (!p.hasPrev || !walkable(p.prevCell, p.prevX, p.prevY)) return;
  placePlayer(p, p.prevCell, p.prevX, p.prevY);
}

// =====================================================================
// Ghost (C power)
// =====================================================================
void startGhost(Player& p) {
  p.ghost = true;
  p.ghostX = p.x;
  p.ghostY = p.y;
  p.ghostMoves = 0;
  PLAY(p, SND_GHOST);
}

// Teleporting only works if nobody else is standing where the ghost is
void endGhost(Player& p, bool teleport) {
  if (!p.ghost) return;
  p.ghost = false;
  Player* there = playerAt(p.cell, p.ghostX, p.ghostY);
  if (!teleport || (there && there != &p)) return;
  p.x = p.ghostX;
  p.y = p.ghostY;
  p.hasPrev = false;                      // teleported: no knockback from here
  PLAY(p, SND_TELEPORT);
  stepOn(p);
  if (inWorld(p)) checkShots(p.cell);
}

void killGhost(Player& p) {
  p.ghost = false;
  PLAY(p, SND_DMG);
}

// The ghost is blocked like you are, but can't leave its room or pick things up
void moveGhost(Player& p, int dir) {
  if (p.ghostMoves >= MAX_GHOST_MOVES) return;
  int x = p.ghostX + DIRS[dir][0], y = p.ghostY + DIRS[dir][1];
  if (!inBounds(x, y) || blocks(tileAt(p.cell, x, y)) || moverAt(p.cell, x, y)) return;
  Player* there = playerAt(p.cell, x, y);
  if (there && there != &p) return;
  p.ghostX = x;
  p.ghostY = y;
  p.ghostMoves++;
  PLAY(p, SND_MOVE);
  if (tileAt(p.cell, x, y) == T_FIRE) killGhost(p);
  else checkShots(p.cell);
}

// =====================================================================
// Melee (A). How much the swing covers depends on the '8's you've collected:
//   none: just the square in front of you
//   one:  your right, front, and left: a half turn counterclockwise
//   two:  the same half turn, with the two front corners too
// =====================================================================
// Steps around the ring of squares (RING is clockwise from up), relative to
// your front: +2 is your right, -2 your left, +1 and -1 the front corners
const int SWING_STEPS[3][5] = { {0}, {2, 0, -2}, {2, 1, 0, -1, -2} };

void startSwing(Player& p) {
  PLAY(p, SND_A);
  p.swingFront = 0;
  for (int r = 0; r < 8; r++) {
    if (RING[r][0] == p.faceX && RING[r][1] == p.faceY) p.swingFront = r;
  }
  p.swingLength = (p.up.swords == 0) ? 1 : (p.up.swords == 1) ? 3 : 5;
  p.swingStart = millis();
  p.swingStep = 0;
  p.swinging = true;
  alertGuards(p.cell);
}

// Where step number 'step' of the swing lands. Returns false if it's off the screen.
bool swingSquare(const Player& p, int step, int& x, int& y) {
  int level = (p.swingLength == 1) ? 0 : (p.swingLength == 3) ? 1 : 2;
  int r = (p.swingFront + SWING_STEPS[level][step] + 8) % 8;
  x = p.x + RING[r][0];
  y = p.y + RING[r][1];
  return inBounds(x, y);
}

// Is the sword on this square right now?
bool swordOn(const Player& p, int x, int y) {
  if (!p.swinging) return false;
  int step = (millis() - p.swingStart) / MELEE_FLASH_MS, sx, sy;
  return step < p.swingLength && swingSquare(p, step, sx, sy) && sx == x && sy == y;
}

// Each square of the swing lands when the white pixel reaches it
void updateSwing(Player& p) {
  if (!p.swinging) return;
  int stepNow = (millis() - p.swingStart) / MELEE_FLASH_MS;
  for (; p.swingStep <= stepNow && p.swingStep < p.swingLength; p.swingStep++) {
    int x, y;
    if (swingSquare(p, p.swingStep, x, y)) swingHits(p, x, y);
    if (worldReset || !canBeHit(p)) return;
  }
  if (stepNow >= p.swingLength) p.swinging = false;
}

// Reflects enemy shots (straight away from you, or on a corner straight back
// the way they came), hurts enemies and other
// players, breaks secret walls. A silver H only takes reflected shots.
void swingHits(Player& p, int x, int y) {
  for (Shot& s : shots) {
    if (!s.active || s.kind != SHOT_ENEMY || s.cell != p.cell || s.x != x || s.y != y) continue;
    int dx = sign(x - p.x), dy = sign(y - p.y);
    if (dx != 0 && dy != 0) {             // a corner: straight back the way it came
      dx = -s.dx;
      dy = -s.dy;
    }
    s.kind = SHOT_REFLECTED;              // now yours, flying straight away from you
    s.byPlayer = p.id;
    s.dx = dx;
    s.dy = dy;
    PLAY(p, SND_REFLECT);
  }
  char& t = tileAt(p.cell, x, y);
  Player* shield = shieldAt(p.cell, x, y);
  if (shield && shield != &p) {           // someone's shield takes the hit
    shieldHit(*shield);
    return;
  }
  Hunter* hunter = hunterAt(p.cell, x, y);
  if (hunter) {
    hurtHunter(*hunter, MELEE_DAMAGE);
  } else if (hasHealth(t) && !(t == T_GUARD && guardShielded(p.cell))) {
    damageEnemy(p.cell, x, y, MELEE_DAMAGE);
  } else if (t == T_SECRET) {
    t = T_EMPTY;
    PLAY_IN(p.cell, SND_SECRET);
  }
  Player* other = playerAt(p.cell, x, y);
  if (other && other != &p) hurtPlayer(*other, PLAYER_DAMAGE);
}

// =====================================================================
// Enemies
// =====================================================================
void damageEnemy(int cell, int x, int y, int damage) {
  int i = y * WIDTH + x;
  enemyHp[cell][i] -= damage;
  if (enemyHp[cell][i] <= 0) tiles[cell][i] = T_EMPTY;
  PLAY_IN(cell, SND_DMG);
}

// Every enemy acts on its own timer:
//   'e' and 'h' shoot at every player lined up with them ('h' also sees ghosts)
//   'E' steps toward the closest player, or hits them if already next to them
//   'H' red: shoots like 'e' if anyone's lined up, otherwise steps like 'E'.
//       silver (shield up): can't move, shoots like 'h'. It never sees players
//       in ghost mode, and keeps its shield up while anyone in the room is one.
//   'p' doesn't act on its own: each room's 'p' spreads together (see spreadPink)
//   'z' fires every open direction, 'Z' does too but only when someone lines up
void updateEnemies(int cell) {
  updateGuards(cell);
  spreadPink(cell);
  unsigned long now = millis();
  for (int i = 0; i < CELL_SIZE && !worldReset; i++) {
    char t = tiles[cell][i];
    bool silverGuard = (t == T_GUARD) && guardShielded(cell);
    unsigned long rate;
    switch (t) {
      case T_ENEMY:
      case T_CHASER:     rate = ENEMY_FIRE_MS;  break;
      case T_SILVER:     rate = SILVER_FIRE_MS; break;
      case T_GUARD:      rate = silverGuard ? SILVER_FIRE_MS : ENEMY_FIRE_MS; break;
      case T_LASER:
      case T_LASER_WAIT: rate = LASER_FIRE_MS;  break;
      default:           continue;
    }
    if (now - actTimer(cell, i) < rate) continue;

    bool acted;
    switch (t) {
      case T_ENEMY:      acted = shootAtLinedUp(cell, i, false, false); break;
      case T_SILVER:     acted = shootAtLinedUp(cell, i, true, false); break;
      case T_CHASER:     acted = chase(cell, i, false); break;
      case T_GUARD:
        if (silverGuard) acted = shootAtLinedUp(cell, i, false, true);
        else             acted = shootAtLinedUp(cell, i, false, true) || chase(cell, i, true);
        break;
      case T_LASER:      acted = fireEveryWay(cell, i); break;
      default:           acted = anyoneLinedUp(cell, i) && fireEveryWay(cell, i); break;   // T_LASER_WAIT
    }
    if (acted) actTimer(cell, i) = now;
  }
}

// Every PINK_SPREAD_MS, a room's 'p' spreads onto 0 to 3 new squares, each one
// next to (up, down, left, or right of) any 'p' in the room, never onto the
// room's border. The same pace however many there are, so it never snowballs.
// Spreading onto a player stops there and hurts them, unless it kills them;
// then it takes the square. A stopped try doesn't use up the player's square, so
// a big spread can hit you more than once (up to 3 damage).
void spreadPink(int cell) {
  if (roomSlot[cell] < 0) return;
  unsigned long& next = pinkSpreadAt[roomSlot[cell]];
  if ((long)(millis() - next) < 0) return;
  next = millis() + PINK_SPREAD_MS;
  int count = random(4);
  for (int n = 0; n < count && !worldReset; n++) {
    int options[CELL_SIZE], k = 0;
    for (int i = 0; i < CELL_SIZE; i++) {
      if (pinkCanSpreadTo(cell, i)) options[k++] = i;
    }
    if (k == 0) return;
    int i = options[random(k)];
    int x = i % WIDTH, y = i / WIDTH;
    Player* p = playerAt(cell, x, y);
    if (p) {
      hurtPlayer(*p, PLAYER_DAMAGE, true);  // every try that's stopped hurts, even right after another
      if (worldReset || (inWorld(*p) && p->cell == cell && p->x == x && p->y == y)) continue;   // still standing there
    }
    for (Player& ghost : players) {      // a ghost there is caught by it
      if (inWorld(ghost) && ghost.ghost && ghost.cell == cell && ghost.ghostX == x && ghost.ghostY == y) killGhost(ghost);
    }
    tiles[cell][i] = T_PINK;
    enemyHp[cell][i] = ENEMY_HP;
  }
}

// Open floor (or a player) next to a 'p', and not on the room's border
bool pinkCanSpreadTo(int cell, int i) {
  int x = i % WIDTH, y = i / WIDTH;
  if (x == 0 || y == 0 || x == WIDTH - 1 || y == HEIGHT - 1) return false;
  if (tiles[cell][i] != T_EMPTY || moverAt(cell, x, y) || pileAt(cell, i) || hunterAt(cell, x, y)) return false;
  Player* shield = shieldAt(cell, x, y);
  if (shield && !(shield->x == x && shield->y == y)) return false;   // a shield held out in front blocks it
  for (int d = 0; d < 4; d++) {
    int nx = x + DIRS[d][0], ny = y + DIRS[d][1];
    if (inBounds(nx, ny) && tileAt(cell, nx, ny) == T_PINK) return true;
  }
  return false;
}

// =====================================================================
// Hunters ('b')
// =====================================================================
// Asleep until a player comes into its room. Then it hunts the nearest player,
// from room to room, for good (its room stays awake around it):
//   you're in another room: it walks there (HUNTER_STEP_MS per step)
//   you're HUNTER_RANGE or more away on either axis: it walks to a square lined
//     up with you, HUNTER_RANGE away, and shoots at you like an 'e'
//   you're closer than that on both axes: it charges (HUNTER_CHARGE_MS per
//     step, bullet speed), and next to you, it sweeps the four squares around
//     it (which also kills any enemy next to it), at most every HUNTER_SWEEP_MS
// Touching someone's shield, it sweeps at the shield too.
// It dodges your shots when it can (see hunterDodge). Its route goes through the
// level's entrances (see planStep). To clear an e,
// E, h, H, or p out of its way it sweeps, and its sweep kills every enemy it
// touches. It never stays where a moving wall is about to be: across a wall's
// path, it dashes at bullet speed.
const uint16_t NO_ROUTE = 0xFFFF;

Hunter* hunterAt(int cell, int x, int y) {
  for (int k = 0; k < numHunters; k++) {
    Hunter& h = hunters[k];
    if (h.alive && h.cell == cell && h.x == x && h.y == y) return &h;
  }
  return nullptr;
}

void updateHunters() {
  for (int k = 0; k < numHunters && !worldReset; k++) {
    Hunter& h = hunters[k];
    if (!h.alive) continue;
    if (!h.awake) {                       // waiting for someone to come into its room
      for (Player& p : players) {
        if (inWorld(p) && p.cell == h.cell && !h.awake) {
          h.awake = true;
          h.nextStep = h.nextShot = millis() + HUNTER_STEP_MS;   // a moment to notice you
        }
      }
      continue;
    }
    updateHunter(h);
  }
}

// Is it safe to be on this square for the next 'ms' (no moving wall arriving)?
bool safeFor(const uint8_t danger[CELL_SIZE], int square, unsigned long ms) {
  return danger[square] == 0 || danger[square] > moverTicksWithin(ms);
}

void updateHunter(Hunter& h) {
  unsigned long now = millis();
  if (h.sweeping) {                       // its melee: up, right, down, left
    int step = (now - h.sweepStart) / MELEE_FLASH_MS;
    while (h.sweepDone <= step && h.sweepDone < 4 && !worldReset) {
      int x = h.x + DIRS[h.sweepDone][0], y = h.y + DIRS[h.sweepDone][1];
      h.sweepDone++;
      if (!inBounds(x, y)) continue;
      Player* shield = shieldAt(h.cell, x, y);
      Player* p = playerAt(h.cell, x, y);
      char& t = tiles[h.cell][y * WIDTH + x];
      if (shield) shieldHit(*shield);
      else if (p) hurtPlayer(*p, PLAYER_DAMAGE);
      if (isEnemy(t)) {                    // any enemy it touches dies
        t = T_EMPTY;
        enemyHp[h.cell][y * WIDTH + x] = 0;
        PLAY_IN(h.cell, SND_DMG);
      }
    }
    if (step >= 4) h.sweeping = false;
    return;
  }
  if (hunterDodge(h)) return;
  for (int d = 0; d < 4; d++) {           // touching someone's shield (being held off): it swings at it
    if (shieldAt(h.cell, h.x + DIRS[d][0], h.y + DIRS[d][1]) && (long)(now - h.nextSweep) >= 0) {
      startSweep(h);
      return;
    }
  }

  // Where it's headed: you, or a square lined up with you to shoot from
  Player* target = hunterTarget(h);
  bool goal[CELL_SIZE] = {};
  int goalCell = -1;
  unsigned long pace = HUNTER_STEP_MS;
  int here = h.y * WIDTH + h.x;
  if (target && target->cell == h.cell) {
    int dx = abs(target->x - h.x), dy = abs(target->y - h.y);
    goalCell = h.cell;
    if (dx < HUNTER_RANGE && dy < HUNTER_RANGE) {     // close: charge
      pace = HUNTER_CHARGE_MS;
      if (dx + dy == 1 && (long)(now - h.nextSweep) >= 0) {
        startSweep(h);
        return;
      }
      besideTarget(*target, goal);
    } else {                                          // far: line up, in sight, and shoot
      bool any = false;
      for (int d = 0; d < 4; d++) {
        int gx = target->x + DIRS[d][0] * HUNTER_RANGE, gy = target->y + DIRS[d][1] * HUNTER_RANGE;
        if (inBounds(gx, gy) && hunterCost(h.cell, gy * WIDTH + gx) && clearShot(h.cell, gx, gy, target->x, target->y)) {
          any = goal[gy * WIDTH + gx] = true;
        }
      }
      if (!any) besideTarget(*target, goal);          // nowhere to shoot from: close in
      if ((dx == 0 || dy == 0) && (long)(now - h.nextShot) >= 0) {
        hunterShoot(h);
        h.nextShot = now + HUNTER_SHOT_MS;
      }
    }
  } else if (target) {                                // in another room: go there
    goalCell = target->cell;
    besideTarget(*target, goal);
  }

  // Not getting crushed comes first: if a moving wall will reach this square
  // before its next step, it gets out right now (somewhere no wall will reach,
  // if it can, otherwise somewhere safe for the moment)
  uint8_t danger[CELL_SIZE];
  predictMovers(h.cell, HUNTER_LOOKAHEAD, danger);
  if (!safeFor(danger, here, pace)) {
    for (int pass = 0; pass < 2; pass++) {
      for (int d = 0; d < 4; d++) {
        int x = h.x + DIRS[d][0], y = h.y + DIRS[d][1], square = y * WIDTH + x;
        if (!inBounds(x, y) || hunterCost(h.cell, square) != 1 || (pass == 0 && danger[square])) continue;
        if (safeFor(danger, square, HUNTER_DASH_MS) && hunterTryStep(h, h.cell, square, HUNTER_DASH_MS)) return;
      }
    }
    return;
  }
  if ((long)(now - h.nextStep) < 0 || goalCell < 0 || (goalCell == h.cell && goal[here])) return;

  int stepCell = -1, stepSquare = -1;
  if (!planStep(h, goalCell, goal, stepCell, stepSquare)) return;

  // In (or next to) a moving wall's path: dash, and only onto a square that's
  // safe for that long; otherwise wait a moment and look again
  uint8_t dangerThere[CELL_SIZE];
  const uint8_t* there = danger;
  if (stepCell != h.cell) {
    predictMovers(stepCell, HUNTER_LOOKAHEAD, dangerThere);
    there = dangerThere;
  }
  unsigned long interval = (danger[here] || there[stepSquare]) ? HUNTER_DASH_MS : pace;
  if (!safeFor(there, stepSquare, interval)) {
    h.nextStep = now + HUNTER_DASH_MS;    // wait a moment and look again
    return;
  }
  hunterTryStep(h, stepCell, stepSquare, interval);
}

// One of your shots coming at it (within HUNTER_DODGE_RANGE): it steps aside,
// onto a free square that's safe from moving walls and that no shot is coming at
// (so never along the shot's own line). True if it did. If it can't, see moveShots:
// the shot hits it, or 1 time in HUNTER_REFLECT_CHANCE, it bounces it back.
bool hunterDodge(Hunter& h) {
  if (!shotComing(h.cell, h.x, h.y, HUNTER_DODGE_RANGE)) return false;
  uint8_t danger[CELL_SIZE];
  predictMovers(h.cell, HUNTER_LOOKAHEAD, danger);
  for (int d = 0; d < 4; d++) {
    int x = h.x + DIRS[d][0], y = h.y + DIRS[d][1], square = y * WIDTH + x;
    if (!inBounds(x, y) || hunterCost(h.cell, square) != 1 || moverAt(h.cell, x, y) || playerAt(h.cell, x, y)
        || hunterAt(h.cell, x, y) || shieldAt(h.cell, x, y) || !safeFor(danger, square, HUNTER_DASH_MS)
        || shotComing(h.cell, x, y, HUNTER_DODGE_RANGE + 1)) continue;
    h.x = x;
    h.y = y;
    h.nextStep = millis() + HUNTER_DASH_MS;
    return true;
  }
  return false;
}

// Is one of the players' shots on this square, or heading straight for it within
// 'range' squares with nothing in between?
bool shotComing(int cell, int x, int y, int range) {
  for (const Shot& s : shots) {
    if (!s.active || s.kind == SHOT_ENEMY || s.cell != cell) continue;
    int dx = x - s.x, dy = y - s.y;
    if (dx == 0 && dy == 0) return true;  // right there (stepping onto it would swap places with it)
    bool coming = (dy == 0 && s.dy == 0 && dx != 0 && sign(dx) == s.dx && abs(dx) <= range)
                  || (dx == 0 && s.dx == 0 && dy != 0 && sign(dy) == s.dy && abs(dy) <= range);
    if (!coming) continue;
    bool open = true;                     // nothing in the way (a 'b' doesn't count: it's the one moving)
    for (int cx = s.x + s.dx, cy = s.y + s.dy; open && (cx != x || cy != y); cx += s.dx, cy += s.dy) {
      open = !blocks(tileAt(cell, cx, cy)) && !moverAt(cell, cx, cy) && !shieldAt(cell, cx, cy);
    }
    if (open) return true;
  }
  return false;
}

// The squares next to a player (where it can sweep them from). Not their own
// square: a shield on them would make that one impossible to reach.
void besideTarget(const Player& p, bool goal[CELL_SIZE]) {
  for (int d = 0; d < 4; d++) {
    int x = p.x + DIRS[d][0], y = p.y + DIRS[d][1];
    if (inBounds(x, y)) goal[y * WIDTH + x] = true;
  }
}

// The nearest player who can be hit, anywhere in the level (by distance across it)
Player* hunterTarget(const Hunter& h) {
  Player* best = nullptr;
  int bestDistance = 0;
  int hx = LEVEL[h.cell].x * WIDTH + h.x, hy = LEVEL[h.cell].y * HEIGHT + h.y;
  for (Player& p : players) {
    if (!canBeHit(p)) continue;
    int d = abs(LEVEL[p.cell].x * WIDTH + p.x - hx) + abs(LEVEL[p.cell].y * HEIGHT + p.y - hy);
    if (!best || d < bestDistance) {
      best = &p;
      bestDistance = d;
    }
  }
  return best;
}

// Its melee: the four squares around it, one at a time (see updateHunter)
void startSweep(Hunter& h) {
  h.sweeping = true;
  h.sweepStart = millis();
  h.sweepDone = 0;
  h.nextSweep = h.sweepStart + HUNTER_SWEEP_MS;   // the next one can't come sooner than this
  PLAY_IN(h.cell, SND_A);
}

// Steps onto a square. An enemy there: it sweeps, which kills it (and any other
// enemy next to it). Someone there: it waits a moment.
bool hunterTryStep(Hunter& h, int cell, int square, unsigned long interval) {
  unsigned long now = millis();
  int x = square % WIDTH, y = square / WIDTH;
  if (isEnemy(tiles[cell][square])) {
    if ((long)(now - h.nextSweep) < 0) {  // just swept: wait for the next one
      h.nextStep = h.nextSweep;
      return false;
    }
    startSweep(h);
    h.nextStep = now + interval;
    return true;
  }
  if (!hunterCost(cell, square) || moverAt(cell, x, y) || playerAt(cell, x, y) || hunterAt(cell, x, y)
      || shieldAt(cell, x, y)) {
    h.nextStep = now + HUNTER_DASH_MS;
    return false;
  }
  h.cell = cell;
  h.x = x;
  h.y = y;
  h.nextStep = now + interval;
  return true;
}

// Like an 'e': one shot toward each player lined up with it, in sight
void hunterShoot(Hunter& h) {
  bool aim[4] = {};
  for (Player& p : players) {
    if (!canBeHit(p) || p.cell != h.cell) continue;
    int d = dirTowards(h.x, h.y, p.x, p.y);
    if (d >= 0 && clearShot(h.cell, h.x, h.y, p.x, p.y)) aim[d] = true;
  }
  for (int d = 0; d < 4; d++) {
    if (aim[d]) fireShot(h.cell, h.x, h.y, DIRS[d][0], DIRS[d][1], SHOT_ENEMY, -1, -1);
  }
}

void hurtHunter(Hunter& h, int damage) {
  h.hp -= damage;
  PLAY_IN(h.cell, SND_DMG);
  if (h.hp <= 0) h.alive = false;
}

// Pushed one square (by a moving wall or a shield). Off the edge of a room, it's
// pushed into the next room, if there is one and nothing's in the way there.
// False if there's no room to push it.
bool pushHunter(Hunter& h, int dx, int dy) {
  int cell = h.cell, x = h.x + dx, y = h.y + dy;
  if (!inBounds(x, y)) {
    cell = findCell(LEVEL[h.cell].x + dx, LEVEL[h.cell].y + dy);
    if (cell < 0) return false;
    x = (x + WIDTH) % WIDTH;
    y = (y + HEIGHT) % HEIGHT;
  }
  if (hunterCost(cell, y * WIDTH + x) != 1 || moverAt(cell, x, y) || playerAt(cell, x, y)
      || hunterAt(cell, x, y) || shieldAt(cell, x, y)) return false;
  h.cell = cell;
  h.x = x;
  h.y = y;
  return true;
}

// What it costs a 'b' to get onto a square (0 = it can't): an enemy costs the
// sweep that kills it, then the step. A shield is solid to it.
int hunterCost(int cell, int i) {
  if (shieldAt(cell, i % WIDTH, i / WIDTH)) return 0;   // shields are solid to it, like they are to a chaser
  char t = tiles[cell][i];
  if (t == T_EMPTY || t == T_KEY || isButton(t)) return 1;
  if (isEnemy(t)) return 1 + HUNTER_KILL_COST;
  return 0;
}

// The cheapest way from square 'from' to every square in a room (into roomCost
// and roomFrom). Moving walls and people don't count: they move. Steps cost 1
// to 1 + HUNTER_KILL_COST, so a few buckets of squares by cost (Dial's
// algorithm) find it quickly.
void searchRoom(int cell, int from) {
  const int BUCKETS = 2 + HUNTER_KILL_COST;
  uint8_t bucket[BUCKETS][CELL_SIZE * 4];
  int count[BUCKETS] = {};
  for (int i = 0; i < CELL_SIZE; i++) {
    roomCost[i] = NO_ROUTE;
    roomFrom[i] = -1;
  }
  roomCost[from] = 0;
  bucket[0][count[0]++] = from;
  for (int cost = 0, empty = 0; empty < BUCKETS; cost++) {
    int b = cost % BUCKETS;
    if (count[b] == 0) {
      empty++;
      continue;
    }
    empty = 0;
    for (int k = 0; k < count[b]; k++) {
      int square = bucket[b][k];
      if (roomCost[square] != cost) continue;   // found cheaper since
      for (int d = 0; d < 4; d++) {
        int x = square % WIDTH + DIRS[d][0], y = square / WIDTH + DIRS[d][1];
        if (!inBounds(x, y)) continue;
        int next = y * WIDTH + x, step = hunterCost(cell, next);
        if (!step || cost + step >= roomCost[next]) continue;
        roomCost[next] = cost + step;
        roomFrom[next] = square;
        int nb = (cost + step) % BUCKETS;
        if (count[nb] < CELL_SIZE * 4) bucket[nb][count[nb]++] = next;
      }
    }
    count[b] = 0;
  }
}

// Its next step (which may be across, into the next room). The whole route is
// planned only when it comes into a room, when its goal moves to another room,
// or when the way out it was heading for is blocked. Rooms nobody's in are
// asleep and can't change, so that's all, unless some other room is awake
// (someone else is playing there): then every HUNTER_ROUTE_MS too. Each step
// only looks at its own room, as it is right now, toward its route's way out.
bool planStep(Hunter& h, int goalCell, const bool goal[CELL_SIZE], int& stepCell, int& stepSquare) {
  bool othersAwake = false;               // a room on its route can only change if something's awake there
  for (int c = 0; c < NUM_CELLS && !othersAwake; c++) othersAwake = roomAwake[c] && c != h.cell && c != goalCell;
  bool stale = h.routeExit == -2 || h.routeCell != h.cell || h.routeGoalCell != goalCell
               || (othersAwake && millis() - h.routeAt >= HUNTER_ROUTE_MS);
  if (!stale && followRoute(h, goal, stepCell, stepSquare)) return true;
  return findRoute(h, goalCell, goal) && followRoute(h, goal, stepCell, stepSquare);
}

// The step toward its route's way out of this room (or toward the goal, if
// it's in this room), from a search of the room as it is right now
bool followRoute(const Hunter& h, const bool goal[CELL_SIZE], int& stepCell, int& stepSquare) {
  int start = h.y * WIDTH + h.x;
  if (h.routeExit >= 0 && entrances[h.routeExit].square == start) {   // standing on the way out: cross
    const Entrance& across = entrances[entrances[h.routeExit].across];
    if (!hunterCost(across.cell, across.square)) return false;
    stepCell = across.cell;
    stepSquare = across.square;
    return true;
  }
  searchRoom(h.cell, start);
  int target = -1;
  if (h.routeExit >= 0) {
    target = entrances[h.routeExit].square;
  } else {
    for (int g = 0; g < CELL_SIZE; g++) {   // the nearest goal square
      if (goal[g] && roomCost[g] != NO_ROUTE && (target < 0 || roomCost[g] < roomCost[target])) target = g;
    }
  }
  if (target < 0 || target == start || roomCost[target] == NO_ROUTE) return false;
  int square = target;
  while (roomFrom[square] != start) square = roomFrom[square];
  stepCell = h.cell;
  stepSquare = square;
  return true;
}

// A* over the entrances: from the hunter, through particular entrances (two in the
// same room count as connected only if it can really get from one to the other
// in that room, as it is right now), to any goal square in goalCell. So every
// route it plans can be walked, and it comes into each room the right way.
// Remembers the way out of this room the route takes (routeExit).
bool findRoute(Hunter& h, int goalCell, const bool goal[CELL_SIZE]) {
  routesPlanned++;
  h.routeExit = -2;
  h.routeCell = h.cell;
  h.routeGoalCell = goalCell;
  h.routeAt = millis();
  const int GOAL = NUM_ENTRANCES;
  for (int e = 0; e <= GOAL; e++) {
    routeCost[e] = NO_ROUTE;
    routeFrom[e] = -1;
    routeSlot[e] = -1;
  }
  int goals[CELL_SIZE], numGoals = 0, goalSquare = -1;
  for (int g = 0; g < CELL_SIZE; g++) {
    if (goal[g]) goals[numGoals++] = g;
  }
  auto worldX = [](int cell, int square) { return LEVEL[cell].x * WIDTH + square % WIDTH; };
  auto worldY = [](int cell, int square) { return LEVEL[cell].y * HEIGHT + square / WIDTH; };
  auto score = [&](int node) -> uint32_t {   // cost so far, plus straight-line steps to the nearest goal
    if (node == GOAL) return routeCost[node];
    int cell = entrances[node].cell, square = entrances[node].square, best = NO_ROUTE;
    for (int k = 0; k < numGoals; k++) {
      int d = abs(worldX(cell, square) - worldX(goalCell, goals[k])) + abs(worldY(cell, square) - worldY(goalCell, goals[k]));
      if (d < best) best = d;
    }
    return (uint32_t)routeCost[node] + best;
  };
  // A binary heap of the entrances still to look at, with each one's place kept
  // in routeSlot so a cheaper way to one can move it up
  int heapSize = 0;
  auto swapAt = [&](int a, int b) {
    int16_t t = routeHeap[a];
    routeHeap[a] = routeHeap[b];
    routeHeap[b] = t;
    routeSlot[routeHeap[a]] = a;
    routeSlot[routeHeap[b]] = b;
  };
  auto rise = [&](int at) {
    while (at > 0 && score(routeHeap[at]) < score(routeHeap[(at - 1) / 2])) {
      swapAt(at, (at - 1) / 2);
      at = (at - 1) / 2;
    }
  };
  auto relax = [&](int node, uint32_t cost, int from) {   // a cheaper way to node?
    if (routeSlot[node] == -2 || cost >= routeCost[node]) return;
    routeCost[node] = cost;
    routeFrom[node] = from;
    if (routeSlot[node] < 0) {
      routeSlot[node] = heapSize;
      routeHeap[heapSize++] = node;
    }
    rise(routeSlot[node]);
  };
  auto reachGoal = [&](uint32_t base, int from) {   // using roomCost, just searched in goalCell
    for (int k = 0; k < numGoals; k++) {
      int g = goals[k];
      if (roomCost[g] != NO_ROUTE && base + roomCost[g] < routeCost[GOAL]) {
        relax(GOAL, base + roomCost[g], from);
        goalSquare = g;
      }
    }
  };
  int start = h.y * WIDTH + h.x;
  searchRoom(h.cell, start);
  for (int e = 0; e < NUM_ENTRANCES; e++) {
    if (entrances[e].cell == h.cell && roomCost[entrances[e].square] != NO_ROUTE) relax(e, roomCost[entrances[e].square], -1);
  }
  if (goalCell == h.cell) reachGoal(0, -1);
  for (;;) {
    if (heapSize == 0) return false;      // no way there right now (routeExit stays -2)
    int best = routeHeap[0];
    swapAt(0, --heapSize);
    for (int at = 0;;) {                  // let the new top sink to its place
      int l = 2 * at + 1, r = l + 1, least = at;
      if (l < heapSize && score(routeHeap[l]) < score(routeHeap[least])) least = l;
      if (r < heapSize && score(routeHeap[r]) < score(routeHeap[least])) least = r;
      if (least == at) break;
      swapAt(at, least);
      at = least;
    }
    routeSlot[best] = -2;
    if (best == GOAL) break;
    const Entrance& e = entrances[best];
    const Entrance& across = entrances[e.across];
    int crossing = hunterCost(across.cell, across.square);
    if (crossing && hunterCost(e.cell, e.square)) relax(e.across, (uint32_t)routeCost[best] + crossing, best);
    searchRoom(e.cell, e.square);
    for (int f = 0; f < NUM_ENTRANCES; f++) {
      if (f != best && entrances[f].cell == e.cell && roomCost[entrances[f].square] != NO_ROUTE) {
        relax(f, (uint32_t)routeCost[best] + roomCost[entrances[f].square], best);
      }
    }
    if (e.cell == goalCell) reachGoal(routeCost[best], best);
  }

  // Its way out of this room: the first entrance along the route that leads out
  // of this room (a route can leave a room and come back to it). None means the
  // goal is in this room.
  (void)goalSquare;
  int exit = -1, after = GOAL;
  for (int node = routeFrom[GOAL]; node >= 0; after = node, node = routeFrom[node]) {
    int nextCell = (after == GOAL) ? goalCell : entrances[after].cell;
    if (entrances[node].cell == h.cell && nextCell != h.cell) exit = node;
  }
  h.routeExit = exit;
  return true;
}

// How many moving-wall steps happen in the next 'ms'
int moverTicksWithin(unsigned long ms) {
  unsigned long now = millis(), next = lastMoverStep + MOVER_STEP_MS;
  if ((long)(now + ms - next) < 0) return 0;
  return 1 + (now + ms - next) / MOVER_STEP_MS;
}

// Where a room's moving walls will be over their next 'ticks' steps, by the same
// rules as stepMover: danger[i] = the first of those steps (1, 2, ...) that a
// wall is on square i, or 0 if none is
void predictMovers(int cell, int ticks, uint8_t danger[CELL_SIZE]) {
  memset(danger, 0, CELL_SIZE);
  struct Ghost { int x, y, dx, dy; bool phases; };   // a copy of each wall, to move ahead
  Ghost walls[NUM_MOVERS < CELL_SIZE ? (NUM_MOVERS > 0 ? NUM_MOVERS : 1) : CELL_SIZE];   // at most a room's worth
  int n = 0;
  for (int i = 0; i < numMovers; i++) {
    const Mover& m = movers[i];
    if (m.cell == cell && n < (int)(sizeof(walls) / sizeof(walls[0]))) walls[n++] = {m.x, m.y, m.dx, m.dy, m.phases};
  }
  for (int tick = 1; tick <= ticks; tick++) {
    for (int k = 0; k < n; k++) {
      Ghost& w = walls[k];
      int x = w.x + w.dx, y = w.y + w.dy;
      bool blocked = !inBounds(x, y) || shieldAt(cell, x, y);
      if (!blocked) {
        char t = tileAt(cell, x, y);
        bool silver = t == T_SILVER || (t == T_GUARD && guardShielded(cell));
        if (!w.phases) blocked = blocks(t) && (!isEnemy(t) || silver);
        for (int j = 0; j < n && !w.phases; j++) {
          if (j != k && walls[j].x == x && walls[j].y == y) blocked = true;
        }
      }
      if (blocked) {
        w.dx = -w.dx;
        w.dy = -w.dy;
      } else {
        w.x = x;
        w.y = y;
        if (!danger[y * WIDTH + x]) danger[y * WIDTH + x] = tick;
      }
    }
  }
}

// Is anyone in this room in ghost mode?
bool ghostInRoom(int cell) {
  for (Player& p : players) {
    if (inWorld(p) && p.cell == cell && p.ghost) return true;
  }
  return false;
}

// Are this room's H behind their silver shields right now?
bool guardShielded(int cell) {
  unsigned long now = millis();
  return (long)(now - guardFrom[cell]) >= 0 && (long)(now - guardUntil[cell]) < 0;
}

// Someone attacked (A or B): every H in the room raises its shield one swing
// step later, for GUARD_SHIELD_MS. Attacking again restarts that timer.
void alertGuards(int cell) {
  unsigned long now = millis();
  if (!guardShielded(cell)) guardFrom[cell] = now + MELEE_FLASH_MS;
  guardUntil[cell] = now + MELEE_FLASH_MS + GUARD_SHIELD_MS;
}

// While anyone in the room is a ghost, every H keeps its shield up. When the
// ghost ends, the usual GUARD_SHIELD_MS countdown starts from that moment.
void updateGuards(int cell) {
  if (!ghostInRoom(cell)) return;
  unsigned long now = millis();
  if (!guardShielded(cell)) guardFrom[cell] = now;
  guardUntil[cell] = now + GUARD_SHIELD_MS;
}

// Which way (0-3) to go from (x, y) to hit (tx, ty) in a straight line, or -1
int dirTowards(int x, int y, int tx, int ty) {
  if (x == tx && y == ty) return -1;
  if (x != tx && y != ty) return -1;
  for (int d = 0; d < 4; d++) {
    if (DIRS[d][0] == sign(tx - x) && DIRS[d][1] == sign(ty - y)) return d;
  }
  return -1;
}

// One shot toward each direction that has a player (or a ghost) lined up, in
// sight (see clearShot).
//   seesGhosts:      ghosts count as targets too ('h')
//   ignoresGhosting: players in ghost mode can't be seen at all ('H')
bool shootAtLinedUp(int cell, int i, bool seesGhosts, bool ignoresGhosting) {
  int x = i % WIDTH, y = i / WIDTH;
  bool aim[4] = {};
  auto target = [&](int tx, int ty) {
    int d = dirTowards(x, y, tx, ty);
    if (d >= 0 && clearShot(cell, x, y, tx, ty)) aim[d] = true;
  };
  for (Player& p : players) {
    if (!canBeHit(p) || p.cell != cell || (ignoresGhosting && p.ghost)) continue;
    target(p.x, p.y);
    if (seesGhosts && p.ghost) target(p.ghostX, p.ghostY);
  }
  bool fired = false;
  for (int d = 0; d < 4; d++) {
    if (!aim[d]) continue;
    fireShot(cell, x, y, DIRS[d][0], DIRS[d][1], SHOT_ENEMY, i, -1);
    fired = true;
  }
  return fired;
}

// Line of sight: nothing solid between (x, y) and (tx, ty), which are in a
// straight line. Walls, doors, enemies, moving walls, shields, and 'b' all block
// it. Fire doesn't: everyone sees, and shoots, through fire. Nobody ever fires
// without it (they'd just be shooting at a wall).
bool clearShot(int cell, int x, int y, int tx, int ty) {
  int dx = sign(tx - x), dy = sign(ty - y);
  for (x += dx, y += dy; x != tx || y != ty; x += dx, y += dy) {
    if (blocks(tileAt(cell, x, y)) || moverAt(cell, x, y) || shieldAt(cell, x, y) || hunterAt(cell, x, y)) return false;
  }
  return true;
}

bool anyoneLinedUp(int cell, int i) {
  int x = i % WIDTH, y = i / WIDTH;
  for (Player& p : players) {
    if (canBeHit(p) && p.cell == cell && dirTowards(x, y, p.x, p.y) >= 0 && clearShot(cell, x, y, p.x, p.y)) return true;
  }
  return false;
}

// Fires in every direction that isn't blocked right away
bool fireEveryWay(int cell, int i) {
  int x = i % WIDTH, y = i / WIDTH;
  for (int d = 0; d < 4; d++) {
    int nx = x + DIRS[d][0], ny = y + DIRS[d][1];
    if (inBounds(nx, ny) && !blocks(tileAt(cell, nx, ny)) && !moverAt(cell, nx, ny)) {
      fireShot(cell, x, y, DIRS[d][0], DIRS[d][1], SHOT_ENEMY, i, -1);
    }
  }
  return true;
}

// 'E' goes after the closest player (by squares walked, not diagonals).
// It closes the bigger gap first, and tries a random sidestep if that's blocked.
// ignoresGhosting: players in ghost mode can't be seen ('H')
bool chase(int cell, int i, bool ignoresGhosting) {
  int x = i % WIDTH, y = i / WIDTH;
  Player* target = nullptr;
  int best = 999;
  for (Player& p : players) {
    int dist = abs(p.x - x) + abs(p.y - y);
    if (canBeHit(p) && p.cell == cell && !(ignoresGhosting && p.ghost) && dist < best) {
      target = &p;
      best = dist;
    }
  }
  if (!target) return false;
  if (best == 1) {
    hurtPlayer(*target, PLAYER_DAMAGE);
    return true;
  }
  int gapX = target->x - x, gapY = target->y - y;
  bool vertical = abs(gapY) >= abs(gapX);
  int dx = vertical ? 0 : sign(gapX), dy = vertical ? sign(gapY) : 0;
  auto canStep = [&](int nx, int ny) {
    return inBounds(nx, ny) && tileAt(cell, nx, ny) == T_EMPTY && !moverAt(cell, nx, ny) && !playerAt(cell, nx, ny)
           && !shieldAt(cell, nx, ny) && !pileAt(cell, ny * WIDTH + nx) && !hunterAt(cell, nx, ny);
  };
  if (!canStep(x + dx, y + dy)) {
    int side = random(2) ? 1 : -1;
    dx = vertical ? side : 0;
    dy = vertical ? 0 : side;
    if (!canStep(x + dx, y + dy)) return true;   // stuck this turn
  }
  actTimer(cell, i) = millis();
  moveEnemy(cell, i, (y + dy) * WIDTH + (x + dx));
  return true;
}

void moveEnemy(int cell, int from, int to) {
  tiles[cell][to] = tiles[cell][from];
  enemyHp[cell][to] = enemyHp[cell][from];
  actTimer(cell, to) = actTimer(cell, from);
  tiles[cell][from] = T_EMPTY;
}

// =====================================================================
// Moving walls
// =====================================================================
// 'x' and 'y' bounce off solid squares, other moving walls, and edges.
// 'X' and 'Y' pass through everything and only bounce off edges.
// Anything in the way gets pushed, or dies if it has nowhere to go.
void updateMovers(int cell) {
  for (int i = 0; i < numMovers && !worldReset; i++) {
    if (movers[i].cell == cell) stepMover(movers[i]);
  }
}

void stepMover(Mover& m) {
  int x = m.x + m.dx, y = m.y + m.dy;
  bool blocked = !inBounds(x, y) || shieldAt(m.cell, x, y);   // shields stop every moving wall
  if (!blocked && !m.phases) {
    char t = tileAt(m.cell, x, y);
    blocked = (blocks(t) && !isEnemy(t)) || moverAt(m.cell, x, y);
  }
  if (!blocked && isEnemy(tileAt(m.cell, x, y))) {
    blocked = !pushEnemy(m.cell, x, y, m.dx, m.dy);
  }
  Hunter* hunter = blocked ? nullptr : hunterAt(m.cell, x, y);
  if (hunter && !pushHunter(*hunter, m.dx, m.dy)) {   // nowhere to go: crushed
    hunter->alive = false;
    PLAY_IN(m.cell, SND_DMG);
  }
  if (!blocked) {
    for (Player& p : players) {
      if (inWorld(p) && p.ghost && p.cell == m.cell && p.ghostX == x && p.ghostY == y) killGhost(p);
    }
    Player* p = playerAt(m.cell, x, y);
    if (p) blocked = !pushPlayer(*p, m.dx, m.dy);
    if (worldReset) return;
  }
  if (blocked) {
    m.dx = -m.dx;
    m.dy = -m.dy;
  } else {
    m.x = x;
    m.y = y;
  }
}

// Returns false if the wall should bounce instead (silver enemies, and H with
// their shield up, can't be crushed). 'p' is always destroyed, never pushed.
bool pushEnemy(int cell, int x, int y, int dx, int dy) {
  int from = y * WIDTH + x;
  if (tiles[cell][from] == T_PINK) {     // 'p' is never pushed: the wall just destroys it
    tiles[cell][from] = T_EMPTY;
    PLAY_IN(cell, SND_DMG);
    return true;
  }
  int bx = x + dx, by = y + dy;
  bool roomBehind = inBounds(bx, by) && tileAt(cell, bx, by) == T_EMPTY
                    && !moverAt(cell, bx, by) && !playerAt(cell, bx, by) && !hunterAt(cell, bx, by);
  if (roomBehind) {
    moveEnemy(cell, from, by * WIDTH + bx);
    return true;
  }
  if (tiles[cell][from] == T_SILVER || (tiles[cell][from] == T_GUARD && guardShielded(cell))) return false;
  tiles[cell][from] = T_EMPTY;            // crushed
  PLAY_IN(cell, SND_DMG);
  return true;
}

// Pushes a player one square, into the next room if they're at its edge, or
// crushes them. Returns false if the wall should bounce (paused players stay put).
bool pushPlayer(Player& p, int dx, int dy) {
  if (!canBeHit(p)) return false;
  int cell = p.cell, x = p.x + dx, y = p.y + dy;
  if (!inBounds(x, y)) {
    cell = findCell(LEVEL[p.cell].x + dx, LEVEL[p.cell].y + dy);
    x = (x + WIDTH) % WIDTH;
    y = (y + HEIGHT) % HEIGHT;
  }
  if (cell < 0 || !walkable(cell, x, y)) killPlayer(p);
  else placePlayer(p, cell, x, y);
  return true;
}

// =====================================================================
// Projectiles
// =====================================================================
void fireShot(int cell, int x, int y, int dx, int dy, int kind, int fromTile, int byPlayer) {
  for (Shot& s : shots) {
    if (!s.active) {
      s = { true, kind, cell, x, y, dx, dy, fromTile, byPlayer };
      return;
    }
  }
}

// Clears the shots in one room, or everywhere if cell is -1
void clearShots(int cell) {
  for (Shot& s : shots) {
    if (cell < 0 || s.cell == cell) s.active = false;
  }
}

// Shots move one square per frame and stop at edges, solid squares, and moving walls
void moveShots() {
  for (Shot& s : shots) {
    if (!s.active) continue;
    s.x += s.dx;
    s.y += s.dy;
    if (!inBounds(s.x, s.y)) {
      s.active = false;
      continue;
    }
    char& t = tileAt(s.cell, s.x, s.y);
    Player* shield = shieldAt(s.cell, s.x, s.y);
    Hunter* hunter = hunterAt(s.cell, s.x, s.y);
    if (shield) {                         // a shield stops any shot
      s.active = false;
      shieldHit(*shield);
    } else if (hunter) {                  // so does a 'b'; players' shots hurt it, unless it
      if (s.kind != SHOT_ENEMY && random(HUNTER_REFLECT_CHANCE) == 0) {   // bounces one back (it couldn't dodge it)
        s.kind = SHOT_ENEMY;
        s.dx = -s.dx;
        s.dy = -s.dy;
        s.byPlayer = s.fromTile = -1;
        PLAY_IN(s.cell, SND_REFLECT);
      } else {
        s.active = false;
        if (s.kind != SHOT_ENEMY) hurtHunter(*hunter, SHOT_DAMAGE);
      }
    } else if (blocks(t) || moverAt(s.cell, s.x, s.y)) {
      s.active = false;
      shotHitsTile(s, t);
    } else {
      shotHitsPeople(s);
    }
    if (worldReset) return;
  }
}

// Players' shots damage enemies. A silver enemy's own shot, reflected back,
// destroys it. An H with its shield up is hurt only by reflected shots.
void shotHitsTile(Shot& s, char& t) {
  if (s.kind == SHOT_ENEMY) return;
  if (t == T_GUARD && guardShielded(s.cell)) {
    if (s.kind == SHOT_REFLECTED) damageEnemy(s.cell, s.x, s.y, SHOT_DAMAGE);
  } else if (hasHealth(t)) {
    damageEnemy(s.cell, s.x, s.y, SHOT_DAMAGE);
  } else if (t == T_SILVER && s.kind == SHOT_REFLECTED && s.fromTile == s.y * WIDTH + s.x) {
    t = T_EMPTY;
    PLAY_IN(s.cell, SND_SILVER_DIE);
  }
}

// Any shot kills a ghost and hurts a player on its square (except whoever fired it)
void shotHitsPeople(Shot& s) {
  for (Player& p : players) {
    if (!inWorld(p) || p.cell != s.cell || p.id == s.byPlayer) continue;
    if (p.ghost && p.ghostX == s.x && p.ghostY == s.y) {
      s.active = false;
      killGhost(p);
      return;
    }
    if (p.x == s.x && p.y == s.y) {
      s.active = false;
      hurtPlayer(p, PLAYER_DAMAGE);
      return;
    }
  }
}

// After someone moves, see if they walked into a shot
void checkShots(int cell) {
  for (Shot& s : shots) {
    if (s.active && s.cell == cell) shotHitsPeople(s);
    if (worldReset) return;
  }
}

// =====================================================================
// Text screens: the title, power-up names, and the health counter
// =====================================================================
// Pauses this player (only them) on a scrolling text screen until they press a button.
// thenHealth: that press shows their health counting up, and the next press returns.
void showText(Player& p, const char* text, bool thenHealth) {
  setText(p.screen, text, thenHealth);
  pauseInput(p);
}

// Pauses this player on a still picture until they press a button
void showPicture(Player& p, const char* const* picture) {
  p.screen.mode = SCR_PICTURE;
  p.screen.picture = picture;
  pauseInput(p);
}

// Buttons held when a screen appears don't count when they're let go
void pauseInput(Player& p) {
  for (int b = 0; b < NUM_BUTTONS; b++) {
    if (p.in.held[b]) p.in.swallowRelease[b] = true;
    p.in.pending[b] = false;
  }
  p.bArmed = p.shielded = p.in.running = false;
  p.in.heldDir = -1;
}

void setText(Screen& s, const char* text, bool thenHealth) {
  s.width = 0;
  for (const char* c = text; *c; c++) {
    if (*c == ' ') {                      // a space: two blank columns (plus the usual one)
      for (int k = 0; k < 2 && s.width < TEXT_COLUMNS - 1; k++) s.cols[s.width++] = 0;
      continue;
    }
    const Glyph* g = findGlyph(*c);
    if (!g) continue;
    int w = strlen(g->rows[0]);
    for (int col = 0; col < w && s.width < TEXT_COLUMNS - 1; col++) {
      uint8_t bits = 0;
      for (int row = 0; row < 5; row++) {
        if (g->rows[row][col] == '#') bits |= 1 << row;
      }
      s.cols[s.width++] = bits;
    }
    if (s.width < TEXT_COLUMNS - 1) s.cols[s.width++] = 0;   // space between letters
  }
  s.mode = SCR_TEXT;
  s.scroll = 0;
  s.thenHealth = thenHealth;
  s.lastStep = millis();
}

void pressOnScreen(Player& p, int button) {
  p.in.swallowRelease[button] = true;
  Screen& s = p.screen;
  if (s.mode == SCR_TEXT && s.thenHealth) {   // on to the health counter
    s.mode = SCR_HEALTH;
    s.shownHp = p.hp;
    s.lastStep = millis();
    return;
  }
  if (s.mode == SCR_HEALTH && s.shownHp < p.maxHp) return;   // still counting up
  s.mode = SCR_PLAY;
  if (!p.spawned) spawnPlayer(p);           // leaving the title or death screen
}

// Scrolls the text, or counts the health up one at a time (p is null for the idle screen)
void updateScreen(Player* p, Screen& s) {
  unsigned long now = millis();
  if ((s.mode == SCR_TEXT || s.mode == SCR_DEAD) && now - s.lastStep >= TEXT_SCROLL_MS) {
    s.lastStep = now;
    s.scroll++;
  }
  if (s.mode == SCR_HEALTH && p && s.shownHp < p->maxHp && now - s.lastStep >= HEALTH_TICK_MS) {
    s.lastStep = now;
    p->hp = ++s.shownHp;
    PLAY(*p, SND_TICK);
  }
}

// =====================================================================
// Textures (updated every frame)
// =====================================================================
// Fire-style flicker: wander by up to 10 each tick, staying inside 1..39
int flickerStep(int level) {
  level += random(-10, 11);
  level = constrain(level, 0, 40);       // constrain() is a macro, so no random() inside it
  if (level == 0) level = 10;
  if (level == 40) level = 30;
  return level;
}

void updateTextures() {
  unsigned long now = millis();
  for (int i = 0; i < CELL_SIZE; i++) flicker[i] = flickerStep(flicker[i]);
  ghostFlicker = flickerStep(ghostFlicker);

  // Emerald: each square swaps between two shades every 0.5 to 1 second
  for (int i = 0; i < CELL_SIZE; i++) {
    if ((long)(now - emeraldFlipAt[i]) >= 0) {
      emeraldDark[i] = !emeraldDark[i];
      emeraldFlipAt[i] = now + random(EMERALD_MIN_MS, EMERALD_MAX_MS + 1);
    }
  }

  // Lightning: on bluish white, 60% chance to stay, 40% to flash another color.
  // While flashing it always changes: 60% to another flash color, 40% back to bluish white.
  if (lightningIdx == 0) {
    if (random(100) >= 60) lightningIdx = 1 + random(3);
  } else if (random(100) < 60) {
    lightningIdx = 1 + (lightningIdx + random(2)) % 3;   // one of the other two flashes
  } else {
    lightningIdx = 0;
  }

  // Emerald glint: every GLINT_EVERY_MS, sweep from the bottom-right corner
  // to the top-left, one diagonal every GLINT_STEP_MS
  if (glintDiag >= 0) {
    if (now - lastGlint >= GLINT_STEP_MS) {
      lastGlint = now;
      glintDiag--;
    }
  } else if (now - lastGlint >= GLINT_EVERY_MS) {
    lastGlint = now;
    glintDiag = (WIDTH - 1) + (HEIGHT - 1);
  }
}

// Scales a base color by a 0..40 brightness level
uint32_t dim(const uint8_t rgb[3], int level) {
  return RGB(rgb[0] * level / 40, rgb[1] * level / 40, rgb[2] * level / 40);
}

uint32_t darker(uint32_t c) {
  uint8_t r = c >> 16, g = c >> 8, b = c;
  return RGB(r * 3 / 5, g * 3 / 5, b * 3 / 5);
}

uint32_t fireColor(int x, int y)   { return dim(FIRE_RGB, flicker[y * WIDTH + x]); }
uint32_t lightningColor()          { return LIGHTNING_COLORS[lightningIdx]; }

uint32_t emeraldColor(int x, int y) {
  if (x + y == glintDiag) return COLOR_GLINT;
  return emeraldDark[y * WIDTH + x] ? COLOR_EMERALD_DARK : COLOR_EMERALD;
}

// A pile blinks each color that's in it in turn (keys, '9's, '8's), with a
// dark beat between: just a normal blink if it only holds one kind of thing
uint32_t pileColor(const Pile& pile) {
  uint32_t colors[3];
  int n = 0;
  bool nine = false, eight = false;
  for (int item = 0; item < NUM_PICKUPS; item++) {
    if (!pileHas(pile, item)) continue;
    if (pickupKind[item] == T_POWERUP) nine = true;
    else eight = true;
  }
  if (pile.keys > 0) colors[n++] = COLOR_KEY;
  if (nine) colors[n++] = COLOR_POWERUP;
  if (eight) colors[n++] = COLOR_WHITE;
  if (n == 0) return 0;
  unsigned long beat = millis() / BLINK_MS % (2 * n);
  return (beat % 2 == 0) ? colors[beat / 2] : 0;
}

// The color of a map character right now, from TILE_LOOKS in level.h
uint32_t tileColor(char t, int x, int y) {
  for (const TileLook& look : TILE_LOOKS) {
    if (look.c != t) continue;
    switch (look.look) {
      case LOOK_SOLID:      return look.color;
      case LOOK_BLINK:      return (millis() / BLINK_MS) % 2 ? look.color : 0;
      case LOOK_FAST_BLINK: return (millis() / SWORD_BLINK_MS) % 2 ? look.color : 0;
      case LOOK_FIRE:       return fireColor(x, y);
      case LOOK_EMERALD:    return emeraldColor(x, y);
    }
  }
  return 0;
}

// =====================================================================
// Drawing
// =====================================================================
// One player's view of their room. While they're a ghost, everything is
// darker except the ghost itself. Each player only sees the '9's and '8's
// they haven't picked up yet.
void drawRoom(const Player& viewer, uint32_t out[CELL_SIZE]) {
  int cell = viewer.cell;
  unsigned long sinceHurt = millis() - viewer.hurtAt;
  if (sinceHurt < HURT_MS) {                  // just hit: black screen, health flashing
    for (int i = 0; i < CELL_SIZE; i++) out[i] = 0;
    if ((sinceHurt / 60) % 2 == 0) drawGlyph(out, '0' + viewer.hp, COLOR_WHITE);
    return;
  }
  bool dark = viewer.ghost;
  auto put = [&](int x, int y, uint32_t c) { out[y * WIDTH + x] = dark ? darker(c) : c; };

  for (int y = 0; y < HEIGHT; y++) {
    for (int x = 0; x < WIDTH; x++) {
      char t = seenAt(viewer, cell, x, y);
      const Pile* pile = (t == T_EMPTY) ? pileAt(cell, y * WIDTH + x) : nullptr;
      if (pile) put(x, y, pileColor(*pile));
      else if (t == T_GUARD && guardShielded(cell)) put(x, y, COLOR_SILVER);
      else put(x, y, tileColor(t, x, y));
    }
  }
  for (int i = 0; i < numMovers; i++) {
    const Mover& m = movers[i];
    if (m.cell == cell) put(m.x, m.y, emeraldColor(m.x, m.y));
  }
  for (const Player& p : players) {            // white melee swings, over empty squares only
    if (!inWorld(p) || p.cell != cell || !p.swinging) continue;
    int step = (millis() - p.swingStart) / MELEE_FLASH_MS;
    int x, y;
    if (step >= p.swingLength || !swingSquare(p, step, x, y)) continue;
    if (seenAt(viewer, cell, x, y) == T_EMPTY && !moverAt(cell, x, y) && !shieldAt(cell, x, y)
        && !pileAt(cell, y * WIDTH + x) && !hunterAt(cell, x, y)) put(x, y, COLOR_WHITE);
  }
  for (int k = 0; k < numHunters; k++) {     // 'b', and its sweep
    const Hunter& h = hunters[k];
    if (!h.alive || h.cell != cell) continue;
    put(h.x, h.y, COLOR_HUNTER);
    if (h.sweeping) {
      int step = (millis() - h.sweepStart) / MELEE_FLASH_MS;
      int side = step < 4 ? step : 3;
      int x = h.x + DIRS[side][0], y = h.y + DIRS[side][1];
      if (step < 4 && inBounds(x, y) && seenAt(viewer, cell, x, y) == T_EMPTY && !moverAt(cell, x, y)) put(x, y, COLOR_WHITE);
    }
  }
  for (const Shot& s : shots) {
    if (!s.active || s.cell != cell) continue;
    if (s.kind == SHOT_ENEMY)          put(s.x, s.y, COLOR_ENEMY_SHOT);
    else if (s.kind == SHOT_LIGHTNING) put(s.x, s.y, lightningColor());
    else                               put(s.x, s.y, COLOR_PLAYER_SHOT);
  }
  for (const Player& p : players) {
    if (!inWorld(p) || p.cell != cell) continue;
    put(p.x, p.y, PLAYER_COLORS[p.id]);
    if (shieldAt(cell, p.shieldX, p.shieldY) == &p) {   // it fades with each hit, so you can see it wearing down
      uint32_t color = p.up.lightning ? lightningColor() : COLOR_SHIELD;
      int left = SHIELD_BREAK_HITS - p.shieldHits;
      uint32_t r = (color >> 16 & 0xFF) * left / SHIELD_BREAK_HITS, g = (color >> 8 & 0xFF) * left / SHIELD_BREAK_HITS,
               b = (color & 0xFF) * left / SHIELD_BREAK_HITS;
      put(p.shieldX, p.shieldY, r << 16 | g << 8 | b);
    }
  }
  for (const Player& p : players) {            // ghosts: animated blue fire
    if (!inWorld(p) || p.cell != cell || !p.ghost) continue;
    uint32_t c = dim(GHOST_RGB, ghostFlicker);
    if (&p == &viewer) out[p.ghostY * WIDTH + p.ghostX] = c;
    else put(p.ghostX, p.ghostY, c);
  }
}

// Any screen that isn't the game. Text is drawn in the viewer's own color.
void drawScreen(const Player* viewer, const Screen& s, uint32_t out[CELL_SIZE]) {
  for (int i = 0; i < CELL_SIZE; i++) out[i] = 0;
  uint32_t color = viewer ? PLAYER_COLORS[viewer->id] : PLAYER_COLORS[0];

  if (s.mode == SCR_DEAD && viewer && playersInGame() > 1) {
    drawScores(*viewer, out);
  } else if (s.mode == SCR_HEALTH) {
    drawGlyph(out, '0' + s.shownHp, color);
  } else if (s.mode == SCR_PICTURE) {
    for (int i = 0; i < CELL_SIZE; i++) {
      if (s.picture[i / WIDTH][i % WIDTH] == '#') out[i] = COLOR_WHITE;
    }
  } else {
    // Scrolling text, followed by a screen-wide gap so it scrolls fully off before repeating
    for (int x = 0; x < WIDTH; x++) {
      int col = (s.scroll + x) % (s.width + WIDTH) - WIDTH;
      if (col < 0) continue;
      for (int row = 0; row < 5; row++) {
        if (s.cols[col] & (1 << row)) out[(row + 2) * WIDTH + x] = color;
      }
    }
  }
}

// The death screen when others are playing: one row per score ('9's and '8's
// minus deaths, see score()), highest at the top, with tied players side by
// side. Each player is a dot in their color. You're placed by your score just
// before you died.
void drawScores(const Player& viewer, uint32_t out[CELL_SIZE]) {
  int scores[MAX_PLAYERS];
  for (int i = 0; i < MAX_PLAYERS; i++) {
    const Player& p = players[i];
    scores[i] = (&p == &viewer) ? p.lastScore : score(p);
  }
  bool placed[MAX_PLAYERS] = {};          // already given a row
  for (int row = 0; row < 5; row++) {
    int best = 0;
    bool any = false;                     // the highest score among players not placed yet
    for (int i = 0; i < MAX_PLAYERS; i++) {
      if (players[i].inUse && !placed[i] && (!any || scores[i] > best)) {
        best = scores[i];
        any = true;
      }
    }
    if (!any) return;
    int col = 0;
    for (int i = 0; i < MAX_PLAYERS; i++) {
      if (!players[i].inUse || placed[i] || scores[i] != best) continue;
      placed[i] = true;
      if (col < 5) out[(row * 2) * WIDTH + (col++) * 2] = PLAYER_COLORS[i];
    }
  }
}

// Draws one character in the middle of the screen
void drawGlyph(uint32_t out[CELL_SIZE], char c, uint32_t color) {
  const Glyph* g = findGlyph(c);
  if (!g) return;
  int w = strlen(g->rows[0]);
  int left = (WIDTH - w) / 2;
  for (int row = 0; row < 5; row++) {
    for (int col = 0; col < w; col++) {
      if (g->rows[row][col] == '#') out[(row + 2) * WIDTH + left + col] = color;
    }
  }
}

const Glyph* findGlyph(char c) {
  for (int i = 0; i < NUM_GLYPHS; i++) {
    if (FONT[i].c == c) return &FONT[i];
  }
  return nullptr;
}

// =====================================================================
// Sound: every player has their own virtual buzzer
// =====================================================================
// A new effect cuts off whatever effect that player was hearing
void playSound(SoundPlayer& s, const Note* notes, int len) {
  s.effect = notes;
  s.effectLen = len;
  s.effectIndex = 0;
  s.effectStart = millis();
  s.output = notes[0].freq;
}

// Everyone in the room hears it
void playInRoom(int cell, const Note* notes, int len) {
  for (Player& p : players) {
    if (p.inUse && p.spawned && p.cell == cell && p.screen.mode == SCR_PLAY) playSound(p.sound, notes, len);
  }
}

// Loops a song under a player's effects (see PLAY_SONG)
[[maybe_unused]] void playSong(SoundPlayer& s, const Note* notes, int len) {
  s.song = notes;
  s.songLen = len;
  s.songIndex = 0;
  s.songStart = millis();
}

// Works out what the buzzer should be doing right now
void updateSound(SoundPlayer& s) {
  unsigned long now = millis();
  if (s.effect && now - s.effectStart >= (unsigned long)s.effect[s.effectIndex].ms) {
    s.effectStart = now;
    if (++s.effectIndex >= s.effectLen) s.effect = nullptr;
  }
  if (s.song) {                          // the song keeps time even under an effect
    while (now - s.songStart >= (unsigned long)s.song[s.songIndex].ms) {
      s.songStart += s.song[s.songIndex].ms;
      s.songIndex = (s.songIndex + 1) % s.songLen;
    }
  }
  if (s.effect) {
    s.output = s.effect[s.effectIndex].freq;
  } else if (s.song) {
    int f = s.song[s.songIndex].freq;
    s.output = (f == NOISE) ? NOISE : (f >> SONG_SHIFT);
  } else {
    s.output = 0;
  }
}

}  // namespace
