# Gambeson: colors, and how the browser shows them

Every color in the game, how each animated look works, how the browser brightens colors
(and why it changed), and the history of the color choices. The values come from the
code and from our past conversations, checked against the transcripts.

## Where colors live

- **`pixel_game/pixel_config.h`:** every color, as `RGB(r, g, b)` (0 to 255 each), plus a
  few base colors as 3-number arrays (`FIRE_RGB`, `PINK_RGB`, `GHOST_RGB`). Hex like `0x68`
  works too, and the Level Maker reads both.
- **`pixel_game/level.h`, `TILE_LOOKS`:** which look each map character has (solid,
  blinking, fire, emerald, pink) and its color.
- **`pixel_game/web_page.h`:** how the browser brightens colors for the screen (`GLOW`,
  `vivid()`, and `channelGlow()` for fire and emerald).
- **`levelmaker/levelmaker.py`:** reads all of the above for its color preview, and brightens
  colors exactly the way the browser does.
- **On the LEDs,** everything is also scaled by `BRIGHTNESS 40` (out of 255) in pixel_config.h.

## The colors now

"On screen" is what the browser draws, with the current brightening (`GLOW` 0.2: vivid, except
fire and emerald, which are brightened channel by channel).

**Solid and blinking**

| Name | LED value | LED hex | On screen | What it's for |
|---|---|---|---|---|
| `PLAYER_COLORS[0]` | `(0, 200, 255)` | `#00c8ff` | `#00c8ff` | player 1, light blue (also where players start, `u` and `U`) |
| `PLAYER_COLORS[1]` | `(255, 140, 205)` | `#ff8ccd` | `#ff8ccd` | player 2, light pink |
| `PLAYER_COLORS[2]` | `(255, 160, 60)` | `#ffa03c` | `#ffa03c` | player 3, light orange |
| `PLAYER_COLORS[3]` | `(190, 120, 255)` | `#be78ff` | `#be78ff` | player 4, light purple |
| `PLAYER_COLORS[4]` | `(255, 110, 110)` | `#ff6e6e` | `#ff6e6e` | player 5, light red |
| `PLAYER_COLORS[5]` | `(200, 255, 80)` | `#c8ff50` | `#c8ff50` | player 6, light lime |
| `COLOR_SHIELD` | `(0, 0, 255)` | `#0000ff` | `#0000ff` | your shield (fades with each hit) |
| `COLOR_PLAYER_SHOT` | `(0, 0, 255)` | `#0000ff` | `#0000ff` | your shots, and shots you've reflected |
| `COLOR_ENEMY_SHOT` | `(255, 0, 255)` | `#ff00ff` | `#ff00ff` | enemies' shots (all of them, `P`'s too) |
| `COLOR_ENEMY` | `(255, 0, 0)` | `#ff0000` | `#ff0000` | `e`, `E`, and red `H` |
| `COLOR_HUNTER` | `(230, 200, 60)` | `#e6c83c` | `#fad941` | `b`, pale gold |
| `COLOR_ANGLER` | `(104, 31, 206)` | `#681fce` | `#7b25f4` | `P`, solid purple |
| `COLOR_SILVER` | `(160, 160, 160)` | `#a0a0a0` | `#e8e8e8` | `h`, and `H` with its shield up |
| `COLOR_DOOR` | `(255, 180, 0)` | `#ffb400` | `#ffb400` | doors `I`-`M` (solid), and their buttons `i`-`m` (blinking) |
| `COLOR_KEY` | `(255, 70, 0)` | `#ff4600` | `#ff4600` | keys `d` (blinking), key doors `D` and shot doors `o` (solid) |
| `COLOR_GATE` | `(0, 255, 255)` | `#00ffff` | `#00ffff` | gates `1` to `6` (solid), and the frame while everyone decides on one |
| `COLOR_SWITCH` | `(0, 255, 0)` | `#00ff00` | `#00ff00` | switches `q` (blinking) and switch doors `Q` (solid) |
| `COLOR_SWITCH_ON` | `(0, 0, 255)` | `#0000ff` | `#0000ff` | a `q` that's on (solid, for `SWITCH_ON_MS`) |
| `COLOR_POWERUP` | `(255, 0, 255)` | `#ff00ff` | `#ff00ff` | `9` (blinking) |
| `COLOR_WHITE` | `(255, 255, 255)` | `#ffffff` | `#ffffff` | `8` (fast blinking), the sword's swing, the health number |

