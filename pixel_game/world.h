// Everything the game's parts share: directions and time, what's in the world (its types and
// its state), and the functions each part offers the others. Only the game's own files include
// this; the rest of the sketch talks to the game through game.h.
//
// The parts, and what each does (its functions that other parts use are listed under its name
// below; "static" in front of anything in a .cpp file means only that file uses it):
//   game.cpp     game.h's functions, each frame, and the world: levels, rooms, spawning, gates, piles
//   input.cpp    buttons: moving, swinging, the shield, RUN, steering LIGHTNING
//   player.cpp   power-ups, moving, getting hurt and dying, the shield, the ghost, the sword
//   enemies.cpp  e E h H P p z Z: their turns, aiming, H's silver shield, p spreading
//   walls.cpp    moving walls (x y X Y), and switch doors (q Q)
//   hunter.cpp   b: what it does, staying safe, its sweep, being hurt
//   routes.cpp   b's routes: the level's entrances, and planning its way through them
//   boss.cpp     B: his room, his states, and what he spawns
//   shots.cpp    projectiles, straight and slanted, and line of sight
//   lasers.cpp   lasers: a whole line at once, warning first, then burning
//   screens.cpp  text screens, pictures, the health counter, letters, and sound
//   draw.cpp     what each player sees: colors, textures, rooms, screens, and the scoreboard
#pragma once
#include "pixel_config.h"
#include "level.h"
#include "sounds.h"
struct Glyph;                                // a letter for text screens (in font.h)

// Everything in "namespace game" is the game's own, so none of its names can clash with
// names in the ESP32's libraries. Each of the game's .cpp files opens it again.
namespace game {

// =====================================================================
// Directions, squares, and time
// =====================================================================
const int DIRS[4][2] = { {0, -1}, {1, 0}, {0, 1}, {-1, 0} };   // up, right, down, left
const int RING[8][2] = { {0, -1}, {1, -1}, {1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1} };   // the eight squares around you, clockwise from up
const int NOBODY = -1;                       // who hurt something, when it wasn't a player (an enemy, a wall, fire)
const char* const TITLE = "MOVE";            // the title screen's text (also shown when you die)

inline int sign(int v) { return (v > 0) - (v < 0); }
inline bool inBounds(int x, int y) { return x >= 0 && x < WIDTH && y >= 0 && y < HEIGHT; }
inline bool onBorder(int x, int y) { return x == 0 || y == 0 || x == WIDTH - 1 || y == HEIGHT - 1; }

// The square next to square i that way (see DIRS), into 'next'. False if that's off the screen.
inline bool beside(int i, int d, int& next)
{
    int x = i % WIDTH + DIRS[d][0], y = i / WIDTH + DIRS[d][1];
    next = y * WIDTH + x;
    return inBounds(x, y);
}

// Time. Every timer holds a millis() time, and is read one of two ways:
//   since(t)  how long ago t was: for when something happened (pressedAt, hurtAt, start...)
//   due(t)    whether t has come: for when something will happen (nextStep, nextFrame...)
// Both keep working when millis() wraps round to 0 (every 49.7 days). Comparing two times
// with < or > doesn't, so compare since()s instead.
inline unsigned long since(unsigned long t) { return millis() - t; }
inline bool due(unsigned long t) { return (long)(millis() - t) >= 0; }

// =====================================================================
// Types
// =====================================================================

// A list of N yes-or-no answers, one bit each
template <int N> struct Bits {
    uint8_t bytes[N > 0 ? (N + 7) / 8 : 1];
    bool has(int i) const { return bytes[i / 8] >> (i % 8) & 1; }
    void set(int i, bool on = true) { if (on) bytes[i / 8] |= 1 << (i % 8); else bytes[i / 8] &= ~(1 << (i % 8)); }
    bool any() const
    {
        for (uint8_t b : bytes) if (b) return true;
        return false;
    }
};

// Some of the world's '9's and '8's, by number (see PICKUPS in level.h)
using ItemSet = Bits<WORLD_PICKUPS>;

// A square of a level, by its room's grid position
struct Spot { int cellX, cellY, x, y; };
const Spot NO_SPOT = {0, 0, -1, -1};

// A melee attack that lands on its squares one at a time, MELEE_FLASH_MS each: your
// sword's swing, or a 'b's sweep (see landSquares). flashing(): is it on a square right
// now, and which step of it (counting from 0) is that?
struct Swing {
    bool active;
    unsigned long start;
    int length;                        // how many squares it lands on
    int landed;                        // how many it has so far
    int square() const { return since(start) < length * MELEE_FLASH_MS ? since(start) / MELEE_FLASH_MS : length; }   // the one it's on now (length: it's done)
    bool flashing(int& step) const { step = square(); return active && step < length; }
};

// Lands every square of a swing whose time has come, in order: hit(k) for square k. hit
// returns false if the swing should stop there (its owner died, say). Once its time is up,
// it's over.
template <typename Hit> void landSquares(Swing& s, Hit hit)
{
    int now = s.square();
    for (; s.active && s.landed <= now && s.landed < s.length; s.landed++) if (!hit(s.landed)) return;
    if (now >= s.length) s.active = false;
}

// A moving wall. phases: it passes through walls. start*: where it goes back to when its room empties.
struct Mover { int cell, x, y, dx, dy; bool phases; int startX, startY, startDx, startDy; };

// A shot. fromTile: the enemy square that fired it (-1 if none). byPlayer: the player who
// fired or reflected it (-1 if none); it can't hit them. fromHunter: it breaks a shield in
// one hit. A slanted shot (from a 'P') follows the pixel line from (startX, startY) in the
// direction (lineX, lineY), and lineSteps is how far along it is. For every other shot,
// lineX and lineY are 0.
enum { SHOT_ENEMY, SHOT_BLAST, SHOT_LIGHTNING, SHOT_REFLECTED };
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
    SCR_DEAD,      // you died: the scoreboard, or the title if you're alone
    SCR_GATE,      // someone walked into a gate: who's going (see Gates in game.cpp)
};
const int TEXT_COLUMNS = 256;        // the longest scrolling text, in columns (about 50 letters)
struct Screen {
    int mode;
    const char* const* picture;        // SCR_PICTURE: 9 rows, '#' = white
    uint8_t cols[TEXT_COLUMNS];        // one byte per column, bit 0 = top row
    int width, scroll, shownHp;
    bool thenHealth;                   // IMMACULACY: a press shows the health counter next
    unsigned long lastStep;            // when it last scrolled, or counted up
};

