// What each player sees: the colors of everything (from TILE_LOOKS in level.h), the
// textures that animate every frame (fire, emerald, 'p', lightning), each player's view of
// their room (by night, in a nightcloaked level), and every other screen, the scoreboard included.
#include "world.h"
#include "font.h"

namespace game {

// =====================================================================
// Textures (updated every frame)
// =====================================================================
// Fire's brightness levels. (The browser's page tells fire apart by these same 40 levels:
// see learnGlowing in web_page.h.)
const int FLICKER_LEVELS = 40;

// A glint: a diagonal line that crosses from its corner (see fromCorner) to the opposite
// one, one diagonal every GLINT_STEP_MS, then waits a while before crossing again
struct Glint { int corner, along; unsigned long next; };   // along: diagonals from its corner (-1 = waiting)

static int flicker[CELL_SIZE];                // per-square fire brightness, 0 to FLICKER_LEVELS
static int ghostFlicker = 20;
static int lightningIdx = 0;
static bool emeraldDark[CELL_SIZE];           // which of the two emerald shades each square shows...
static unsigned long nextFlip[CELL_SIZE];     // ...and when it swaps to the other
static Glint emeraldGlint = {2, -1, 0};       // across every emerald square, from the bottom-right
static Glint pinkGlints[4] = {{0, -1, 0}, {1, -1, 0}, {2, -1, 0}, {3, -1, 0}};   // across 'p', one from each corner,
                                                                                 // each on its own, so several can cross at once

void setupTextures()
{
    for (int i = 0; i < CELL_SIZE; i++) flicker[i] = random(10, 31);
    emeraldGlint.next = millis() + GLINT_EVERY_MS;
    for (Glint& g : pinkGlints) g.next = millis() + random(PINK_GLINT_MIN_MS, PINK_GLINT_MAX_MS + 1);
}

// Fire-style flicker: wander by up to 10 each tick, staying inside 1 to FLICKER_LEVELS - 1.
// (constrain() is a macro, so the random() is kept out of it: it would roll more than once.)
static int flickerStep(int level)
{
    level += random(-10, 11);
    level = constrain(level, 0, FLICKER_LEVELS);
    if(level == 0) level = 10;
    if(level == FLICKER_LEVELS) level = FLICKER_LEVELS - 10;
    return level;
}

// Each emerald square swaps between its two shades every EMERALD_MIN_MS to EMERALD_MAX_MS
static void flipEmerald(int i)
{
    emeraldDark[i] = !emeraldDark[i];
    nextFlip[i] = millis() + random(EMERALD_MIN_MS, EMERALD_MAX_MS + 1);
}

// Lightning: on bluish white (0), a 60% chance to stay, 40% to flash another color. While
// flashing it always changes: 60% to one of the other two flashes, 40% back to bluish white.
static int nextLightning(int now)
{
    if(now == 0) return random(100) >= 60 ? 1 + random(3) : 0;
    return random(100) < 60 ? 1 + (now + random(2)) % 3 : 0;
}

// Moves a glint on one diagonal, when it's time. Once it's all the way across, it
// waits restMin to restMax ms before it starts again from its corner.
static void stepGlint(Glint& g, unsigned long restMin, unsigned long restMax)
{
    if(!due(g.next)) return;
    bool across = ++g.along > (WIDTH - 1) + (HEIGHT - 1);
    if(across) g.along = -1;
    g.next = millis() + (!across ? GLINT_STEP_MS : restMax > restMin ? random(restMin, restMax + 1) : restMin);
}

// The emerald glint every GLINT_EVERY_MS, and each of 'p's every PINK_GLINT_MIN_MS to PINK_GLINT_MAX_MS
void updateTextures()
{
    for (int i = 0; i < CELL_SIZE; i++) flicker[i] = flickerStep(flicker[i]);
    ghostFlicker = flickerStep(ghostFlicker);
    for (int i = 0; i < CELL_SIZE; i++) if(due(nextFlip[i])) flipEmerald(i);
    lightningIdx = nextLightning(lightningIdx);
    stepGlint(emeraldGlint, GLINT_EVERY_MS, GLINT_EVERY_MS);
    for (Glint& g : pinkGlints) stepGlint(g, PINK_GLINT_MIN_MS, PINK_GLINT_MAX_MS);
}

// =====================================================================
// Colors
// =====================================================================
// A color with each channel scaled by num / den
static uint32_t scaled(uint32_t c, int num, int den) { return RGB((c >> 16 & 0xFF) * num / den, (c >> 8 & 0xFF) * num / den, (c & 0xFF) * num / den); }

// A base color at one of the flicker levels
static uint32_t dim(const uint8_t rgb[3], int level) { return scaled(RGB(rgb[0], rgb[1], rgb[2]), level, FLICKER_LEVELS); }

// How many steps (diagonally) a square is from a corner: 0 top-left, 1 top-right,
// 2 bottom-right, 3 bottom-left
static int fromCorner(int corner, int x, int y)
{
    int fromLeft = x, fromTop = y, fromRight = WIDTH - 1 - x, fromBottom = HEIGHT - 1 - y;
    switch (corner) {
        case 0:  return fromLeft + fromTop;
        case 1:  return fromRight + fromTop;
        case 2:  return fromRight + fromBottom;
        default: return fromLeft + fromBottom;
    }
}

// Is this square on the glint's diagonal right now?
static bool onGlint(const Glint& g, int x, int y) { return g.along >= 0 && fromCorner(g.corner, x, y) == g.along; }

static uint32_t fireColor(int x, int y) { return dim(FIRE_RGB, flicker[y * WIDTH + x]); }
static uint32_t lightningColor() { return LIGHTNING_COLORS[lightningIdx]; }

// In the level's own wall colors
static uint32_t emeraldColor(int x, int y)
{
    const WallShades& walls = WALL_COLORS[level->walls];
    if(onGlint(emeraldGlint, x, y)) return walls.glint;
    return emeraldDark[y * WIDTH + x] ? walls.dark : walls.base;
}

// 'p': purple fire, with any corner's glint that's crossing this square
static uint32_t pinkColor(int x, int y)
{
    for (const Glint& g : pinkGlints) if(onGlint(g, x, y)) return COLOR_PINK_GLINT;
    return dim(PINK_RGB, flicker[y * WIDTH + x]);
}

uint32_t lookColor(const TileLook& look, int x, int y)
{
    switch (look.look) {
        case LOOK_SOLID:      return look.color;
        case LOOK_BLINK:      return (millis() / BLINK_MS) % 2 ? look.color : 0;
        case LOOK_FAST_BLINK: return (millis() / SWORD_BLINK_MS) % 2 ? look.color : 0;
        case LOOK_FIRE:       return fireColor(x, y);
        case LOOK_EMERALD:    return emeraldColor(x, y);
        case LOOK_PINK:       return pinkColor(x, y);
    }
    return 0;
}

// The color of a map character right now, from TILE_LOOKS in level.h (anything not there is off)
static uint32_t tileColor(char t, int x, int y)
{
    for (const TileLook& look : TILE_LOOKS) if(look.c == t) return lookColor(look, x, y);
    return 0;
}

// Does this pile hold, for this viewer, any '9' (kind T_POWERUP) or '8' (T_SWORD)?
static bool pileHolds(const Pile& pile, const Player& viewer, char kind)
{
    for (int item = 0; item < WORLD_PICKUPS && pile.owner == viewer.id; item++) if(pile.items.has(item) && PICKUPS.at[item].kind == kind) return true;
    return false;
}

// The colors of what's in it for this viewer: keys, '9's, '8's. Returns how many.
static int pileColors(const Pile& pile, const Player& viewer, uint32_t colors[3])
{
    int n = 0;
    if(pile.keys > 0) colors[n++] = COLOR_KEY;
    if(pileHolds(pile, viewer, T_POWERUP)) colors[n++] = COLOR_POWERUP;
    if(pileHolds(pile, viewer, T_SWORD)) colors[n++] = COLOR_WHITE;
    return n;
}

// A pile blinks each of its colors in turn, with a dark beat between: just a normal blink
// if it only holds one kind of thing
static uint32_t pileColor(const Pile& pile, const Player& viewer)
{
    uint32_t colors[3];
    int n = pileColors(pile, viewer, colors);
    if(n == 0) return 0;
    unsigned long beat = millis() / BLINK_MS % (2 * n);
    return beat % 2 == 0 ? colors[beat / 2] : 0;
}

// =====================================================================
// Night (see COLOR_NIGHT in pixel_config.h)
// =====================================================================
static int brightest(uint32_t c) { return most(most(c >> 16 & 0xFF, c >> 8 & 0xFF), c & 0xFF); }

// In a nightcloaked level: a shade of night, as bright as the color was, or by fire, of firelight,
// with the fire's glow added
static uint32_t cloaked(int cell, int x, int y, uint32_t c)
{
    if(!level->nightcloaked) return c;
    if(tileAt(cell, x, y) != T_FIRE && !nextTo(cell, y * WIDTH + x, T_FIRE)) return scaled(COLOR_NIGHT, brightest(c), 255);
    return scaled(COLOR_FIRELIGHT, constrain(brightest(c) + NIGHT_FIRE_GLOW, 0, 255), 255);
}

// =====================================================================
// A player's view of their room
// =====================================================================
// The view being drawn: whose, into where, and their room
struct View { const Player& viewer; uint32_t* out; int cell; };

static void clearScreen(uint32_t out[CELL_SIZE]) { for (int i = 0; i < CELL_SIZE; i++) out[i] = 0; }

// What gives its own light (fire, and enemies' shots and lasers) is never cloaked by night. While
// you're a ghost, everything is darker.
static void put(const View& v, int x, int y, uint32_t c, bool ownLight = false)
{
    if(!ownLight) c = cloaked(v.cell, x, y, c);
    v.out[y * WIDTH + x] = v.viewer.ghost ? scaled(c, 3, 5) : c;
}

// What a player sees on a square: the tile, or on empty floor, a '9' or '8' they haven't taken
static char seenAt(const Player& viewer, int cell, int x, int y)
{
    int i = y * WIDTH + x, item = itemAt(cell, i);
    return tiles[cell][i] == T_EMPTY && item >= 0 && !viewer.upgrades.taken.has(item) ? PICKUPS.at[item].kind : tiles[cell][i];
}

// A pile there for you, the boss, an H's silver shield, or the tile
static uint32_t squareColor(const View& v, int x, int y)
{
    char t = seenAt(v.viewer, v.cell, x, y);
    const Pile* pile = t == T_EMPTY ? pileSeen(v.viewer, v.cell, y * WIDTH + x) : nullptr;
    if(pile) return pileColor(*pile, v.viewer);
    if(bossOn(v.cell, y * WIDTH + x)) return lookColor(*bossLook(), x, y);
    return t == T_GUARD && guardShielded(v.cell) ? COLOR_SILVER : tileColor(t, x, y);
}

// A melee swing (a sword's, or a 'b's sweep) flashes white, over empty floor only
static void flash(const View& v, int x, int y)
{
    if(seenAt(v.viewer, v.cell, x, y) == T_EMPTY && !moverAt(v.cell, x, y) && !shieldAt(v.cell, x, y) && !pileSeen(v.viewer, v.cell, y * WIDTH + x) && !hunterAt(v.cell, x, y))
        put(v, x, y, COLOR_WHITE);
}

static void drawSquares(const View& v) { for (int y = 0; y < HEIGHT; y++) for (int x = 0; x < WIDTH; x++) put(v, x, y, squareColor(v, x, y), tileAt(v.cell, x, y) == T_FIRE); }

static void drawMovers(const View& v) { for (int i = 0; i < numMovers; i++) if(movers[i].cell == v.cell) put(v, movers[i].x, movers[i].y, emeraldColor(movers[i].x, movers[i].y)); }

static void drawSwords(const View& v)
{
    int x, y;
    for (const Player& p : players) if(inRoom(p, v.cell) && swordSquare(p, x, y)) flash(v, x, y);
}

// 'b' (the boss's own look, if it's him), and its sweep
static void drawHunter(const View& v, const Hunter& h)
{
    int step, x, y;
    put(v, h.x, h.y, bossHunter(h) ? lookColor(*bossLook(), h.x, h.y) : COLOR_HUNTER);
    if(h.sweep.flashing(step) && sweepSquare(h, step, x, y)) flash(v, x, y);
}

static uint32_t shotColor(const Shot& s) { return s.kind == SHOT_ENEMY ? COLOR_ENEMY_SHOT : s.kind == SHOT_LIGHTNING ? lightningColor() : COLOR_PLAYER_SHOT; }

// LIGHTNING is drawn last, over a BLAST flying with it
static void drawShots(const View& v, bool lightning) { for (const Shot& s : shots) if(s.active && s.cell == v.cell && (s.kind == SHOT_LIGHTNING) == lightning) put(v, s.x, s.y, shotColor(s), s.kind == SHOT_ENEMY); }

// Dim while it warns (blinking), full while it burns
static void drawLaser(const View& v, const Laser& l)
{
    int light = laserLight(l);
    uint32_t c = light == LASER_BURNING ? COLOR_LASER : scaled(COLOR_LASER, 1, LASER_WARNING_DIM);
    for (int k = 0; k < l.length && light != LASER_DARK; k++) put(v, l.x + k * l.dx, l.y + k * l.dy, c, true);
}

// A shield fades with each hit, so you can see it wearing down
static uint32_t shieldColor(const Player& p) { return scaled(p.upgrades.lightning ? lightningColor() : COLOR_SHIELD, SHIELD_BREAK_HITS - p.shieldHits, SHIELD_BREAK_HITS); }

static void drawPlayer(const View& v, const Player& p)
{
    put(v, p.x, p.y, PLAYER_COLORS[p.id]);
    if(shieldAt(v.cell, p.shieldX, p.shieldY) == &p) put(v, p.shieldX, p.shieldY, shieldColor(p));
}

// Ghosts are animated blue fire. Only someone in ghost mode sees them (all of them), and
// their own isn't darkened.
static void drawGhost(const View& v, const Player& p)
{
    uint32_t c = dim(GHOST_RGB, ghostFlicker);
    if(&p == &v.viewer) v.out[p.ghostY * WIDTH + p.ghostX] = c;
    else put(v, p.ghostX, p.ghostY, c);
}

// A column of a letter, 5 rows tall, in the middle of the screen (bit 0: the top row)
static void drawColumn(uint32_t out[CELL_SIZE], int x, uint8_t bits, uint32_t color) { for (int row = 0; row < 5; row++) if(bits & (1 << row)) out[(row + 2) * WIDTH + x] = color; }

// One character in the middle of the screen
static void drawGlyph(uint32_t out[CELL_SIZE], char c, uint32_t color)
{
    const Glyph* g = findGlyph(c);
    if(!g) return;
    int left = (WIDTH - glyphWidth(*g)) / 2;
    for (int col = 0; col < glyphWidth(*g); col++) drawColumn(out, left + col, glyphColumn(*g, col), color);
}

// Just hit: a black screen, with your health flashing
static void drawHurt(const Player& viewer, uint32_t out[CELL_SIZE])
{
    clearScreen(out);
    if((since(viewer.hurtAt) / HURT_FLASH_MS) % 2 == 0) drawGlyph(out, '0' + viewer.hp, COLOR_WHITE);
}

// Each player only sees the '9's and '8's they haven't picked up yet
void drawRoom(const Player& viewer, uint32_t out[CELL_SIZE])
{
    View v = {viewer, out, viewer.cell};
    if(since(viewer.hurtAt) < HURT_MS) {
        drawHurt(viewer, out);
        return;
    }
    drawSquares(v);
    drawMovers(v);
    for (const Laser& l : lasers) if(l.active && l.cell == v.cell) drawLaser(v, l);
    drawSwords(v);
    for (int k = 0; k < numHunters; k++) if(hunters[k].alive && hunters[k].cell == v.cell) drawHunter(v, hunters[k]);
    drawShots(v, false);
    drawShots(v, true);
    for (const Player& p : players) if(inRoom(p, v.cell)) drawPlayer(v, p);
    for (const Player& p : players) if(viewer.ghost && inRoom(p, v.cell) && p.ghost) drawGhost(v, p);
}

// =====================================================================
// The scoreboard: one row per score (see score()), highest at the top, with tied players
// side by side. Each player is a dot in their color. Rows, and the dots in a row, have a
// gap between them when they fit (up to 5), and close up when there are more.
//   the death screen (when others are playing): everyone. You're placed by your score
//     just before you died.
//   gateBoard: only the players going through the gate (see Gates in game.cpp), inside the frame
// =====================================================================
static_assert(MAX_PLAYERS <= WIDTH - 2 && MAX_PLAYERS <= HEIGHT - 2, "The scoreboard has a dot for each player, inside "
              "the gate screen's frame: no more players than fit across and down it");

// Who's on the scoreboard, and with what score
struct Board { bool shown[MAX_PLAYERS]; int score[MAX_PLAYERS]; };

static Board boardFor(const Player& viewer, bool gateBoard)
{
    Board b;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        const Player& p = players[i];
        b.shown[i] = p.inUse && (!gateBoard || (p.voting && p.going));
        b.score[i] = &p == &viewer && !gateBoard ? p.lastScore : score(p);
    }
    return b;
}

