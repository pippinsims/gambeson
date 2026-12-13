#include <Adafruit_NeoPixel.h>
#include <driver/gpio.h>

// Lets Arduino's automatic function declarations mention these before they're defined
struct Glyph;
struct Mover;
struct Shot;
struct Note;

// =====================================================================
// Hardware
// =====================================================================
#define LED_PIN    16
#define BUZZER_PIN 4
#define WIDTH      9
#define HEIGHT     9
#define CELL_SIZE  (WIDTH * HEIGHT)
#define BRIGHTNESS 40
#define RGB(r, g, b) Adafruit_NeoPixel::Color(r, g, b)

Adafruit_NeoPixel strip(CELL_SIZE, LED_PIN, NEO_GRB + NEO_KHZ800);

// Which GPIO pin each button is wired to
enum { UP, DOWN, LEFT, RIGHT, BTN_A, BTN_B, NUM_BUTTONS };
const int buttonPins[NUM_BUTTONS] = {14, 13, 26, 27, 25, 33};

// Directions, in the order a melee swing visits them: up, right, down, left
const int DIRS[4][2]      = { {0, -1}, {1, 0}, {0, 1}, {-1, 0} };
const int DIR_BUTTON[4]   = { UP, RIGHT, DOWN, LEFT };

// =====================================================================
// Tuning
// =====================================================================
const unsigned long FRAME_MS       = 12;    // one "projectile tick": shots move 1 square
const unsigned long RUN_STEP_MS    = FRAME_MS * 2;  // running = half projectile speed
const unsigned long RUN_HOLD_MS    = 100;   // hold a direction this long to start running
const unsigned long MOVER_STEP_MS  = 300;   // moving walls
const unsigned long ENEMY_FIRE_MS  = 800;
const unsigned long SILVER_FIRE_MS = 300;
const unsigned long LASER_FIRE_MS  = 1000;
const unsigned long HOLD_MS        = 250;   // hold B this long to shield
const unsigned long COMBO_MS       = 60;    // A and B this close together = pressed at once
const unsigned long MELEE_FLASH_MS = 30;    // per square of the melee swing
const unsigned long HURT_MS        = 400;   // health flash (and safety time) after a hit
const unsigned long TEXT_SCROLL_MS = 90;
const unsigned long HEALTH_TICK_MS = 400;
const unsigned long GLINT_EVERY_MS = 3000;  // time between glints
const unsigned long GLINT_STEP_MS  = 50;    // how fast a glint crosses the screen
const unsigned long EMERALD_MIN_MS = 500;   // emerald squares swap shades every
const unsigned long EMERALD_MAX_MS = 1000;  // 0.5 to 1 second
const unsigned long DEBOUNCE_MS    = 20;
const int ENEMY_HP        = 3;
const int MELEE_DAMAGE    = 2;
const int SHOT_DAMAGE     = 1;
const int START_HP        = 1;
const int MAX_HP          = 9;              // health is shown as one digit
const int MAX_GHOST_MOVES = 6;

// =====================================================================
// Colors (fire, emerald, and lightning are animated, see Textures)
// =====================================================================
const uint32_t COLOR_PLAYER      = RGB(0, 200, 255);
const uint32_t COLOR_SHIELD      = RGB(0, 0, 255);
const uint32_t COLOR_PLAYER_SHOT = RGB(0, 0, 255);
const uint32_t COLOR_ENEMY_SHOT  = RGB(255, 0, 255);
const uint32_t COLOR_ENEMY       = RGB(255, 0, 0);
const uint32_t COLOR_CHASER      = RGB(255, 40, 120);
const uint32_t COLOR_SILVER      = RGB(160, 160, 160);
const uint32_t COLOR_DOOR        = RGB(255, 180, 0);
const uint32_t COLOR_KEY         = RGB(255, 70, 0);
const uint32_t COLOR_POWERUP     = RGB(255, 0, 255);
const uint32_t COLOR_WHITE       = RGB(255, 255, 255);
const uint32_t COLOR_EMERALD      = RGB(0, 45, 10);
const uint32_t COLOR_EMERALD_DARK = RGB(0, 34, 8);
const uint32_t COLOR_GLINT        = RGB(35, 100, 50);  // just a bit lighter than emerald

const uint8_t FIRE_RGB[3]    = {255, 80, 0};
const uint8_t GHOST_RGB[3]   = {0, 60, 255};
const uint32_t LIGHTNING_COLORS[4] = {
  RGB(180, 200, 255),   // 0: bluish white (resting color)
  RGB(255, 180, 210),   // 1: pale pink
  RGB(255, 255, 255),   // 2: full white
  RGB(150, 190, 255),   // 3: pale blue
};

// =====================================================================
// Map characters
// =====================================================================
const char T_EMPTY      = 'n';
const char T_WALL       = 'w';   // emerald wall
const char T_SECRET     = 's';   // looks like a wall, melee it to break it
const char T_LASER      = 'z';   // emerald wall that always shoots every open direction
const char T_LASER_WAIT = 'Z';   // same, but only when you line up with it
const char T_FIRE       = 'f';   // kills you
const char T_PLAYER     = 'u';   // where you start (only one in the level)
const char T_ENEMY      = 'e';
const char T_CHASER     = 'E';   // walks toward you and hits you when next to you
const char T_SILVER     = 'h';   // fires faster, sees your ghost, only its own reflected shot kills it
const char T_KEY        = 'd';
const char T_KEY_DOOR   = 'D';   // walk into it with a key to open it
const char T_POWERUP    = '9';   // what it gives depends on the cell, see collectPowerup()
const char T_MOVER_X    = 'x';   // moving wall, starts right, bounces off walls
const char T_MOVER_Y    = 'y';   // moving wall, starts up, bounces off walls
const char T_PHASER_X   = 'X';   // moving wall, starts right, passes through walls
const char T_PHASER_Y   = 'Y';   // moving wall, starts up, passes through walls
// Doors I J K L M are opened by buttons i j k l m in the same cell.

bool isDoor(char t)   { return t >= 'I' && t <= 'M'; }
bool isButton(char t) { return t >= 'i' && t <= 'm'; }
bool isEnemy(char t)  { return t == T_ENEMY || t == T_CHASER || t == T_SILVER; }
bool hasHealth(char t) { return t == T_ENEMY || t == T_CHASER; }   // can be hurt by hits and shots
bool isMover(char t)  { return t == T_MOVER_X || t == T_MOVER_Y || t == T_PHASER_X || t == T_PHASER_Y; }

// Squares that stop you, your ghost, and projectiles.
// (Colors for every character are in tileColor().)
bool blocks(char t) {
  switch (t) {
    case T_WALL:
    case T_SECRET:
    case T_LASER:
    case T_LASER_WAIT:
    case T_ENEMY:
    case T_CHASER:
    case T_SILVER:
    case T_KEY_DOOR:
      return true;
    default:
      return isDoor(t);
  }
}