// A virtual buzzer, playing one sound effect at a time
struct SoundPlayer {
    const Note* effect;                // the effect playing (null: none)...
    int effectLen, effectIndex;        // ...how many notes it has, which one is playing,
    unsigned long noteStart;           // ...and when that one started
    int output;                        // what the buzzer is doing: 0, NOISE, or a frequency
};

struct Input {
    bool held[NUM_BUTTONS];
    bool swallowRelease[NUM_BUTTONS];  // ignore this button's next release
    bool ghostHold;                    // C: this A + B hold has made its ghost (one a hold)
    unsigned long pressedAt[NUM_BUTTONS];
    int heldDir;                       // RUN: direction being held (-1 = none)
    unsigned long nextRunStep;         // ...and when it steps you that way next, if you keep holding it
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
    Upgrades upgrades;
    Kit entered;                       // ...and what they had when they came into this level
    int deaths;                        // since they joined
    int kills;                         // enemies and players they've finished off, since they joined
    int lastScore;                     // their score just before they last died (see score())
    bool shielded;                     // you are holding your shield up
    bool shieldHold;                   // B is being held and your shield may/may not be up yet
    bool shieldShown;                  // the shield is displayed (not hidden by something in the way)
    bool shieldWaiting;                // swinging with A and B held: it comes out once the sword's past its square
    int shieldX, shieldY, shieldHits;  // that square, in your room: your own until you point it somewhere
    unsigned long shieldUpAt;          // when it was raised
    bool hasPrev;                      // where you were before this square (for knockback),
    int prevCell, prevX, prevY;        // unless you got here by teleporting
    bool voting, going;                // asked about a gate (see Gates in game.cpp), and going through it
    int screenBefore;                  // ...and the screen they were on when asked
    bool ghost;
    int ghostX, ghostY, ghostMoves;
    Swing swing;                       // your sword (see startSwing)...
    int swingFront;                    // ...and which way it started: see swingSquare()
    unsigned long hurtAt;
    Input in;
    Screen screen;
    SoundPlayer sound;
};

inline bool inWorld(const Player& p) { return p.inUse && p.spawned; }                // not on the title or death screen
inline bool canBeHit(const Player& p) { return inWorld(p) && p.screen.mode == SCR_PLAY; }   // ...and not paused on a text screen
inline bool inRoom(const Player& p, int cell) { return inWorld(p) && p.cell == cell; }
inline bool hittableIn(const Player& p, int cell) { return canBeHit(p) && p.cell == cell; }
inline bool ghostOn(const Player& p, int cell, int x, int y) { return inRoom(p, cell) && p.ghost && p.ghostX == x && p.ghostY == y; }
inline void face(Player& p, int dir) { p.faceX = DIRS[dir][0]; p.faceY = DIRS[dir][1]; }
inline Kit kitOf(const Player& p) { return {p.upgrades, p.maxHp, p.keys}; }

