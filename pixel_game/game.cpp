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
// A shot. fromHunter: it breaks a shield in one hit. A slanted shot (from a 'P')
// follows the pixel line from (startX, startY) in the direction (lineX, lineY);
// lineSteps is how far along it is. For every other shot, lineX and lineY are 0.
struct Shot {
  bool active;
  int kind, cell, x, y, dx, dy, fromTile, byPlayer;
  bool fromHunter;
  int8_t lineX, lineY, startX, startY;
  uint8_t lineSteps;
};

// What a player is looking at when they're not playing
enum {
  SCR_PLAY,      // playing
  SCR_TEXT,      // scrolling text: the title, or a power-up's name
  SCR_HEALTH,    // IMMACULACY's health counter
  SCR_PICTURE,   // a still picture, like the sword icon
  SCR_DEAD,      // you died: the scoreboard, or "MOVE" if you're alone
  SCR_GATE,      // someone walked into a gate: who's going (see Gates)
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
  bool ghostHold;                    // C: this A + B hold has made its ghost (one a hold)
  unsigned long pressedAt[NUM_BUTTONS];
  int heldDir;                       // RUN: direction being held (-1 = none)
  unsigned long runAt;               // ...and when you start running, if you keep holding it (see updatePlayer)
  bool running;
  unsigned long lastRunStep;
};

// Some of the world's '9's and '8's, by number (see PICKUPS in level.h): one bit each
struct ItemSet {
  uint8_t bits[(WORLD_PICKUPS + 7) / 8 + 1];
  bool has(int item) const { return bits[item / 8] & (1 << (item % 8)); }
  void add(int item) { bits[item / 8] |= 1 << (item % 8); }
  bool any() const {
    for (uint8_t b : bits) {
      if (b) return true;
    }
    return false;
  }
};

// Everything a player has picked up from '9's and '8's. It's theirs alone: when they die
// while others play on, it's left in a pile only they can see (see dropBelongings), and if
// nobody plays on, the world resets. So nothing is ever just lost.
struct Upgrades {
  bool blast, aegis, lightning, run, ghost, lunge;   // power-ups from '9's
  int nines;                         // how many '9's
  int swords;                        // how many '8's: 0 = hit in front, 1 = spin, 2+ = all eight squares
  ItemSet taken;                     // '9's and '8's (in any level) whose squares they've used up
  ItemSet holding;                   // ...and which ones they're carrying right now
};

// What a player had when they came into the level: if everyone dies there, they start
// it over with this (see restartLevel)
struct Kit { Upgrades up; int maxHp, keys; };

struct Player {
  bool inUse;                        // this slot belongs to someone
  bool spawned;                      // in the world (not on the title or death screen)
  int id;
  int cell, x, y, faceX, faceY;
  int hp, maxHp, keys;
  Upgrades up;
  Kit entered;                       // ...and what they had when they came into this level
  int deaths;                        // since they joined
  int kills;                         // enemies and players they've finished off, since they joined
  int lastScore;                     // their score just before they last died (see score())
  bool shielded, bArmed;             // bArmed: B is being held
  bool shieldShown;                  // the raised shield is on a square (not hidden by something in the way)
  bool shieldWaiting;                // swinging with A and B held: it comes out once the sword's past its square
  int shieldX, shieldY, shieldHits;  // that square, in your room: your own until you point it somewhere
  unsigned long shieldUpAt;          // when it was raised
  bool hasPrev;                      // where you were before this square (for knockback),
  int prevCell, prevX, prevY;        // unless you got here by teleporting
  bool voting, going;                // asked about a gate (see Gates), and going through it
  int screenBefore;                  // ...and the screen they were on when asked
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
// The level being played: the only one in RAM. Everything about it is sized to the
// biggest level (LARGEST, worked out in level.h), so any of them fits.
const Level* level;                           // which one it is (in LEVELS)...
int levelNumber;
int numRooms;                                 // ...and how many rooms it has
char tiles[LARGEST.rooms][CELL_SIZE];         // live copy of its rooms: doors open, enemies die, items go
uint8_t pickupId[LARGEST.rooms][CELL_SIZE];   // '9's and '8's, kept apart from tiles (the floor under them is just
                                              // floor): 0 = none, otherwise its number in this level + 1
int firstPickup;                              // ...and this level's first one's number in the world (see PICKUPS)
int8_t tileHp[LARGEST.rooms][CELL_SIZE];      // health of what's on each square: enemies, and 'o'

// What a player leaves behind when they die (or leave) while others play on: keys, for
// anyone, and when they die, the '9's and '8's they were carrying (one bit per pickup
// number), which only their owner sees and can pick up. A pile stays in its level, even
// while another level is being played, until the whole game starts over.
const int MAX_PILES = 32;
struct Pile {
  bool active;
  int level, visit;                  // the level it's in, and which time there (see enterLevel)
  int cell, square, keys;
  int owner;                         // whose '9's and '8's are in it (-1 = nobody's: just keys)
  unsigned long made;
  ItemSet items;
};
Pile piles[MAX_PILES];
unsigned long guardFrom[LARGEST.rooms];       // every H in a room has its silver shield up from this time...
unsigned long guardUntil[LARGEST.rooms];      // ...until this one (they're always alerted together)
// When each square last acted: an enemy shot or stepped, or a 'q' was hit. Only rooms that
// are awake (with a player in them, or an awake 'b') act, so there's one set of timers per
// player and per 'b', lent to whichever rooms are awake.
const int MAX_AWAKE = MAX_PLAYERS + LARGEST.hunters;
unsigned long lastAct[MAX_AWAKE][CELL_SIZE];
int8_t roomSlot[LARGEST.rooms];               // which set of lastAct a room is using (-1 = asleep)
unsigned long pinkSpreadAt[MAX_AWAKE];        // when each awake room's 'p' spread next (by roomSlot)
uint8_t guardShot[MAX_AWAKE][(CELL_SIZE + 7) / 8];   // has each red H had its shot this turn? (one bit a square)

// 'b': hunters. They aren't map squares: each one moves on its own, from room to room.
struct Hunter {
  bool alive, awake;                  // awake: a player has been in its room (then it never stops)
  int cell, x, y, hp;
  unsigned long nextStep, nextShot, nextSweep;
  bool sweeping;                      // its melee: the four squares around it, one at a time
  bool rushing;                       // hit with nowhere to back off or step aside to: it comes at
                                      // you at bullet speed, however far (see hurtHunter)
  unsigned long sweepStart;
  int sweepFirst;                     // the side it starts on (see DIRS), and goes on round from
  int sweepDone;                      // how many of the four sweep squares it's hit so far
  unsigned long hurtAt;               // when it was last hurt, and who by (see hurtHunter)
  int hurtBy;
  // Its route (see findRoute): the entrance it leaves this room by (-1 = the goal is
  // in this room, -2 = none planned), planned from which room, toward which, and when
  int routeExit, routeCell, routeGoalCell;
  unsigned long routeAt;
};
unsigned long routesPlanned;                  // how many whole routes have been planned (for testing)
Hunter hunters[LARGEST.hunters > 0 ? LARGEST.hunters : 1];
int numHunters;

// Entrances (see forEachEntrance in level.h): a run of squares along one side of a room,
// and the entrance across from it in the next room. And 'b's route-planning scratch for
// each: the best cost found to reach it, where that came from, and whether it's done.
struct Entrance { int16_t cell; uint8_t side, from, to; int16_t across; };
Entrance entrances[LARGEST.entrances > 0 ? LARGEST.entrances : 1];
int numEntrances;
uint16_t routeCost[LARGEST.entrances + 1];    // the last slot is the goal
int16_t routeFrom[LARGEST.entrances + 1];     // -1 = straight from the hunter
int16_t routeHeap[LARGEST.entrances + 1];     // entrances still to look at, most promising first
int16_t routeSlot[LARGEST.entrances + 1];     // each one's place in routeHeap (-1 = not in it, -2 = done)
uint16_t roomCost[CELL_SIZE];                 // one room's search: cost to each square...
int8_t roomFrom[CELL_SIZE];                   // ...and the square it came from
bool roomAwake[LARGEST.rooms];                // a room only runs while a player is in it

Mover movers[LARGEST.movers > 0 ? LARGEST.movers : 1];
int numMovers = 0;
Shot shots[MAX_SHOTS];
Player players[MAX_PLAYERS];

// Spawning: where players join and come back after dying (see spawnPlayer). When a level
// is loaded by a gate, it's that gate, until someone finds the room with the 'u' (home);
// then it's the 'u'. A 'U' is where they spawn from the start, and gates lead to it too.
int spawnCell, spawnX, spawnY;
int homeCell = -1, homeX, homeY;              // the 'u' nobody has found yet (-1 = none)
struct Spot { int cellX, cellY, x, y; };     // a square of a level, by its room's grid position
const Spot NO_SPOT = {0, 0, -1, -1};
Spot arrivedAt;                               // the gate everyone came into this level by (NO_SPOT: the game started here)
int visit;                                    // counts every time a level is entered
// Gates: someone walked into one, and everyone is deciding whether to go through it
struct GateVote { bool open; int toLevel; Spot to; bool travel; };   // travel: everyone's going, at the next frame
GateVote vote;
bool worldReset;                              // everyone died this frame: stop what you're doing
Screen idleScreen;                            // what the device shows when nobody has joined
unsigned long lastFrame, lastMoverStep;

// Textures
int flicker[CELL_SIZE];                       // per-square fire brightness, 0..40
// 'p's glints: one from each corner (top-left, top-right, bottom-right, bottom-left),
// each on its own schedule, so two or more can be crossing at once
int pinkGlint[4] = {-1, -1, -1, -1};          // how far it's come from its corner (-1 = not crossing)
unsigned long pinkGlintAt[4];                 // its next step, or when it starts next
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
void givePowerUp(Player& p, PowerUp power, bool announce);
const char* powerUpName(PowerUp power);
int gainItem(Player& p, int item, bool announce);
// World
void resetWorld();
void enterLevel(int number, Spot arrival);
void restartLevel();
void loadLevel(int number);
void findStarts(Spot arrival);
bool findTile(char t, int& cell, int& x, int& y);
void resetPlayer(Player& p);
void spawnPlayer(Player& p);
void updateRooms();
void resetIfEmpty();
bool anyoneInWorld();
// Gates
void enterGate(Player& p, int cell, int x, int y);
bool asked(const Player& p);
void askAboutGate(Player& p, bool going);
void changeMind(Player& p);
void countVotes();
void endVote();
void travel();
// Squares
char& tileAt(int cell, int x, int y);
bool inBounds(int x, int y);
bool moverAt(int cell, int x, int y);
Player* playerAt(int cell, int x, int y);
int itemAt(int cell, int i);
char seenAt(const Player& viewer, int cell, int x, int y);
unsigned long& actTimer(int cell, int i);
bool walkable(int cell, int x, int y);
bool bareFloor(int cell, int x, int y);
bool canWalkThrough(char t);
int nearestFreeSquare(int cell, int x, int y);
bool nextSquare(int cell, int x, int y, int dx, int dy, int& toCell, int& toX, int& toY);
Player* shieldAt(int cell, int x, int y);
bool silverNow(int cell, char t);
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
bool shieldCharged(const Player& p);
void pressDirection(Player& p, int dir, bool aSwings = true);   // aSwings: see pressDirection()
bool steerShots(Player& p, int dir);
int heldDirection(Player& p);
void stopRunning(Player& p);
void updatePlayer(Player& p);
int playersInGame();
// Player
void step(Player& p, int dir);
void movePlayer(Player& p, int dir);
void placePlayer(Player& p, int cell, int x, int y);
void stepOn(Player& p);
const int NOBODY = -1;                // who hurt something, when it wasn't a player (an enemy, a wall, fire)
void hurtPlayer(Player& p, int damage, int by, bool evenIfFlashing = false);   // see hurtPlayer()
void creditKill(int by);
void killPlayer(Player& p);
void raiseShield(Player& p);
void pointShield(Player& p);
void shieldHit(Player& p, int hits = 1);
void knockBack(Player& p);
enum Shove { SHOVE_NOTHING, SHOVE_PUSHED, SHOVE_PINNED, SHOVE_BLOCKED };
Shove shove(int cell, int x, int y, int dx, int dy, int by);
void dropBelongings(Player& p, bool upgradesToo);
void forgetPiles(const Player& p);
Pile* pileAt(int cell, int i);
Pile* pileSeen(const Player& viewer, int cell, int i);
void takePile(Player& p, Pile& pile, bool keysToo, bool announce = true);
int score(const Player& p);
// Ghost
void startGhost(Player& p);
void ghostGone(Player& p);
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
void damageTile(int cell, int x, int y, int damage, int by);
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
void guardTurn(int cell, int i, unsigned long now);
bool guardHasShot(int cell, int i);
void setGuardShot(int cell, int i, bool shot);
void spreadPink(int cell);
// Switches ('q' and 'Q')
void switchOn(int cell, int i);
void updateSwitches(int cell, bool emptied);
void crushIn(int cell, int x, int y);
// Hunters ('b')
Hunter* hunterAt(int cell, int x, int y);
void updateHunters();
void updateHunter(Hunter& h);
Player* hunterTarget(const Hunter& h);
void besideTarget(const Player& p, bool goal[CELL_SIZE]);
bool planStep(Hunter& h, int goalCell, const bool goal[CELL_SIZE], int& stepCell, int& stepSquare);
bool findRoute(Hunter& h, int goalCell, const bool goal[CELL_SIZE]);
bool followRoute(const Hunter& h, const bool goal[CELL_SIZE], int& stepCell, int& stepSquare);
void startSweep(Hunter& h, int firstDir);
void sweepOn(Hunter& h);
bool trySweep(Hunter& h, int firstDir);
bool swordComing(int cell, int x, int y);
bool hunterSafe(const Hunter& h, const uint8_t danger[CELL_SIZE], int cell, int x, int y, unsigned long ms);
const Player* cornerSword(int cell, int x, int y);
int hunterCost(int cell, int i);
void searchRoom(int cell, int from, const Entrance* through = nullptr);
int alongEntrance(const Entrance& e, int square);
int crossAt(const Entrance& e, int k);
bool canCross(const Entrance& e, int k);
uint16_t reachCost(const Entrance& e, int& square);
void predictMovers(int cell, int ticks, uint8_t danger[CELL_SIZE]);
int moverTicksWithin(unsigned long ms);
bool hunterTryStep(Hunter& h, int cell, int square, unsigned long interval);
bool hunterDodge(Hunter& h);
bool shotComing(int cell, int x, int y, int range);
void hunterShoot(Hunter& h);
void hurtHunter(Hunter& h, int damage, int awayX, int awayY, int by);
bool hunterBackOff(Hunter& h, int dx, int dy);
bool hunterBackAway(Hunter& h, int awayX, int awayY);
bool pushHunter(Hunter& h, int dx, int dy);
bool hunterCanEnter(int cell, int x, int y);
bool pinkCanSpreadTo(int cell, int i);
void moveEnemy(int cell, int from, int to);
// Moving walls
void updateMovers(int cell);
void stepMover(Mover& m);
bool wallHitsEnemy(int cell, int x, int y, int dx, int dy);
bool pushEnemy(int cell, int x, int y, int dx, int dy);
bool pushPlayer(Player& p, int dx, int dy);
// Projectiles
Shot* fireShot(int cell, int x, int y, int dx, int dy, int kind, int fromTile, int byPlayer);
Shot* fireAlongLine(int cell, int x, int y, int tx, int ty, int kind, int fromTile, int byPlayer);
void aimAlongLine(Shot& s, int tx, int ty);
void linePixel(int x, int y, int lx, int ly, int k, int& px, int& py);
bool clearLine(int cell, int x, int y, int tx, int ty);
bool onShotPath(const Shot& s, int x, int y);
bool shootAtAnyAngle(int cell, int i);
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
uint32_t pinkColor(int x, int y);
int fromCorner(int corner, int x, int y);
uint32_t tileColor(char t, int x, int y);
uint32_t pileColor(const Pile& pile, const Player& viewer);
void drawRoom(const Player& viewer, uint32_t out[CELL_SIZE]);
void drawScreen(const Player* viewer, const Screen& s, uint32_t out[CELL_SIZE]);
void drawScores(const Player& viewer, uint32_t out[CELL_SIZE], bool gateBoard);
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
  if (vote.travel) travel();              // (here, between frames, so nothing is half done)

