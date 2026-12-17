"""Gambeson Level Maker: draw Gambeson levels, save them, and export them into the sketch.

Folder layout (the "parent" folder):
    pixel_game/       the Arduino sketch. Export writes into pixel_game/level.h
    levels/           saved .level files
    levelmaker/       this script, and build_exe.bat
    gLevelMaker.exe   made by build_exe.bat

Run it with:  python levelmaker/levelmaker.py

Controls:
    left click / drag      paint the selected block (clicking a dashed cell creates it).
                           Placing a 9 (or clicking one) asks which power-up it gives.
    a block's key          selects it (Shift for capitals, like Z). Delete selects the delete tool.
    Ctrl+Z                 undo (up to 10 steps)
    right click            clear a square, clear a cell, or delete a cell
    mouse wheel            scroll (hold Shift to scroll sideways)
    Level menu             nightcloak the level being edited (or lift it)

The color preview (the eye button) reads its colors from the sketch: the RGB(...)
values and timings in pixel_game/pixel_config.h, which block uses which color in
TILE_LOOKS in pixel_game/level.h, and the browser's GLOW in pixel_game/web_page.h. Each level's walls
are in its own colors (WALL_COLORS in pixel_config.h), and a nightcloaked level is shown by night.
"""
import glob
import json
import os
import random
import re
import shutil
import string
import struct
import subprocess
import sys
import time
import zlib
import tkinter as tk
from tkinter import filedialog, messagebox, ttk

SIZE = 9                 # squares per side of a cell
SQUARE = 24              # screen pixels per square, at 100% zoom
GAP = 8                  # screen pixels between cells, at 100% zoom
CELL_PX = SIZE * SQUARE
STEP = CELL_PX + GAP
ZOOM_MAX = 1.0           # zoomed in: 100%. Zoomed out: as far as fits 10 x 10 cells in the window
ZOOM_SETTLE_MS = 150     # while zooming, the picture just stretches; it's redrawn properly once you stop this long
METER_BAR_PX = 220       # how long the capacity tab's bars are
BUTTON = 24              # every button is a square this many pixels across (its raised edge included): the letter buttons' size
ZOOM_FIT_CELLS = 10
WORLD_BOX = 64           # the world view: each level's square, in pixels...
WORLD_STEP = 128         # ...how far apart the grid spots they sit on are...
WORLD_GAP = 24           # ...and the space around them all
GATE_LINE = '#22c8c8'    # the lines between levels joined by a gate
LINES_PER_SIDE = 4       # the world view draws a line for each gate square, up to this many on each side of its number
GATE_MAP = (260, 220)    # the gate popup: each level's little map, in pixels...
GATE_MAP_GAP = 90        # ...and the space between the two, where the arrows cross
SORTED_PAIRS_PER_ROW = 2   # the alphabetical toolbar: capital and lowercase pairs across (1 = two columns, but very tall)
EMPTY = 'n'
GATES = '123456'         # the gate blocks (NUM_GATES in level.h)
STARTS = 'uU'            # player starts: at most one in a level
BOSS = 'B'               # the boss: at most one in a level, and never in level A
ONLY_ONE = (STARTS, BOSS)   # blocks a level has one of at most: placing one moves it there
DELETE = 'delete'        # the delete tool (not a map character)
TEST = 'test'            # the test tool (not a map character)
UNDO_STEPS = 10
PREVIEW_MS = 40          # how often the color preview animates
BUILD_POLL_MS = 100      # how often to check on a test build's current step
PROGRESS_COLOR = '#3fb950'   # the test build's progress bar (the memory meter's green)
THEME_CHECK_MS = 2000    # how often to check whether the computer switched between dark and light mode
FONT = ('Consolas', 11, 'bold')

# Every map character, in toolbar order, with its tooltip (see pixel_game/level.h)
TILES = [
    ('n', 'Empty floor. Shown blank in the editor.'),
    ('u', 'Player start. Everyone joins next to it. One start (u or U) per level, and the first level needs one. '
          'In a level you come into by a gate, you respawn at that gate until someone finds the room with the u; '
          'from then on, here.'),
    ('U', 'Universal start. Like u, but you always respawn here, and every gate into this level leads here too '
          '(so a u in the same level would mean nothing). One start (u or U) per level.'),
    ('w', 'Wall. In its level\'s own color (level A green, B blue, C purple, D yellow, E red, then round again), '
          'with a shimmer and a glint.'),
    ('s', 'Secret wall. Looks like a wall, but breaks when you melee it.'),
    ('z', 'Laser wall. A wall that keeps firing (ordinary shots) in every open direction.'),
    ('Z', 'Waiting laser wall. Like z, but only fires when a player lines up with it, in plain sight.'),
    ('f', 'Fire. Flickering orange. Kills you on touch.'),
    ('e', 'Red enemy. Shoots at every player lined up with it, in plain sight (walls, enemies, and shields block its view; fire doesn\'t). 3 health.'),
    ('E', 'Chaser. Red, like other enemies. Walks toward the closest player and hits them up close. 3 health.'),
    ('h', 'Silver enemy. Fires fast when it has a clear shot, and sees ghosts. Only its own shot, reflected back, kills it.'),
    ('P', 'Purple shooter. Solid purple, 3 health. Like an e, but it shoots along the pixel line to you at any angle '
          '(straight, diagonal, 1:2, 2:3...) whenever it can see you along that line. Stand in a shot\'s path and hit it to send '
          'it back along its line; otherwise it reflects straight, like any shot.'),
    ('p', 'Purple fire enemy, with bright green glints that sweep in from its corners. Doesn\'t move: every so often it spreads onto 0 to 3 open squares next to it (never the room\'s '
          'border). Spreading onto you hurts you instead. 3 health. Moving walls destroy it.'),
    ('b', 'Hunter. Pale gold. Wakes when a player comes into its room, then hunts the nearest player through '
          'every room, forever, and its room stays active around it. Far off, it lines up 4 squares away and shoots; close, it '
          'charges at bullet speed and sweeps the four squares around it, and it swings at any shield holding it off. Your '
          'shield can push it into the next room, but its shots and sweep break a shield in one hit. Hit it, and it backs off '
          'and shoots back, or steps aside (never out of its room); with nowhere to go, it rushes you at bullet speed. Its '
          'sweep kills every enemy it touches, and it sweeps to clear '
          'e, E, h, H, and p out of its way. It dodges your shots when it can, and bounces 1 in 10 of the ones it can\'t '
          'back at you. It plans a real route through the rooms\' entrances. Surviving comes first: it never steps into '
          'your sword swing or your shots, or attacks where a moving wall or a shot would reach it mid-sweep (rushing you, '
          'it takes your shots). 7 health.'),
    ('B', 'Boss. 100 health. Nobody who comes into his room can leave it (or use a gate in it) until he\'s dead. He goes '
          'from state to state at random, each in its own color: an H (until he\'s taken 10 damage); deadly (for 10 seconds, '
          'hit him or step next to him and you die, and he teleports); firing rounds of lasers across the room (he can\'t be '
          'hurt then); gone, while the four enemies he spawns are alive; an h in the middle of the room (10 seconds); and once '
          'he\'s down to 15 health, a b until he dies. Nobody left in his room: he starts over. One per level, never in level A.'),
    ('H', 'Shield enemy. Red: each turn it steps like E, then shoots like e. When a player attacks, its silver shield goes up '
          '3 swing steps later (time for one hit) and stays up a while: then it can\'t move, shoots like h, and only reflected '
          'shots hurt it. It never sees players in ghost mode.'),
    ('d', 'Key. Blinking orange. Each one opens one key door.'),
    ('D', 'Key door. Solid orange. Walk into it with a key to open it and go through.'),
    ('o', 'Shot door. Looks exactly like a key door, but three of your shots break it, for good. Your sword and enemies\' '
          'shots don\'t.'),
    ('q', 'Switch. Blinking green. Hit it or shoot it, and it turns blue for one whole blink (half a second).'),
    ('Q', 'Switch door. Solid green. Open only while every q in its cell is blue at once. When it closes, anyone '
          'standing in it dies.'),
    ('9', 'Power-up. Blinking pink. When you place one, you pick which power-up it gives. '
          'The small letters under it show which.'),
    ('8', 'Sword upgrade. Blinking white. 1st: your swing spins to all four sides. 2nd: all eight squares.'),
    ('x', 'Moving wall, left and right. Starts moving right, bounces off walls and edges.'),
    ('y', 'Moving wall, up and down. Starts moving up, bounces off walls and edges.'),
    ('X', 'Phasing wall, left and right. Starts right, passes through walls, bounces off edges.'),
    ('Y', 'Phasing wall, up and down. Starts up, passes through walls, bounces off edges.'),
] + [(door, f'Door {door}. Yellow. Opened by stepping on button {door.lower()} in the same cell.') for door in 'IJKLM'] \
  + [(btn, f'Button {btn}. Blinking yellow. Stepping on it opens every {btn.upper()} door in its cell.') for btn in 'ijklm'] \
  + [(gate, f'Gate {gate}. Solid cyan. Walk into it, and everyone is asked whether to go through; once they all agree, '
            f'everyone goes to gate {gate} of the level it leads to, which leads back here. Placing one asks which level '
            f'(or makes a new one). One {gate} per level.') for gate in GATES]

# Editor colors, for dark mode (the default) and light mode
THEMES = {
    True: {'canvas': '#1e1e1e', 'square': '#2d2d2d', 'grid': '#3a3a3a', 'text': '#e6e6e6', 'ghost': '#262626',
           'ghost_line': '#555555', 'bar': '#252526', 'button': '#3a3a3a', 'selected': '#c9a227',
           'status_bg': '#252526', 'status_fg': '#cccccc', 'icon': '#dddddd', 'dim_text': '#a0a0a0',
           'tip_bg': '#3a3a3a', 'tip_fg': '#e6e6e6', 'field': '#2d2d2d', 'box': '#1a1a1b'},
    False: {'canvas': '#bfbfbf', 'square': '#ffffff', 'grid': '#dddddd', 'text': '#000000', 'ghost': '#d4d4d4',
            'ghost_line': '#9a9a9a', 'bar': '#d8d8d8', 'button': '#ffffff', 'selected': '#ffd84a',
            'status_bg': '#efefef', 'status_fg': '#000000', 'icon': '#333333', 'dim_text': '#555555',
            'tip_bg': '#ffffe0', 'tip_fg': '#000000', 'field': '#ffffff', 'box': '#c4c4c4'},
}


# =====================================================================
# Folders
# =====================================================================
def parent_folder():
    if getattr(sys, 'frozen', False):        # running as gLevelMaker.exe, which sits in the parent folder
        return os.path.dirname(sys.executable)
    return os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


PARENT = parent_folder()
LEVELS_DIR = os.path.join(PARENT, 'levels')
SKETCH = os.path.join(PARENT, 'pixel_game')
LEVEL_H = os.path.join(SKETCH, 'level.h')
FONT_H = os.path.join(SKETCH, 'font.h')
CONFIG_H = os.path.join(SKETCH, 'pixel_config.h')
WEB_PAGE_H = os.path.join(SKETCH, 'web_page.h')
SIMULATOR = os.path.join(PARENT, 'simulator')
TEST_BUILD = os.path.join(SIMULATOR, 'test_build')   # a copy of the sketch with the test level in it
CALIBRATION = os.path.join(PARENT, 'levelmaker', 'memory.json')   # saved by the meter's Calibrate button
START_MARK = '// LEVELMAKER START'
END_MARK = '// LEVELMAKER END'


# =====================================================================
# Following the computer's dark or light mode
# =====================================================================
def system_prefers_dark():
    """Whether the computer is set to dark mode (Windows, macOS, or GNOME-style Linux desktops)."""
    try:
        if sys.platform == 'win32':
            import winreg
            path = r'Software\Microsoft\Windows\CurrentVersion\Themes\Personalize'
            with winreg.OpenKey(winreg.HKEY_CURRENT_USER, path) as key:
                return winreg.QueryValueEx(key, 'AppsUseLightTheme')[0] == 0
        if sys.platform == 'darwin':
            answer = subprocess.run(['defaults', 'read', '-g', 'AppleInterfaceStyle'], capture_output=True, text=True, timeout=2)
            return 'dark' in answer.stdout.lower()
        for setting in ('color-scheme', 'gtk-theme'):     # e.g. 'prefer-dark', or a theme like 'Adwaita-dark'
            answer = subprocess.run(['gsettings', 'get', 'org.gnome.desktop.interface', setting],
                                    capture_output=True, text=True, timeout=2)
            if 'dark' in answer.stdout.lower():
                return True
        return False
    except (OSError, ImportError, subprocess.SubprocessError):
        return True                          # can't tell: dark


def match_title_bar(window, dark):
    """Asks Windows to draw a window's title bar dark or light. (Windows only: other
    systems already draw title bars to match their own theme.)"""
    if sys.platform != 'win32':
        return
    try:
        import ctypes
        window.update()                      # the title bar only exists once the window is on screen
        hwnd = ctypes.windll.user32.GetParent(window.winfo_id())
        value = ctypes.c_int(1 if dark else 0)
        for attribute in (20, 19):           # DWMWA_USE_IMMERSIVE_DARK_MODE; 19 on early Windows 10
            if ctypes.windll.dwmapi.DwmSetWindowAttribute(hwnd, attribute, ctypes.byref(value), ctypes.sizeof(value)) == 0:
                break
        ctypes.windll.user32.SetWindowPos(hwnd, 0, 0, 0, 0, 0, 0x37)   # redraw the frame now (no move, size, or focus change)
    except (AttributeError, OSError):
        pass                                 # an older Windows without dark title bars


# =====================================================================
# Game colors, read from the sketch so the preview always matches it
# =====================================================================
def read_file(path):
    try:
        with open(path, encoding='utf-8') as f:
            return f.read()
    except OSError:
        return ''


