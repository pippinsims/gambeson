// 'B', the boss. He never leaves his room, and nobody who comes into it can leave it until he's
// dead (see lockedIn): not by walking, being pushed or knocked back (see placePlayer), or by a
// gate, anywhere in the level (see enterGate). While anyone's in there, he goes from
// state to state (see BOSS_TURNS), each with a body to match:
//   GUARD   an 'H' on the map (so whatever an H does, he does), until he's taken
//           BOSS_GUARD_DAMAGE. He starts this way.
//   DEATH   his own body, for BOSS_DEATH_MS: hit him, or be next to him (up, down, left, or
//           right of him), and you die, and he teleports somewhere else in the room
//   LASERS  his own body, still and unhurtable, while he fires BOSS_ROUNDS_MIN to _MAX rounds
//           of BOSS_LASERS_MIN to _MAX lasers, from random edges of the room across it (see
//           lasers.cpp). Each round comes once the last is gone.
//   SPAWN   no body: he teleports to a safe square (see safeSpot), spawns four enemies next to it
//           (see MINIONS), and is gone until they're all destroyed. With no safe square, he fires
//           a grid of lasers (along every other row and column), and tries again once it's gone.
//   SILVER  an 'h' in the middle of the room, for BOSS_SILVER_MS
//   HUNT    a 'b' that never leaves the room, until he dies. Only once he's down to BOSS_HUNT_HP.
// Whatever would hurt his body hurts him (see hurtBoss), and at no health he's dead. With nobody
// left in his room, he starts over (see startOver). Each state has its own look (see BOSS_TURNS).
// "Next to" a square, here, is the four squares up, down, left, and right of it.
#include "world.h"

