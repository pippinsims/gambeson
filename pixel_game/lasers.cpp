// Lasers (the boss fires them: see boss.cpp). A laser is a straight line across a room: along a
// row, a column, or a 1:1 diagonal. It starts on its square and runs on until a wall (or anything
// else solid that isn't alive: a door, a switch, a gate, a moving wall) or the edge. Solid squares
// where it starts are skipped, so one fired from a room's edge comes in through its outer wall.
// It warns first: dimly lit for LASER_BLINK_MS, then dark for as long, its 'warnings' times over.
// Straight after its last dark beat it burns, at full brightness, for LASER_BURN_MS: every
// LASER_TICK_MS, everything in it (players, their shields and ghosts, enemies, 'b's) is hurt.
// Then it's gone. (A 'z' or 'Z' is a "laser wall": it fires ordinary shots, see enemies.cpp.)
#include "world.h"

namespace game {

const int LASER_BURNS = LASER_BURN_MS / LASER_TICK_MS;   // how many times a laser hurts what's in it

// Players, enemies, and the boss don't stop a laser: they're what it burns
static bool stopsLaser(int cell, int x, int y)
{
    char t = tileAt(cell, x, y);
    return (isBlocking(t) && !isEnemy(t) && !isBossBody(t)) || moverAt(cell, x, y);
}

// How many squares it covers from (x, y) on (0 if it's stopped right there)
static int reach(int cell, int x, int y, int dx, int dy)
{
    int n = 0;
    while (inBounds(x + n * dx, y + n * dy) && !stopsLaser(cell, x + n * dx, y + n * dy)) n++;
    return n;
}

static Laser* freeLaser()
{
    for (Laser& l : lasers) if(!l.active) return &l;
    return nullptr;
}

// A laser from (x, y) that way. Nothing, if it would have no squares at all (or there's no room for another).
void fireLaser(int cell, int x, int y, int dx, int dy)
{
    if(dx == 0 && dy == 0) return;
    while (inBounds(x, y) && stopsLaser(cell, x, y)) { x += dx; y += dy; }
    int length = inBounds(x, y) ? reach(cell, x, y, dx, dy) : 0;
    Laser* l = freeLaser();
    if(!l || length == 0) return;
    *l = {true, cell, (int8_t)x, (int8_t)y, (int8_t)dx, (int8_t)dy, (uint8_t)length, (uint8_t)random(LASER_WARNINGS_MIN, LASER_WARNINGS_MAX + 1), 0, millis()};
}

bool lasersIn(int cell)
{
    for (const Laser& l : lasers) if(l.active && l.cell == cell) return true;
    return false;
}

// Clears the lasers in one room, or everywhere if cell is -1
void clearLasers(int cell) { for (Laser& l : lasers) if(cell < 0 || l.cell == cell) l.active = false; }

// How long its warning lasts: no wait after the last dark beat
static unsigned long warningMs(const Laser& l) { return l.warnings * 2 * LASER_BLINK_MS; }

int laserLight(const Laser& l)
{
    unsigned long t = since(l.start);
    if(t >= warningMs(l)) return LASER_BURNING;
    return t / LASER_BLINK_MS % 2 == 0 ? LASER_WARNING : LASER_DARK;
}

// A ghost there is gone, and anyone or anything alive is hurt (except a silver enemy). A shield
// held out into it takes the hit; one on its player's own square covers them (see hurtPlayer).
static void burnSquare(int cell, int x, int y, int dx, int dy)
{
    char t = tileAt(cell, x, y);
    Hunter* h = hunterAt(cell, x, y);
    Player* shield = shieldAt(cell, x, y);
    Player* p = playerAt(cell, x, y);
    for (Player& g : players) if(ghostOn(g, cell, x, y)) killGhost(g);
    if(h) hurtHunter(*h, LASER_DAMAGE, dx, dy, NOBODY);
    if(hasHealth(t) && !silverNow(cell, t)) damageTile(cell, x, y, LASER_DAMAGE, NOBODY);
    if(shield && shield != p) shieldHit(*shield);
    if(p) hurtPlayer(*p, LASER_DAMAGE, NOBODY, true);
}

// Every square of it, once
static void burn(Laser& l)
{
    if(l.burns++ == 0) playIn(l.cell, SND_LASER);
    for (int k = 0; k < l.length && !worldReset; k++) burnSquare(l.cell, l.x + k * l.dx, l.y + k * l.dy, l.dx, l.dy);
}

// Each burn whose time has come (a late frame catches up), and once it's burnt out, it's gone
static void updateLaser(Laser& l)
{
    if(since(l.start) < warningMs(l)) return;
    unsigned long burning = since(l.start) - warningMs(l);
    while (l.active && !worldReset && l.burns < LASER_BURNS && l.burns * LASER_TICK_MS <= burning) burn(l);
    if(burning >= LASER_BURN_MS) l.active = false;
}

void updateLasers() { for (Laser& l : lasers) if(l.active && !worldReset) updateLaser(l); }

}  // namespace game
