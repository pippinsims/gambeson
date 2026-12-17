// Enemies that are map squares, and each one's turn:
//   'e' and 'h' shoot at every player lined up with them ('h' also sees ghosts)
//   'E' steps toward the closest player, or hits them if already next to them
//   'H' red: each ENEMY_FIRE_MS it steps like an 'E', and GUARD_SHOT_MS later it shoots
//       like an 'e' (see guardTurn). Attacked, it turns silver for a while (shield up):
//       it can't move, and shoots like 'h'. It never sees players in ghost mode, and
//       keeps its shield up while anyone in the room is one.
//   'P' shoots at every player it can see, along the pixel line to them, at any angle
//   'p' doesn't act on its own: each room's 'p' spreads together (see spreadPink)
//   'z' fires every open direction, 'Z' does too but only when someone lines up
// ('b' isn't a map square: it moves on its own, see hunter.cpp.)
#include "world.h"

namespace game {

static unsigned long guardFrom[LARGEST.rooms];        // every H in a room has its silver shield up from this time...
static unsigned long guardUntil[LARGEST.rooms];       // ...until this one (they're always alerted together)
static unsigned long nextPinkSpread[MAX_AWAKE];       // when each awake room's 'p' spreads next (by roomSlot)
static Bits<CELL_SIZE> guardShot[MAX_AWAKE];          // has each red H had its shot this turn? (see guardTurn)

// =====================================================================
// H's silver shield
// =====================================================================
// Are this room's H behind their silver shields right now?
bool guardShielded(int cell) { return due(guardFrom[cell]) && !due(guardUntil[cell]); }

// Enemies that nothing can push or hurt right now (except their own reflected shots):
// 'h', and an 'H' while its silver shield is up
bool silverNow(int cell, char t) { return t == T_SILVER || (t == T_GUARD && guardShielded(cell)); }

// Every H in the room has its shield up from 'from' (or still, if it's up already) until 'until'
static void raiseGuards(int cell, unsigned long from, unsigned long until)
{
    if(!guardShielded(cell)) guardFrom[cell] = from;
    guardUntil[cell] = until;
}

// Someone attacked (A or B): every H in the room raises its shield GUARD_DELAY_STEPS
// swing steps later (time for one hit to land, even the front of a two-8 sweep), for
// GUARD_SHIELD_MS. Attacking again restarts that timer.
void alertGuards(int cell)
{
    unsigned long raised = millis() + GUARD_DELAY_STEPS * MELEE_FLASH_MS;
    raiseGuards(cell, raised, raised + GUARD_SHIELD_MS);
}

// A new level: no H has its shield up
void resetGuards() { for (int c = 0; c < numRooms; c++) guardFrom[c] = guardUntil[c] = 0; }

// Has this red H shot yet this turn? Its timer (in actTimer) is when its turn began, and
// whether it's shot is the one thing that timer can't tell, so that's a bit of its own.
static bool guardHasShot(int cell, int i) { return roomSlot[cell] >= 0 && guardShot[roomSlot[cell]].has(i); }
static void setGuardShot(int cell, int i, bool shot) { if(roomSlot[cell] >= 0) guardShot[roomSlot[cell]].set(i, shot); }

// A room waking up: its enemies' turns start now, its 'p' spreads a turn from now, and no
// H has had its shot
void wakeEnemies(int cell)
{
    for (int i = 0; i < CELL_SIZE; i++) actTimer(cell, i) = millis();
    if(roomSlot[cell] < 0) return;
    nextPinkSpread[roomSlot[cell]] = millis() + PINK_SPREAD_MS;
    guardShot[roomSlot[cell]] = {};
}

// =====================================================================
// Being hurt
// =====================================================================
// An enemy is gone: killed (by gets the kill), or crushed or swept away (by NOBODY). The
// boss's body never goes this way (see hurtBoss).
void removeEnemy(int cell, int i, int by)
{
    if(bossOn(cell, i)) return;
    tiles[cell][i] = T_EMPTY;
    tileHp[cell][i] = 0;
    enemyMoved(cell, i, -1);
    creditKill(by);
    playIn(cell, SND_DMG);
}

// A new enemy on a square (spawned, or 'p' spreading): full health, and its turn starts now
void placeEnemy(int cell, int i, char t)
{
    tiles[cell][i] = t;
    tileHp[cell][i] = ENEMY_HP;
    actTimer(cell, i) = millis();
    setGuardShot(cell, i, false);
}

// Silver enemies, and the boss's body
bool uncrushable(int cell, int i) { return silverNow(cell, tiles[cell][i]) || bossOn(cell, i); }

static void breakShotDoor(int cell, int i)
{
    tiles[cell][i] = T_EMPTY;
    playIn(cell, SND_DOOR);
}

// Whatever's on a square with health (an enemy, or an 'o') loses some, and at none it's
// gone. by: the player who did it (killing an enemy counts for them), or NOBODY. The boss's
// body passes it on to him.
void damageTile(int cell, int x, int y, int damage, int by)
{
    int i = y * WIDTH + x;
    if(bossOn(cell, i)) {
        hurtBoss(damage, by);
        return;
    }
    tileHp[cell][i] -= damage;
    if(tileHp[cell][i] > 0) playIn(cell, SND_DMG);
    else if(tiles[cell][i] == T_SHOT_DOOR) breakShotDoor(cell, i);
    else removeEnemy(cell, i, by);
}

// Moves an enemy (its health and timers too) from one square of a room to another
void moveEnemy(int cell, int from, int to)
{
    tiles[cell][to] = tiles[cell][from];
    tileHp[cell][to] = tileHp[cell][from];
    actTimer(cell, to) = actTimer(cell, from);
    setGuardShot(cell, to, guardHasShot(cell, from));
    tiles[cell][from] = T_EMPTY;
    enemyMoved(cell, from, to);
}

// =====================================================================
// Aiming and shooting
// =====================================================================
// Which way (0-3) to go from (x, y) to hit (tx, ty) in a straight line, or -1 (the same
// square, or not lined up)
int dirTowards(int x, int y, int tx, int ty)
{
    if((x == tx) == (y == ty)) return -1;
    for (int d = 0; d < 4; d++) if(DIRS[d][0] == sign(tx - x) && DIRS[d][1] == sign(ty - y)) return d;
    return -1;
}

// A player an enemy in this room can see. ignoresGhosting: players in ghost mode can't be
// seen at all ('H').
static bool visibleTo(const Player& p, int cell, bool ignoresGhosting) { return hittableIn(p, cell) && !(ignoresGhosting && p.ghost); }

// The way from (x, y) to (tx, ty), as a bit (1 << d), if they're lined up in sight. 0 if not.
static int wayIfInSight(int cell, int x, int y, int tx, int ty)
{
    int d = dirTowards(x, y, tx, ty);
    return d >= 0 && inSight(cell, x, y, tx, ty) ? 1 << d : 0;
}

// seesGhosts: a player's ghost counts too ('h')
static int waysToPlayer(const Player& p, int cell, int x, int y, bool seesGhosts)
{
    int ways = wayIfInSight(cell, x, y, p.x, p.y);
    if(seesGhosts && p.ghost) ways |= wayIfInSight(cell, x, y, p.ghostX, p.ghostY);
    return ways;
}

// Which ways from (x, y) someone is lined up, in sight (see inSight): bit d for DIRS[d]
int linedUp(int cell, int x, int y, bool seesGhosts, bool ignoresGhosting)
{
    int ways = 0;
    for (const Player& p : players) if(visibleTo(p, cell, ignoresGhosting)) ways |= waysToPlayer(p, cell, x, y, seesGhosts);
    return ways;
}

// One enemy shot from (x, y) each way in 'ways' (bit d for DIRS[d]). True if there were any.
bool fireWays(int cell, int x, int y, int ways, int fromTile, bool fromHunter)
{
    for (int d = 0; d < 4; d++) if(ways >> d & 1) fireShot(cell, x, y, DIRS[d][0], DIRS[d][1], SHOT_ENEMY, fromTile, -1, fromHunter);
    return ways != 0;
}

// One shot toward each direction that has someone lined up ('e', 'h', and 'H')
static bool shootLinedUp(int cell, int i, bool seesGhosts, bool ignoresGhosting)
{
    int x = i % WIDTH, y = i / WIDTH;
    return fireWays(cell, x, y, linedUp(cell, x, y, seesGhosts, ignoresGhosting), i);
}

// Every way from square i that isn't blocked right away
static int openWays(int cell, int i)
{
    int ways = 0, next;
    for (int d = 0; d < 4; d++) if(beside(i, d, next) && !isBlocking(tiles[cell][next]) && !moverAt(cell, next % WIDTH, next / WIDTH)) ways |= 1 << d;
    return ways;
}

// Fires in every open direction ('z' and 'Z')
static bool fireEveryWay(int cell, int i)
{
    fireWays(cell, i % WIDTH, i / WIDTH, openWays(cell, i), i);
    return true;
}

// 'P': a shot at each player it can see, along the pixel line to them (straight, 1:1,
// 1:2, 2:3, ...), carrying on past them until it hits something
static bool shootAtAnyAngle(int cell, int i)
{
    int x = i % WIDTH, y = i / WIDTH;
    bool fired = false;
    for (Player& p : players) if(hittableIn(p, cell) && inSight(cell, x, y, p.x, p.y)) fired = fireAlongLine(cell, x, y, p.x, p.y, SHOT_ENEMY, i, -1) || fired;
    return fired;
}

// =====================================================================
// Moving
// =====================================================================
// The closest player it can see (by squares walked, not diagonals), and how far, or null
static Player* closestTo(int cell, int x, int y, bool ignoresGhosting, int& best)
{
    Player* target = nullptr;
    best = 999;
    for (Player& p : players) {
        int d = abs(p.x - x) + abs(p.y - y);
        if(visibleTo(p, cell, ignoresGhosting) && d < best) { target = &p; best = d; }
    }
    return target;
}

// A random sidestep, across the way it wanted to go
static void sidestep(bool vertical, int& dx, int& dy)
{
    int side = random(2) ? 1 : -1;
    dx = vertical ? side : 0;
    dy = vertical ? 0 : side;
}

// It closes the bigger gap first, and tries a random sidestep if that's blocked. Both
// blocked: it's stuck this turn.
static void stepToward(int cell, int i, const Player& target)
{
    int x = i % WIDTH, y = i / WIDTH, gapX = target.x - x, gapY = target.y - y;
    bool vertical = abs(gapY) >= abs(gapX);
    int dx = vertical ? 0 : sign(gapX), dy = vertical ? sign(gapY) : 0;
    if(!bareFloor(cell, x + dx, y + dy)) sidestep(vertical, dx, dy);
    if(!bareFloor(cell, x + dx, y + dy)) return;
    actTimer(cell, i) = millis();
    moveEnemy(cell, i, (y + dy) * WIDTH + (x + dx));
}

// 'E' goes after the closest player, or hits them if they're next to it
static bool chase(int cell, int i, bool ignoresGhosting)
{
    int dist;
    Player* target = closestTo(cell, i % WIDTH, i / WIDTH, ignoresGhosting, dist);
    if(!target) return false;
    if(dist == 1) hurtPlayer(*target, PLAYER_DAMAGE, NOBODY);
    else stepToward(cell, i, *target);
    return true;
}

// If it moves, its timer and shot go with it
static void guardSteps(int cell, int i)
{
    actTimer(cell, i) = millis();
    setGuardShot(cell, i, false);
    chase(cell, i, true);
}

static void guardShoots(int cell, int i)
{
    setGuardShot(cell, i, true);
    shootLinedUp(cell, i, false, true);
}

// A red H's turn: a step (like an 'E') every ENEMY_FIRE_MS, and GUARD_SHOT_MS into it, a
// shot (like an 'e', if it can see you). So it steps, shoots, steps, shoots.
static void guardTurn(int cell, int i)
{
    unsigned long turn = since(actTimer(cell, i));
    if(turn >= ENEMY_FIRE_MS) guardSteps(cell, i);
    else if(turn >= GUARD_SHOT_MS && !guardHasShot(cell, i)) guardShoots(cell, i);
}

// =====================================================================
// 'p', spreading. Every PINK_SPREAD_MS, a room's 'p' spreads onto 0 to 3 new squares, each
// one next to (up, down, left, or right of) any 'p' in the room, never onto the room's
// border. The same pace however many there are, so it never snowballs.
// =====================================================================
// A shield held out in front of someone blocks it (one on their own square doesn't)
static bool heldShieldAt(int cell, int x, int y)
{
    Player* shield = shieldAt(cell, x, y);
    return shield && !(shield->x == x && shield->y == y);
}

// Open floor (or a player) next to a 'p', and not on the room's border
static bool pinkCanSpreadTo(int cell, int i)
{
    int x = i % WIDTH, y = i / WIDTH;
    if(onBorder(x, y) || tiles[cell][i] != T_EMPTY || moverAt(cell, x, y) || pileAt(cell, i) || hunterAt(cell, x, y) || heldShieldAt(cell, x, y)) return false;
    return nextTo(cell, i, T_PINK);
}

// Spreading onto a player stops there and hurts them (every time, even right after
// another), unless it kills them. True if they're still standing there (or everyone died).
static bool stopsPink(Player& p, int cell, int i)
{
    hurtPlayer(p, PLAYER_DAMAGE, NOBODY, true);
    return worldReset || (inRoom(p, cell) && p.y * WIDTH + p.x == i);
}

// A stopped try doesn't use up the player's square, so a big spread can hit you more than
// once (up to 3 damage). A ghost there is left alone: ghosts pass through 'p'.
static void spreadOnto(int cell, int i)
{
    Player* p = playerAt(cell, i % WIDTH, i / WIDTH);
    if(!p || !stopsPink(*p, cell, i)) placeEnemy(cell, i, T_PINK);
}

// One square more, picked at random from where it can go. False if it can't go anywhere.
static bool spreadOnce(int cell)
{
    int i = randomSquare([&](int k) { return pinkCanSpreadTo(cell, k); });
    if(i >= 0) spreadOnto(cell, i);
    return i >= 0;
}

static void spreadPink(int cell)
{
    if(roomSlot[cell] < 0 || !due(nextPinkSpread[roomSlot[cell]])) return;
    nextPinkSpread[roomSlot[cell]] = millis() + PINK_SPREAD_MS;
    int count = random(4);
    for (int n = 0; n < count && !worldReset; n++) if(!spreadOnce(cell)) return;
}

// =====================================================================
// Every turn
// =====================================================================
// Each enemy's turn: how often it comes, and what it does then. act returns true if it did
// something: then its turn starts over. If not (nobody to shoot), it tries again next frame.
struct EnemyTurn { char tile; unsigned long every; bool (*act)(int cell, int i); };
const EnemyTurn ENEMY_TURNS[] = {
    {T_ENEMY,      ENEMY_FIRE_MS,  [](int c, int i) { return shootLinedUp(c, i, false, false); }},
    {T_SILVER,     SILVER_FIRE_MS, [](int c, int i) { return shootLinedUp(c, i, true, false); }},
    {T_CHASER,     ENEMY_FIRE_MS,  [](int c, int i) { return chase(c, i, false); }},
    {T_GUARD,      SILVER_FIRE_MS, [](int c, int i) { return shootLinedUp(c, i, false, true); }},   // silver (red: see guardTurn)
    {T_ANGLER,     ENEMY_FIRE_MS,  shootAtAnyAngle},
    {T_LASER,      LASER_FIRE_MS,  fireEveryWay},
    {T_LASER_WAIT, LASER_FIRE_MS,  [](int c, int i) { return linedUp(c, i % WIDTH, i / WIDTH) && fireEveryWay(c, i); }},
};

static const EnemyTurn* turnOf(char t)
{
    for (const EnemyTurn& turn : ENEMY_TURNS) if(turn.tile == t) return &turn;
    return nullptr;
}

// A red H has a turn of its own
static void enemyTurn(int cell, int i)
{
    char t = tiles[cell][i];
    const EnemyTurn* turn = turnOf(t);
    if(t == T_GUARD && !guardShielded(cell)) guardTurn(cell, i);
    else if(turn && since(actTimer(cell, i)) >= turn->every && turn->act(cell, i)) actTimer(cell, i) = millis();
}

static bool ghostIn(int cell) { return findPlayer([&](const Player& p) { return inRoom(p, cell) && p.ghost; }); }

// While anyone in the room is a ghost, every H keeps its shield up (its usual countdown
// starts once the ghost's gone)
void updateEnemies(int cell)
{
    if(ghostIn(cell)) raiseGuards(cell, millis(), millis() + GUARD_SHIELD_MS);
    spreadPink(cell);
    updateSwitches(cell, false);
    for (int i = 0; i < CELL_SIZE && !worldReset; i++) enemyTurn(cell, i);
}

}  // namespace game