// =====================================================================
// Level: each cell is 9 rows of 9 characters, at grid position (x, y).
// A cell at x - 1 is to the left, y - 1 is above. Walking off an edge
// with no cell there is blocked.
// =====================================================================
struct Cell { int x, y; char map[CELL_SIZE + 1]; };

const Cell LEVEL[] = {
  {0, 0,
    "wwwwnwwww"
    "wdwnnnnnw"
    "wsnnnnniw"
    "wnnwwwnnw"
    "Innnunnnn"
    "wnnwwwnnw"
    "wnennnnnw"
    "wnnnnnnnw"
    "wwwwnwwww"},
  {-1, 0,
    "wwwwDwwww"
    "wnnnnnenw"
    "wnnnnnnnw"
    "wnnwnwnnw"
    "wnnnnnnnn"
    "wnnwnwnnw"
    "wnnnnnnnw"
    "wnhnnnnnw"
    "wwwwwwwww"},
  {-1, -1,
    "wwwwwwwww"
    "wnnnnnnnw"
    "wnnnnnnnw"
    "wnnnnnnnw"
    "wnnn9nnnw"
    "wnnnnnnnw"
    "wnnnnnnnw"
    "wnnnnnnnw"
    "wwwwnwwww"},
  {1, 0,
    "wwwwwwwww"
    "wnnnnnnnw"
    "wnfffffnw"
    "wnnnnnnnw"
    "nnnnxnnnn"
    "wnnnnnnnw"
    "wnfffffnw"
    "wnnn9nnnw"
    "wwwwnwwww"},
  {1, 1,
    "wwwwnwwww"
    "wnnnnnnnw"
    "wnnnnnnnw"
    "wnnnnnnnw"
    "wnhnnnnnw"
    "wnnnnnnnw"
    "wnnnnnnnw"
    "wnnnnnn9w"
    "wwwwwwwww"},
  {0, 1,
    "wwwwnwwww"
    "wnnnnnnnw"
    "wnnnnnnnw"
    "znnnnnnnw"
    "wnnnnnnnw"
    "wnnnnnnnZ"
    "wnnnnnnnw"
    "wnnn9nnnw"
    "wwwwnwwww"},
  {0, 2,
    "wwwwnwwww"
    "wnnnnnnnw"
    "wnYnnnynw"
    "wnnnnnnnw"
    "wnnwwwnnw"
    "wnnnnnnnw"
    "wnnnnnnnw"
    "wnnn9nnnw"
    "wwwwwwwww"},
  {0, -1,
    "wwwwwwwww"
    "wnnnnnnnw"
    "wnEnnnEnw"
    "wnnnnnnnw"
    "wnnn9nnnw"
    "wnnnnnnnw"
    "wnnwnwnnw"
    "wnnnnnnnw"
    "wwwwnwwww"},
  {2, 0,
    "wwwwwwwww"
    "wnnnnnnnw"
    "wnwwwwwnw"
    "wnwn9nwnw"
    "nnwnnnwnw"
    "wnwwnwwnw"
    "wnnnnnnnw"
    "wnnnEnnnw"
    "wwwwwwwww"},
};
const int NUM_CELLS = sizeof(LEVEL) / sizeof(LEVEL[0]);

// =====================================================================
// Font for text screens (5 rows tall, any width)
// =====================================================================
struct Glyph { char c; const char* rows[5]; };

const Glyph FONT[] = {
  {'A', {".##.", "#..#", "####", "#..#", "#..#"}},
  {'B', {"###.", "#..#", "###.", "#..#", "###."}},
  {'C', {".###", "#...", "#...", "#...", ".###"}},
  {'E', {"####", "#...", "###.", "#...", "####"}},
  {'G', {".###", "#...", "#.##", "#..#", ".###"}},
  {'H', {"#..#", "#..#", "####", "#..#", "#..#"}},
  {'I', {"###", ".#.", ".#.", ".#.", "###"}},
  {'L', {"#...", "#...", "#...", "#...", "####"}},
  {'M', {"#...#", "##.##", "#.#.#", "#...#", "#...#"}},
  {'N', {"#...#", "##..#", "#.#.#", "#..##", "#...#"}},
  {'O', {".##.", "#..#", "#..#", "#..#", ".##."}},
  {'R', {"###.", "#..#", "###.", "#.#.", "#..#"}},
  {'S', {".###", "#...", ".##.", "...#", "###."}},
  {'T', {"#####", "..#..", "..#..", "..#..", "..#.."}},
  {'U', {"#..#", "#..#", "#..#", "#..#", ".##."}},
  {'V', {"#...#", "#...#", "#...#", ".#.#.", "..#.."}},
  {'Y', {"#...#", ".#.#.", "..#..", "..#..", "..#.."}},
  {'0', {"###", "#.#", "#.#", "#.#", "###"}},
  {'1', {".#.", "##.", ".#.", ".#.", "###"}},
  {'2', {"###", "..#", "###", "#..", "###"}},
  {'3', {"###", "..#", ".##", "..#", "###"}},
  {'4', {"#.#", "#.#", "###", "..#", "..#"}},
  {'5', {"###", "#..", "###", "..#", "###"}},
  {'6', {"###", "#..", "###", "#.#", "###"}},
  {'7', {"###", "..#", ".#.", ".#.", ".#."}},
  {'8', {"###", "#.#", "###", "#.#", "###"}},
  {'9', {"###", "#.#", "###", "..#", "###"}},
};
const int NUM_GLYPHS = sizeof(FONT) / sizeof(FONT[0]);

// =====================================================================
// Game state
// =====================================================================
// Live copy of the level. Changes as doors open, enemies die, and items are taken.
char tiles[NUM_CELLS][CELL_SIZE];
int8_t hp[NUM_CELLS][CELL_SIZE];
unsigned long lastFire[CELL_SIZE];       // fire timers for enemies in the current cell

// phases = passes through walls. start* = where it goes back to when you leave its cell.
struct Mover { int cell, x, y, dx, dy; bool phases; int startX, startY, startDx, startDy; };
const int MAX_MOVERS = 32;
Mover movers[MAX_MOVERS];
int numMovers = 0;

// owner = which square fired it (for silver enemies), -1 for yours
enum { SHOT_ENEMY, SHOT_BLAST, SHOT_LIGHTNING, SHOT_REFLECTED };
struct Shot { bool active; int kind, x, y, dx, dy, owner; };
const int MAX_SHOTS = 32;
Shot shots[MAX_SHOTS];

