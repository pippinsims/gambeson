// Settings shared by every part of the game: pins, the hotspot, timing, colors.
#pragma once
#include <Arduino.h>

// =====================================================================
// Hardware
// =====================================================================
#define LED_PIN    16
#define BUZZER_PIN 4
#define BRIGHTNESS 40
#define WIDTH      9
#define HEIGHT     9
#define CELL_SIZE  (WIDTH * HEIGHT)

// Which GPIO pin each button is wired to. The browser page uses this same order.
enum { UP, DOWN, LEFT, RIGHT, BTN_A, BTN_B, NUM_BUTTONS };
const int BUTTON_PINS[NUM_BUTTONS] = {14, 13, 26, 27, 33, 25};

// =====================================================================
// Hotspot
// =====================================================================
// 1 = the WiFi hotspot for browser players. 0 = device buttons only, which
// builds and uploads much faster (the WiFi library isn't compiled at all).
#define USE_HOTSPOT 1

#define HOTSPOT_NAME     "Gambeson Multiplayer Network"
#define HOTSPOT_PASSWORD "pixelgame"      // at least 8 characters
#define MAX_PLAYERS      6                // in all: browsers, ESP32s joining as guests, and the
                                          // device's own buttons all share these
#define MAX_CONNECTIONS  (MAX_PLAYERS + 1)   // one more, so whoever comes next is told the game is full

// =====================================================================
// Tuning
// =====================================================================
const unsigned long FRAME_MS       = 12;    // one "projectile tick": shots move 1 square
const unsigned long RUN_STEP_MS    = FRAME_MS * 2;  // running = half projectile speed
const unsigned long RUN_HOLD_MS    = 100;   // hold a direction this long to start running
const unsigned long RUN_ROOM_HOLD_MS = 2 * RUN_HOLD_MS;   // running into a new room: the wait before you run on
const unsigned long MOVER_STEP_MS  = 300;   // moving walls
const unsigned long ENEMY_FIRE_MS  = 800;   // red enemies shoot, chasers step
const unsigned long SILVER_FIRE_MS = 300;
const unsigned long LASER_FIRE_MS  = 1000;
const unsigned long HOLD_MS        = 250;   // hold B this long to shield
const unsigned long MELEE_FLASH_MS = 30;    // per square of the melee swing
const unsigned long BLINK_MS       = 250;   // how fast keys, buttons, and '9's blink
const unsigned long SWITCH_ON_MS   = 2 * BLINK_MS;   // a 'q' you hit stays on for one whole blink (on and off)
const unsigned long SWORD_BLINK_MS = 100;   // how fast '8's blink
const unsigned long HURT_MS        = 400;   // health flash (and safety time) after a hit
const unsigned long HURT_FLASH_MS  = 60;    // ...the health number blinks on and off this fast
const unsigned long TEXT_SCROLL_MS = 90;
const unsigned long HEALTH_TICK_MS = 400;
const unsigned long GLINT_EVERY_MS = 3000;  // time between emerald glints
const unsigned long GLINT_STEP_MS  = 50;    // how fast a glint crosses the screen
const unsigned long PINK_GLINT_MIN_MS = 1000;   // each corner starts its own glint across 'p'
const unsigned long PINK_GLINT_MAX_MS = 5000;   // somewhere in this many ms after its last one
const unsigned long EMERALD_MIN_MS = 500;   // emerald squares swap shades every
const unsigned long EMERALD_MAX_MS = 1000;  // 0.5 to 1 second
const unsigned long DEBOUNCE_MS    = 20;
const unsigned long GUARD_SHIELD_MS = 2000; // how long an H keeps its silver shield up after an attack
const int GUARD_DELAY_STEPS = 3;            // ...and how many swing steps it takes to get it up (time for one hit)
const unsigned long GUARD_SHOT_MS = ENEMY_FIRE_MS / 4;  // a red H shoots this long after each step
const unsigned long PINK_SPREAD_MS = ENEMY_FIRE_MS;   // how often each room's 'p' spreads (0 to 3 new squares)
const unsigned long HUNTER_STEP_MS   = ENEMY_FIRE_MS;      // b walking (as fast as a chaser)
const unsigned long HUNTER_SHOT_MS   = HUNTER_STEP_MS / 4; // ...and walking, it shoots this long after each step
const unsigned long HUNTER_CHARGE_MS = FRAME_MS;           // b charging, when you're close (bullet speed)
const unsigned long HUNTER_SWEEP_MS  = ENEMY_FIRE_MS / 2;  // the shortest time between b's sweeps
const unsigned long HUNTER_DASH_MS   = FRAME_MS;           // b crossing a moving wall's path (bullet speed)
const unsigned long HUNTER_WAIT_MS   = FRAME_MS;           // b's way blocked (or not safe yet): how soon it looks again
const unsigned long HUNTER_ROUTE_MS  = 1000;  // while someone else's room is awake, b re-plans this often
const unsigned long HUNTER_GUARD_MS  = HUNTER_SWEEP_MS;  // after your attack hurts b, your next this soon doesn't (it steps back, or blocks)
const int ENEMY_HP        = 3;
const int SHOT_DOOR_HP    = 3;              // 'o': how many of your shots break it
const int HUNTER_HP       = 7;
const int HUNTER_RANGE    = 4;              // b keeps this far away to shoot; any closer and it charges
const int HUNTER_KILL_COST = 1;             // how many steps b counts for killing an enemy in its way
const int HUNTER_LOOKAHEAD = 16;            // moving-wall steps b looks ahead: a whole back-and-forth trip
const int HUNTER_DODGE_RANGE = 3;           // how close your shot can get before b steps out of its way
const int HUNTER_REFLECT_CHANCE = 10;       // a shot it can't dodge: a 1 in this chance it bounces it back
const int MELEE_DAMAGE    = 2;              // to enemies
const int SHOT_DAMAGE     = 1;              // to enemies
const int PLAYER_DAMAGE   = 1;              // anything that hurts a player (except fire and moving walls)
const int START_HP        = 1;
const int MAX_HP          = 9;              // health is shown as one digit
const int MAX_GHOST_MOVES = 6;
const int SHIELD_BREAK_HITS = 3;            // hits your shield takes before it breaks and knocks you back
const int SHIELD_DAMAGE   = 1;              // to an enemy your shield is pointed at that can't be pushed
// The death screen's scoreboard: each '9' and '8' you're holding, plus every kill and
// death since you joined (kills: enemies and players you finished off)
const int SCORE_PER_NINE  = 3;
const int SCORE_PER_EIGHT = 2;
const int SCORE_PER_KILL  = 1;
const int SCORE_PER_DEATH = -1;