  updateTextures();
  updateScreen(nullptr, idleScreen);
  for (Player& p : players) {
    if (p.inUse) updatePlayer(p);
  }
  if (vote.open) return true;             // the world waits while everyone decides about a gate
  updateRooms();

  bool moversDue = millis() - lastMoverStep >= MOVER_STEP_MS;
  if (moversDue) lastMoverStep = millis();
  for (int c = 0; c < numRooms && !worldReset; c++) {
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
    p.entered = {p.up, p.maxHp, p.keys};   // (joining partway through a level: with nothing)
    showText(p, "MOVE", false);
    return id;
  }
  return -1;
}

void removePlayer(int id) {
  if (id < 0 || id >= MAX_PLAYERS || !players[id].inUse) return;
  Player& p = players[id];
  bool wasInWorld = inWorld(p);
  p.inUse = false;
  forgetPiles(p);                         // their '9's and '8's go with them...
  if (wasInWorld) dropBelongings(p, false);   // ...but their keys stay, for everyone else
  for (Shot& s : shots) {                 // the next player to get this id shouldn't inherit these
    if (s.byPlayer == id) s.byPlayer = -1;
  }
  if (vote.open) countVotes();            // (without them, everyone left might be going, or nobody)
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
// in Gambeson Level Maker, and stored in each level's POWER_UPS list in level.h.
// =====================================================================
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
    case POWER_C:                     // hold A and B together to send out a ghost
      p.up.ghost = true;
      break;
    case POWER_IMMACULACY:            // +1 max health, and heals you fully
      if (p.maxHp < MAX_HP) p.maxHp++;
      break;
  }
  if (announce) showText(p, powerUpName(power), power == POWER_IMMACULACY);
}

// Gives you a '9' or an '8', by its number in the world (see PICKUPS in level.h): a sword
// upgrade, or a '9' and its power-up. announce: show what it was (and pause you). Returns
// the power-up it gave, or -1.
int gainItem(Player& p, int item, bool announce) {
  p.up.taken.add(item);
  p.up.holding.add(item);
  const Pickup& what = PICKUPS.at[item];
  if (what.kind == T_SWORD) {
    p.up.swords++;
    if (announce) showPicture(p, SWORD_ICON);
    return -1;
  }
  p.up.nines++;
  if (what.power >= 0) givePowerUp(p, (PowerUp)what.power, announce);
  return what.power;
}

// =====================================================================
// World
// =====================================================================
// The whole game starts over (when everyone has left): the first level, every level as
// it was built, and every pile gone
void resetWorld() {
  endVote();
  for (Pile& pile : piles) pile.active = false;
  for (Player& p : players) {
    p.keys = 0;
    p.up = Upgrades();
  }
  enterLevel(0, NO_SPOT);
  worldReset = true;
}

// Everyone comes into a level: by a gate (arrival: its square), or NO_SPOT as the game starts.
// What each player has now is what they'll start it over with, if they all die here.
void enterLevel(int number, Spot arrival) {
  loadLevel(number);
  arrivedAt = arrival;
  visit++;
  findStarts(arrival);
  for (Player& p : players) p.entered = {p.up, p.maxHp, p.keys};
}

// Everyone died: the level starts over from where they came into it, with everything in
// it as it was built, and everyone with what they had then, at full health. Piles left
// here on an earlier visit stay (what's in them isn't in anyone's kit); newer ones go.
void restartLevel() {
  endVote();
  for (Pile& pile : piles) {
    if (pile.level == levelNumber && pile.visit == visit) pile.active = false;
  }
  loadLevel(levelNumber);
  findStarts(arrivedAt);
  for (Player& p : players) {
    p.up = p.entered.up;
    p.hp = p.maxHp = p.entered.maxHp;
    p.keys = p.entered.keys;
  }
  worldReset = true;
}

// Copies a level from storage into RAM, as it was built: whatever level was there is gone
// (its doors close again, its enemies come back). Who's taken which '9's and '8's isn't
// part of a level, so those stay taken.
void loadLevel(int number) {
  level = &LEVELS[number];
  levelNumber = number;
  numRooms = level->numRooms;
  firstPickup = FIRST_PICKUP.at[number];
  numMovers = 0;
  numHunters = 0;
  int pickupCount = 0;
  for (int c = 0; c < numRooms; c++) {
    roomAwake[c] = false;
    roomSlot[c] = -1;
    guardFrom[c] = guardUntil[c] = 0;
    for (int i = 0; i < CELL_SIZE; i++) {
      char t = level->rooms[c].map[i];
      int x = i % WIDTH, y = i / WIDTH;
      if (isStart(t)) t = T_EMPTY;       // (findStarts reads those from the map)
      if (isMover(t)) {
        bool horizontal = (t == T_MOVER_X || t == T_PHASER_X);
        bool phases = (t == T_PHASER_X || t == T_PHASER_Y);
        int dx = horizontal ? 1 : 0, dy = horizontal ? 0 : -1;
        movers[numMovers++] = { c, x, y, dx, dy, phases, x, y, dx, dy };
        t = T_EMPTY;
      }
      pickupId[c][i] = 0;
      if (isPickup(t)) {                  // numbered in the same order as PICKUPS in level.h
        pickupId[c][i] = ++pickupCount;
        t = T_EMPTY;
      }
      if (t == T_HUNTER) {               // a 'b': it moves on its own, so the square is just floor
        Hunter& h = hunters[numHunters++];
        h = Hunter();
        h.alive = true;
        h.cell = c;
        h.x = x;
        h.y = y;
        h.hp = HUNTER_HP;
        h.routeExit = -2;
        h.hurtBy = NOBODY;
        t = T_EMPTY;
      }
      tiles[c][i] = t;
      tileHp[c][i] = hasHealth(t) ? ENEMY_HP : t == T_SHOT_DOOR ? SHOT_DOOR_HP : 0;
    }
  }
  numEntrances = 0;                       // the entrances, in level.h's order (so, room by room)...
  forEachEntrance(*level, [](int c, int side, int from, int to, int other) {
    entrances[numEntrances++] = {(int16_t)c, (uint8_t)side, (uint8_t)from, (uint8_t)to, (int16_t)other};   // across: below
  });
  for (int e = 0; e < numEntrances; e++) {   // ...and which is across from each (among the other room's)
    Entrance& here = entrances[e];
    int other = here.across, low = 0, high = numEntrances;
    while (low < high) {
      int middle = (low + high) / 2;
      if (entrances[middle].cell < other) low = middle + 1;
      else high = middle;
    }
    for (int f = low; f < numEntrances && entrances[f].cell == other; f++) {
      if (entrances[f].side == (here.side + 2) % 4 && entrances[f].from == here.from) here.across = f;
    }
  }
  clearShots(-1);
}

// Where players spawn in the level just loaded: at its 'U', if it has one. Otherwise at the
// gate they came in by (arrival), until someone finds the room with the 'u' (see
// updateRooms); or, when the game starts (no arrival), at the 'u'.
void findStarts(Spot arrival) {
  homeCell = -1;
  if (findTile(T_SPAWN_ALL, spawnCell, spawnX, spawnY)) return;
  findTile(T_PLAYER, homeCell, homeX, homeY);
  int gateRoom = arrival.x >= 0 ? findRoom(*level, arrival.cellX, arrival.cellY) : -1;
  if (gateRoom >= 0) {
    spawnCell = gateRoom;
    spawnX = arrival.x;
    spawnY = arrival.y;
    return;
  }
  if (homeCell >= 0) {
    spawnCell = homeCell;
    spawnX = homeX;
    spawnY = homeY;
    homeCell = -1;
    return;
  }
  spawnCell = 0;                          // no start at all: the middle of the first room
  spawnX = WIDTH / 2;
  spawnY = HEIGHT / 2;
}

// Where this character first is in the level's map, as it was built. False (and nothing
// changed) if it isn't there.
bool findTile(char t, int& cell, int& x, int& y) {
  for (int c = 0; c < numRooms; c++) {
    const char* at = strchr(level->rooms[c].map, t);
    if (!at) continue;
    int i = at - level->rooms[c].map;
    cell = c;
    x = i % WIDTH;
    y = i / WIDTH;
    return true;
  }
  return false;
}

// Clears everything a player had, and takes them out of the world. The '9's and '8's
// they'd used up stay used up for them: they're in their pile now (or the world resets).
void resetPlayer(Player& p) {
  p.spawned = false;
  p.faceX = 1; p.faceY = 0;
  p.hp = p.maxHp = START_HP;
  p.keys = 0;
  Upgrades fresh = {};
  fresh.taken = p.up.taken;
  p.up = fresh;
  p.shielded = p.bArmed = p.ghost = p.swinging = false;
  p.hurtAt = millis() - HURT_MS;
  p.sound.song = nullptr;
  stopRunning(p);
}

// Puts a player on the free square closest to where players spawn (see findStarts)
void spawnPlayer(Player& p) {
  int i = nearestFreeSquare(spawnCell, spawnX, spawnY);   // (not on a pile: it would pick it up)
  p.cell = spawnCell;
  p.x = i >= 0 ? i % WIDTH : spawnX;      // (a room with no free square at all: on the spawn itself)
  p.y = i >= 0 ? i / WIDTH : spawnY;
  p.spawned = true;
  p.hasPrev = false;
#ifdef GAMBESON_TEST
  applyTestPlayer(p);                     // the Level Maker's test tool: the player you chose
#endif
  // PLAY_SONG(p, SONG_MAIN);             // uncomment for background music
}