// Player
int curCell = 0, posX = 0, posY = 0;
int faceX = 1, faceY = 0;                // last direction moved, used for B shots
int playerHp, maxHp, keys;
bool hasAegis, hasLightning, hasRun, hasGhost, hasBlast, hasLunge;   // power-ups
bool shielded, bArmed;                   // bArmed: B is being held
bool ghostMode;
int ghostX, ghostY, ghostMoves;
unsigned long hurtAt;
bool meleeFlashing;
int meleeNextStep;
unsigned long meleeStart;
bool died;                               // set by die() so loops can stop early

// Input
bool held[NUM_BUTTONS], lastReading[NUM_BUTTONS];
unsigned long lastChange[NUM_BUTTONS], pressedAt[NUM_BUTTONS];
bool swallowRelease[NUM_BUTTONS];        // ignore this button's next release
bool pending[NUM_BUTTONS];               // A or B waiting to see if the other joins (ghost combo)
int heldDir = -1;                        // RUN: direction being held
bool running;
unsigned long lastRunStep;

// Screens
enum { SCR_PLAY, SCR_TEXT, SCR_HEALTH };
int screen = SCR_TEXT;
uint8_t textCols[128];                   // one byte per column, bit 0 = top row
int textWidth, textScroll, shownHp;
bool textThenHealth;
unsigned long lastTextStep;

// Textures
int flicker[CELL_SIZE];                  // per-square fire brightness, 0..40
bool emeraldDark[CELL_SIZE];             // which of the two emerald shades each square shows
unsigned long emeraldFlipAt[CELL_SIZE];
int ghostFlicker = 20;
int lightningIdx = 0;
int glintDiag = -1;                      // which diagonal is glinting (-1 = none)
unsigned long lastGlint, lastMoverStep, lastFrame;

// =====================================================================
// Sounds: {frequency in Hz, length in ms}. 0 = silence, NOISE = static.
// =====================================================================
#define NOISE         -1
#define NOISE_RATE_US 2000                // higher = deeper static
#define SONG_SHIFT    5                   // song plays this many octaves lower

struct Note { int freq; int ms; };

const Note SND_MOVE[]     = { {2000, 15} };
const Note SND_EDGE[]     = { {200, 60} };
const Note SND_A[]        = { {880, 90} };
const Note SND_SHOOT[]    = { {NOISE, 60} };
const Note SND_CHARGE[]   = { {400, 50} };
const Note SND_SHIELD[]   = { {NOISE, 200} };
const Note SND_DOOR[]     = { {660, 60}, {880, 60}, {1320, 120} };
const Note SND_PICKUP[]   = { {1320, 50}, {1760, 50}, {2640, 90} };
const Note SND_REFLECT[]  = { {1760, 30}, {2640, 50} };
const Note SND_SECRET[]   = { {1047, 70}, {1319, 70}, {1568, 70}, {2093, 160} };
const Note SND_GHOST[]    = { {NOISE, 80}, {1200, 60} };
const Note SND_TELEPORT[] = { {2093, 40}, {1047, 60} };
const Note SND_HURT[]     = { {300, 40}, {200, 60} };
const Note SND_TICK[]     = { {1568, 60} };
const Note SND_SILVER_DIE[] = { {2637, 60}, {1976, 60}, {1319, 60}, {659, 220} };
const Note SND_DMG[]      = { {600, 6}, {420, 6}, {300, 7}, {210, 8}, {150, 10}, {110, 12}, {80, 15} };
const Note SND_DIE[]      = { {400, 80}, {300, 80}, {200, 80}, {100, 250} };

const Note SONG_MAIN[] = {
  {1047, 300}, {0, 100},
  {1047, 300}, {0, 100},
  {1047, 300},
  {NOISE, 300}, {0, 1400},
};

#define PLAY(s)      playSound(s, sizeof(s) / sizeof(s[0]))
#define PLAY_SONG(s) playSong(s, sizeof(s) / sizeof(s[0]))

const Note* sound = nullptr;              // effect playing now (nullptr = none)
int soundLen = 0, soundIndex = 0;
unsigned long noteStart = 0;
const Note* song = nullptr;               // song looping now (nullptr = none)
int songLen = 0, songIndex = 0;
unsigned long songNoteStart = 0;

hw_timer_t* noiseTimer = nullptr;
volatile bool noiseOn = false;
volatile uint32_t noiseBits = 0xACE1u;

// Declared up front so the order of the functions below never matters
void IRAM_ATTR onNoiseTimer();
void playSound(const Note* s, int len);
void playSong(const Note* s, int len);
void showText(const char* text, bool thenHealth);

// =====================================================================
// Setup and main loop
// =====================================================================
void setup() {
  for (int i = 0; i < NUM_BUTTONS; i++) pinMode(buttonPins[i], INPUT_PULLUP);
  pinMode(BUZZER_PIN, OUTPUT);
  noiseTimer = timerBegin(1000000);
  timerAttachInterrupt(noiseTimer, &onNoiseTimer);
  timerAlarm(noiseTimer, NOISE_RATE_US, true, 0);
  // PLAY_SONG(SONG_MAIN);                // uncomment for background music

  strip.begin();
  strip.setBrightness(BRIGHTNESS);
  for (int i = 0; i < CELL_SIZE; i++) flicker[i] = random(10, 31);
  resetGame();
  showText("MOVE", false);
}

void loop() {
  readButtons();
  updateSound();
  if (millis() - lastFrame < FRAME_MS) return;
  lastFrame = millis();
  died = false;

  updateTextures();
  if (screen != SCR_PLAY) {
    updateScreen();
    return;
  }
  updatePending();
  updateShield();
  updateRun();
  updateMelee();
  updateMovers();
  updateEnemies();
  moveShots();
  if (screen == SCR_PLAY) drawGame();
}

// =====================================================================
// Power-ups: what the '9' in each cell gives you
// =====================================================================
void collectPowerup() {
  int cx = LEVEL[curCell].x, cy = LEVEL[curCell].y;

  if (cx == 0 && cy == -1) {          // BLAST: letting go of B fires a shot
    hasBlast = true;
    showText("BLAST", false);
  }
  else if (cx == 2 && cy == 0) {      // LUNGE: A while holding a direction steps, then swings
    hasLunge = true;
    showText("LUNGE", false);
  }
  else if (cx == -1 && cy == -1) {    // AEGIS: B shields instantly
    hasAegis = true;
    showText("AEGIS", false);
  }
  else if (cx == 1 && cy == 0) {      // LIGHTNING: let go of B after your shield is up to fire
    hasLightning = true;              // a lightning shot. While it's out, arrows steer it.
    showText("LIGHTNING", false);
  }
  else if (cx == 0 && cy == 1) {      // RUN: hold a direction to run
    hasRun = true;
    showText("RUN", false);
  }
  else if (cx == 1 && cy == 1) {      // C: press A + B together to send out a ghost
    hasGhost = true;
    showText("C", false);
  }
  else if (cx == 0 && cy == 2) {      // IMMACULACY: +1 max health, and heals you fully
    if (maxHp < MAX_HP) maxHp++;
    showText("IMMACULACY", true);
  }
}