// The highest score among players not placed yet, into best. False if everyone's placed.
static bool highestLeft(const Board& b, const bool placed[MAX_PLAYERS], int& best)
{
    bool any = false;
    for (int i = 0; i < MAX_PLAYERS; i++) if(b.shown[i] && !placed[i] && (!any || b.score[i] > best)) { best = b.score[i]; any = true; }
    return any;
}

// Every score someone has, highest first. Returns how many.
static int rowsOf(const Board& b, int rowScores[MAX_PLAYERS])
{
    bool placed[MAX_PLAYERS] = {};
    int rows = 0, best;
    while (highestLeft(b, placed, best)) {
        for (int i = 0; i < MAX_PLAYERS; i++) placed[i] = placed[i] || (b.shown[i] && b.score[i] == best);
        rowScores[rows++] = best;
    }
    return rows;
}

static bool onRow(const Board& b, int i, int s) { return b.shown[i] && b.score[i] == s; }

static void drawScoreRow(uint32_t out[CELL_SIZE], const Board& b, int s, int y, int inset)
{
    int count = 0, x = inset;
    for (int i = 0; i < MAX_PLAYERS; i++) count += onRow(b, i, s);
    int step = 2 * count - 1 <= WIDTH - 2 * inset ? 2 : 1;
    for (int i = 0; i < MAX_PLAYERS; i++) if(onRow(b, i, s)) { out[y * WIDTH + x] = PLAYER_COLORS[i]; x += step; }
}