**Animated** (the "on screen" value shown is for a middle flicker level, or the color itself)

| Name | LED value | LED hex | On screen | What it's for |
|---|---|---|---|---|
| `FIRE_RGB` | `(255, 80, 0)` | `#ff5000` | `#deb000` | fire `f`: flickers at 1/40 to 39/40 of this (mid flicker shown) |
| `PINK_RGB` | `(104, 31, 206)` | `#681fce` | `#6c1fd5` | `p`'s purple fire: flickers the same way (mid flicker shown) |
| `COLOR_PINK_GLINT` | `(31, 206, 42)` | `#1fce2a` | `#25f432` | the green glints across `p` |
| `GHOST_RGB` | `(0, 60, 255)` | `#003cff` | `#003cff` | ghost-mode fire: flickers the same way |

**Lightning** (your shots and shield with LIGHTNING cycle through these)

| Name | LED value | LED hex | On screen | |
|---|---|---|---|---|
| `LIGHTNING_COLORS[0]` | `(180, 200, 255)` | `#b4c8ff` | `#b4c8ff` | bluish white (its resting color) |
| `LIGHTNING_COLORS[1]` | `(255, 180, 210)` | `#ffb4d2` | `#ffb4d2` | pale pink |
| `LIGHTNING_COLORS[2]` | `(255, 255, 255)` | `#ffffff` | `#ffffff` | full white |
| `LIGHTNING_COLORS[3]` | `(150, 190, 255)` | `#96beff` | `#96beff` | pale blue |

**Emerald:** walls `w`, secret walls `s`, lasers `z` and `Z`, and moving walls `x y X Y`.
On screen, these three are brightened channel by channel (like fire), which makes them a
blue-green and keeps the two shades and the glint easy to tell apart.

| | LED value | LED hex | On screen |
|---|---|---|---|
| `COLOR_EMERALD` | `(0, 45, 10)` | `#002d0a` | `#00b485` |
| `COLOR_EMERALD_DARK` (its darker shimmer shade) | `(0, 34, 8)` | `#002208` | `#00aa80` |
| `COLOR_GLINT` | `(35, 100, 50)` | `#236432` | `#abd3b8` |

## How the animated looks work

- **Blinking:** keys, door buttons and `9`s switch on and off every `BLINK_MS` (250 ms).
  `8`s switch every `SWORD_BLINK_MS` (100 ms).
