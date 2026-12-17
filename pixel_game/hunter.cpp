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

const uint16_t NO_ROUTE = 0xFFFF;
const int SWEEP_SQUARES = 4;                  // its sweep: up, right, down, left...
const unsigned long SWEEP_MS = SWEEP_SQUARES * MELEE_FLASH_MS;   // ...one square every MELEE_FLASH_MS

// Entrances (see forEachEntrance in level.h): a run of squares along one side of a room,
// and the entrance across from it in the next room. They're in order, room by room.
struct Entrance { int16_t cell; uint8_t side, from, to; int16_t across; };
static Entrance entrances[LARGEST.entrances > 0 ? LARGEST.entrances : 1];
static int numEntrances;
// Route planning's scratch (see findRoute): each entrance is a node, and the goal is one more,
// after them all (number numEntrances). For each: the best cost found to reach it, where that
// came from, and its place in the heap of nodes still to look at, most promising first.
static uint16_t routeCost[LARGEST.entrances + 1];
static int16_t routeFrom[LARGEST.entrances + 1];     // -1 = straight from the hunter
static int16_t routeHeap[LARGEST.entrances + 1];
static int16_t routeSlot[LARGEST.entrances + 1];     // -1 = not in the heap, -2 = done
static int heapSize;
static int goalRoom, goalSquares[CELL_SIZE], numGoalSquares;   // the route being planned: where to
static uint16_t roomCost[CELL_SIZE];                 // one room's search: cost to each square...
static int8_t roomFrom[CELL_SIZE];                   // ...and the square it came from
static unsigned long routesPlanned;                  // how many whole routes have been planned (for testing)

// Where a 'b' is headed: any of the goal squares in room 'cell' (-1: nowhere), stepping every 'pace'
struct Aim { bool goal[CELL_SIZE]; int cell; unsigned long pace; };

void addHunter(int cell, int i)
{
    Hunter& h = hunters[numHunters++];
    h = Hunter();
    h.alive = true;
    putAt(h, cell, i % WIDTH, i / WIDTH);
}

Hunter* hunterAt(int cell, int x, int y)
{
    for (int k = 0; k < numHunters; k++) if(hunters[k].alive && hunters[k].cell == cell && hunters[k].x == x && hunters[k].y == y) return &hunters[k];
    return nullptr;
}

void killHunter(Hunter& h, int by)
{
    h.alive = false;
    creditKill(by);
}

// Where a square is in the whole level (rooms side by side), and how far apart two are
static int worldX(int cell, int square) { return level->rooms[cell].x * WIDTH + square % WIDTH; }
static int worldY(int cell, int square) { return level->rooms[cell].y * HEIGHT + square / WIDTH; }
static int distanceAcross(int cellA, int a, int cellB, int b) { return abs(worldX(cellA, a) - worldX(cellB, b)) + abs(worldY(cellA, a) - worldY(cellB, b)); }

