// The game: game.h's functions, each frame, and the world everything happens in: the level
// being played, its rooms waking and sleeping, where players spawn, the gates between levels,
// and the piles players leave. Everything else is done by the parts listed in world.h.
#include "game.h"
#include "world.h"

namespace game {

// The piles players leave (see Pile in world.h), in every level together. Past MAX_PILES, the
// oldest makes way. (Gambeson Level Maker reads MAX_PILES here for its memory meter.)
const int MAX_PILES = 32;
static Pile piles[MAX_PILES];
static uint32_t pilesMade;                    // how many piles there have been

// When each square last acted: an enemy shot or stepped, or a 'q' was hit. Only awake rooms
// act, so there's one set of timers per player and per 'b', lent to whichever rooms are awake.
static unsigned long lastAct[MAX_AWAKE][CELL_SIZE];

// Spawning: where players join and come back after dying (see spawnPlayer). When a level is
// loaded by a gate, it's that gate, until someone finds the room with the 'u' (home); then
// it's the 'u'. A 'U' is where they spawn from the start, and gates lead to it too.
static int spawnCell, spawnX, spawnY;
static int homeCell = -1, homeX, homeY;       // the 'u' nobody has found yet (-1 = none)
static Spot arrivedAt;                        // the gate everyone came into this level by (NO_SPOT: the game started here)
static int visit;                             // counts every time a level is entered
static Screen idleScreen;                     // what the device shows when nobody has joined
static unsigned long nextFrame;

static void resetWorld();
static void updateRooms();
static void forgetPiles(const Player& p);
static void countVotes();
static void endVote();
static void travel();

static bool joined(int id) { return id >= 0 && id < MAX_PLAYERS && players[id].inUse; }

// The first player slot that's in use (inUse), or free (!inUse). -1 if there's none.
static int firstSlot(bool inUse)
{
    for (int id = 0; id < MAX_PLAYERS; id++) if(players[id].inUse == inUse) return id;
    return -1;
}

static void updateSounds() { for (Player& p : players) if(p.inUse) updateSound(p.sound); }

// What runs even while everyone decides about a gate: the textures, the idle screen, and each player
static void updateEveryone()
{
    updateTextures();
    updateScreen(nullptr, idleScreen);
    for (Player& p : players) if(p.inUse) updatePlayer(p);
}

static void updateRoom(int c, bool moversDue)
{
    if(moversDue) updateMovers(c);
    if(!worldReset) updateEnemies(c);
}

// Each awake room's moving walls (when it's their time) and enemies
static void updateAwakeRooms()
{
    bool moversDue = due(nextMoverStep);
    if(moversDue) nextMoverStep = millis() + MOVER_STEP_MS;
    for (int c = 0; c < numRooms && !worldReset; c++) if(roomAwake[c]) updateRoom(c, moversDue);
}

// Everything that waits while everyone decides about a gate, in order. Once everyone's died,
// the rest wait for the next frame.
static void updateWorld()
{
    static void (*const parts[])() = {updateRooms, updateAwakeRooms, updateHunters, moveShots, updateLasers, updateBoss};
    for (auto part : parts) if(!worldReset) part();
}

static void newPlayer(Player& p, int id)
{
    p = Player();
    p.inUse = true;
    p.id = id;
    resetPlayer(p);
    p.entered = kitOf(p);
    showTitle(p, false);
}

}  // namespace game

// =====================================================================
// MARK: The Sketch
// Talking to the sketch (see game.h)
// =====================================================================
using namespace game;

void gameSetup()
{
    setupTextures();
    setText(idleScreen, TITLE, false);
    resetWorld();
}

// A frame, when it's time for one. Travel through a gate happens here, between frames, so
// nothing is half done. True when there's a new frame to show.
bool gameUpdate()
{
    updateSounds();
    if(!due(nextFrame)) return false;
    nextFrame = millis() + FRAME_MS;
    worldReset = false;
    if(vote.travel) travel();
    updateEveryone();
    if(!vote.open) updateWorld();
    return true;
}