- **Fire flicker** (fire `f`, `p`'s purple fire, ghost fire): every square has its own
  brightness level, from 0 to 40, which wanders by up to 10 each frame (every 12 ms). If it
  hits 0 it jumps to 10, and if it hits 40 it jumps to 30, so it stays between 1 and 39. The
  color shown is the base color times level/40 (`dim()` in game.cpp).
- **Emerald shimmer:** each emerald square swaps between `COLOR_EMERALD` and
  `COLOR_EMERALD_DARK` on its own, every 0.5 to 1 second.
- **Emerald glint:** every `GLINT_EVERY_MS` (3 s), a diagonal of `COLOR_GLINT` sweeps from
  the bottom-right corner to the top-left, one diagonal every `GLINT_STEP_MS` (50 ms), across
  17 diagonals.
- **`p`'s glints:** each of the four corners sends its own `COLOR_PINK_GLINT` diagonal to the
  opposite corner, every `PINK_GLINT_MIN_MS` to `PINK_GLINT_MAX_MS` (1 to 5 s), at the same
  50 ms per diagonal. They're independent, so several can cross at once.
- **Lightning:** sitting on bluish white, each step has a 60% chance to stay and 40% to flash
  another color. While flashing, it always changes: 60% to another flash color, 40% back to
  bluish white.
- **The shield fades** with each hit: full brightness, then two thirds, then one third. At
  full brightness but gone, it's hidden, not broken.
- **Ghost mode:** while you're a ghost, your whole screen is drawn at 60% (`darker()`), and
  ghost fire flickers in `GHOST_RGB` blue.
- **Getting hit:** for `HURT_MS` (0.4 s), the screen goes black, with your health number
  flashing in white.
- **The sword's swing:** a white flash travels across the squares it hits, 30 ms each
  (`MELEE_FLASH_MS`).
- **Piles** (what you drop): they blink through the colors of what's in them in turn: key
  orange, `9` magenta, `8` white.
- **The scoreboard:** dots in each player's color. On a gate, only who's going, inside a cyan frame.
- **Switches:** a `q` blinks green every `BLINK_MS`; hit, it's solid blue for `SWITCH_ON_MS`
  (one whole blink cycle). An open `Q` is drawn as floor.
- **The browser tab's icon:** an emerald "G" (in Consolas Bold), with the glint sweeping
  through it on the glint's own timing. Its colors and timings come from the device in the
  setup message.

## How the browser brightens colors

**Why it's needed.** The LEDs run at `BRIGHTNESS 40` of 255, but LEDs look far brighter to the
eye than their numbers suggest. Drawn at face value on a monitor, the game's colors looked much
too dark, so the page brightens them. How strongly is `GLOW`, in web_page.h: lower means brighter.

**Version 1: channel by channel** (what the page did at first)

Each channel was brightened on its own: `shown = 255 * (value / 255) ^ GLOW`. That lifts dim
values a lot and bright ones a little. `GLOW` went from 0.45 to 0.3 to 0.2, each time because
you wanted the screen brighter.

The problem: because the dim channels are lifted most, the channels' proportions were squeezed
toward each other, and colors washed out toward white, or even changed hue:

| Color | LED value | Channel by channel (old) | Vivid (now) |
|---|---|---|---|
| `#681fce` (`p`, `P`) | `(104, 31, 206)` | `(213, 167, 244)`, `#d5a7f4` | `(123, 37, 244)`, `#7b25f4` |
| key orange | `(255, 70, 0)` | `(255, 197, 0)`, `#ffc500` | `(255, 70, 0)`, `#ff4600` |
| emerald `(0, 45, 10)` | `(0, 45, 10)` | `(0, 180, 133)`, `#00b485` | `(0, 180, 40)`, `#00b428` |
| fire, mid flicker | `(127, 40, 0)` | `(222, 176, 0)`, `#deb000` | `(222, 70, 0)`, `#de4600` |
| `b` gold | `(230, 200, 60)` | `(250, 243, 191)`, `#faf3bf` | `(250, 217, 65)`, `#fad941` |

The key's orange turned yellow, emerald turned teal, and `#681fce` turned pale lavender.

**Version 2: vivid** (now: `vivid()` in web_page.h)

The whole color is brightened by the same factor:

1. Take the brightest channel, and brighten it exactly as before: `top' = 255 * (top / 255) ^ GLOW`.
2. Multiply all three channels by `top' / top`, capped at 255.

The proportions between channels stay the same, so every color keeps its hue and richness, and
only gets brighter. Overall brightness is about what it was, since the brightest channel gets
the same boost.

**Two deliberate exceptions, both brightened channel by channel** (`channelGlow()`)

- **Fire,** because you preferred its yellow-orange flames that way.
- **Emerald,** because with vivid brightening you couldn't see its shades. This is how it
  looked before vivid brightening existed.

The LEDs aren't affected. The page recognizes both by color: the device sends `FIRE_RGB`
and the three emerald colors when a browser connects, and the page treats exactly
`FIRE_RGB * level / 40` (levels 1 to 40) and those three as glowing. No other color in the
game matches one of them.

**The setup message** (`'C'`, 19 bytes, sent by `hotspot.cpp` when a browser connects): the
noise rate (2 bytes), the glint's timings (2 + 2 bytes), `FIRE_RGB`, then `COLOR_EMERALD`,
`COLOR_EMERALD_DARK` and `COLOR_GLINT`.

**The Level Maker's preview** uses the same formulas: `screen_color()` for vivid, and
`glow_color()` for fire and emerald. So the preview matches the browser.

## History

In the order it happened:

1. **The first colors:** you were light blue `(0, 200, 255)`, and every other player was
   one shared purple, `COLOR_ALLY` `(140, 90, 255)`.
2. **Players got their own colors,** by when they joined: light blue, light green, light
   orange, light purple, light red (`PLAYER_COLORS`). `COLOR_ALLY` went away.
3. **Chasers `E`** first had their own pinkish red, `COLOR_CHASER` `(255, 40, 120)`. They were
   later drawn in `e`'s red, `(255, 0, 0)`. (The reason for that change isn't in what I could
   find; it had happened by the time `H` was added.)