// Puts a player or a 'b' on a square (in that room)
template <typename Someone> void putAt(Someone& who, int cell, int x, int y)
{
    who.cell = cell;
    who.x = x;
    who.y = y;
}

// What a player leaves behind when they die (or leave) while others play on: keys, for
// anyone, and when they die, the '9's and '8's they were carrying, which only their owner
// sees and can pick up (see game.cpp)
struct Pile {
    bool active;
    int level, visit;                  // the level it's in, and which time there (see enterLevel)
    int cell, square, keys;
    int owner;                         // whose '9's and '8's are in it (-1 = nobody's: just keys)
    uint32_t made;                     // which pile this is, counting from the first ever: the lowest is the oldest
    ItemSet items;
};

// 'b': hunters. They aren't map squares: each one moves on its own, from room to room (see hunter.cpp).
struct Hunter {
    bool alive, awake;                  // awake: a player has been in its room (then it never stops)
    int cell, x, y;
    int hp = HUNTER_HP;
    unsigned long nextStep, nextShot;
    bool rushing;                       // hit with nowhere to back off or step aside to: it comes at
                                        // you at bullet speed, however far (see hurtHunter)
    Swing sweep;                        // its melee: the four squares around it, one at a time...
    int sweepFirst;                     // ...starting on this side (see DIRS), and on round
    unsigned long hurtAt;               // when it was last hurt, and who by (see hurtHunter)
    int hurtBy = NOBODY;
    // Its route (see findRoute): the entrance it leaves this room by (-1 = the goal is
    // in this room, -2 = none planned), planned from which room, toward which, and when
    int routeExit = -2, routeCell, routeGoalCell;
    unsigned long routeAt;
    bool confined;                      // the boss, or one he spawned: it never leaves its room, only hunts
                                        // who's in there, and doesn't keep the room awake by itself
};

// A laser (see lasers.cpp): a line of squares from (x, y), going (dx, dy). It warns (blinking
// dimly) 'warnings' times, then burns everything in it, LASER_DAMAGE every LASER_TICK_MS.
struct Laser {
    bool active;
    int cell;
    int8_t x, y, dx, dy;
    uint8_t length, warnings, burns;   // burns: how many times it's hurt what's in it so far
    unsigned long start;
};
enum { LASER_DARK, LASER_WARNING, LASER_BURNING };   // how a laser looks right now (see laserLight)

// Where a 'b' is headed: any of the goal squares in room 'cell' (-1: nowhere), stepping every 'pace'
struct Aim { bool goal[CELL_SIZE]; int cell; unsigned long pace; };

// Gates: someone walked into one, and everyone is deciding whether to go through it
struct GateVote { bool open; int toLevel; Spot to; bool travel; };   // travel: everyone's going, at the next frame

// =====================================================================
// The world's state, shared by every part. Everything about the level being played is sized
// to the biggest level (LARGEST, worked out in level.h), so any of them fits.
// ("inline" lets a header hold the one and only copy of each.)
// =====================================================================
inline const Level* level;                        // the level being played: the only one in RAM
inline int levelNumber, numRooms;                 // ...its number in LEVELS, and how many rooms it has
inline char tiles[LARGEST.rooms][CELL_SIZE];      // live copy of its rooms: doors open, enemies die, items go

// '9's and '8's, kept apart from tiles (the floor under them is
// just floor): 0 = none, otherwise its number in this level + 1
inline uint8_t pickupId[LARGEST.rooms][CELL_SIZE];   
inline int firstPickup;                           // ...and this level's first one's number in the world (see PICKUPS)
inline int8_t tileHp[LARGEST.rooms][CELL_SIZE];   // health of what's on each square: enemies, and 'o'
inline bool roomAwake[LARGEST.rooms];             // a room only runs while a player (or an awake 'b') is in it
// Awake rooms borrow a set of enemy timers each (see actTimer): one for each player and each 'b'
const int MAX_AWAKE = MAX_PLAYERS + LARGEST.hunters;
inline int8_t roomSlot[LARGEST.rooms];            // which set a room is using (-1 = asleep)