// =====================================================================
// Level
// =====================================================================
char& tileAt(int cell, int x, int y) { return tiles[cell][y * WIDTH + x]; }

bool inBounds(int x, int y) { return x >= 0 && x < WIDTH && y >= 0 && y < HEIGHT; }

int sign(int v) { return (v > 0) - (v < 0); }

int findCell(int cx, int cy) {
  for (int i = 0; i < NUM_CELLS; i++) {
    if (LEVEL[i].x == cx && LEVEL[i].y == cy) return i;
  }
  return -1;
}

bool moverAt(int cell, int x, int y) {
  for (int i = 0; i < numMovers; i++) {
    if (movers[i].cell == cell && movers[i].x == x && movers[i].y == y) return true;
  }
  return false;
}

// Reloads every cell from LEVEL and clears everything the player had
void resetGame() {
  numMovers = 0;
  for (int c = 0; c < NUM_CELLS; c++) {
    for (int i = 0; i < CELL_SIZE; i++) {
      char t = LEVEL[c].map[i];
      int x = i % WIDTH, y = i / WIDTH;
      if (t == T_PLAYER) {
        curCell = c; posX = x; posY = y;
        t = T_EMPTY;
      }
      if (isMover(t) && numMovers < MAX_MOVERS) {
        bool horizontal = (t == T_MOVER_X || t == T_PHASER_X);
        bool phases = (t == T_PHASER_X || t == T_PHASER_Y);
        int dx = horizontal ? 1 : 0, dy = horizontal ? 0 : -1;
        movers[numMovers++] = { c, x, y, dx, dy, phases, x, y, dx, dy };
        t = T_EMPTY;
      }
      tiles[c][i] = t;
      hp[c][i] = hasHealth(t) ? ENEMY_HP : 0;
    }
  }
  faceX = 1; faceY = 0;
  maxHp = playerHp = START_HP;
  keys = 0;
  hasAegis = hasLightning = hasRun = hasGhost = hasBlast = hasLunge = false;
  shielded = bArmed = ghostMode = meleeFlashing = running = false;
  heldDir = -1;
  pending[BTN_A] = pending[BTN_B] = false;
  hurtAt = millis() - HURT_MS;
  enterCell();
}

// Entering a room gives you one fire cycle before its enemies shoot,
// and moving walls in the room you left go back to where they started
void enterCell() {
  clearShots();
  ghostMode = false;
  for (int i = 0; i < CELL_SIZE; i++) lastFire[i] = millis();
  for (int i = 0; i < numMovers; i++) {
    Mover& m = movers[i];
    if (m.cell == curCell) continue;
    m.x = m.startX;
    m.y = m.startY;
    m.dx = m.startDx;
    m.dy = m.startDy;
  }
}

// Enemies can fire right away (used when leaving a text screen)
void readyEnemies() {
  for (int i = 0; i < CELL_SIZE; i++) lastFire[i] = millis() - ENEMY_FIRE_MS - LASER_FIRE_MS;
}

// Handles whatever is on the square you're standing on
void stepOn() {
  char& t = tileAt(curCell, posX, posY);
  if (t == T_FIRE) {
    die();
  } else if (isButton(t)) {
    char door = t - 'i' + 'I';           // button 'i' opens every 'I' door in the cell, etc.
    for (int i = 0; i < CELL_SIZE; i++) {
      if (tiles[curCell][i] == door) tiles[curCell][i] = T_EMPTY;
    }
    t = T_EMPTY;
    PLAY(SND_DOOR);
  } else if (t == T_KEY) {
    keys++;
    t = T_EMPTY;
    PLAY(SND_PICKUP);
  } else if (t == T_POWERUP) {
    t = T_EMPTY;
    PLAY(SND_PICKUP);
    collectPowerup();
  }
}

// =====================================================================
// Input
// =====================================================================
void readButtons() {
  unsigned long now = millis();
  for (int i = 0; i < NUM_BUTTONS; i++) {
    bool reading = (digitalRead(buttonPins[i]) == LOW);
    if (reading != lastReading[i]) {
      lastChange[i] = now;
      lastReading[i] = reading;
    }
    if (now - lastChange[i] > DEBOUNCE_MS && reading != held[i]) {
      held[i] = reading;
      if (reading) onPress(i);
      else onRelease(i);
    }
  }
}

int buttonDir(int button) {
  for (int d = 0; d < 4; d++) {
    if (DIR_BUTTON[d] == button) return d;
  }
  return -1;
}

void onPress(int button) {
  pressedAt[button] = millis();
  if (screen != SCR_PLAY) {
    pressOnScreen(button);
    return;
  }
  int dir = buttonDir(button);
  if (dir >= 0) {
    pressDirection(dir);
    return;
  }
  // A or B. With the C power, wait a moment to see if both are pressed together.
  if (!hasGhost) {
    pressAction(button);
    return;
  }
  int other = (button == BTN_A) ? BTN_B : BTN_A;
  if (pending[other]) {
    pending[other] = false;
    if (ghostMode) endGhost(true);
    else startGhost();
  } else {
    pending[button] = true;
  }
}

void onRelease(int button) {
  if (swallowRelease[button]) {
    swallowRelease[button] = false;
    return;
  }
  if (screen != SCR_PLAY) return;

  if (button == BTN_B) {
    if (pending[BTN_B]) {                 // a quick tap that was still waiting on the combo
      pending[BTN_B] = false;
      pressAction(BTN_B);
    }
    if (bArmed) releaseB();
  } else if (heldDir >= 0 && buttonDir(button) == heldDir) {
    heldDir = -1;                         // RUN: letting go stops running
    running = false;
  }
}

// A or B pressed on its own
void pressAction(int button) {
  if (ghostMode) {                        // jump to the ghost and swing
    endGhost(true);
    melee();
  } else if (button == BTN_A) {
    int dir = heldDirection();            // LUNGE: holding a direction presses it again first
    if (hasLunge && dir >= 0) pressDirection(dir);
    if (screen == SCR_PLAY) melee();      // the step might have picked up a 9 or killed you
  } else {
    bArmed = true;                        // B: start raising your shield
    if (hasAegis) startShield();
    else if (!hasBlast) PLAY(SND_CHARGE);
  }
}

// Letting go of B lowers your shield. If the shield was up and you have
// LIGHTNING, you fire a lightning shot. Otherwise, with BLAST, a normal shot.
void releaseB() {
  bool wasShielded = shielded;
  bArmed = shielded = false;
  if (wasShielded && hasLightning) fireShot(posX, posY, faceX, faceY, SHOT_LIGHTNING, -1);
  else if (hasBlast)               fireShot(posX, posY, faceX, faceY, SHOT_BLAST, -1);
  else return;
  PLAY(SND_SHOOT);
}