// A room runs while someone is in it. Entering an empty room gives you one
// fire cycle before its enemies act. When the last player leaves, its shots
// vanish, its moving walls go back to where they started, and its switches go off.
// And the first player into the room with the 'u' makes it where everyone spawns.
void updateRooms() {
  bool someone[LARGEST.rooms] = {};
  for (Player& p : players) {
    if (!inWorld(p)) continue;
    someone[p.cell] = true;
    if (p.cell == homeCell) {
      spawnCell = homeCell;
      spawnX = homeX;
      spawnY = homeY;
      homeCell = -1;
    }
  }
  for (int k = 0; k < numHunters; k++) {  // an awake 'b' keeps its room going
    if (hunters[k].alive && hunters[k].awake) someone[hunters[k].cell] = true;
  }
  for (int c = 0; c < numRooms; c++) {
    if (someone[c] && !roomAwake[c]) {   // waking up: borrow a free set of enemy timers
      bool used[MAX_AWAKE] = {};
      for (int other = 0; other < numRooms; other++) {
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
      memset(guardShot[roomSlot[c]], 0, sizeof(guardShot[0]));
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
      updateSwitches(c, true);
    }
    roomAwake[c] = someone[c];
  }
}

// Once nobody is left in the world: if anyone's still in the game (dead, or not started),
// the level starts over; if everyone has left, the whole game does
void resetIfEmpty() {
  if (anyoneInWorld()) return;
  if (playersInGame() > 0) restartLevel();
  else resetWorld();
}

bool anyoneInWorld() {
  for (Player& p : players) {
    if (inWorld(p)) return true;
  }
  return false;
}

// =====================================================================
// Gates ('1' to '6'). Walking into one asks everyone whether to go through it: they
// each see who's going (see drawScores), and any button changes their mind. Whoever
// walked into it starts out going. If nobody is, everyone plays on where they were;
// if everyone is, they all go (see travel). While they decide, the world waits.
// =====================================================================
void enterGate(Player& p, int cell, int x, int y) {
  int to = level->gates[tileAt(cell, x, y) - '1'];
  const GateExit* exit = nullptr;         // where this square of the gate leads
  for (int e = 0; e < level->numExits && !exit; e++) {
    const GateExit& at = level->exits[e];
    if (at.cellX == level->rooms[cell].x && at.cellY == level->rooms[cell].y && at.x == x && at.y == y) exit = &at;
  }
  if (to < 0 || !exit) return;            // it leads nowhere: it's just a wall
  vote = {true, to, {exit->toCellX, exit->toCellY, exit->toX, exit->toY}, false};
  for (Player& other : players) {
    if (asked(other)) askAboutGate(other, &other == &p);
  }
  countVotes();
}

// Everyone playing is asked, and everyone on the death screen. Anyone still on the title
// screen is asked once they leave it (see pressOnScreen).
bool asked(const Player& p) { return inWorld(p) || (p.inUse && p.screen.mode == SCR_DEAD); }

// Puts a player on the gate screen: going, or not (yet)
void askAboutGate(Player& p, bool going) {
  Screen& s = p.screen;
  if (s.mode == SCR_HEALTH || (s.mode == SCR_TEXT && s.thenHealth)) p.hp = p.maxHp;   // IMMACULACY's screen was healing them
  p.voting = true;
  p.going = going;
  p.screenBefore = s.mode;
  pauseInput(p);
  p.swinging = false;
  s.mode = SCR_GATE;
  PLAY(p, SND_GATE);
}

void changeMind(Player& p) {
  p.going = !p.going;
  PLAY(p, SND_TICK);
  countVotes();
}

// Nobody going: everyone plays on. Everyone going: they go, at the start of the next frame.
void countVotes() {
  int voters = 0, going = 0;
  for (const Player& p : players) {
    if (!p.inUse || !p.voting) continue;
    voters++;
    going += p.going;
  }
  if (going == 0) endVote();
  else if (going == voters) vote.travel = true;
}

// Everyone goes back to what they were doing before they were asked
void endVote() {
  vote = GateVote();
  for (Player& p : players) {
    if (!p.inUse || !p.voting) continue;
    p.voting = false;
    if (p.spawned) {
      p.screen.mode = SCR_PLAY;
    } else {                              // the death screen, or the title screen
      showText(p, "MOVE", false);
      if (p.screenBefore == SCR_DEAD) p.screen.mode = SCR_DEAD;
    }
  }
}

// Everyone through the gate, to the square of it that it leads to (or to its level's 'U'), each
// on the free square nearest it, with their keys and whatever they're carrying. Piles stay
// in the old level, for when they're back. Anyone who was dead comes back on the way (with
// nothing: what they had is in their pile).
void travel() {
  enterLevel(vote.toLevel, vote.to);
  for (Player& p : players) {
    if (!p.inUse || !(p.voting || p.spawned)) continue;
    if (p.ghost) ghostGone(p);
    p.voting = false;
    p.screen.mode = SCR_PLAY;
    spawnPlayer(p);
    PLAY(p, SND_TELEPORT);
  }
  vote = GateVote();
}

// =====================================================================
// Squares
// =====================================================================
char& tileAt(int cell, int x, int y) { return tiles[cell][y * WIDTH + x]; }

bool inBounds(int x, int y) { return x >= 0 && x < WIDTH && y >= 0 && y < HEIGHT; }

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

// The '9' or '8' on a square, by its number in the world (see PICKUPS in level.h), or -1
int itemAt(int cell, int i) {
  return pickupId[cell][i] ? firstPickup + pickupId[cell][i] - 1 : -1;
}

// What a player sees on a square: the tile, or on empty floor, a '9' or '8' they haven't taken
char seenAt(const Player& viewer, int cell, int x, int y) {
  int i = y * WIDTH + x, item = itemAt(cell, i);
  if (tiles[cell][i] == T_EMPTY && item >= 0 && !viewer.up.taken.has(item)) return PICKUPS.at[item].kind;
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

// Floor with nothing on it: no tile, pile, moving wall, player, shield, or 'b'. Enemies
// only ever step (or get pushed) onto bare floor.
bool bareFloor(int cell, int x, int y) {
  return inBounds(x, y) && tileAt(cell, x, y) == T_EMPTY && !pileAt(cell, y * WIDTH + x) && walkable(cell, x, y);
}

// Squares a player could ever walk across: nothing solid, and not fire (people, moving
// walls and the like move, so they don't count)
bool canWalkThrough(char t) { return !blocks(t) && t != T_FIRE; }

// The bare floor nearest (x, y) that has no '9' or '8' on it either: where players join,
// and where piles land. Nearest by walking, never through a wall or fire, so it's always
// somewhere you can get to from (x, y). (x, y) itself can be solid, like a gate. If no free
// square can be walked to, the nearest in a straight line; -1 if the room has none at all.
int nearestFreeSquare(int cell, int x, int y) {
  auto isFree = [&](int i) { return bareFloor(cell, i % WIDTH, i / WIDTH) && !pickupId[cell][i]; };
  int start = y * WIDTH + x, queue[CELL_SIZE], head = 0, tail = 0;
  bool seen[CELL_SIZE] = {};
  queue[tail++] = start;
  seen[start] = true;
  while (head < tail) {                   // outward from (x, y), one step at a time
    int i = queue[head++];
    if (isFree(i)) return i;
    if (i != start && !canWalkThrough(tiles[cell][i])) continue;
    for (int d = 0; d < 4; d++) {
      int nx = i % WIDTH + DIRS[d][0], ny = i / WIDTH + DIRS[d][1];
      if (!inBounds(nx, ny) || seen[ny * WIDTH + nx]) continue;
      seen[ny * WIDTH + nx] = true;
      queue[tail++] = ny * WIDTH + nx;
    }
  }
  for (int dist = 0; dist < WIDTH + HEIGHT; dist++) {
    for (int i = 0; i < CELL_SIZE; i++) {
      int sx = i % WIDTH, sy = i / WIDTH;
      if (abs(sx - x) + abs(sy - y) == dist && isFree(i)) return i;
    }
  }
  return -1;
}

// The square one step from (x, y) that way: in the next room if that's off the edge.
// False if there's no room there. Everything that moves square by square uses this.
bool nextSquare(int cell, int x, int y, int dx, int dy, int& toCell, int& toX, int& toY) {
  toCell = cell;
  toX = x + dx;
  toY = y + dy;
  if (inBounds(toX, toY)) return true;
  toCell = findRoom(*level, level->rooms[cell].x + dx, level->rooms[cell].y + dy);
  toX = (toX + WIDTH) % WIDTH;
  toY = (toY + HEIGHT) % HEIGHT;
  return toCell >= 0;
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

// Enemies that nothing can push or hurt right now (except their own reflected shots):
// 'h', and an 'H' while its silver shield is up
bool silverNow(int cell, char t) { return t == T_SILVER || (t == T_GUARD && guardShielded(cell)); }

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
  p.in.ghostHold = false;                 // A or B: a new hold (see updatePlayer for C's ghost)
  pressAction(p, button);
}

void onRelease(Player& p, int button) {
  if (p.in.swallowRelease[button]) {
    p.in.swallowRelease[button] = false;
    return;
  }
  if (p.screen.mode != SCR_PLAY) return;

  if (button == BTN_B && p.bArmed && p.in.ghostHold) {   // C: this hold made a ghost. No volley, and
    p.bArmed = false;                                     // the shield stays up while the ghost is out
    if (!p.ghost) p.shielded = false;
  } else if (button == BTN_B && p.bArmed) {
    releaseB(p);
  } else if (p.in.heldDir >= 0 && buttonDir(button) == p.in.heldDir) {
    stopRunning(p);                       // RUN: letting go stops running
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
    if (shieldCharged(p)) raiseShield(p); // (AEGIS: at once)
    else if (!p.up.blast) PLAY(p, SND_CHARGE);
  }
}

// B has been held long enough for the shield: at once with AEGIS, otherwise
// HOLD_MS. That's when the shield rises (see updatePlayer), and it's what LIGHTNING
// needs, whatever's happened to the shield since (pushed down, say, or broken).
bool shieldCharged(const Player& p) {
  return p.bArmed && (p.up.aegis || millis() - p.in.pressedAt[BTN_B] >= HOLD_MS);
}

// Letting go of B lowers your shield and fires one volley: every shot your power-ups
// give you, all together, from your square the way you're facing. BLAST gives a shot;
// LIGHTNING gives a shot if B was held long enough for the shield (with AEGIS, always).
// They fly side by side at the same speed, so a LIGHTNING you don't steer looks like one
// shot doing both their damage. Steer it away, and the BLAST keeps going straight.
void releaseB(Player& p) {
  const struct { bool fires; int kind; } volley[] = {
    {p.up.blast, SHOT_BLAST},
    {p.up.lightning && shieldCharged(p), SHOT_LIGHTNING},
  };
  p.bArmed = p.shielded = false;
  bool fired = false;
  for (const auto& shot : volley) {
    if (shot.fires && fireShot(p.cell, p.x, p.y, p.faceX, p.faceY, shot.kind, -1, p.id)) fired = true;
  }
  if (!fired) return;
  PLAY(p, SND_SHOOT);
  alertGuards(p.cell);
}

// A direction. aSwings: holding A turns it into a swing that way (with B held
// too, the shield then goes that way, once the sword's past). LUNGE presses the
// held direction for you as A goes down, and that one is a real step.
void pressDirection(Player& p, int dir, bool aSwings) {
  if (p.up.lightning && steerShots(p, dir)) return;   // LIGHTNING: steer instead of moving
  if (!p.ghost && aSwings && p.in.held[BTN_A]) {   // holding A: swing that way instead of moving
    p.faceX = DIRS[dir][0];
    p.faceY = DIRS[dir][1];
    startSwing(p);
    if (p.shielded) {                     // holding B too: the shield goes to that side once the sword's done with it
      p.shieldShown = false;
      p.shieldWaiting = true;
    }
    return;
  }
  if (!p.ghost && p.bArmed) {             // holding B: turn instead of moving (a ghost just moves)
    p.faceX = DIRS[dir][0];
    p.faceY = DIRS[dir][1];
    if (p.shielded) pointShield(p);       // the shield goes to the square you're facing
    return;
  }
  if ((p.up.run || p.ghost) && p.in.heldDir != dir) {   // RUN (a ghost always has it): keep holding to run. (Noted before the step:
    p.in.heldDir = dir;                   // if the step pauses you on a text screen, that stops it; into another
    p.in.running = false;                 // room, the wait starts over: see placePlayer.)
    p.in.runAt = millis() + RUN_HOLD_MS;    
  }
  step(p, dir);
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

// RUN: stops running, and the direction being held no longer counts. Pressing one
// again (after letting go) starts over.
void stopRunning(Player& p) {
  p.in.heldDir = -1;
  p.in.running = false;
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
  if (shieldCharged(p) && !p.shielded) raiseShield(p);
  // C: holding A and B together makes a ghost, once both have been held HOLD_MS and the
  // shield has been up a sword-swing tick (with AEGIS it rose at once). One a hold.
  unsigned long bothSince = p.in.pressedAt[BTN_A] > p.in.pressedAt[BTN_B] ? p.in.pressedAt[BTN_A] : p.in.pressedAt[BTN_B];
  if (p.up.ghost && !p.ghost && !p.in.ghostHold && p.in.held[BTN_A] && p.bArmed && p.shielded
      && now - bothSince >= HOLD_MS && now - p.shieldUpAt >= MELEE_FLASH_MS) {
    p.in.ghostHold = true;
    startGhost(p);
  }
  // RUN: after holding a direction for RUN_HOLD_MS, keep moving until released
  if (p.in.heldDir >= 0 && canBeHit(p)) {
    if (!p.in.running && (long)(now - p.in.runAt) >= 0) {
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
  int cell, x, y;
  if (!nextSquare(p.cell, p.x, p.y, dx, dy, cell, x, y)) return;   // the edge of the map
  char& t = tileAt(cell, x, y);
  if (isGate(t)) {                        // walking into a gate: everyone's asked whether to go through it
    enterGate(p, cell, x, y);
    return;
  }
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
  if (newRoom) {
    if (p.ghost) ghostGone(p);            // a ghost can't follow you out of its room
    p.in.running = false;                 // RUN: in a new room, a longer wait before you run on (keep
    p.in.runAt = millis() + RUN_ROOM_HOLD_MS;   // holding to run on, or let go in the meantime to stop)
  }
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
  Pile* pile = pileSeen(p, p.cell, i);
  if (pile) {
    takePile(p, *pile, true);
    return;
  }
  int item = itemAt(p.cell, i);
  if (item >= 0 && !p.up.taken.has(item)) {   // gone for this player only
    PLAY(p, SND_PICKUP);
    gainItem(p, item, true);
  }
}

// Loses health, unless your shield is on your own square. by: the player who did it
// (they get the kill), or NOBODY. Fire and moving walls call killPlayer() instead.
void hurtPlayer(Player& p, int damage, int by, bool evenIfFlashing) {
  if (!canBeHit(p) || (!evenIfFlashing && millis() - p.hurtAt < HURT_MS)) return;
  if (shieldAt(p.cell, p.x, p.y) == &p) {   // your shield is on you: it takes the hit
    shieldHit(p);
    return;
  }
  p.hurtAt = millis();
  p.hp -= damage;
  if (p.hp > 0) {
    PLAY(p, SND_HURT);
    return;
  }
  if (by != p.id) creditKill(by);
  killPlayer(p);
}

// Finishing off an enemy or a player counts toward your score (see score())
void creditKill(int by) {
  if (by >= 0 && by < MAX_PLAYERS && players[by].inUse) players[by].kills++;
}

// You go to the death screen to respawn. If others play on, you leave a pile where
// you died: your keys, for anyone, and your '9's and '8's, for you to pick up again.
// If not, the level starts over (see restartLevel).
void killPlayer(Player& p) {
  p.lastScore = score(p);
  p.deaths++;
  p.spawned = false;                      // out of the world first, so its square is free for the pile
  if (anyoneInWorld()) dropBelongings(p, true);
  resetPlayer(p);
  PLAY(p, SND_DIE);
  showText(p, "MOVE", false);
  p.screen.mode = SCR_DEAD;
  resetIfEmpty();
}

// Leaves your keys in one pile, on the free square nearest you that you could walk to
// (where you are, if it's free). upgradesToo (when you die): the '9's and '8's you're
// carrying go in it too, seen and picked up by you alone. Only for a player already out
// of the world (dead or gone), so their own square counts as free.
void dropBelongings(Player& p, bool upgradesToo) {
  bool carrying = upgradesToo && p.up.holding.any();
  if (p.keys <= 0 && !carrying) return;
  // Walked into fire (or onto anything else you can't stand on): from the square you came
  // from, so it's never on the far side of what got you
  bool fromBefore = p.hasPrev && !canWalkThrough(tileAt(p.cell, p.x, p.y));
  int cell = fromBefore ? p.prevCell : p.cell;
  int square = fromBefore ? nearestFreeSquare(cell, p.prevX, p.prevY) : nearestFreeSquare(cell, p.x, p.y);
  if (square < 0) return;                 // (a room with no free square at all)
  Pile* pile = &piles[0];                 // a free pile, or else the oldest one
  for (Pile& other : piles) {
    if (!other.active) {
      pile = &other;
      break;
    }
    if (other.made < pile->made) pile = &other;
  }
  *pile = Pile();
  pile->active = true;
  pile->level = levelNumber;
  pile->visit = visit;
  pile->cell = cell;
  pile->square = square;
  pile->keys = p.keys;
  pile->owner = carrying ? p.id : -1;
  pile->made = millis();
  if (carrying) pile->items = p.up.holding;
  p.keys = 0;
}

// Someone's leaving the game: the '9's and '8's waiting for them in piles go with them
// (so whoever gets their player number next doesn't find them). The keys stay.
void forgetPiles(const Player& p) {
  for (Pile& pile : piles) {
    if (!pile.active || pile.owner != p.id) continue;
    pile.items = ItemSet();
    pile.owner = -1;
    pile.active = pile.keys > 0;
  }
}

// The pile on a square of the level being played, if there's one
Pile* pileAt(int cell, int i) {
  for (Pile& pile : piles) {
    if (pile.active && pile.level == levelNumber && pile.cell == cell && pile.square == i) return &pile;
  }
  return nullptr;
}

// The pile on this square, if there's anything in it for this player: keys, or their
// own '9's and '8's. Anyone else's '9's and '8's are invisible to them.
Pile* pileSeen(const Player& viewer, int cell, int i) {
  Pile* pile = pileAt(cell, i);
  if (pile && (pile->keys > 0 || (pile->owner == viewer.id && pile->items.any()))) return pile;
  return nullptr;
}

// Picking up a pile gives you its keys (keysToo: not for your ghost), and if it's yours,
// your '9's and '8's (their power-ups' names scroll by, if announce). Someone else's stay
// there, for them.
void takePile(Player& p, Pile& pile, bool keysToo, bool announce) {
  if (keysToo) {
    p.keys += pile.keys;
    pile.keys = 0;
  }
  bool mine = pile.owner == p.id;
  char names[128] = "";
  bool immaculacy = false, sword = false;
  for (int item = 0; item < WORLD_PICKUPS && mine; item++) {
    if (!pile.items.has(item)) continue;
    int power = gainItem(p, item, false);
    sword = sword || PICKUPS.at[item].kind == T_SWORD;
    if (power < 0) continue;
    immaculacy = immaculacy || power == POWER_IMMACULACY;
    if (names[0]) strncat(names, " ", sizeof(names) - strlen(names) - 1);
    strncat(names, powerUpName((PowerUp)power), sizeof(names) - strlen(names) - 1);
  }
  if (mine) pile.items = ItemSet();
  pile.active = pile.keys > 0 || pile.items.any();   // (what's left for someone else)
  if (!announce) return;
  PLAY(p, SND_PICKUP);
  if (names[0]) showText(p, names, immaculacy);
  else if (sword) showPicture(p, SWORD_ICON);
}

// The scoreboard's number: the '9's and '8's you're holding, plus every kill and minus
// every death since you joined (see the SCORE_ settings in pixel_config.h)
int score(const Player& p) {
  return SCORE_PER_NINE * p.up.nines + SCORE_PER_EIGHT * p.up.swords + SCORE_PER_KILL * p.kills + SCORE_PER_DEATH * p.deaths;
}

// =====================================================================
// Shield (B): a block that starts on your own square
// =====================================================================
// Raised, it covers you from every side. Pressing a direction while holding B
// points it at the square that way (pushing whoever's there, see pointShield).
// If that square is blocked, the shield stays raised but hidden, and shows up
// again as soon as you point it somewhere open: you never have to raise it again.
void raiseShield(Player& p) {
  p.shielded = p.shieldShown = true;
  p.shieldWaiting = false;                // a fresh shield: nothing left over from an earlier swing
  p.shieldX = p.x;
  p.shieldY = p.y;
  p.shieldHits = 0;
  p.shieldUpAt = millis();
  PLAY(p, SND_SHIELD);
}

// Pointed at someone (an enemy, a 'b', or another player), the shield pushes them one
// square straight away from you, then takes their place. If they can't be pushed
// (something behind them), they're hurt instead, and the shield stays hidden. Either way,
// that costs the shield a hit, like being attacked. Anything else in the way just hides it.
void pointShield(Player& p) {
  int x = p.x + p.faceX, y = p.y + p.faceY;
  p.shieldShown = false;
  if (!inBounds(x, y) || moverAt(p.cell, x, y) || shieldAt(p.cell, x, y)) return;
  Shove result = shove(p.cell, x, y, p.faceX, p.faceY, p.id);
  if (result == SHOVE_NOTHING || result == SHOVE_PUSHED) {
    p.shieldShown = true;
    p.shieldX = x;
    p.shieldY = y;
  }
  if (result == SHOVE_PUSHED || result == SHOVE_PINNED) shieldHit(p);
}

// A shield pushing whatever's on (x, y) one square that way:
//   SHOVE_NOTHING  bare floor: nothing to push
//   SHOVE_PUSHED   it moved
//   SHOVE_PINNED   it had nowhere to go, so it was hurt: SHIELD_DAMAGE to an enemy or a
//                  'b', PLAYER_DAMAGE to a player
//   SHOVE_BLOCKED  something that can't be pushed or hurt: a wall, a silver enemy, or a
//                  player paused on a text screen
// by: whose shield it is (a pin that kills is their kill).
// (A player whose shield is on them isn't shoved at all: shields stop shields, see pointShield.)
Shove shove(int cell, int x, int y, int dx, int dy, int by) {
  Hunter* h = hunterAt(cell, x, y);
  if (h) {
    if (pushHunter(*h, dx, dy)) return SHOVE_PUSHED;
    hurtHunter(*h, SHIELD_DAMAGE, dx, dy, by);
    return SHOVE_PINNED;
  }
  Player* other = playerAt(cell, x, y);
  if (other) {
    if (!canBeHit(*other)) return SHOVE_BLOCKED;
    if (pushPlayer(*other, dx, dy)) return SHOVE_PUSHED;
    hurtPlayer(*other, PLAYER_DAMAGE, by);
    return SHOVE_PINNED;
  }
  char t = tileAt(cell, x, y);
  if (!isEnemy(t)) return t == T_EMPTY ? SHOVE_NOTHING : SHOVE_BLOCKED;
  if (silverNow(cell, t)) return SHOVE_BLOCKED;
  if (pushEnemy(cell, x, y, dx, dy)) return SHOVE_PUSHED;
  damageTile(cell, x, y, SHIELD_DAMAGE, by);
  return SHOVE_PINNED;
}

// Something hit your shield. After SHIELD_BREAK_HITS hits it breaks, and you're
// knocked back to the square you were on before this one. Anything from a 'b'
// (its shots and its sweep) counts as all of them at once.
void shieldHit(Player& p, int hits) {
  PLAY(p, SND_BLOCK);
  p.shieldHits += hits;
  if (p.shieldHits < SHIELD_BREAK_HITS) return;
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

// The ghost's gone (caught, ended, or left behind in another room). The shield your
// body kept up while it was out goes down, unless you're holding B, and the ghost's
// running stops with it (unless you have RUN yourself).
void ghostGone(Player& p) {
  p.ghost = false;
  if (!p.bArmed) p.shielded = false;
  if (!p.up.run) stopRunning(p);
}

// Teleporting only works if nobody else is standing where the ghost is. A 'p' under
// your ghost is destroyed as you arrive (your kill).
void endGhost(Player& p, bool teleport) {
  if (!p.ghost) return;
  ghostGone(p);
  Player* there = playerAt(p.cell, p.ghostX, p.ghostY);
  if (!teleport || (there && there != &p)) return;
  if (tileAt(p.cell, p.ghostX, p.ghostY) == T_PINK) {
    damageTile(p.cell, p.ghostX, p.ghostY, tileHp[p.cell][p.ghostY * WIDTH + p.ghostX], p.id);   // all its health
  }
  p.shielded = false;                     // (it stays with your body's old square: held, B brings it back up on you)
  p.x = p.ghostX;
  p.y = p.ghostY;
  p.hasPrev = false;                      // teleported: no knockback from here
  PLAY(p, SND_TELEPORT);
  stepOn(p);
  if (inWorld(p)) checkShots(p.cell);
}

void killGhost(Player& p) {
  ghostGone(p);
  PLAY(p, SND_DMG);
}

// The ghost is blocked like you are, except that it passes through 'p' unharmed. It
// can't leave its room, and the one thing it picks up is your own '9's and '8's from
// your piles (even under a 'p' that got you). It turns you, too: jump to it, and you
// swing the way it last went.
void moveGhost(Player& p, int dir) {
  p.faceX = DIRS[dir][0];
  p.faceY = DIRS[dir][1];
  if (p.ghostMoves >= MAX_GHOST_MOVES) return;
  int x = p.ghostX + DIRS[dir][0], y = p.ghostY + DIRS[dir][1];
  if (!inBounds(x, y) || moverAt(p.cell, x, y)) return;
  char t = tileAt(p.cell, x, y);
  if (blocks(t) && t != T_PINK) return;
  Player* there = playerAt(p.cell, x, y);
  if (there && there != &p) return;
  p.ghostX = x;
  p.ghostY = y;
  p.ghostMoves++;
  PLAY(p, SND_MOVE);
  if (t == T_FIRE) {
    killGhost(p);
    return;
  }
  Pile* pile = pileAt(p.cell, y * WIDTH + x);
  if (pile && pile->owner == p.id) takePile(p, *pile, false);
  if (p.ghost) checkShots(p.cell);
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
// the way they came; a slanted shot you're in the way of goes back along its
// line), hurts enemies and other players, breaks secret walls, and turns
// switches on. A silver H only takes reflected shots.
void swingHits(Player& p, int x, int y) {
  for (Shot& s : shots) {
    if (!s.active || s.kind != SHOT_ENEMY || s.cell != p.cell || s.x != x || s.y != y) continue;
    int dx = sign(x - p.x), dy = sign(y - p.y);
    bool corner = dx != 0 && dy != 0;
    if ((s.lineX || s.lineY) && (onShotPath(s, p.x, p.y) || corner)) {
      // A slanted shot, and you're in its way (or hit it from a corner): back along
      // its line, to whoever fired it
      s.kind = SHOT_REFLECTED;
      s.byPlayer = p.id;
      if (s.fromTile >= 0) aimAlongLine(s, s.fromTile % WIDTH, s.fromTile / WIDTH);
      else {
        s.lineX = -s.lineX;
        s.lineY = -s.lineY;
        s.startX = s.x;
        s.startY = s.y;
        s.lineSteps = 0;
      }
      PLAY(p, SND_REFLECT);
      continue;
    }
    s.lineX = s.lineY = 0;                // otherwise it goes straight, like any other shot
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
    hurtHunter(*hunter, MELEE_DAMAGE, sign(x - p.x), sign(y - p.y), p.id);
  } else if (hasHealth(t) && !(t == T_GUARD && guardShielded(p.cell))) {
    damageTile(p.cell, x, y, MELEE_DAMAGE, p.id);
  } else if (t == T_SECRET) {
    t = T_EMPTY;
    PLAY_IN(p.cell, SND_SECRET);
  } else if (isSwitch(t)) {
    switchOn(p.cell, y * WIDTH + x);
  }
  Player* other = playerAt(p.cell, x, y);
  if (other && other != &p) hurtPlayer(*other, PLAYER_DAMAGE, p.id);
}

// =====================================================================
// Enemies
// =====================================================================
// Whatever's on a square with health (an enemy, or an 'o') loses some, and at none it's
// gone. by: the player who did it (killing an enemy counts for them), or NOBODY.
void damageTile(int cell, int x, int y, int damage, int by) {
  int i = y * WIDTH + x;
  char& t = tiles[cell][i];
  tileHp[cell][i] -= damage;
  if (tileHp[cell][i] > 0) {
    PLAY_IN(cell, SND_DMG);
    return;
  }
  bool door = t == T_SHOT_DOOR;
  t = T_EMPTY;
  if (door) {
    PLAY_IN(cell, SND_DOOR);
  } else {
    creditKill(by);
    PLAY_IN(cell, SND_DMG);
  }
}

// Every enemy acts on its own timer:
//   'e' and 'h' shoot at every player lined up with them ('h' also sees ghosts)
//   'E' steps toward the closest player, or hits them if already next to them
//   'H' red: each ENEMY_FIRE_MS it steps like an 'E', and a quarter of the
//       way to the next step it shoots like an 'e' (see guardTurn).
//       silver (shield up): can't move, shoots like 'h'. It never sees players
//       in ghost mode, and keeps its shield up while anyone in the room is one.
//   'P' shoots at every player it can see, along the pixel line to them, at any
//       angle (see shootAtAnyAngle)
//   'p' doesn't act on its own: each room's 'p' spreads together (see spreadPink)
//   'z' fires every open direction, 'Z' does too but only when someone lines up
void updateEnemies(int cell) {
  updateGuards(cell);
  spreadPink(cell);
  updateSwitches(cell, false);
  unsigned long now = millis();
  for (int i = 0; i < CELL_SIZE && !worldReset; i++) {
    char t = tiles[cell][i];
    bool silverGuard = (t == T_GUARD) && guardShielded(cell);
    if (t == T_GUARD && !silverGuard) {   // a red H runs on its own turn: see guardTurn
      guardTurn(cell, i, now);
      continue;
    }
    unsigned long rate;
    switch (t) {
      case T_ENEMY:
      case T_CHASER:     rate = ENEMY_FIRE_MS;  break;
      case T_SILVER:     rate = SILVER_FIRE_MS; break;
      case T_GUARD:      rate = silverGuard ? SILVER_FIRE_MS : ENEMY_FIRE_MS; break;
      case T_ANGLER:     rate = ENEMY_FIRE_MS;  break;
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
      case T_GUARD:      acted = shootAtLinedUp(cell, i, false, true); break;   // silver: it can't move
      case T_ANGLER:     acted = shootAtAnyAngle(cell, i); break;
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
// a big spread can hit you more than once (up to 3 damage). A ghost there is left
// alone: ghosts pass through 'p'.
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
      hurtPlayer(*p, PLAYER_DAMAGE, NOBODY, true);   // every try that's stopped hurts, even right after another
      if (worldReset || (inWorld(*p) && p->cell == cell && p->x == x && p->y == y)) continue;   // still standing there
    }
    tiles[cell][i] = T_PINK;
    tileHp[cell][i] = ENEMY_HP;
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
// Switches ('q' and 'Q'). A 'q' you hit or shoot is on for SWITCH_ON_MS (its timer, in
// lastAct, is when it was hit: hitting it again starts it over). While every 'q' in a
// room is on, its 'Q's are open. They close again as soon as one goes off, killing anyone
// in them (see crushIn). Only a moving wall holds one open, until it's moved on.
// =====================================================================
void switchOn(int cell, int i) {
  tiles[cell][i] = T_SWITCH_ON;
  actTimer(cell, i) = millis();
  PLAY_IN(cell, SND_SWITCH);
  updateSwitches(cell, false);            // (so the doors open the moment the last one's hit)
}

// emptied: the room is going to sleep, so its switches all go off
void updateSwitches(int cell, bool emptied) {
  int off = 0, on = 0;
  for (int i = 0; i < CELL_SIZE; i++) {
    char& t = tiles[cell][i];
    if (t == T_SWITCH_ON && (emptied || millis() - actTimer(cell, i) >= SWITCH_ON_MS)) t = T_SWITCH;
    off += t == T_SWITCH;
    on += t == T_SWITCH_ON;
  }
  bool open = on > 0 && off == 0, opened = false;
  for (int i = 0; i < CELL_SIZE; i++) {
    char& t = tiles[cell][i];
    if (open && t == T_SWITCH_DOOR) {
      t = T_SWITCH_OPEN;
      opened = true;
    } else if (!open && t == T_SWITCH_OPEN && !moverAt(cell, i % WIDTH, i / WIDTH)) {
      t = T_SWITCH_DOOR;
      crushIn(cell, i % WIDTH, i / WIDTH);
      if (worldReset) return;             // (that was the last player: the level's started over)
    }
  }
  if (opened) PLAY_IN(cell, SND_DOOR);
}

// A 'Q' closing on a square: anyone in it dies (a 'b' too), a ghost there is gone, and a
// shield held out into it pulls back
void crushIn(int cell, int x, int y) {
  Hunter* h = hunterAt(cell, x, y);
  if (h) {
    h->alive = false;
    PLAY_IN(cell, SND_DMG);
  }
  for (Player& p : players) {
    if (!inWorld(p) || p.cell != cell) continue;
    if (p.ghost && p.ghostX == x && p.ghostY == y) killGhost(p);
    if (p.shielded && p.shieldX == x && p.shieldY == y) p.shieldShown = false;
  }
  Player* p = playerAt(cell, x, y);
  if (p) killPlayer(*p);
}

// =====================================================================
// Hunters ('b')
// =====================================================================
// Asleep until a player comes into its room. Then it hunts the nearest player,
// from room to room, for good (its room stays awake around it):
//   you're in another room: it walks there (HUNTER_STEP_MS per step)
//   you're HUNTER_RANGE or more away on either axis: it walks to a square lined
//     up with you, HUNTER_RANGE away, and shoots at you like an 'e': a step,
//     then a quarter of the way to the next step, a shot
// Its shots and its sweep break a shield in one hit. Hit it, and it backs off
// and shoots back, or steps aside, or with nowhere to go, rushes you: see hurtHunter.
//   you're closer than that on both axes: it charges (HUNTER_CHARGE_MS per
//     step, bullet speed), and next to you, it sweeps the four squares around
//     it (which also kills any enemy next to it), at most every HUNTER_SWEEP_MS
// Touching someone's shield, it sweeps at the shield too.
// It dodges your shots when it can (see hunterDodge). Its route goes through the
// level's entrances (see planStep). To clear an e,
// E, h, H, or p out of its way it sweeps, and its sweep kills every enemy it
// touches. It never stays where a moving wall is about to be: across a wall's
// path, it dashes at bullet speed.
// Surviving comes before attacking: it never steps (or sweeps) where a moving wall,
// a sword swing, or one of your shots will reach it while it's there (see hunterSafe).
// It waits for the way to clear instead. Rushing you, it takes your shots (see hurtHunter).
const uint16_t NO_ROUTE = 0xFFFF;
const int SWEEP_SQUARES = 4;                  // its sweep: up, right, down, left...
const unsigned long SWEEP_MS = SWEEP_SQUARES * MELEE_FLASH_MS;   // ...one square every MELEE_FLASH_MS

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
  if (h.sweeping) {
    sweepOn(h);
    return;
  }
  if (hunterDodge(h)) return;
  for (int d = 0; d < 4; d++) {           // touching someone's shield (being held off): it swings at it
    if (shieldAt(h.cell, h.x + DIRS[d][0], h.y + DIRS[d][1]) && (long)(now - h.nextSweep) >= 0 && trySweep(h, d)) return;
  }

  // Where it's headed: you, or a square lined up with you to shoot from
  Player* target = hunterTarget(h);
  if (h.rushing && (!target || target->cell != h.cell || (target->x != h.x && target->y != h.y))) {
    h.rushing = false;                    // out of your line of fire (or you've gone): it's back to its usual ways
  }
  bool goal[CELL_SIZE] = {};
  int goalCell = -1;
  unsigned long pace = HUNTER_STEP_MS;
  int here = h.y * WIDTH + h.x;
  if (target && target->cell == h.cell) {
    int dx = abs(target->x - h.x), dy = abs(target->y - h.y);
    goalCell = h.cell;
    if (h.rushing || (dx < HUNTER_RANGE && dy < HUNTER_RANGE)) {   // close (or rushing you): charge
      pace = HUNTER_CHARGE_MS;
      if (dx + dy == 1 && (long)(now - h.nextSweep) >= 0 && trySweep(h, dirTowards(h.x, h.y, target->x, target->y))) {
        h.rushing = false;                // it reached you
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
      if ((long)(now - h.nextShot) >= 0) {            // its shot, a quarter of the way through its turn
        if (dx == 0 || dy == 0) hunterShoot(h);
        h.nextShot = h.nextStep + HUNTER_STEP_MS / 4; // (then not again until the next turn's)
        if ((long)(h.nextShot - now) <= 0) h.nextShot = now + HUNTER_STEP_MS;
      }
      if (goal[here] && (long)(now - h.nextStep) >= 0) {   // holding its spot: its turn still comes round
        h.nextStep = now + HUNTER_STEP_MS;
        h.nextShot = now + HUNTER_STEP_MS / 4;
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
  // Nor does it stay in an open 'Q', which could close on it any moment, or diagonally next to
  // a sword that reaches the corners (see cornerSword): it gets out at once, at dash speed, on
  // along its way if it can (so it still goes through such doors, and on to your side), or
  // else away: from you (furthest first), or out the side of a door, like from a moving wall
  bool inDoor = tiles[h.cell][here] == T_SWITCH_OPEN;
  const Player* corner = cornerSword(h.cell, h.x, h.y);
  if ((inDoor || corner) && goalCell >= 0 && !(goalCell == h.cell && goal[here])) {
    int stepCell, stepSquare;
    uint8_t dangerThere[CELL_SIZE];
    if (planStep(h, goalCell, goal, stepCell, stepSquare)) {
      predictMovers(stepCell, HUNTER_LOOKAHEAD, dangerThere);
      if (hunterSafe(h, dangerThere, stepCell, stepSquare % WIDTH, stepSquare / WIDTH, HUNTER_DASH_MS)
          && hunterTryStep(h, stepCell, stepSquare, HUNTER_DASH_MS)) return;
    }
  }
  if (!safeFor(danger, here, pace) || inDoor || corner) {
    int order[4] = {0, 1, 2, 3};          // which ways to try first: away from that sword, if that's why
    auto away = [&](int d) { return corner ? abs(h.x + DIRS[d][0] - corner->x) + abs(h.y + DIRS[d][1] - corner->y) : 0; };
    for (int a = 1; a < 4; a++) {
      for (int b = a; b > 0 && away(order[b]) > away(order[b - 1]); b--) {
        int swap = order[b];
        order[b] = order[b - 1];
        order[b - 1] = swap;
      }
    }
    for (int pass = 0; pass < 2; pass++) {
      for (int d : order) {
        int x = h.x + DIRS[d][0], y = h.y + DIRS[d][1], square = y * WIDTH + x;
        if (!inBounds(x, y) || hunterCost(h.cell, square) != 1) continue;
        bool ok = pass == 0 ? !danger[square] && tiles[h.cell][square] != T_SWITCH_OPEN   // somewhere safe from everything...
                                && hunterSafe(h, danger, h.cell, x, y, HUNTER_DASH_MS)
                            : safeFor(danger, square, HUNTER_DASH_MS);    // ...or just not crushed: being hit beats that
        if (ok && hunterTryStep(h, h.cell, square, HUNTER_DASH_MS)) return;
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
  // Stepping in next to you to attack: that square has to stay safe through its sweep too.
  // (Into an open 'Q': a dash, see hunterSafe.)
  bool dash = danger[here] || there[stepSquare] || tiles[stepCell][stepSquare] == T_SWITCH_OPEN;
  unsigned long interval = dash ? HUNTER_DASH_MS : pace;
  bool attacking = pace == HUNTER_CHARGE_MS && stepCell == goalCell && goal[stepSquare];
  if (!hunterSafe(h, there, stepCell, stepSquare % WIDTH, stepSquare / WIDTH, attacking ? interval + SWEEP_MS : interval)) {
    h.nextStep = now + HUNTER_DASH_MS;    // wait a moment and look again
    return;
  }
  if (!hunterTryStep(h, stepCell, stepSquare, interval) || !attacking) return;
  if (abs(target->x - h.x) + abs(target->y - h.y) == 1 && (long)(now - h.nextSweep) >= 0
      && trySweep(h, dirTowards(h.x, h.y, target->x, target->y))) {
    h.rushing = false;                    // in next to you, and swinging as it arrives: no wait
  }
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
        || hunterAt(h.cell, x, y) || shieldAt(h.cell, x, y) || !hunterSafe(h, danger, h.cell, x, y, HUNTER_DASH_MS)
        || shotComing(h.cell, x, y, HUNTER_DODGE_RANGE + 1)) continue;   // (never into another shot's way, even rushing)
    h.x = x;
    h.y = y;
    h.nextStep = millis() + HUNTER_DASH_MS;
    return true;
  }
  return false;
}

// Is one of the players' shots on this square, or going to reach it within 'range' of
// its steps (one a frame), with nothing in the way? Slanted shots (reflected 'P' shots)
// follow their pixel line; LIGHTNING is taken to keep going the way it's going.
bool shotComing(int cell, int x, int y, int range) {
  for (const Shot& s : shots) {
    if (!s.active || s.kind == SHOT_ENEMY || s.cell != cell) continue;
    int sx = s.x, sy = s.y;
    for (int k = 0; k <= range && inBounds(sx, sy); k++) {
      if (sx == x && sy == y) return true;   // (k = 0: right there, so stepping onto it would swap places with it)
      if (k > 0 && (blocks(tileAt(cell, sx, sy)) || moverAt(cell, sx, sy) || shieldAt(cell, sx, sy))) break;
      if (s.lineX || s.lineY) linePixel(s.startX, s.startY, s.lineX, s.lineY, s.lineSteps + k + 1, sx, sy);
      else { sx += s.dx; sy += s.dy; }   // (a 'b' in the way doesn't count: it's the one moving)
    }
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
  int hx = level->rooms[h.cell].x * WIDTH + h.x, hy = level->rooms[h.cell].y * HEIGHT + h.y;
  for (Player& p : players) {
    if (!canBeHit(p)) continue;
    int d = abs(level->rooms[p.cell].x * WIDTH + p.x - hx) + abs(level->rooms[p.cell].y * HEIGHT + p.y - hy);
    if (!best || d < bestDistance) {
      best = &p;
      bestDistance = d;
    }
  }
  return best;
}

// Its sweep, if it's safe to: it can't move while it sweeps, so not if anything (see
// hunterSafe) would reach it before it's done. True if it started one.
bool trySweep(Hunter& h, int firstDir) {
  uint8_t danger[CELL_SIZE];
  predictMovers(h.cell, HUNTER_LOOKAHEAD, danger);
  if (!hunterSafe(h, danger, h.cell, h.x, h.y, SWEEP_MS)) return false;
  startSweep(h, firstDir);
  return true;
}

// Safe for a 'b' to be on (x, y) for the next 'ms' (danger: that room's moving walls, from
// predictMovers): no moving wall will reach it, none of your shots will (unless it's
// rushing you: then it takes them, see hurtHunter), and if it's a square it would move
// onto, no sword swing that's under way will. (A swing already heading for the square
// it's on reaches it whatever it does there: that's your one hit.) An open 'Q' is only
// ever safe for a dash through it: it could close any moment. And never diagonally next
// to someone whose sword reaches the corners (see cornerSword).
bool hunterSafe(const Hunter& h, const uint8_t danger[CELL_SIZE], int cell, int x, int y, unsigned long ms) {
  bool here = cell == h.cell && x == h.x && y == h.y;
  return safeFor(danger, y * WIDTH + x, ms) && (here || !swordComing(cell, x, y))
         && (h.rushing || !shotComing(cell, x, y, ms / FRAME_MS + 1))
         && (ms <= HUNTER_DASH_MS || tiles[cell][y * WIDTH + x] != T_SWITCH_OPEN)
         && !cornerSword(cell, x, y);
}

// Someone diagonally next to (x, y) whose sword reaches the corners (with two '8's, see
// SWING_STEPS), or null. There, they can hit a 'b', but its sweep (the four squares beside
// it) can't reach them: so it never goes there, and if it finds itself there, it leaves.
const Player* cornerSword(int cell, int x, int y) {
  for (const Player& p : players) {
    if (canBeHit(p) && p.cell == cell && p.up.swords >= 2 && abs(p.x - x) == 1 && abs(p.y - y) == 1) return &p;
  }
  return nullptr;
}

// Will a sword swing that's under way still land on this square? (A swing lands one square
// at a time, MELEE_FLASH_MS each: swingStep is the next one, see updateSwing.)
bool swordComing(int cell, int x, int y) {
  for (const Player& p : players) {
    if (!canBeHit(p) || p.cell != cell || !p.swinging) continue;
    for (int step = p.swingStep; step < p.swingLength; step++) {
      int sx, sy;
      if (swingSquare(p, step, sx, sy) && sx == x && sy == y) return true;
    }
  }
  return false;
}

// Its melee: the four squares around it, one at a time, starting with firstDir (whoever
// it's swinging at, so it lands there at once) and on round (see updateHunter). Only
// through trySweep, which checks it's safe first.
void startSweep(Hunter& h, int firstDir) {
  h.sweepFirst = firstDir >= 0 ? firstDir : 0;
  h.sweeping = true;
  h.sweepStart = millis();
  h.sweepDone = 0;
  h.nextSweep = h.sweepStart + HUNTER_SWEEP_MS;   // the next one can't come sooner than this
  PLAY_IN(h.cell, SND_A);
  sweepOn(h);                             // its first square lands at once
}

// Its sweep, landing on each square in turn as its time comes: on round from the
// side it started on, one square every MELEE_FLASH_MS. It breaks a shield at once,
// hurts a player, and kills any enemy it touches.
void sweepOn(Hunter& h) {
  int step = (millis() - h.sweepStart) / MELEE_FLASH_MS;
  while (h.sweepDone <= step && h.sweepDone < SWEEP_SQUARES && !worldReset) {
    int side = (h.sweepFirst + h.sweepDone) % 4;
    int x = h.x + DIRS[side][0], y = h.y + DIRS[side][1];
    h.sweepDone++;
    if (!inBounds(x, y)) continue;
    Player* shield = shieldAt(h.cell, x, y);
    Player* p = playerAt(h.cell, x, y);
    char& t = tiles[h.cell][y * WIDTH + x];
    if (shield) shieldHit(*shield, SHIELD_BREAK_HITS);
    else if (p) hurtPlayer(*p, PLAYER_DAMAGE, NOBODY);
    if (isEnemy(t)) {
      t = T_EMPTY;
      tileHp[h.cell][y * WIDTH + x] = 0;
      PLAY_IN(h.cell, SND_DMG);
    }
  }
  if (step >= SWEEP_SQUARES) h.sweeping = false;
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
    if (!trySweep(h, cell == h.cell ? dirTowards(h.x, h.y, x, y) : 0)) {   // a moving wall's coming: not now
      h.nextStep = now + HUNTER_DASH_MS;
      return false;
    }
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
  if (interval == HUNTER_STEP_MS) h.nextShot = now + HUNTER_STEP_MS / 4;   // walking: its shot comes a quarter of a turn later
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
    Shot* shot = aim[d] ? fireShot(h.cell, h.x, h.y, DIRS[d][0], DIRS[d][1], SHOT_ENEMY, -1, -1) : nullptr;
    if (shot) shot->fromHunter = true;
  }
}

// You hit it (awayX, awayY: straight away from whoever did; by: who). It doesn't stand
// there and take another: it backs off one square that way and shoots back. If
// it can't, it steps aside, out of your line of fire. After either, it holds that
// spot for HUNTER_SWEEP_MS. Neither ever takes it out of its room (or you could
// drive it out and back by shooting it). With nowhere to go, it rushes you: it
// swings at once, then charges at bullet speed however far away you are, taking
// any more hits (it only steps aside now, never back), until it gets out of your
// line of fire or reaches you and sweeps.
// And it can't be worn down by attacking very fast: after one of your attacks hurts
// it, your next within HUNTER_GUARD_MS doesn't. It steps back from it if it can, and
// otherwise blocks it. (Hits in the same instant are one attack: a BLAST and a
// LIGHTNING flying together both count. Someone else's attack counts as usual.)
void hurtHunter(Hunter& h, int damage, int awayX, int awayY, int by) {
  unsigned long now = millis();
  if (by != NOBODY && by == h.hurtBy && now != h.hurtAt && now - h.hurtAt < HUNTER_GUARD_MS) {
    if (h.rushing || !hunterBackAway(h, awayX, awayY)) PLAY_IN(h.cell, SND_BLOCK);
    return;
  }
  h.hurtAt = now;
  h.hurtBy = by;
  h.hp -= damage;
  PLAY_IN(h.cell, SND_DMG);
  if (h.hp <= 0) {
    h.alive = false;
    creditKill(by);
    return;
  }
  h.awake = true;
  bool backed = !h.rushing && hunterBackAway(h, awayX, awayY), aside = false;
  if (backed) hunterShoot(h);
  for (int d = 0; d < 4 && !backed && !aside; d++) {   // aside: across your line (there's none from a corner)
    if (DIRS[d][0] * awayX + DIRS[d][1] * awayY == 0) aside = hunterBackOff(h, DIRS[d][0], DIRS[d][1]);
  }
  if (backed || aside) {
    h.sweeping = h.rushing = false;
    h.nextStep = millis() + HUNTER_SWEEP_MS;
  } else {
    if (!h.sweeping && !h.rushing) trySweep(h, dirTowards(h.x, h.y, h.x - awayX, h.y - awayY));   // boxed in: it swings back, now (if it's safe)...
    if (worldReset) return;               // (that swing took the last player out: the world's started over)
    h.rushing = true;                     // ...and comes at you, straight after
    h.nextStep = millis();
  }
}

// One square straight away from you (from a corner, either way away), if it can (see
// hunterBackOff). True if it did.
bool hunterBackAway(Hunter& h, int awayX, int awayY) {
  for (int d = 0; d < 4; d++) {
    if (DIRS[d][0] * awayX + DIRS[d][1] * awayY > 0 && hunterBackOff(h, DIRS[d][0], DIRS[d][1])) return true;
  }
  return false;
}

// One square that way, in its own room, if it can stand there and nothing's about to
// reach it there (see hunterSafe). False if not.
bool hunterBackOff(Hunter& h, int dx, int dy) {
  int x = h.x + dx, y = h.y + dy;
  if (!inBounds(x, y) || !hunterCanEnter(h.cell, x, y)) return false;
  uint8_t danger[CELL_SIZE];
  predictMovers(h.cell, HUNTER_LOOKAHEAD, danger);
  return hunterSafe(h, danger, h.cell, x, y, HUNTER_SWEEP_MS) && pushHunter(h, dx, dy);
}

// Pushed one square (by a moving wall or a shield). Off the edge of a room, it's
// pushed into the next room, if there is one and nothing's in the way there.
// False if there's no room to push it.
bool pushHunter(Hunter& h, int dx, int dy) {
  int cell, x, y;
  if (!nextSquare(h.cell, h.x, h.y, dx, dy, cell, x, y) || !hunterCanEnter(cell, x, y)) return false;
  h.cell = cell;
  h.x = x;
  h.y = y;
  return true;
}

// Open ground for a 'b' (see hunterCost), with nobody on it
bool hunterCanEnter(int cell, int x, int y) {
  return hunterCost(cell, y * WIDTH + x) == 1 && !moverAt(cell, x, y) && !playerAt(cell, x, y) && !hunterAt(cell, x, y);
}

// What it costs a 'b' to get onto a square (0 = it can't): an enemy costs the
// sweep that kills it, then the step. A shield is solid to it.
int hunterCost(int cell, int i) {
  if (shieldAt(cell, i % WIDTH, i / WIDTH)) return 0;   // shields are solid to it, like they are to a chaser
  char t = tiles[cell][i];
  if (t == T_EMPTY || t == T_KEY || isButton(t) || t == T_SWITCH_OPEN) return 1;
  if (isEnemy(t)) return 1 + HUNTER_KILL_COST;
  return 0;
}

// The cheapest way from square 'from' (or, coming in through an entrance, from any of
// its squares it could have crossed onto) to every square in a room, into roomCost and
// roomFrom. Moving walls and people don't count: they move. Steps cost 1 to
// 1 + HUNTER_KILL_COST, so a few buckets of squares by cost (Dial's algorithm) find it quickly.
void searchRoom(int cell, int from, const Entrance* through) {
  const int BUCKETS = 2 + HUNTER_KILL_COST;
  uint8_t bucket[BUCKETS][CELL_SIZE * 4];
  int count[BUCKETS] = {};
  for (int i = 0; i < CELL_SIZE; i++) {
    roomCost[i] = NO_ROUTE;
    roomFrom[i] = -1;
  }
  for (int k = through ? through->from : 0; k <= (through ? through->to : 0); k++) {
    int start = through ? edgeSquare(through->side, k) : from;
    if (through && !canCross(*through, k)) continue;
    roomCost[start] = 0;
    bucket[0][count[0]++] = start;
  }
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
        if (!step || cost + step >= roomCost[next] || cornerSword(cell, x, y)) continue;   // (routes go round those)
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
  for (int c = 0; c < numRooms && !othersAwake; c++) othersAwake = roomAwake[c] && c != h.cell && c != goalCell;
  bool stale = h.routeExit == -2 || h.routeCell != h.cell || h.routeGoalCell != goalCell
               || (othersAwake && millis() - h.routeAt >= HUNTER_ROUTE_MS);
  if (!stale && followRoute(h, goal, stepCell, stepSquare)) return true;
  return findRoute(h, goalCell, goal) && followRoute(h, goal, stepCell, stepSquare);
}

// Which square along an entrance this is (its k along the edge), or -1 if it isn't one of them
int alongEntrance(const Entrance& e, int square) {
  for (int k = e.from; k <= e.to; k++) {
    if (edgeSquare(e.side, k) == square) return k;
  }
  return -1;
}

// The square across from an entrance's k-th one, in the next room
int crossAt(const Entrance& e, int k) { return edgeSquare(entrances[e.across].side, k); }

// Can a 'b' cross there right now: open ground on both sides?
bool canCross(const Entrance& e, int k) {
  return hunterCost(e.cell, edgeSquare(e.side, k)) && hunterCost(entrances[e.across].cell, crossAt(e, k));
}

// The cheapest of an entrance's squares it could cross from, by roomCost (just searched):
// what it costs (NO_ROUTE if none), and which square (into 'square')
uint16_t reachCost(const Entrance& e, int& square) {
  uint16_t best = NO_ROUTE;
  for (int k = e.from; k <= e.to; k++) {
    int s = edgeSquare(e.side, k);
    if (canCross(e, k) && roomCost[s] < best) {
      best = roomCost[s];
      square = s;
    }
  }
  return best;
}

// The step toward its route's way out of this room (or toward the goal, if
// it's in this room), from a search of the room as it is right now. It crosses
// wherever along the way out it can.
bool followRoute(const Hunter& h, const bool goal[CELL_SIZE], int& stepCell, int& stepSquare) {
  int start = h.y * WIDTH + h.x;
  if (h.routeExit >= 0) {
    const Entrance& out = entrances[h.routeExit];
    int k = alongEntrance(out, start);
    if (k >= 0 && canCross(out, k)) {     // standing on the way out: cross
      stepCell = entrances[out.across].cell;
      stepSquare = crossAt(out, k);
      return true;
    }
  }
  searchRoom(h.cell, start);
  int target = -1;
  if (h.routeExit >= 0) {
    reachCost(entrances[h.routeExit], target);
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
  const int GOAL = numEntrances;
  for (int e = 0; e <= GOAL; e++) {
    routeCost[e] = NO_ROUTE;
    routeFrom[e] = -1;
    routeSlot[e] = -1;
  }
  int goals[CELL_SIZE], numGoals = 0, goalSquare = -1;
  for (int g = 0; g < CELL_SIZE; g++) {
    if (goal[g]) goals[numGoals++] = g;
  }
  auto worldX = [](int cell, int square) { return level->rooms[cell].x * WIDTH + square % WIDTH; };
  auto worldY = [](int cell, int square) { return level->rooms[cell].y * HEIGHT + square / WIDTH; };
  auto score = [&](int node) -> uint32_t {   // cost so far, plus straight-line steps to the nearest goal
    if (node == GOAL) return routeCost[node];
    const Entrance& e = entrances[node];
    int cell = e.cell, square = edgeSquare(e.side, (e.from + e.to) / 2), best = NO_ROUTE;   // (its middle)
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
  for (int e = 0; e < numEntrances; e++) {
    int square;
    uint16_t cost = entrances[e].cell == h.cell ? reachCost(entrances[e], square) : NO_ROUTE;
    if (cost != NO_ROUTE) relax(e, cost, -1);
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
    int crossing = 0;                     // across: the cheapest square it can cross onto
    for (int k = e.from; k <= e.to; k++) {
      int cost = canCross(e, k) ? hunterCost(entrances[e.across].cell, crossAt(e, k)) : 0;
      if (cost && (!crossing || cost < crossing)) crossing = cost;
    }
    if (crossing) relax(e.across, (uint32_t)routeCost[best] + crossing, best);
    searchRoom(e.cell, -1, &e);           // on from this entrance, to the room's others
    for (int f = 0; f < numEntrances; f++) {
      int square;
      uint16_t cost = (f != best && entrances[f].cell == e.cell) ? reachCost(entrances[f], square) : NO_ROUTE;
      if (cost != NO_ROUTE) relax(f, (uint32_t)routeCost[best] + cost, best);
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
  Ghost walls[LARGEST.movers < CELL_SIZE ? (LARGEST.movers > 0 ? LARGEST.movers : 1) : CELL_SIZE];   // at most a room's worth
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
        if (!w.phases) blocked = blocks(t) && (!isEnemy(t) || silverNow(cell, t));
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

// A red H's turn: a step (like an 'E') every ENEMY_FIRE_MS, and a quarter of
// the way to the next one, a shot (like an 'e', if it can see you). So it
// steps, shoots, steps, shoots.
void guardTurn(int cell, int i, unsigned long now) {
  unsigned long since = now - actTimer(cell, i);
  if (since >= ENEMY_FIRE_MS) {
    actTimer(cell, i) = now;
    setGuardShot(cell, i, false);
    chase(cell, i, true);                 // (if it moves, its timer and shot go with it)
  } else if (since >= ENEMY_FIRE_MS / 4 && !guardHasShot(cell, i)) {
    setGuardShot(cell, i, true);
    shootAtLinedUp(cell, i, false, true);
  }
}

bool guardHasShot(int cell, int i) {
  return roomSlot[cell] >= 0 && (guardShot[roomSlot[cell]][i / 8] & (1 << (i % 8)));
}

void setGuardShot(int cell, int i, bool shot) {
  if (roomSlot[cell] < 0) return;
  if (shot) guardShot[roomSlot[cell]][i / 8] |= 1 << (i % 8);
  else guardShot[roomSlot[cell]][i / 8] &= ~(1 << (i % 8));
}

// 'P': a shot at each player it can see, along the pixel line to them (straight,
// 1:1, 1:2, 2:3, ...), carrying on past them until it hits something
bool shootAtAnyAngle(int cell, int i) {
  int x = i % WIDTH, y = i / WIDTH;
  bool fired = false;
  for (Player& p : players) {
    if (!canBeHit(p) || p.cell != cell || !clearLine(cell, x, y, p.x, p.y)) continue;
    fired = fireAlongLine(cell, x, y, p.x, p.y, SHOT_ENEMY, i, -1) || fired;
  }
  return fired;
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

// Someone attacked (A or B): every H in the room raises its shield
// GUARD_DELAY_STEPS swing steps later (time for one hit to land, even the front
// of a two-8 sweep), for GUARD_SHIELD_MS. Attacking again restarts that timer.
void alertGuards(int cell) {
  unsigned long now = millis(), delay = GUARD_DELAY_STEPS * MELEE_FLASH_MS;
  if (!guardShielded(cell)) guardFrom[cell] = now + delay;
  guardUntil[cell] = now + delay + GUARD_SHIELD_MS;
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
// straight line. Walls, doors, enemies, moving walls, and 'b' all block it. Fire
// doesn't: everyone sees, and shoots, through fire. Nobody ever fires without it
// (they'd just be shooting at a wall). Shields don't block it either: a shield
// held out toward a shooter gets shot at, to break it, and stops the shot.
bool clearShot(int cell, int x, int y, int tx, int ty) {
  int dx = sign(tx - x), dy = sign(ty - y);
  for (x += dx, y += dy; x != tx || y != ty; x += dx, y += dy) {
    if (blocks(tileAt(cell, x, y)) || moverAt(cell, x, y) || hunterAt(cell, x, y)) return false;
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
    hurtPlayer(*target, PLAYER_DAMAGE, NOBODY);
    return true;
  }
  int gapX = target->x - x, gapY = target->y - y;
  bool vertical = abs(gapY) >= abs(gapX);
  int dx = vertical ? 0 : sign(gapX), dy = vertical ? sign(gapY) : 0;
  if (!bareFloor(cell, x + dx, y + dy)) {
    int side = random(2) ? 1 : -1;
    dx = vertical ? side : 0;
    dy = vertical ? 0 : side;
    if (!bareFloor(cell, x + dx, y + dy)) return true;   // stuck this turn
  }
  actTimer(cell, i) = millis();
  moveEnemy(cell, i, (y + dy) * WIDTH + (x + dx));
  return true;
}

void moveEnemy(int cell, int from, int to) {
  tiles[cell][to] = tiles[cell][from];
  tileHp[cell][to] = tileHp[cell][from];
  actTimer(cell, to) = actTimer(cell, from);
  setGuardShot(cell, to, guardHasShot(cell, from));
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
    blocked = !wallHitsEnemy(m.cell, x, y, m.dx, m.dy);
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
    if (p && !canBeHit(*p)) blocked = true;                       // paused players stay put: it bounces
    else if (p && !pushPlayer(*p, m.dx, m.dy)) killPlayer(*p);    // nowhere to go: crushed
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

// A moving wall reaching an enemy pushes it, or crushes it if it can't ('p' is never
// pushed: the wall just destroys it). False if the wall should bounce instead: silver
// enemies can't be crushed.
bool wallHitsEnemy(int cell, int x, int y, int dx, int dy) {
  char& t = tileAt(cell, x, y);
  if (t != T_PINK && pushEnemy(cell, x, y, dx, dy)) return true;
  if (silverNow(cell, t)) return false;
  t = T_EMPTY;                            // crushed
  PLAY_IN(cell, SND_DMG);
  return true;
}

// Moves an enemy one square that way (never out of its room), if there's bare floor
// there. False if not.
bool pushEnemy(int cell, int x, int y, int dx, int dy) {
  if (!bareFloor(cell, x + dx, y + dy)) return false;
  moveEnemy(cell, y * WIDTH + x, (y + dy) * WIDTH + (x + dx));
  return true;
}

// Moves a player one square that way (into the next room off the edge of theirs), by
// a moving wall or a shield. False if there's nowhere for them to stand there.
bool pushPlayer(Player& p, int dx, int dy) {
  int cell, x, y;
  if (!nextSquare(p.cell, p.x, p.y, dx, dy, cell, x, y) || !walkable(cell, x, y)) return false;
  placePlayer(p, cell, x, y);
  return true;
}

// =====================================================================
// Projectiles
// =====================================================================
Shot* fireShot(int cell, int x, int y, int dx, int dy, int kind, int fromTile, int byPlayer) {
  for (Shot& s : shots) {
    if (!s.active) {
      s = { true, kind, cell, x, y, dx, dy, fromTile, byPlayer, false, 0, 0, 0, 0, 0 };
      return &s;
    }
  }
  return nullptr;                         // too many flying already
}

// Rounds a / b to the nearest whole number (b > 0), halves away from zero
int roundDiv(int a, int b) { return a >= 0 ? (2 * a + b) / (2 * b) : -((-2 * a + b) / (2 * b)); }

int gcdOf(int a, int b) { return b == 0 ? a : gcdOf(b, a % b); }

// The k-th pixel of the line from (x, y) going (lx, ly) (a whole-number step, like 2
// across and 1 down): each pixel moves one square along the longer axis, and the
// shorter axis follows the line, rounded to the nearest pixel
void linePixel(int x, int y, int lx, int ly, int k, int& px, int& py) {
  int major = abs(lx) > abs(ly) ? abs(lx) : abs(ly);
  px = x + roundDiv(k * lx, major);
  py = y + roundDiv(k * ly, major);
}

// A shot from (x, y) along the pixel line through (tx, ty), and past it
Shot* fireAlongLine(int cell, int x, int y, int tx, int ty, int kind, int fromTile, int byPlayer) {
  Shot* s = fireShot(cell, x, y, 0, 0, kind, fromTile, byPlayer);
  if (s) aimAlongLine(*s, tx, ty);
  return s;
}

// Points a shot along the pixel line from where it is to (tx, ty)
void aimAlongLine(Shot& s, int tx, int ty) {
  int dx = tx - s.x, dy = ty - s.y, g = gcdOf(abs(dx), abs(dy));
  if (g == 0) return;
  s.lineX = dx / g;
  s.lineY = dy / g;
  s.startX = s.x;
  s.startY = s.y;
  s.lineSteps = 0;
}

// Line of sight along the pixel line from (x, y) to (tx, ty), at any angle: the
// same pixels a slanted shot would fly through, and the same things block it as
// for clearShot (fire and shields don't)
bool clearLine(int cell, int x, int y, int tx, int ty) {
  int dx = tx - x, dy = ty - y, g = gcdOf(abs(dx), abs(dy));
  if (g == 0) return false;
  int steps = abs(dx) > abs(dy) ? abs(dx) : abs(dy);
  for (int k = 1; k < steps; k++) {
    int px, py;
    linePixel(x, y, dx / g, dy / g, k, px, py);
    if (blocks(tileAt(cell, px, py)) || moverAt(cell, px, py) || hunterAt(cell, px, py)) return false;
  }
  return true;
}

// Does a slanted shot's path, from where it is now, cross (x, y)?
bool onShotPath(const Shot& s, int x, int y) {
  for (int k = s.lineSteps + 1; k <= s.lineSteps + 2 * WIDTH; k++) {
    int px, py;
    linePixel(s.startX, s.startY, s.lineX, s.lineY, k, px, py);
    if (px == x && py == y) return true;
    if (!inBounds(px, py)) return false;
  }
  return false;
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
    if (s.lineX || s.lineY) {             // slanted: the next pixel along its line
      int nx, ny;
      linePixel(s.startX, s.startY, s.lineX, s.lineY, ++s.lineSteps, nx, ny);
      s.dx = nx - s.x;
      s.dy = ny - s.y;
    }
    s.x += s.dx;
    s.y += s.dy;
    if (!inBounds(s.x, s.y)) {
      s.active = false;
      continue;
    }
    char& t = tileAt(s.cell, s.x, s.y);
    Player* shield = shieldAt(s.cell, s.x, s.y);
    Hunter* hunter = hunterAt(s.cell, s.x, s.y);
    if (shield) {                         // a shield stops any shot (one from a 'b' breaks it)
      s.active = false;
      shieldHit(*shield, s.fromHunter ? SHIELD_BREAK_HITS : 1);
    } else if (hunter) {                  // so does a 'b'; players' shots hurt it, unless it
      if (s.kind != SHOT_ENEMY && random(HUNTER_REFLECT_CHANCE) == 0) {   // bounces one back (it couldn't dodge it)
        s.kind = SHOT_ENEMY;
        s.dx = -s.dx;
        s.dy = -s.dy;
        s.byPlayer = s.fromTile = -1;
        s.fromHunter = true;              // it's b's now
        PLAY_IN(s.cell, SND_REFLECT);
      } else {
        s.active = false;
        if (s.kind != SHOT_ENEMY) hurtHunter(*hunter, SHOT_DAMAGE, s.dx, s.dy, s.byPlayer);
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

// Players' shots damage enemies and 'o', and turn switches on. A silver enemy's own
// shot, reflected back, destroys it. An H with its shield up is hurt only by reflected shots.
void shotHitsTile(Shot& s, char& t) {
  if (s.kind == SHOT_ENEMY) return;
  if (t == T_GUARD && guardShielded(s.cell)) {
    if (s.kind == SHOT_REFLECTED) damageTile(s.cell, s.x, s.y, SHOT_DAMAGE, s.byPlayer);
  } else if (hasHealth(t) || t == T_SHOT_DOOR) {
    damageTile(s.cell, s.x, s.y, SHOT_DAMAGE, s.byPlayer);
  } else if (isSwitch(t)) {
    switchOn(s.cell, s.y * WIDTH + s.x);
  } else if (t == T_SILVER && s.kind == SHOT_REFLECTED && s.fromTile == s.y * WIDTH + s.x) {
    t = T_EMPTY;
    PLAY_IN(s.cell, SND_SILVER_DIE);
    creditKill(s.byPlayer);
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
      hurtPlayer(p, PLAYER_DAMAGE, s.byPlayer);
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
  }
  p.bArmed = p.shielded = false;
  stopRunning(p);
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
  if (s.mode == SCR_GATE) {               // deciding about a gate: any button changes your mind
    changeMind(p);
    return;
  }
  if (s.mode == SCR_TEXT && s.thenHealth) {   // on to the health counter
    s.mode = SCR_HEALTH;
    s.shownHp = p.hp;
    s.lastStep = millis();
    return;
  }
  if (s.mode == SCR_HEALTH && s.shownHp < p.maxHp) return;   // still counting up
  if (!p.spawned && vote.open) {          // leaving the title screen while everyone decides about a gate: you're asked too
    askAboutGate(p, false);
    return;
  }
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

  // Pink glints: each corner, every PINK_GLINT_MIN_MS to PINK_GLINT_MAX_MS, sends
  // a glint across to the opposite corner, one diagonal every GLINT_STEP_MS
  static bool pinkReady = false;
  for (int k = 0; k < 4; k++) {
    if (!pinkReady) pinkGlintAt[k] = now + random(PINK_GLINT_MIN_MS, PINK_GLINT_MAX_MS + 1);
    if ((long)(now - pinkGlintAt[k]) < 0) continue;
    if (pinkGlint[k] < 0) {
      pinkGlint[k] = 0;
    } else if (++pinkGlint[k] > (WIDTH - 1) + (HEIGHT - 1)) {
      pinkGlint[k] = -1;
      pinkGlintAt[k] = now + random(PINK_GLINT_MIN_MS, PINK_GLINT_MAX_MS + 1);
      continue;
    }
    pinkGlintAt[k] = now + GLINT_STEP_MS;
  }
  pinkReady = true;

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

// 'p': purple fire, with any corner's glint that's crossing this square
uint32_t pinkColor(int x, int y) {
  for (int k = 0; k < 4; k++) {
    if (pinkGlint[k] >= 0 && fromCorner(k, x, y) == pinkGlint[k]) return COLOR_PINK_GLINT;
  }
  return dim(PINK_RGB, flicker[y * WIDTH + x]);
}

// How many steps (diagonally) a square is from a corner: 0 top-left, 1 top-right,
// 2 bottom-right, 3 bottom-left
int fromCorner(int corner, int x, int y) {
  int fromLeft = x, fromTop = y, fromRight = WIDTH - 1 - x, fromBottom = HEIGHT - 1 - y;
  switch (corner) {
    case 0:  return fromLeft + fromTop;
    case 1:  return fromRight + fromTop;
    case 2:  return fromRight + fromBottom;
    default: return fromLeft + fromBottom;
  }
}

uint32_t emeraldColor(int x, int y) {
  if (x + y == glintDiag) return COLOR_GLINT;
  return emeraldDark[y * WIDTH + x] ? COLOR_EMERALD_DARK : COLOR_EMERALD;
}

// A pile blinks each color that's in it for this viewer in turn (keys, '9's, '8's), with
// a dark beat between: just a normal blink if it only holds one kind of thing
uint32_t pileColor(const Pile& pile, const Player& viewer) {
  uint32_t colors[3];
  int n = 0;
  bool nine = false, eight = false;
  for (int item = 0; item < WORLD_PICKUPS && pile.owner == viewer.id; item++) {
    if (!pile.items.has(item)) continue;
    if (PICKUPS.at[item].kind == T_POWERUP) nine = true;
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
      case LOOK_PINK:       return pinkColor(x, y);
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
      const Pile* pile = (t == T_EMPTY) ? pileSeen(viewer, cell, y * WIDTH + x) : nullptr;
      if (pile) put(x, y, pileColor(*pile, viewer));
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
        && !pileSeen(viewer, cell, y * WIDTH + x) && !hunterAt(cell, x, y)) put(x, y, COLOR_WHITE);
  }
  for (int k = 0; k < numHunters; k++) {     // 'b', and its sweep
    const Hunter& h = hunters[k];
    if (!h.alive || h.cell != cell) continue;
    put(h.x, h.y, COLOR_HUNTER);
    if (h.sweeping) {
      int step = (millis() - h.sweepStart) / MELEE_FLASH_MS;
      int side = (h.sweepFirst + (step < SWEEP_SQUARES ? step : SWEEP_SQUARES - 1)) % 4;
      int x = h.x + DIRS[side][0], y = h.y + DIRS[side][1];
      if (step < SWEEP_SQUARES && inBounds(x, y) && seenAt(viewer, cell, x, y) == T_EMPTY && !moverAt(cell, x, y)) put(x, y, COLOR_WHITE);
    }
  }
  for (int pass = 0; pass < 2; pass++) {     // LIGHTNING last: over a BLAST flying with it
    for (const Shot& s : shots) {
      if (!s.active || s.cell != cell || (s.kind == SHOT_LIGHTNING) != (pass == 1)) continue;
      if (s.kind == SHOT_ENEMY)          put(s.x, s.y, COLOR_ENEMY_SHOT);
      else if (s.kind == SHOT_LIGHTNING) put(s.x, s.y, lightningColor());
      else                               put(s.x, s.y, COLOR_PLAYER_SHOT);
    }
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
  for (const Player& p : players) {            // ghosts: animated blue fire. Only someone in ghost
    if (!viewer.ghost || !inWorld(p) || p.cell != cell || !p.ghost) continue;   // mode sees them (all of them)
    uint32_t c = dim(GHOST_RGB, ghostFlicker);
    if (&p == &viewer) out[p.ghostY * WIDTH + p.ghostX] = c;
    else put(p.ghostX, p.ghostY, c);
  }
}

// Any screen that isn't the game. Text is drawn in the viewer's own color.
void drawScreen(const Player* viewer, const Screen& s, uint32_t out[CELL_SIZE]) {
  for (int i = 0; i < CELL_SIZE; i++) out[i] = 0;
  uint32_t color = viewer ? PLAYER_COLORS[viewer->id] : PLAYER_COLORS[0];

  if (s.mode == SCR_GATE && viewer) {      // a frame in the gate's color, around who's going
    for (int i = 0; i < CELL_SIZE; i++) {
      int x = i % WIDTH, y = i / WIDTH;
      if (x == 0 || y == 0 || x == WIDTH - 1 || y == HEIGHT - 1) out[i] = COLOR_GATE;
    }
    drawScores(*viewer, out, true);
  } else if (s.mode == SCR_DEAD && viewer && playersInGame() > 1) {
    drawScores(*viewer, out, false);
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

static_assert(MAX_PLAYERS <= WIDTH - 2 && MAX_PLAYERS <= HEIGHT - 2, "The scoreboard has a dot for each player, inside "
              "the gate screen's frame: no more players than fit across and down it");

// The scoreboard: one row per score ('9's and '8's minus deaths, see score()), highest at
// the top, with tied players side by side. Each player is a dot in their color. Rows, and
// the dots in a row, have a gap between them when they fit (up to 5), and close up when
// there are more.
//   the death screen (when others are playing): everyone. You're placed by your score
//     just before you died.
//   gateBoard: only the players going through the gate (see Gates), inside the frame
void drawScores(const Player& viewer, uint32_t out[CELL_SIZE], bool gateBoard) {
  int inset = gateBoard ? 1 : 0, wide = WIDTH - 2 * inset, tall = HEIGHT - 2 * inset;
  bool shown[MAX_PLAYERS];
  int scores[MAX_PLAYERS];
  for (int i = 0; i < MAX_PLAYERS; i++) {
    const Player& p = players[i];
    shown[i] = p.inUse && (!gateBoard || (p.voting && p.going));
    scores[i] = (&p == &viewer && !gateBoard) ? p.lastScore : score(p);
  }
  int rowScores[MAX_PLAYERS], rows = 0;   // every score someone has, highest first
  bool placed[MAX_PLAYERS] = {};
  for (;;) {
    int best = 0;
    bool any = false;                     // the highest score among players not placed yet
    for (int i = 0; i < MAX_PLAYERS; i++) {
      if (shown[i] && !placed[i] && (!any || scores[i] > best)) {
        best = scores[i];
        any = true;
      }
    }
    if (!any) break;
    for (int i = 0; i < MAX_PLAYERS; i++) placed[i] = placed[i] || (shown[i] && scores[i] == best);
    rowScores[rows++] = best;
  }
  int rowStep = (2 * rows - 1 <= tall) ? 2 : 1;
  for (int row = 0; row < rows; row++) {
    int count = 0;
    for (int i = 0; i < MAX_PLAYERS; i++) count += shown[i] && scores[i] == rowScores[row];
    int colStep = (2 * count - 1 <= wide) ? 2 : 1, col = 0;
    for (int i = 0; i < MAX_PLAYERS; i++) {
      if (shown[i] && scores[i] == rowScores[row]) out[(inset + row * rowStep) * WIDTH + inset + (col++) * colStep] = PLAYER_COLORS[i];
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
