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
struct Screen {
  int mode;
  const char* const* picture;        // SCR_PICTURE: 9 rows, '#' = white
  uint8_t cols[128];                 // one byte per column, bit 0 = top row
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

// Everything a player has picked up from '9's and '8's. All lost when they die.
struct Upgrades {
  bool blast, aegis, lightning, run, ghost, lunge;   // power-ups from '9's
  int nines;                         // how many '9's
  int swords;                        // how many '8's: 0 = hit in front, 1 = spin, 2+ = all eight squares
  bool taken[NUM_CELLS][CELL_SIZE];  // which '9' and '8' squares this player has picked up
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
  bool shieldTried;                  // already tried raising it for this hold of B
  int shieldX, shieldY, shieldHits;  // the shield is a block on this square, in your room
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
char pickups[NUM_CELLS][CELL_SIZE];           // '9's and '8's, kept apart from tiles: the floor under them
                                              // is just floor, and each player sees only the ones they haven't taken
int8_t enemyHp[NUM_CELLS][CELL_SIZE];
uint8_t keyCount[NUM_CELLS][CELL_SIZE];       // how many keys are in each 'd' pile (map keys are piles of 1)
unsigned long guardFrom[NUM_CELLS][CELL_SIZE];  // an H's silver shield is up from this time...
unsigned long guardUntil[NUM_CELLS][CELL_SIZE]; // ...until this one
unsigned long lastAct[NUM_CELLS][CELL_SIZE];  // when each enemy last shot or stepped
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
void pressDirection(Player& p, int dir);
bool steerShots(Player& p, int dir);
int heldDirection(Player& p);
void updatePlayer(Player& p);
int playersInGame();
// Player
void step(Player& p, int dir);
void movePlayer(Player& p, int dir);
void placePlayer(Player& p, int cell, int x, int y);
void stepOn(Player& p);
void hurtPlayer(Player& p, int damage);
void killPlayer(Player& p);
void raiseShield(Player& p, bool turning);
void shieldHit(Player& p);
void knockBack(Player& p);
void dropKeys(Player& p);
int score(const Player& p);
// Ghost
void startGhost(Player& p);
void endGhost(Player& p, bool teleport);
void killGhost(Player& p);
void moveGhost(Player& p, int dir);
// Melee
void startSwing(Player& p);
bool swingSquare(const Player& p, int step, int& x, int& y);
void updateSwing(Player& p);
void swingHits(Player& p, int x, int y);
// Enemies
void damageEnemy(int cell, int x, int y, int damage);
void updateEnemies(int cell);
int dirTowards(int x, int y, int tx, int ty);
bool shootAtLinedUp(int cell, int i, bool needsClearShot, bool seesGhosts, bool ignoresGhosting);
bool clearShot(int cell, int x, int y, int tx, int ty);
bool anyoneLinedUp(int cell, int i);
bool fireEveryWay(int cell, int i);
bool chase(int cell, int i, bool ignoresGhosting);
bool ghostInRoom(int cell);
bool guardShielded(int cell, int i);
void alertGuards(int cell);
void updateGuards(int cell);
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
  if (inWorld(players[id])) dropKeys(players[id]);   // so their keys aren't lost to everyone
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

// What each power-up does. announce: show its name (and pause the player).
void givePowerUp(Player& p, PowerUp power, bool announce) {
  const char* name = "";
  switch (power) {
    case POWER_BLAST:                 // letting go of B fires a shot
      p.up.blast = true;
      name = "BLAST";
      break;
    case POWER_LUNGE:                 // A while holding a direction steps, then swings
      p.up.lunge = true;
      name = "LUNGE";
      break;
    case POWER_AEGIS:                 // B raises your shield instantly
      p.up.aegis = true;
      name = "AEGIS";
      break;
    case POWER_LIGHTNING:             // let go of B after your shield is up to fire a lightning
      p.up.lightning = true;          // shot. While it's out, arrows steer it.
      name = "LIGHTNING";
      break;
    case POWER_RUN:                   // hold a direction to run
      p.up.run = true;
      name = "RUN";
      break;
    case POWER_C:                     // press A + B together to send out a ghost
      p.up.ghost = true;
      name = "C";
      break;
    case POWER_IMMACULACY:            // +1 max health, and heals you fully
      if (p.maxHp < MAX_HP) p.maxHp++;
      name = "IMMACULACY";
      break;
  }
  if (announce) showText(p, name, power == POWER_IMMACULACY);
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
  for (int c = 0; c < NUM_CELLS; c++) {
    roomAwake[c] = false;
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
      pickups[c][i] = isPickup(t) ? t : 0;
      if (isPickup(t)) t = T_EMPTY;
      tiles[c][i] = t;
      enemyHp[c][i] = hasHealth(t) ? ENEMY_HP : 0;
      keyCount[c][i] = (t == T_KEY) ? 1 : 0;
      guardFrom[c][i] = guardUntil[c][i] = 0;
    }
  }
  clearShots(-1);
  worldReset = true;
}

// Clears everything a player had, and takes them out of the world
void resetPlayer(Player& p) {
  p.spawned = false;
  p.faceX = 1; p.faceY = 0;
  p.hp = p.maxHp = START_HP;
  p.keys = 0;
  p.up = Upgrades();                      // every '9' and '8' comes back for them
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
      if (walkable(startCell, x, y) && tileAt(startCell, x, y) == T_EMPTY && !pickups[startCell][i]) {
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
  for (int c = 0; c < NUM_CELLS; c++) {
    if (someone[c] && !roomAwake[c]) {
      for (int i = 0; i < CELL_SIZE; i++) lastAct[c][i] = millis();
    }
    if (!someone[c] && roomAwake[c]) {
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
  if (tiles[cell][i] == T_EMPTY && pickups[cell][i] && !viewer.up.taken[cell][i]) return pickups[cell][i];
  return tiles[cell][i];
}

// Can a player step onto this square?
bool walkable(int cell, int x, int y) {
  return !blocks(tileAt(cell, x, y)) && !moverAt(cell, x, y) && !playerAt(cell, x, y) && !shieldAt(cell, x, y);
}

// Whose shield (if anyone's) is on this square
Player* shieldAt(int cell, int x, int y) {
  for (Player& p : players) {
    if (inWorld(p) && p.shielded && p.cell == cell && p.shieldX == x && p.shieldY == y) return &p;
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
    if (p.up.lunge && dir >= 0) pressDirection(p, dir);
    if (canBeHit(p)) startSwing(p);       // the step might have picked up a 9 or killed you
  } else {
    p.bArmed = true;                      // B: start raising your shield
    p.shieldTried = false;
    if (p.up.aegis) raiseShield(p, false);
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

void pressDirection(Player& p, int dir) {
  if (p.up.lightning && steerShots(p, dir)) return;   // LIGHTNING: steer instead of moving
  if (p.bArmed) {                         // holding B: turn instead of moving
    p.faceX = DIRS[dir][0];
    p.faceY = DIRS[dir][1];
    if (p.shielded) raiseShield(p, true); // the shield turns with you, if there's room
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
  // Holding B long enough raises the shield (once per hold) until you let go
  if (p.bArmed && !p.shieldTried && now - p.in.pressedAt[BTN_B] >= HOLD_MS) raiseShield(p, false);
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
  } else if (t == T_KEY) {                 // a pile: take every key in it
    p.keys += keyCount[p.cell][p.y * WIDTH + p.x];
    keyCount[p.cell][p.y * WIDTH + p.x] = 0;
    t = T_EMPTY;
    PLAY(p, SND_PICKUP);
  }
  int i = p.y * WIDTH + p.x;
  if (pickups[p.cell][i] && !p.up.taken[p.cell][i]) {
    p.up.taken[p.cell][i] = true;         // gone for this player only
    PLAY(p, SND_PICKUP);
    if (pickups[p.cell][i] == T_POWERUP) {
      p.up.nines++;
      collectPowerup(p);
    } else {
      p.up.swords++;
      showPicture(p, SWORD_ICON);
    }
  }
}

// Loses health. Fire and moving walls call killPlayer() instead. (Your shield
// protects you by blocking things from reaching you, not by stopping damage.)
void hurtPlayer(Player& p, int damage) {
  if (!canBeHit(p) || millis() - p.hurtAt < HURT_MS) return;
  p.hurtAt = millis();
  p.hp -= damage;
  if (p.hp <= 0) killPlayer(p);
  else PLAY(p, SND_HURT);
}

// You drop your keys, lose everything you picked up, and go to the death screen to respawn
void killPlayer(Player& p) {
  p.lastScore = score(p);
  p.deaths++;
  dropKeys(p);
  resetPlayer(p);
  PLAY(p, SND_DIE);
  showText(p, "MOVE", false);
  p.screen.mode = SCR_DEAD;
  resetIfEmpty();
}

// Leaves all your keys in one pile where you are, or on the nearest open
// floor if you're standing on something (like fire)
void dropKeys(Player& p) {
  if (p.keys <= 0) return;
  for (int dist = 0; dist < WIDTH + HEIGHT; dist++) {
    for (int i = 0; i < CELL_SIZE; i++) {
      int x = i % WIDTH, y = i / WIDTH;
      if (abs(x - p.x) + abs(y - p.y) != dist || tiles[p.cell][i] != T_EMPTY) continue;
      tiles[p.cell][i] = T_KEY;
      keyCount[p.cell][i] = p.keys;
      p.keys = 0;
      return;
    }
  }
}

// The scoreboard's number: '9's and '8's you're holding, minus your deaths
int score(const Player& p) {
  return p.up.nines + p.up.swords - p.deaths;
}

// =====================================================================
// Shield (B): a block on the square in front of you
// =====================================================================
// It goes up on empty floor. On a red enemy (e, E, or a red H), it hits it for
// SHIELD_DAMAGE, and goes up only if that kills it; otherwise let go and try
// again. On anything else (walls, silver enemies, items, the edge), it doesn't
// go up. Turning while holding B moves it, but only onto empty floor.
void raiseShield(Player& p, bool turning) {
  p.shieldTried = true;
  p.shielded = false;
  int x = p.x + p.faceX, y = p.y + p.faceY;
  if (!inBounds(x, y) || moverAt(p.cell, x, y) || playerAt(p.cell, x, y) || shieldAt(p.cell, x, y)) return;
  char t = tileAt(p.cell, x, y);
  bool redEnemy = hasHealth(t) && !(t == T_GUARD && guardShielded(p.cell, y * WIDTH + x));
  if (redEnemy && !turning) {
    damageEnemy(p.cell, x, y, SHIELD_DAMAGE);
    if (tileAt(p.cell, x, y) != T_EMPTY) {
      p.bArmed = false;                   // it survived: let go of B and raise it again
      return;
    }
  } else if (t != T_EMPTY) {
    return;
  }
  p.shielded = true;
  p.shieldX = x;
  p.shieldY = y;
  p.shieldHits = 0;
  PLAY(p, SND_SHIELD);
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
  if (hasHealth(t) && !(t == T_GUARD && guardShielded(p.cell, y * WIDTH + x))) {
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
//   'z' fires every open direction, 'Z' does too but only when someone lines up
void updateEnemies(int cell) {
  updateGuards(cell);
  unsigned long now = millis();
  for (int i = 0; i < CELL_SIZE && !worldReset; i++) {
    char t = tiles[cell][i];
    bool silverGuard = (t == T_GUARD) && guardShielded(cell, i);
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
    if (now - lastAct[cell][i] < rate) continue;

    bool acted;
    switch (t) {
      case T_ENEMY:      acted = shootAtLinedUp(cell, i, false, false, false); break;
      case T_SILVER:     acted = shootAtLinedUp(cell, i, true, true, false); break;
      case T_CHASER:     acted = chase(cell, i, false); break;
      case T_GUARD:
        if (silverGuard) acted = shootAtLinedUp(cell, i, true, false, true);
        else             acted = shootAtLinedUp(cell, i, false, false, true) || chase(cell, i, true);
        break;
      case T_LASER:      acted = fireEveryWay(cell, i); break;
      default:           acted = anyoneLinedUp(cell, i) && fireEveryWay(cell, i); break;   // T_LASER_WAIT
    }
    if (acted) lastAct[cell][i] = now;
  }
}

// Is anyone in this room in ghost mode?
bool ghostInRoom(int cell) {
  for (Player& p : players) {
    if (inWorld(p) && p.cell == cell && p.ghost) return true;
  }
  return false;
}

// Is the H on this square behind its silver shield right now?
bool guardShielded(int cell, int i) {
  unsigned long now = millis();
  return (long)(now - guardFrom[cell][i]) >= 0 && (long)(now - guardUntil[cell][i]) < 0;
}

// Someone attacked (A or B): every H in the room raises its shield one swing
// step later, for GUARD_SHIELD_MS. Attacking again restarts that timer.
void alertGuards(int cell) {
  unsigned long now = millis();
  for (int i = 0; i < CELL_SIZE; i++) {
    if (tiles[cell][i] != T_GUARD) continue;
    if (!guardShielded(cell, i)) guardFrom[cell][i] = now + MELEE_FLASH_MS;
    guardUntil[cell][i] = now + MELEE_FLASH_MS + GUARD_SHIELD_MS;
  }
}

// While anyone in the room is a ghost, every H keeps its shield up. When the
// ghost ends, the usual GUARD_SHIELD_MS countdown starts from that moment.
void updateGuards(int cell) {
  if (!ghostInRoom(cell)) return;
  unsigned long now = millis();
  for (int i = 0; i < CELL_SIZE; i++) {
    if (tiles[cell][i] != T_GUARD) continue;
    if (!guardShielded(cell, i)) guardFrom[cell][i] = now;
    guardUntil[cell][i] = now + GUARD_SHIELD_MS;
  }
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

// One shot toward each direction that has a player (or a ghost) lined up.
//   needsClearShot:  only shoot when nothing is in the way (silver enemies)
//   seesGhosts:      ghosts count as targets too ('h')
//   ignoresGhosting: players in ghost mode can't be seen at all ('H')
bool shootAtLinedUp(int cell, int i, bool needsClearShot, bool seesGhosts, bool ignoresGhosting) {
  int x = i % WIDTH, y = i / WIDTH;
  bool aim[4] = {};
  auto target = [&](int tx, int ty) {
    int d = dirTowards(x, y, tx, ty);
    if (d >= 0 && (!needsClearShot || clearShot(cell, x, y, tx, ty))) aim[d] = true;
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

// Nothing solid between (x, y) and (tx, ty), which are in a straight line
bool clearShot(int cell, int x, int y, int tx, int ty) {
  int dx = sign(tx - x), dy = sign(ty - y);
  for (x += dx, y += dy; x != tx || y != ty; x += dx, y += dy) {
    if (blocks(tileAt(cell, x, y)) || moverAt(cell, x, y) || shieldAt(cell, x, y)) return false;
  }
  return true;
}

bool anyoneLinedUp(int cell, int i) {
  for (Player& p : players) {
    if (canBeHit(p) && p.cell == cell && dirTowards(i % WIDTH, i / WIDTH, p.x, p.y) >= 0) return true;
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
           && !shieldAt(cell, nx, ny);
  };
  if (!canStep(x + dx, y + dy)) {
    int side = random(2) ? 1 : -1;
    dx = vertical ? side : 0;
    dy = vertical ? 0 : side;
    if (!canStep(x + dx, y + dy)) return true;   // stuck this turn
  }
  lastAct[cell][i] = millis();
  moveEnemy(cell, i, (y + dy) * WIDTH + (x + dx));
  return true;
}

void moveEnemy(int cell, int from, int to) {
  tiles[cell][to] = tiles[cell][from];
  enemyHp[cell][to] = enemyHp[cell][from];
  lastAct[cell][to] = lastAct[cell][from];
  guardFrom[cell][to] = guardFrom[cell][from];
  guardUntil[cell][to] = guardUntil[cell][from];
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
// their shield up, can't be crushed)
bool pushEnemy(int cell, int x, int y, int dx, int dy) {
  int from = y * WIDTH + x;
  int bx = x + dx, by = y + dy;
  bool roomBehind = inBounds(bx, by) && tileAt(cell, bx, by) == T_EMPTY
                    && !moverAt(cell, bx, by) && !playerAt(cell, bx, by);
  if (roomBehind) {
    moveEnemy(cell, from, by * WIDTH + bx);
    return true;
  }
  if (tiles[cell][from] == T_SILVER || (tiles[cell][from] == T_GUARD && guardShielded(cell, from))) return false;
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
    if (shield) {                         // a shield stops any shot
      s.active = false;
      shieldHit(*shield);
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
  if (t == T_GUARD && guardShielded(s.cell, s.y * WIDTH + s.x)) {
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
    const Glyph* g = findGlyph(*c);
    if (!g) continue;
    int w = strlen(g->rows[0]);
    for (int col = 0; col < w && s.width < 127; col++) {
      uint8_t bits = 0;
      for (int row = 0; row < 5; row++) {
        if (g->rows[row][col] == '#') bits |= 1 << row;
      }
      s.cols[s.width++] = bits;
    }
    if (s.width < 127) s.cols[s.width++] = 0;   // space between letters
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
      if (t == T_GUARD && guardShielded(cell, y * WIDTH + x)) put(x, y, COLOR_SILVER);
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
    if (seenAt(viewer, cell, x, y) == T_EMPTY && !moverAt(cell, x, y) && !shieldAt(cell, x, y)) put(x, y, COLOR_WHITE);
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
    if (p.shielded) put(p.shieldX, p.shieldY, p.up.lightning ? lightningColor() : COLOR_SHIELD);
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