inline Player players[MAX_PLAYERS];
const int MAX_SHOTS = 128;                        // projectiles flying at once, across every room
inline Shot shots[MAX_SHOTS];
inline Mover movers[LARGEST.movers > 0 ? LARGEST.movers : 1];
inline int numMovers;
inline unsigned long nextMoverStep;               // when every awake room's moving walls step next
inline Hunter hunters[LARGEST.hunters + LARGEST.bosses > 0 ? LARGEST.hunters + LARGEST.bosses : 1];   // (one more for the boss: see boss.cpp)
inline int numHunters;
const int MAX_LASERS = 2 * WIDTH;                 // lasers at once (a boss's grid of them is the most)
inline Laser lasers[MAX_LASERS];
inline GateVote vote;
inline bool worldReset;                           // everyone died this frame: stop what you're doing

inline char& tileAt(int cell, int x, int y) { return tiles[cell][y * WIDTH + x]; }

// A random square of a room that passes 'test', or -1 if none does
template <typename Test> int randomSquare(Test test)
{
    int options[CELL_SIZE], n = 0;
    for (int i = 0; i < CELL_SIZE; i++) if(test(i)) options[n++] = i;
    return n > 0 ? options[random(n)] : -1;
}

// The first player who passes 'test', or null
template <typename Test> Player* findPlayer(Test test)
{
    for (Player& p : players) if (test(p)) return &p;
    return nullptr;
}

// =====================================================================
// What each part offers the others
// =====================================================================
// game.cpp: the world's squares
Player* playerAt(int cell, int x, int y);
int itemAt(int cell, int i);                      // the '9' or '8' on a square, by its number in the world, or -1
bool findTile(char t, int& cell, int& x, int& y);   // where this character first is in the level as it was built
bool walkable(int cell, int x, int y);            // can a player step onto it?
bool nextTo(int cell, int i, char t);             // is there a t next to square i (up, down, left, or right)?
bool bareFloor(int cell, int x, int y);           // floor with nothing on it: where enemies may step or be pushed
bool freeSquare(int cell, int i);                 // ...and no '9' or '8' either
int nearestFreeSquare(int cell, int x, int y);
bool nextSquare(int cell, int x, int y, int dx, int dy, int& toCell, int& toX, int& toY);   // one step that way
Player* shieldAt(int cell, int x, int y);         // whose shield is on this square, if anyone's
unsigned long& actTimer(int cell, int i);         // when this square last acted (an enemy, or a 'q')
// game.cpp: players in the world, gates, and piles
bool anyoneInWorld();
bool anyoneIn(int cell);
int playersInGame();
void resetIfEmpty();                              // nobody left in the world: the level (or the game) starts over
void spawnPlayer(Player& p);
void enterGate(Player& p, int cell, int x, int y);
void askAboutGate(Player& p, bool going);
void changeMind(Player& p);
void dropBelongings(Player& p, bool upgradesToo);
Pile* pileAt(int cell, int i);
Pile* pileSeen(const Player& viewer, int cell, int i);

// input.cpp
void buttonEvent(Player& p, int button, bool down);
void stopRunning(Player& p);
void updatePlayer(Player& p);

// player.cpp
const char* givePowerUp(Player& p, PowerUp power, bool announce);   // returns its name
void resetPlayer(Player& p);
void step(Player& p, int dir);
void hurtPlayer(Player& p, int damage, int by, bool evenIfFlashing = false);
void creditKill(int by);
void killPlayer(Player& p);
int score(const Player& p);
void raiseShield(Player& p);
void pointShield(Player& p);
void shieldHit(Player& p, int hits = 1);
bool pushPlayer(Player& p, int dx, int dy);
void startGhost(Player& p);
void removeGhost(Player& p);
void endGhost(Player& p, bool teleport);
void killGhost(Player& p);
void startSwing(Player& p);
bool swingSquare(const Player& p, int step, int& x, int& y);
bool swordSquare(const Player& p, int& x, int& y);
bool swordOn(const Player& p, int x, int y);
void updateSwing(Player& p);

// enemies.cpp
bool silverNow(int cell, char t);                 // 'h', or an 'H' with its shield up: nothing can push or hurt it
bool guardShielded(int cell);
void alertGuards(int cell);
void resetGuards();
void wakeEnemies(int cell);
void damageTile(int cell, int x, int y, int damage, int by);
void removeEnemy(int cell, int i, int by = NOBODY);
void placeEnemy(int cell, int i, char t);
bool uncrushable(int cell, int i);                // what a moving wall can't push or crush: it turns back
int dirTowards(int x, int y, int tx, int ty);
int linedUp(int cell, int x, int y, bool seesGhosts = false, bool ignoresGhosting = false);
bool fireWays(int cell, int x, int y, int ways, int fromTile, bool fromHunter = false);
void moveEnemy(int cell, int from, int to);
void updateEnemies(int cell);