// =====================================================================
// Sound
// =====================================================================
const int NOISE         = -1;               // a "frequency" that means static
const int NOISE_RATE_US = 2000;             // higher = deeper static

// =====================================================================
// Colors. Which map character uses which color is in TILE_LOOKS in level.h.
// Gambeson Level Maker reads the RGB(...) values here for its color preview,
// and browsers get the fire and emerald colors here (they brighten those their own way).
// =====================================================================
constexpr uint32_t RGB(uint8_t r, uint8_t g, uint8_t b) { return ((uint32_t)r << 16) | ((uint32_t)g << 8) | b; }

// Each player's color, by join order. Everyone sees the same colors. (One for each of
// MAX_PLAYERS: the build stops if one is missing, instead of a player being black.)
const uint32_t PLAYER_COLORS[] = {
    RGB(0, 200, 255),     // player 1: light blue
    RGB(255, 140, 205),   // player 2: light pink (not green: the walls are green)
    RGB(255, 160, 60),    // player 3: light orange
    RGB(190, 120, 255),   // player 4: light purple
    RGB(255, 110, 110),   // player 5: light red
    RGB(200, 255, 80),    // player 6: light lime (yellow-green: far enough from the walls' blue-green)
};
static_assert(sizeof(PLAYER_COLORS) / sizeof(PLAYER_COLORS[0]) == MAX_PLAYERS, "Give each of MAX_PLAYERS a color in PLAYER_COLORS");
const uint32_t COLOR_SHIELD      = RGB(0, 0, 255);
const uint32_t COLOR_PLAYER_SHOT = RGB(0, 0, 255);
const uint32_t COLOR_ENEMY_SHOT  = RGB(255, 0, 255);
const uint32_t COLOR_ENEMY       = RGB(255, 0, 0);
const uint32_t COLOR_HUNTER      = RGB(230, 200, 60);    // 'b'
const uint32_t COLOR_ANGLER      = RGB(0x68, 0x1f, 0xce); // 'P' (#681fce)
const uint32_t COLOR_SILVER      = RGB(160, 160, 160);
const uint32_t COLOR_DOOR        = RGB(255, 180, 0);
const uint32_t COLOR_KEY         = RGB(255, 70, 0);     // keys, key doors, and 'o'
const uint32_t COLOR_GATE        = RGB(0, 255, 255);    // gates '1' to '6', and the frame while everyone decides on one: cyan
const uint32_t COLOR_SWITCH      = RGB(0, 255, 0);      // 'q' (blinking) and 'Q' (solid): green
const uint32_t COLOR_SWITCH_ON   = RGB(0, 0, 255);      // a 'q' that's on: blue
const uint32_t COLOR_POWERUP     = RGB(255, 0, 255);
const uint32_t COLOR_WHITE       = RGB(255, 255, 255);
const uint32_t COLOR_EMERALD      = RGB(0, 45, 10);     // walls
const uint32_t COLOR_EMERALD_DARK = RGB(0, 34, 8);      // the shimmer's darker shade
const uint32_t COLOR_GLINT        = RGB(35, 100, 50);   // just a bit lighter than emerald

const uint8_t FIRE_RGB[3]  = {255, 80, 0};
const uint8_t PINK_RGB[3]  = {0x68, 0x1f, 0xce};       // 'p': flickers like fire, in purple (#681fce)
const uint32_t COLOR_PINK_GLINT = RGB(0x1f, 0xce, 0x2a);   // the green glints that sweep across 'p' (#1fce2a)
const uint8_t GHOST_RGB[3] = {0, 60, 255};
const uint32_t LIGHTNING_COLORS[4] = {
    RGB(180, 200, 255),   // 0: bluish white (resting color)
    RGB(255, 180, 210),   // 1: pale pink
    RGB(255, 255, 255),   // 2: full white
    RGB(150, 190, 255),   // 3: pale blue
};
