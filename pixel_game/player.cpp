// Players: their power-ups, moving, picking things up, getting hurt and dying, the shield,
// the ghost (C), and the sword (A).
#include "world.h"

namespace game {

// Shown when you pick up a sword upgrade ('#' = white)
const char* const SWORD_ICON[HEIGHT] = {
    ".........",
    "......##.",
    ".....###.",
    "...####..",
    "....##...",
    "...#.#...",
    "..#......",
    ".#.......",
    ".........",
};

static bool placePlayer(Player& p, int cell, int x, int y);

// =====================================================================
// Power-ups: what each kind of '9' does (see PowerUp in level.h). Which '9' gives which one
// is set in Gambeson Level Maker, and stored in each level's POWER_UPS list in level.h. A new
// kind there needs one case in grant().
// =====================================================================
// Gives you a power-up, and returns what it's called on screen
static const char* grant(Player& p, PowerUp power)
{
    switch (power) {
        case POWER_BLAST:      p.upgrades.blast = true;     return "BLAST";
        case POWER_LUNGE:      p.upgrades.lunge = true;     return "LUNGE";
        case POWER_AEGIS:      p.upgrades.aegis = true;     return "AEGIS";
        case POWER_LIGHTNING:  p.upgrades.lightning = true; return "LIGHTNING";
        case POWER_RUN:        p.upgrades.run = true;       return "RUN";
        case POWER_C:          p.upgrades.ghost = true;     return "C";
        case POWER_IMMACULACY: if(p.maxHp < MAX_HP) p.maxHp++; return "IMMACULACY";
    }
    return "";
}

// announce: show its name (and pause you). IMMACULACY's name is followed by your health
// counting up to full.
const char* givePowerUp(Player& p, PowerUp power, bool announce)
{
    const char* name = grant(p, power);
    if(announce) showText(p, name, power == POWER_IMMACULACY);
    return name;
}

static const char* gainSword(Player& p, bool announce)
{
    p.upgrades.swords++;
    if(announce) showPicture(p, SWORD_ICON);
    return nullptr;
}

// Gives you a '9' or an '8', by its number in the world (see PICKUPS in level.h): a sword
// upgrade, or a '9' and its power-up. announce: show what it was (and pause you). Returns
// the power-up's name, or null (an '8', or a '9' with no power-up chosen).
static const char* gainItem(Player& p, int item, bool announce)
{
    p.upgrades.taken.set(item);
    p.upgrades.holding.set(item);
    const Pickup& what = PICKUPS.at[item];
    if(what.kind == T_SWORD) return gainSword(p, announce);
    p.upgrades.nines++;
    return what.power >= 0 ? givePowerUp(p, (PowerUp)what.power, announce) : nullptr;
}

// =====================================================================
// Piles: picking one up
// =====================================================================
// What came out of a pile: its power-ups' names, and whether there was IMMACULACY or an '8'
struct Haul { char names[128]; bool immaculacy, sword; };

static void addToHaul(Haul& haul, int item, const char* name)
{
    haul.sword = haul.sword || PICKUPS.at[item].kind == T_SWORD;
    haul.immaculacy = haul.immaculacy || PICKUPS.at[item].power == POWER_IMMACULACY;
    if(!name) return;
    if(haul.names[0]) strncat(haul.names, " ", sizeof(haul.names) - strlen(haul.names) - 1);
    strncat(haul.names, name, sizeof(haul.names) - strlen(haul.names) - 1);
}

static void takeItems(Player& p, Pile& pile, Haul& haul)
{
    for (int item = 0; item < WORLD_PICKUPS; item++) if(pile.items.has(item)) addToHaul(haul, item, gainItem(p, item, false));
    pile.items = ItemSet();
}

static void takeKeys(Player& p, Pile& pile)
{
    p.keys += pile.keys;
    pile.keys = 0;
}

// The power-ups' names scroll by (or, with only '8's, the sword picture shows)
static void announceHaul(Player& p, const Haul& haul)
{
    play(p, SND_PICKUP);
    if(haul.names[0]) showText(p, haul.names, haul.immaculacy);
    else if(haul.sword) showPicture(p, SWORD_ICON);
}

// Picking up a pile gives you its keys (keysToo: not for your ghost), and if it's yours,
// your '9's and '8's. Someone else's stay there, for them.
static void takePile(Player& p, Pile& pile, bool keysToo, bool announce = true)
{
    Haul haul = {};
    if(keysToo) takeKeys(p, pile);
    if(pile.owner == p.id) takeItems(p, pile, haul);
    pile.active = pile.keys > 0 || pile.items.any();
    if(announce) announceHaul(p, haul);
}

// =====================================================================
// Moving, and what's where you step
// =====================================================================
// Everything but the '9's and '8's you've used up: they stay used up for you
static Upgrades keepTaken(const Upgrades& up)
{
    Upgrades fresh = {};
    fresh.taken = up.taken;
    return fresh;
}

// Clears everything a player had, and takes them out of the world. The '9's and '8's
// they'd used up are in their pile now (or the world resets).
void resetPlayer(Player& p)
{
    p.spawned = false;
    p.faceX = 1;
    p.faceY = 0;
    p.hp = p.maxHp = START_HP;
    p.keys = 0;
    p.upgrades = keepTaken(p.upgrades);
    p.shielded = p.shieldHold = p.ghost = p.swing.active = false;
    p.hurtAt = millis() - HURT_MS;
    stopRunning(p);
}

// Button 'i' opens every 'I' door in the room, and so on
static void pressButton(int cell, char& t)
{
    char door = t - 'i' + 'I';
    for (int i = 0; i < CELL_SIZE; i++) if(tiles[cell][i] == door) tiles[cell][i] = T_EMPTY;
    t = T_EMPTY;
    playIn(cell, SND_DOOR);
}

static void pickUpKey(Player& p, char& t)
{
    p.keys++;
    t = T_EMPTY;
    play(p, SND_PICKUP);
}

static void pickUpItem(Player& p, int item)
{
    play(p, SND_PICKUP);
    gainItem(p, item, true);
}

// A pile there for you, or a '9' or '8' you haven't taken (it's gone for you alone)
static void pickUpHere(Player& p)
{
    int i = p.y * WIDTH + p.x, item = itemAt(p.cell, i);
    Pile* pile = pileSeen(p, p.cell, i);
    if(pile) takePile(p, *pile, true);
    else if(item >= 0 && !p.upgrades.taken.has(item)) pickUpItem(p, item);
}

// Handles whatever is on the square you're standing on
static void stepOn(Player& p)
{
    char& t = tileAt(p.cell, p.x, p.y);
    if(t == T_FIRE) {
        killPlayer(p);
        return;
    }
    if(isButton(t)) pressButton(p.cell, t);
    else if(t == T_KEY) pickUpKey(p, t);
    pickUpHere(p);
}

// You're on a new square: what's there, and any shot you walked into
static void arrive(Player& p)
{
    stepOn(p);
    if(inWorld(p)) checkShots(p.cell);
}

// Walking into a key door uses a key, and you go through
static void openKeyDoor(Player& p, int cell, int x, int y)
{
    char& t = tileAt(cell, x, y);
    if(t != T_KEY_DOOR || p.keys <= 0) return;
    p.keys--;
    t = T_EMPTY;
    playIn(cell, SND_DOOR);
}

// Nobody leaves a locked room, by any way at all (see lockedIn)
static bool mayGoTo(const Player& p, int cell) { return cell == p.cell || !lockedIn(p.cell); }

// One square that way. Walking into a gate asks everyone whether to go through it (see
// enterGate: while anyone's locked in, it's a wall).
static void walk(Player& p, int dir)
{
    int cell, x, y;
    face(p, dir);
    if(!nextSquare(p.cell, p.x, p.y, DIRS[dir][0], DIRS[dir][1], cell, x, y) || !mayGoTo(p, cell)) return;
    if(isGate(tileAt(cell, x, y))) {
        enterGate(p, cell, x, y);
        return;
    }
    openKeyDoor(p, cell, x, y);
    if(walkable(cell, x, y)) placePlayer(p, cell, x, y);
}

static void moveGhost(Player& p, int dir);

// Moves you (or your ghost) one square
void step(Player& p, int dir)
{
    if(p.ghost) moveGhost(p, dir);
    else walk(p, dir);
}

// A ghost can't follow you out of its room. RUN: a longer wait before you run on (keep
// holding to run on, or let go in the meantime to stop).
static void leaveRoom(Player& p)
{
    if(p.ghost) removeGhost(p);
    p.in.nextRunStep = millis() + RUN_ROOM_HOLD_MS;
}

// Where you were, for knockback
static void rememberSquare(Player& p)
{
    p.hasPrev = true;
    p.prevCell = p.cell;
    p.prevX = p.x;
    p.prevY = p.y;
}

// Puts a player on a square, possibly in another room, and handles what's there. Moving
// (or being pushed, or knocked back) takes your shield down. Every way a player goes from
// square to square comes here, so this is where a locked room keeps them in. False if it did.
static bool placePlayer(Player& p, int cell, int x, int y)
{
    bool newRoom = cell != p.cell;
    if(!mayGoTo(p, cell)) return false;
    if(newRoom) leaveRoom(p);
    p.shielded = false;
    rememberSquare(p);
    putAt(p, cell, x, y);
    if(newRoom) play(p, SND_EDGE);
    else play(p, SND_MOVE);
    arrive(p);
    return true;
}

// Moves a player one square that way (into the next room off the edge of theirs), by
// a moving wall or a shield. False if there's nowhere for them to stand there.
bool pushPlayer(Player& p, int dx, int dy)
{
    int cell, x, y;
    return nextSquare(p.cell, p.x, p.y, dx, dy, cell, x, y) && walkable(cell, x, y) && placePlayer(p, cell, x, y);
}

// =====================================================================
// Getting hurt, dying, and the scoreboard
// =====================================================================
// by gets the kill, unless it was you
static void killedBy(Player& p, int by)
{
    if(by != p.id) creditKill(by);
    killPlayer(p);
}

// Loses health, unless your shield is on your own square (then it takes the hit). by: the
// player who did it (they get the kill), or NOBODY. evenIfFlashing: even right after another
// hit. Fire and moving walls call killPlayer() instead.
void hurtPlayer(Player& p, int damage, int by, bool evenIfFlashing)
{
    if(!canBeHit(p) || (!evenIfFlashing && since(p.hurtAt) < HURT_MS)) return;
    if(shieldAt(p.cell, p.x, p.y) == &p) {
        shieldHit(p);
        return;
    }
    p.hurtAt = millis();
    p.hp -= damage;
    if(p.hp > 0) play(p, SND_HURT);
    else killedBy(p, by);
}

// Finishing off an enemy or a player counts toward your score (see score())
void creditKill(int by) { if(by >= 0 && by < MAX_PLAYERS && players[by].inUse) players[by].kills++; }

// You go to the death screen to respawn. If others play on, you leave a pile where you died
// (you're out of the world first, so your square is free for it): your keys, for anyone, and
// your '9's and '8's, for you to pick up again. If not, the level starts over (see restartLevel).
void killPlayer(Player& p)
{
    p.lastScore = score(p);
    p.deaths++;
    p.spawned = false;
    if(anyoneInWorld()) dropBelongings(p, true);
    resetPlayer(p);
    play(p, SND_DIE);
    showTitle(p, true);
    resetIfEmpty();
}

// The scoreboard's number: the '9's and '8's you're holding, plus every kill and minus
// every death since you joined (see the SCORE_ settings in pixel_config.h)
int score(const Player& p) { return SCORE_PER_NINE * p.upgrades.nines + SCORE_PER_EIGHT * p.upgrades.swords + SCORE_PER_KILL * p.kills + SCORE_PER_DEATH * p.deaths; }

// =====================================================================
// Shield (B): a block that starts on your own square. Raised, it covers you from every
// side. Pressing a direction while holding B points it at the square that way (pushing
// whoever's there, see pointShield). If that square is blocked, the shield stays raised
// but hidden, and shows up again as soon as you point it somewhere open: you never have
// to raise it again.
// =====================================================================

// A fresh shield: nothing left over from an earlier swing
void raiseShield(Player& p)
{
    p.shielded = p.shieldShown = true;
    p.shieldWaiting = false;
    p.shieldX = p.x;
    p.shieldY = p.y;
    p.shieldHits = 0;
    p.shieldUpAt = millis();
    play(p, SND_SHIELD);
}

// A shield pushing whatever's on (x, y) one square that way:
//   SHOVE_NOTHING  bare floor: nothing to push
//   SHOVE_PUSHED   it moved
//   SHOVE_PINNED   it had nowhere to go, so it was hurt: SHIELD_DAMAGE to an enemy or a
//                  'b', PLAYER_DAMAGE to a player
//   SHOVE_BLOCKED  something that can't be pushed or hurt: a wall, a silver enemy, or a
//                  player paused on a text screen
// by: whose shield it is (a pin that kills is their kill).
// (A player whose shield is on them isn't shoved at all: shields stop shields, see pointShield.)
enum Shove { SHOVE_NOTHING, SHOVE_PUSHED, SHOVE_PINNED, SHOVE_BLOCKED };

static Shove shoveHunter(Hunter& h, int dx, int dy, int by)
{
    if(pushHunter(h, dx, dy)) return SHOVE_PUSHED;
    hurtHunter(h, SHIELD_DAMAGE, dx, dy, by);
    return SHOVE_PINNED;
}

static Shove shovePlayer(Player& p, int dx, int dy, int by)
{
    if(!canBeHit(p)) return SHOVE_BLOCKED;
    if(pushPlayer(p, dx, dy)) return SHOVE_PUSHED;
    hurtPlayer(p, PLAYER_DAMAGE, by);
    return SHOVE_PINNED;
}

static Shove shoveTile(int cell, int x, int y, int dx, int dy, int by)
{
    char t = tileAt(cell, x, y);
    if(!isEnemy(t)) return t == T_EMPTY ? SHOVE_NOTHING : SHOVE_BLOCKED;
    if(silverNow(cell, t)) return SHOVE_BLOCKED;
    if(pushEnemy(cell, x, y, dx, dy)) return SHOVE_PUSHED;
    damageTile(cell, x, y, SHIELD_DAMAGE, by);
    return SHOVE_PINNED;
}

static Shove shove(int cell, int x, int y, int dx, int dy, int by)
{
    Hunter* h = hunterAt(cell, x, y);
    Player* other = playerAt(cell, x, y);
    if(h) return shoveHunter(*h, dx, dy, by);
    if(other) return shovePlayer(*other, dx, dy, by);
    return shoveTile(cell, x, y, dx, dy, by);
}

// Pointed at someone (an enemy, a 'b', or another player), the shield pushes them one
// square straight away from you, then takes their place. If they can't be pushed
// (something behind them), they're hurt instead, and the shield stays hidden. Either way,
// that costs the shield a hit, like being attacked. Anything else in the way just hides it.
void pointShield(Player& p)
{
    int x = p.x + p.faceX, y = p.y + p.faceY;
    p.shieldShown = false;
    if(!inBounds(x, y) || moverAt(p.cell, x, y) || shieldAt(p.cell, x, y)) return;
    Shove result = shove(p.cell, x, y, p.faceX, p.faceY, p.id);
    if(result == SHOVE_NOTHING || result == SHOVE_PUSHED) {
        p.shieldShown = true;
        p.shieldX = x;
        p.shieldY = y;
    }
    if(result == SHOVE_PUSHED || result == SHOVE_PINNED) shieldHit(p);
}

// Knocked back to the square you were on before this one. Not if you teleported here, if
// someone or something is on that square now, or if it's out of a locked room.
static void knockBack(Player& p) { if(p.hasPrev && walkable(p.prevCell, p.prevX, p.prevY)) placePlayer(p, p.prevCell, p.prevX, p.prevY); }

// Something hit your shield. After SHIELD_BREAK_HITS hits it breaks (let go of B to raise
// a new one), and you're knocked back. Anything from a 'b' (its shots and its sweep) counts
// as all of them at once.
void shieldHit(Player& p, int hits)
{
    play(p, SND_BLOCK);
    p.shieldHits += hits;
    if(p.shieldHits < SHIELD_BREAK_HITS) return;
    p.shielded = p.shieldHold = false;
    play(p, SND_HURT);
    knockBack(p);
}

// =====================================================================
// Ghost (C power)
// =====================================================================

void startGhost(Player& p)
{
    p.ghost = true;
    p.ghostX = p.x;
    p.ghostY = p.y;
    p.ghostMoves = 0;
    play(p, SND_GHOST);
}

// The ghost's gone (caught, ended, or left behind in another room). The shield your
// body kept up while it was out goes down, unless you're holding B, and the ghost's
// running stops with it (unless you have RUN yourself).
void removeGhost(Player& p)
{
    p.ghost = false;
    if(!p.shieldHold) p.shielded = false;
    if(!p.upgrades.run) stopRunning(p);
}

void killGhost(Player& p)
{
    removeGhost(p);
    play(p, SND_DMG);
}

// A 'p' under your ghost is destroyed as you arrive (all its health: your kill). Your shield
// stays with your body's old square (held, B brings it back up on you). Teleported, there's
// no knockback from here.
static void teleportToGhost(Player& p)
{
    if(tileAt(p.cell, p.ghostX, p.ghostY) == T_PINK) damageTile(p.cell, p.ghostX, p.ghostY, tileHp[p.cell][p.ghostY * WIDTH + p.ghostX], p.id);
    p.shielded = false;
    putAt(p, p.cell, p.ghostX, p.ghostY);
    p.hasPrev = false;
    play(p, SND_TELEPORT);
    arrive(p);
}

// Teleporting only works if nobody else is standing where the ghost is
void endGhost(Player& p, bool teleport)
{
    if(!p.ghost) return;
    removeGhost(p);
    Player* there = playerAt(p.cell, p.ghostX, p.ghostY);
    if(teleport && (!there || there == &p)) teleportToGhost(p);
}

// The ghost is blocked like you are, except that it passes through 'p' unharmed. It can't
// leave its room.
static bool ghostCanEnter(const Player& p, int x, int y)
{
    if(!inBounds(x, y) || moverAt(p.cell, x, y)) return false;
    char t = tileAt(p.cell, x, y);
    Player* there = playerAt(p.cell, x, y);
    return !(isBlocking(t) && t != T_PINK) && (!there || there == &p);
}

// The one thing a ghost picks up is your own '9's and '8's from your piles (even under a
// 'p' that got you)
static void ghostArrives(Player& p)
{
    Pile* pile = pileAt(p.cell, p.ghostY * WIDTH + p.ghostX);
    if(pile && pile->owner == p.id) takePile(p, *pile, false);
    if(p.ghost) checkShots(p.cell);
}

// It turns you, too: jump to it, and you swing the way it last went
static void moveGhost(Player& p, int dir)
{
    int x = p.ghostX + DIRS[dir][0], y = p.ghostY + DIRS[dir][1];
    face(p, dir);
    if(p.ghostMoves >= MAX_GHOST_MOVES || !ghostCanEnter(p, x, y)) return;
    p.ghostX = x;
    p.ghostY = y;
    p.ghostMoves++;
    play(p, SND_MOVE);
    if(tileAt(p.cell, x, y) == T_FIRE) killGhost(p);
    else ghostArrives(p);
}

// =====================================================================
// Melee (A). How much the swing covers depends on the '8's you've collected:
//   none: just the square in front of you
//   one:  your right, front, and left: a half turn counterclockwise
//   two:  the same half turn, with the two front corners too
// =====================================================================
// The squares of a swing with no '8's, one, and two or more: steps around the ring of
// squares (RING is clockwise from up) from your front. +2 is your right, -2 your left,
// +1 and -1 the front corners. A swing with n '8's lands on 2n + 1 squares.
const int SWING_STEPS[3][5] = { {0}, {2, 0, -2}, {2, 1, 0, -1, -2} };

// Which square of RING is that way
static int ringIndex(int dx, int dy)
{
    for (int r = 0; r < 8; r++) if(RING[r][0] == dx && RING[r][1] == dy) return r;
    return 0;
}

void startSwing(Player& p)
{
    int swords = p.upgrades.swords < 2 ? p.upgrades.swords : 2;
    play(p, SND_A);
    p.swingFront = ringIndex(p.faceX, p.faceY);
    p.swing = {true, millis(), 2 * swords + 1, 0};
    alertGuards(p.cell);
}

// Where step number 'step' of the swing lands. Returns false if it's off the screen.
bool swingSquare(const Player& p, int step, int& x, int& y)
{
    int r = (p.swingFront + SWING_STEPS[p.swing.length / 2][step] + 8) % 8;
    x = p.x + RING[r][0];
    y = p.y + RING[r][1];
    return inBounds(x, y);
}

// Where the sword is right now, if it's out
bool swordSquare(const Player& p, int& x, int& y)
{
    int step;
    return p.swing.flashing(step) && swingSquare(p, step, x, y);
}

bool swordOn(const Player& p, int x, int y)
{
    int sx, sy;
    return swordSquare(p, sx, sy) && sx == x && sy == y;
}

// A slanted shot you're in the way of (or hit from a corner) goes back along its line, to
// whoever fired it. Any other shot goes straight away from you, or from a corner, straight
// back the way it came.
static void reflect(Player& p, Shot& s)
{
    int dx = sign(s.x - p.x), dy = sign(s.y - p.y);
    bool corner = dx != 0 && dy != 0;
    s.kind = SHOT_REFLECTED;
    s.byPlayer = p.id;
    play(p, SND_REFLECT);
    if((s.lineX || s.lineY) && (onShotPath(s, p.x, p.y) || corner)) sendBack(s);
    else sendStraight(s, corner ? -s.dx : dx, corner ? -s.dy : dy);
}

static void breakSecret(int cell, char& t)
{
    t = T_EMPTY;
    playIn(cell, SND_SECRET);
}

// The swing hurts enemies (a silver one, not at all) and other players, breaks secret
// walls, turns switches on, and strikes the boss's own body
static void swingLands(Player& p, int x, int y)
{
    char& t = tileAt(p.cell, x, y);
    Hunter* hunter = hunterAt(p.cell, x, y);
    if(hunter) hurtHunter(*hunter, MELEE_DAMAGE, sign(x - p.x), sign(y - p.y), p.id);
    else if(hasHealth(t) && !silverNow(p.cell, t)) damageTile(p.cell, x, y, MELEE_DAMAGE, p.id);
    else if(t == T_SECRET) breakSecret(p.cell, t);
    else if(isSwitch(t)) switchOn(p.cell, y * WIDTH + x);
    else if(isBossBody(t)) bossStruck(p.id);
    Player* other = playerAt(p.cell, x, y);
    if(other && other != &p) hurtPlayer(*other, PLAYER_DAMAGE, p.id);
}

// Enemy shots there are reflected. Then someone else's shield there takes the hit, or the
// swing lands.
static void swingHits(Player& p, int x, int y)
{
    for (Shot& s : shots) if(s.active && s.kind == SHOT_ENEMY && s.cell == p.cell && s.x == x && s.y == y) reflect(p, s);
    Player* shield = shieldAt(p.cell, x, y);
    if(shield && shield != &p) shieldHit(*shield);
    else swingLands(p, x, y);
}

// Each square of the swing lands when the white pixel reaches it
static bool swingLandsOn(Player& p, int k)
{
    int x, y;
    if(swingSquare(p, k, x, y)) swingHits(p, x, y);
    return !worldReset && canBeHit(p);
}

void updateSwing(Player& p) { landSquares(p.swing, [&](int k) { return swingLandsOn(p, k); }); }

}  // namespace game