// The direction button being held, or -1. If several are held, the newest one.
int heldDirection() {
  int best = -1;
  for (int d = 0; d < 4; d++) {
    int b = DIR_BUTTON[d];
    if (held[b] && (best < 0 || pressedAt[b] > pressedAt[DIR_BUTTON[best]])) best = d;
  }
  return best;
}

// Resolves an A or B press once it's clear the other button isn't coming
void updatePending() {
  for (int b = BTN_A; b <= BTN_B; b++) {
    if (pending[b] && millis() - pressedAt[b] >= COMBO_MS) {
      pending[b] = false;
      pressAction(b);
    }
  }
}

void pressDirection(int dir) {
  if (hasLightning && steerShots(dir)) return;   // LIGHTNING: steer instead of moving
  if (bArmed) {                           // holding B: turn instead of moving
    faceX = DIRS[dir][0];
    faceY = DIRS[dir][1];
  } else {
    step(dir);
    if (hasRun && heldDir != dir) {       // RUN: keep holding to start running
      heldDir = dir;
      running = false;
    }
  }
}

// Points your lightning shots in a new direction. Returns false if none are out.
bool steerShots(int dir) {
  bool any = false;
  for (int i = 0; i < MAX_SHOTS; i++) {
    if (shots[i].active && shots[i].kind == SHOT_LIGHTNING) {
      shots[i].dx = DIRS[dir][0];
      shots[i].dy = DIRS[dir][1];
      any = true;
    }
  }
  return any;
}

// RUN: after holding a direction for RUN_HOLD_MS, keep moving until released
void updateRun() {
  if (heldDir < 0) return;
  unsigned long now = millis();
  if (!running && now - pressedAt[DIR_BUTTON[heldDir]] >= RUN_HOLD_MS) {
    running = true;
    lastRunStep = now - RUN_STEP_MS;
  }
  if (running && now - lastRunStep >= RUN_STEP_MS) {
    lastRunStep = now;
    step(heldDir);
  }
}

// Holding B long enough turns on the shield until you let go
void updateShield() {
  if (bArmed && !shielded && millis() - pressedAt[BTN_B] >= HOLD_MS) startShield();
}

void startShield() {
  shielded = true;
  PLAY(SND_SHIELD);
}

// =====================================================================
// Player
// =====================================================================
// Moves you (or your ghost) one square
void step(int dir) {
  if (ghostMode) moveGhost(dir);
  else movePlayer(dir);
}

void movePlayer(int dir) {
  int dx = DIRS[dir][0], dy = DIRS[dir][1];
  faceX = dx;
  faceY = dy;
  int cell = curCell, x = posX + dx, y = posY + dy;
  if (!inBounds(x, y)) {                  // walking off the edge
    cell = findCell(LEVEL[curCell].x + dx, LEVEL[curCell].y + dy);
    if (cell < 0) return;
    x = (x + WIDTH) % WIDTH;
    y = (y + HEIGHT) % HEIGHT;
  }
  char& t = tileAt(cell, x, y);
  if (t == T_KEY_DOOR && keys > 0) {      // walking into a key door uses a key
    keys--;
    t = T_EMPTY;
    PLAY(SND_DOOR);
    return;
  }
  if (blocks(t) || moverAt(cell, x, y)) return;
  placePlayer(cell, x, y);
}

// Puts you on a square, possibly in another cell, and handles what's there
void placePlayer(int cell, int x, int y) {
  bool changedCell = (cell != curCell);
  curCell = cell;
  posX = x;
  posY = y;
  if (changedCell) {
    enterCell();
    PLAY(SND_EDGE);
  } else {
    PLAY(SND_MOVE);
  }
  stepOn();
  if (!died) checkShotHits();
}

// Loses 1 health. Fire and moving walls call die() instead.
void hurtPlayer() {
  if (shielded || millis() - hurtAt < HURT_MS) return;   // shielded, or still flashing from a hit
  hurtAt = millis();
  playerHp--;
  if (playerHp <= 0) die();
  else PLAY(SND_HURT);
}

void die() {
  died = true;
  resetGame();
  showText("MOVE", false);
  PLAY(SND_DIE);
}

// =====================================================================
// Ghost (C power)
// =====================================================================
void startGhost() {
  ghostMode = true;
  ghostX = posX;
  ghostY = posY;
  ghostMoves = 0;
  PLAY(SND_GHOST);
}

void endGhost(bool teleport) {
  if (!ghostMode) return;
  ghostMode = false;
  if (!teleport) return;
  posX = ghostX;
  posY = ghostY;
  PLAY(SND_TELEPORT);
  stepOn();
  if (!died) checkShotHits();
}

void killGhost() {
  ghostMode = false;
  PLAY(SND_DMG);
}

// The ghost is blocked like you are, but can't leave the cell or pick things up
void moveGhost(int dir) {
  if (ghostMoves >= MAX_GHOST_MOVES) return;
  int x = ghostX + DIRS[dir][0], y = ghostY + DIRS[dir][1];
  if (!inBounds(x, y) || blocks(tileAt(curCell, x, y)) || moverAt(curCell, x, y)) return;
  ghostX = x;
  ghostY = y;
  ghostMoves++;
  PLAY(SND_MOVE);
  if (tileAt(curCell, x, y) == T_FIRE) killGhost();
  else checkShotHits();
}

// =====================================================================
// Melee (A): a swing that circles the four squares around you
// =====================================================================
void melee() {
  PLAY(SND_A);
  meleeStart = millis();
  meleeNextStep = 0;
  meleeFlashing = true;
}

// Each square of the swing lands when the white pixel reaches it.
// It reflects enemy shots, hurts enemies, and breaks secret walls.
void updateMelee() {
  if (!meleeFlashing) return;
  int stepNow = (millis() - meleeStart) / MELEE_FLASH_MS;
  for (; meleeNextStep <= stepNow && meleeNextStep < 4; meleeNextStep++) {
    int x = posX + DIRS[meleeNextStep][0], y = posY + DIRS[meleeNextStep][1];
    if (!inBounds(x, y)) continue;
    for (int i = 0; i < MAX_SHOTS; i++) {
      Shot& s = shots[i];
      if (!s.active || s.kind != SHOT_ENEMY || s.x != x || s.y != y) continue;
      s.kind = SHOT_REFLECTED;            // now yours, heading back the way it came
      s.dx = -s.dx;
      s.dy = -s.dy;
      PLAY(SND_REFLECT);
    }
    char& t = tileAt(curCell, x, y);
    if (hasHealth(t)) {
      damageEnemy(x, y, MELEE_DAMAGE);
    } else if (t == T_SECRET) {
      t = T_EMPTY;
      PLAY(SND_SECRET);
    }
  }
  if (meleeNextStep >= 4 && stepNow >= 4) meleeFlashing = false;
}

