# Gambeson: colors, and how the browser shows them

Every color in the game, how each animated look works, how the browser brightens colors (and why
it changed), and the history of the color choices. The values come from the code; the "on screen"
ones were worked out with the browser's own formulas (the Level Maker's preview uses the same).

## Where colors live

- **`pixel_game/pixel_config.h`:** every color, as `RGB(r, g, b)` (0 to 255 each), plus a few
  base colors as 3-number arrays (`FIRE_RGB`, `PINK_RGB`, `GHOST_RGB`), and the walls' colors
  (`WALL_COLORS`, one set for each `WallColor`). Hex like `0x68` works too, and the Level Maker
  reads both.
- **`pixel_game/level.h`, `TILE_LOOKS`:** which look each map character has (solid, blinking,
  fire, emerald, pink) and its color. Each level's `walls` (its wall colors) and `nightcloaked`.
- **`pixel_game/boss.cpp`, `BOSS_TURNS`:** how the boss looks in each of his states.
- **`pixel_game/draw.cpp`:** the textures, and the night (`cloaked()`).
- **`pixel_game/web_page.h`:** how the browser brightens colors for the screen (`GLOW`, `vivid()`,
  `channelGlow()`, and which colors get which).
- **`levelmaker/levelmaker.py`:** reads all of the above for its color preview, and brightens
  colors exactly the way the browser does.
- **On the LEDs,** everything is also scaled by `BRIGHTNESS 40` (out of 255) in pixel_config.h.

## The colors now

"On screen" is what the browser draws (`GLOW` 0.2): vivid, unless it says otherwise.

**Players** (by when they joined)

| Name | LED value | On screen | |
|---|---|---|---|
| `PLAYER_COLORS[0]` | `(0, 200, 255)` `#00c8ff` | `#00c8ff` | player 1, light blue (also where players start, `u` and `U`) |
| `PLAYER_COLORS[1]` | `(255, 140, 205)` `#ff8ccd` | `#ff8ccd` | player 2, light pink (not green: green walls) |
| `PLAYER_COLORS[2]` | `(255, 160, 60)` `#ffa03c` | `#ffa03c` | player 3, light orange |
| `PLAYER_COLORS[3]` | `(190, 120, 255)` `#be78ff` | `#be78ff` | player 4, light purple |
| `PLAYER_COLORS[4]` | `(255, 110, 110)` `#ff6e6e` | `#ff6e6e` | player 5, light red |
| `PLAYER_COLORS[5]` | `(200, 255, 80)` `#c8ff50` | `#c8ff50` | player 6, light lime |

**Everything else, solid and blinking**

| Name | LED value | On screen | What it's for |
|---|---|---|---|
| `COLOR_SHIELD` | `(0, 0, 255)` `#0000ff` | `#0000ff` | your shield (fades with each hit) |
| `COLOR_PLAYER_SHOT` | `(0, 0, 255)` `#0000ff` | `#0000ff` | your shots, and shots you've reflected |
| `COLOR_ENEMY_SHOT` | `(255, 0, 255)` `#ff00ff` | `#ff00ff` | enemies' shots (all of them, `P`'s and `b`'s too) |
| `COLOR_ENEMY` | `(255, 0, 0)` `#ff0000` | `#ff0000` | `e`, `E`, and red `H` |
| `COLOR_HUNTER` | `(230, 200, 60)` `#e6c83c` | `#fad941` | `b`, pale gold |
| `COLOR_ANGLER` | `(104, 31, 206)` `#681fce` | `#7b25f4` | `P`, solid purple |
| `COLOR_SILVER` | `(160, 160, 160)` `#a0a0a0` | `#e8e8e8` | `h`, and `H` (and the boss as one) with its shield up |
| `COLOR_DOOR` | `(255, 180, 0)` `#ffb400` | `#ffb400` | doors `I`-`M` (solid), and their buttons `i`-`m` (blinking) |
| `COLOR_KEY` | `(255, 70, 0)` `#ff4600` | `#ff4600` | keys `d` (blinking), key doors `D` and shot doors `o` (solid) |
| `COLOR_GATE` | `(0, 255, 255)` `#00ffff` | `#00ffff` | gates `1`-`6`, and the gate screen's frame |
| `COLOR_SWITCH` | `(0, 255, 0)` `#00ff00` | `#00ff00` | switches `q` (blinking) and switch doors `Q` (solid) |
| `COLOR_SWITCH_ON` | `(0, 0, 255)` `#0000ff` | `#0000ff` | a `q` that's on |
| `COLOR_POWERUP` | `(255, 0, 255)` `#ff00ff` | `#ff00ff` | `9` (blinking) |
| `COLOR_WHITE` | `(255, 255, 255)` `#ffffff` | `#ffffff` | `8` (fast blinking), the sword's swing, the health number, text |
| `COLOR_LASER` | `(255, 0, 120)` `#ff0078` | `#ff0078` | lasers (warning: a fifth as bright, `#b90057` on screen), and the boss firing them |

