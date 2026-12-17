// Projectiles: they move one square per frame, straight, or along a slanted pixel line
// ('P' shots), and stop at edges, solid squares, moving walls, shields, and 'b'. And line of
// sight, which follows the same pixel lines.
#include "world.h"

namespace game {

Shot* fireShot(int cell, int x, int y, int dx, int dy, int kind, int fromTile, int byPlayer, bool fromHunter)
{
    for (Shot& s : shots) if(!s.active) {
        s = {true, kind, cell, x, y, dx, dy, fromTile, byPlayer, fromHunter, 0, 0, 0, 0, 0};
        return &s;
    }
    return nullptr;
}

// Clears the shots in one room, or everywhere if cell is -1
void clearShots(int cell) { for (Shot& s : shots) if(cell < 0 || s.cell == cell) s.active = false; }

// A player's leaving: their shots are nobody's now
void forgetShots(int byPlayer) { for (Shot& s : shots) if(s.byPlayer == byPlayer) s.byPlayer = -1; }

// =====================================================================
// Pixel lines
// =====================================================================
// Rounds a / b to the nearest whole number (b > 0), halves away from zero
static int roundDiv(int a, int b) { return a >= 0 ? (2 * a + b) / (2 * b) : -((-2 * a + b) / (2 * b)); }

static int gcdOf(int a, int b) { return b == 0 ? a : gcdOf(b, a % b); }

// The k-th pixel of the line from (x, y) going (lx, ly) (a whole-number step, like 2
// across and 1 down): each pixel moves one square along the longer axis, and the
// shorter axis follows the line, rounded to the nearest pixel
static void linePixel(int x, int y, int lx, int ly, int k, int& px, int& py)
{
    int major = abs(lx) > abs(ly) ? abs(lx) : abs(ly);
    px = x + roundDiv(k * lx, major);
    py = y + roundDiv(k * ly, major);
}

// The line starts where the shot is now
static void startLine(Shot& s, int lineX, int lineY)
{
    s.lineX = lineX;
    s.lineY = lineY;
    s.startX = s.x;
    s.startY = s.y;
    s.lineSteps = 0;
}

// Points a shot along the pixel line from where it is to (tx, ty)
static void aimAlongLine(Shot& s, int tx, int ty)
{
    int dx = tx - s.x, dy = ty - s.y, g = gcdOf(abs(dx), abs(dy));
    if(g > 0) startLine(s, dx / g, dy / g);
}

// A shot from (x, y) along the pixel line through (tx, ty), and past it
Shot* fireAlongLine(int cell, int x, int y, int tx, int ty, int kind, int fromTile, int byPlayer)
{
    Shot* s = fireShot(cell, x, y, 0, 0, kind, fromTile, byPlayer);
    if(s) aimAlongLine(*s, tx, ty);
    return s;
}

// A slanted shot sent back along its line, to whoever fired it (or just back, if nobody did)
void sendBack(Shot& s)
{
    if(s.fromTile >= 0) aimAlongLine(s, s.fromTile % WIDTH, s.fromTile / WIDTH);
    else startLine(s, -s.lineX, -s.lineY);
}

// Any shot sent off straight that way, like any other
void sendStraight(Shot& s, int dx, int dy)
{
    s.lineX = s.lineY = 0;
    s.dx = dx;
    s.dy = dy;
}

// Where a shot will be in k more steps (k = 0: where it is), if nothing stops it: along its
// pixel line if it's slanted, otherwise straight on (a LIGHTNING too, as if nobody steers it)
void shotAhead(const Shot& s, int k, int& x, int& y)
{
    if(s.lineX || s.lineY) linePixel(s.startX, s.startY, s.lineX, s.lineY, s.lineSteps + k, x, y);
    else {
        x = s.x + k * s.dx;
        y = s.y + k * s.dy;
    }
}

// Does a slanted shot's path, from where it is now, cross (x, y)?
bool onShotPath(const Shot& s, int x, int y)
{
    int px, py;
    for (int k = 1; k <= 2 * WIDTH; k++) {
        shotAhead(s, k, px, py);
        if(px == x && py == y) return true;
        if(!inBounds(px, py)) return false;
    }
    return false;
}

// Line of sight from (x, y) to (tx, ty), at any angle: nothing solid on the pixels between
// them (the same pixels a shot would fly through). Walls, doors, enemies, moving walls, and
// 'b' all block it. Fire doesn't: everyone sees, and shoots, through fire. Shields don't
// either: a shield held out toward a shooter gets shot at, to break it, and stops the shot.
// Nobody ever fires without it (they'd just be shooting at a wall).
bool inSight(int cell, int x, int y, int tx, int ty)
{
    int dx = tx - x, dy = ty - y, g = gcdOf(abs(dx), abs(dy)), steps = abs(dx) > abs(dy) ? abs(dx) : abs(dy), px, py;
    if(g == 0) return false;
    for (int k = 1; k < steps; k++) {
        linePixel(x, y, dx / g, dy / g, k, px, py);
        if(isBlocking(tileAt(cell, px, py)) || moverAt(cell, px, py) || hunterAt(cell, px, py)) return false;
    }
    return true;
}

// =====================================================================
// Flying, and hitting things
// =====================================================================
// A slanted shot heads for the next pixel along its line
static void headForNextPixel(Shot& s)
{
    int nx, ny;
    linePixel(s.startX, s.startY, s.lineX, s.lineY, ++s.lineSteps, nx, ny);
    s.dx = nx - s.x;
    s.dy = ny - s.y;
}

static void advance(Shot& s)
{
    if(s.lineX || s.lineY) headForNextPixel(s);
    s.x += s.dx;
    s.y += s.dy;
}

// Any shot kills a ghost there, or hurts a player there. True if it hit someone.
static bool shotHits(Shot& s, Player& p)
{
    if(ghostOn(p, s.cell, s.x, s.y)) {
        s.active = false;
        killGhost(p);
        return true;
    }
    if(p.x != s.x || p.y != s.y) return false;
    s.active = false;
    hurtPlayer(p, PLAYER_DAMAGE, s.byPlayer);
    return true;
}

// Except whoever fired it
static void shotHitsPeople(Shot& s) { for (Player& p : players) if(inRoom(p, s.cell) && p.id != s.byPlayer && shotHits(s, p)) return; }

// A silver enemy's own shot, reflected back, destroys it (the boss, as an 'h': it hurts him)
static void killSilver(Shot& s, int i)
{
    if(bossOn(s.cell, i)) {
        hurtBoss(SHOT_DAMAGE, s.byPlayer);
        return;
    }
    removeEnemy(s.cell, i, s.byPlayer);
    playIn(s.cell, SND_SILVER_DIE);
}

// Players' shots damage enemies and 'o' (an H with its shield up: only reflected ones), turn
// switches on, and strike the boss's own body
static void shotHitsTile(Shot& s, char t)
{
    int i = s.y * WIDTH + s.x;
    s.active = false;
    if(s.kind == SHOT_ENEMY) return;
    if((hasHealth(t) || t == T_SHOT_DOOR) && (s.kind == SHOT_REFLECTED || !silverNow(s.cell, t))) damageTile(s.cell, s.x, s.y, SHOT_DAMAGE, s.byPlayer);
    else if(isSwitch(t)) switchOn(s.cell, i);
    else if(t == T_SILVER && s.kind == SHOT_REFLECTED && s.fromTile == i) killSilver(s, i);
    else if(isBossBody(t)) bossStruck(s.byPlayer);
}

// A shield stops any shot (one from a 'b' breaks it)
static void shotHitsShield(Shot& s, Player& shield)
{
    s.active = false;
    shieldHit(shield, s.fromHunter ? SHIELD_BREAK_HITS : 1);
}

// A shot a 'b' couldn't dodge, bounced back: it's b's now
static void bounceOff(Shot& s)
{
    s.kind = SHOT_ENEMY;
    s.dx = -s.dx;
    s.dy = -s.dy;
    s.byPlayer = s.fromTile = -1;
    s.fromHunter = true;
    playIn(s.cell, SND_REFLECT);
}

// A 'b' stops a shot too. Players' shots hurt it, unless it bounces one back (1 time in
// HUNTER_REFLECT_CHANCE).
static void shotHitsHunter(Shot& s, Hunter& h)
{
    if(s.kind != SHOT_ENEMY && random(HUNTER_REFLECT_CHANCE) == 0) {
        bounceOff(s);
        return;
    }
    s.active = false;
    if(s.kind != SHOT_ENEMY) hurtHunter(h, SHOT_DAMAGE, s.dx, s.dy, s.byPlayer);
}

static void hitWhatsThere(Shot& s)
{
    char t = tileAt(s.cell, s.x, s.y);
    Player* shield = shieldAt(s.cell, s.x, s.y);
    Hunter* hunter = hunterAt(s.cell, s.x, s.y);
    if(shield) shotHitsShield(s, *shield);
    else if(hunter) shotHitsHunter(s, *hunter);
    else if(isBlocking(t) || moverAt(s.cell, s.x, s.y)) shotHitsTile(s, t);
    else shotHitsPeople(s);
}

static void moveShot(Shot& s)
{
    advance(s);
    if(inBounds(s.x, s.y)) hitWhatsThere(s);
    else s.active = false;
}

void moveShots()
{
    for (Shot& s : shots) {
        if(s.active) moveShot(s);
        if(worldReset) return;
    }
}

// After someone moves, see if they walked into a shot
void checkShots(int cell)
{
    for (Shot& s : shots) {
        if(s.active && s.cell == cell) shotHitsPeople(s);
        if(worldReset) return;
    }
}

}  // namespace game