// =====================================================================
// Enemies and laser walls
// =====================================================================
void damageEnemy(int x, int y, int damage) {
  int i = y * WIDTH + x;
  hp[curCell][i] -= damage;
  if (hp[curCell][i] <= 0) tiles[curCell][i] = T_EMPTY;
  PLAY(SND_DMG);
}

// Every enemy acts on its own timer:
//   'e' and 'h' shoot when you line up with them ('h' also sees your ghost)
//   'E' steps toward you, or hits you if it's already next to you
//   'z' fires every open direction, 'Z' does too but only when you line up
void updateEnemies() {
  unsigned long now = millis();
  for (int i = 0; i < CELL_SIZE && !died; i++) {
    char t = tiles[curCell][i];
    unsigned long rate;
    switch (t) {
      case T_ENEMY:
      case T_CHASER:     rate = ENEMY_FIRE_MS;  break;
      case T_SILVER:     rate = SILVER_FIRE_MS; break;
      case T_LASER:
      case T_LASER_WAIT: rate = LASER_FIRE_MS;  break;
      default:           continue;
    }
    if (now - lastFire[i] < rate) continue;

    int x = i % WIDTH, y = i / WIDTH;
    int targetX = posX, targetY = posY;
    if (t == T_SILVER && ghostMode && (x == ghostX || y == ghostY)) { targetX = ghostX; targetY = ghostY; }
    bool linedUp = (x == targetX || y == targetY);
    if (!linedUp && t != T_CHASER && t != T_LASER) continue;

    lastFire[i] = now;
    if (t == T_CHASER) {
      chase(x, y);
    } else if (t == T_LASER || t == T_LASER_WAIT) {
      for (int d = 0; d < 4; d++) {        // every direction not blocked right away
        if (canEnter(x + DIRS[d][0], y + DIRS[d][1], false)) fireShot(x, y, DIRS[d][0], DIRS[d][1], SHOT_ENEMY, i);
      }
    } else {
      fireShot(x, y, sign(targetX - x), sign(targetY - y), SHOT_ENEMY, i);
    }
  }
}

// Can a shot (or, with emptyOnly, a walking enemy) go onto this square?
bool canEnter(int x, int y, bool emptyOnly) {
  if (!inBounds(x, y) || moverAt(curCell, x, y)) return false;
  char t = tileAt(curCell, x, y);
  if (emptyOnly) return t == T_EMPTY && !(x == posX && y == posY);
  return !blocks(t);
}

// 'E' closes the bigger gap first. If that way is blocked, it tries a random sidestep.
void chase(int x, int y) {
  int gapX = posX - x, gapY = posY - y;
  if (abs(gapX) + abs(gapY) == 1) {
    hurtPlayer();
    return;
  }
  bool vertical = abs(gapY) >= abs(gapX);
  int dx = vertical ? 0 : sign(gapX), dy = vertical ? sign(gapY) : 0;
  if (!canEnter(x + dx, y + dy, true)) {
    int side = random(2) ? 1 : -1;
    dx = vertical ? side : 0;
    dy = vertical ? 0 : side;
    if (!canEnter(x + dx, y + dy, true)) return;
  }
  moveEnemy(curCell, y * WIDTH + x, (y + dy) * WIDTH + (x + dx));
}

void moveEnemy(int cell, int from, int to) {
  tiles[cell][to] = tiles[cell][from];
  hp[cell][to] = hp[cell][from];
  lastFire[to] = lastFire[from];
  tiles[cell][from] = T_EMPTY;
}

// =====================================================================
// Moving walls
// =====================================================================
// 'x' and 'y' bounce off solid squares, other moving walls, and edges.
// 'X' and 'Y' pass through everything and only bounce off edges.
// Anything in the way gets pushed, or dies if it has nowhere to go.
void updateMovers() {
  if (millis() - lastMoverStep < MOVER_STEP_MS) return;
  lastMoverStep = millis();
  int cell = curCell;
  for (int i = 0; i < numMovers && !died && curCell == cell; i++) {
    if (movers[i].cell == cell) stepMover(movers[i]);
  }
}

void stepMover(Mover& m) {
  int x = m.x + m.dx, y = m.y + m.dy;
  bool here = (m.cell == curCell);        // is the player in this wall's cell?
  bool blocked = !inBounds(x, y);
  if (!blocked && !m.phases) {
    char t = tileAt(m.cell, x, y);
    blocked = (blocks(t) && !isEnemy(t)) || moverAt(m.cell, x, y);
  }
  if (!blocked && isEnemy(tileAt(m.cell, x, y))) {
    blocked = !pushEnemy(m.cell, x, y, m.dx, m.dy);
  }
  if (!blocked && here && ghostMode && ghostX == x && ghostY == y) killGhost();
  if (!blocked && here && posX == x && posY == y) {
    pushPlayer(m.dx, m.dy);
    if (died || curCell != m.cell) return;   // you died or got pushed out (and this wall reset)
  }
  if (blocked) {
    m.dx = -m.dx;
    m.dy = -m.dy;
  } else {
    m.x = x;
    m.y = y;
  }
}

// Returns false if the wall should bounce instead (silver enemies can't be crushed)
bool pushEnemy(int cell, int x, int y, int dx, int dy) {
  int from = y * WIDTH + x;
  int bx = x + dx, by = y + dy;
  bool roomBehind = inBounds(bx, by) && tileAt(cell, bx, by) == T_EMPTY && !moverAt(cell, bx, by)
                    && !(cell == curCell && bx == posX && by == posY);
  if (roomBehind) {
    moveEnemy(cell, from, by * WIDTH + bx);
    return true;
  }
  if (tiles[cell][from] == T_SILVER) return false;
  tiles[cell][from] = T_EMPTY;            // crushed
  PLAY(SND_DMG);
  return true;
}

// Pushes you one square, into the next room if you're at its edge, or crushes you
void pushPlayer(int dx, int dy) {
  int cell = curCell, x = posX + dx, y = posY + dy;
  if (!inBounds(x, y)) {
    cell = findCell(LEVEL[curCell].x + dx, LEVEL[curCell].y + dy);
    x = (x + WIDTH) % WIDTH;
    y = (y + HEIGHT) % HEIGHT;
  }
  if (cell < 0 || blocks(tileAt(cell, x, y)) || moverAt(cell, x, y)) die();
  else placePlayer(cell, x, y);
}

// =====================================================================
// Projectiles
// =====================================================================
void fireShot(int x, int y, int dx, int dy, int kind, int owner) {
  for (int i = 0; i < MAX_SHOTS; i++) {
    if (!shots[i].active) {
      shots[i] = { true, kind, x, y, dx, dy, owner };
      return;
    }
  }
}

void clearShots() {
  for (int i = 0; i < MAX_SHOTS; i++) shots[i].active = false;
}