**The boss, by state** (one color each; for you to judge)

| State | Name | LED value | On screen | Look |
|---|---|---|---|---|
| GUARD (an `H`) | `COLOR_BOSS_GUARD` | `(160, 0, 0)` `#a00000` | `#e80000` | solid, a darker red than other enemies (silver while his shield is up) |
| DEATH | `COLOR_BOSS_DEATH` | `(255, 255, 0)` `#ffff00` | `#ffff00` | yellow, blinking fast |
| LASERS | `COLOR_LASER` | `(255, 0, 120)` `#ff0078` | `#ff0078` | solid, the color of his lasers |
| SPAWN | | | | not shown: he's gone |
| SILVER (an `h`) | `COLOR_BOSS_SILVER` | `(200, 255, 255)` `#c8ffff` | `#c8ffff` | solid, icy white |
| HUNT (a `b`) | `COLOR_BOSS_HUNT` | `(255, 120, 0)` `#ff7800` | `#ff7800` | solid, orange |

In the Level Maker, `B` shows in `COLOR_BOSS_GUARD` (he starts as an `H`).

**Walls** (`w s z Z` and the moving walls `x y X Y`): each level's own (`WALL_COLORS`). The Level
Maker gives them out in order, level A first, and round again. The browser brightens walls
channel by channel (see below), which is why the green ones look blue-green.

| `WallColor` | base | darker shade (75%) | glint | on screen (base, dark, glint) |
|---|---|---|---|---|
| `WALLS_GREEN` (A, F, ...) | `(0, 45, 10)` | `(0, 34, 8)` | `(35, 100, 50)` | `#00b485`, `#00aa80`, `#abd3b8` |
| `WALLS_BLUE` (B, G, ...) | `(0, 10, 45)` | `(0, 8, 34)` | `(35, 50, 100)` | `#0085b4`, `#0080aa`, `#abb8d3` |
| `WALLS_PURPLE` (C, H, ...) | `(20, 0, 45)` | `(15, 0, 34)` | `(80, 35, 100)` | `#9900b4`, `#9100aa`, `#caabd3` |
| `WALLS_YELLOW` (D, I, ...) | `(45, 35, 0)` | `(34, 26, 0)` | `(100, 90, 35)` | `#b4ab00`, `#aaa200`, `#d3cfab` |
| `WALLS_RED` (E, J, ...) | `(45, 0, 0)` | `(34, 0, 0)` | `(100, 35, 35)` | `#b40000`, `#aa0000`, `#d3abab` |

Some players' colors are close in hue to some walls (blue and player 1, purple and player 4,
red and players 2, 3 and 5, yellow and players 3 and 6). Players are far brighter, on the LEDs and
on screen. A test checks that no player is close to the green walls.

**Animated** (the "on screen" value shown is for a middle flicker level, or the color itself)

| Name | LED value | On screen | What it's for |
|---|---|---|---|
| `FIRE_RGB` | `(255, 80, 0)` `#ff5000` | `#deb000` | fire `f`: flickers at 1/40 to 39/40 of this (channel by channel) |
| `PINK_RGB` | `(104, 31, 206)` `#681fce` | `#6c1fd5` | `p`'s purple fire: flickers the same way |
| `COLOR_PINK_GLINT` | `(31, 206, 42)` `#1fce2a` | `#25f432` | the green glints across `p` |
| `GHOST_RGB` | `(0, 60, 255)` `#003cff` | `#003cff` | ghost-mode fire: flickers the same way |

**Lightning** (your shots and shield with LIGHTNING cycle through these)

| Name | LED value | |
|---|---|---|
| `LIGHTNING_COLORS[0]` | `(180, 200, 255)` `#b4c8ff` | bluish white (its resting color) |
| `LIGHTNING_COLORS[1]` | `(255, 180, 210)` `#ffb4d2` | pale pink |
| `LIGHTNING_COLORS[2]` | `(255, 255, 255)` `#ffffff` | full white |
| `LIGHTNING_COLORS[3]` | `(150, 190, 255)` `#96beff` | pale blue |