static void drawScores(const Player& viewer, uint32_t out[CELL_SIZE], bool gateBoard)
{
    int inset = gateBoard ? 1 : 0, rowScores[MAX_PLAYERS];
    Board b = boardFor(viewer, gateBoard);
    int rows = rowsOf(b, rowScores), step = 2 * rows - 1 <= HEIGHT - 2 * inset ? 2 : 1;
    for (int row = 0; row < rows; row++) drawScoreRow(out, b, rowScores[row], inset + row * step, inset);
}

// =====================================================================
// Every other screen
// =====================================================================

// A frame in the gate's color, around who's going
static void drawGateScreen(const Player& viewer, uint32_t out[CELL_SIZE])
{
    for (int i = 0; i < CELL_SIZE; i++) if(onBorder(i % WIDTH, i / WIDTH)) out[i] = COLOR_GATE;
    drawScores(viewer, out, true);
}

static void drawPicture(const char* const* picture, uint32_t out[CELL_SIZE]) { for (int i = 0; i < CELL_SIZE; i++) if(picture[i / WIDTH][i % WIDTH] == '#') out[i] = COLOR_WHITE; }

// Scrolling text, followed by a screen-wide gap so it scrolls fully off before repeating
static void drawScrolling(const Screen& s, uint32_t out[CELL_SIZE], uint32_t color)
{
    for (int x = 0; x < WIDTH; x++) {
        int col = (s.scroll + x) % (s.width + WIDTH) - WIDTH;
        if(col >= 0) drawColumn(out, x, s.cols[col], color);
    }
}

// Any screen that isn't the game. Text is drawn in the viewer's own color.
void drawScreen(const Player* viewer, const Screen& s, uint32_t out[CELL_SIZE])
{
    uint32_t color = PLAYER_COLORS[viewer ? viewer->id : 0];
    clearScreen(out);
    if(s.mode == SCR_GATE && viewer) drawGateScreen(*viewer, out);
    else if(s.mode == SCR_DEAD && viewer && playersInGame() > 1) drawScores(*viewer, out, false);
    else if(s.mode == SCR_HEALTH) drawGlyph(out, '0' + s.shownHp, color);
    else if(s.mode == SCR_PICTURE) drawPicture(s.picture, out);
    else drawScrolling(s, out, color);
}

}  // namespace game