// Shots stop at edges, solid squares, and moving walls. Yours damage enemies,
// and a silver enemy's own shot, reflected back, destroys it.
void moveShots() {
  for (int i = 0; i < MAX_SHOTS; i++) {
    Shot& s = shots[i];
    if (!s.active) continue;
    s.x += s.dx;
    s.y += s.dy;
    if (!inBounds(s.x, s.y)) {
      s.active = false;
      continue;
    }
    char& t = tileAt(curCell, s.x, s.y);
    if (!blocks(t) && !moverAt(curCell, s.x, s.y)) continue;
    s.active = false;
    if (s.kind == SHOT_ENEMY) continue;
    if (hasHealth(t)) {
      damageEnemy(s.x, s.y, SHOT_DAMAGE);
    } else if (t == T_SILVER && s.kind == SHOT_REFLECTED && s.owner == s.y * WIDTH + s.x) {
      t = T_EMPTY;
      PLAY(SND_SILVER_DIE);
    }
  }
  checkShotHits();
}

// Enemy shots kill your ghost, and hurt you unless you're shielded
void checkShotHits() {
  for (int i = 0; i < MAX_SHOTS && !died; i++) {
    Shot& s = shots[i];
    if (!s.active || s.kind != SHOT_ENEMY) continue;
    if (ghostMode && s.x == ghostX && s.y == ghostY) {
      s.active = false;
      killGhost();
    } else if (s.x == posX && s.y == posY) {
      s.active = false;
      hurtPlayer();
    }
  }
}

// =====================================================================
// Textures (updated every frame)
// =====================================================================
// Fire-style flicker: wander by up to 10 each tick, staying inside 1..39
int flickerStep(int level) {
  level += random(-10, 11);
  level = constrain(level, 0, 40);       // constrain() is a macro, so no random() inside it
  if (level == 0) level = 10;
  if (level == 40) level = 30;
  return level;
}

void updateTextures() {
  for (int i = 0; i < CELL_SIZE; i++) flicker[i] = flickerStep(flicker[i]);
  ghostFlicker = flickerStep(ghostFlicker);

  // Emerald: each square swaps between two shades every 0.5 to 1 second
  for (int i = 0; i < CELL_SIZE; i++) {
    if ((long)(millis() - emeraldFlipAt[i]) >= 0) {
      emeraldDark[i] = !emeraldDark[i];
      emeraldFlipAt[i] = millis() + random(EMERALD_MIN_MS, EMERALD_MAX_MS + 1);
    }
  }

  // Lightning: on bluish white, 60% chance to stay, 40% to flash another color.
  // While flashing it always changes: 60% to another flash color, 40% back to bluish white.
  if (lightningIdx == 0) {
    if (random(100) >= 60) lightningIdx = 1 + random(3);
  } else if (random(100) < 60) {
    lightningIdx = 1 + (lightningIdx + random(2)) % 3;   // one of the other two flashes
  } else {
    lightningIdx = 0;
  }

  // Emerald glint: every GLINT_EVERY_MS, sweep from the bottom-right corner
  // to the top-left, one diagonal every GLINT_STEP_MS
  if (glintDiag >= 0) {
    if (millis() - lastGlint >= GLINT_STEP_MS) {
      lastGlint = millis();
      glintDiag--;
    }
  } else if (millis() - lastGlint >= GLINT_EVERY_MS) {
    lastGlint = millis();
    glintDiag = (WIDTH - 1) + (HEIGHT - 1);
  }
}

// Scales a base color by a 0..40 brightness level
uint32_t dim(const uint8_t rgb[3], int level) {
  return RGB(rgb[0] * level / 40, rgb[1] * level / 40, rgb[2] * level / 40);
}

uint32_t fireColor(int x, int y) { return dim(FIRE_RGB, flicker[y * WIDTH + x]); }

uint32_t emeraldColor(int x, int y) {
  if (x + y == glintDiag) return COLOR_GLINT;
  return emeraldDark[y * WIDTH + x] ? COLOR_EMERALD_DARK : COLOR_EMERALD;
}

uint32_t lightningColor() { return LIGHTNING_COLORS[lightningIdx]; }

// The color of each map character
uint32_t tileColor(char t, int x, int y) {
  bool blinkOn = (millis() / 250) % 2;
  if (isDoor(t))   return COLOR_DOOR;
  if (isButton(t)) return blinkOn ? COLOR_DOOR : 0;
  switch (t) {
    case T_WALL:
    case T_SECRET:
    case T_LASER:
    case T_LASER_WAIT: return emeraldColor(x, y);
    case T_FIRE:     return fireColor(x, y);
    case T_ENEMY:    return COLOR_ENEMY;
    case T_CHASER:   return COLOR_CHASER;
    case T_SILVER:   return COLOR_SILVER;
    case T_KEY_DOOR: return COLOR_KEY;
    case T_KEY:      return blinkOn ? COLOR_KEY : 0;
    case T_POWERUP:  return blinkOn ? COLOR_POWERUP : 0;
    default:         return 0;
  }
}

// =====================================================================
// Drawing
// =====================================================================
int XY(int x, int y) {
  x = WIDTH - 1 - x;                      // screen is mounted rotated 180°
  y = HEIGHT - 1 - y;
  if (y % 2 == 1) return y * WIDTH + x;
  return y * WIDTH + (WIDTH - 1 - x);
}

// Sets a game pixel. While you're a ghost, everything but the ghost is darker.
void px(int x, int y, uint32_t c) {
  if (ghostMode) {
    uint8_t r = c >> 16, g = c >> 8, b = c;
    c = RGB(r * 3 / 5, g * 3 / 5, b * 3 / 5);
  }
  strip.setPixelColor(XY(x, y), c);
}

void drawGame() {
  // Just hit: black screen with your remaining health flashing
  unsigned long sinceHurt = millis() - hurtAt;
  if (sinceHurt < HURT_MS) {
    strip.clear();
    if ((sinceHurt / 60) % 2 == 0) drawGlyph('0' + playerHp, COLOR_WHITE);
    strip.show();
    return;
  }

  for (int y = 0; y < HEIGHT; y++) {
    for (int x = 0; x < WIDTH; x++) px(x, y, tileColor(tileAt(curCell, x, y), x, y));
  }
  for (int i = 0; i < numMovers; i++) {
    if (movers[i].cell == curCell) px(movers[i].x, movers[i].y, emeraldColor(movers[i].x, movers[i].y));
  }
  int swing = (millis() - meleeStart) / MELEE_FLASH_MS;
  if (meleeFlashing && swing < 4) {       // white swing, only over empty squares
    int x = posX + DIRS[swing][0], y = posY + DIRS[swing][1];
    if (inBounds(x, y) && tileAt(curCell, x, y) == T_EMPTY && !moverAt(curCell, x, y)) px(x, y, COLOR_WHITE);
  }
  for (int i = 0; i < MAX_SHOTS; i++) {
    Shot& s = shots[i];
    if (!s.active) continue;
    uint32_t c = (s.kind == SHOT_ENEMY) ? COLOR_ENEMY_SHOT
               : (s.kind == SHOT_LIGHTNING) ? lightningColor() : COLOR_PLAYER_SHOT;
    px(s.x, s.y, c);
  }
  uint32_t shield = hasLightning ? lightningColor() : COLOR_SHIELD;
  px(posX, posY, shielded ? shield : COLOR_PLAYER);
  if (ghostMode) strip.setPixelColor(XY(ghostX, ghostY), dim(GHOST_RGB, ghostFlicker));
  strip.show();
}