**Nightcloaked levels**

| Name | LED value | On screen | |
|---|---|---|---|
| `COLOR_NIGHT` | `(30, 60, 255)` `#1e3cff` | `#1e3cff` | everything's shade by night (a green wall: `#1428b4`) |
| `COLOR_FIRELIGHT` | `(140, 50, 0)` `#8c3200` | `#e25100` | everything's shade on and next to fire (bare floor there: `#ae3c00`) |
| `NIGHT_FIRE_GLOW` | `70` | | how much brighter things are by fire (0 to 255) |

## How the animated looks work

- **Blinking:** keys, door buttons, switches and `9`s switch on and off every `BLINK_MS` (250 ms).
  `8`s, and the boss in DEATH, switch every `SWORD_BLINK_MS` (100 ms).
- **Fire flicker** (fire `f`, `p`'s purple fire, ghost fire): every square has its own brightness
  level, from 0 to 40, which wanders by up to 10 each frame (every 12 ms). If it hits 0 it jumps
  to 10, and if it hits 40 it jumps to 30, so it stays between 1 and 39. The color shown is the
  base color times level/40 (`dim()` in draw.cpp).
- **Wall shimmer:** each wall square swaps between its level's base color and darker shade on its
  own, every 0.5 to 1 second.
- **Wall glint:** every `GLINT_EVERY_MS` (3 s), a diagonal of the level's glint color sweeps from
  the bottom-right corner to the top-left, one diagonal every `GLINT_STEP_MS` (50 ms), across 17
  diagonals.
- **`p`'s glints:** each of the four corners sends its own `COLOR_PINK_GLINT` diagonal to the
  opposite corner, every `PINK_GLINT_MIN_MS` to `PINK_GLINT_MAX_MS` (1 to 5 s), at the same 50 ms
  per diagonal. They're independent, so several can cross at once.
- **Lightning:** sitting on bluish white, each step has a 60% chance to stay and 40% to flash
  another color. While flashing, it always changes: 60% to another flash color, 40% back to
  bluish white.
- **Lasers:** a warning (`COLOR_LASER`, a fifth as bright) on for 30 ms, off for 30 ms, 2 to 5
  times; then full `COLOR_LASER` for 60 ms while it burns.
- **The shield fades** with each hit: full brightness, then two thirds, then one third. At full
  brightness but gone, it's hidden, not broken.
- **Ghost mode:** while you're a ghost, your whole screen is drawn at 60%, and ghost fire flickers
  in `GHOST_RGB` blue.
- **The night:** in a nightcloaked level, every color in the room is replaced by `COLOR_NIGHT`
  scaled to its brightest channel. Fire, enemies' shots and lasers keep their own colors. On fire
  and next to it (up, down, left or right), it's `COLOR_FIRELIGHT` instead, scaled to its
  brightest channel plus `NIGHT_FIRE_GLOW`. Screens (text, the hurt flash, the scoreboard) aren't
  affected.
- **Getting hit:** for `HURT_MS` (0.4 s), the screen goes black, with your health number flashing in white.
- **The sword's swing:** a white flash travels across the squares it hits, 30 ms each (`MELEE_FLASH_MS`).
- **Piles** (what you drop): they blink through the colors of what's in them in turn: key orange,
  `9` magenta, `8` white.
- **The scoreboard:** dots in each player's color. The gate screen: the same, in a cyan frame.
- **The browser tab's icon:** a "G" (in Consolas Bold) in the green walls' color, with their glint
  sweeping through it on the glint's own timing. Its colors and timings come from the device in
  the setup message.

## How the browser brightens colors

**Why it's needed.** The LEDs run at `BRIGHTNESS 40` of 255, but LEDs look far brighter to the eye
than their numbers suggest. Drawn at face value on a monitor, the game's colors looked much too
dark, so the page brightens them. How strongly is `GLOW`, in web_page.h: lower means brighter.

**Channel by channel** (`channelGlow()`): each channel is brightened on its own:
`shown = 255 * (value / 255) ^ GLOW`. That lifts dim values a lot and bright ones a little, so the
channels' proportions are squeezed together: colors wash out toward white, and can change hue.

**Vivid** (`vivid()`): the whole color is brightened by the same factor:
1. Take the brightest channel, and brighten it as above: `top' = 255 * (top / 255) ^ GLOW`.
2. Multiply all three channels by `top' / top`, capped at 255.

The proportions stay the same, so every color keeps its hue and richness, and only gets brighter.

**Which gets which:** everything is vivid, except fire and walls, which are brightened channel by
channel: fire for its yellow-orange flames (you preferred them), and walls so each level's two
shades and its glint are easy to tell apart (vivid, they look almost the same). The page knows
them by color: when a browser connects, the device sends `FIRE_RGB` and every level's wall colors,
and the page treats exactly `FIRE_RGB * level / 40` (levels 1 to 40) and those wall colors that
way. No other color in the game matches them. By night, walls aren't their own colors any more,
so they're vivid like everything else.

| Color | LED value | Channel by channel | Vivid |
|---|---|---|---|
| `#681fce` (`p`, `P`) | `(104, 31, 206)` | `#d5a7f4` (pale lavender) | `#7b25f4` |
| key orange | `(255, 70, 0)` | `#ffc500` (yellow) | `#ff4600` |
| green wall | `(0, 45, 10)` | `#00b485` (blue-green: what walls use) | `#00b428` |
| fire, mid flicker | `(127, 40, 0)` | `#deb000` (what fire uses) | `#de4600` |
| `b` gold | `(230, 200, 60)` | `#faf3bf` | `#fad941` |

**The setup message** (`'C'`, 10 + 9 bytes for each wall color, sent by `hotspot.cpp` when a
browser connects): the noise rate (2 bytes), the glint's timings (2 + 2 bytes), `FIRE_RGB`, then
each of `WALL_COLORS` in order: base, dark, glint. An older page reads the first level's and stops.

**The Level Maker's preview** uses the same formulas (`screen_color()` for vivid, `glow_color()`
for channel by channel, `night()` for the night), and each level's own wall colors. So the
preview matches the browser.

