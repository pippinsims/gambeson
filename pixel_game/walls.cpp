// Walls that move or open.
//   Moving walls: 'x' and 'y' bounce off solid squares, other moving walls, and edges;
//   'X' and 'Y' pass through everything and only bounce off edges. Anything in the way
//   gets pushed, or dies if it has nowhere to go.
//   Switch doors: a 'q' you hit or shoot is on for SWITCH_ON_MS (its timer, in actTimer,
//   is when it was hit: hitting it again starts it over). While every 'q' in a room is on,
//   its 'Q's are open. They close again as soon as one goes off, killing anyone in them
//   (see crushIn). Only a moving wall holds one open, until it's moved on.
#include "world.h"

namespace game {

// =====================================================================
// Moving walls
// =====================================================================
// 'x' and 'X' start off right, 'y' and 'Y' up
void addMover(int cell, int i, char t)
{
    bool horizontal = t == T_MOVER_X || t == T_PHASER_X, phases = t == T_PHASER_X || t == T_PHASER_Y;
    int x = i % WIDTH, y = i / WIDTH, dx = horizontal ? 1 : 0, dy = horizontal ? 0 : -1;
    movers[numMovers++] = {cell, x, y, dx, dy, phases, x, y, dx, dy};
}

bool moverAt(int cell, int x, int y)
{
    for (int i = 0; i < numMovers; i++) if(movers[i].cell == cell && movers[i].x == x && movers[i].y == y) return true;
    return false;
}

// What turns a moving wall back, whoever else is there: the edge, a shield (shields stop
// every moving wall), and for 'x' and 'y', anything solid that isn't an enemy
static bool wallStops(int cell, int x, int y, bool phases)
{
    return !inBounds(x, y) || shieldAt(cell, x, y) || (!phases && isBlocking(tileAt(cell, x, y)) && !isEnemy(tileAt(cell, x, y)));
}

// A moving wall (or a copy of one, see predictMovers) goes on to (x, y), or turns back
template <typename Wall> static void moveOrTurn(Wall& m, bool turns, int x, int y)
{
    if(turns) {
        m.dx = -m.dx;
        m.dy = -m.dy;
    } else {
        m.x = x;
        m.y = y;
    }
}

// Moves an enemy one square that way (never out of its room), if there's bare floor
// there. False if not.
bool pushEnemy(int cell, int x, int y, int dx, int dy)
{
    if(!bareFloor(cell, x + dx, y + dy)) return false;
    moveEnemy(cell, y * WIDTH + x, (y + dy) * WIDTH + (x + dx));
    return true;
}

// A moving wall reaching an enemy pushes it, or crushes it if it can't ('p' is never
// pushed: the wall just destroys it). False if the wall should turn back instead: silver
// enemies can't be crushed.
static bool wallHitsEnemy(int cell, int x, int y, int dx, int dy)
{
    char t = tileAt(cell, x, y);
    if(t != T_PINK && pushEnemy(cell, x, y, dx, dy)) return true;
    if(silverNow(cell, t)) return false;
    removeEnemy(cell, y * WIDTH + x);
    return true;
}

// Does the wall turn back from what's on (x, y)? (An enemy there is pushed or crushed
// first, if it can be.)
static bool wallTurnsAt(Mover& m, int x, int y)
{
    if(wallStops(m.cell, x, y, m.phases) || (!m.phases && moverAt(m.cell, x, y))) return true;
    return isEnemy(tileAt(m.cell, x, y)) && !wallHitsEnemy(m.cell, x, y, m.dx, m.dy);
}

static void crushHunter(Hunter& h)
{
    playIn(h.cell, SND_DMG);
    killHunter(h, NOBODY);
}

// Clears (x, y) for the wall: a 'b' or a player there is pushed, or crushed with nowhere to
// go, and a ghost there is gone. False if a player paused on a text screen is there: they
// stay put, and the wall turns back.
static bool wallClears(Mover& m, int x, int y)
{
    Hunter* hunter = hunterAt(m.cell, x, y);
    if(hunter && !pushHunter(*hunter, m.dx, m.dy)) crushHunter(*hunter);
    for (Player& p : players) if(ghostOn(p, m.cell, x, y)) killGhost(p);
    Player* p = playerAt(m.cell, x, y);
    if(p && !canBeHit(*p)) return false;
    if(p && !pushPlayer(*p, m.dx, m.dy)) killPlayer(*p);
    return true;
}

static void stepMover(Mover& m)
{
    int x = m.x + m.dx, y = m.y + m.dy;
    bool turns = wallTurnsAt(m, x, y) || !wallClears(m, x, y);
    if(!worldReset) moveOrTurn(m, turns, x, y);
}

void updateMovers(int cell) { for (int i = 0; i < numMovers && !worldReset; i++) if(movers[i].cell == cell) stepMover(movers[i]); }

// Its room is going to sleep: its moving walls go back to where they started
static void backToStart(Mover& m)
{
    m.x = m.startX;
    m.y = m.startY;
    m.dx = m.startDx;
    m.dy = m.startDy;
}

void resetMovers(int cell) { for (int i = 0; i < numMovers; i++) if(movers[i].cell == cell) backToStart(movers[i]); }

// How many moving-wall steps happen in the next 'ms'
int moverTicksWithin(unsigned long ms)
{
    long past = (long)(millis() + ms - nextMoverStep);
    return past < 0 ? 0 : 1 + past / MOVER_STEP_MS;
}

// =====================================================================
// Predicting moving walls (for 'b', see hunter.cpp)
// =====================================================================
// A copy of a room's moving wall, to move ahead. At most a room's worth of them.
struct Ahead { int x, y, dx, dy; bool phases; };
const int MOST_WALLS = LARGEST.movers < CELL_SIZE ? (LARGEST.movers > 0 ? LARGEST.movers : 1) : CELL_SIZE;

static int copyWalls(int cell, Ahead walls[MOST_WALLS])
{
    int n = 0;
    for (int i = 0; i < numMovers; i++) if(movers[i].cell == cell && n < MOST_WALLS) walls[n++] = {movers[i].x, movers[i].y, movers[i].dx, movers[i].dy, movers[i].phases};
    return n;
}

static bool otherWallAt(const Ahead walls[], int n, int k, int x, int y)
{
    for (int j = 0; j < n; j++) if(j != k && walls[j].x == x && walls[j].y == y) return true;
    return false;
}

// One step of copy k, by the same rules as stepMover: it turns back at a silver enemy (it
// can't crush one) and at another wall, but pushes nothing. The first step a wall reaches a
// square is noted in danger.
static void stepAhead(int cell, Ahead walls[], int n, int k, int tick, uint8_t danger[CELL_SIZE])
{
    Ahead& w = walls[k];
    int x = w.x + w.dx, y = w.y + w.dy;
    bool turns = wallStops(cell, x, y, w.phases) || (!w.phases && (silverNow(cell, tileAt(cell, x, y)) || otherWallAt(walls, n, k, x, y)));
    moveOrTurn(w, turns, x, y);
    if(!turns && !danger[y * WIDTH + x]) danger[y * WIDTH + x] = tick;
}

// Where a room's moving walls will be over their next HUNTER_LOOKAHEAD steps: danger[i] =
// the first of those steps (1, 2, ...) that a wall is on square i, or 0 if none is
void predictMovers(int cell, uint8_t danger[CELL_SIZE])
{
    Ahead walls[MOST_WALLS];
    int n = copyWalls(cell, walls);
    memset(danger, 0, CELL_SIZE);
    for (int tick = 1; tick <= HUNTER_LOOKAHEAD; tick++) for (int k = 0; k < n; k++) stepAhead(cell, walls, n, k, tick, danger);
}

// =====================================================================
// Switch doors ('q' and 'Q')
// =====================================================================
// A 'Q' closing on a square: anyone in it dies (a 'b' too), a ghost there is gone, and a
// shield held out into it pulls back
static void crushIn(int cell, int x, int y)
{
    Hunter* h = hunterAt(cell, x, y);
    if(h) crushHunter(*h);
    for (Player& p : players) if(ghostOn(p, cell, x, y)) killGhost(p);
    for (Player& p : players) if(inRoom(p, cell) && p.shielded && p.shieldX == x && p.shieldY == y) p.shieldShown = false;
    Player* p = playerAt(cell, x, y);
    if(p) killPlayer(*p);
}

// Switches that have been on long enough go off (all of them, if the room's going to
// sleep). True if every 'q' in the room is on now (and there's at least one).
static bool allSwitchesOn(int cell, bool emptied)
{
    int off = 0, on = 0;
    for (int i = 0; i < CELL_SIZE; i++) {
        char& t = tiles[cell][i];
        if(t == T_SWITCH_ON && (emptied || since(actTimer(cell, i)) >= SWITCH_ON_MS)) t = T_SWITCH;
        off += t == T_SWITCH;
        on += t == T_SWITCH_ON;
    }
    return on > 0 && off == 0;
}

static void openSwitchDoors(int cell)
{
    bool opened = false;
    for (char& t : tiles[cell]) if(t == T_SWITCH_DOOR) { t = T_SWITCH_OPEN; opened = true; }
    if(opened) playIn(cell, SND_DOOR);
}

// A moving wall in one holds it open. Closing on the last player starts the level over:
// then it stops there.
static void closeSwitchDoors(int cell)
{
    for (int i = 0; i < CELL_SIZE && !worldReset; i++) {
        if(tiles[cell][i] != T_SWITCH_OPEN || moverAt(cell, i % WIDTH, i / WIDTH)) continue;
        tiles[cell][i] = T_SWITCH_DOOR;
        crushIn(cell, i % WIDTH, i / WIDTH);
    }
}

// emptied: the room is going to sleep, so its switches all go off
void updateSwitches(int cell, bool emptied)
{
    if(allSwitchesOn(cell, emptied)) openSwitchDoors(cell);
    else closeSwitchDoors(cell);
}

// The doors open the moment the last one's hit
void switchOn(int cell, int i)
{
    tiles[cell][i] = T_SWITCH_ON;
    actTimer(cell, i) = millis();
    playIn(cell, SND_SWITCH);
    updateSwitches(cell, false);
}

}  // namespace game
