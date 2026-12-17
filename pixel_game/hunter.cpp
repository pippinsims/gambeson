// 'b', the hunter. Asleep until a player comes into its room. Then it hunts the nearest
// player, from room to room, for good (its room stays awake around it):
//   you're in another room: it walks there (HUNTER_STEP_MS per step), through the level's
//     entrances (see planStep)
//   you're HUNTER_RANGE or more away on either axis: it walks to a square lined up with
//     you, HUNTER_RANGE away, and shoots at you like an 'e': a step, then HUNTER_SHOT_MS
//     later, a shot (see lineUp)
//   you're closer than that on both axes: it charges (HUNTER_CHARGE_MS per step, bullet
//     speed), and next to you, it sweeps the four squares around it (which also kills any
//     enemy next to it), at most every HUNTER_SWEEP_MS (see charge)
// Its shots and its sweep break a shield in one hit. Touching someone's shield, it sweeps
// at the shield. Hit it, and it backs off and shoots back, or steps aside, or with nowhere
// to go, rushes you (see hurtHunter). It dodges your shots when it can (see hunterDodge).
// To clear an enemy out of its way it sweeps. Across a moving wall's path, it dashes at
// bullet speed.
// Surviving comes before attacking: it never steps (or sweeps) where a moving wall, a sword
// swing, or one of your shots will reach it while it's there (see hunterSafe). It waits for
// the way to clear instead. Rushing you, it takes your shots (see hurtHunter).
#include <utility>
#include "world.h"