class GameLooks:
    """Colors, timings, and which block looks like what, read from the C++ files."""

    def __init__(self, config_h=None, level_h=None, web_page_h=None):
        config, level = read_file(config_h or CONFIG_H), read_file(level_h or LEVEL_H)
        num = r'(0[xX][0-9a-fA-F]+|\d+)'           # a number, decimal or hex (like 0x68)
        whole = lambda parts: tuple(int(v, 0) for v in parts)
        rgb = r'RGB\(' + num + r',\s*' + num + r',\s*' + num + r'\)'
        self.colors = {name: whole(c) for name, *c in re.findall(r'const uint32_t (\w+)\s*=\s*' + rgb, config)}
        for name, alias in re.findall(r'const uint32_t (\w+)\s*=\s*(\w+);', config):   # COLOR_X = COLOR_Y;
            if alias in self.colors:
                self.colors[name] = self.colors[alias]
        for name, body in re.findall(r'const uint32_t (\w+)\[\w*\]\s*=\s*\{(.*?)\};', config, re.S):   # color lists
            for index, c in enumerate(re.findall(rgb, body)):
                self.colors[f'{name}[{index}]'] = whole(c)
        self.rgb3 = {name: whole(c) for name, *c in
                     re.findall(r'const uint8_t (\w+)\[3\]\s*=\s*\{' + num + r',\s*' + num + r',\s*' + num + r'\}', config)}
        self.numbers = {name: int(value) for name, value in
                        re.findall(r'const (?:unsigned long|int)\s+(\w+)\s*=\s*(\d+)\s*;', config)}
        chars = dict(re.findall(r"const char (T_\w+)\s*=\s*'(.)';", level))
        table = re.search(r'TILE_LOOKS\[\]\s*=\s*\{(.*?)\n\};', level, re.S)
        self.looks = {}                       # map character -> (look, (r, g, b))
        for char, look, color in re.findall(r"\{\s*(T_\w+|'.')\s*,\s*LOOK_(\w+)\s*,\s*([\w\[\]]+)\s*\}",
                                            table.group(1) if table else ''):
            char = chars.get(char, char.strip("'"))
            self.looks[char] = (look, self.colors.get(color, (0, 0, 0)))
        walls = re.search(r'WALL_COLORS\[\]\s*=\s*\{(.*?)\n\};', config, re.S)
        found = [whole(c) for c in re.findall(rgb, walls.group(1))] if walls else []
        self.walls = [tuple(found[n:n + 3]) for n in range(0, len(found) - 2, 3)] or [((0, 45, 10), (0, 34, 8), (35, 100, 50))]
        glow = re.search(r'const GLOW = ([\d.]+);', read_file(web_page_h or WEB_PAGE_H))
        self.glow = float(glow.group(1)) if glow else 0.3

    def number(self, name, default):
        return self.numbers.get(name, default)

    def screen_color(self, rgb):
        """An LED color as a screen color, brightened the same way the browser does it (vivid() in web_page.h):
        the brightest channel is brightened by GLOW, and the others scale with it, so the color keeps its hue."""
        top = max(rgb)
        if top == 0:
            return '#000000'
        k = round(255 * (top / 255) ** self.glow) / top
        return '#%02x%02x%02x' % tuple(min(255, round(c * k)) for c in rgb)

    def glow_color(self, rgb):
        """Fire and walls, which the browser brightens channel by channel (channelGlow() in web_page.h)."""
        return '#%02x%02x%02x' % tuple(round(255 * (c / 255) ** self.glow) for c in rgb)

    def night(self, rgb, lit):
        """An LED color in a nightcloaked level (cloaked() in draw.cpp): a shade of COLOR_NIGHT as bright as its
        brightest channel, or by fire (lit), a shade of COLOR_FIRELIGHT, NIGHT_FIRE_GLOW brighter."""
        tint = self.colors.get('COLOR_FIRELIGHT', (140, 50, 0)) if lit else self.colors.get('COLOR_NIGHT', (30, 60, 255))
        level = min(255, max(rgb) + (self.number('NIGHT_FIRE_GLOW', 70) if lit else 0))
        return tuple(c * level // 255 for c in tint)


def by_fire(squares, i):
    """Fire on square i of a cell, or next to it (up, down, left, or right): byFire() in draw.cpp."""
    x, y = i % SIZE, i // SIZE
    return any(0 <= nx < SIZE and 0 <= ny < SIZE and squares[ny * SIZE + nx] == 'f'
               for nx, ny in ((x, y), (x, y - 1), (x + 1, y), (x, y + 1), (x - 1, y)))


class Preview:
    """Animates every square the way the game does: blinking, fire flicker, emerald shimmer and glint,
    and 'p's purple fire with its glints from the corners."""

    def __init__(self, looks):
        self.looks = looks
        self.flicker, self.flip_at, self.dark = {}, {}, {}
        self.glint, self.last_glint, self.last_tick = -1, 0.0, 0.0
        self.pink, self.pink_at = [-1] * 4, [None] * 4    # one glint from each corner, as in game.cpp

    @staticmethod
    def from_corner(corner, x, y):           # same as fromCorner() in game.cpp
        return (x + y, SIZE - 1 - x + y, 2 * (SIZE - 1) - x - y, x + SIZE - 1 - y)[corner]

    @staticmethod
    def flicker_step(level):                 # same as flickerStep() in game.cpp
        level = max(0, min(40, level + random.randint(-10, 10)))
        return 10 if level == 0 else 30 if level == 40 else level

    def tick(self, now_ms):
        """Moves the animations forward to now_ms."""
        frames = max(1, round((now_ms - self.last_tick) / self.looks.number('FRAME_MS', 12)))
        self.last_tick = now_ms
        for key in self.flicker:
            for _ in range(min(frames, 8)):
                self.flicker[key] = self.flicker_step(self.flicker[key])
        gap = lambda: random.randint(self.looks.number('PINK_GLINT_MIN_MS', 1000), self.looks.number('PINK_GLINT_MAX_MS', 5000))
        for k in range(4):                   # each corner's pink glint, on its own schedule
            if self.pink_at[k] is None:
                self.pink_at[k] = now_ms + gap()
            while now_ms >= self.pink_at[k]:
                if self.pink[k] < 0:
                    self.pink[k] = 0
                elif self.pink[k] + 1 > 2 * (SIZE - 1):
                    self.pink[k], self.pink_at[k] = -1, self.pink_at[k] + gap()
                    continue
                else:
                    self.pink[k] += 1
                self.pink_at[k] += self.looks.number('GLINT_STEP_MS', 50)
        if self.glint >= 0:
            if now_ms - self.last_glint >= self.looks.number('GLINT_STEP_MS', 50):
                self.last_glint, self.glint = now_ms, self.glint - 1
        elif now_ms - self.last_glint >= self.looks.number('GLINT_EVERY_MS', 3000):
            self.last_glint, self.glint = now_ms, 2 * (SIZE - 1)

    def color(self, char, key, now_ms, walls=0, night=None):
        """The screen color of a square. key = (cell x, cell y, square). walls: the level's wall colors, by number.
        night: None by day; in a nightcloaked level, whether the square is by fire (fire itself keeps its colors)."""
        rgb, by_channel = self.led(char, key, now_ms, walls)
        if night is not None and self.looks.looks.get(char, ('',))[0] != 'FIRE':
            return self.looks.screen_color(self.looks.night(rgb, night))
        return self.looks.glow_color(rgb) if by_channel else self.looks.screen_color(rgb)

    def led(self, char, key, now_ms, walls):
        """A square's LED color right now, and whether the browser brightens it channel by channel (fire and walls)."""
        look, rgb = self.looks.looks.get(char, (None, (0, 0, 0)))
        if look == 'BLINK':
            rgb = rgb if (now_ms // self.looks.number('BLINK_MS', 250)) % 2 else (0, 0, 0)
        elif look == 'FAST_BLINK':
            rgb = rgb if (now_ms // self.looks.number('SWORD_BLINK_MS', 100)) % 2 else (0, 0, 0)
        elif look == 'FIRE':
            level = self.flicker.setdefault(key, random.randint(10, 30))
            return tuple(c * level // 40 for c in self.looks.rgb3.get('FIRE_RGB', (255, 80, 0))), True
        elif look == 'PINK':
            x, y = key[2] % SIZE, key[2] // SIZE
            if any(self.pink[k] >= 0 and self.from_corner(k, x, y) == self.pink[k] for k in range(4)):
                rgb = self.looks.colors.get('COLOR_PINK_GLINT', (60, 255, 60))
            else:
                level = self.flicker.setdefault(key, random.randint(10, 30))
                rgb = tuple(c * level // 40 for c in self.looks.rgb3.get('PINK_RGB', (200, 0, 255)))
        elif look == 'EMERALD':                # in the level's wall colors: base, dark, and glint
            base, dark, glint = self.looks.walls[walls % len(self.looks.walls)]
            if key[2] % SIZE + key[2] // SIZE == self.glint:
                return glint, True
            if now_ms >= self.flip_at.get(key, 0):
                self.dark[key] = not self.dark.get(key, random.random() < 0.5)
                self.flip_at[key] = now_ms + random.randint(self.looks.number('EMERALD_MIN_MS', 500),
                                                            self.looks.number('EMERALD_MAX_MS', 1000))
            return (dark if self.dark[key] else base), True
        elif look is None:
            rgb = (0, 0, 0)
        return rgb, False


# =====================================================================
# Levels and the world
#   A world is a list of levels. The game starts in the first one, level A. Each has:
#     cells:  {(cell x, cell y): list of 81 characters, row by row}
#     powers: {(cell x, cell y, square): power-up name} for every '9'
#     gates:  {gate ('1' to '6'): the level (by number) it joins this one to}. Always both ways:
#             if A's '1' joins B, B's '1' joins A. No two gates join the same two levels.
#     exits:  {(cell x, cell y, square) of a gate: the square of that gate it leads to, in the
#             level the gate joins}. Every gate square has one, always (see repair_exits).
#     spot:   where its square is in the world view, in the world view's grid
#     night:  whether it's nightcloaked (see COLOR_NIGHT in pixel_config.h)
#     walls:  which of the wall colors it has, by number round the cycle (see wall_number). None:
#             its own place in the world. (Only a test's world sets it, to keep each level's.)
# =====================================================================
def blank_cell():
    return [EMPTY] * (SIZE * SIZE)


class Level:
    def __init__(self, cells=None, powers=None, gates=None, spot=(0, 0), exits=None, night=False, walls=None):
        self.cells = {} if cells is None else cells
        self.powers = {} if powers is None else powers
        self.gates = {} if gates is None else gates
        self.exits = {} if exits is None else exits
        self.spot, self.night, self.walls = spot, night, walls

    def copy(self):
        return Level({key: list(squares) for key, squares in self.cells.items()}, dict(self.powers), dict(self.gates),
                     self.spot, dict(self.exits), self.night, self.walls)

    def find(self, chars):
        """Every (cell x, cell y, square) holding any of these characters, top to bottom, then left to right."""
        return [(cx, cy, i) for cx, cy in sorted_cells(self.cells) for i, c in enumerate(self.cells[(cx, cy)]) if c in chars]

    def at(self, square):
        """The character on (cell x, cell y, square), or None if there's no such cell."""
        cell = self.cells.get(square[:2])
        return cell[square[2]] if cell else None


def level_name(number):
    """A level's name, from its number: 0 is A, 25 is Z, 26 is AA, 27 is AB..."""
    name, number = '', number + 1
    while number:
        number, letter = divmod(number - 1, 26)
        name = chr(ord('A') + letter) + name
    return name


def wall_number(levels, k):
    """Which wall colors level k has, round the cycle (see WALL_COLORS in pixel_config.h): its own place in the world."""
    return k if levels[k].walls is None else levels[k].walls


def level_number(name):
    """The other way round: A is 0, AA is 26."""
    number = 0
    for letter in name:
        number = number * 26 + ord(letter) - ord('A') + 1
    return number - 1


def link(levels, a, gate, b):
    """Joins levels a and b by this gate number, both ways."""
    levels[a].gates[gate] = b
    levels[b].gates[gate] = a


def levels_free_for(levels, number, gate):
    """The levels this gate number (in level 'number') could join: every other level that this gate
    number doesn't join to another, and that no gate number joins to this one already."""
    return [k for k, level in enumerate(levels) if k != number and gate not in level.gates
            and number not in level.gates.values() and not level.find(gate)]


def repair_exits(levels):
    """Makes every gate square lead somewhere: one whose exit is missing, or no longer a square of its
    gate in the level it joins, leads to the first square of that gate there instead. Returns the
    squares it changed, as (level, square)."""
    changed = []
    for k, level in enumerate(levels):
        for square in level.find(GATES):
            gate, to = level.at(square), level.gates.get(level.at(square))
            if to is None:
                continue                         # (a gate number joining nothing: see level_problems)
            there = levels[to].find(gate)
            if there and levels[to].at(level.exits.get(square, (0, 0, -1))) != gate:
                level.exits[square] = there[0]
                changed.append((k, square))
        for square in [s for s in level.exits if level.at(s) not in tuple(GATES)]:
            del level.exits[square]              # (the gate's gone from there)
    return changed


def remove_gate(levels, a, square):
    """Takes one gate square out of level a. Gate squares in the other level that led to it lead to
    another square of that gate here instead; if it was the last one, the gate no longer joins the two
    levels, and its squares there go too. Returns the squares changed there, as (level, square, removed)."""
    level = levels[a]
    gate, b = level.at(square), level.gates.get(level.at(square))
    level.cells[square[:2]][square[2]] = EMPTY
    level.exits.pop(square, None)
    if b is None:
        return []
    if level.find(gate):
        return [(b, there, False) for b, there in repair_exits(levels)]
    gone = levels[b].find(gate)
    for there in gone:
        levels[b].cells[there[:2]][there[2]] = EMPTY
        levels[b].exits.pop(there, None)
    del level.gates[gate], levels[b].gates[gate]
    return [(b, there, True) for there in gone]


def delete_level(levels, number):
    """Removes a level, and the squares in other levels of every gate that joined them to it. The levels
    after it move up one, so they're named one letter earlier."""
    for gate, b in list(levels[number].gates.items()):
        for there in levels[b].find(gate):
            levels[b].cells[there[:2]][there[2]] = EMPTY
            levels[b].exits.pop(there, None)
        del levels[b].gates[gate]
    del levels[number]
    for level in levels:
        level.gates = {gate: to - (to > number) for gate, to in level.gates.items()}


def gate_spot(level):
    """Where to put a gate in a level, when it's made from the other end: the empty square nearest the
    middle of its start's cell (or its first cell), away from the edges if it can, so it doesn't block
    a doorway. Makes a new cell beside the first one if there's no empty square at all."""
    starts = level.find(STARTS)
    cells = sorted_cells(level.cells)
    if starts:
        cells.remove(starts[0][:2])
        cells.insert(0, starts[0][:2])
    middle = lambda i: abs(i % SIZE - SIZE // 2) + abs(i // SIZE - SIZE // 2)
    edge = lambda i: i % SIZE in (0, SIZE - 1) or i // SIZE in (0, SIZE - 1)
    for avoid_edges in (True, False):
        for cx, cy in cells:
            for i in sorted(range(SIZE * SIZE), key=middle):
                if level.cells[(cx, cy)][i] == EMPTY and not (avoid_edges and edge(i)):
                    return cx, cy, i
    cx, cy = cells[0]
    while (cx, cy) in level.cells:
        cx += 1
    level.cells[(cx, cy)] = blank_cell()
    return cx, cy, SIZE * SIZE // 2


def free_spot(levels, near):
    """The world view's grid spot nearest 'near' that no level is on (right of it first, then below, above, left)."""
    taken = {level.spot for level in levels}
    x, y = near
    for distance in range(1, len(levels) + 2):
        ring = [(x + dx, y + dy) for dy in range(-distance, distance + 1) for dx in range(-distance, distance + 1)
                if max(abs(dx), abs(dy)) == distance]
        ring.sort(key=lambda s: (abs(s[0] - x) + abs(s[1] - y), (s[0] < x, s[1] < y, s[1] > y)))
        for s in ring:
            if s not in taken:
                return s
    return x + len(levels) + 1, y


def read_level(path):
    """Reads a .level file, which holds a whole world: for each level, 'level NAME X Y' (where it is in
    the world view, and 'nightcloaked' after that if it is), then 'cell X Y' and its 9 rows for each cell, 'power CELLX CELLY X Y NAME' for each
    9, and 'exit CELLX CELLY X Y  CELLX CELLY X Y' for each gate square (the square it leads to, in the
    level its gate joins). At the end, 'gate G NAME NAME' for each gate number that joins two levels.
    A file from before there were levels (no 'level' lines) is one level, A. Gate squares with no exit
    (like in files from before exits) get one (see repair_exits)."""
    levels, level, key, gates = [], None, None, []
    name = os.path.basename(path)
    with open(path, encoding='utf-8') as f:
        for number, line in enumerate(f, 1):
            line = line.strip()
            if not line or line.startswith('#'):
                continue
            new_level = re.fullmatch(r'level\s+([A-Z]+)\s+(-?\d+)\s+(-?\d+)(\s+nightcloaked)?', line)
            gate = re.fullmatch(r'gate\s+([' + GATES + r'])\s+([A-Z]+)\s+([A-Z]+)', line)
            two_numbers = re.fullmatch(r'gate\s+([A-Z]+)\s+([' + GATES + r'])\s+([A-Z]+)\s+([' + GATES + r'])', line)
            exit_ = re.fullmatch(r'exit' + r'\s+(-?\d+)' * 8, line)
            cell = re.fullmatch(r'cell\s+(-?\d+)\s+(-?\d+)', line)
            power = re.fullmatch(r'power\s+(-?\d+)\s+(-?\d+)\s+(\d)\s+(\d)\s+(\w+)', line)
            row = len(line) == SIZE and ' ' not in line
            if new_level:
                if level_number(new_level.group(1)) != len(levels):
                    raise ValueError(f'line {number} of {name}: the levels must be in order, starting with A')
                level, key = Level(spot=(int(new_level.group(2)), int(new_level.group(3))), night=bool(new_level.group(4))), None
                levels.append(level)
            elif gate or two_numbers:
                if two_numbers and two_numbers.group(2) != two_numbers.group(4):
                    raise ValueError(f'line {number} of {name}: a gate joins two levels by one number now (like "gate 1 A B"), '
                                     'not two different numbers')
                g, a, b = (gate.groups() if gate else (two_numbers.group(2), two_numbers.group(1), two_numbers.group(3)))
                gates.append((number, g, level_number(a), level_number(b)))
            elif cell or power or row or exit_:
                if level is None:                    # (a file from before levels: it's all level A)
                    level = Level()
                    levels.append(level)
                if cell:
                    key = (int(cell.group(1)), int(cell.group(2)))
                    level.cells[key] = []
                elif power:
                    cx, cy, x, y = (int(power.group(n)) for n in range(1, 5))
                    level.powers[(cx, cy, y * SIZE + x)] = power.group(5)
                elif exit_:
                    cx, cy, x, y, tx, ty, ux, uy = (int(n) for n in exit_.groups())
                    level.exits[(cx, cy, y * SIZE + x)] = (tx, ty, uy * SIZE + ux)
                elif key is not None and len(level.cells[key]) < SIZE * SIZE:
                    level.cells[key].extend(line)
                else:
                    raise ValueError(f'line {number} of {name} is a row with no cell for it')
            else:
                raise ValueError(f'line {number} of {name} is not a level, a cell, a 9-character row, '
                                 'a power-up, an exit, or a gate')
    for k, level in enumerate(levels):
        for (x, y), squares in level.cells.items():
            if len(squares) != SIZE * SIZE:
                raise ValueError(f'cell ({x}, {y}) in level {level_name(k)} needs exactly {SIZE} rows')
    for number, gate, a, b in gates:
        if not (0 <= a < len(levels) and 0 <= b < len(levels)) or a == b:
            raise ValueError(f'line {number} of {name}: gate {gate} needs two different levels that are in the file')
        if gate in levels[a].gates or gate in levels[b].gates or b in levels[a].gates.values():
            raise ValueError(f'line {number} of {name}: a gate number joins a level to one other, and two levels '
                             'are joined by one number')
        link(levels, a, gate, b)
    repair_exits(levels)
    return levels or [Level()]


def sorted_cells(cells):
    return sorted(cells, key=lambda c: (c[1], c[0]))          # top to bottom, then left to right (as level.h needs)


def write_level(path, levels):
    lines = ['# Gambeson world, made with Gambeson Level Maker']
    for k, level in enumerate(levels):
        lines.append(f'level {level_name(k)} {level.spot[0]} {level.spot[1]}' + (' nightcloaked' if level.night else ''))
        for x, y in sorted_cells(level.cells):
            lines.append(f'cell {x} {y}')
            lines += [''.join(level.cells[(x, y)][r * SIZE:(r + 1) * SIZE]) for r in range(SIZE)]
        for (cx, cy, i), name in sorted(level.powers.items()):
            lines.append(f'power {cx} {cy} {i % SIZE} {i // SIZE} {name}')
        for (cx, cy, i), (tx, ty, j) in sorted(level.exits.items()):
            lines.append(f'exit {cx} {cy} {i % SIZE} {i // SIZE}  {tx} {ty} {j % SIZE} {j // SIZE}')
    for k, level in enumerate(levels):
        for gate, to in sorted(level.gates.items()):
            if k < to:                               # (each once, though it goes both ways)
                lines.append(f'gate {gate} {level_name(k)} {level_name(to)}')
    with open(path, 'w', encoding='utf-8') as f:
        f.write('\n'.join(lines) + '\n')


def read_wall_names(config_h=None):
    """Each kind of wall colors, in order, from 'enum WallColor' in pixel_config.h (like WALLS_GREEN)."""
    enum = re.search(r'enum WallColor \{(.*?)\};', read_file(config_h or CONFIG_H), re.S)
    names = re.findall(r'WALLS_\w+', enum.group(1)) if enum else []
    return names or ['WALLS_GREEN']


def read_power_kinds(header=None):
    """Every kind of power-up, with its description, from 'enum PowerUp' in level.h."""
    try:
        with open(header or LEVEL_H, encoding='utf-8') as f:
            text = f.read()
    except OSError:
        return []
    enum = re.search(r'enum PowerUp \{(.*?)\};', text, re.S)
    return re.findall(r'POWER_(\w+),\s*//\s*(.*)', enum.group(1)) if enum else []


def level_problems(levels, kinds):
    """Anything that would stop the world from working in the game, or None."""
    names = {name for name, _ in kinds}
    for k, level in enumerate(levels):
        called = 'The level' if len(levels) == 1 else f'Level {level_name(k)}'
        within = '' if len(levels) == 1 else f' of level {level_name(k)}'
        if not level.cells:
            return f'{called} has no cells.'
        starts = level.find(STARTS)
        if k == 0 and not starts:
            return f'{called} needs a player start (u or U): it\'s where the game begins.'
        if len(starts) > 1:
            return f'{called} has {len(starts)} player starts (u and U). It can only have one.'
        bosses = level.find(BOSS)
        if k == 0 and bosses:
            return f'{called} can\'t have a boss (B): {"it" if len(levels) == 1 else "level A"} is where the game starts.'
        if len(bosses) > 1:
            return f'{called} has {len(bosses)} bosses (B). It can only have one.'
        for gate in GATES:                         # (the Level Maker never makes these: a file someone edited could)
            squares, to = level.find(gate), level.gates.get(gate)
            if squares and to is None:
                return f'Gate {gate}{within or " in the level"} doesn\'t lead anywhere. Click it with the {gate} tool to choose where.'
            if to is not None and not squares:
                return f'Gate {gate} joins levels {level_name(k)} and {level_name(to)}, but level {level_name(k)} has no {gate}. Place one.'
            for square in squares if to is not None else []:
                if levels[to].at(level.exits.get(square, (0, 0, -1))) != gate:
                    return (f'The {gate} in cell ({square[0]}, {square[1]}){within} at square ({square[2] % SIZE}, '
                            f'{square[2] // SIZE}) doesn\'t lead to a {gate} in level {level_name(to)}.')
        for (cx, cy), squares in level.cells.items():
            for i, char in enumerate(squares):
                name = level.powers.get((cx, cy, i))
                if char == '9' and name not in names:
                    where = f'The 9 in cell ({cx}, {cy}){within} at square ({i % SIZE}, {i // SIZE})'
                    return f'{where} has no power-up chosen.' if name is None else f'{where} gives {name}, which level.h doesn\'t have.'
        pickups = len(level.find('98'))
        if pickups > MAX_PICKUPS:
            return f'{called} has {pickups} 9s and 8s. A level can have up to {MAX_PICKUPS}.'
    return None


def to_cpp(levels, config_h=None):
    """The world as the C++ for level.h: each level's rooms and power-ups, then the list of levels."""
    lines, walls = [], read_wall_names(config_h)
    for k, level in enumerate(levels):
        name = level_name(k)
        lines += [f'// Level {name}', f'constexpr Cell ROOMS_{name}[] = {{']
        for x, y in sorted_cells(level.cells):
            lines.append(f'    {{{x}, {y},')
            for r in range(SIZE):
                row = ''.join(level.cells[(x, y)][r * SIZE:(r + 1) * SIZE])
                lines.append(f'        "{row}"' + ('},' if r == SIZE - 1 else ''))
        lines += ['};', "// Which power-up each '9' gives: {cell x, cell y, square x, square y, power-up}",
                  f'constexpr PowerUpSpot POWER_UPS_{name}[] = {{']
        spots = [(cx, cy, i, power) for (cx, cy, i), power in sorted(level.powers.items())
                 if (cx, cy) in level.cells and level.cells[(cx, cy)][i] == '9']
        for cx, cy, i, power in spots:
            lines.append(f'    {{{cx}, {cy}, {i % SIZE}, {i // SIZE}, POWER_{power}}},')
        if not spots:                              # C++ doesn't allow an empty list
            lines.append('    {0, 0, -1, -1, PowerUp(0)},   // no 9s in this level')
        lines += ['};', "// Where each gate square leads: {cell x, cell y, square x, square y,  the same, in the level it joins}",
                  f'constexpr GateExit EXITS_{name}[] = {{']
        for (cx, cy, i), (tx, ty, j) in sorted(level.exits.items()):
            lines.append(f'    {{{cx}, {cy}, {i % SIZE}, {i // SIZE},  {tx}, {ty}, {j % SIZE}, {j // SIZE}}},')
        if not level.exits:
            lines.append('    {0, 0, -1, -1,  0, 0, -1, -1},   // no gates in this level')
        lines += ['};', '']
    lines += ["// Every level. The game starts in the first. The list in it is which level each gate number joins",
              "// ('1' first): another level, by its place in this list from 0, or -1. Then its wall colors, and",
              "// whether it's nightcloaked.",
              'constexpr Level LEVELS[] = {']
    for k, level in enumerate(levels):
        name = level_name(k)
        gates = ', '.join(str(level.gates.get(gate, -1)) for gate in GATES)
        joins = ', '.join(f'{gate} to {level_name(to)}' for gate, to in sorted(level.gates.items()))
        night = 'true' if level.night else 'false'
        lines.append(f'    {{ROOMS_{name}, lengthOf(ROOMS_{name}), POWER_UPS_{name}, lengthOf(POWER_UPS_{name}), '
                     f'EXITS_{name}, lengthOf(EXITS_{name}), {{{gates}}}, {walls[wall_number(levels, k) % len(walls)]}, {night}}},'
                     + f'   // {name}' + (f': gate {joins}' if joins else '') + (', nightcloaked' if level.night else ''))
    lines.append('};')
    return '\n'.join(lines) + '\n'


def export_to_header(levels, header=None):
    """Replaces the code between the LEVELMAKER markers in level.h (with the wall color names from the
    pixel_config.h beside it)."""
    header = header or LEVEL_H
    with open(header, encoding='utf-8') as f:
        text = f.read()
    start, end = text.find(START_MARK), text.find(END_MARK)
    if start < 0 or end < start:
        raise ValueError(f'{header} is missing the "{START_MARK}" and "{END_MARK}" lines')
    after_start = text.index('\n', start) + 1
    with open(header, 'w', encoding='utf-8') as f:
        f.write(text[:after_start] + to_cpp(levels, os.path.join(os.path.dirname(header), 'pixel_config.h')) + text[end:])


# =====================================================================
# The app icon: the toolbar's 9 button, as it looks in dark mode
# =====================================================================
ICON_SIZES = (16, 32, 64)                    # for the window and popups
ICO_SIZES = (16, 24, 32, 48, 64, 256)        # for gLevelMaker.exe (File Explorer uses the big ones)
# The button's raised edge, sampled from a screenshot of it in dark mode:
# outer light, inner light (top and left), inner dark, outer dark (bottom and right)
BUTTON_EDGES = ((0x93, 0x93, 0x93), (0x6b, 0x6b, 0x6b), (0x29, 0x29, 0x29), (0x11, 0x11, 0x11))


def glyph_coverage(char, size):
    """How much of each pixel the character covers (0 to 255), as a size x size grid.
    On Windows it's drawn in the toolbar's own font. Elsewhere, the game's pixel font."""
    if sys.platform == 'win32':
        try:
            return windows_glyph(char, size)
        except (AttributeError, OSError, ValueError):
            pass
    return pixel_glyph(char, size)


def windows_glyph(char, size):
    """Asks Windows to draw the character in the toolbar's font (FONT), white on black."""
    import ctypes
    from ctypes import wintypes
    gdi32, user32 = ctypes.windll.gdi32, ctypes.windll.user32

    class BITMAPINFOHEADER(ctypes.Structure):
        _fields_ = [('biSize', wintypes.DWORD), ('biWidth', wintypes.LONG), ('biHeight', wintypes.LONG),
                    ('biPlanes', wintypes.WORD), ('biBitCount', wintypes.WORD), ('biCompression', wintypes.DWORD),
                    ('biSizeImage', wintypes.DWORD), ('biXPelsPerMeter', wintypes.LONG), ('biYPelsPerMeter', wintypes.LONG),
                    ('biClrUsed', wintypes.DWORD), ('biClrImportant', wintypes.DWORD)]

    # Exact argument types, so 64-bit Windows handles pass through correctly
    gdi32.CreateCompatibleDC.argtypes, gdi32.CreateCompatibleDC.restype = [wintypes.HDC], wintypes.HDC
    gdi32.CreateDIBSection.argtypes = [wintypes.HDC, ctypes.POINTER(BITMAPINFOHEADER), wintypes.UINT,
                                       ctypes.POINTER(ctypes.c_void_p), wintypes.HANDLE, wintypes.DWORD]
    gdi32.CreateDIBSection.restype = wintypes.HBITMAP
    gdi32.CreateFontW.argtypes = [ctypes.c_int] * 5 + [wintypes.DWORD] * 8 + [wintypes.LPCWSTR]
    gdi32.CreateFontW.restype = wintypes.HFONT
    gdi32.SelectObject.argtypes, gdi32.SelectObject.restype = [wintypes.HDC, wintypes.HGDIOBJ], wintypes.HGDIOBJ
    gdi32.SetBkMode.argtypes = [wintypes.HDC, ctypes.c_int]
    gdi32.SetTextColor.argtypes = [wintypes.HDC, wintypes.COLORREF]
    gdi32.DeleteObject.argtypes = [wintypes.HGDIOBJ]
    gdi32.DeleteDC.argtypes = [wintypes.HDC]
    user32.DrawTextW.argtypes = [wintypes.HDC, wintypes.LPCWSTR, ctypes.c_int, ctypes.POINTER(wintypes.RECT), wintypes.UINT]

    dc = gdi32.CreateCompatibleDC(None)
    info = BITMAPINFOHEADER(ctypes.sizeof(BITMAPINFOHEADER), size, -size, 1, 32, 0, 0, 0, 0, 0, 0)   # top row first
    bits = ctypes.c_void_p()
    bitmap = gdi32.CreateDIBSection(dc, ctypes.byref(info), 0, ctypes.byref(bits), None, 0)
    weight = 700 if 'bold' in FONT else 400
    font = gdi32.CreateFontW(-int(size * 0.75), 0, 0, 0, weight, 0, 0, 0, 1, 0, 0, 4, 0, FONT[0])   # 4 = smooth edges
    try:
        if not dc or not bitmap or not bits.value or not font:
            raise OSError('Windows could not draw the icon')
        gdi32.SelectObject(dc, bitmap)
        gdi32.SelectObject(dc, font)
        gdi32.SetBkMode(dc, 1)                                   # transparent: keep the black background
        gdi32.SetTextColor(dc, 0x00FFFFFF)
        rect = wintypes.RECT(0, 0, size, size)
        user32.DrawTextW(dc, char, 1, ctypes.byref(rect), 0x25)  # centered both ways, on one line
        gdi32.GdiFlush()
        data = ctypes.string_at(bits.value, size * size * 4)     # blue, green, red, unused, for each pixel
    finally:
        for handle in (font, bitmap):
            if handle:
                gdi32.DeleteObject(handle)
        if dc:
            gdi32.DeleteDC(dc)
    return [[data[(y * size + x) * 4 + 1] for x in range(size)] for y in range(size)]


def pixel_glyph(char, size):
    """The character from the game's own 5-row font (font.h), scaled to fill the icon."""
    found = re.search(r"\{'" + re.escape(char) + r"',\s*\{(.*?)\}\}", read_file(FONT_H))
    rows = re.findall(r'"([^"]*)"', found.group(1)) if found else ['###', '#.#', '###', '..#', '###']
    cell = max(1, (size // 2) // len(rows))      # half the icon's height, like on the button
    left = (size - cell * len(rows[0])) // 2
    top = (size - cell * len(rows)) // 2
    grid = [[0] * size for _ in range(size)]
    for r, row in enumerate(rows):
        for c, mark in enumerate(row):
            if mark == '#':
                for y in range(top + r * cell, top + (r + 1) * cell):
                    for x in range(left + c * cell, left + (c + 1) * cell):
                        grid[y][x] = 255
    return grid


def centered(grid):
    """Moves whatever is drawn in the grid to its exact middle."""
    size = len(grid)
    marked = [(y, x) for y in range(size) for x in range(size) if grid[y][x]]
    if not marked:
        return grid
    top, bottom = min(y for y, _ in marked), max(y for y, _ in marked)
    left, right = min(x for _, x in marked), max(x for _, x in marked)
    dy, dx = (size - 1 - bottom - top) // 2, (size - 1 - right - left) // 2
    moved = [[0] * size for _ in range(size)]
    for y, x in marked:
        moved[y + dy][x + dx] = grid[y][x]
    return moved


def icon_pixels(size):
    """The icon as rows of (r, g, b): the dark-mode 9 button, edge to edge."""
    face, text = (tuple(int(THEMES[True][part][i:i + 2], 16) for i in (1, 3, 5)) for part in ('button', 'text'))
    rows = [[tuple(round(f + (t - f) * c / 255) for f, t in zip(face, text)) for c in row]
            for row in centered(glyph_coverage('9', size))]
    edge = max(1, round(size / 14))          # the button is about 28 pixels wide, with a 2-pixel edge
    outer = (edge + 1) // 2
    for ring in range(edge):                 # light on the top and left, dark on the bottom and right
        light, dark = (BUTTON_EDGES[0], BUTTON_EDGES[3]) if ring < outer else (BUTTON_EDGES[1], BUTTON_EDGES[2])
        far = size - 1 - ring
        for k in range(ring, far + 1):
            rows[ring][k] = light if k < far else dark      # top row (its right end belongs to the dark side)
            rows[k][ring] = light                           # left column, all the way down
            rows[far][k] = dark if k > ring else light      # bottom row
            rows[k][far] = dark                             # right column
    return rows


def write_ico(path):
    """Saves the icon as a Windows .ico file (used for gLevelMaker.exe itself)."""
    def png(rows):
        size = len(rows)
        raw = b''.join(b'\x00' + bytes(v for pixel in row for v in pixel + (255,)) for row in rows)
        def chunk(kind, data):
            return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data) & 0xFFFFFFFF)
        return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', size, size, 8, 6, 0, 0, 0))
                + chunk(b'IDAT', zlib.compress(raw)) + chunk(b'IEND', b''))
    images = [png(icon_pixels(size)) for size in ICO_SIZES]
    offset = 6 + 16 * len(images)
    header = struct.pack('<HHH', 0, 1, len(images))
    entries = b''
    for size, image in zip(ICO_SIZES, images):
        entries += struct.pack('<BBBBHHII', size % 256, size % 256, 0, 0, 1, 32, len(image), offset)
        offset += len(image)
    with open(path, 'wb') as f:
        f.write(header + entries + b''.join(images))


# =====================================================================
# The memory meter: how much of the ESP32's RAM and storage the level uses
# =====================================================================
# All of the program's variables (the ESP32's own included) must fit in one region
# of RAM: 0x2c200 bytes, minus 0xdb5c held for Bluetooth (ESP-IDF's esp32 memory.ld).
RAM_START = 0x3FFB0000 + 0xdb5c              # where that region starts
RAM_LIMIT = 0x2c200 - 0xdb5c                 # 124,580 bytes
BUILD_CHECK_MS = 3000                        # how often to look for a new Arduino build
STORAGE_LIMIT = 1310720                      # the default partition scheme's app space
MAX_PICKUPS = 255                            # see the static_assert in level.h


def config_define(name, default, config_h=None):
    """A number #define'd in pixel_config.h, like MAX_PLAYERS."""
    found = re.search(r'#define ' + name + r'\s+(\d+)', read_file(config_h or CONFIG_H))
    return int(found.group(1)) if found else default


PLAYERS = config_define('MAX_PLAYERS', 6)
found = re.search(r'const int MAX_PILES\s*=\s*(\d+)', read_file(os.path.join(SKETCH, 'game.cpp')))
PILES = int(found.group(1)) if found else 32
PICKUP_RAM = -(-(4 * PLAYERS + PILES) // 8)   # a bit in each player's lists (taken, carrying, and both as they
                                              # came into the level) and in each pile
# What things cost, measured from compiled builds (rounded up a little, to be safe).
# Only one level is in RAM at a time, so the game keeps room for the most of each thing that
# any one level has; but '9's and '8's (WORLDWIDE) are remembered for the whole world. Storage
# holds every level. Every other block is free: it just changes a character in a room already paid for.
COSTS = {
    'room':  {'ram': 265, 'storage': 93},    # tiles, pickupId, their health, and timers (+ the map, in storage)
    'mover': {'ram': 44, 'storage': 0},      # a Mover
    'nine':  {'ram': PICKUP_RAM, 'storage': 22},   # what it is, in PICKUPS (+ its line in POWER_UPS)
    'eight': {'ram': PICKUP_RAM, 'storage': 2},
    'hunter': {'ram': 400, 'storage': 0},    # a Hunter, and a spare set of enemy timers for the room it keeps awake
    'boss': {'ram': 80, 'storage': 0},       # the boss's own Hunter (he is a 'b' in one state; the rest of him is always there)
    'entrance': {'ram': 20, 'storage': 0},   # an Entrance (a doorway, from one side), and b's route-planning notes for it
    'gate': {'ram': 0, 'storage': 32},       # its line in EXITS: where it leads
    'level': {'ram': 0, 'storage': 32},      # its line in LEVELS
}
WORLDWIDE = ('nine', 'eight', 'gate', 'level')
# Before calibrating: the ESP32's WiFi and system code, plus the game's fixed variables
# (about 1,200 bytes of them for each player: their state, enemy timers, and a connection)
ESTIMATE = {'ram_base': 58700, 'storage_base': 1000000, 'storage_limit': STORAGE_LIMIT, 'calibrated': False, 'build_time': 0}


def count_entrances(cells):
    """Doorways: runs of squares side by side on the shared edge of two neighbouring rooms, with nothing
    permanent in the way on either side, each counted from both rooms. 'b' plans its routes through
    these (the same count as forEachEntrance() in level.h)."""
    passable = lambda t: t not in 'wzZfq' + GATES
    edge = lambda side, k: (k, k * SIZE + SIZE - 1, (SIZE - 1) * SIZE + k, k * SIZE)[side]
    sides = ((0, -1), (1, 0), (0, 1), (-1, 0))
    n = 0
    for (cx, cy), room in cells.items():
        for side, (dx, dy) in enumerate(sides):
            other = cells.get((cx + dx, cy + dy))
            if other:
                run = ''.join('o' if passable(room[edge(side, k)]) and passable(other[edge((side + 2) % 4, k)]) else ' '
                              for k in range(SIZE))
                n += len(run.split())               # side by side ones are one doorway
    return n


def level_counts(cells):
    """How many of each costly thing a level has."""
    squares = [c for room in cells.values() for c in room]
    return {'room': len(cells), 'mover': sum(squares.count(c) for c in 'xyXY'),
            'nine': squares.count('9'), 'eight': squares.count('8'), 'hunter': squares.count('b'), 'boss': squares.count(BOSS),
            'entrance': count_entrances(cells), 'gate': sum(squares.count(c) for c in GATES), 'level': 1}


def world_usage(levels):
    """(RAM, storage) the world itself needs, on top of the fixed amount."""
    counts = [level_counts(level.cells) for level in levels]
    total = {thing: sum(c[thing] for c in counts) for thing in COSTS}
    most = {thing: max(c[thing] for c in counts) for thing in COSTS}
    ram = sum(cost['ram'] * (total if thing in WORLDWIDE else most)[thing] for thing, cost in COSTS.items())
    return ram, sum(cost['storage'] * total[thing] for thing, cost in COSTS.items())


def read_header_world(header=None):
    """The world that's in level.h right now (the one Arduino compiled), as levels. Also reads
    level.h from before there were levels (one 'LEVEL' list of rooms)."""
    text = read_file(header or LEVEL_H)
    start, end = text.find(START_MARK), text.find(END_MARK)
    if start < 0 or end < start:
        raise ValueError('level.h has no LEVELMAKER markers')
    block = text[start:end]
    levels = []
    for rooms in re.split(r'constexpr Cell (?:ROOMS_[A-Z]+|LEVEL)\[\] = \{', block)[1:]:
        cells = {}
        for x, y, rows in re.findall(r'\{(-?\d+), (-?\d+),\s*((?:"[^"]*"\s*)+)\}', rooms.split('};')[0]):
            cells[(int(x), int(y))] = list(''.join(re.findall(r'"([^"]*)"', rows)))
        levels.append(Level(cells))
    table = re.search(r'constexpr Level LEVELS\[\] = \{(.*?)\n\};', block, re.S)
    for k, line in enumerate(table.group(1).strip().splitlines() if table else []):
        joins = re.search(r'\{(-?\d+(?:,\s*-?\d+)*)\}(?:,\s*\w+,\s*(true|false))?\},', line.split('//')[0])
        if k < len(levels) and joins:
            levels[k].gates = {gate: int(to) for gate, to in zip(GATES, joins.group(1).split(',')) if int(to) >= 0}
            levels[k].night = joins.group(2) == 'true'
    if not levels or not all(level.cells for level in levels):
        raise ValueError('level.h has no rooms')
    return levels


def parse_arduino_output(text):
    """The two numbers Arduino prints after compiling: (sketch bytes, storage maximum, global variable bytes)."""
    number = lambda pattern: re.search(pattern, text.replace(',', ''))
    sketch = number(r'Sketch uses (\d+) bytes.*?Maximum is (\d+) bytes')
    globals_ = number(r'Global variables use (\d+) bytes')
    if not sketch or not globals_:
        raise ValueError('Paste the lines that start "Sketch uses" and "Global variables use".')
    return int(sketch.group(1)), int(sketch.group(2)), int(globals_.group(1))


def calibrate(text, header=None):
    """Works out the fixed amounts from Arduino's numbers and the world they were for."""
    sketch, storage_limit, globals_ = parse_arduino_output(text)
    ram, storage = world_usage(read_header_world(header))
    return {'ram_base': globals_ - ram, 'storage_base': sketch - storage, 'storage_limit': storage_limit,
            'calibrated': True, 'build_time': 0}


# ---------- Calibrating by itself, from Arduino's build files ----------
def arduino_builds_folder():
    """Where Arduino IDE 2 keeps its builds (the folder in its compile messages)."""
    if sys.platform == 'win32':
        return os.path.join(os.environ.get('LOCALAPPDATA', ''), 'arduino', 'sketches')
    if sys.platform == 'darwin':
        return os.path.expanduser('~/Library/Caches/arduino/sketches')
    return os.path.expanduser('~/.cache/arduino/sketches')


def latest_build(folder=None):
    """Arduino's newest build of this sketch: its .elf file, or None. A build counts if its
    copy of the sketch (in its 'sketch' folder) has this game's level.h."""
    builds = []
    for elf in glob.glob(os.path.join(folder or arduino_builds_folder(), '*', '*.ino.elf')):
        if START_MARK in read_file(os.path.join(os.path.dirname(elf), 'sketch', 'level.h')):
            builds.append(elf)
    return max(builds, key=os.path.getmtime) if builds else None


def elf_ram_used(path):
    """How full the RAM region is in a compiled ESP32 program: every section of memory the
    program reserves (SHF_ALLOC) that lives in that region, added up."""
    with open(path, 'rb') as f:
        header = f.read(52)
        if header[:4] != b'\x7fELF' or header[4] != 1 or header[5] != 1:
            raise ValueError('not a 32-bit ESP32 program')
        section_table, = struct.unpack_from('<I', header, 0x20)
        entry_size, count = struct.unpack_from('<HH', header, 0x2E)
        used = 0
        for k in range(count):
            f.seek(section_table + k * entry_size)
            _, _, flags, address, _, size = struct.unpack('<IIIIII', f.read(24))
            if flags & 0x2 and RAM_START <= address < RAM_START + RAM_LIMIT:
                used += size
    return used


def partition_app_size(path):
    """The app's space from Arduino's partitions.csv (the first 'app' row), or None."""
    for line in read_file(path).splitlines():
        cells = [cell.strip() for cell in line.split('#')[0].split(',')]
        if len(cells) >= 5 and cells[1] == 'app':
            size = cells[4].upper()
            scale = 1024 * 1024 if size.endswith('M') else 1024 if size.endswith('K') else 1
            return int(size.rstrip('MK'), 0) * scale
    return None


def calibrate_from_build(elf):
    """The fixed amounts, from a build: what it measured, minus what its own world costs."""
    folder = os.path.dirname(elf)
    ram, storage = world_usage(read_header_world(os.path.join(folder, 'sketch', 'level.h')))
    program = elf[:-len('.elf')] + '.bin'
    storage_used = os.path.getsize(program) if os.path.exists(program) else storage + ESTIMATE['storage_base']
    return {'ram_base': elf_ram_used(elf) - ram, 'storage_base': storage_used - storage,
            'storage_limit': partition_app_size(os.path.join(folder, 'partitions.csv')) or STORAGE_LIMIT,
            'calibrated': True, 'build_time': os.path.getmtime(elf)}


def load_calibration(path=None):
    try:
        with open(path or CALIBRATION) as f:
            saved = json.load(f)
        return {key: saved.get(key, 0) if key == 'build_time' else saved[key] for key in ESTIMATE}
    except (OSError, ValueError, KeyError, TypeError):
        return dict(ESTIMATE)


# =====================================================================
# The test tool: play some of the level's cells right away, with a chosen player
# =====================================================================
def test_world(levels, number, chosen, start):
    """The world for a test: the chosen cells of level 'number' as its first level, with the player start
    moved to start = (cell x, cell y, square). Then, from each level their gates join, the rooms those
    gates lead to (and that level's U's room, where gates into it lead), so you can test going through
    them and back. Gates leading anywhere else are walls in the test. Each level keeps its wall colors
    and its night."""
    picked = {number: set(chosen)}
    for square, to in sorted(levels[number].exits.items()):
        if square[:2] in chosen:
            picked.setdefault(levels[number].gates[levels[number].at(square)], set()).add(to[:2])
    for k in picked:
        if k != number:
            picked[k] |= {square[:2] for square in levels[k].find('U')}
    order = [number] + sorted(k for k in picked if k != number)
    renumber = {k: n for n, k in enumerate(order)}
    world = []
    for k in order:
        level = levels[k]
        cells = {key: list(level.cells[key]) for key in picked[k]}
        if k == number:
            cells = {key: [EMPTY if c in STARTS else c for c in squares] for key, squares in cells.items()}
            cells[start[:2]][start[2]] = 'u'
        gates = {gate: renumber[to] for gate, to in level.gates.items() if to in renumber}
        exits = {square: to for square, to in level.exits.items()
                 if square[:2] in cells and level.gates[level.at(square)] in renumber and to[:2] in picked[level.gates[level.at(square)]]}
        world.append(Level(cells, {key: name for key, name in level.powers.items() if key[:2] in cells}, gates, exits=exits,
                           night=level.night, walls=wall_number(levels, k)))
    return world


def test_player_header(keys, health, swords, power_ups):
    """test_player.h: the test player's stats, given to them every time they spawn."""
    lines = ["// Written by Gambeson Level Maker's test tool. The test player starts with these.",
             'void applyTestPlayer(Player& p) {',
             f'    p.keys = {keys};',
             f'    p.hp = p.maxHp = {health};',
             f'    p.upgrades.swords = {swords};']
    lines += [f'    givePowerUp(p, POWER_{name}, false);' for name in power_ups]
    return '\n'.join(lines + ['}']) + '\n'


def find_compiler():
    """g++, from w64devkit in the parent folder (like PlayOnComputer.bat) or the PATH."""
    devkit = os.path.join(PARENT, 'w64devkit', 'bin', 'g++.exe')
    return devkit if os.path.exists(devkit) else shutil.which('g++')


def prepare_test(levels, keys, health, swords, power_ups):
    """Copies the sketch to simulator/test_build with the test level in it.
    Returns the steps that build it, and the program they make (see build_steps)."""
    if os.path.isdir(TEST_BUILD):
        shutil.rmtree(TEST_BUILD)
    shutil.copytree(SKETCH, TEST_BUILD)
    export_to_header(levels, os.path.join(TEST_BUILD, 'level.h'))
    with open(os.path.join(TEST_BUILD, 'test_player.h'), 'w', encoding='utf-8') as f:
        f.write(test_player_header(keys, health, swords, power_ups))
    program = os.path.join(TEST_BUILD, 'GambesonTest' + ('.exe' if sys.platform == 'win32' else ''))
    # The simulator's own two files, and every .cpp in the sketch (like Arduino, so a new one is never left out)
    sources = [os.path.join(SIMULATOR, 'main.cpp'), os.path.join(SIMULATOR, 'runtime.cpp')] + \
              sorted(glob.glob(os.path.join(TEST_BUILD, '*.cpp')))
    flags = ['-std=gnu++17', '-O1', '-DGAMBESON_SIMULATOR', '-DGAMBESON_TEST',
             '-I' + os.path.join(SIMULATOR, 'esp32'), '-I' + TEST_BUILD]
    return build_steps(sources, flags, program), program


def build_steps(sources, flags, program):
    """One step per source file (compiling it), then one that links them into the program,
    so the progress bar can say what's happening. Each step is (what it's doing, its command,
    its weight): a file's size stands in for how long it takes to compile."""
    objects = os.path.join(os.path.dirname(program), 'objects')
    os.makedirs(objects, exist_ok=True)
    compiler, steps, made = find_compiler(), [], []
    for source in sources:
        name = os.path.basename(source)
        made.append(os.path.join(objects, os.path.splitext(name)[0] + '.o'))
        steps.append((f'Compiling {name}', [compiler] + flags + ['-c', source, '-o', made[-1]], os.path.getsize(source)))
    link = [compiler] + made + ['-o', program] + (['-lws2_32'] if sys.platform == 'win32' else [])
    steps.append(('Linking it all together', link, max(1, sum(weight for _, _, weight in steps) // 10)))
    return steps


# =====================================================================
# Toolbar icons, drawn with shapes so they work everywhere and follow the theme
# =====================================================================
def draw_icon(canvas, name, color, background, size=BUTTON - 4):
    """Draws an icon (designed in a 28 x 26 space), then fits it into a size x size square."""
    canvas.delete('all')
    draw_icon_shape(canvas, name, color, background)
    k = size / 28
    canvas.scale('all', 0, 0, k, k)
    canvas.move('all', 0, (size - 26 * k) / 2)


def draw_icon_shape(canvas, name, color, background):
    if name == 'undo':                       # an arrow going counterclockwise: from the top, around to the right
        canvas.create_arc(6, 5, 22, 21, start=90, extent=270, style='arc', outline=color, width=2)
        canvas.create_line(22, 14, 22, 7, arrow='last', arrowshape=(6, 7, 4), fill=color, width=2)   # at the arc's end
    elif name == DELETE:                     # a garbage can
        canvas.create_line(6, 7, 22, 7, fill=color, width=2)
        canvas.create_rectangle(11, 4, 17, 7, outline=color, width=2)
        canvas.create_polygon(8, 9, 20, 9, 18, 23, 10, 23, outline=color, fill='', width=2)
        for x in (12, 14, 16):
            canvas.create_line(x, 12, x, 20, fill=color)
    elif name == 'info':                     # a lowercase i in a circle
        canvas.create_oval(4, 3, 24, 23, outline=color, width=2)
        canvas.create_text(14, 13, text='i', fill=color, font=('Georgia', 10, 'bold'))
    elif name == 'close':                    # an X
        canvas.create_line(8, 7, 20, 19, fill=color, width=2)
        canvas.create_line(20, 7, 8, 19, fill=color, width=2)
    elif name in ('minus', 'plus'):          # zoom out and in
        canvas.create_line(8, 13, 20, 13, fill=color, width=2)
        if name == 'plus':
            canvas.create_line(14, 7, 14, 19, fill=color, width=2)
    elif name == TEST:                       # a play button
        canvas.create_polygon(9, 5, 22, 13, 9, 21, outline=color, fill=color, width=1)
    elif name == 'eye_open':
        canvas.create_oval(4, 7, 24, 19, outline=color, width=2)
        canvas.create_oval(10, 9, 18, 17, outline=color, fill=color)
    elif name == 'eye_closed':
        canvas.create_arc(4, 3, 24, 17, start=200, extent=140, style='arc', outline=color, width=2)
        for x0, x1 in ((8, 6), (14, 14), (20, 22)):
            canvas.create_line(x0, 16, x1, 21, fill=color, width=2)
    elif name == 'world':                    # three levels, joined by gates
        for x, y in ((3, 3), (18, 3), (10, 16)):
            canvas.create_rectangle(x, y, x + 7, y + 7, outline=color, width=2)
        canvas.create_line(10, 6, 18, 6, fill=color, width=2)
        canvas.create_line(7, 10, 11, 16, fill=color, width=2)
        canvas.create_line(21, 10, 17, 16, fill=color, width=2)
    elif name == 'moon':                     # dark mode is on
        canvas.create_oval(6, 5, 22, 21, outline=color, fill=color)
        canvas.create_oval(11, 2, 27, 18, outline=background, fill=background)
    elif name == 'sun':                      # dark mode is off
        canvas.create_oval(9, 8, 19, 18, outline=color, fill=color)
        for dx, dy in ((0, -1), (1, -1), (1, 0), (1, 1), (0, 1), (-1, 1), (-1, 0), (-1, -1)):
            canvas.create_line(14 + 7 * dx, 13 + 7 * dy, 14 + 10 * dx, 13 + 10 * dy, fill=color, width=2)


class Tooltip:
    """A little box that appears next to a widget while the mouse is over it."""

    def __init__(self, widget, text, theme):
        self.widget, self.text, self.theme, self.tip = widget, text, theme, None
        widget.bind('<Enter>', self.show, add='+')
        widget.bind('<Leave>', self.hide, add='+')

    def show(self, _event=None):
        if self.tip:
            return
        self.tip = tk.Toplevel(self.widget)
        self.tip.wm_overrideredirect(True)
        tk.Label(self.tip, text=self.text, justify='left', wraplength=300, bg=self.theme('tip_bg'),
                 fg=self.theme('tip_fg'), relief='solid', borderwidth=1, padx=6, pady=4).pack()
        # Beside the widget, on its right; but never off the screen: then on its left, and up from the bottom
        self.tip.update_idletasks()
        w, h = self.tip.winfo_reqwidth(), self.tip.winfo_reqheight()
        left, top = self.widget.winfo_rootx(), self.widget.winfo_rooty()
        x = left + self.widget.winfo_width() + 6
        if x + w > self.widget.winfo_screenwidth() - 4:
            x = max(4, left - w - 6)
        y = max(4, min(top, self.widget.winfo_screenheight() - h - 40))   # (40: room for the taskbar)
        self.tip.wm_geometry(f'+{x}+{y}')

    def hide(self, _event=None):
        if self.tip:
            self.tip.destroy()
            self.tip = None


# =====================================================================
# The app
# =====================================================================
class LevelMaker(tk.Tk):
    def __init__(self):
        super().__init__()
        self.geometry('1100x780')
        first = Level({(0, 0): blank_cell()})
        first.cells[(0, 0)][4 * SIZE + 4] = 'u'
        self.levels, self.current = [first], 0   # the world, and which level is being edited
        self.world_view = False              # showing the world view instead of a level
        self.world_press = None              # a level being clicked or dragged in the world view (see on_world_press)
        self.notice = ''                     # something to tell you, kept on the status line until your next click
        self.path, self.dirty, self.tool = None, False, 'w'
        self.history = []                    # snapshots for undo, newest last
        self.system_dark = system_prefers_dark()
        self.dark, self.previewing, self.timer = self.system_dark, False, None
        self.zoom, self.zoom_timer, self.zoom_anchor = 1.0, None, None
        self.kinds = read_power_kinds()      # [(name, description)] from level.h
        self.looks = GameLooks()
        self.preview = Preview(self.looks)
        self.rects, self.texts, self.labels = {}, {}, {}   # (cell x, cell y, square) -> canvas items
        self.test_cells = set()              # cells picked for testing (Shift+click with the test tool)
        self.delete_cells = set()            # cells picked for deleting (Shift+click with the delete tool)
        self.test_settings = {'keys': 0, 'health': self.looks.number('START_HP', 1), 'swords': 0, 'power_ups': set()}
        self.build_process = self.test_process = None
        self.build_timer, self.progress_shown = None, None   # the test build's next check, and what its popup says
        self.shown_colors = {}               # what each square's preview color is right now
        self.icon_images = []                # kept here so Python doesn't throw them away
        for size in ICON_SIZES:
            image = tk.PhotoImage(width=size, height=size)
            image.put(' '.join('{' + ' '.join('#%02x%02x%02x' % pixel for pixel in row) + '}' for row in icon_pixels(size)))
            self.icon_images.append(image)
        self.iconphoto(True, *self.icon_images)   # True: popups get it too
        self.build_menu()
        self.build_toolbar()
        self.build_canvas()
        self.protocol('WM_DELETE_WINDOW', self.quit_app)
        self.apply_theme()
        self.update_title()
        self.after(THEME_CHECK_MS, self.follow_system_theme)

    # ---------- The level being edited: cells and powers are its own ----------
    @property
    def edited(self):
        return self.levels[self.current]

    @property
    def cells(self):
        return self.edited.cells

    @cells.setter
    def cells(self, cells):
        self.edited.cells = cells

    @property
    def powers(self):
        return self.edited.powers

    @powers.setter
    def powers(self, powers):
        self.edited.powers = powers

    # ---------- Zoom: squares and gaps scale with it ----------
    @property
    def sq(self):
        return max(3, round(SQUARE * self.zoom))

    @property
    def gap(self):
        return max(2, round(GAP * self.zoom))

    @property
    def cell_px(self):
        return SIZE * self.sq

    @property
    def step(self):
        return self.cell_px + self.gap

    @property
    def square_font(self):
        return (FONT[0], max(5, round(FONT[1] * self.zoom)), FONT[2])

    def min_zoom(self):
        """As far out as fits ZOOM_FIT_CELLS x ZOOM_FIT_CELLS cells in the canvas (never more than 100%).
        Squares and gaps are whole pixels, so it checks the rounded sizes really fit."""
        room = min(self.canvas.winfo_width(), self.canvas.winfo_height())
        zoom = min(1.0, room / ZOOM_FIT_CELLS / STEP)
        while zoom > 0.05:
            sq, gap = max(3, round(SQUARE * zoom)), max(2, round(GAP * zoom))
            if gap + ZOOM_FIT_CELLS * (SIZE * sq + gap) <= room:
                break
            zoom -= 0.005
        return max(0.05, zoom)

    def set_zoom(self, zoom, x=None, y=None):
        """Zooms, keeping the point at (x, y) on the canvas (or its middle) where it is.

        Redrawing the whole level is slow (thousands of shapes), and a trackpad pinch sends dozens of
        small zooms a second. So while you zoom, what's drawn is just stretched, which is quick, and
        once you stop for ZOOM_SETTLE_MS it's redrawn properly (see finish_zoom)."""
        zoom = max(self.min_zoom(), min(ZOOM_MAX, zoom))
        if abs(zoom - self.zoom) < 1e-3 or self.world_view:   # (the world view doesn't zoom)
            return
        if x is None:
            x, y = self.canvas.winfo_width() / 2, self.canvas.winfo_height() / 2
        fx, fy = self.canvas.canvasx(x), self.canvas.canvasy(y)
        if not self.zoom_timer:              # where the point is in the level, in cells, to put it back exactly
            self.zoom_anchor = (x, y, (fx - self.gap) / self.step, (fy - self.gap) / self.step)
        else:
            self.after_cancel(self.zoom_timer)
            self.zoom_anchor = (x, y) + self.zoom_anchor[2:] if (x, y) == self.zoom_anchor[:2] else \
                (x, y, (fx - self.gap) / self.step, (fy - self.gap) / self.step)
        k = zoom / self.zoom
        self.zoom = zoom
        self.canvas.scale('all', 0, 0, k, k)  # the quick stretch
        self.canvas.config(scrollregion=(0, 0, self.gap + (self.max_x - self.min_x + 1) * self.step,
                                         self.gap + (self.max_y - self.min_y + 1) * self.step))
        self.canvas.xview_scroll(round(fx * k - fx), 'units')
        self.canvas.yview_scroll(round(fy * k - fy), 'units')
        self.zoom_label.config(text=f'{round(self.zoom * 100)}%')
        self.zoom_timer = self.after(ZOOM_SETTLE_MS, self.finish_zoom)

    def finish_zoom(self):
        """The proper redraw, once the zooming stops, with the point you zoomed around put back exactly."""
        self.zoom_timer = None
        x, y, lx, ly = self.zoom_anchor
        self.redraw()
        self.canvas.xview_scroll(round(self.gap + lx * self.step - self.canvas.canvasx(x)), 'units')
        self.canvas.yview_scroll(round(self.gap + ly * self.step - self.canvas.canvasy(y)), 'units')

    def on_zoom_wheel(self, event):
        """A trackpad pinch (it comes as Ctrl + scrolling) or Ctrl + the mouse wheel."""
        if event.num == 4:
            notches = 1
        elif event.num == 5:
            notches = -1
        else:
            notches = event.delta / 120       # trackpads send small steps, wheels 120 a notch
        self.set_zoom(self.zoom * 1.1 ** notches, event.x, event.y)

    # ---------- Layout ----------
    def add_menu(self, name):
        """One of the menus along the top (drawn by tkinter instead of Windows, so it can follow dark mode)."""
        button = tk.Menubutton(self.menu_bar, text=name, padx=10, pady=3, relief='flat')
        button.pack(side='left')
        menu = tk.Menu(button, tearoff=0)
        button.config(menu=menu)
        self.menu_widgets += [button, menu]
        return menu

    def build_menu(self):
        self.menu_bar, self.menu_widgets = tk.Frame(self), []
        self.menu_bar.pack(side='top', fill='x')
        self.file_menu = self.add_menu('File')
        self.file_menu.add_command(label='Open...', accelerator='Ctrl+O', command=self.open_file)
        self.file_menu.add_command(label='Save...', accelerator='Ctrl+S', command=self.save_file)
        self.file_menu.add_command(label='Export to level.h', accelerator='Ctrl+E', command=self.export)
        self.view_menu = self.add_menu('View')
        self.view_menu.add_command(label='World view', accelerator='Ctrl+W', command=self.toggle_world)
        self.sorted_tools = tk.BooleanVar(value=True)
        self.view_menu.add_checkbutton(label='Blocks in alphabetical order', variable=self.sorted_tools,
                                       command=self.build_tiles)
        self.level_menu = self.add_menu('Level')
        self.night = tk.BooleanVar(value=False)
        self.level_menu.add_checkbutton(label='Nightcloaked', variable=self.night, command=self.toggle_night)
        self.bind_all('<Control-w>', lambda e: self.toggle_world())
        self.bind_all('<Control-o>', lambda e: self.open_file())
        self.bind_all('<Control-s>', lambda e: self.save_file())
        self.bind_all('<Control-e>', lambda e: self.export())
        self.bind_all('<Control-z>', lambda e: self.undo())
        self.bind('<Key>', self.on_key)

    def build_toolbar(self):
        self.bar = tk.Frame(self, padx=6, pady=6)
        self.bar.pack(side='left', fill='y')
        self.tile_frame, self.icon_frame = tk.Frame(self.bar), tk.Frame(self.bar)
        self.tile_frame.pack(side='top', anchor='w')
        self.icon_frame.pack(side='top', anchor='w', pady=(10, 0))
        self.tool_widgets, self.icons, self.tile_buttons = {}, {}, []
        self.build_tiles()
        row = 0
        buttons = [
            (DELETE, row, 0, lambda e: self.select_tool(DELETE),
             'Delete tool (Delete key): click a cell to delete it. Asks first if anything is in it. '
             'Shift+click cells first to delete several at once, with one question.'),
            (TEST, row, 1, lambda e: self.select_tool(TEST),
             'Test tool: click a cell to play it right away, with the keys, health, and upgrades you choose. '
             'Shift+click cells first to test several together.'),
            ('undo', row + 1, 0, lambda e: self.undo(), f'Undo the last block you placed (Ctrl+Z). Remembers {UNDO_STEPS}.'),
            ('eye', row + 1, 1, lambda e: self.toggle_preview(),
             'Color preview: shows every square in its game colors, animated like the game.'),
            ('theme', row + 2, 0, lambda e: self.toggle_dark(), 'Dark mode on or off.'),
            ('world', row + 2, 1, lambda e: self.toggle_world(),
             'World view (Ctrl+W): every level, and the gates between them. Click a level to edit it, drag one to move '
             'it, right-click one for more.'),
        ]
        for name, r, column, action, tip in buttons:
            icon = self.icon_button(self.icon_frame)
            icon.grid(row=r, column=column, padx=2, pady=2)
            icon.bind('<Button-1>', action)
            Tooltip(icon, tip, self.theme)
            self.icons[name] = icon
        self.tool_widgets[DELETE] = self.icons[DELETE]
        self.tool_widgets[TEST] = self.icons[TEST]

    def build_tiles(self):
        """The block buttons. In alphabetical order (View menu): capitals, each beside its lowercase
        letter, then the digits; letters that aren't blocks yet are grayed out. Otherwise, TILES' order."""
        for label in self.tile_buttons:
            label.master.destroy()
        self.tile_buttons = []
        for char in [c for c in self.tool_widgets if c not in (DELETE, TEST)]:
            del self.tool_widgets[char]
        tips = dict(TILES)
        if self.sorted_tools.get():
            across = 2 * SORTED_PAIRS_PER_ROW
            letters = [c for pair in zip(string.ascii_uppercase, string.ascii_lowercase) for c in pair]
            places = [(c, n // across, n % across) for n, c in enumerate(letters)]
            below = -(-len(letters) // across)
            places += [(c, below + n // across, n % across) for n, c in enumerate(string.digits)]
        else:
            places = [(c, n // 2, n % 2) for n, (c, _) in enumerate(TILES)]
        for char, row, column in places:
            label = self.square_button(self.tile_frame, text=char, font=FONT)
            label.master.grid(row=row, column=column, padx=2, pady=2)
            self.tile_buttons.append(label)
            if char in tips:
                label.bind('<Button-1>', lambda e, c=char: self.select_tool(c))
                Tooltip(label, tips[char], self.theme)
                self.tool_widgets[char] = label
            else:                               # not a block (yet): grayed out, and it does nothing
                label.config(state='disabled')
        if hasattr(self, 'canvas'):             # (once the window's built)
            self.style_toolbar()

    def square_button(self, master, **options):
        """A raised square button with text: a BUTTON x BUTTON frame, the label filling it."""
        frame = tk.Frame(master, width=BUTTON, height=BUTTON)
        frame.pack_propagate(False)
        label = tk.Label(frame, relief='raised', borderwidth=2, **options)
        label.pack(fill='both', expand=True)
        return label

    def icon_button(self, master):
        """A raised square button with an icon drawn on it (see draw_icon)."""
        return tk.Canvas(master, width=BUTTON - 4, height=BUTTON - 4, highlightthickness=0, relief='raised', borderwidth=2)

    def build_canvas(self):
        self.status = tk.Label(self, anchor='w', padx=8)
        self.status.pack(side='bottom', fill='x')
        self.build_meter()
        area = tk.Frame(self)
        area.pack(side='left', fill='both', expand=True)
        self.canvas = tk.Canvas(area, highlightthickness=0, xscrollincrement=1, yscrollincrement=1)
        down = ttk.Scrollbar(area, orient='vertical', command=self.canvas.yview)       # ttk: these follow the theme
        across = ttk.Scrollbar(area, orient='horizontal', command=self.canvas.xview)
        self.canvas.config(yscrollcommand=down.set, xscrollcommand=across.set)
        down.pack(side='right', fill='y')
        across.pack(side='bottom', fill='x')
        self.canvas.pack(side='left', fill='both', expand=True)
        for sequence, handler in [('<Motion>', self.on_hover), ('<Leave>', self.on_leave),
                                  ('<Button-1>', self.on_click), ('<B1-Motion>', self.on_paint),
                                  ('<ButtonRelease-1>', self.on_release),
                                  ('<Button-3>', self.on_right_click), ('<MouseWheel>', self.on_wheel),
                                  ('<Shift-MouseWheel>', self.on_wheel), ('<Control-MouseWheel>', self.on_zoom_wheel),
                                  ('<Control-Button-4>', self.on_zoom_wheel), ('<Control-Button-5>', self.on_zoom_wheel)]:
            self.canvas.bind(sequence, handler)
        # Bottom right, over the canvas: the zoom (-, percent, +) and the i that opens the capacity tab
        self.corner = tk.Frame(area)
        self.corner.place(relx=1.0, rely=1.0, anchor='se', x=-24, y=-24)
        self.zoom_out, self.zoom_in = self.icon_button(self.corner), self.icon_button(self.corner)
        self.zoom_label = tk.Label(self.corner, text='100%', width=5, font=('Segoe UI', 10, 'bold'))
        self.info_button = self.icon_button(self.corner)
        for widget, gap in ((self.zoom_out, 0), (self.zoom_label, 0), (self.zoom_in, 0), (self.info_button, 8)):
            widget.pack(side='left', padx=(gap, 0))
        self.zoom_out.bind('<Button-1>', lambda e: self.set_zoom(round(self.zoom * 10 - 1) / 10))
        self.zoom_in.bind('<Button-1>', lambda e: self.set_zoom(round(self.zoom * 10 + 1) / 10))
        self.info_button.bind('<Button-1>', lambda e: self.show_meter(not self.meter_open))
        Tooltip(self.zoom_out, 'Zoom out (or pinch, or Ctrl + scroll)', self.theme)
        Tooltip(self.zoom_in, 'Zoom in (or pinch, or Ctrl + scroll)', self.theme)
        Tooltip(self.info_button, 'How much memory the level uses (click again to close)', self.theme)
        # Top left, over the canvas: which level this is, once there's more than one. Click it for the world view.
        self.level_tag = tk.Label(area, font=('Segoe UI', 10, 'bold'), padx=8, pady=3, cursor='hand2')
        self.level_tag.bind('<Button-1>', lambda e: self.toggle_world())
        Tooltip(self.level_tag, 'The world view: every level, and the gates between them (Ctrl+W)', self.theme)
        # Top right, over the canvas: what a test build is doing (see show_progress)
        self.progress = tk.Frame(area, padx=10, pady=8)
        self.progress_label = tk.Label(self.progress, anchor='w', justify='left', font=('Segoe UI', 9))
        self.progress_label.pack(fill='x')
        self.progress_bar = tk.Canvas(self.progress, width=METER_BAR_PX, height=7, highlightthickness=0)
        self.progress_bar.pack(anchor='w', pady=(4, 0))

    def build_meter(self):
        """The panel on the right: how much RAM and storage the level uses, and what things cost."""
        self.memory = load_calibration()
        self.meter = tk.Frame(self, padx=10, pady=8)     # shown by the i button (see show_meter)
        self.meter_open = False
        self.meter_labels, self.box_labels = [], []
        header = tk.Frame(self.meter)
        header.pack(fill='x', pady=(0, 8))
        self.meter_frames = [header]
        title = tk.Label(header, text='Capacity', anchor='w', font=('Segoe UI', 11, 'bold'))
        title.pack(side='left')
        self.meter_labels.append(title)
        self.close_button = self.icon_button(header)
        self.close_button.pack(side='right')
        self.close_button.bind('<Button-1>', lambda e: self.show_meter(False))

        def box():                          # a darker box, set apart from the next
            frame = tk.Frame(self.meter, padx=10, pady=8)
            frame.pack(fill='x', pady=(0, 10))
            return frame

        def label(master, bold=False):
            widget = tk.Label(master, anchor='w', justify='left', wraplength=METER_BAR_PX,
                              font=('Segoe UI', 9, 'bold' if bold else 'normal'))
            widget.pack(fill='x')
            self.box_labels.append(widget)
            return widget

        self.capacity_box, self.costs_box = box(), box()
        self.bars = {}
        self.bar_titles = {}
        for kind, title in (('ram', 'RAM for the game'), ('storage', 'Program storage')):
            self.bar_titles[kind] = (label(self.capacity_box, bold=True), title)
            bar = tk.Canvas(self.capacity_box, width=METER_BAR_PX, height=7, highlightthickness=0)
            bar.pack(anchor='w', pady=2)
            self.bars[kind] = (bar, label(self.capacity_box), label(self.capacity_box))
        self.meter_note = label(self.capacity_box)
        self.calibrate_button = tk.Button(self.capacity_box, text='Paste Arduino\'s numbers...', command=self.ask_calibrate)
        self.calibrate_button.pack(anchor='w', pady=(6, 0))
        # What things cost: folded up until you click its heading
        self.costs_open = False
        self.costs_heading = label(self.costs_box, bold=True)
        self.costs_heading.bind('<Button-1>', lambda e: self.show_costs(not self.costs_open))
        self.cost_text = tk.Label(self.costs_box, anchor='w', justify='left', wraplength=METER_BAR_PX, font=('Segoe UI', 9))
        self.box_labels.append(self.cost_text)
        self.show_costs(False)
        self.after(0, self.watch_builds)

    def show_meter(self, show):
        """The capacity tab: the i button opens and closes it (it moves over beside the tab), and so does its X."""
        self.meter_open = show
        if show:
            self.meter.pack(side='right', fill='y', before=self.canvas.master)
        else:
            self.meter.pack_forget()

    def show_costs(self, show):
        """Unfolds or folds up 'What things cost'."""
        self.costs_open = show
        self.costs_heading.config(text=('\u25be' if show else '\u25b8') + '  What things cost')
        if show:
            self.cost_text.pack(fill='x', pady=(4, 0))
        else:
            self.cost_text.pack_forget()

    def update_meter(self):
        """Recounts the world and redraws the meter. The costs say how many more of each thing fit in
        the level being edited: up to the most any level has, a thing costs no more RAM (that's already
        kept for the biggest level), only storage."""
        counts = [level_counts(level.cells) for level in self.levels]
        here = counts[self.current]
        ram, storage = world_usage(self.levels)
        used = {'ram': ram + self.memory['ram_base'], 'storage': storage + self.memory['storage_base']}
        limit = {'ram': RAM_LIMIT, 'storage': self.memory['storage_limit']}
        left = {kind: limit[kind] - used[kind] for kind in used}
        several = len(self.levels) > 1
        for kind, (bar, numbers, remaining) in self.bars.items():
            share = used[kind] / limit[kind]
            color = '#3fb950' if share < 0.75 else '#d29922' if share < 0.9 else '#f85149'
            bar.delete('all')
            bar.create_rectangle(0, 0, METER_BAR_PX, 7, fill=self.theme('grid'), outline='')
            bar.create_rectangle(0, 0, round(METER_BAR_PX * min(share, 1)), 7, fill=color, outline='')
            numbers.config(text=f'{used[kind]:,} of {limit[kind]:,} bytes ({share:.0%})')
            if left[kind] >= 0:
                remaining.config(text=f'{left[kind]:,} bytes left', fg=self.theme('text'))
            else:
                remaining.config(text=f'Over by {-left[kind]:,} bytes: it won\'t build!', fg='#f85149')
        for kind, (title, whole) in self.bar_titles.items():
            title.config(text=whole + (('  (the biggest level)' if kind == 'ram' else '  (every level)') if several else ''))
        pickups = here['nine'] + here['eight']
        lines = []
        for thing, name in (('room', 'Room'), ('mover', 'Moving wall (x y X Y)'), ('nine', '9'), ('eight', '8'),
                            ('hunter', 'b'), ('entrance', 'Doorway between rooms'), ('gate', 'Gate square')):
            cost = COSTS[thing]
            most = max(c[thing] for c in counts)
            fits = []
            if cost['ram']:
                spare = max(0, left['ram']) // cost['ram']
                fits.append(spare if thing in WORLDWIDE else spare + most - here[thing])
            if cost['storage']:
                fits.append(max(0, left['storage']) // cost['storage'])
            more = min(fits)
            if thing in ('nine', 'eight'):
                more = min(more, MAX_PICKUPS - pickups)
            price = ' + '.join(f'{cost[kind]} B {label}' for kind, label in (('ram', 'RAM'), ('storage', 'storage')) if cost[kind])
            if several:
                total = sum(c[thing] for c in counts)
                lines.append(f'{name}: {price}\n    {here[thing]:,} here ({total:,} in all), {more:,} more fit here')
            else:
                lines.append(f'{name}: {price}\n    {here[thing]:,} used, {more:,} more fit')
        new_level = COSTS['level']['storage'] + COSTS['room']['storage'] + 2 * COSTS['gate']['storage']
        lines.append(f'New level, with its first cell and a gate each way: {new_level} B storage (RAM only grows for '
                     f'the biggest level)\n    {len(counts):,} in the world, {max(0, left["storage"]) // new_level:,} more fit')
        lines.append(f'9s and 8s together{" here" if several else ""}: {pickups} of {MAX_PICKUPS}')
        lines.append('Every other block: free')
        self.cost_text.config(text='\n'.join(lines))
        if self.memory['build_time']:
            when = time.strftime('%b %d, %H:%M', time.localtime(self.memory['build_time']))
            note = f"\nExact, from Arduino's build at {when}. It updates by itself each time you compile."
        elif self.memory['calibrated']:
            note = "\nCalibrated with Arduino's numbers."
        else:
            note = ("\nEstimated: the ESP32's own share is a close guess. Compile the sketch in Arduino "
                    "(with USE_HOTSPOT 1) and this becomes exact by itself.")
        self.meter_note.config(text=note)

    def watch_builds(self):
        """Every few seconds: if Arduino has built the sketch since last time, calibrate from it."""
        try:
            elf = latest_build()
            if elf and os.path.getmtime(elf) != self.memory['build_time']:
                self.save_memory(calibrate_from_build(elf))
        except (OSError, ValueError, struct.error):
            pass                              # a build being written right now, or not this game's
        self.after(BUILD_CHECK_MS, self.watch_builds)

    def save_memory(self, memory):
        self.memory = memory
        try:
            with open(CALIBRATION, 'w') as f:
                json.dump(memory, f)
        except OSError:
            pass                              # still calibrated until the Level Maker closes
        self.update_meter()

    def ask_calibrate(self):
        """Paste Arduino's compile output, so the meter knows exactly what the ESP32's own code uses."""
        bg, text = self.theme('bar'), self.theme('text')
        win = self.popup('Calibrate', None)
        tk.Label(win, text='Export this level, compile the sketch in Arduino, then paste the lines it prints\n'
                           '("Sketch uses ..." and "Global variables use ...") here:', justify='left',
                 padx=10, pady=8, bg=bg, fg=text).pack()
        box = tk.Text(win, width=70, height=6, bg=self.theme('field'), fg=text, insertbackground=text)
        box.pack(padx=10)

        def done():
            try:
                memory = calibrate(box.get('1.0', 'end'))
            except ValueError as error:
                messagebox.showerror('Calibrate', str(error))
                return
            win.destroy()
            self.save_memory(memory)

        self.popup_buttons(win, 'Calibrate', done)

    def select_tool(self, tool):
        self.tool = tool
        self.style_toolbar()
        self.update_level_tag()

    # ---------- Theme ----------
    def theme(self, part):
        return THEMES[self.dark][part]

    def toggle_dark(self):
        self.dark = not self.dark
        self.apply_theme()

    def follow_system_theme(self):
        """When the computer switches dark or light mode, switch too. (The moon/sun
        button still works; it lasts until the computer switches again.)"""
        now_dark = system_prefers_dark()
        if now_dark != self.system_dark:
            self.system_dark = self.dark = now_dark
            self.apply_theme()
        self.after(THEME_CHECK_MS, self.follow_system_theme)

    def apply_theme(self):
        bar, text, hover = self.theme('bar'), self.theme('text'), self.theme('button')
        self.menu_bar.config(bg=bar)
        for widget in self.menu_widgets:
            widget.config(bg=bar, fg=text, activebackground=hover, activeforeground=text)
        for frame in (self.tile_frame, self.icon_frame):
            frame.config(bg=bar)
        self.bar.config(bg=bar)
        self.meter.config(bg=bar)
        for widget in self.meter_frames:
            widget.config(bg=bar)
        for widget in self.meter_labels:
            widget.config(bg=bar, fg=text)
        box = self.theme('box')
        for widget in (self.capacity_box, self.costs_box):
            widget.config(bg=box)
        for widget in self.box_labels:
            widget.config(bg=box, fg=text)
        for canvas, _, _ in self.bars.values():
            canvas.config(bg=box)
        self.calibrate_button.config(bg=hover, fg=text, activebackground=self.theme('selected'), activeforeground=text)
        self.status.config(bg=self.theme('status_bg'), fg=self.theme('status_fg'))
        self.canvas.config(bg=self.theme('canvas'))
        style = ttk.Style(self)              # the power-up dropdown
        style.theme_use('clam')              # a ttk theme that allows custom colors
        style.configure('TCombobox', background=hover, foreground=text, arrowcolor=text, fieldbackground=self.theme('field'))
        style.map('TCombobox', fieldbackground=[('readonly', self.theme('field'))], foreground=[('readonly', text)],
                  selectbackground=[('readonly', self.theme('field'))], selectforeground=[('readonly', text)])
        self.option_add('*TCombobox*Listbox.background', self.theme('field'))
        self.option_add('*TCombobox*Listbox.foreground', text)
        for orient in ('Vertical', 'Horizontal'):
            style.configure(f'{orient}.TScrollbar', background=hover, troughcolor=self.theme('canvas'), bordercolor=bar,
                            arrowcolor=text, lightcolor=hover, darkcolor=hover)
            style.map(f'{orient}.TScrollbar', background=[('active', self.theme('selected'))])
        self.corner.config(bg=self.theme('canvas'))
        for widget in (self.progress, self.progress_label, self.progress_bar):
            widget.config(bg=bar)
        self.progress_label.config(fg=text)
        if self.progress_shown:
            self.show_progress(*self.progress_shown)
        self.zoom_label.config(bg=self.theme('canvas'), fg=text)
        self.level_tag.config(bg=hover, fg=text)
        for icon, name in ((self.zoom_out, 'minus'), (self.zoom_in, 'plus'), (self.info_button, 'info'), (self.close_button, 'close')):
            icon.config(bg=hover)
            draw_icon(icon, name, text, hover)
        self.style_toolbar()
        self.redraw()
        match_title_bar(self, self.dark)

    def style_toolbar(self):
        for label in self.tile_buttons:
            if label.cget('state') == 'disabled':
                label.config(bg=self.theme('ghost'), disabledforeground=self.theme('ghost_line'), relief='flat')
        for tool, widget in self.tool_widgets.items():
            chosen = tool == self.tool
            widget.config(bg=self.theme('selected') if chosen else self.theme('button'), relief='sunken' if chosen else 'raised')
            if tool not in (DELETE, TEST):
                widget.config(fg=self.theme('text'))
        for name, icon in self.icons.items():
            if name not in (DELETE, TEST):
                icon.config(bg=self.theme('selected') if name == 'world' and self.world_view else self.theme('button'))
            shape = {'eye': 'eye_open' if self.previewing else 'eye_closed', 'theme': 'moon' if self.dark else 'sun'}.get(name, name)
            draw_icon(icon, shape, self.theme('icon'), icon.cget('bg'))

    # ---------- Drawing ----------
    def origin(self, cx, cy):
        """Top-left screen pixel of a cell."""
        return self.gap + (cx - self.min_x) * self.step, self.gap + (cy - self.min_y) * self.step

    def redraw(self):
        """Draws every cell, plus a ring of dashed cells around them that you can click to create.
        (Or, in the world view, every level.)"""
        self.update_level_tag()
        c = self.canvas
        c.delete('all')
        self.rects, self.texts, self.labels, self.shown_colors = {}, {}, {}, {}
        if self.world_view:
            self.draw_world()
            return
        xs = [x for x, _ in self.cells] or [0]
        ys = [y for _, y in self.cells] or [0]
        self.min_x, self.max_x, self.min_y, self.max_y = min(xs) - 1, max(xs) + 1, min(ys) - 1, max(ys) + 1
        for cy in range(self.min_y, self.max_y + 1):
            for cx in range(self.min_x, self.max_x + 1):
                ox, oy = self.origin(cx, cy)
                if (cx, cy) not in self.cells:
                    c.create_rectangle(ox, oy, ox + self.cell_px, oy + self.cell_px, fill=self.theme('ghost'),
                                       outline=self.theme('ghost_line'), dash=(4, 4))
                    c.create_text(ox + self.cell_px / 2, oy + self.cell_px / 2, text='+', fill=self.theme('ghost_line'), font=('Consolas', max(8, round(28 * self.zoom))))
                    continue
                for i, char in enumerate(self.cells[(cx, cy)]):
                    x0, y0 = ox + (i % SIZE) * self.sq, oy + (i // SIZE) * self.sq
                    key = (cx, cy, i)
                    self.rects[key] = c.create_rectangle(x0, y0, x0 + self.sq, y0 + self.sq, fill=self.theme('square'), outline=self.theme('grid'))
                    if char != EMPTY:               # (empty squares have no letter: no item, so less to draw)
                        self.make_letter(key, char)
                    if self.zoom >= 0.6:            # (too small to read below that: not made at all)
                        self.labels[key] = c.create_text(x0 + self.sq / 2, y0 + self.sq - 4 * self.zoom, text='',
                                                         font=('Consolas', max(5, round(6 * self.zoom))), fill='#d040a8',
                                                         state='hidden' if self.previewing else 'normal')
                    self.update_label(cx, cy, i)
        for picked, color in ((self.test_cells, '#4aa3ff'), (self.delete_cells, '#e03030')):   # picked cells stay outlined
            for cx, cy in picked & set(self.cells):
                ox, oy = self.origin(cx, cy)
                c.create_rectangle(ox - 2, oy - 2, ox + self.cell_px + 2, oy + self.cell_px + 2, outline=color, width=3)
        self.cell_box = c.create_rectangle(0, 0, 0, 0, outline='#2f6fd6', width=3, state='hidden')
        self.square_box = c.create_rectangle(0, 0, 0, 0, outline='#e03030', width=2, state='hidden')
        width = self.gap + (self.max_x - self.min_x + 1) * self.step
        height = self.gap + (self.max_y - self.min_y + 1) * self.step
        c.config(scrollregion=(0, 0, width, height))
        if self.previewing:
            self.paint_preview()
        self.update_meter()

    @staticmethod
    def shown(char):
        return '' if char == EMPTY else char

    def make_letter(self, key, char):
        """The letter on a square (only squares with something in them have one)."""
        cx, cy, i = key
        ox, oy = self.origin(cx, cy)
        x0, y0 = ox + (i % SIZE) * self.sq, oy + (i // SIZE) * self.sq
        self.texts[key] = self.canvas.create_text(x0 + self.sq / 2, y0 + self.sq / 2 - 2, text=self.shown(char), font=self.square_font,
                                                  fill=self.theme('text'), state='hidden' if self.previewing else 'normal')

    def set_square(self, cx, cy, i, char):
        self.cells[(cx, cy)][i] = char
        if char != '9':
            self.powers.pop((cx, cy, i), None)
        key = (cx, cy, i)
        if key in self.texts and char == EMPTY:
            self.canvas.delete(self.texts.pop(key))
        elif key in self.texts:
            self.canvas.itemconfig(self.texts[key], text=self.shown(char))
        elif char != EMPTY:
            self.make_letter(key, char)
            if getattr(self, 'cell_box', None):
                self.canvas.tag_lower(self.texts[key], self.cell_box)   # under the hover outlines
        self.update_label(cx, cy, i)
        self.shown_colors.pop((cx, cy, i), None)
        self.mark_dirty()
        self.update_meter()

    def update_label(self, cx, cy, i):
        """Under a 9: the first three letters of the power-up it gives. Under a gate: the level it leads to."""
        if (cx, cy, i) not in self.labels:   # (below 60% zoom there are none)
            return
        char = self.cells[(cx, cy)][i]
        if char in GATES:
            to = self.edited.gates.get(char)
            text = '?' if to is None else level_name(to)
        else:
            text = self.powers.get((cx, cy, i), '')[:3]
        self.canvas.itemconfig(self.labels[(cx, cy, i)], text=text)

    # ---------- Color preview ----------
    def toggle_preview(self):
        self.previewing = not self.previewing
        if self.timer:                      # never more than one animation running
            self.after_cancel(self.timer)
            self.timer = None
        self.style_toolbar()
        self.redraw()
        if self.previewing:
            self.animate()

    def animate(self):
        self.paint_preview()
        self.timer = self.after(PREVIEW_MS, self.animate)

    def paint_preview(self):
        """Colors every square for this moment. Only squares that changed are updated."""
        now = time.monotonic() * 1000
        self.preview.tick(now)
        walls, night = wall_number(self.levels, self.current), self.edited.night
        for (cx, cy, i), rect in self.rects.items():
            squares = self.cells[(cx, cy)]
            color = self.preview.color(squares[i], (cx, cy, i), now, walls, by_fire(squares, i) if night else None)
            if self.shown_colors.get((cx, cy, i)) != color:
                self.canvas.itemconfig(rect, fill=color)
                self.shown_colors[(cx, cy, i)] = color

    # ---------- Undo ----------
    def remember(self):
        """Saves the world before a change, so undo can bring it back."""
        self.history.append(([level.copy() for level in self.levels], self.current))
        del self.history[:-UNDO_STEPS]

    def undo(self):
        if not self.history:
            return
        self.levels, self.current = self.history.pop()
        self.redraw()
        self.mark_dirty()

    # ---------- Keyboard and mouse ----------
    def on_key(self, event):
        if event.keysym == 'Delete':
            self.select_tool(DELETE)
        elif event.char and event.char in self.tool_widgets:
            self.select_tool(event.char)

    def spot(self, event):
        """(cell x, cell y, square index) under the mouse, or None if it's between cells."""
        px, py = self.canvas.canvasx(event.x) - self.gap, self.canvas.canvasy(event.y) - self.gap
        gx, rx = divmod(int(px), self.step)
        gy, ry = divmod(int(py), self.step)
        cx, cy = gx + self.min_x, gy + self.min_y
        if px < 0 or py < 0 or rx >= self.cell_px or ry >= self.cell_px or cx > self.max_x or cy > self.max_y:
            return None
        return cx, cy, (ry // self.sq) * SIZE + rx // self.sq

    def on_hover(self, event):
        if self.world_view:
            k = self.world_level_at(event)
            if k is None:
                self.status.config(text='')
                return
            level = self.levels[k]
            leads = ', '.join(f'{gate} to {level_name(to)}' for gate, to in sorted(level.gates.items()))
            self.status.config(text=f'Level {level_name(k)}: {len(level.cells)} cells' + (f', gates {leads}' if leads else '')
                               + '.   Click to edit it, drag to move it, right-click for more.')
            return
        spot = self.spot(event)
        if not spot:
            self.on_leave()
            return
        cx, cy, i = spot
        ox, oy = self.origin(cx, cy)
        sx, sy = ox + (i % SIZE) * self.sq, oy + (i // SIZE) * self.sq
        whole_cell = self.tool in (DELETE, TEST)            # these tools work on whole cells
        if whole_cell and (cx, cy) not in self.cells:
            self.on_leave()
            return
        self.canvas.coords(self.cell_box, ox - 2, oy - 2, ox + self.cell_px + 2, oy + self.cell_px + 2)
        self.canvas.coords(self.square_box, sx, sy, sx + self.sq, sy + self.sq)
        self.canvas.itemconfig(self.cell_box, state='normal', outline='#e03030' if self.tool == DELETE else '#2f6fd6')
        self.canvas.itemconfig(self.square_box, state='hidden' if whole_cell else 'normal')
        note = '   (click to create this cell)' if (cx, cy) not in self.cells else ''
        if (cx, cy, i) in self.powers:
            note += f'   this 9 gives {self.powers[(cx, cy, i)]}'
        char = self.cells[(cx, cy)][i] if (cx, cy) in self.cells else EMPTY
        if char in GATES:
            to = self.edited.gates.get(char)
            there = self.edited.exits.get((cx, cy, i))
            note += f'   gate {char} leads ' + ('nowhere' if to is None or not there else
                                                f'to level {level_name(to)}, cell ({there[0]}, {there[1]}), '
                                                f'square ({there[2] % SIZE}, {there[2] // SIZE})')
        where = f'Level {level_name(self.current)}   ' if len(self.levels) > 1 else ''
        self.status.config(text=f'{where}Cell ({cx}, {cy})   square ({i % SIZE}, {i // SIZE}){note}'
                                + (f'      {self.notice}' if self.notice else ''))

    def on_leave(self, _event=None):
        self.status.config(text='')
        if self.world_view:
            return
        self.canvas.itemconfig(self.cell_box, state='hidden')
        self.canvas.itemconfig(self.square_box, state='hidden')

    def tell(self, text):
        """Puts a notice on the status line, which stays there (after where the mouse is) until your next click."""
        self.notice = text
        self.status.config(text=text)

    def on_click(self, event):
        self.notice = ''
        if self.world_view:
            self.on_world_press(event)
        else:
            self.on_paint(event, clicked=True)

    def on_paint(self, event, clicked=False):
        if self.world_view:
            self.on_world_drag(event)
            return
        spot = self.spot(event)
        one_click_tool = self.tool in ('9', DELETE, TEST) or self.tool in GATES   # these act on clicks, not drags
        if not spot or (one_click_tool and not clicked):
            return
        cx, cy, i = spot
        if self.tool == DELETE:
            if (cx, cy) not in self.cells:
                return
            if event.state & 0x1:           # Shift: pick (or unpick) it, to delete several at once
                self.delete_cells ^= {(cx, cy)}
                self.redraw()
                self.on_hover(event)
            else:
                self.ask_delete_cells((self.delete_cells & set(self.cells)) | {(cx, cy)})
            return
        if self.tool == TEST:
            if (cx, cy) not in self.cells:
                return
            if event.state & 0x1:           # Shift: pick (or unpick) it, and keep picking
                self.test_cells ^= {(cx, cy)}
                self.redraw()
                self.on_hover(event)
            else:
                self.ask_test(self.current, (self.test_cells & set(self.cells)) | {(cx, cy)}, (cx, cy), event)
            return
        if self.tool == '9':
            self.ask_power_up(cx, cy, i, event)
            return
        if (cx, cy) in self.cells and self.cells[(cx, cy)][i] == self.tool:
            return                          # nothing to change
        if self.tool == 'p' and (i % SIZE in (0, SIZE - 1) or i // SIZE in (0, SIZE - 1)):
            self.tell("A p can't go on a cell's border (it never spreads there either).")
            return
        if self.tool == BOSS and self.current == 0:
            self.tell("Level A can't have a boss: it's where the game starts. Put him in another level (place a gate to make one).")
            return
        if self.tool in GATES:              # a gate: where does it lead?
            self.place_gate(cx, cy, i, event)
            return
        self.remember()
        self.place(cx, cy, i, self.tool)
        self.on_hover(event)

    def place(self, cx, cy, i, char):
        """Puts a block on a square, making its cell first if it's a dashed one. A start (u or U), or the
        boss, moves here from anywhere else in the level: a level has one of each, at most (see ONLY_ONE)."""
        if (cx, cy) not in self.cells:      # clicking a dashed cell creates it
            before = self.origin(cx, cy)
            self.cells[(cx, cy)] = blank_cell()
            self.redraw()
            self.keep_in_place(cx, cy, before)
        if self.cells[(cx, cy)][i] in GATES:   # painting over a gate removes it (see remove_gates)
            self.remove_gates([(cx, cy, i)])
        group = next((chars for chars in ONLY_ONE if char in chars), '')
        for x, y, j in self.edited.find(group) if group else []:
            self.set_square(x, y, j, EMPTY)
        self.set_square(cx, cy, i, char)

    def keep_in_place(self, cx, cy, before):
        """After the grid grows left or up, scroll so the clicked cell stays under the mouse."""
        after = self.origin(cx, cy)
        self.canvas.xview_scroll(int(after[0] - before[0]), 'units')
        self.canvas.yview_scroll(int(after[1] - before[1]), 'units')

    def popup(self, title, event):
        """A small themed window next to the mouse. The level waits until it's closed."""
        win = tk.Toplevel(self, bg=self.theme('bar'))
        win.title(title)
        win.transient(self)
        win.resizable(False, False)
        if event:
            win.geometry(f'+{event.x_root + 12}+{event.y_root + 12}')
        else:
            win.geometry(f'+{self.winfo_rootx() + 120}+{self.winfo_rooty() + 120}')
        return win

    def popup_buttons(self, win, ok_label, ok):
        """OK and Cancel along the bottom; Enter and Escape do the same."""
        text = self.theme('text')
        buttons = tk.Frame(win, pady=8, bg=self.theme('bar'))
        buttons.pack()
        look = dict(width=8, bg=self.theme('button'), fg=text, activebackground=self.theme('selected'), activeforeground=text)
        tk.Button(buttons, text=ok_label, command=ok, **look).pack(side='left', padx=4)
        tk.Button(buttons, text='Cancel', command=win.destroy, **look).pack(side='left', padx=4)
        win.bind('<Return>', lambda e: ok())
        win.bind('<Escape>', lambda e: win.destroy())
        match_title_bar(win, self.dark)
        win.grab_set()

    def ask_power_up(self, cx, cy, i, event):
        """A popup with a dropdown of every power-up. OK places the 9."""
        if not self.kinds:
            messagebox.showerror('No power-ups found', f'Could not read "enum PowerUp" from {LEVEL_H}.')
            return
        names = [name for name, _ in self.kinds]
        about = dict(self.kinds)
        bg, text = self.theme('bar'), self.theme('text')
        win = self.popup('Power-up', event)
        tk.Label(win, text=f'Which power-up does the 9 at cell ({cx}, {cy}), square ({i % SIZE}, {i // SIZE}) give?',
                 padx=10, pady=8, bg=bg, fg=text).pack()
        choice = ttk.Combobox(win, values=names, state='readonly', width=24)
        choice.set(self.powers.get((cx, cy, i), names[0]))
        choice.pack(padx=10)
        description = tk.Label(win, text=about[choice.get()], wraplength=320, fg=self.theme('dim_text'), bg=bg, padx=10, pady=6)
        description.pack()
        choice.bind('<<ComboboxSelected>>', lambda e: description.config(text=about[choice.get()]))

        def place():
            name = choice.get()             # read it before closing: the dropdown goes away with the window
            win.destroy()
            self.remember()
            if (cx, cy) not in self.cells or self.cells[(cx, cy)][i] != '9':
                self.place(cx, cy, i, '9')
            self.powers[(cx, cy, i)] = name
            self.update_label(cx, cy, i)
            self.mark_dirty()

        self.popup_buttons(win, 'OK', place)

    def place_gate(self, cx, cy, i, event):
        """A gate: if this level's gate of that number already joins a level, it leads to a square of the
        same gate there (asked, if there's more than one). If not, a popup asks which level it joins."""
        gate = self.tool
        to = self.edited.gates.get(gate)
        if to is None:
            self.ask_gate_level(cx, cy, i, event)
            return
        choices = self.levels[to].find(gate)
        if len(choices) > 1:
            self.ask_gate_exit((cx, cy, i), event, placing=True)
            return
        self.remember()
        self.place(cx, cy, i, gate)
        self.edited.exits[(cx, cy, i)] = choices[0]

    def ask_gate_level(self, cx, cy, i, event):
        """A gate number this level doesn't have yet: a popup asks which level it joins, a new one (added
        to the world) or any level it could (see levels_free_for). That level's gate of the same number
        joins back here: in a new level, it's in the middle of its first cell; in another, it's put in
        for you (place more there, or move it, as you like). OK places this one."""
        gate = self.tool
        new = f'A new level, {level_name(len(self.levels))}'
        choices = [new] + [f'Level {level_name(k)}' for k in levels_free_for(self.levels, self.current, gate)]
        bg, text = self.theme('bar'), self.theme('text')
        win = self.popup('Gate', event)
        tk.Label(win, text=f'Which level does gate {gate} join level {level_name(self.current)} to?', padx=10, pady=8,
                 bg=bg, fg=text).pack()
        choice = ttk.Combobox(win, values=choices, state='readonly', width=24)
        choice.set(new)
        choice.pack(padx=10)
        tk.Label(win, text=f'Its gate {gate} will join back here. Each gate number joins a level to one other, and two '
                           'levels are joined by one number.', wraplength=320, fg=self.theme('dim_text'), bg=bg,
                 padx=10, pady=6).pack()

        def go():
            picked = choice.get()           # read it before closing: the dropdown goes away with the window
            win.destroy()
            self.remember()
            if picked == new:
                to = len(self.levels)
                self.levels.append(Level({(0, 0): blank_cell()}, spot=free_spot(self.levels, self.edited.spot)))
                where = (0, 0, SIZE * SIZE // 2)
            else:
                to = level_number(picked.split()[-1])
                where = gate_spot(self.levels[to])
            self.levels[to].cells[where[:2]][where[2]] = gate
            link(self.levels, self.current, gate, to)
            self.place(cx, cy, i, gate)
            self.edited.exits[(cx, cy, i)] = where
            self.levels[to].exits[where] = (cx, cy, i)
            self.redraw()                   # (the level's name goes up in the corner)
            self.tell(f'Gate {gate} now joins level {level_name(to)}, where its {gate} is in cell ({where[0]}, {where[1]}) '
                      f'at square ({where[2] % SIZE}, {where[2] // SIZE}).')

        self.popup_buttons(win, 'OK', go)

    def ask_gate_exit(self, square, event, placing=False):
        """Which square of its gate, in the level its number joins, a gate square leads to: a popup with a
        little map of each level, the gate's squares as dots, and arrows for where each leads. Click a dot
        in the other level to choose. placing: the gate isn't there yet, and OK puts it there too."""
        gate = self.tool if placing else self.edited.at(square)
        to = self.edited.gates[gate]
        choices = self.levels[to].find(gate)
        bg, text = self.theme('bar'), self.theme('text')
        win = self.popup('Gate', event)
        tk.Label(win, text=f'Which {gate} in level {level_name(to)} does this one lead to? Click it.',
                 padx=10, pady=8, bg=bg, fg=text).pack()
        canvas = tk.Canvas(win, width=2 * GATE_MAP[0] + GATE_MAP_GAP, height=GATE_MAP[1] + 30, highlightthickness=0,
                           bg=self.theme('canvas'))
        canvas.pack(padx=10)
        now = self.edited.exits.get(square)
        chosen = {'square': now if now in choices else choices[0], 'dots': {}}
        tk.Label(win, text=f'Arrows show where each {gate} leads: cyan from level {level_name(self.current)}, gray from level '
                           f'{level_name(to)}. Yours is the thick one.', wraplength=2 * GATE_MAP[0], fg=self.theme('dim_text'),
                 bg=bg, padx=10, pady=6).pack()

        def draw():
            chosen['dots'] = self.draw_gate_map(canvas, square, gate, to, chosen['square'])

        def click(e):                       # the nearest dot in the other level, if the click's on one
            near = min(chosen['dots'], key=lambda s: (chosen['dots'][s][0] - e.x) ** 2 + (chosen['dots'][s][1] - e.y) ** 2)
            x, y = chosen['dots'][near]
            if (x - e.x) ** 2 + (y - e.y) ** 2 <= 14 ** 2:
                chosen['square'] = near
                draw()

        canvas.bind('<Button-1>', click)
        draw()

        def go():
            win.destroy()
            self.remember()
            if placing:
                self.place(*square, gate)
            self.edited.exits[square] = chosen['square']
            self.mark_dirty()

        self.popup_buttons(win, 'OK', go)

    def draw_gate_map(self, c, square, gate, to, picked):
        """The gate popup's picture: on the left, the level being edited; on the right, the level the gate
        joins. Each is its cells, small, with a dot on each square of the gate, and arrows for where each
        leads (this one, to 'picked', thick). Returns where the right-hand dots are: {square: (x, y)}."""
        c.delete('all')
        here, there = self.edited, self.levels[to]
        dots = {}                           # (side, square) -> where its dot is
        for side, (level, number) in enumerate(((here, self.current), (there, to))):
            left = side * (GATE_MAP[0] + GATE_MAP_GAP)
            cells = set(level.cells) | ({square[:2]} if side == 0 else set())   # (a dashed cell, about to be made)
            xs, ys = [x for x, _ in cells], [y for _, y in cells]
            wide, tall = max(xs) - min(xs) + 1, max(ys) - min(ys) + 1
            px = min(8.0, (GATE_MAP[0] - 10) / (wide * SIZE), (GATE_MAP[1] - 10) / (tall * SIZE))   # pixels per square
            ox = left + (GATE_MAP[0] - wide * SIZE * px) / 2
            oy = 24 + (GATE_MAP[1] - tall * SIZE * px) / 2
            where = lambda s: (ox + ((s[0] - min(xs)) * SIZE + s[2] % SIZE + 0.5) * px,
                               oy + ((s[1] - min(ys)) * SIZE + s[2] // SIZE + 0.5) * px)
            c.create_text(left + GATE_MAP[0] / 2, 10, text=f'Level {level_name(number)}', fill=self.theme('text'), font=FONT)
            for cx, cy in cells:
                x0, y0 = ox + (cx - min(xs)) * SIZE * px, oy + (cy - min(ys)) * SIZE * px
                c.create_rectangle(x0, y0, x0 + SIZE * px, y0 + SIZE * px, fill=self.theme('square'), outline=self.theme('grid'))
            for s in set(level.find(gate)) | ({square} if side == 0 else set()):
                dots[(side, s)] = where(s)

        def arrow(start, end, color, width, bend):
            (x0, y0), (x1, y1) = start, end
            c.create_line(x0, y0, (x0 + x1) / 2, (y0 + y1) / 2 + bend, x1, y1, smooth=True, arrow='last',
                          arrowshape=(10, 12, 4), fill=color, width=width)

        for s, target in here.exits.items():   # where each square of the gate leads, both ways
            if s != square and (0, s) in dots and (1, target) in dots:
                arrow(dots[(0, s)], dots[(1, target)], GATE_LINE, 1, -30)
        for s, target in there.exits.items():
            if (1, s) in dots and (0, target) in dots:
                arrow(dots[(1, s)], dots[(0, target)], self.theme('dim_text'), 1, 30)
        arrow(dots[(0, square)], dots[(1, picked)], self.theme('selected'), 3, -30)
        for (side, s), (x, y) in dots.items():
            ring = self.theme('selected') if (side, s) in ((0, square), (1, picked)) else self.theme('canvas')
            c.create_oval(x - 6, y - 6, x + 6, y + 6, fill=GATE_LINE, outline=ring, width=3,
                          tags=('dot', f'{side}:{s[0]},{s[1]},{s[2]}'))
        return {s: xy for (side, s), xy in dots.items() if side == 1}

    # ---------- The world view: every level as a square, joined by lines for their gates ----------
    def toggle_world(self):
        self.world_view, self.world_press = not self.world_view, None
        if self.world_view:
            self.tool = EMPTY                   # (clicking a level edits it; pick the test tool there to test one)
        self.canvas.xview_moveto(0)
        self.canvas.yview_moveto(0)
        self.style_toolbar()
        self.redraw()

    def open_level(self, number):
        """Edits another level (cells picked for testing or deleting were the old level's)."""
        self.current, self.world_view, self.world_press = number, False, None
        self.test_cells, self.delete_cells = set(), set()
        self.canvas.xview_moveto(0)
        self.canvas.yview_moveto(0)
        self.style_toolbar()
        self.redraw()

    def update_level_tag(self):
        """The top left corner: the level's name (with only one, how to add another), or in the world view, what to do.
        (And the Level menu shows whether this level is nightcloaked.)"""
        if self.world_view:
            text = 'World: click a level to test it' if self.tool == TEST else 'World: click a level to edit it'
        else:
            text = f'Level {level_name(self.current)}' if len(self.levels) > 1 else 'Place a gate to add a level'
            text += ', nightcloaked' if self.edited.night else ''
        self.level_tag.config(text=text)
        self.level_tag.place(x=24, y=24)
        self.night.set(self.edited.night)

    def toggle_night(self):
        """Nightcloaks the level being edited, or lifts it (see COLOR_NIGHT in pixel_config.h)."""
        self.remember()
        self.edited.night = self.night.get()
        self.mark_dirty()
        self.redraw()

    def world_origin(self, number):
        """Top-left pixel of a level's square in the world view (one being dragged: wherever it is now)."""
        press = self.world_press
        if press and press['dragged'] and press['number'] == number:
            return press['at']
        x, y = self.levels[number].spot
        return WORLD_GAP + (x - self.world_min[0]) * WORLD_STEP, WORLD_GAP + (y - self.world_min[1]) * WORLD_STEP

    def draw_world(self):
        c = self.canvas
        spots = [level.spot for level in self.levels]
        self.world_min = (min(x for x, _ in spots), min(y for _, y in spots))
        middle = lambda k: tuple(v + WORLD_BOX / 2 for v in self.world_origin(k))
        for k, level in enumerate(self.levels):   # a line for each gate number joining two levels, labeled with it
            for gate, to in sorted(level.gates.items()):
                if k > to:
                    continue
                (ax, ay), (bx, by) = middle(k), middle(to)
                mx, my = (ax + bx) / 2, (ay + by) / 2
                length = max(1.0, ((bx - ax) ** 2 + (by - ay) ** 2) ** 0.5)
                across = (-(by - ay) / length, (bx - ax) / length)
                for (sx, sy), number in (((ax, ay), k), ((bx, by), to)):   # each side: a line per square, side by side
                    n = min(LINES_PER_SIDE, len(self.levels[number].find(gate)))
                    for j in range(n):
                        off = (j - (n - 1) / 2) * 5
                        c.create_line(sx + across[0] * off, sy + across[1] * off, mx + across[0] * off, my + across[1] * off,
                                      fill=GATE_LINE, width=2)
                c.create_oval(mx - 11, my - 11, mx + 11, my + 11, fill=self.theme('bar'), outline=GATE_LINE, width=2)
                c.create_text(mx, my, text=gate, fill=self.theme('text'), font=FONT)
        for k, level in enumerate(self.levels):
            x, y = self.world_origin(k)
            here = k == self.current
            c.create_rectangle(x, y, x + WORLD_BOX, y + WORLD_BOX, fill=self.theme('square'),
                               outline=self.theme('selected') if here else self.theme('grid'), width=3 if here else 1)
            c.create_text(x + WORLD_BOX / 2, y + WORLD_BOX / 2 - 6, text=level_name(k), fill=self.theme('text'),
                          font=('Consolas', 18, 'bold'))
            count = len(level.cells)
            c.create_text(x + WORLD_BOX / 2, y + WORLD_BOX - 11, text=f'{count} cell' + ('' if count == 1 else 's')
                          + (', night' if level.night else ''), fill=self.theme('dim_text'), font=('Segoe UI', 8))
        wide = max(x for x, _ in spots) - self.world_min[0]
        tall = max(y for _, y in spots) - self.world_min[1]
        c.config(scrollregion=(0, 0, 2 * WORLD_GAP + wide * WORLD_STEP + WORLD_BOX, 2 * WORLD_GAP + tall * WORLD_STEP + WORLD_BOX))
        self.update_meter()

    def world_level_at(self, event):
        """The level whose square is under the mouse in the world view, or None."""
        x, y = self.canvas.canvasx(event.x), self.canvas.canvasy(event.y)
        for k in range(len(self.levels)):
            ox, oy = self.world_origin(k)
            if ox <= x <= ox + WORLD_BOX and oy <= y <= oy + WORLD_BOX:
                return k
        return None

    def on_world_press(self, event):
        k = self.world_level_at(event)
        if k is not None and self.tool == TEST:   # the test tool tests a whole level
            level = self.levels[k]
            near = (level.find(STARTS) or [sorted_cells(level.cells)[0]])[0][:2]
            self.world_press = None
            self.ask_test(k, set(level.cells), near, event)
            return
        self.world_press = None if k is None else {'number': k, 'from': (event.x, event.y), 'start': self.world_origin(k),
                                                   'at': self.world_origin(k), 'dragged': False}

    def on_world_drag(self, event):
        press = self.world_press
        if not press:
            return
        dx, dy = event.x - press['from'][0], event.y - press['from'][1]
        press['dragged'] = press['dragged'] or abs(dx) + abs(dy) > 4   # (a click that wobbles is still a click)
        if press['dragged']:
            press['at'] = (press['start'][0] + dx, press['start'][1] + dy)
            self.redraw()

    def on_release(self, _event):
        """In the world view: a click opens the level; a drag puts it on the nearest free grid spot."""
        press, self.world_press = self.world_press, None
        if not self.world_view or not press:
            return
        k = press['number']
        if not press['dragged']:
            self.open_level(k)
            return
        x, y = press['at']
        spot = (round((x - WORLD_GAP) / WORLD_STEP) + self.world_min[0], round((y - WORLD_GAP) / WORLD_STEP) + self.world_min[1])
        others = [level for j, level in enumerate(self.levels) if j != k]
        if spot != self.levels[k].spot:
            self.remember()
            self.levels[k].spot = spot if spot not in {level.spot for level in others} else free_spot(others, spot)
            self.mark_dirty()
        self.redraw()

    def ask_delete_level(self, number):
        later = ' The levels after it move up a letter.' if number < len(self.levels) - 1 else ''
        if not messagebox.askyesno('Delete level', f'Delete level {level_name(number)} and everything in it? The gates '
                                                   f'leading to it, in other levels, go too.{later}'):
            return
        self.remember()
        delete_level(self.levels, number)
        self.current = 0 if self.current == number else self.current - (self.current > number)
        self.redraw()
        self.mark_dirty()

    def ask_test(self, number, chosen, near, event):
        """Asks how the test player starts, then builds and runs the test: of these cells of level 'number',
        with the rooms their gates lead to in other levels (see test_world). near: the cell clicked."""
        level = self.levels[number]
        chosen = sorted(chosen, key=lambda c: (c[1], c[0]))
        start = next(((x, y, i) for x, y in chosen for i, c in enumerate(level.cells[(x, y)]) if c in STARTS), None)
        if not start:                       # no start in these cells: the empty square nearest that one's middle
            squares = sorted(range(SIZE * SIZE), key=lambda i: abs(i % SIZE - 4) + abs(i // SIZE - 4))
            start = near + (next((i for i in squares if level.cells[near][i] == EMPTY), 40),)
        others = sorted({to for square, to in ((s, level.gates[level.at(s)]) for s in level.exits) if square[:2] in chosen})
        bg, text, field = self.theme('bar'), self.theme('text'), self.theme('field')
        win = self.popup('Test', event)
        names = ', '.join(f'({x}, {y})' for x, y in chosen)
        what = f'level {level_name(number)}' if len(chosen) == len(level.cells) and len(chosen) > 1 else \
            f'cell{"s" if len(chosen) > 1 else ""} {names}' + (f' of level {level_name(number)}' if len(self.levels) > 1 else '')
        if others:
            what += ', with the rooms its gates lead to in level' + ('s ' if len(others) > 1 else ' ') + \
                ', '.join(level_name(k) for k in others)
        tk.Label(win, text=f'Test {what}', padx=10, pady=8, bg=bg, fg=text, wraplength=420, justify='left').pack()
        form = tk.Frame(win, padx=10, bg=bg)
        form.pack()
        settings = self.test_settings
        spin = dict(width=4, bg=field, fg=text, buttonbackground=self.theme('button'), insertbackground=text)
        fields = {}

        def row(r, label, widgets):
            tk.Label(form, text=label, bg=bg, fg=text).grid(row=r, column=0, sticky='w', pady=2)
            for column, widget in enumerate(widgets, 1):
                widget.grid(row=r, column=column, sticky='w', padx=2, pady=2)

        def spinner(name, value, low, high):
            fields[name] = tk.StringVar(value=str(value))
            return tk.Spinbox(form, from_=low, to=high, textvariable=fields[name], **spin)

        cell_names = [f'{x}, {y}' for x, y in chosen]
        start_cell = ttk.Combobox(form, values=cell_names, state='readonly', width=8)
        start_cell.set(f'{start[0]}, {start[1]}')
        row(0, 'Start in cell', [start_cell])
        row(1, 'Start on square', [spinner('x', start[2] % SIZE, 0, SIZE - 1), spinner('y', start[2] // SIZE, 0, SIZE - 1)])
        row(2, 'Health', [spinner('health', settings['health'], 1, self.looks.number('MAX_HP', 9))])
        row(3, 'Keys', [spinner('keys', settings['keys'], 0, 99)])
        row(4, 'Swords (8s)', [spinner('swords', settings['swords'], 0, 2)])
        powers = {}
        for k, (name, _) in enumerate(n for n in self.kinds if n[0] != 'IMMACULACY'):   # health covers that one
            powers[name] = tk.BooleanVar(value=name in settings['power_ups'])
            tk.Checkbutton(form, text=name, variable=powers[name], bg=bg, fg=text, selectcolor=field,
                           activebackground=bg, activeforeground=text).grid(row=5 + k // 3, column=k % 3, sticky='w')

        def go():
            try:
                values = {name: int(var.get()) for name, var in fields.items()}
            except ValueError:
                messagebox.showerror('Test', 'Every number needs to be a whole number.')
                return
            cell = tuple(int(n) for n in start_cell.get().split(','))
            square = values['y'] * SIZE + values['x']
            if not (0 <= values['x'] < SIZE and 0 <= values['y'] < SIZE) or level.cells[cell][square] not in EMPTY + STARTS:
                messagebox.showerror('Test', 'Start the player on an empty square.')
                return
            settings.update(health=values['health'], keys=values['keys'], swords=values['swords'],
                            power_ups={name for name, var in powers.items() if var.get()})
            win.destroy()
            self.run_test(number, set(chosen), (cell[0], cell[1], square))

        self.popup_buttons(win, 'Test', go)

    def run_test(self, number, chosen, start):
        """Builds the test copy of the game, one step at a time (the popup at the top right
        shows which), then starts it (it opens your browser)."""
        if not os.path.isdir(os.path.join(SIMULATOR, 'esp32')):
            messagebox.showerror('No simulator folder', f'Testing needs the simulator folder (with esp32 inside it) at {SIMULATOR}.')
            return
        if not find_compiler():
            messagebox.showerror('No C++ compiler', 'Testing builds the game, which needs g++. On Windows, extract '
                                 'w64devkit into the parent folder (see PlayOnComputer.bat). On Linux: sudo apt install g++')
            return
        self.stop_build()
        self.stop_test()
        self.show_progress('Getting the test level ready', 0)
        self.update_idletasks()               # (so the popup shows while the files are copied)
        settings = self.test_settings
        levels = test_world(self.levels, number, chosen, start)
        self.build_queue, self.test_program = prepare_test(levels, settings['keys'], settings['health'],
                                                           settings['swords'],
                                                           [n for n, _ in self.kinds if n in settings['power_ups']])
        self.build_total, self.build_done = len(self.build_queue), 0
        self.build_weight, self.weight_done = sum(weight for _, _, weight in self.build_queue), 0
        self.build_log = os.path.join(TEST_BUILD, 'build_log.txt')
        self.start_build_step()

    def start_build_step(self):
        what, command, _ = self.build_queue[self.build_done]
        self.show_progress(f'{what} (step {self.build_done + 1} of {self.build_total})', self.weight_done / self.build_weight)
        with open(self.build_log, 'w') as log:   # this step's messages (shown if it fails)
            self.build_process = subprocess.Popen(command, cwd=PARENT, stdout=log, stderr=subprocess.STDOUT,
                                                  creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
        self.build_timer = self.after(BUILD_POLL_MS, self.check_build)

    def check_build(self):
        """The current step: still going, failed (shows why), or done (the next step, or the test starts)."""
        self.build_timer = None
        if self.build_process.poll() is None:
            self.build_timer = self.after(BUILD_POLL_MS, self.check_build)
            return
        failed = self.build_process.returncode != 0
        if failed:
            self.build_process = None
            self.hide_progress()
            with open(self.build_log) as log:
                messagebox.showerror('The test did not build', log.read()[-1500:])
            return
        self.weight_done += self.build_queue[self.build_done][2]
        self.build_done += 1
        if self.build_done < self.build_total:
            self.start_build_step()
            return
        self.build_process = None
        self.show_progress('Starting the test game', 1)
        self.test_process = subprocess.Popen([self.test_program], cwd=PARENT,
                                             creationflags=getattr(subprocess, 'CREATE_NEW_CONSOLE', 0))
        self.status.config(text='Testing at http://localhost:8080 (close its window, or test again, to stop)')
        self.after(1500, self.check_started)

    def stop_build(self):
        """Stops a test build that's still going (testing again starts a new one)."""
        if self.build_process and self.build_process.poll() is None:
            self.build_process.kill()
            self.build_process.wait()
        if self.build_timer:
            self.after_cancel(self.build_timer)
        self.build_process = self.build_timer = None
        self.hide_progress()

    def show_progress(self, text, share):
        """The popup at the top right: what the test build is doing, and a bar for how far along it is."""
        self.progress_shown = (text, share)
        self.progress_label.config(text='Building the test\n' + text)
        bar = self.progress_bar
        bar.delete('all')
        bar.create_rectangle(0, 0, METER_BAR_PX, 7, fill=self.theme('button'), outline='')
        bar.create_rectangle(0, 0, round(METER_BAR_PX * min(share, 1)), 7, fill=PROGRESS_COLOR, outline='')
        self.progress.place(relx=1.0, rely=0.0, anchor='ne', x=-24, y=24)

    def hide_progress(self):
        self.progress_shown = None
        self.progress.place_forget()

    def check_started(self):
        self.hide_progress()
        if self.test_process and self.test_process.poll() is not None:
            self.test_process = None
            self.status.config(text='')
            messagebox.showerror('The test stopped', 'The test game closed right away. Is Gambeson already running '
                                 '(PlayOnComputer)? Close it and try again.')

    def stop_test(self):
        """Closes the test game if one is running."""
        if self.test_process and self.test_process.poll() is None:
            self.test_process.terminate()
            self.test_process.wait()
        self.test_process = None

    def ask_delete_cells(self, chosen):
        """Empty cells go right away. If any have something in them, it asks once, for all of them."""
        full = sorted((c for c in chosen if any(char != EMPTY for char in self.cells[c])), key=lambda c: (c[1], c[0]))
        if full:
            if len(chosen) == 1:
                question = f'Cell ({full[0][0]}, {full[0][1]}) has blocks in it. Delete it anyway?'
            else:
                question = f'Delete these {len(chosen)} cells? {len(full)} of them have blocks in them.'
            if not messagebox.askyesno('Delete', question):
                return
        self.delete_cells_now(chosen)

    def delete_cells_now(self, chosen):
        self.remember()                     # one undo brings them all back
        self.remove_gates([s for s in self.edited.find(GATES) if s[:2] in chosen])
        for cx, cy in chosen:
            del self.cells[(cx, cy)]
            self.powers = {key: name for key, name in self.powers.items() if key[:2] != (cx, cy)}
            self.test_cells.discard((cx, cy))
        self.delete_cells -= set(chosen)
        self.redraw()
        self.mark_dirty()

    def remove_gates(self, squares):
        """Gate squares leaving the level being edited (see remove_gate): ones in the other level that led
        to them lead to another one here, and if one was the last of its gate here, that gate's squares
        there go too. A notice says what changed there."""
        moved, gone = {}, {}
        for square in squares:
            gate = self.edited.at(square)
            for k, there, removed in remove_gate(self.levels, self.current, square):
                (gone if removed else moved).setdefault((gate, k), []).append(there)
            self.set_square(*square, EMPTY)
        notes = [f'{len(v)} gate {gate} in level {level_name(k)} went too (gate {gate} no longer joins the two levels)'
                 for (gate, k), v in gone.items()]
        notes += [f'{len(v)} gate {gate} in level {level_name(k)} that led there leads to another {gate} here now '
                  '(right-click it there to choose which)' for (gate, k), v in moved.items()]
        if notes:
            self.tell('. '.join(notes) + '.')

    def on_right_click(self, event):
        menu = tk.Menu(self, tearoff=0)
        if self.world_view:
            k = self.world_level_at(event)
            if k is None:
                return
            menu.add_command(label=f'Edit level {level_name(k)}', command=lambda: self.open_level(k))
            if k > 0:                       # (the game starts in A, so there's always an A)
                menu.add_separator()
                menu.add_command(label=f'Delete level {level_name(k)}', command=lambda: self.ask_delete_level(k))
            menu.tk_popup(event.x_root, event.y_root)
            return
        spot = self.spot(event)
        if not spot or spot[:2] not in self.cells:
            return
        cx, cy, i = spot
        menu.add_command(label='Clear this square', command=lambda: self.clear_square(cx, cy, i))
        menu.add_command(label=f'Clear cell ({cx}, {cy})', command=lambda: self.clear_cell(cx, cy))
        menu.add_separator()
        menu.add_command(label=f'Delete cell ({cx}, {cy})', command=lambda: self.delete_cells_now([(cx, cy)]))
        gate = self.cells[(cx, cy)][i]
        if gate in self.edited.gates:
            to = self.edited.gates[gate]
            menu.add_separator()
            menu.add_command(label=f'Go to level {level_name(to)}, where it leads', command=lambda: self.open_level(to))
            if len(self.levels[to].find(gate)) > 1:
                menu.add_command(label=f'Choose which {gate} in level {level_name(to)} it leads to',
                                 command=lambda: self.ask_gate_exit((cx, cy, i), event))
            menu.add_command(label=f'Remove this gate', command=lambda: self.clear_square(cx, cy, i))
        menu.tk_popup(event.x_root, event.y_root)

    def clear_square(self, cx, cy, i):
        self.remember()
        self.remove_gates([(cx, cy, i)] if self.cells[(cx, cy)][i] in GATES else [])
        self.set_square(cx, cy, i, EMPTY)

    def clear_cell(self, cx, cy):
        self.remember()
        self.remove_gates([s for s in self.edited.find(GATES) if s[:2] == (cx, cy)])
        for i in range(SIZE * SIZE):
            self.set_square(cx, cy, i, EMPTY)

    def on_wheel(self, event):
        steps = -40 if event.delta > 0 else 40
        if event.state & 0x1:               # Shift held: scroll sideways
            self.canvas.xview_scroll(steps, 'units')
        else:
            self.canvas.yview_scroll(steps, 'units')

    # ---------- Files ----------
    def mark_dirty(self):
        if not self.dirty:
            self.dirty = True
            self.update_title()

    def update_title(self):
        name = os.path.basename(self.path) if self.path else 'new level'
        self.title(f'Gambeson Level Maker - {name}' + (' *' if self.dirty else ''))

    def okay_to_lose_changes(self):
        if not self.dirty:
            return True
        answer = messagebox.askyesnocancel('Unsaved changes', 'Save your changes first?')
        return answer is False or (answer is True and self.save_file())

    def open_file(self):
        if not self.okay_to_lose_changes():
            return
        os.makedirs(LEVELS_DIR, exist_ok=True)
        path = filedialog.askopenfilename(initialdir=LEVELS_DIR, title='Open level',
                                          filetypes=[('Level files', '*.level'), ('All files', '*.*')])
        if not path:
            return
        try:
            levels = read_level(path)
        except (OSError, ValueError) as error:
            messagebox.showerror('Could not open level', str(error))
            return
        self.levels, self.path, self.dirty, self.history = levels, path, False, []
        self.open_level(0)
        self.update_title()

    def save_file(self):
        os.makedirs(LEVELS_DIR, exist_ok=True)
        path = filedialog.asksaveasfilename(initialdir=LEVELS_DIR, title='Save level', defaultextension='.level',
                                            initialfile=os.path.basename(self.path) if self.path else 'my_level.level',
                                            filetypes=[('Level files', '*.level')])
        if not path:
            return False
        try:
            write_level(path, self.levels)
        except OSError as error:
            messagebox.showerror('Could not save level', str(error))
            return False
        self.path, self.dirty = path, False
        self.update_title()
        return True

    def export(self):
        problem = level_problems(self.levels, self.kinds)
        if problem:
            messagebox.showerror('Level not exported', problem)
            return
        try:
            export_to_header(self.levels)
        except (OSError, ValueError) as error:
            messagebox.showerror('Could not export', str(error))
            return
        what = 'level is' if len(self.levels) == 1 else f'world ({len(self.levels)} levels) is'
        messagebox.showinfo('Exported', f'The {what} now in {LEVEL_H}.\nUpload the sketch to play it.')

    def quit_app(self):
        if self.okay_to_lose_changes():
            self.stop_build()
            self.stop_test()
            self.destroy()


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == '--make-icon':   # used by build_exe.bat
        write_ico(sys.argv[2])
    else:
        LevelMaker().mainloop()