// A player joining partway through a level enters it with nothing
int addPlayer()
{
    int id = firstSlot(false);
    if(id >= 0) newPlayer(players[id], id);
    return id;
}

// Someone leaving: their '9's and '8's go with them, but their keys stay, for everyone else.
// Their shots are nobody's now (the next player to get their id shouldn't inherit them), and
// without them, everyone left might be going through a gate, or nobody.
void removePlayer(int id)
{
    if(!joined(id)) return;
    Player& p = players[id];
    bool wasInWorld = inWorld(p);
    p.inUse = false;
    forgetPiles(p);
    if(wasInWorld) dropBelongings(p, false);
    forgetShots(id);
    if(vote.open) countVotes();
    resetIfEmpty();
}

void playerButton(int id, int button, bool down) { if(joined(id) && button >= 0 && button < NUM_BUTTONS) buttonEvent(players[id], button, down); }

int firstPlayer() { return firstSlot(true); }

void viewPixels(int id, uint32_t pixels[CELL_SIZE])
{
    if(!joined(id)) drawScreen(nullptr, idleScreen, pixels);
    else if(players[id].screen.mode != SCR_PLAY) drawScreen(&players[id], players[id].screen, pixels);
    else drawRoom(players[id], pixels);
}

int viewSound(int id) { return joined(id) ? players[id].sound.output : 0; }

