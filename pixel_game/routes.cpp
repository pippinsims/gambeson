// 'b's routes: the level's entrances (where something can cross from one room into the next),
// searching a room for the cheapest ways across it, and planning a route through the entrances
// to where it's headed (A*), then following it one step at a time (see planStep). What a 'b'
// does along the way, and why it goes where it goes, is in hunter.cpp.
#include <utility>
#include "world.h"

namespace game {

const uint16_t NO_ROUTE = 0xFFFF;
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

// Where a square is in the whole level (rooms side by side), and how far apart two are
static int worldX(int cell, int square) { return level->rooms[cell].x * WIDTH + square % WIDTH; }
static int worldY(int cell, int square) { return level->rooms[cell].y * HEIGHT + square / WIDTH; }
int distanceAcross(int cellA, int a, int cellB, int b) { return abs(worldX(cellA, a) - worldX(cellB, b)) + abs(worldY(cellA, a) - worldY(cellB, b)); }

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
bool planStep(Hunter& h, const Aim& aim, int& stepCell, int& stepSquare)
{
    if(!routeStale(h, aim.cell) && followRoute(h, aim.goal, stepCell, stepSquare)) return true;
    return findRoute(h, aim.cell, aim.goal) && followRoute(h, aim.goal, stepCell, stepSquare);
}

}  // namespace game
