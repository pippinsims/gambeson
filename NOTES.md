# Gambeson: project notes

What isn't obvious from the code: the hardware and wiring, how the code fits together, why things
are the way they are, what's still open, and how the work has been done. Written to pick the
project up in a new chat (or after a break) without losing anything. The colors have their own
notes, in `COLORS.md`.

## Starting a new chat

Upload a zip of the whole project folder (with this file in it), and ask Claude to:

1. Read `NOTES.md`, `COLORS.md`, and `tests/README.md`.
2. Run `python3 tests/run_all.py` before changing anything, so you both know it starts from "everything passes".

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

**The sketch** (`pixel_game/`): Arduino compiles every file in the folder, so never put anything
else in it (in particular, keep the old `dot_move.ino`, `pixel_screen.ino` and `screen_test.ino` out).

- `pixel_game.ino` runs the device: its own buttons (one more player, who joins with their first
  press), its screen and buzzer (showing that player, or the first browser player), and the WiFi.
- `pixel_config.h` holds pins, timings, tuning numbers, and every color. `level.h` holds what each
  map character means, how it looks (`TILE_LOOKS`), and every level (written by the Level Maker).
- **The game** talks to the rest of the sketch only through `game.h`, and touches no hardware.
  Its parts share `world.h`, which lists them and what each offers the others. Everything in them
  is in `namespace game`, so no name can clash with the ESP32's libraries.