namespace game {

const int SWEEP_SQUARES = 4;                  // its sweep: up, right, down, left...
const unsigned long SWEEP_MS = SWEEP_SQUARES * MELEE_FLASH_MS;   // ...one square every MELEE_FLASH_MS



static void startHunter(Hunter& h, int cell, int i)
{
    h = Hunter();
    h.alive = true;
    putAt(h, cell, i % WIDTH, i / WIDTH);
}

// It takes a moment to notice you
static void wakeUp(Hunter& h)
{
    h.awake = true;
    h.nextStep = h.nextShot = millis() + HUNTER_STEP_MS;
}

void addHunter(int cell, int i) { startHunter(hunters[numHunters++], cell, i); }

// A 'b' that's awake from the start (the boss's: see boss.cpp)
void wakeHunter(Hunter& h, int cell, int i, int hp, bool confined)
{
    startHunter(h, cell, i);
    h.hp = hp;
    h.confined = confined;
    wakeUp(h);
}

Hunter* hunterAt(int cell, int x, int y)
{
    for (int k = 0; k < numHunters; k++) if(hunters[k].alive && hunters[k].cell == cell && hunters[k].x == x && hunters[k].y == y) return &hunters[k];
    return nullptr;
}

// The boss, as a 'b', dies with it
void killHunter(Hunter& h, int by)
{
    bool boss = bossHunter(h);
    h.alive = false;
    if(boss) killBoss(by);
    else creditKill(by);
}


// =====================================================================
// Where it can go, and what's safe
// =====================================================================
// What it costs a 'b' to get onto a square (0 = it can't): an enemy costs the sweep that
// kills it, then the step. A shield is solid to it, like it is to a chaser, and so is the
// boss, whatever he is (its sweep can't kill him).
int hunterCost(int cell, int i)
{
    if(shieldAt(cell, i % WIDTH, i / WIDTH) || bossOn(cell, i)) return 0;
    char t = tiles[cell][i];
    if(t == T_EMPTY || t == T_KEY || isButton(t) || t == T_SWITCH_OPEN) return 1;
    return isEnemy(t) ? 1 + HUNTER_KILL_COST : 0;
}

// Open ground for a 'b' (see hunterCost), with nobody on it
static bool hunterCanEnter(int cell, int x, int y) { return hunterCost(cell, y * WIDTH + x) == 1 && !moverAt(cell, x, y) && !playerAt(cell, x, y) && !hunterAt(cell, x, y); }

// No moving wall arriving on this square in the next 'ms' (danger: from predictMovers)
static bool safeFor(const uint8_t danger[CELL_SIZE], int square, unsigned long ms) { return danger[square] == 0 || danger[square] > moverTicksWithin(ms); }

// Someone diagonally next to (x, y) whose sword reaches the corners (with two '8's, see
// SWING_STEPS), or null. There, they can hit a 'b', but its sweep (the four squares beside
// it) can't reach them: so it never goes there, and if it finds itself there, it leaves.
const Player* cornerSword(int cell, int x, int y) { return findPlayer([&](const Player& p) { return hittableIn(p, cell) && p.upgrades.swords >= 2 && abs(p.x - x) == 1 && abs(p.y - y) == 1; }); }

// Will a sword swing that's under way still land on this square? (A swing lands one square
// at a time, MELEE_FLASH_MS each: swing.landed is the next one, see landSquares.)
static bool swingComing(const Player& p, int x, int y)
{
    int sx, sy;
    for (int step = p.swing.landed; step < p.swing.length; step++) if(swingSquare(p, step, sx, sy) && sx == x && sy == y) return true;
    return false;
}

static bool swordComing(int cell, int x, int y) { return findPlayer([&](const Player& p) { return hittableIn(p, cell) && p.swing.active && swingComing(p, x, y); }); }

// Is this shot on (x, y), or going to reach it within 'range' of its steps (one a frame), with
// nothing in the way (see shotAhead)? A 'b' in the way doesn't count: it's the one moving.
// (Already on the square counts too: stepping onto it would swap places with it.)
static bool shotReaches(const Shot& s, int x, int y, int range)
{
    for (int k = 0; k <= range; k++) {
        int sx, sy;
        shotAhead(s, k, sx, sy);
        if(!inBounds(sx, sy)) return false;
        if(sx == x && sy == y) return true;
        if(k > 0 && (isBlocking(tileAt(s.cell, sx, sy)) || moverAt(s.cell, sx, sy) || shieldAt(s.cell, sx, sy))) return false;
    }
    return false;
}

// Is one of the players' shots coming at (x, y)?
static bool shotComing(int cell, int x, int y, int range)
{
    for (const Shot& s : shots) if(s.active && s.kind != SHOT_ENEMY && s.cell == cell && shotReaches(s, x, y, range)) return true;
    return false;
}

// Safe for a 'b' to be on (x, y) for the next 'ms' (danger: that room's moving walls, from
// predictMovers): no moving wall will reach it, none of your shots will (unless it's
// rushing you: then it takes them, see hurtHunter), and if it's a square it would move
// onto, no sword swing that's under way will. (A swing already heading for the square
// it's on reaches it whatever it does there: that's your one hit.) An open 'Q' is only
// ever safe for a dash through it: it could close any moment. And never diagonally next
// to someone whose sword reaches the corners (see cornerSword).
static bool hunterSafe(const Hunter& h, const uint8_t danger[CELL_SIZE], int cell, int x, int y, unsigned long ms)
{
    bool here = cell == h.cell && x == h.x && y == h.y;
    return safeFor(danger, y * WIDTH + x, ms) && (here || !swordComing(cell, x, y))
           && (h.rushing || !shotComing(cell, x, y, ms / FRAME_MS + 1))
           && (ms <= HUNTER_DASH_MS || tiles[cell][y * WIDTH + x] != T_SWITCH_OPEN)
           && !cornerSword(cell, x, y);
}

// =====================================================================
// Its sweep: the four squares around it, one at a time
// =====================================================================
// Can it start another sweep yet? Not until HUNTER_SWEEP_MS after its last one began.
static bool sweepReady(const Hunter& h) { return due(h.sweep.start + HUNTER_SWEEP_MS); }

// Where step number 'step' of its sweep lands: on round from the side it started on.
// Returns false if it's off the screen.
bool sweepSquare(const Hunter& h, int step, int& x, int& y)
{
    int side = (h.sweepFirst + step) % 4;
    x = h.x + DIRS[side][0];
    y = h.y + DIRS[side][1];
    return inBounds(x, y);
}

// It breaks a shield at once, hurts a player, and kills any enemy it touches
static bool sweepLands(Hunter& h, int k)
{
    int x, y;
    if(!sweepSquare(h, k, x, y)) return true;
    Player* shield = shieldAt(h.cell, x, y);
    Player* p = playerAt(h.cell, x, y);
    if(shield) shieldHit(*shield, SHIELD_BREAK_HITS);
    else if(p) hurtPlayer(*p, PLAYER_DAMAGE, NOBODY);
    if(isEnemy(tiles[h.cell][y * WIDTH + x])) removeEnemy(h.cell, y * WIDTH + x);
    return !worldReset;
}

// Its sweep, landing on each square in turn as its time comes
static void sweepOn(Hunter& h) { landSquares(h.sweep, [&](int k) { return sweepLands(h, k); }); }

// Starts with firstDir (whoever it's swinging at, so it lands there at once), and goes on
// round. Only through trySweep, which checks it's safe first.
static void startSweep(Hunter& h, int firstDir)
{
    h.sweepFirst = firstDir >= 0 ? firstDir : 0;
    h.sweep = {true, millis(), SWEEP_SQUARES, 0};
    playIn(h.cell, SND_A);
    sweepOn(h);
}

// Its sweep, if it's safe to: it can't move while it sweeps, so not if anything (see
// hunterSafe) would reach it before it's done. True if it started one.
static bool trySweep(Hunter& h, int firstDir)
{
    uint8_t danger[CELL_SIZE];
    predictMovers(h.cell, danger);
    if(!hunterSafe(h, danger, h.cell, h.x, h.y, SWEEP_MS)) return false;
    startSweep(h, firstDir);
    return true;
}

// Next to you, and ready: it sweeps you (and it's done rushing). True if it did.
static bool sweepIfBeside(Hunter& h, const Player& target)
{
    if(abs(target.x - h.x) + abs(target.y - h.y) != 1 || !sweepReady(h) || !trySweep(h, dirTowards(h.x, h.y, target.x, target.y))) return false;
    h.rushing = false;
    return true;
}

// Touching someone's shield (being held off), it swings at it
static bool sweepAtShield(Hunter& h)
{
    for (int d = 0; d < 4; d++) if(shieldAt(h.cell, h.x + DIRS[d][0], h.y + DIRS[d][1]) && sweepReady(h) && trySweep(h, d)) return true;
    return false;
}

// =====================================================================
// Moving
// =====================================================================
// Pushed one square (by a moving wall or a shield). Off the edge of a room, it's pushed
// into the next room, if there is one, nothing's in the way there, and it isn't confined to
// its own. False if there's no room to push it.
bool pushHunter(Hunter& h, int dx, int dy)
{
    int cell, x, y;
    if(!nextSquare(h.cell, h.x, h.y, dx, dy, cell, x, y) || (h.confined && cell != h.cell) || !hunterCanEnter(cell, x, y)) return false;
    putAt(h, cell, x, y);
    return true;
}

// It waits a moment, and looks again. (Always false: it didn't step.)
static bool waitAMoment(Hunter& h)
{
    h.nextStep = millis() + HUNTER_WAIT_MS;
    return false;
}

// An enemy in its way: it sweeps, which kills it (and any other enemy next to it). Just
// swept: it waits for the next one. A moving wall coming: not now.
static bool sweepThrough(Hunter& h, int cell, int square, unsigned long interval)
{
    if(!sweepReady(h)) {
        h.nextStep = h.sweep.start + HUNTER_SWEEP_MS;
        return false;
    }
    if(!trySweep(h, cell == h.cell ? dirTowards(h.x, h.y, square % WIDTH, square / WIDTH) : 0)) return waitAMoment(h);
    h.nextStep = millis() + interval;
    return true;
}

// Steps onto a square (someone there, or it's confined and that's in another room: it waits a
// moment). Walking, its shot comes HUNTER_SHOT_MS later.
static bool hunterTryStep(Hunter& h, int cell, int square, unsigned long interval)
{
    if(h.confined && cell != h.cell) return waitAMoment(h);
    if(isEnemy(tiles[cell][square])) return sweepThrough(h, cell, square, interval);
    if(!hunterCanEnter(cell, square % WIDTH, square / WIDTH)) return waitAMoment(h);
    putAt(h, cell, square % WIDTH, square / WIDTH);
    h.nextStep = millis() + interval;
    if(interval == HUNTER_STEP_MS) h.nextShot = millis() + HUNTER_SHOT_MS;
    return true;
}

// A free square, safe from moving walls, that no shot is coming at (so never along the
// shot's own line, even rushing)
static bool canDodgeTo(const Hunter& h, const uint8_t danger[CELL_SIZE], int x, int y)
{
    return inBounds(x, y) && hunterCanEnter(h.cell, x, y) && hunterSafe(h, danger, h.cell, x, y, HUNTER_DASH_MS) && !shotComing(h.cell, x, y, HUNTER_DODGE_RANGE + 1);
}

static bool dodgeTo(Hunter& h, int x, int y)
{
    putAt(h, h.cell, x, y);
    h.nextStep = millis() + HUNTER_DASH_MS;
    return true;
}

// One of your shots coming at it (within HUNTER_DODGE_RANGE): it steps aside. True if it
// did. If it can't, see moveShots: the shot hits it, or 1 time in HUNTER_REFLECT_CHANCE, it
// bounces it back.
static bool hunterDodge(Hunter& h)
{
    uint8_t danger[CELL_SIZE];
    if(!shotComing(h.cell, h.x, h.y, HUNTER_DODGE_RANGE)) return false;
    predictMovers(h.cell, danger);
    for (int d = 0; d < 4; d++) if(canDodgeTo(h, danger, h.x + DIRS[d][0], h.y + DIRS[d][1])) return dodgeTo(h, h.x + DIRS[d][0], h.y + DIRS[d][1]);
    return false;
}

// One square that way, in its own room, if it can stand there and nothing's about to
// reach it there (see hunterSafe). False if not.
static bool hunterBackOff(Hunter& h, int dx, int dy)
{
    uint8_t danger[CELL_SIZE];
    if(!inBounds(h.x + dx, h.y + dy) || !hunterCanEnter(h.cell, h.x + dx, h.y + dy)) return false;
    predictMovers(h.cell, danger);
    return hunterSafe(h, danger, h.cell, h.x + dx, h.y + dy, HUNTER_SWEEP_MS) && pushHunter(h, dx, dy);
}

// One square, the first way that's straight away from you (along = 1), or across your line
// (along = 0), if it can
static bool hunterMoveOff(Hunter& h, int awayX, int awayY, int along)
{
    for (int d = 0; d < 4; d++) if(sign(DIRS[d][0] * awayX + DIRS[d][1] * awayY) == along && hunterBackOff(h, DIRS[d][0], DIRS[d][1])) return true;
    return false;
}

// Straight away from you (from a corner, either way away)
static bool hunterBackAway(Hunter& h, int awayX, int awayY) { return hunterMoveOff(h, awayX, awayY, 1); }

// Out of your line of fire: across it (there's none from a corner)
static bool hunterStepAside(Hunter& h, int awayX, int awayY) { return hunterMoveOff(h, awayX, awayY, 0); }

// =====================================================================
// Shooting, and being hurt
// =====================================================================
// Like an 'e': one shot toward each player lined up with it, in sight
static void hunterShoot(Hunter& h) { fireWays(h.cell, h.x, h.y, linedUp(h.cell, h.x, h.y), -1, true); }

// It can't be worn down by attacking very fast: after one of your attacks hurts it, your next
// within HUNTER_GUARD_MS doesn't. (Hits in the same instant are one attack: a BLAST and a
// LIGHTNING flying together both count. Someone else's attack counts as usual.)
static bool tooSoon(const Hunter& h, int by) { return by != NOBODY && by == h.hurtBy && millis() != h.hurtAt && since(h.hurtAt) < HUNTER_GUARD_MS; }

// It steps back from an attack that comes too soon if it can, and otherwise blocks it
static void guardAgainst(Hunter& h, int awayX, int awayY) { if(h.rushing || !hunterBackAway(h, awayX, awayY)) playIn(h.cell, SND_BLOCK); }

// After backing off or stepping aside, it holds that spot for HUNTER_SWEEP_MS
static void holdAfterHit(Hunter& h)
{
    h.sweep.active = h.rushing = false;
    h.nextStep = millis() + HUNTER_SWEEP_MS;
}

// Boxed in, it swings back now (if it's safe), and comes at you straight after: at bullet
// speed, however far away you are, taking any more hits, until it gets out of your line of
// fire or reaches you and sweeps. (Unless that swing took the last player out, and the
// world's started over.)
static void rushYou(Hunter& h, int awayX, int awayY)
{
    if(!h.sweep.active && !h.rushing) trySweep(h, dirTowards(h.x, h.y, h.x - awayX, h.y - awayY));
    if(worldReset) return;
    h.rushing = true;
    h.nextStep = millis();
}

// It doesn't stand there and take another: it backs off one square straight away from you
// and shoots back. If it can't, it steps aside, out of your line of fire. Neither ever takes
// it out of its room (or you could drive it out and back by shooting it). With nowhere to
// go, it rushes you. (Rushing, it only steps aside now, never back.)
static void reactToHit(Hunter& h, int awayX, int awayY)
{
    bool backed = !h.rushing && hunterBackAway(h, awayX, awayY);
    h.awake = true;
    if(backed) hunterShoot(h);
    if(backed || hunterStepAside(h, awayX, awayY)) holdAfterHit(h);
    else rushYou(h, awayX, awayY);
}

// You hit it (awayX, awayY: straight away from whoever did; by: who)
void hurtHunter(Hunter& h, int damage, int awayX, int awayY, int by)
{
    if(tooSoon(h, by)) {
        guardAgainst(h, awayX, awayY);
        return;
    }
    h.hurtAt = millis();
    h.hurtBy = by;
    h.hp -= damage;
    playIn(h.cell, SND_DMG);
    if(h.hp <= 0) killHunter(h, by);
    else reactToHit(h, awayX, awayY);
}

// =====================================================================
// Where it's headed
// =====================================================================
// The squares next to a player (where it can sweep them from). Not their own square: a
// shield on them would make that one impossible to reach.
static void besideTarget(const Player& p, bool goal[CELL_SIZE])
{
    int next;
    for (int d = 0; d < 4; d++) if(beside(p.y * WIDTH + p.x, d, next)) goal[next] = true;
}

static int distanceTo(const Hunter& h, const Player& p) { return distanceAcross(p.cell, p.y * WIDTH + p.x, h.cell, h.y * WIDTH + h.x); }

// Someone it could go after: anyone who can be hit (in its own room, if it's confined there)
static bool huntable(const Hunter& h, const Player& p) { return canBeHit(p) && (!h.confined || p.cell == h.cell); }

// The nearest of them, anywhere in the level (by distance across it)
static Player* hunterTarget(const Hunter& h)
{
    Player* best = nullptr;
    for (Player& p : players) if(huntable(h, p) && (!best || distanceTo(h, p) < distanceTo(h, *best))) best = &p;
    return best;
}

// Rushing you only goes on while you're in its room, in line with it
static bool inLineOfFire(const Hunter& h, const Player* target) { return target && target->cell == h.cell && (target->x == h.x || target->y == h.y); }

// Close (or rushing you): it charges at you, and next to you, sweeps. False if it swept.
static bool charge(Hunter& h, const Player& target, Aim& aim)
{
    aim.pace = HUNTER_CHARGE_MS;
    if(sweepIfBeside(h, target)) return false;
    besideTarget(target, aim.goal);
    return true;
}

// Squares lined up with you, HUNTER_RANGE away, that it could stand on and see you from.
// False if there are none.
static bool shootingSpots(const Hunter& h, const Player& target, bool goal[CELL_SIZE])
{
    bool any = false;
    for (int d = 0; d < 4; d++) {
        int x = target.x + DIRS[d][0] * HUNTER_RANGE, y = target.y + DIRS[d][1] * HUNTER_RANGE;
        if(inBounds(x, y) && hunterCost(h.cell, y * WIDTH + x) && inSight(h.cell, x, y, target.x, target.y)) any = goal[y * WIDTH + x] = true;
    }
    return any;
}

// Its shot, HUNTER_SHOT_MS into its turn (if you're lined up), and then not again until the
// next turn's
static void shootOnTurn(Hunter& h, const Player& target)
{
    if(!due(h.nextShot)) return;
    if(target.x == h.x || target.y == h.y) hunterShoot(h);
    h.nextShot = h.nextStep + HUNTER_SHOT_MS;
    if(due(h.nextShot)) h.nextShot = millis() + HUNTER_STEP_MS;
}

// Holding its spot, its turn still comes round
static void holdSpot(Hunter& h, const Aim& aim)
{
    if(!aim.goal[h.y * WIDTH + h.x] || !due(h.nextStep)) return;
    h.nextStep = millis() + HUNTER_STEP_MS;
    h.nextShot = millis() + HUNTER_SHOT_MS;
}

// Far: it lines up with you, in sight, and shoots. Nowhere to shoot from: it closes in.
static void lineUp(Hunter& h, const Player& target, Aim& aim)
{
    if(!shootingSpots(h, target, aim.goal)) besideTarget(target, aim.goal);
    shootOnTurn(h, target);
    holdSpot(h, aim);
}

// Where it's headed: you (in another room, it goes there), or a square lined up with you to
// shoot from. False if it swept you instead.
static bool aimAt(Hunter& h, const Player& target, Aim& aim)
{
    int dx = abs(target.x - h.x), dy = abs(target.y - h.y);
    aim.cell = target.cell;
    if(target.cell != h.cell) besideTarget(target, aim.goal);
    else if(h.rushing || (dx < HUNTER_RANGE && dy < HUNTER_RANGE)) return charge(h, target, aim);
    else lineUp(h, target, aim);
    return true;
}

// Is it going anywhere it isn't already?
static bool headingSomewhere(const Hunter& h, const Aim& aim) { return aim.cell >= 0 && !(aim.cell == h.cell && aim.goal[h.y * WIDTH + h.x]); }

// =====================================================================
// Each frame
// =====================================================================
// It never stays in an open 'Q' (it could close on it any moment), or diagonally next to a
// sword that reaches the corners (see cornerSword)
static bool mustLeave(const Hunter& h) { return tiles[h.cell][h.y * WIDTH + h.x] == T_SWITCH_OPEN || cornerSword(h.cell, h.x, h.y); }

// Leaving, it goes on along its way if it can, at dash speed (so it still goes through such
// doors, and on to your side)
static bool leaveOnWay(Hunter& h, const Aim& aim)
{
    int cell, square;
    uint8_t there[CELL_SIZE];
    if(!headingSomewhere(h, aim) || !planStep(h, aim, cell, square)) return false;
    predictMovers(cell, there);
    return hunterSafe(h, there, cell, square % WIDTH, square / WIDTH, HUNTER_DASH_MS) && hunterTryStep(h, cell, square, HUNTER_DASH_MS);
}

// How far a square that way is from someone (0 if there's nobody)
static int awayFrom(const Hunter& h, const Player* p, int d) { return p ? abs(h.x + DIRS[d][0] - p->x) + abs(h.y + DIRS[d][1] - p->y) : 0; }

// Which ways to try first, getting out: away from a sword at its corner, if that's why
static void escapeOrder(const Hunter& h, int order[4])
{
    const Player* sword = cornerSword(h.cell, h.x, h.y);
    for (int d = 0; d < 4; d++) order[d] = d;
    for (int a = 1; a < 4; a++) for (int b = a; b > 0 && awayFrom(h, sword, order[b]) > awayFrom(h, sword, order[b - 1]); b--) std::swap(order[b], order[b - 1]);
}

// fullySafe: somewhere safe from everything. Otherwise just not crushed: being hit beats that.
static bool getOutTo(Hunter& h, const uint8_t danger[CELL_SIZE], int d, bool fullySafe)
{
    int x = h.x + DIRS[d][0], y = h.y + DIRS[d][1], square = y * WIDTH + x;
    if(!inBounds(x, y) || hunterCost(h.cell, square) != 1) return false;
    bool ok = fullySafe ? !danger[square] && tiles[h.cell][square] != T_SWITCH_OPEN && hunterSafe(h, danger, h.cell, x, y, HUNTER_DASH_MS) : safeFor(danger, square, HUNTER_DASH_MS);
    return ok && hunterTryStep(h, h.cell, square, HUNTER_DASH_MS);
}

// Out of where it is, right now, at dash speed
static void getOut(Hunter& h, const uint8_t danger[CELL_SIZE])
{
    int order[4];
    escapeOrder(h, order);
    for (int pass = 0; pass < 2; pass++) for (int d : order) if(getOutTo(h, danger, d, pass == 0)) return;
}

// A step toward its goal. In (or next to) a moving wall's path, it dashes, and only onto a
// square that's safe for that long; stepping in next to you to attack, that square has to
// stay safe through its sweep too (into an open 'Q': a dash, see hunterSafe). Not safe: it
// waits a moment and looks again. In next to you, it swings as it arrives: no wait.
static void takeStep(Hunter& h, const Aim& aim, const uint8_t danger[CELL_SIZE], const Player* target)
{
    int cell, square;
    uint8_t there[CELL_SIZE];
    if(!headingSomewhere(h, aim) || !planStep(h, aim, cell, square)) return;
    predictMovers(cell, there);
    bool dash = danger[h.y * WIDTH + h.x] || there[square] || tiles[cell][square] == T_SWITCH_OPEN;
    unsigned long interval = dash ? HUNTER_DASH_MS : aim.pace;
    bool attacking = aim.pace == HUNTER_CHARGE_MS && cell == aim.cell && aim.goal[square];
    if(!hunterSafe(h, there, cell, square % WIDTH, square / WIDTH, attacking ? interval + SWEEP_MS : interval)) waitAMoment(h);
    else if(hunterTryStep(h, cell, square, interval) && attacking) sweepIfBeside(h, *target);
}

// Not getting crushed (or caught in a door, or at a corner) comes first: it gets out right
// now. Otherwise, when it's time, a step toward where it's headed.
static void hunt(Hunter& h)
{
    Player* target = hunterTarget(h);
    Aim aim = {{}, -1, HUNTER_STEP_MS};
    uint8_t danger[CELL_SIZE];
    if(h.rushing && !inLineOfFire(h, target)) h.rushing = false;
    if(target && !aimAt(h, *target, aim)) return;
    predictMovers(h.cell, danger);
    if(mustLeave(h) && leaveOnWay(h, aim)) return;
    if(mustLeave(h) || !safeFor(danger, h.y * WIDTH + h.x, aim.pace)) getOut(h, danger);
    else if(due(h.nextStep)) takeStep(h, aim, danger, target);
}

static void updateHunter(Hunter& h)
{
    if(h.sweep.active) sweepOn(h);
    else if(!hunterDodge(h) && !sweepAtShield(h)) hunt(h);
}

// It wakes when someone comes into its room
static void wakeIfSomeoneHere(Hunter& h) { if(anyoneIn(h.cell)) wakeUp(h); }

void updateHunters()
{
    for (int k = 0; k < numHunters && !worldReset; k++) {
        if(hunters[k].alive && hunters[k].awake) updateHunter(hunters[k]);
        else if(hunters[k].alive) wakeIfSomeoneHere(hunters[k]);
    }
}

}  // namespace game