namespace game {

enum { BOSS_GUARD, BOSS_DEATH, BOSS_LASERS, BOSS_SPAWN, BOSS_SILVER, BOSS_HUNT, BOSS_STATES };

struct Boss {
    bool alive, engaged;           // engaged: someone's come into his room since he last started over
    int cell, home;                // his room, and where he starts in it
    int square;                    // where his body is (with none, where it'll next appear)
    char body;                     // his body on the map (T_GUARD, T_SILVER, T_BOSS_DEATH, T_BOSS_LASER), or 0
    int slot = -1;                 // his 'b' in HUNT, or the one he spawned: its place in hunters[]
    int hp, state, hurt;           // hurt: how much he's taken in this state
    unsigned long until;           // when DEATH or SILVER is over
    int roundsLeft;                // LASERS: rounds still to fire
    bool spawned;                  // SPAWN: his enemies are out...
    Bits<CELL_SIZE> minions;       // ...and which squares of his room hold the ones on the map
};
static Boss boss;                  // (a level has one at most)

static void beginState(int state);
static void teleport();

// =====================================================================
// His room, and his body
// =====================================================================
bool lockedIn(int cell) { return boss.alive && cell == boss.cell; }

bool bossOn(int cell, int i) { return boss.alive && boss.body && cell == boss.cell && i == boss.square; }

static Hunter& bossSlot() { return hunters[boss.slot]; }

bool bossHunter(const Hunter& h) { return boss.alive && boss.state == BOSS_HUNT && &h == &bossSlot(); }

// On the free square nearest where he is (with none free, he goes without one)
static void takeBody(char t)
{
    int i = nearestFreeSquare(boss.cell, boss.square % WIDTH, boss.square / WIDTH);
    if(i < 0) return;
    boss.square = i;
    boss.body = t;
    placeEnemy(boss.cell, i, t);
}

static void leaveBody()
{
    if(boss.body) tiles[boss.cell][boss.square] = T_EMPTY;
    boss.body = 0;
}

// His body goes where it's moved, and so do the squares of the enemies he spawned
void enemyMoved(int cell, int from, int to)
{
    if(!boss.alive || cell != boss.cell) return;
    if(boss.body && from == boss.square && to >= 0) boss.square = to;
    if(boss.minions.has(from) && to >= 0) boss.minions.set(to);
    boss.minions.set(from, false);
}

// =====================================================================
// Hurting him
// =====================================================================
void hurtBoss(int damage, int by)
{
    boss.hp -= damage;
    boss.hurt += damage;
    playIn(boss.cell, SND_DMG);
    if(boss.hp <= 0) killBoss(by);
}

void killBoss(int by)
{
    leaveBody();
    boss.alive = false;
    creditKill(by);
    playIn(boss.cell, SND_BOSS_DIE);
}

// Death: then he's somewhere else
static void deathTouch(Player& p)
{
    killPlayer(p);
    if(!worldReset) teleport();
}

// Player 'by' hit his own body: in DEATH, that's death
void bossStruck(int by)
{
    if(boss.state == BOSS_DEATH && by >= 0 && by < MAX_PLAYERS && canBeHit(players[by])) deathTouch(players[by]);
}

// =====================================================================
// Teleporting
// =====================================================================
static bool besideSquare(const Player& p, int i) { return abs(p.x - i % WIDTH) + abs(p.y - i / WIDTH) == 1; }

// Someone next to square i of his room
static Player* playerBeside(int i) { return findPlayer([&](const Player& p) { return hittableIn(p, boss.cell) && besideSquare(p, i); }); }

// Somewhere else he could go: clear, with nobody next to it too
static bool landing(int i, bool clear) { return i != boss.square && freeSquare(boss.cell, i) && !(clear && playerBeside(i)); }

// Somewhere else in the room at random, with nobody next to it if he can
static void teleport()
{
    int to = randomSquare([](int i) { return landing(i, true); });
    if(to < 0) to = randomSquare([](int i) { return landing(i, false); });
    if(to < 0) return;
    moveEnemy(boss.cell, boss.square, to);
    playIn(boss.cell, SND_TELEPORT);
}

// =====================================================================
// DEATH and LASERS
// =====================================================================
// Nobody's caught next to him as it begins: he teleports away first
static void beginDeath()
{
    takeBody(T_BOSS_DEATH);
    boss.until = millis() + BOSS_DEATH_MS;
    if(boss.body && playerBeside(boss.square)) teleport();
}

// One death a frame: by the next, he's gone from next to anyone else
static bool deathTurn()
{
    Player* p = boss.body ? playerBeside(boss.square) : nullptr;
    if(p) deathTouch(*p);
    return due(boss.until);
}

static void beginLasers()
{
    takeBody(T_BOSS_LASER);
    boss.roundsLeft = random(BOSS_ROUNDS_MIN, BOSS_ROUNDS_MAX + 1);
}

// From a random square of a random edge, into the room: straight across, or slanting either way
static void fireFromEdge()
{
    int side = random(4), i = edgeSquare(side, random(WIDTH)), slant = random(3) - 1;
    int dx = -SIDE_DX[side], dy = -SIDE_DY[side];
    fireLaser(boss.cell, i % WIDTH, i / WIDTH, dx ? dx : slant, dy ? dy : slant);
}

static bool laserTurn()
{
    if(lasersIn(boss.cell)) return false;
    if(boss.roundsLeft == 0) return true;
    boss.roundsLeft--;
    for (int n = random(BOSS_LASERS_MIN, BOSS_LASERS_MAX + 1); n > 0; n--) fireFromEdge();
    return false;
}

// =====================================================================
// SPAWN
// =====================================================================
// What he spawns, and how likely each is: 'b' half as likely as the rest, and only one at a time
struct Minion { char tile; int weight; };
const Minion MINIONS[] = { {T_ENEMY, 2}, {T_CHASER, 2}, {T_PINK, 2}, {T_ANGLER, 2}, {T_SILVER, 2}, {T_GUARD, 2}, {T_HUNTER, 1} };

static int weightOf(const Minion& m, bool hunterToo) { return m.tile != T_HUNTER || hunterToo ? m.weight : 0; }

static char pickMinion(bool hunterToo)
{
    int total = 0, roll;
    for (const Minion& m : MINIONS) total += weightOf(m, hunterToo);
    roll = random(total);
    for (const Minion& m : MINIONS) if((roll -= weightOf(m, hunterToo)) < 0) return m.tile;
    return T_ENEMY;
}

// A 'b' takes his 'b' slot; every other kind goes on the map
static void spawnMinion(int i)
{
    char t = pickMinion(!bossSlot().alive);
    if(t == T_HUNTER) wakeHunter(bossSlot(), boss.cell, i, HUNTER_HP, true);
    else placeEnemy(boss.cell, i, t);
    boss.minions.set(i, t != T_HUNTER);
}

// Bare floor, with bare floor next to it, none of it on the room's border (where a 'p' can't be)
static bool safeSpot(int i)
{
    int x = i % WIDTH, y = i / WIDTH, next;
    if(x < 2 || y < 2 || x > WIDTH - 3 || y > HEIGHT - 3 || !freeSquare(boss.cell, i)) return false;
    for (int d = 0; d < 4; d++) if(!beside(i, d, next) || !freeSquare(boss.cell, next)) return false;
    return true;
}

// Every other column, from the top, and every other row, from the left
static void fireGrid()
{
    for (int x = 0; x < WIDTH; x += 2) fireLaser(boss.cell, x, 0, 0, 1);
    for (int y = 0; y < HEIGHT; y += 2) fireLaser(boss.cell, 0, y, 1, 0);
}

// His four, one next to each side of a safe square, or with none, the grid
static void trySpawn()
{
    int at = randomSquare(safeSpot), next;
    if(at < 0) {
        fireGrid();
        return;
    }
    boss.square = at;
    for (int d = 0; d < 4; d++) if(beside(at, d, next)) spawnMinion(next);
    boss.spawned = true;
    playIn(boss.cell, SND_TELEPORT);
}

static void beginSpawn()
{
    boss.spawned = false;
    trySpawn();
}

// Once the grid's gone, he tries again; once his enemies are all gone, it's over
static bool spawnTurn()
{
    if(lasersIn(boss.cell)) return false;
    if(!boss.spawned) trySpawn();
    return boss.spawned && !boss.minions.any() && !bossSlot().alive;
}

// =====================================================================
// GUARD, SILVER, and HUNT
// =====================================================================
static void beginGuard() { takeBody(T_GUARD); }

static void beginSilver()
{
    boss.square = HEIGHT / 2 * WIDTH + WIDTH / 2;
    takeBody(T_SILVER);
    boss.until = millis() + BOSS_SILVER_MS;
    playIn(boss.cell, SND_TELEPORT);
}

// Everything he has left, he has as a 'b'
static void beginHunt() { wakeHunter(bossSlot(), boss.cell, boss.square, boss.hp, true); }

// =====================================================================
// From state to state
// =====================================================================
// How each state begins, its turn each frame (true once it's over), and how he looks (in SPAWN,
// he's nowhere to be seen)
struct BossTurn { void (*begin)(); bool (*turn)(); TileLook look; };
const BossTurn BOSS_TURNS[] = {
    {beginGuard,  [] { return boss.hurt >= BOSS_GUARD_DAMAGE; }, {T_GUARD, LOOK_SOLID, COLOR_BOSS_GUARD}},
    {beginDeath,  deathTurn,                                     {T_BOSS_DEATH, LOOK_FAST_BLINK, COLOR_BOSS_DEATH}},
    {beginLasers, laserTurn,                                     {T_BOSS_LASER, LOOK_SOLID, COLOR_LASER}},
    {beginSpawn,  spawnTurn,                                     {T_EMPTY, LOOK_SOLID, 0}},
    {beginSilver, [] { return due(boss.until); },                {T_SILVER, LOOK_SOLID, COLOR_BOSS_SILVER}},
    {beginHunt,   [] { return false; },                          {T_HUNTER, LOOK_SOLID, COLOR_BOSS_HUNT}},
};
static_assert(sizeof(BOSS_TURNS) / sizeof(BOSS_TURNS[0]) == BOSS_STATES, "Each of the boss's states needs its turn in BOSS_TURNS");

// As an 'H' with its shield up, he looks like one (silver: nothing hurts him then)
const TileLook* bossLook()
{
    static const TileLook shielded = {T_GUARD, LOOK_SOLID, COLOR_SILVER};
    return boss.state == BOSS_GUARD && guardShielded(boss.cell) ? &shielded : &BOSS_TURNS[boss.state].look;
}

static void beginState(int state)
{
    leaveBody();
    boss.state = state;
    boss.hurt = 0;
    BOSS_TURNS[state].begin();
}

// Any state but the one he's in: HUNT only once he's down to BOSS_HUNT_HP, and never straight after SPAWN
static bool canFollow(int next)
{
    if(next == boss.state) return false;
    return next != BOSS_HUNT || (boss.state != BOSS_SPAWN && boss.hp <= BOSS_HUNT_HP);
}

// At random (after SPAWN, BOSS_SPAWN_AGAIN % of the time, it's SPAWN again)
static int nextState()
{
    int options[BOSS_STATES], n = 0;
    if(boss.state == BOSS_SPAWN && random(100) < BOSS_SPAWN_AGAIN) return BOSS_SPAWN;
    for (int s = 0; s < BOSS_STATES; s++) if(canFollow(s)) options[n++] = s;
    return options[random(n)];
}

// =====================================================================
// Starting over, and each frame
// =====================================================================
// The enemies he spawned go too (nobody gets the kills)
static void clearMinions()
{
    for (int i = 0; i < CELL_SIZE; i++) if(boss.minions.has(i)) tiles[boss.cell][i] = T_EMPTY;
    boss.minions = {};
    bossSlot().alive = false;
}

// As he was when the level began: an 'H' at his 'B', at full health
static void startOver()
{
    clearMinions();
    leaveBody();
    clearLasers(boss.cell);
    boss.square = boss.home;
    boss.hp = BOSS_HP;
    boss.engaged = false;
    beginState(BOSS_GUARD);
}

// His 'b' slot comes after the level's own 'b's
void readyBoss()
{
    int cell, x, y;
    boss = Boss();
    if(!findTile(T_BOSS, cell, x, y)) return;
    boss.alive = true;
    boss.cell = cell;
    boss.home = y * WIDTH + x;
    boss.slot = numHunters;
    hunters[numHunters++] = Hunter();
    startOver();
}

void updateBoss()
{
    if(!boss.alive) return;
    if(!anyoneIn(boss.cell)) {
        if(boss.engaged) startOver();
        return;
    }
    boss.engaged = true;
    if(BOSS_TURNS[boss.state].turn() && !worldReset && boss.alive) beginState(nextState());
}

}  // namespace game