const Glyph* findGlyph(char c) {
  for (int i = 0; i < NUM_GLYPHS; i++) {
    if (FONT[i].c == c) return &FONT[i];
  }
  return nullptr;
}

// Draws one character in the middle of the screen
void drawGlyph(char c, uint32_t color) {
  const Glyph* g = findGlyph(c);
  if (!g) return;
  int w = strlen(g->rows[0]);
  int left = (WIDTH - w) / 2;
  for (int row = 0; row < 5; row++) {
    for (int col = 0; col < w; col++) {
      if (g->rows[row][col] == '#') strip.setPixelColor(XY(left + col, row + 2), color);
    }
  }
}

// =====================================================================
// Text screens: the title, power-up names, and the health counter
// =====================================================================
// Pauses the game and scrolls text until a button is pressed.
// thenHealth: that press shows your health counting up to max, and the next press returns.
void showText(const char* text, bool thenHealth) {
  textWidth = 0;
  for (const char* p = text; *p; p++) {
    const Glyph* g = findGlyph(*p);
    if (!g) continue;
    int w = strlen(g->rows[0]);
    for (int col = 0; col < w && textWidth < 127; col++) {
      uint8_t bits = 0;
      for (int row = 0; row < 5; row++) {
        if (g->rows[row][col] == '#') bits |= 1 << row;
      }
      textCols[textWidth++] = bits;
    }
    if (textWidth < 127) textCols[textWidth++] = 0;   // space between letters
  }
  screen = SCR_TEXT;
  textScroll = 0;
  textThenHealth = thenHealth;
  lastTextStep = millis();
  for (int i = 0; i < NUM_BUTTONS; i++) {             // ignore buttons already held
    if (held[i]) swallowRelease[i] = true;
    pending[i] = false;
  }
  bArmed = shielded = running = false;
  heldDir = -1;
}

void pressOnScreen(int button) {
  swallowRelease[button] = true;
  if (screen == SCR_TEXT && textThenHealth) {   // on to the health counter
    screen = SCR_HEALTH;
    shownHp = playerHp;
    lastTextStep = millis();
    return;
  }
  if (screen == SCR_HEALTH && shownHp < maxHp) return;   // still counting up
  screen = SCR_PLAY;
  clearShots();
  readyEnemies();
}

void updateScreen() {
  unsigned long now = millis();
  if (screen == SCR_TEXT && now - lastTextStep >= TEXT_SCROLL_MS) {
    lastTextStep = now;
    textScroll++;
  }
  if (screen == SCR_HEALTH && shownHp < maxHp && now - lastTextStep >= HEALTH_TICK_MS) {
    lastTextStep = now;
    playerHp = ++shownHp;
    PLAY(SND_TICK);
  }

  strip.clear();
  if (screen == SCR_HEALTH) {
    drawGlyph('0' + shownHp, COLOR_PLAYER);
  } else {
    // The text is followed by a screen-wide gap, so it scrolls fully off before repeating
    for (int x = 0; x < WIDTH; x++) {
      int col = (textScroll + x) % (textWidth + WIDTH) - WIDTH;
      if (col < 0) continue;
      for (int row = 0; row < 5; row++) {
        if (textCols[col] & (1 << row)) strip.setPixelColor(XY(x, row + 2), COLOR_PLAYER);
      }
    }
  }
  strip.show();
}

// =====================================================================
// Sound effects
// =====================================================================
// A new effect cuts off whatever effect was playing
void playSound(const Note* s, int len) {
  sound = s;
  soundLen = len;
  soundIndex = 0;
  startNote();
}

void startNote() {
  stopNoise();
  noTone(BUZZER_PIN);
  int freq = sound[soundIndex].freq;
  if (freq == NOISE) startNoise();
  else if (freq > 0) tone(BUZZER_PIN, freq);
  noteStart = millis();
}

void updateSound() {
  updateSong();
  if (sound == nullptr) return;
  if (millis() - noteStart >= (unsigned long)sound[soundIndex].ms) {
    soundIndex++;
    if (soundIndex < soundLen) {
      startNote();
    } else {
      sound = nullptr;
      resumeSong();
    }
  }
}

// =====================================================================
// Background song
// =====================================================================
// Keeps time even while an effect plays over it
void playSong(const Note* s, int len) {
  song = s;
  songLen = len;
  songIndex = 0;
  songNoteStart = millis();
  if (sound == nullptr) songNoteToBuzzer();
}

void updateSong() {
  if (song == nullptr) return;
  unsigned long now = millis();
  bool changed = false;
  while (now - songNoteStart >= (unsigned long)song[songIndex].ms) {
    songNoteStart += song[songIndex].ms;
    songIndex = (songIndex + 1) % songLen;
    changed = true;
  }
  if (changed && sound == nullptr) songNoteToBuzzer();
}

void songNoteToBuzzer() {
  stopNoise();
  noTone(BUZZER_PIN);
  int freq = song[songIndex].freq;
  if (freq == NOISE) startNoise();
  else if ((freq >> SONG_SHIFT) > 0) tone(BUZZER_PIN, freq >> SONG_SHIFT);
}

void resumeSong() {
  if (song != nullptr) {
    songNoteToBuzzer();
  } else {
    stopNoise();
    noTone(BUZZER_PIN);
  }
}

// =====================================================================
// White noise
// =====================================================================
// Sets the buzzer pin randomly high or low every NOISE_RATE_US
void IRAM_ATTR onNoiseTimer() {
  if (!noiseOn) return;
  noiseBits ^= noiseBits << 13;
  noiseBits ^= noiseBits >> 17;
  noiseBits ^= noiseBits << 5;
  gpio_set_level((gpio_num_t)BUZZER_PIN, noiseBits & 1);
}

void startNoise() {
  noTone(BUZZER_PIN);
  delay(1);                                // let tone() fully release the pin
  pinMode(BUZZER_PIN, OUTPUT);
  noiseOn = true;
}

void stopNoise() {
  if (!noiseOn) return;
  noiseOn = false;
  gpio_set_level((gpio_num_t)BUZZER_PIN, 0);
}