// walls.cpp
void addMover(int cell, int i, char t);
bool moverAt(int cell, int x, int y);
bool pushEnemy(int cell, int x, int y, int dx, int dy);
void updateMovers(int cell);
void resetMovers(int cell);
int moverTicksWithin(unsigned long ms);
void predictMovers(int cell, uint8_t danger[CELL_SIZE]);
void switchOn(int cell, int i);
void updateSwitches(int cell, bool emptied);

// hunter.cpp
void addHunter(int cell, int i);
int hunterCost(int cell, int i);                  // what it costs a 'b' to get onto a square (0: it can't)
const Player* cornerSword(int cell, int x, int y);   // someone whose sword can hit a 'b' there, where its sweep can't reach them
Hunter* hunterAt(int cell, int x, int y);
void updateHunters();
void hurtHunter(Hunter& h, int damage, int awayX, int awayY, int by);
void killHunter(Hunter& h, int by);
bool pushHunter(Hunter& h, int dx, int dy);
bool sweepSquare(const Hunter& h, int step, int& x, int& y);
void wakeHunter(Hunter& h, int cell, int i, int hp, bool confined);

// routes.cpp
void loadEntrances();
int distanceAcross(int cellA, int a, int cellB, int b);   // how far apart two squares are, across the whole level
bool planStep(Hunter& h, const Aim& aim, int& stepCell, int& stepSquare);   // its next step toward where it's headed

// boss.cpp
void readyBoss();                                 // a level's just been loaded: its boss (if it has one) is ready
bool lockedIn(int cell);                          // nobody in this room can leave it, any way at all (the boss's, while he's alive)
bool bossOn(int cell, int i);                     // is the boss's body this square (as an H, h, or his own)?
void enemyMoved(int cell, int from, int to);      // an enemy moved (to -1: it's gone)
void hurtBoss(int damage, int by);
void bossStruck(int by);                          // a player hit his body
bool bossHunter(const Hunter& h);                 // is this 'b' the boss?
const TileLook* bossLook();                       // how he looks right now (see BOSS_TURNS)
void killBoss(int by);
void updateBoss();

// shots.cpp
Shot* fireShot(int cell, int x, int y, int dx, int dy, int kind, int fromTile, int byPlayer, bool fromHunter = false);
Shot* fireAlongLine(int cell, int x, int y, int tx, int ty, int kind, int fromTile, int byPlayer);
void sendBack(Shot& s);
void sendStraight(Shot& s, int dx, int dy);
void shotAhead(const Shot& s, int k, int& x, int& y);
bool onShotPath(const Shot& s, int x, int y);
bool inSight(int cell, int x, int y, int tx, int ty);
void clearShots(int cell);
void forgetShots(int byPlayer);
void moveShots();
void checkShots(int cell);

// lasers.cpp
void fireLaser(int cell, int x, int y, int dx, int dy);
bool lasersIn(int cell);
void clearLasers(int cell);
int laserLight(const Laser& l);
void updateLasers();

// screens.cpp
void showText(Player& p, const char* text, bool thenHealth);
void showTitle(Player& p, bool dead);
void showPicture(Player& p, const char* const* picture);
void pauseInput(Player& p);
void setText(Screen& s, const char* text, bool thenHealth);
void pressOnScreen(Player& p, int button);
void updateScreen(Player* p, Screen& s);
const Glyph* findGlyph(char c);
int glyphWidth(const Glyph& g);
uint8_t glyphColumn(const Glyph& g, int col);
void playSound(SoundPlayer& s, const Note* notes, int len);
void playInRoom(int cell, const Note* notes, int len);
void updateSound(SoundPlayer& s);
// A sound effect from sounds.h, for one player, or for everyone in a room
template <int N> void play(Player& p, const Note (&notes)[N]) { playSound(p.sound, notes, N); }
template <int N> void playIn(int cell, const Note (&notes)[N]) { playInRoom(cell, notes, N); }

// draw.cpp
void setupTextures();
uint32_t lookColor(const TileLook& look, int x, int y);   // a look's color right now (on square (x, y), for textures)
void updateTextures();
void drawRoom(const Player& viewer, uint32_t out[CELL_SIZE]);
void drawScreen(const Player* viewer, const Screen& s, uint32_t out[CELL_SIZE]);

}  // namespace game