4. **Emerald** was first `(0, 110, 25)` (as `EMERALD_RGB`), then dimmed to `(0, 45, 10)`, with
   the darker shade `(0, 34, 8)`. The glint was first `(60, 170, 90)`, then `(35, 100, 50)`.
5. **The browser's `GLOW`** went from 0.45 to 0.3 to 0.2, channel by channel (version 1).
6. **`p`** was first solid pink, `COLOR_PINK` `(255, 105, 180)`.
7. **`p` became purple fire,** on `(200, 0, 255)` with bright green glints `(60, 255, 60)`
   from its corners. The base was then darkened to `(150, 0, 200)`, to stay clearly darker
   than shots.
8. **`p`'s colors became yours:** fire on `#681fce`, glints `#1fce2a`. **`P`** was added in
   solid `#681fce`.
9. **The browser switched to vivid brightening** (version 2), because colors looked faded.
10. **Fire went back to channel-by-channel brightening,** in the browser only, because you
    preferred the old flames.
11. **Emerald became `#157236`,** with a 75% darker shade and a 150% glint. That made walls
    on the LEDs about 2.5 times brighter.
12. **The LEDs went back to the old emerald,** `(0, 45, 10)`, because you wanted the old
    brightness on the hardware. `#157236` and its shades moved to the `SCREEN_` colors, which
    only the browser uses.
13. **Player 2 stopped being green,** the same as the walls: pink `(255, 90, 180)`, then
    lighter, `(255, 140, 205)`, to look less like the blinking magenta '9's. A test checks
    every player's color is at least 40 degrees of hue from the walls'.
14. **Emerald went back to channel-by-channel brightening** on screen, the way it looked before
    vivid, because its shades had become hard to tell apart. The browser-only `SCREEN_`
    emeralds (`#157236` and its shades) and the color swap that drew them were removed.
15. **A sixth player, light lime `(200, 255, 80)`,** for a group of six testers. Yellow-green, so
    it stays clear of the walls' blue-green (54 degrees of hue apart), `b`'s gold, and `p`'s
    green glints.
16. **Gates, `o`, `q` and `Q` were added:** gates in solid cyan `(0, 255, 255)`; `o` in the key
    doors' exact orange; `q` blinking and `Q` solid in pure green `(0, 255, 0)`, with `q` blue
    `(0, 0, 255)` while it's on. The gate screen first had a dim cyan background, `(0, 40, 40)`,
    but the browser brightened it to `#00b0b0`, too close to player 1's dots, so it became a cyan
    frame around them instead.