namespace game {

// =====================================================================
// MARK: Squares
// =====================================================================
Player* playerAt(int cell, int x, int y) { return findPlayer([&](const Player& p) { return inRoom(p, cell) && p.x == x && p.y == y; }); }

int itemAt(int cell, int i) { return pickupId[cell][i] ? firstPickup + pickupId[cell][i] - 1 : -1; }

bool walkable(int cell, int x, int y) { return !isBlocking(tileAt(cell, x, y)) && !moverAt(cell, x, y) && !playerAt(cell, x, y) && !shieldAt(cell, x, y) && !hunterAt(cell, x, y); }

// A t on any square next to square i (up, down, left, or right)
bool nextTo(int cell, int i, char t)
{
    int next;
    for (int d = 0; d < 4; d++) if(beside(i, d, next) && tiles[cell][next] == t) return true;
    return false;
}

// Floor with nothing on it: no tile, pile, moving wall, player, shield, or 'b'. Enemies
// only ever step (or get pushed) onto bare floor.
bool bareFloor(int cell, int x, int y) { return inBounds(x, y) && tileAt(cell, x, y) == T_EMPTY && !pileAt(cell, y * WIDTH + x) && walkable(cell, x, y); }

// Squares a player could ever walk across: nothing solid, and not fire (people, moving
// walls and the like move, so they don't count)
static bool canWalkThrough(char t) { return !isBlocking(t) && t != T_FIRE; }

// Bare floor with no '9' or '8' on it either
bool freeSquare(int cell, int i) { return bareFloor(cell, i % WIDTH, i / WIDTH) && !pickupId[cell][i]; }

static void queueNeighbours(int i, int queue[], int& tail, bool seen[])
{
    for (int d = 0; d < 4; d++) {
        int next;
        if(!beside(i, d, next) || seen[next]) continue;
        seen[next] = true;
        queue[tail++] = next;
    }
}

// The free square nearest 'start' by walking (outward one step at a time, never through a
// wall or fire, though 'start' itself can be solid, like a gate), or -1 if none can be walked to
static int nearestWalkedTo(int cell, int start)
{
    int queue[CELL_SIZE], head = 0, tail = 0;
    bool seen[CELL_SIZE] = {};
    queue[tail++] = start;
    seen[start] = true;
    while (head < tail) {
        int i = queue[head++];
        if(freeSquare(cell, i)) return i;
        if(i == start || canWalkThrough(tiles[cell][i])) queueNeighbours(i, queue, tail, seen);
    }
    return -1;
}

static int nearestInLine(int cell, int x, int y)
{
    for (int dist = 0; dist < WIDTH + HEIGHT; dist++)
        for (int i = 0; i < CELL_SIZE; i++) if(abs(i % WIDTH - x) + abs(i / WIDTH - y) == dist && freeSquare(cell, i)) return i;
    return -1;
}

// The free square nearest (x, y): where players join, and where piles land. Nearest by
// walking, so it's always somewhere you can get to from (x, y). If no free square can be
// walked to, the nearest in a straight line; -1 if the room has none at all.
int nearestFreeSquare(int cell, int x, int y)
{
    int walked = nearestWalkedTo(cell, y * WIDTH + x);
    return walked >= 0 ? walked : nearestInLine(cell, x, y);
}

// The square one step from (x, y) that way: in the next room if that's off the edge.
// False if there's no room there. Everything that moves square by square uses this.
bool nextSquare(int cell, int x, int y, int dx, int dy, int& toCell, int& toX, int& toY)
{
    toCell = cell;
    toX = x + dx;
    toY = y + dy;
    if(inBounds(toX, toY)) return true;
    toCell = findRoom(*level, level->rooms[cell].x + dx, level->rooms[cell].y + dy);
    toX = (toX + WIDTH) % WIDTH;
    toY = (toY + HEIGHT) % HEIGHT;
    return toCell >= 0;
}

// While your sword passes over your shield's square, the shield pulls back out of its way
Player* shieldAt(int cell, int x, int y) { return findPlayer([&](const Player& p) { return inRoom(p, cell) && p.shielded && p.shieldShown && p.shieldX == x && p.shieldY == y && !swordOn(p, x, y); }); }

// A sleeping room's enemies never act, so a placeholder stands in for their timers
unsigned long& actTimer(int cell, int i)
{
    static unsigned long asleep;
    return roomSlot[cell] >= 0 ? lastAct[roomSlot[cell]][i] : asleep;
}

// =====================================================================
// MARK: Levels
// =====================================================================

// Starts, moving walls, '9's and '8's, 'b's, and the boss aren't squares: they're kept apart
// from the tiles (or found in the map), and the floor under them is just floor
static bool keptApart(char t) { return isStart(t) || isMover(t) || isPickup(t) || t == T_HUNTER || t == T_BOSS; }

// '9's and '8's are numbered in the same order as PICKUPS in level.h
static void loadSquare(int c, int i, char t, int& pickups)
{
    pickupId[c][i] = isPickup(t) ? ++pickups : 0;
    if(isMover(t)) addMover(c, i, t);
    if(t == T_HUNTER) addHunter(c, i);
    if(keptApart(t)) t = T_EMPTY;
    tiles[c][i] = t;
    tileHp[c][i] = hasHealth(t) ? ENEMY_HP : t == T_SHOT_DOOR ? SHOT_DOOR_HP : 0;
}

static void loadRoom(int c, int& pickups)
{
    roomAwake[c] = false;
    roomSlot[c] = -1;
    for (int i = 0; i < CELL_SIZE; i++) loadSquare(c, i, level->rooms[c].map[i], pickups);
}

// Copies a level from storage into RAM, as it was built: whatever level was there is gone
// (its doors close again, its enemies come back). Who's taken which '9's and '8's isn't
// part of a level, so those stay taken.
static void loadLevel(int number)
{
    level = &LEVELS[number];
    levelNumber = number;
    numRooms = level->numRooms;
    firstPickup = FIRST_PICKUP.at[number];
    numMovers = numHunters = 0;
    int pickups = 0;
    for (int c = 0; c < numRooms; c++) loadRoom(c, pickups);
    resetGuards();
    loadEntrances();
    clearShots(-1);
    clearLasers(-1);
    readyBoss();
}

// Where this character first is in the level's map, as it was built. False (and nothing
// changed) if it isn't there.
bool findTile(char t, int& cell, int& x, int& y)
{
    for (int c = 0; c < numRooms; c++) {
        const char* at = strchr(level->rooms[c].map, t);
        if(!at) continue;
        cell = c;
        x = (at - level->rooms[c].map) % WIDTH;
        y = (at - level->rooms[c].map) / WIDTH;
        return true;
    }
    return false;
}

static void spawnAt(int cell, int x, int y)
{
    spawnCell = cell;
    spawnX = x;
    spawnY = y;
}

// Someone found the room with the 'u': from now on, everyone spawns there
static void spawnAtHome()
{
    spawnAt(homeCell, homeX, homeY);
    homeCell = -1;
}

// Where players spawn in the level just loaded: at its 'U', if it has one. Otherwise at the
// gate they came in by (arrival), until someone finds the room with the 'u' (see
// updateRooms); or, when the game starts (no arrival), at the 'u'. With no start at all,
// the middle of the first room.
static void findStarts(Spot arrival)
{
    homeCell = -1;
    if(findTile(T_SPAWN_ALL, spawnCell, spawnX, spawnY)) return;
    findTile(T_PLAYER, homeCell, homeX, homeY);
    int gateRoom = arrival.x >= 0 ? findRoom(*level, arrival.cellX, arrival.cellY) : -1;
    if(gateRoom >= 0) spawnAt(gateRoom, arrival.x, arrival.y);
    else if(homeCell >= 0) spawnAtHome();
    else spawnAt(0, WIDTH / 2, HEIGHT / 2);
}

// Everyone comes into a level: by a gate (arrival: its square), or NO_SPOT as the game starts.
// What each player has now is what they'll start it over with, if they all die here.
static void enterLevel(int number, Spot arrival)
{
    loadLevel(number);
    arrivedAt = arrival;
    visit++;
    findStarts(arrival);
    for (Player& p : players) p.entered = kitOf(p);
}

// Back to what they had when they came into the level, at full health
static void restoreKit(Player& p)
{
    p.upgrades = p.entered.up;
    p.hp = p.maxHp = p.entered.maxHp;
    p.keys = p.entered.keys;
}

// Everyone died: the level starts over from where they came into it, with everything in
// it as it was built, and everyone with what they had then. Piles left here on an earlier
// visit stay (what's in them isn't in anyone's kit); newer ones go.
static void restartLevel()
{
    endVote();
    for (Pile& pile : piles) if(pile.level == levelNumber && pile.visit == visit) pile.active = false;
    loadLevel(levelNumber);
    findStarts(arrivedAt);
    for (Player& p : players) restoreKit(p);
    worldReset = true;
}

static void emptyHanded(Player& p)
{
    p.keys = 0;
    p.upgrades = Upgrades();
}

// The whole game starts over (when everyone has left): the first level, every level as
// it was built, and every pile gone
static void resetWorld()
{
    endVote();
    for (Pile& pile : piles) pile.active = false;
    for (Player& p : players) emptyHanded(p);
    enterLevel(0, NO_SPOT);
    worldReset = true;
}

// =====================================================================
// MARK: Rooms
// Rooms, and who's in the world
// =====================================================================

// A free set of enemy timers (see lastAct), or -1
static int freeTimerSet()
{
    bool used[MAX_AWAKE] = {};
    for (int c = 0; c < numRooms; c++) if(roomSlot[c] >= 0) used[roomSlot[c]] = true;
    for (int slot = 0; slot < MAX_AWAKE; slot++) if(!used[slot]) return slot;
    return -1;
}

// Waking up: it borrows a set of enemy timers, and its enemies' turns start now (so you get
// one fire cycle before they act)
static void wakeRoom(int c)
{
    roomSlot[c] = freeTimerSet();
    wakeEnemies(c);
}

// Going to sleep: it gives its timers back, its shots and lasers vanish, its moving walls go
// back to where they started, and its switches go off
static void sleepRoom(int c)
{
    roomSlot[c] = -1;
    clearShots(c);
    clearLasers(c);
    resetMovers(c);
    updateSwitches(c, true);
}

// Rooms with a player in them, or an awake 'b' (it keeps its room going, unless it's confined there)
static void markOccupied(bool occupied[])
{
    for (Player& p : players) if(inWorld(p)) occupied[p.cell] = true;
    for (int k = 0; k < numHunters; k++) if(hunters[k].alive && hunters[k].awake && !hunters[k].confined) occupied[hunters[k].cell] = true;
}

// A room runs while someone is in it. And the first player into the room with the 'u'
// makes it where everyone spawns.
static void updateRooms()
{
    bool occupied[LARGEST.rooms] = {};
    markOccupied(occupied);
    for (Player& p : players) if(inWorld(p) && p.cell == homeCell) spawnAtHome();
    for (int c = 0; c < numRooms; c++) {
        if(occupied[c] && !roomAwake[c]) wakeRoom(c);
        if(!occupied[c] && roomAwake[c]) sleepRoom(c);
        roomAwake[c] = occupied[c];
    }
}

bool anyoneInWorld() { return findPlayer(inWorld); }

bool anyoneIn(int cell) { return findPlayer([&](const Player& p) { return inRoom(p, cell); }); }

int playersInGame()
{
    int n = 0;
    for (Player& p : players) n += p.inUse;
    return n;
}

// Once nobody is left in the world: if anyone's still in the game (dead, or not started),
// the level starts over; if everyone has left, the whole game does
void resetIfEmpty()
{
    if(anyoneInWorld()) return;
    if(playersInGame() > 0) restartLevel();
    else resetWorld();
}

#ifdef GAMBESON_TEST
#include "test_player.h"   // written by Gambeson Level Maker's test tool: defines applyTestPlayer()
#endif

// Puts a player on the free square closest to where players spawn (see findStarts): not on a
// pile, which they'd pick up. In a room with no free square at all, on the spawn itself.
// (The Level Maker's test tool gives them what you chose for its test player.)
void spawnPlayer(Player& p)
{
    int i = nearestFreeSquare(spawnCell, spawnX, spawnY);
    putAt(p, spawnCell, i >= 0 ? i % WIDTH : spawnX, i >= 0 ? i / WIDTH : spawnY);
    p.spawned = true;
    p.hasPrev = false;
#ifdef GAMBESON_TEST
    applyTestPlayer(p);
#endif
}

// =====================================================================
// MARK: Gates
// Gates ('1' to '6'). Walking into one asks everyone whether to go through it: they
// each see who's going (see drawScores), and any button changes their mind. Whoever
// walked into it starts out going. If nobody is, everyone plays on where they were;
// if everyone is, they all go (see travel). While they decide, the world waits.
// =====================================================================

// Everyone playing is asked, and everyone on the death screen. Anyone still on the title
// screen is asked once they leave it (see pressOnScreen).
static bool asked(const Player& p) { return inWorld(p) || (p.inUse && p.screen.mode == SCR_DEAD); }

static bool isExitOf(const GateExit& e, int cell, int x, int y) { return e.cellX == level->rooms[cell].x && e.cellY == level->rooms[cell].y && e.x == x && e.y == y; }

// Where this square of a gate leads, or null
static const GateExit* exitAt(int cell, int x, int y)
{
    for (int e = 0; e < level->numExits; e++) if(isExitOf(level->exits[e], cell, x, y)) return &level->exits[e];
    return nullptr;
}

// Someone is in the boss's locked room (see lockedIn): everyone going through a gate would take them out of it
static bool anyoneLockedIn() { return findPlayer([](const Player& p) { return inWorld(p) && lockedIn(p.cell); }); }

// A gate that leads nowhere is just a wall, and so is every gate while anyone's locked in
void enterGate(Player& p, int cell, int x, int y)
{
    int to = level->gates[tileAt(cell, x, y) - '1'];
    const GateExit* exit = exitAt(cell, x, y);
    if(to < 0 || !exit || anyoneLockedIn()) return;
    vote = {true, to, {exit->toCellX, exit->toCellY, exit->toX, exit->toY}, false};
    for (Player& other : players) if(asked(other)) askAboutGate(other, &other == &p);
    countVotes();
}

// Puts a player on the gate screen: going, or not (yet). If IMMACULACY's screen was healing
// them, they're healed now.
void askAboutGate(Player& p, bool going)
{
    Screen& s = p.screen;
    if(s.mode == SCR_HEALTH || (s.mode == SCR_TEXT && s.thenHealth)) p.hp = p.maxHp;
    p.voting = true;
    p.going = going;
    p.screenBefore = s.mode;
    pauseInput(p);
    p.swing.active = false;
    s.mode = SCR_GATE;
    play(p, SND_GATE);
}

void changeMind(Player& p)
{
    p.going = !p.going;
    play(p, SND_TICK);
    countVotes();
}

// Nobody going: everyone plays on. Everyone going: they go, at the start of the next frame.
static void countVotes()
{
    int voters = 0, going = 0;
    for (const Player& p : players) if(p.inUse && p.voting) { voters++; going += p.going; }
    if(going == 0) endVote();
    else if(going == voters) vote.travel = true;
}

// Back to the game, or to the death screen or the title screen they were on
static void backFromVote(Player& p)
{
    p.voting = false;
    if(p.spawned) p.screen.mode = SCR_PLAY;
    else showTitle(p, p.screenBefore == SCR_DEAD);
}

static void endVote()
{
    vote = GateVote();
    for (Player& p : players) if(p.inUse && p.voting) backFromVote(p);
}

// Everyone through the gate, to the square of it that it leads to (or to its level's 'U'), each
// on the free square nearest it, with their keys and whatever they're carrying. Piles stay
// in the old level, for when they're back. Anyone who was dead comes back on the way (with
// nothing: what they had is in their pile).
static void travel()
{
    enterLevel(vote.toLevel, vote.to);
    for (Player& p : players) if(p.inUse && (p.voting || p.spawned)) 
    {
        if(p.ghost) removeGhost(p);
        p.voting = false;
        p.screen.mode = SCR_PLAY;
        spawnPlayer(p);
        play(p, SND_TELEPORT);
    }
    vote = GateVote();
}

// =====================================================================
// MARK: Piles
// =====================================================================

// A free pile, or else the oldest one
static Pile* pileToUse()
{
    Pile* oldest = &piles[0];
    for (Pile& pile : piles) {
        if(!pile.active) return &pile;
        if(pile.made < oldest->made) oldest = &pile;
    }
    return oldest;
}

// Leaves your keys in one pile, on the free square nearest you that you could walk to
// (where you are, if it's free). upgradesToo (when you die): the '9's and '8's you're
// carrying go in it too, seen and picked up by you alone. Only for a player already out
// of the world (dead or gone), so their own square counts as free. Walked into fire (or
// onto anything else you can't stand on): from the square you came from, so it's never
// on the far side of what got you.
void dropBelongings(Player& p, bool upgradesToo)
{
    bool carrying = upgradesToo && p.upgrades.holding.any();
    if(p.keys > 0 || carrying) 
    {
        bool fromBefore = p.hasPrev && !canWalkThrough(tileAt(p.cell, p.x, p.y));
        int cell = fromBefore ? p.prevCell : p.cell;
        int square = fromBefore ? nearestFreeSquare(cell, p.prevX, p.prevY) : nearestFreeSquare(cell, p.x, p.y);
        if(square >= 0)
        {
            *pileToUse() = {true, levelNumber, visit, cell, square, p.keys, carrying ? p.id : -1, pilesMade++, carrying ? p.upgrades.holding : ItemSet()};
            p.keys = 0;
        }
    }
}

// Someone's leaving the game: the '9's and '8's waiting for them in piles go with them
// (so whoever gets their player number next doesn't find them). The keys stay.
static void forgetPiles(const Player& p) 
{ 
    for (Pile& pile : piles) if(pile.active && pile.owner == p.id)
    { 
        pile.items = ItemSet();
        pile.owner = -1;
        pile.active = pile.keys > 0;
    } 
}

// The pile on a square of the level being played, if there's one
Pile* pileAt(int cell, int i)
{
    for (Pile& pile : piles) if(pile.active && pile.level == levelNumber && pile.cell == cell && pile.square == i) return &pile;
    return nullptr;
}

// The pile on this square, if there's anything in it for this player: keys, or their
// own '9's and '8's. Anyone else's '9's and '8's are invisible to them.
Pile* pileSeen(const Player& viewer, int cell, int i)
{
    Pile* pile = pileAt(cell, i);
    return pile && (pile->keys > 0 || (pile->owner == viewer.id && pile->items.any())) ? pile : nullptr;
}

}  // namespace game