## History

In the order it happened:

1. **The first colors:** you were light blue `(0, 200, 255)`, and every other player was one
   shared purple, `COLOR_ALLY` `(140, 90, 255)`.
2. **Players got their own colors,** by when they joined: light blue, light green, light orange,
   light purple, light red (`PLAYER_COLORS`). `COLOR_ALLY` went away.
3. **Chasers `E`** first had their own pinkish red, `COLOR_CHASER` `(255, 40, 120)`. They were
   later drawn in `e`'s red, `(255, 0, 0)`. (The reason for that change wasn't in what could be
   found; it had happened by the time `H` was added.)
4. **Emerald** was first `(0, 110, 25)` (as `EMERALD_RGB`), then dimmed to `(0, 45, 10)`, with
   the darker shade `(0, 34, 8)`. The glint was first `(60, 170, 90)`, then `(35, 100, 50)`.
5. **The browser's `GLOW`** went from 0.45 to 0.3 to 0.2, channel by channel.
6. **`p`** was first solid pink, `COLOR_PINK` `(255, 105, 180)`.
7. **`p` became purple fire,** on `(200, 0, 255)` with bright green glints `(60, 255, 60)` from its
   corners. The base was then darkened to `(150, 0, 200)`, to stay clearly darker than shots.
8. **`p`'s colors became yours:** fire on `#681fce`, glints `#1fce2a`. **`P`** was added in solid `#681fce`.
9. **The browser switched to vivid brightening,** because colors looked faded.
10. **Fire went back to channel-by-channel brightening,** in the browser only, because you
    preferred the old flames.
11. **Emerald became `#157236`,** with a 75% darker shade and a 150% glint. That made walls on
    the LEDs about 2.5 times brighter.
12. **The LEDs went back to the old emerald,** `(0, 45, 10)`, because you wanted the old brightness
    on the hardware. `#157236` and its shades moved to `SCREEN_` colors, which only the browser used.
13. **By the refactor:** the `SCREEN_` emeralds were gone, and the browser brightened the LEDs'
    own emerald channel by channel, like fire (the blue-green `#00b485`). Player 2 became light
    pink (not green: the walls are green), and a sixth player, light lime, was added. Gates
    (cyan), switches (green, blue when on), and shot doors (key orange) came with their blocks.
14. **Each level got its own wall colors:** green, blue, purple, yellow, red, round again, all
    brightened channel by channel in the browser.
15. **Nightcloaked levels:** night blue `(30, 60, 255)`, with dark orange firelight `(140, 50, 0)`.
    Firelight first raised dim things to its glow; that made walls next to fire look just like the
    floor there, so it was changed to add its glow instead.
16. **The boss and his lasers:** one color for each of his states, and hot pink lasers. Waiting
    for your verdict.