| Part | What it does |
|---|---|
| `game.cpp` | `game.h`'s functions, each frame (a list of parts, run in order: `updateWorld`), and the world: levels, rooms waking and sleeping, spawning, gates, piles |
| `input.cpp` | buttons: moving, swinging, the shield, RUN, steering LIGHTNING |
| `player.cpp` | power-ups, moving (and the boss's locked room), getting hurt and dying, the shield, the ghost, the sword |
| `enemies.cpp` | `e E h H P p z Z`: their turns, aiming, H's silver shield, `p` spreading |
| `walls.cpp` | moving walls (`x y X Y`), and switch doors (`q Q`) |
| `hunter.cpp` | `b`: what it does, staying safe, its sweep, being hurt |
| `routes.cpp` | `b`'s routes: the level's entrances, and planning its way through them |
| `boss.cpp` | `B`: his room, his states, and what he spawns |
| `shots.cpp` | projectiles, straight and slanted, and line of sight |
| `lasers.cpp` | lasers: a whole line at once, warning first, then burning |
| `screens.cpp` | text screens, pictures, the health counter, letters, and sound |
| `draw.cpp` | what each player sees: colors, textures, rooms (and the night), screens, the scoreboard |

**Worlds.** A world is several levels (`LEVELS` in `level.h`), joined by gates `1` to `6`. Only the
level being played is in RAM; the game keeps room for the biggest of each thing any level has
(`LARGEST`, worked out when the sketch is built). Walking into a gate asks everyone whether to go;
once everyone agrees, everyone goes. Players start at a `u` (or `U`, which every gate into its level
leads to). `9`s and `8`s are each player's own: dying leaves a pile only you can see (your keys in
it are anyone's). If everyone dies, the level starts over from how you came into it.

**Who runs the game:** whichever machine makes the WiFi network runs the game, and every other
machine is a client.
- When the ESP32 turns on, it looks for "Gambeson Multiplayer Network" (password `pixelgame`) for
  up to 8 seconds. If it finds it, it joins as a client: its screen, buttons and buzzer play the
  host's game (`guest.cpp`). It connects to the network's gateway, port 8080 (a computer), then
  80 (another ESP32). If it doesn't, it makes the network and runs the game at http://192.168.4.1.
- Up to 6 players (`MAX_PLAYERS`) in all: browsers, ESP32s joining as guests, and the device's buttons.

**PlayOnComputer** (`.bat` on Windows, `.sh` on Linux and macOS) builds and runs the game on the
computer, at http://localhost:8080. It asks:
- **W:** phones on the same WiFi as the computer. Easiest: open the computer's WiFi address, for
  example `http://10.0.0.208:8080`.
- **H:** a hotspot the computer makes (needed for the ESP32 to join). On Windows that runs
  `simulator/hotspot.ps1`; on Linux, `nmcli`.
- The game window lists each address and the network it's for. Each address only works from a
  phone on that network: `192.168.137.1` is the Windows hotspot, `10.42.0.1` the Linux one.

**Phones:** the page turns sideways by itself on a touch screen, with A over an arrow pad on the
left and B over one on the right (each the size of the arrows' +). Both pads and the keyboard count
as one set of buttons, so pressing the same direction twice doesn't double up.

**The Level Maker** (`levelmaker/levelmaker.py`, built into `gLevelMaker.exe` by `build_exe.bat`)
edits `.level` files (a whole world each) and exports them into `level.h`, replacing only the part
between `// LEVELMAKER START` and `// LEVELMAKER END`. **After any change to level.h's own code,
re-export your level.** `levels/starter.level` is the starter level. It has:
- the world view (every level and the gates between them), and the Level menu (nightcloaked or not);
- the color preview, which reads the colors from the sketch and brightens them as the browser does;
- the test tool (builds and plays some cells right away, with a test player you choose);
- the memory meter (RAM and storage, calibrated from your real Arduino builds);
- zoom from 31% (fits 10 x 10 rooms in the window) to 100%. While you pinch, it stretches the
  picture and redraws once you stop, which fixed the lag at 31%.

## Why things are the way they are

**The shield**

- It takes 3 hits (`SHIELD_BREAK_HITS`), then breaks and knocks you back a square.
- Pushing an enemy costs a hit (you asked: otherwise pushing was free). So does pinning one that
  can't move, which also hides the shield and leaves you exposed.
- It fades with each hit, so you can tell "hidden" (full brightness) from "about to break".
- Anything from `b` breaks it in one hit (`b` was too easy to hold off).
- A raised shield starts with no hits, so with AEGIS, re-raising resets it. This loophole was
  noticed but left as is; you can change it.

**`H`**

- It raises its silver shield 3 swing steps after an attack (`GUARD_DELAY_STEPS`), so one hit
  always lands, even the front of a two-`8` sweep.
- Each turn, it steps, then shoots a quarter of a turn later.
- Ways to hurt it without taking damage (all tested): reflect its own shot; hit it from a corner
  with two `8`s; pin it with your shield; or use the 3-step window.

**`b`, the hunter**

- When you hit it, it backs off a square and shoots back. If it can't, it steps aside. If it's
  boxed in, it swings at once. Then it holds that spot for 0.4 s (`HUNTER_SWEEP_MS`) before
  charging. The result: you get exactly one hit, then must step away or shield.
- It charges at bullet speed, but its sweeps stay at least 0.4 s apart.
- It plans its whole route only when it needs to (entering a room, a new goal, a blocked exit,
  or once a second while other rooms are awake). Measured to be fast enough, so it doesn't use
  the ESP32's second core.
- A *confined* `b` (the boss's, or one he spawned) never leaves its room, only hunts who's in it,
  and doesn't keep its room awake on its own.

**`B`, the boss** (all in `boss.cpp`; his numbers are `BOSS_...` in `pixel_config.h`)

- 100 health. One per level at most, and never in level A: the build stops otherwise (except in
  the Level Maker's test builds, which put the level you're testing first), and so does the
  Level Maker's Export. Placing a second `B` moves him, like placing a second start.
- **His room is locked:** nobody in it can leave it until he's dead, by any way at all. Every way
  a player goes from square to square (walking, being pushed by a wall or a shield, being knocked
  back when your shield breaks) goes through `placePlayer()`, and that's where the lock is, so a
  new way of moving obeys it too. And while anyone is locked in, every gate in the level is a wall
  (everyone going through one would take them out). Dying isn't leaving: he starts over (below). If nobody's left in it, he starts over: full health, an `H` at his `B`,
  and the enemies he spawned are gone.
- **He has a body to match each state,** rather than code copying `H`, `h` and `b`: as an `H` or
  `h` he *is* that tile on the map (so he does exactly what they do), and as a `b` he's a real
  `b` (confined). Whatever would hurt that body hurts him, and nothing just removes it. In his
  own two states, his body is a tile of its own (`&` deadly, `*` firing lasers). His states, and
  how each begins, ends and looks, are one table: `BOSS_TURNS`.
- **His states:**
  - **GUARD:** an `H`, until he's taken 10 damage. He starts this way.
  - **DEATH:** 10 s. Hit him, or stand next to him, and you die, and he teleports. If someone's
    next to him as it begins, he teleports away first (you chose: nobody dies just for standing there).
  - **LASERS:** he can't be hurt, and fires 5 to 10 rounds of 3 to 7 lasers, each from a random
    edge across the room (straight or diagonal). Each round comes once the last is gone.
  - **SPAWN:** he's gone. He teleports to a safe square (bare floor, with bare floor next to it,
    off the room's border so a `p` can go anywhere around it), and spawns 4 enemies next to it:
    `e E p P h H` equally likely, `b` half as likely, and never two `b`s. When they're all
    destroyed, it's over. No safe square: a grid of lasers (every other row and column), then he
    tries again.
  - **SILVER:** an `h` in the middle of the room, for 10 s.
  - **HUNT:** a `b`, with the health he has left, until he dies (you gave it no end). Only once
    he's down to 15 health.
- **Choosing the next:** at random, never the one he's in. HUNT only at 15 health or less, and
  never straight after SPAWN. After SPAWN, 60% of the time it's SPAWN again; otherwise GUARD,
  DEATH, LASERS or SILVER, evenly (you chose).
- **"Next to"** means up, down, left or right, never diagonally (you said so). This is the same
  everywhere: his death touch, where he teleports to, safe squares, and fire's light at night.

**Lasers** (`lasers.cpp`): a straight line across a room (a row, a column, or a 1:1 diagonal).
It runs from where it starts until a wall (or a door, switch, gate or moving wall): living things
don't stop it, they're what it burns. Solid squares where it starts are skipped, so one fired
from the room's edge comes in through the outer wall. It warns 2 to 5 times (30 ms on, 30 ms off,
dimly), then burns at full brightness for 60 ms, hurting everything in it once every 12 ms (so 5
damage, even through your hurt flash). (`z` and `Z` are "laser walls", but fire ordinary shots.)

**Each level's walls** have their own colors: level A green, then blue, purple, yellow, red, and
round again. The Level Maker writes each level's into `level.h`, so a level keeps its colors
even in a test build, where it's first.

**Nightcloaked levels** (the Level Maker's Level menu): everything is a shade of night blue, as
bright as its brightest channel, except fire, enemies' shots and lasers. On fire and next to it,
it's a dark orange instead, a little brighter, so even bare floor there glows. See `COLORS.md`.

**`p` and `P`**

- `p` spreads 0 to 3 squares per turn, with equal odds (measured), at an `e`'s pace. It looks like
  purple fire (`#681fce`) with green glints (`#1fce2a`) from its corners.
- `P` shoots along the exact pixel line to you, at any slope, with line of sight along that line.
  Hit its shot while you're standing in its path, and it goes back along the line.

**Line of sight:** walls, enemies, moving walls, shields and `b` block every shooter's line of
sight, and fire doesn't.

## Open items

- **The ESP32's hotspot handing out addresses:** on the real ESP32, phones joined its network
  but got no address (169.254...): it went straight from looking for a network (with the WiFi
  turned off after) to making one. `startHotspot()` in hotspot.cpp now switches to hotspot mode
  first, and sets its address and the addresses it hands out (`HOTSPOT_IP`). Not yet confirmed
  on the hardware; if it fails, the Serial Monitor says so.
- **Real hardware:** only the hotspot starting has been tried on it so far. Check the WiFi speed, the screen's
  responsiveness with several players, and how the browser's brightness compares with the LEDs.
- **The boss's colors** (one for each state, in `pixel_config.h`) were picked to be told apart,
  and wait for your verdict. The new wall colors are close in hue to some players' colors (blue
  walls and player 1, purple and player 4, red and players 2, 3 and 5, yellow and players 3 and
  6): players are much brighter than walls, but you may want to change some.
- **`simulator/hotspot.ps1`:** never run on Windows. If it fails, it prints the manual steps, and
  the game runs anyway.
- **Real phones:** the layout is only tested in a browser imitating a phone. On your phone, the
  hotspot didn't work once (cause unknown; possibly the band, or Windows' "power saving"). Your
  home WiFi did.
- **An ESP32 joining a network:** tested only with a simulator acting as the ESP32.
- **The Windows icon cache** may keep showing the old `gLevelMaker.exe` icon after a rebuild.
- **The Level Maker's own test suite** (`tests/levelmaker`) is skipped: its stand-in tkinter is
  older than `levelmaker.py`. Its worlds are tested in `tests/world` instead.
- **Ideas mentioned, not done:**
  - Let the ESP32 join your home WiFi instead of the hotspot. It would need your WiFi details,
    and a way to find the host.
  - Simplify the phone's two arrow pads, once you've played with them.

## How the work has been done

- **Every change is tested**, and the tests are checked to fail on purpose: break the thing,
  confirm a test notices, put it back. `tests/run_all.py` must end with "Everything passed."
- **The C++ style** (checked by `tests/style/style_check.py`): every function at most 15 lines,
  with no comments inside it (explain it in the comment above), and its opening brace on the line
  under its header (unless it's one line). Small functions; then combine what's alike; and a
  small, uncommented function used once, that nothing else could use, can go back into its parent.
  No file reaches 1000 lines: split it where it falls into two ideas (like `routes.cpp`).
- **Explanations first:** what was found, what was changed and why, what wasn't tested, in plain language.
- **Each round ends with exactly which files changed,** and where they go.
- **Lessons from the past:**
  - **Names:** avoid file names that match ESP32 library files (like `network.h`, `config.h`
    or `client.h`). On Windows they collide.
  - **Windows differs from Linux** in paths (`\`), ports (it shares a busy port unless asked
    not to), permissions, and the browser opening by itself. Several test fixes came from that.
  - **Test isolation:** keep the tests away from your real setup (your calibration, your
    Arduino builds).