// =====================================================================
// Where it can go, and what's safe
// =====================================================================
// What it costs a 'b' to get onto a square (0 = it can't): an enemy costs the sweep that
// kills it, then the step. A shield is solid to it, like it is to a chaser.
static int hunterCost(int cell, int i)
{
    if(shieldAt(cell, i % WIDTH, i / WIDTH)) return 0;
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
static const Player* cornerSword(int cell, int x, int y) { return findPlayer([&](const Player& p) { return hittableIn(p, cell) && p.upgrades.swords >= 2 && abs(p.x - x) == 1 && abs(p.y - y) == 1; }); }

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
// Searching a room (Dial's algorithm: steps cost 1 to 1 + HUNTER_KILL_COST, so a few buckets
// of squares by cost find the cheapest ways quickly)
// =====================================================================
const int BUCKETS = 2 + HUNTER_KILL_COST;
struct Buckets { uint8_t squares[BUCKETS][CELL_SIZE * 4]; int count[BUCKETS]; };

static void addToBucket(Buckets& b, int cost, int square) { if(b.count[cost % BUCKETS] < CELL_SIZE * 4) b.squares[cost % BUCKETS][b.count[cost % BUCKETS]++] = square; }

static void startSearchAt(Buckets& b, int square)
{
    roomCost[square] = 0;
    addToBucket(b, 0, square);
}

// The square across from an entrance's k-th one, in the next room
static int crossAt(const Entrance& e, int k) { return edgeSquare(entrances[e.across].side, k); }

// Can a 'b' cross there right now: open ground on both sides?
static bool canCross(const Entrance& e, int k) { return hunterCost(e.cell, edgeSquare(e.side, k)) && hunterCost(entrances[e.across].cell, crossAt(e, k)); }

// From square 'from', or, coming in through an entrance, from any of its squares it could
// have crossed onto
static void startSearch(Buckets& b, int from, const Entrance* through)
{
    if(!through) startSearchAt(b, from);
    else for (int k = through->from; k <= through->to; k++) if(canCross(*through, k)) startSearchAt(b, edgeSquare(through->side, k));
}

// A cheaper way to 'next', from 'square'? Routes go round squares next to a sword that
// reaches the corners (see cornerSword).
static void reachVia(int cell, int square, int next, int cost, Buckets& b)
{
    int step = hunterCost(cell, next);
    if(!step || cost + step >= roomCost[next] || cornerSword(cell, next % WIDTH, next / WIDTH)) return;
    roomCost[next] = cost + step;
    roomFrom[next] = square;
    addToBucket(b, cost + step, next);
}

static void searchFrom(int cell, int square, int cost, Buckets& b)
{
    int next;
    for (int d = 0; d < 4; d++) if(beside(square, d, next)) reachVia(cell, square, next, cost, b);
}

// Every square in the bucket for this cost (skipping any found cheaper since). False if it was empty.
static bool searchBucket(int cell, int cost, Buckets& b)
{
    int k = cost % BUCKETS;
    if(b.count[k] == 0) return false;
    for (int n = 0; n < b.count[k]; n++) if(roomCost[b.squares[k][n]] == cost) searchFrom(cell, b.squares[k][n], cost, b);
    b.count[k] = 0;
    return true;
}

// The cheapest way from square 'from' (or in through an entrance) to every square in a room,
// into roomCost and roomFrom. Moving walls and people don't count: they move.
static void searchRoom(int cell, int from, const Entrance* through = nullptr)
{
    Buckets b;
    for (int& n : b.count) n = 0;
    for (int i = 0; i < CELL_SIZE; i++) roomCost[i] = NO_ROUTE;
    for (int i = 0; i < CELL_SIZE; i++) roomFrom[i] = -1;
    startSearch(b, from, through);
    for (int cost = 0, empty = 0; empty < BUCKETS; cost++) empty = searchBucket(cell, cost, b) ? 0 : empty + 1;
}

// =====================================================================
// Entrances
// =====================================================================
// The first of a room's entrances (they're in order, room by room, so each step of the
// search halves what's left to look through)
static int firstEntrance(int cell)
{
    int low = 0, high = numEntrances;
    while (low < high) {
        int middle = (low + high) / 2;
        if(entrances[middle].cell < cell) low = middle + 1;
        else high = middle;
    }
    return low;
}

// Is entrance f still one of this room's? (for going through a room's, from firstEntrance)
static bool ofRoom(int f, int cell) { return f < numEntrances && entrances[f].cell == cell; }

// The entrance across from this one: among the other room's, on the opposite side, starting
// at the same square
static int16_t entranceAcross(const Entrance& here)
{
    int other = here.across;
    int16_t found = here.across;
    for (int f = firstEntrance(other); ofRoom(f, other); f++) if(entrances[f].side == (here.side + 2) % 4 && entrances[f].from == here.from) found = f;
    return found;
}

// The level's entrances, in level.h's order (so, room by room), and which is across from each
void loadEntrances()
{
    numEntrances = 0;
    forEachEntrance(*level, [](int c, int side, int from, int to, int other) { entrances[numEntrances++] = {(int16_t)c, (uint8_t)side, (uint8_t)from, (uint8_t)to, (int16_t)other}; });
    for (int e = 0; e < numEntrances; e++) entrances[e].across = entranceAcross(entrances[e]);
}

// Which square along an entrance this is (its k along the edge), or -1 if it isn't one of them
static int alongEntrance(const Entrance& e, int square)
{
    for (int k = e.from; k <= e.to; k++) if(edgeSquare(e.side, k) == square) return k;
    return -1;
}

// The cheapest of an entrance's squares it could cross from, by roomCost (just searched):
// what it costs (NO_ROUTE if none), and which square (into 'square')
static uint16_t reachCost(const Entrance& e, int& square)
{
    uint16_t best = NO_ROUTE;
    for (int k = e.from; k <= e.to; k++) {
        int s = edgeSquare(e.side, k);
        if(canCross(e, k) && roomCost[s] < best) { best = roomCost[s]; square = s; }
    }
    return best;
}

// The cheapest square it can cross onto, across an entrance (0 if it can't cross at all)
static int cheapestCrossing(const Entrance& e)
{
    int cheapest = 0;
    for (int k = e.from; k <= e.to; k++) {
        int cost = canCross(e, k) ? hunterCost(entrances[e.across].cell, crossAt(e, k)) : 0;
        if(cost && (!cheapest || cost < cheapest)) cheapest = cost;
    }
    return cheapest;
}

// =====================================================================
// Planning a route: A* over the entrances, from the hunter, through particular entrances (two
// in the same room count as connected only if it can really get from one to the other in
// that room, as it is right now), to any goal square in goalRoom. So every route it plans can
// be walked, and it comes into each room the right way.
// =====================================================================
static int goalNode() { return numEntrances; }

// A node's cost so far, plus straight-line steps to the nearest goal (from an entrance's middle)
static uint32_t routeScore(int node)
{
    if(node == goalNode()) return routeCost[node];
    const Entrance& e = entrances[node];
    int square = edgeSquare(e.side, (e.from + e.to) / 2), best = NO_ROUTE;
    for (int k = 0; k < numGoalSquares; k++) if(distanceAcross(e.cell, square, goalRoom, goalSquares[k]) < best) best = distanceAcross(e.cell, square, goalRoom, goalSquares[k]);
    return (uint32_t)routeCost[node] + best;
}

// The heap: each node's place is kept in routeSlot, so a cheaper way to one can move it up
static void heapSwap(int a, int b)
{
    std::swap(routeHeap[a], routeHeap[b]);
    routeSlot[routeHeap[a]] = a;
    routeSlot[routeHeap[b]] = b;
}

static bool heapBefore(int a, int b) { return routeScore(routeHeap[a]) < routeScore(routeHeap[b]); }

static void heapRise(int at) { for (; at > 0 && heapBefore(at, (at - 1) / 2); at = (at - 1) / 2) heapSwap(at, (at - 1) / 2); }

static void heapSink(int at)
{
    for (;;) {
        int l = 2 * at + 1, r = l + 1, least = at;
        if(l < heapSize && heapBefore(l, least)) least = l;
        if(r < heapSize && heapBefore(r, least)) least = r;
        if(least == at) return;
        heapSwap(at, least);
        at = least;
    }
}

static void heapPush(int node)
{
    routeSlot[node] = heapSize;
    routeHeap[heapSize++] = node;
}

// The most promising node still to look at (now done), or -1 if there are none left
static int popRoute()
{
    if(heapSize == 0) return -1;
    int best = routeHeap[0];
    heapSwap(0, --heapSize);
    heapSink(0);
    routeSlot[best] = -2;
    return best;
}

// A cheaper way to a node?
static void relax(int node, uint32_t cost, int from)
{
    if(routeSlot[node] == -2 || cost >= routeCost[node]) return;
    routeCost[node] = cost;
    routeFrom[node] = from;
    if(routeSlot[node] < 0) heapPush(node);
    heapRise(routeSlot[node]);
}

// The goal, by roomCost (just searched in goalRoom)
static void relaxGoal(uint32_t base, int from) { for (int k = 0; k < numGoalSquares; k++) if(roomCost[goalSquares[k]] != NO_ROUTE) relax(goalNode(), base + roomCost[goalSquares[k]], from); }

// Each of a room's entrances, by roomCost (just searched there), except 'from' itself
static void relaxRoom(int cell, uint32_t base, int from)
{
    int square;
    for (int f = firstEntrance(cell); ofRoom(f, cell); f++) {
        uint16_t cost = f != from ? reachCost(entrances[f], square) : NO_ROUTE;
        if(cost != NO_ROUTE) relax(f, base + cost, from);
    }
}

// On from an entrance: across it, and on through its room to the room's others
static void expandRoute(int best)
{
    const Entrance& e = entrances[best];
    int crossing = cheapestCrossing(e);
    if(crossing) relax(e.across, (uint32_t)routeCost[best] + crossing, best);
    searchRoom(e.cell, -1, &e);
    relaxRoom(e.cell, routeCost[best], best);
    if(e.cell == goalRoom) relaxGoal(routeCost[best], best);
}

static void startRoute(Hunter& h, int goalCell, const bool goal[CELL_SIZE])
{
    routesPlanned++;
    h.routeExit = -2;
    h.routeCell = h.cell;
    h.routeGoalCell = goalRoom = goalCell;
    h.routeAt = millis();
    heapSize = numGoalSquares = 0;
    for (int e = 0; e <= goalNode(); e++) { routeCost[e] = NO_ROUTE; routeFrom[e] = -1; routeSlot[e] = -1; }
    for (int g = 0; g < CELL_SIZE; g++) if(goal[g]) goalSquares[numGoalSquares++] = g;
}

static int cellAfter(int node) { return node == goalNode() ? goalRoom : entrances[node].cell; }

// Its way out of this room: the first entrance along the route that leads out of this room
// (a route can leave a room and come back to it). -1 means the goal is in this room.
static int firstExit(const Hunter& h)
{
    int exit = -1, after = goalNode();
    for (int node = routeFrom[goalNode()]; node >= 0; after = node, node = routeFrom[node]) if(entrances[node].cell == h.cell && cellAfter(after) != h.cell) exit = node;
    return exit;
}

// Plans the whole route, and remembers the way out of this room it takes (routeExit). False
// if there's no way there right now (then routeExit stays -2).
static bool findRoute(Hunter& h, int goalCell, const bool goal[CELL_SIZE])
{
    int best;
    startRoute(h, goalCell, goal);
    searchRoom(h.cell, h.y * WIDTH + h.x);
    relaxRoom(h.cell, 0, -1);
    if(goalCell == h.cell) relaxGoal(0, -1);
    while ((best = popRoute()) >= 0 && best != goalNode()) expandRoute(best);
    if(best < 0) return false;
    h.routeExit = firstExit(h);
    return true;
}

// =====================================================================
// Following a route
// =====================================================================
// Standing on its route's way out: the square across it, in the next room
static bool crossingHere(const Hunter& h, int& stepCell, int& stepSquare)
{
    const Entrance& out = entrances[h.routeExit];
    int k = alongEntrance(out, h.y * WIDTH + h.x);
    if(k < 0 || !canCross(out, k)) return false;
    stepCell = entrances[out.across].cell;
    stepSquare = crossAt(out, k);
    return true;
}

// Where along its way out it can cross from most cheaply (by roomCost, just searched)
static int exitSquare(const Entrance& e)
{
    int square = -1;
    reachCost(e, square);
    return square;
}

static int nearestGoal(const bool goal[CELL_SIZE])
{
    int target = -1;
    for (int g = 0; g < CELL_SIZE; g++) if(goal[g] && roomCost[g] != NO_ROUTE && (target < 0 || roomCost[g] < roomCost[target])) target = g;
    return target;
}

// The first step from 'start' on the way to 'target' (by roomFrom, just searched)
static int firstStepTo(int start, int target)
{
    int square = target;
    while (roomFrom[square] != start) square = roomFrom[square];
    return square;
}

// The step toward its route's way out of this room (or toward the goal, if it's in this
// room), from a search of the room as it is right now. It crosses wherever along the way
// out it can.
static bool followRoute(const Hunter& h, const bool goal[CELL_SIZE], int& stepCell, int& stepSquare)
{
    int start = h.y * WIDTH + h.x;
    if(h.routeExit >= 0 && crossingHere(h, stepCell, stepSquare)) return true;
    searchRoom(h.cell, start);
    int target = h.routeExit >= 0 ? exitSquare(entrances[h.routeExit]) : nearestGoal(goal);
    if(target < 0 || target == start || roomCost[target] == NO_ROUTE) return false;
    stepCell = h.cell;
    stepSquare = firstStepTo(start, target);
    return true;
}

// A room on its route can only change if something's awake there
static bool othersAwake(const Hunter& h, int goalCell)
{
    for (int c = 0; c < numRooms; c++) if(roomAwake[c] && c != h.cell && c != goalCell) return true;
    return false;
}

// The whole route is planned again when it comes into a room, when its goal moves to
// another room, when the way out it was heading for is blocked, and every HUNTER_ROUTE_MS
// while some other room is awake (rooms nobody's in are asleep, and can't change)
static bool routeStale(const Hunter& h, int goalCell)
{
    return h.routeExit == -2 || h.routeCell != h.cell || h.routeGoalCell != goalCell || (othersAwake(h, goalCell) && since(h.routeAt) >= HUNTER_ROUTE_MS);
}

// Its next step (which may be across, into the next room). Each step only looks at its
// own room, as it is right now, toward its route's way out.
static bool planStep(Hunter& h, const Aim& aim, int& stepCell, int& stepSquare)
{
    if(!routeStale(h, aim.cell) && followRoute(h, aim.goal, stepCell, stepSquare)) return true;
    return findRoute(h, aim.cell, aim.goal) && followRoute(h, aim.goal, stepCell, stepSquare);
}

// =====================================================================
// Moving
// =====================================================================
// Pushed one square (by a moving wall or a shield). Off the edge of a room, it's pushed
// into the next room, if there is one and nothing's in the way there. False if there's no
// room to push it.
bool pushHunter(Hunter& h, int dx, int dy)
{
    int cell, x, y;
    if(!nextSquare(h.cell, h.x, h.y, dx, dy, cell, x, y) || !hunterCanEnter(cell, x, y)) return false;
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

// Steps onto a square (someone there: it waits a moment). Walking, its shot comes
// HUNTER_SHOT_MS later.
static bool hunterTryStep(Hunter& h, int cell, int square, unsigned long interval)
{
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

// The nearest player who can be hit, anywhere in the level (by distance across it)
static Player* hunterTarget(const Hunter& h)
{
    Player* best = nullptr;
    for (Player& p : players) if(canBeHit(p) && (!best || distanceTo(h, p) < distanceTo(h, *best))) best = &p;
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

// It wakes when someone comes into its room, and takes a moment to notice you
static void wakeIfSomeoneHere(Hunter& h)
{
    if(!anyoneIn(h.cell)) return;
    h.awake = true;
    h.nextStep = h.nextShot = millis() + HUNTER_STEP_MS;
}

void updateHunters()
{
    for (int k = 0; k < numHunters && !worldReset; k++) {
        if(hunters[k].alive && hunters[k].awake) updateHunter(hunters[k]);
        else if(hunters[k].alive) wakeIfSomeoneHere(hunters[k]);
    }
}

}  // namespace game
