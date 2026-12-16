# Gambeson: project notes

What isn't obvious from the code: the hardware and wiring, why things are the way they
are, what's still open, and how the work has been done. Written to pick the project up
in a new chat (or after a break) without losing anything.

## Starting a new chat

Upload a zip of the whole project folder (with this file in it), and ask Claude to:

1. Read `NOTES.md` and `tests/README.md`.
2. Run `python3 tests/run_all.py` before changing anything, so you both know it starts from "everything passes".

Put `tests/` and the `PlayOnComputer` files in the zip too: without them, a lot can't be tested.

Memory isn't turned on for this account, so nothing carries over between chats except what's in the zip.

## The hardware

Nothing has been built yet: everything so far has run in the simulator.

**Parts**

- **ESP32 dev board** (ESP32-WROOM-32, for example an ESP32-DevKitC-32E). In the Arduino IDE,
  choose the board **"ESP32 Dev Module"**, not "ESP32 WROOM-DA Module". The WROOM-DA setting
  routes GPIO 25 and 2 elsewhere, which broke the B button (25). Confirmed by you.
- **LED screen:** 81 WS2812B LEDs, cut as a 9 x 9 grid from a 100 LEDs/m strip (10 mm pitch,
  the tightest square grid available; 8.9 mm wasn't). For example the BTF-LIGHTING
  WS2812B1M100LB30, 1 m with 100 LEDs.
- **Level shifter:** SN74AHCT125N (3.3 V data from the ESP32 to 5 V for the strip).
- **330 ohm resistor** on the LED data line.
- **1000 uF capacitor** across the LED power, near where power reaches the strip.
- **0.1 uF capacitor** across the 74AHCT125's power pins.
- **Power:** Adafruit 5 V 4 A switching supply (product 1466, 5.5 x 2.1 mm barrel), with
  Adafruit's female DC barrel adapter with screw terminals (product 368).
- **Six buttons** (up, down, left, right, A, B), wired from the pin to ground (the code uses
  the ESP32's internal pull-ups, so a press reads LOW).
- **Passive piezo buzzer,** for example TDK PS1240P02BT, driven from one pin.

**Pins** (these live in `pixel_game/pixel_config.h`)

| What | GPIO |
|---|---|
| LED data (through the level shifter) | 16 |
| Buzzer | 4 |
| Up, down, left, right | 14, 13, 26, 27 |
| A, B | 33, 25 |

**Wiring**

- **Power:** the barrel jack's + goes to the 5 V rail, and its - to ground. The 1000 uF
  capacitor goes across 5 V and ground where the strip's power wires connect. 5 to 10 inches
  of wire to the first LED is fine; twist the pair.
- **The ESP32's power:** from USB *or* from 5 V into its 5V/VIN pin, never both at once.
  Its ground connects to the shared ground either way.
- **74AHCT125** (pin numbers on the chip):
  - pin 14 to 5 V, pin 7 to ground, with the 0.1 uF capacitor across them;
  - pin 1 (the first channel's enable) to ground, so the channel is always on;
  - pin 2 (its input) from GPIO 16;
  - pin 3 (its output) through the 330 ohm resistor to the strip's DIN;
  - the unused channels' inputs and enables, pins 4, 5, 9, 10, 12 and 13, to ground;
  - the unused outputs, pins 6, 8 and 11, left unconnected.
- **The strip** is wired at its start only, as one long chain, snaking row by row. `XY()` in
  `pixel_hardware.cpp` turns screen squares into positions on the chain, and it assumes the
  screen is **mounted rotated 180 degrees**. If the picture comes out upside down or mirrored
  once it's built, that function is the place to fix it.
- **The buzzer:** from GPIO 4 to ground. (An earlier two-pin push-pull design was dropped.)

**Brightness:** the LEDs run at `BRIGHTNESS 40` (out of 255).

## How it fits together

- **`pixel_game/`** is the Arduino sketch. Arduino compiles every file in the folder, so
  never put anything else in it. In particular, keep the old `dot_move.ino`, `pixel_screen.ino`
  and `screen_test.ino` out.
- **The game is in parts** (it was one 3,500-line game.cpp until this round). `game.cpp` is what
  the sketch calls (`game.h`), each frame, and the world (levels, rooms, spawning, gates, piles);
  `world.h` is what the parts share (types, state, and each part's functions that the others
  use), with a list of the parts at its top: `input.cpp`, `player.cpp`, `enemies.cpp`,
  `walls.cpp`, `hunter.cpp`, `shots.cpp`, `screens.cpp`, `draw.cpp`. Everything is in `namespace
  game`, so no name can clash with the ESP32's libraries, and `static` marks what only its own
  file uses. A new part needs a line in `tests/game/whole_game.h` (the tests' build says so if
  it's missing); PlayOnComputer and the tests build every `.cpp` in the folder, like Arduino.
- **What's shared, and what isn't:** only `game.cpp` uses `LEVELS` (so the level data is stored
  once), and the sounds and `PICKUPS` are `inline` (one copy each, however many files use them).
  `MAX_PILES` stays in game.cpp because the Level Maker reads it there.
- **Who runs the game:** whichever machine makes the WiFi network runs the game, and every
  other machine is a client.
  - When the ESP32 turns on, it looks for "Gambeson Multiplayer Network" (password
    `pixelgame`) for up to 8 seconds.
  - If it finds it, it joins as a client: its screen, buttons and buzzer play the host's
    game (`guest.cpp`). It connects to the network's gateway, port 8080 (a computer), then 80
    (another ESP32).
  - If it doesn't find it, it makes the network and runs the game at http://192.168.4.1.
- **Players:** up to 6 in all (`MAX_PLAYERS`, raised from 5 for your 6 testers): browsers,
  ESP32s joining as guests, and the host ESP32's own buttons share the slots. There's one
  more connection than players (`MAX_CONNECTIONS`), so whoever comes next is let in just long
  enough to be told "The game is full" (before, the page kept reconnecting).
  - RAM: each player costs about 1.2 KB of the ESP32's variables (532 bytes of player state,
    measured as 32-bit code, 339 of enemy timers for a room they keep awake, and about 350
    for their connection), out of about 63 KB free in your last build. Each connected phone
    also takes a few KB of the WiFi's own memory while playing. Not tested on hardware: whether
    the ESP32's WiFi keeps up sending screens to 6 phones.
  - Going higher: each player needs a color in `PLAYER_COLORS` (the build stops if one's
    missing), the scoreboard fits up to 9 (it closes up its rows and dots past 5), and the
    ESP32's hotspot takes at most 10 connections. The Level Maker's memory meter reads
    `MAX_PLAYERS` itself.
- **PlayOnComputer** (`.bat` on Windows, `.sh` on Linux and macOS) builds and runs the game
  on the computer, at http://localhost:8080. It asks:
  - **W:** phones on the same WiFi as the computer. Easiest: open the computer's WiFi
    address, for example `http://10.0.0.208:8080`.
  - **H:** a hotspot the computer makes (needed for the ESP32 to join). On Windows that runs
    `simulator/hotspot.ps1`; on Linux, `nmcli`. Windows' hotspot shares one of the computer's
    connections, so it needs one: the script turns WiFi on if it's off, waits for it to connect,
    and tries every connection Windows allows sharing (not only the "internet" one, which can be
    a VPN or WSL adapter). It writes what happened to `simulator/build/hotspot_log.txt`.
  - The game window lists each address with the network it's for: this computer's hotspot,
    the WiFi it's on, or the network its cable goes to, each by its connection's name. It
    leaves out what no phone can use (VirtualBox, Hyper-V, WSL, VPNs, Bluetooth, and 169.254
    "no address" addresses), and says so if the hotspot is up without its address. Each
    address only works from a phone on that network: `192.168.137.1` is the Windows hotspot,
    `10.42.0.1` the Linux one.
- **The Level Maker** (`levelmaker/levelmaker.py`, built into `gLevelMaker.exe` by
  `build_exe.bat`) edits `.level` files and exports them into `pixel_game/level.h`. Its test
  tool builds the game one file at a time (every `.cpp` in the sketch, then linking), so a
  popup at the top right can show each step and a progress bar. It only
  replaces the part between `// LEVELMAKER START` and `// LEVELMAKER END`. **After any change
  to level.h's own code, re-export your level.** `levels/starter.level` is the starter level.
  - A `.level` file holds a whole **world**: levels A, B, ... AA, AB (named by their order),
    with `level`, `cell`, `power`, `exit`, and `gate 1 A B` lines. Files from before levels open
    as level A; gate squares with no `exit` line get one (the first of their gate there).
    A `gate A 1 B 4` line (two different numbers, from one earlier version) is refused.
  - **Menus:** File (open, save, export) and View: the world view, and "Blocks in alphabetical
    order", which switches the toolbar between two layouts:
    - alphabetical (the default): each capital beside its lowercase letter, two pairs to a row
      (`SORTED_PAIRS_PER_ROW`: 1 gives exactly two columns, but 31 rows, taller than the window),
      then the digits. Letters and digits that aren't blocks yet are grayed out and do nothing.
    - the old order: TILES' order, two columns.
    The tools below them (delete, test, undo, preview, dark mode, world view) are the same in both.
  - **The world view** (View menu, toolbar button, Ctrl+W, or the label in the top left corner):
    each level is a square, joined to each level a gate number joins it to by lines through a
    bubble with the number: on each side, a line for each square of that gate in that level (up
    to 4, `LINES_PER_SIDE`). Click a level to edit it, drag it to move it, right-click it to
    delete it (not A). Going into the world view switches the tool to `n`; pick the test tool
    there, and clicking a level tests all of it. With one level, the corner says "Place a gate
    to add a level".
  - **Gates:** each gate number joins a level to one other, both ways, and two levels are joined
    by one number. A level can have any number of squares of a gate, and each leads to one square
    of that gate in the other level (its exit). Placing a gate:
    - its number doesn't join this level to anything yet: it asks which level, a new one (its
      gate in the middle of its first cell) or any it could join (its gate put in for you, near the
      middle of its start's cell and off the edges);
    - it does, and the other level has one square of it: it leads there, no question;
    - it has several: it asks which, in a popup with a little map of both levels: the gate's
      squares as dots, and arrows for where each leads (cyan from this level, gray from the
      other, thick for the one you're choosing). Click a dot in the other level to choose it.
      Right-click a gate to change where it leads (the same popup), or to go there.
    Removing a gate square (painting over it, clearing it, deleting its cell): squares in the other
    level that led to it lead to another one here instead (right-click them to choose). Removing
    the last one removes the gate's squares there too, and the number no longer joins them.
    Deleting a level removes the squares of its gates in other levels. There's never a gate that
    leads nowhere. Under each gate: the level it leads to.
  - One start (`u` or `U`) per level: placing another moves it.
  - `p` can't be placed on a cell's border (it never spreads there either).
  - **The test tool** tests the cells you pick (Shift+click several), or in the world view, a
    whole level (one at a time), together with the rooms their gates lead to in other levels (and
    those levels' `U` rooms), so you can go through gates and back. Gates leading anywhere else
    are walls in the test. Picked cells are forgotten when you change levels.
  - Notices (like what a removed gate changed elsewhere) stay on the status line until your next click.
  - **The capacity tab:** RAM counts each kind of thing from whichever level has the most of
    it (that's what the game keeps room for), plus every `9` and `8` in the world (see below);
    storage counts every level. "More fit" is for the level you're editing. It also says what a new
    level costs: its line in LEVELS, its first cell, and a gate square each way (189 bytes of
    storage; no RAM, unless it becomes the biggest level).
- **Levels in the game:** every level is compiled into `level.h` as constant data (flash, the
  "storage" bar). Only the level being played is copied into RAM, whose arrays are sized to
  the biggest level, worked out when the sketch is built (`LARGEST` in level.h). level.h's
  build also checks that every gate's far end leads back to it, and that rooms are in order.
- **Phones:** the page turns sideways by itself on a touch screen, with arrow pads on both
  sides: a big round A above the left pad, and a big round B above the right one, each as big
  as the pad's +. Both pads and the keyboard count as one set of
  buttons, so pressing the same direction twice doesn't double up.

## Why things are the way they are

**Letting go of B: one volley**

- Letting go of B fires every shot your power-ups give, together (`releaseB()`, from one
  list): BLAST's, and LIGHTNING's if B was held long enough for the shield (`shieldCharged()`:
  at once with AEGIS, otherwise `HOLD_MS`). The same rule raises the shield, so they can't
  disagree. Before, LIGHTNING depended on the shield still being up when you let go, so
  anything that lowered it (each running step does) left a lone BLAST.
- The two fly side by side at the same speed, LIGHTNING drawn on top: unsteered, it looks
  like one LIGHTNING doing 2 damage. Steer it, and the BLAST keeps going straight.

**C, the ghost**

- Hold A and B together. The shield comes up as usual (at once with AEGIS), and the ghost
  comes once both have been held `HOLD_MS` and the shield has been up a sword-swing tick
  (`MELEE_FLASH_MS`). So without AEGIS: shield at 250 ms, ghost about 30 ms later. With
  AEGIS: shield at once, ghost at 250 ms. One ghost per hold.
- Letting go of B after that fires nothing, and your shield stays up over your body while
  the ghost is out; it goes down when the ghost ends (unless you're holding B). Arrows move
  the ghost; A or B jumps you to it and swings.
- Only someone in ghost mode sees ghosts, and they see all of them.
- A ghost passes through `p` unharmed (spreading `p` doesn't catch it either), and always has
  RUN. Its moves turn you: jump to it, and you swing the way it last went. Jumping onto a `p`
  destroys it (your kill). It picks up one thing: your own '9's and '8's from your piles,
  even under a `p` that ate you (the keys wait for your body).
- Tapping A and B swings and shoots as always: A and B act the moment you press them now.
  (The old "A and B within 60 ms" combo, and its 60 ms wait on every press, are gone.)

**The shield**

- It takes 3 hits (`SHIELD_BREAK_HITS`), then breaks and knocks you back a square.
- Pushing an enemy costs a hit (you asked: otherwise pushing was free). So does pinning one
  that can't move, which also hides the shield and leaves you exposed.
- It fades with each hit, so you can tell "hidden" (full brightness) from "about to break".
- Anything from `b` breaks it in one hit (`b` was too easy to hold off).
- A raised shield starts with no hits, so with AEGIS, re-raising resets it. This loophole was
  noticed but left as is; you can change it.
- It pushes other players too, the same way: one square (into the next room off an edge, or
  into fire, which kills them), or if they're cornered, `PLAYER_DAMAGE` and the shield stays
  hidden. Either costs your shield a hit. A player with their own shield on them can't be
  pushed (shields stop shields), and nor can one paused on a text screen.

**The scoreboard**

- Your score: 3 for each '9' you're holding, 2 for each '8', 1 for each kill, and -1 for each
  death (`SCORE_PER_...` in pixel_config.h). Kills and deaths count since you joined, so they
  survive dying; the '9's and '8's are the ones you're holding.
- A kill is finishing off an enemy (`b` included) or a player: with your sword, your shots
  (reflected ones too), your shield, or by jumping your ghost onto a `p`. Every damage call
  says who did it (a player, or `NOBODY`): moving walls, fire, other enemies, and pushing
  someone into fire give nobody a kill.

**Dying and leaving, in multiplayer** (alone, dying starts the level over: see Levels and gates)

- Dying leaves a pile where you died (or on the nearest free square): your keys, which anyone
  can pick up, and your '9's and '8's, which only you can see and pick up, so you don't have to
  collect them all again. Someone else picking it up takes just the keys.
- Leaving the game leaves only your keys. Your '9's and '8's go with you, including any
  waiting in your piles, so whoever gets your player number next doesn't find them.
- There's room for 32 piles at once (`MAX_PILES`), in every level together; past that, the
  oldest makes way. A pile stays in its level while you're elsewhere.
- Walking into fire, your pile goes on the square you came from. And `nearestFreeSquare()`
  walks outward from where you were (never through a wall or fire), so a pile is always
  somewhere you can get to.

**`H`**

- It raises its silver shield 3 swing steps after an attack (`GUARD_DELAY_STEPS`), so one
  hit always lands, even the front of a two-`8` sweep.
- Each turn, it steps, then shoots a quarter of a turn later.
- Ways to hurt it without taking damage (all tested): reflect its own shot; hit it from a
  corner with two `8`s; pin it with your shield; or use the 3-step window.

**`b`, the hunter**

- When you hit it, it backs off a square and shoots back. If it can't, it steps aside. Then it
  holds that spot for 0.4 s (`HUNTER_SWEEP_MS`) before charging. The result: you get exactly
  one hit, then must step away or shield.
- Backing off and stepping aside never take it out of its room (you could drive it out and
  back in by spamming BLAST). With nowhere to go, it rushes you: it swings at once if it's
  boxed in, then charges at bullet speed however far you are, taking any more hits (it
  only steps aside now, never back), until it's out of your line of fire or reaches you
  and sweeps.
- It charges at bullet speed, but its sweeps stay at least 0.4 s apart.
- Surviving comes before attacking. One check, `hunterSafe()`, says whether a square is safe
  for a while: no moving wall, none of your shots (`shotComing()`, which follows slanted
  shots too), and, for a square it would move onto, no sword swing still landing there
  (`swordComing()`). Every step, dodge, back-off and escape uses it, and so does its sweep
  (`trySweep()`, the only way a sweep starts). Stepping in next to you to attack, that square
  must stay safe through the sweep too. It waits for the way to clear instead.
- Two deliberate exceptions: it doesn't dodge a swing aimed at the square it's already on
  (you still get your one hit), and while rushing you it ignores your shots (it takes them
  and keeps coming, as asked: otherwise it would stall in a corridor being shot).
- Its sweep starts on the side it's swinging at (you, your shield, or an enemy in its way),
  lands there the instant it starts, and it swings as it arrives next to you: no downtime,
  and it lands before you can swing back.
- You can't wear it down by attacking very fast: after your attack hurts it, your next one
  within `HUNTER_GUARD_MS` (0.4 s, the gap between its own sweeps) doesn't. It steps back if it
  can (not while rushing), and otherwise blocks it (the shield-hit sound). Hits in the same
  instant are one attack (a BLAST and LIGHTNING together both count), and other players'
  attacks count as usual.
- How it can be killed, and what it costs you: `tests/game/hunter_kills.cpp` plays each way
  out (see tests/README.md). Last measured (7 health): trading sword hits, 1.6 s for 4 of your
  health; BLAST, 2.6 s for 7; volleys, 2.7 s for 7; sword + BLAST, 2.7 s for 7; pinning it with
  an AEGIS shield, 3.7 s for 6. It wins first blood every time now. It survives a sword-only
  player backed into a corner (it shoots from range), reflecting alone (it dodges), BLAST from a
  corner (it dodges, forever: nobody gets hurt), and moving walls.
- Its routes go through doorways: each run of side-by-side open squares on a shared edge is
  one doorway (`Entrance`: a room, a side, and its first and last square), counted from each
  side, so a fully open edge is 2. It crosses anywhere along one (`canCross()`), not only at
  its middle, so a closed door or someone in one square doesn't block a wide doorway. Each
  costs 16 bytes (the meter rounds it to 20). Your 68-room idea1 level went from 1,120
  doorway squares (22 KB) to 224 doorways (4.5 KB). Planning is a search from doorway to
  doorway: each one it tries searches that whole room, then looks through every doorway in
  the level for the ones in that room. Could be cheaper: keep each room's doorways in a list.
- It never stands diagonally next to someone whose sword reaches the corners (two or more `8`s):
  there you can hit it, but its sweep (the four squares beside it) can't reach you. Its routes go
  round your corners, `hunterSafe()` counts them as unsafe (so it never steps, dodges, backs off,
  or steps aside onto one, nor sweeps from one), and if it finds itself on one (you moved), it
  leaves at once: on to your side if its way goes there, otherwise away from you. One function
  says which squares those are, `cornerSword()`. This may change what `tests/game/hunter_kills.cpp`
  measures for sword fighting: run it again.
- An open `Q` could close on it any moment, so it only ever dashes through one
  (`hunterSafe()` says an open `Q` is safe for a dash and no longer), and if it's in one, it
  gets out at once, on along its way if it can.
- It plans its whole route only when it needs to (entering a room, a new goal, a blocked
  exit, or once a second while other rooms are awake). Measured to be fast enough, so it
  doesn't use the ESP32's second core.

**`p` and `P`**

- `p` spreads 0 to 3 squares per turn, with equal odds (measured), at an `e`'s pace. It
  looks like purple fire (`#681fce`) with green glints (`#1fce2a`) from its corners.
- `P` shoots along the exact pixel line to you, at any slope, with line of sight along that
  line. Hit its shot while you're standing in its path, and it goes back along the line.

**Time in the game** (`since()` and `due()`, in world.h): every timer holds a `millis()` time, read one of two ways. `since(t)` is
how long ago `t` was, for when something happened (`pressedAt`, `hurtAt`, a swing's `start`).
`due(t)` is whether `t` has come, for when something will happen (`nextStep`, `nextFrame`).
Both keep working when `millis()` wraps round to 0 (every 49.7 days); comparing two times with
`<` or `>` doesn't, so compare `since()`s instead.

**Shared pieces of the game** (use these rather than writing the same thing again):
`Swing` and `landSquares()` are a melee attack landing one square at a time (your sword, `b`'s
sweep); `Glint` and `stepGlint()` are a diagonal crossing the screen (emerald, and `p`'s four);
`ENEMY_TURNS` is how often each enemy acts and what it does (a new enemy is one line);
`Bits<N>` is a list of yes-or-no answers, one bit each;
`nextSquare()` is one step that way, into the next room off an edge (players, `b`, pushes);
`bareFloor()` is where an enemy may step or be pushed; `nearestFreeSquare()` is where players
join and piles land (by walking); `enterLevel()` is everything that happens coming into a level;
`damageTile()` hurts whatever has health on a square (enemies and `o`); `ItemSet` (a `Bits`) is a
set of `9`s and `8`s; `silverNow()` is an enemy nothing can push or hurt right now; `shove()`
is what a shield does to whatever it's pointed at; `inSight()` is every shooter's line of sight,
straight or slanted; `linedUp()` and `fireWays()` are who's lined up with a square and a shot each
way (`e`, `h`, `H`, `b`, `z`); `shotAhead()` is where a shot will be (b dodging, reflecting `P`'s
shots); `scaled()` dims a color (fire, ghost mode, a worn shield); `removeEnemy()` is an enemy
killed, crushed or swept away; `play()` and `playIn()` play a sound to one player, or a room;
`findPlayer(test)` is the first player who passes a test (who's on a square, whose shield is
there, anyone in a room...); `putAt()` puts a player or a `b` on a square; `beside()` is the
square next to one, that way; `showTitle()` is the title or death screen; `moveOrTurn()` is a
moving wall (or `b`'s copy of one) going on or turning back; `drawColumn()` draws one column of
a letter (text screens and the health number).
Named delays: `HUNTER_SHOT_MS` and `GUARD_SHOT_MS` (how long after a step `b` and a red `H`
shoot), and `HUNTER_WAIT_MS` (how soon a blocked `b` looks again: it used to share
`HUNTER_DASH_MS`). Each was written out in several places before.

**Levels and gates**

- Walking into a gate asks everyone (players in the world, and the dead) whether to go: each
  sees a cyan frame with dots for who's going, and any button changes their mind. The one who
  walked in starts out going, so alone you go straight through. Nobody going: play resumes.
  Everyone going: all go to the gate it's joined to. The world waits meanwhile. Anyone on the
  title screen is asked once they leave it.
- Each gate number joins two levels, both ways (`gates[]` in `Level`), and two levels are joined
  by one number. A level can have any number of squares of a gate, each with its own `GateExit`:
  the square of that gate in the other level it leads to. level.h's build checks all of that.
- A level is loaded fresh each time you enter it: doors closed, enemies back, `9`s and `8`s
  back except the ones each player already took.
- What travels: what you're carrying, and your keys. Piles stay in their level.
- **Spawning:** at the gate square you came in by, until someone finds the room with the `u`; then
  at the `u`. A `U` overrides that: you spawn there, and every gate into its level leads there.
- **Everyone dies:** the level starts over from where you came in (`restartLevel()`), everyone
  with what they had when they entered (their `Kit`), at full health. Piles from earlier visits
  stay. The whole game only starts over (level A, nothing) when everyone has left.
- **Why RAM counts every `9` and `8` in the world:** each player remembers which ones they've
  taken, in every level (so they don't come back when you return to a level), as one bit
  each. There are 4 such lists per player (taken, carrying, and both as they were when you
  entered the level), and every pile has one too (piles can hold `9`s and `8`s from any level).
  So each `9` or `8` costs about 7 bytes of RAM (4 x 6 players + 32 piles = 56 bits), whichever
  level it's in. Could be cheaper: piles listing their items instead (most hold a few) would
  make it about 3 bytes.

**`o`, `q`, and `Q`**

- `o` looks exactly like a key door. 3 of your shots (`SHOT_DOOR_HP`) break it for good (until
  its level is loaded again). Swords and enemy shots don't.
- `q`: your sword or shots turn it blue for one whole blink (`SWITCH_ON_MS`, 500 ms). While
  every `q` in a cell is blue, its `Q`s open. When one goes off, they close at once, killing
  anyone (or any `b`) in them (`crushIn()`). Only a moving wall holds one open, until it moves
  on. Like the yellow doors and buttons, a `Q` with no `q` (it never opens) and a `q` with no
  `Q` are both allowed.

**Line of sight:** walls, enemies, moving walls and `b` block every shooter's line of sight;
fire and shields don't. So `e`, `h`, `H`, `P`, `b` (and the lasers) shoot at a raised shield,
on you or held out, to break it, and the shield stops the shots.

**RUN:** going into another room pauses running for the usual wait (`RUN_HOLD_MS`): keep
holding and you run on, or let go in the meantime to stop there. A text screen (a '9's
name, the sword picture) stops it: press the direction again to run on. (The text-screen case was a
bug: the held direction was noted after the step, so the pause couldn't cancel it, and
the release was swallowed by the text screen, so you ran on by yourself.)

**Colors**

- Player 2 is light pink, `(255, 140, 205)`: it was green, the same as the walls, then a
  darker pink that looked like the '9's. A test checks that every player's color is at least
  40 degrees of hue from the walls'. `COLORS.md` (kept in the Claude project) has every color
  and its history.

- The browser brightens LED colors so they look the way the LEDs do. It brightens each
  color *as a whole*, to keep its hue.
- Two exceptions are deliberate, both brightened channel by channel (`channelGlow()`):
  - Fire, which gives the yellow-orange flames you preferred.
  - Emerald, which you could no longer see the shades of: this is how it looked before
    vivid brightening. (Browser-only `SCREEN_` emeralds existed for a while; they're gone.)

**Level Maker zoom:** 31% (fits 10 x 10 rooms in the window) to 100%. While you pinch, it
stretches the picture and redraws once you stop, which fixed the lag at 31%.

## Open items

- **Real hardware:** nothing is tested on it yet. Check the WiFi speed, the screen's
  responsiveness with several players, and how the browser's brightness compares with the LEDs.
- **The Windows hotspot: dropped, by your choice.** On your Windows computer (build 26300) it
  never worked. First, `192.168.137.1` sat on the wired Ethernet connection, so phones got
  no address. Then Windows' hotspot service timed out starting (`0x800705B4`). Use Linux
  for the hotspot, the ESP32 hosting, or phones on the same WiFi as the computer.
  `hotspot.ps1` stays as it is (it reports what happened in
  `simulator/build/hotspot_log.txt`), in case it's ever worth trying again.
- **Real phones:** the layout is only tested in a browser imitating a phone. On your phone,
  the hotspot didn't work once (cause unknown; possibly the band, or Windows' "power saving").
  Your home WiFi did.
- **An ESP32 joining a network:** tested only with a simulator acting as the ESP32.
- **The Windows icon cache** may keep showing the old `gLevelMaker.exe` icon after a rebuild.
- **Gate cyan `(0, 255, 255)` is close to player 1's light blue `(0, 200, 255)`:** check on the LEDs.
- **The Level Maker's old suite** (`tests/levelmaker/`) is skipped by run_all.py: its stand-in
  tkinter is older than `levelmaker.py` and stops at the first menu. `tests/world/` tests the Level
  Maker's worlds, export and window meanwhile, with its own newer stand-in. Bring them together
  when we work on the Level Maker.
- **`tests/` is bigger than it needs to be:** two Arduino stand-ins (`game/include`, `world`), two
  tkinter stand-ins, and `__pycache__` folders.
- **Ideas mentioned, not done:**
  - Let the ESP32 join your home WiFi instead of the hotspot. It would need your WiFi
    details, and a way to find the host.
  - Simplify the phone's two arrow pads, once you've played with them.

## How the work has been done

- **Every change is tested**, and the tests are checked to fail on purpose: break the thing,
  confirm a test notices, put it back. `tests/run_all.py` must end with "Everything passed."
- **Explanations first:** what was found, what was changed and why, what wasn't tested,
  in plain language.
- **Each round ends with exactly which files changed,** and where they go.
- **Indentation:** 4 spaces, in every language (the Level Maker's export writes 4 too).
- **Your style** (in every C++ file of the sketch; `tests/style/style_check.py` checks the first three,
  and run_all.py runs it):
  - Small functions: at most 15 lines inside the braces (most are under 10). Break a function up
    rather than let it grow.
  - No comments inside functions. A function's comment goes above it, and says what isn't obvious
    from its name and its code. Something truly odd can say so there too.
  - A function's opening brace goes on the line under its header, unless the whole function is
    one line: `int f(int x) { return x; }`.
  - A loop or `if` with one statement goes without braces, on one line, and they can combine:
    `for (...) if (...) thing;`. Only where it doesn't change the logic (watch out for `else`).
  - After breaking things down, look again for pieces that now do the same thing, and combine them.
  - Not done yet: the browser page's JavaScript in `web_page.h` (the style check skips it).
- **No luck in tests:** a check that depends on a random roll sets `testDice` (see
  tests/README.md). After changing tests, try a few hundred seeds.
- **Lessons from the past:**
  - **Names:** avoid file names that match ESP32 library files (like `network.h`, `config.h`
    or `client.h`). On Windows they collide.
  - **Windows differs from Linux** in paths (`\`), ports (it shares a busy port unless asked
    not to), permissions, and the browser opening by itself. Several test fixes came from that.
  - **Test isolation:** keep the tests away from your real setup (your calibration, your
    Arduino builds).
