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

The color preview (the eye button) reads its colors from the sketch: the RGB(...)
values and timings in pixel_game/pixel_config.h, which block uses which color in
TILE_LOOKS in pixel_game/level.h, and the browser's GLOW in pixel_game/web_page.h.
"""
import os
import random
import re
import struct
import subprocess
import sys
import time
import zlib
import tkinter as tk
from tkinter import filedialog, messagebox, ttk

SIZE = 9                 # squares per side of a cell
SQUARE = 24              # screen pixels per square
GAP = 8                  # screen pixels between cells
CELL_PX = SIZE * SQUARE
STEP = CELL_PX + GAP
EMPTY = 'n'
DELETE = 'delete'        # the delete tool (not a map character)
UNDO_STEPS = 10
PREVIEW_MS = 40          # how often the color preview animates
THEME_CHECK_MS = 2000    # how often to check whether the computer switched between dark and light mode
FONT = ('Consolas', 11, 'bold')
SMALL_FONT = ('Consolas', 6)

# Every map character, in toolbar order, with its tooltip (see pixel_game/level.h)
TILES = [
    ('n', 'Empty floor. Shown blank in the editor.'),
    ('u', 'Player start. Everyone joins next to it. Only one per level.'),
    ('w', 'Wall. Emerald green, with a shimmer and a glint.'),
    ('s', 'Secret wall. Looks like a wall, but breaks when you melee it.'),
    ('z', 'Laser wall. An emerald wall that keeps firing in every open direction.'),
    ('Z', 'Waiting laser wall. Like z, but only fires when a player lines up with it.'),
    ('f', 'Fire. Flickering orange. Kills you on touch.'),
    ('e', 'Red enemy. Shoots at every player lined up with it. 3 health.'),
    ('E', 'Chaser. Red, like other enemies. Walks toward the closest player and hits them up close. 3 health.'),
    ('h', 'Silver enemy. Fires fast when it has a clear shot, and sees ghosts. Only its own shot, reflected back, kills it.'),
    ('d', 'Key. Blinking orange. Each one opens one key door.'),
    ('D', 'Key door. Solid orange. Walk into it with a key to open it and go through.'),
    ('9', 'Power-up. Blinking pink. When you place one, you pick which power-up it gives. '
          'The small letters under it show which.'),
    ('8', 'Sword upgrade. Blinking white. 1st: your swing spins to all four sides. 2nd: all eight squares.'),
    ('x', 'Moving wall, left and right. Starts moving right, bounces off walls and edges.'),
    ('y', 'Moving wall, up and down. Starts moving up, bounces off walls and edges.'),
    ('X', 'Phasing wall, left and right. Starts right, passes through walls, bounces off edges.'),
    ('Y', 'Phasing wall, up and down. Starts up, passes through walls, bounces off edges.'),
] + [(door, f'Door {door}. Yellow. Opened by stepping on button {door.lower()} in the same cell.') for door in 'IJKLM'] \
  + [(btn, f'Button {btn}. Blinking yellow. Stepping on it opens every {btn.upper()} door in its cell.') for btn in 'ijklm']

# Editor colors, for dark mode (the default) and light mode
THEMES = {
    True: {'canvas': '#1e1e1e', 'square': '#2d2d2d', 'grid': '#3a3a3a', 'text': '#e6e6e6', 'ghost': '#262626',
           'ghost_line': '#555555', 'bar': '#252526', 'button': '#3a3a3a', 'selected': '#c9a227',
           'status_bg': '#252526', 'status_fg': '#cccccc', 'icon': '#dddddd', 'dim_text': '#a0a0a0',
           'tip_bg': '#3a3a3a', 'tip_fg': '#e6e6e6', 'field': '#2d2d2d'},
    False: {'canvas': '#bfbfbf', 'square': '#ffffff', 'grid': '#dddddd', 'text': '#000000', 'ghost': '#d4d4d4',
            'ghost_line': '#9a9a9a', 'bar': '#d8d8d8', 'button': '#ffffff', 'selected': '#ffd84a',
            'status_bg': '#efefef', 'status_fg': '#000000', 'icon': '#333333', 'dim_text': '#555555',
            'tip_bg': '#ffffe0', 'tip_fg': '#000000', 'field': '#ffffff'},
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
        rgb = r'RGB\((\d+),\s*(\d+),\s*(\d+)\)'
        self.colors = {name: tuple(map(int, c)) for name, *c in re.findall(r'const uint32_t (\w+)\s*=\s*' + rgb, config)}
        for name, alias in re.findall(r'const uint32_t (\w+)\s*=\s*(\w+);', config):   # COLOR_X = COLOR_Y;
            if alias in self.colors:
                self.colors[name] = self.colors[alias]
        for name, body in re.findall(r'const uint32_t (\w+)\[\w*\]\s*=\s*\{(.*?)\};', config, re.S):   # color lists
            for index, c in enumerate(re.findall(rgb, body)):
                self.colors[f'{name}[{index}]'] = tuple(map(int, c))
        self.rgb3 = {name: tuple(map(int, c)) for name, *c in
                     re.findall(r'const uint8_t (\w+)\[3\]\s*=\s*\{(\d+),\s*(\d+),\s*(\d+)\}', config)}
        self.numbers = {name: int(value) for name, value in
                        re.findall(r'const (?:unsigned long|int)\s+(\w+)\s*=\s*(\d+)\s*;', config)}
        chars = dict(re.findall(r"const char (T_\w+)\s*=\s*'(.)';", level))
        table = re.search(r'TILE_LOOKS\[\]\s*=\s*\{(.*?)\n\};', level, re.S)
        self.looks = {}                       # map character -> (look, (r, g, b))
        for char, look, color in re.findall(r"\{\s*(T_\w+|'.')\s*,\s*LOOK_(\w+)\s*,\s*([\w\[\]]+)\s*\}",
                                            table.group(1) if table else ''):
            char = chars.get(char, char.strip("'"))
            self.looks[char] = (look, self.colors.get(color, (0, 0, 0)))
        glow = re.search(r'const GLOW = ([\d.]+);', read_file(web_page_h or WEB_PAGE_H))
        self.glow = float(glow.group(1)) if glow else 0.3

    def number(self, name, default):
        return self.numbers.get(name, default)

    def screen_color(self, rgb):
        """An LED color as a screen color, brightened the same way the browser does it."""
        return '#%02x%02x%02x' % tuple(round(255 * (c / 255) ** self.glow) for c in rgb)


class Preview:
    """Animates every square the way the game does: blinking, fire flicker, emerald shimmer and glint."""

    def __init__(self, looks):
        self.looks = looks
        self.flicker, self.flip_at, self.dark = {}, {}, {}
        self.glint, self.last_glint, self.last_tick = -1, 0.0, 0.0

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
        if self.glint >= 0:
            if now_ms - self.last_glint >= self.looks.number('GLINT_STEP_MS', 50):
                self.last_glint, self.glint = now_ms, self.glint - 1
        elif now_ms - self.last_glint >= self.looks.number('GLINT_EVERY_MS', 3000):
            self.last_glint, self.glint = now_ms, 2 * (SIZE - 1)

    def color(self, char, key, now_ms):
        """The screen color of a square. key = (cell x, cell y, square)."""
        look, rgb = self.looks.looks.get(char, (None, (0, 0, 0)))
        if look == 'BLINK':
            rgb = rgb if (now_ms // self.looks.number('BLINK_MS', 250)) % 2 else (0, 0, 0)
        elif look == 'FAST_BLINK':
            rgb = rgb if (now_ms // self.looks.number('SWORD_BLINK_MS', 100)) % 2 else (0, 0, 0)
        elif look == 'FIRE':
            level = self.flicker.setdefault(key, random.randint(10, 30))
            rgb = tuple(c * level // 40 for c in self.looks.rgb3.get('FIRE_RGB', (255, 80, 0)))
        elif look == 'EMERALD':
            i = key[2]
            if i % SIZE + i // SIZE == self.glint:
                rgb = self.looks.colors.get('COLOR_GLINT', (35, 100, 50))
            else:
                if now_ms >= self.flip_at.get(key, 0):
                    self.dark[key] = not self.dark.get(key, random.random() < 0.5)
                    self.flip_at[key] = now_ms + random.randint(self.looks.number('EMERALD_MIN_MS', 500),
                                                                self.looks.number('EMERALD_MAX_MS', 1000))
                name = 'COLOR_EMERALD_DARK' if self.dark[key] else 'COLOR_EMERALD'
                rgb = self.looks.colors.get(name, (0, 45, 10))
        elif look is None:
            rgb = (0, 0, 0)
        return self.looks.screen_color(rgb)


# =====================================================================
# Levels
#   cells:  {(cell x, cell y): list of 81 characters, row by row}
#   powers: {(cell x, cell y, square): power-up name} for every '9'
# =====================================================================
def blank_cell():
    return [EMPTY] * (SIZE * SIZE)


def read_level(path):
    """Reads a .level file: 'cell X Y' and its 9 rows for each cell, and
    'power CELLX CELLY X Y NAME' for each 9."""
    cells, powers, key = {}, {}, None
    with open(path, encoding='utf-8') as f:
        for number, line in enumerate(f, 1):
            line = line.strip()
            if not line or line.startswith('#'):
                continue
            cell = re.fullmatch(r'cell\s+(-?\d+)\s+(-?\d+)', line)
            power = re.fullmatch(r'power\s+(-?\d+)\s+(-?\d+)\s+(\d)\s+(\d)\s+(\w+)', line)
            if cell:
                key = (int(cell.group(1)), int(cell.group(2)))
                cells[key] = []
            elif power:
                cx, cy, x, y = (int(power.group(n)) for n in range(1, 5))
                powers[(cx, cy, y * SIZE + x)] = power.group(5)
            elif key is not None and len(line) == SIZE and len(cells[key]) < SIZE * SIZE:
                cells[key].extend(line)
            else:
                raise ValueError(f'line {number} of {os.path.basename(path)} is not a cell, a 9-character row, or a power-up')
    for (x, y), squares in cells.items():
        if len(squares) != SIZE * SIZE:
            raise ValueError(f'cell ({x}, {y}) needs exactly {SIZE} rows')
    return cells, powers


def sorted_cells(cells):
    return sorted(cells, key=lambda c: (c[1], c[0]))          # top to bottom, then left to right


def write_level(path, cells, powers):
    lines = ['# Gambeson level, made with Gambeson Level Maker']
    for x, y in sorted_cells(cells):
        lines.append(f'cell {x} {y}')
        lines += [''.join(cells[(x, y)][r * SIZE:(r + 1) * SIZE]) for r in range(SIZE)]
    for (cx, cy, i), name in sorted(powers.items()):
        lines.append(f'power {cx} {cy} {i % SIZE} {i // SIZE} {name}')
    with open(path, 'w', encoding='utf-8') as f:
        f.write('\n'.join(lines) + '\n')


def read_power_kinds(header=None):
    """Every kind of power-up, with its description, from 'enum PowerUp' in level.h."""
    try:
        with open(header or LEVEL_H, encoding='utf-8') as f:
            text = f.read()
    except OSError:
        return []
    enum = re.search(r'enum PowerUp \{(.*?)\};', text, re.S)
    return re.findall(r'POWER_(\w+),\s*//\s*(.*)', enum.group(1)) if enum else []


def level_problems(cells, powers, kinds):
    """Anything that would stop the level from working in the game."""
    if not cells:
        return 'The level has no cells.'
    starts = sum(squares.count('u') for squares in cells.values())
    if starts != 1:
        return f'The level needs exactly one player start (u). It has {starts}.'
    names = {name for name, _ in kinds}
    for (cx, cy), squares in cells.items():
        for i, char in enumerate(squares):
            name = powers.get((cx, cy, i))
            if char == '9' and name not in names:
                where = f'The 9 in cell ({cx}, {cy}) at square ({i % SIZE}, {i // SIZE})'
                return f'{where} has no power-up chosen.' if name is None else f'{where} gives {name}, which level.h doesn\'t have.'
    return None


def to_cpp(cells, powers):
    """The level as the C++ for level.h: the LEVEL rooms, and the POWER_UPS list."""
    lines = ['constexpr Cell LEVEL[] = {']
    for x, y in sorted_cells(cells):
        lines.append(f'  {{{x}, {y},')
        for r in range(SIZE):
            row = ''.join(cells[(x, y)][r * SIZE:(r + 1) * SIZE])
            lines.append(f'    "{row}"' + ('},' if r == SIZE - 1 else ''))
    lines += ['};', '', "// Which power-up each '9' gives: {cell x, cell y, square x, square y, power-up}",
              'const PowerUpSpot POWER_UPS[] = {']
    spots = [(cx, cy, i, name) for (cx, cy, i), name in sorted(powers.items())
             if (cx, cy) in cells and cells[(cx, cy)][i] == '9']
    for cx, cy, i, name in spots:
        lines.append(f'  {{{cx}, {cy}, {i % SIZE}, {i // SIZE}, POWER_{name}}},')
    if not spots:                              # C++ doesn't allow an empty list
        lines.append('  {0, 0, -1, -1, PowerUp(0)},   // no 9s in this level')
    lines.append('};')
    return '\n'.join(lines) + '\n'


def export_to_header(cells, powers, header=None):
    """Replaces the code between the LEVELMAKER markers in level.h."""
    header = header or LEVEL_H
    with open(header, encoding='utf-8') as f:
        text = f.read()
    start, end = text.find(START_MARK), text.find(END_MARK)
    if start < 0 or end < start:
        raise ValueError(f'{header} is missing the "{START_MARK}" and "{END_MARK}" lines')
    after_start = text.index('\n', start) + 1
    with open(header, 'w', encoding='utf-8') as f:
        f.write(text[:after_start] + to_cpp(cells, powers) + text[end:])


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
# Toolbar icons, drawn with shapes so they work everywhere and follow the theme
# =====================================================================
def draw_icon(canvas, name, color, background):
    canvas.delete('all')
    if name == 'undo':                       # an arrow going counterclockwise
        canvas.create_arc(6, 5, 22, 21, start=90, extent=270, style='arc', outline=color, width=2)
        canvas.create_line(14, 5, 9, 5, arrow='last', arrowshape=(6, 7, 4), fill=color, width=2)
    elif name == DELETE:                     # a garbage can
        canvas.create_line(6, 7, 22, 7, fill=color, width=2)
        canvas.create_rectangle(11, 4, 17, 7, outline=color, width=2)
        canvas.create_polygon(8, 9, 20, 9, 18, 23, 10, 23, outline=color, fill='', width=2)
        for x in (12, 14, 16):
            canvas.create_line(x, 12, x, 20, fill=color)
    elif name == 'eye_open':
        canvas.create_oval(4, 7, 24, 19, outline=color, width=2)
        canvas.create_oval(10, 9, 18, 17, outline=color, fill=color)
    elif name == 'eye_closed':
        canvas.create_arc(4, 3, 24, 17, start=200, extent=140, style='arc', outline=color, width=2)
        for x0, x1 in ((8, 6), (14, 14), (20, 22)):
            canvas.create_line(x0, 16, x1, 21, fill=color, width=2)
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
        x = self.widget.winfo_rootx() + self.widget.winfo_width() + 6
        y = self.widget.winfo_rooty()
        self.tip = tk.Toplevel(self.widget)
        self.tip.wm_overrideredirect(True)
        self.tip.wm_geometry(f'+{x}+{y}')
        tk.Label(self.tip, text=self.text, justify='left', wraplength=300, bg=self.theme('tip_bg'),
                 fg=self.theme('tip_fg'), relief='solid', borderwidth=1, padx=6, pady=4).pack()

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
        self.cells = {(0, 0): blank_cell()}
        self.cells[(0, 0)][4 * SIZE + 4] = 'u'
        self.powers = {}
        self.path, self.dirty, self.tool = None, False, 'w'
        self.history = []                    # snapshots for undo, newest last
        self.system_dark = system_prefers_dark()
        self.dark, self.previewing, self.timer = self.system_dark, False, None
        self.kinds = read_power_kinds()      # [(name, description)] from level.h
        self.looks = GameLooks()
        self.preview = Preview(self.looks)
        self.rects, self.texts, self.labels = {}, {}, {}   # (cell x, cell y, square) -> canvas items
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

    # ---------- Layout ----------
    def build_menu(self):
        # Drawn by tkinter instead of Windows, so it can follow dark mode
        self.menu_bar = tk.Frame(self)
        self.menu_bar.pack(side='top', fill='x')
        self.file_button = tk.Menubutton(self.menu_bar, text='File', padx=10, pady=3, relief='flat')
        self.file_button.pack(side='left')
        self.file_menu = tk.Menu(self.file_button, tearoff=0)
        self.file_menu.add_command(label='Open...', accelerator='Ctrl+O', command=self.open_file)
        self.file_menu.add_command(label='Save...', accelerator='Ctrl+S', command=self.save_file)
        self.file_menu.add_command(label='Export to level.h', accelerator='Ctrl+E', command=self.export)
        self.file_button.config(menu=self.file_menu)
        self.bind_all('<Control-o>', lambda e: self.open_file())
        self.bind_all('<Control-s>', lambda e: self.save_file())
        self.bind_all('<Control-e>', lambda e: self.export())
        self.bind_all('<Control-z>', lambda e: self.undo())
        self.bind('<Key>', self.on_key)

    def build_toolbar(self):
        self.bar = tk.Frame(self, padx=6, pady=6)
        self.bar.pack(side='left', fill='y')
        self.tool_widgets, self.icons = {}, {}
        for i, (char, tip) in enumerate(TILES):
            label = tk.Label(self.bar, text=char, font=FONT, width=2, relief='raised', borderwidth=2)
            label.grid(row=i // 2, column=i % 2, padx=2, pady=2)
            label.bind('<Button-1>', lambda e, c=char: self.select_tool(c))
            Tooltip(label, tip, self.theme)
            self.tool_widgets[char] = label
        row = len(TILES) // 2 + 1
        buttons = [
            (DELETE, row, 0, lambda e: self.select_tool(DELETE),
             'Delete tool (Delete key): click a cell to delete it. Asks first if anything is in it.'),
            ('undo', row, 1, lambda e: self.undo(), f'Undo the last block you placed (Ctrl+Z). Remembers {UNDO_STEPS}.'),
            ('eye', row + 1, 0, lambda e: self.toggle_preview(),
             'Color preview: shows every square in its game colors, animated like the game.'),
            ('theme', row + 1, 1, lambda e: self.toggle_dark(), 'Dark mode on or off.'),
        ]
        for name, r, column, action, tip in buttons:
            icon = tk.Canvas(self.bar, width=28, height=26, highlightthickness=0, relief='raised', borderwidth=2)
            icon.grid(row=r, column=column, padx=2, pady=(10 if r == row else 2, 2))
            icon.bind('<Button-1>', action)
            Tooltip(icon, tip, self.theme)
            self.icons[name] = icon
        self.tool_widgets[DELETE] = self.icons[DELETE]

    def build_canvas(self):
        self.status = tk.Label(self, anchor='w', padx=8)
        self.status.pack(side='bottom', fill='x')
        area = tk.Frame(self)
        area.pack(side='left', fill='both', expand=True)
        self.canvas = tk.Canvas(area, highlightthickness=0, xscrollincrement=1, yscrollincrement=1)
        down = tk.Scrollbar(area, orient='vertical', command=self.canvas.yview)
        across = tk.Scrollbar(area, orient='horizontal', command=self.canvas.xview)
        self.canvas.config(yscrollcommand=down.set, xscrollcommand=across.set)
        down.pack(side='right', fill='y')
        across.pack(side='bottom', fill='x')
        self.canvas.pack(side='left', fill='both', expand=True)
        for sequence, handler in [('<Motion>', self.on_hover), ('<Leave>', self.on_leave),
                                  ('<Button-1>', self.on_click), ('<B1-Motion>', self.on_paint),
                                  ('<Button-3>', self.on_right_click), ('<MouseWheel>', self.on_wheel),
                                  ('<Shift-MouseWheel>', self.on_wheel)]:
            self.canvas.bind(sequence, handler)

    def select_tool(self, tool):
        self.tool = tool
        self.style_toolbar()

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
        self.file_button.config(bg=bar, fg=text, activebackground=hover, activeforeground=text)
        self.file_menu.config(bg=bar, fg=text, activebackground=hover, activeforeground=text)
        self.bar.config(bg=bar)
        self.status.config(bg=self.theme('status_bg'), fg=self.theme('status_fg'))
        self.canvas.config(bg=self.theme('canvas'))
        style = ttk.Style(self)              # the power-up dropdown
        style.theme_use('clam')              # a ttk theme that allows custom colors
        style.configure('TCombobox', background=hover, foreground=text, arrowcolor=text, fieldbackground=self.theme('field'))
        style.map('TCombobox', fieldbackground=[('readonly', self.theme('field'))], foreground=[('readonly', text)],
                  selectbackground=[('readonly', self.theme('field'))], selectforeground=[('readonly', text)])
        self.option_add('*TCombobox*Listbox.background', self.theme('field'))
        self.option_add('*TCombobox*Listbox.foreground', text)
        self.style_toolbar()
        self.redraw()
        match_title_bar(self, self.dark)

    def style_toolbar(self):
        for tool, widget in self.tool_widgets.items():
            chosen = tool == self.tool
            widget.config(bg=self.theme('selected') if chosen else self.theme('button'), relief='sunken' if chosen else 'raised')
            if tool != DELETE:
                widget.config(fg=self.theme('text'))
        for name, icon in self.icons.items():
            if name != DELETE:
                icon.config(bg=self.theme('button'))
            shape = {'eye': 'eye_open' if self.previewing else 'eye_closed', 'theme': 'moon' if self.dark else 'sun'}.get(name, name)
            draw_icon(icon, shape, self.theme('icon'), icon.cget('bg'))

    # ---------- Drawing ----------
    def origin(self, cx, cy):
        """Top-left screen pixel of a cell."""
        return GAP + (cx - self.min_x) * STEP, GAP + (cy - self.min_y) * STEP

    def redraw(self):
        """Draws every cell, plus a ring of dashed cells around them that you can click to create."""
        c = self.canvas
        c.delete('all')
        self.rects, self.texts, self.labels, self.shown_colors = {}, {}, {}, {}
        xs = [x for x, _ in self.cells] or [0]
        ys = [y for _, y in self.cells] or [0]
        self.min_x, self.max_x, self.min_y, self.max_y = min(xs) - 1, max(xs) + 1, min(ys) - 1, max(ys) + 1
        hidden = 'hidden' if self.previewing else 'normal'
        for cy in range(self.min_y, self.max_y + 1):
            for cx in range(self.min_x, self.max_x + 1):
                ox, oy = self.origin(cx, cy)
                if (cx, cy) not in self.cells:
                    c.create_rectangle(ox, oy, ox + CELL_PX, oy + CELL_PX, fill=self.theme('ghost'),
                                       outline=self.theme('ghost_line'), dash=(4, 4))
                    c.create_text(ox + CELL_PX / 2, oy + CELL_PX / 2, text='+', fill=self.theme('ghost_line'), font=('Consolas', 28))
                    continue
                for i, char in enumerate(self.cells[(cx, cy)]):
                    x0, y0 = ox + (i % SIZE) * SQUARE, oy + (i // SIZE) * SQUARE
                    key = (cx, cy, i)
                    self.rects[key] = c.create_rectangle(x0, y0, x0 + SQUARE, y0 + SQUARE, fill=self.theme('square'), outline=self.theme('grid'))
                    self.texts[key] = c.create_text(x0 + SQUARE / 2, y0 + SQUARE / 2 - 2, text=self.shown(char),
                                                    font=FONT, fill=self.theme('text'), state=hidden)
                    self.labels[key] = c.create_text(x0 + SQUARE / 2, y0 + SQUARE - 4, text='', font=SMALL_FONT,
                                                     fill='#d040a8', state=hidden)
                    self.update_label(cx, cy, i)
        self.cell_box = c.create_rectangle(0, 0, 0, 0, outline='#2f6fd6', width=3, state='hidden')
        self.square_box = c.create_rectangle(0, 0, 0, 0, outline='#e03030', width=2, state='hidden')
        width = GAP + (self.max_x - self.min_x + 1) * STEP
        height = GAP + (self.max_y - self.min_y + 1) * STEP
        c.config(scrollregion=(0, 0, width, height))
        if self.previewing:
            self.paint_preview()

    @staticmethod
    def shown(char):
        return '' if char == EMPTY else char

    def set_square(self, cx, cy, i, char):
        self.cells[(cx, cy)][i] = char
        if char != '9':
            self.powers.pop((cx, cy, i), None)
        self.canvas.itemconfig(self.texts[(cx, cy, i)], text=self.shown(char))
        self.update_label(cx, cy, i)
        self.shown_colors.pop((cx, cy, i), None)
        self.mark_dirty()

    def update_label(self, cx, cy, i):
        """Under a 9: the first three letters of the power-up it gives."""
        self.canvas.itemconfig(self.labels[(cx, cy, i)], text=self.powers.get((cx, cy, i), '')[:3])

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
        for (cx, cy, i), rect in self.rects.items():
            color = self.preview.color(self.cells[(cx, cy)][i], (cx, cy, i), now)
            if self.shown_colors.get((cx, cy, i)) != color:
                self.canvas.itemconfig(rect, fill=color)
                self.shown_colors[(cx, cy, i)] = color

    # ---------- Undo ----------
    def remember(self):
        """Saves the level before a change, so undo can bring it back."""
        self.history.append(({key: list(squares) for key, squares in self.cells.items()}, dict(self.powers)))
        del self.history[:-UNDO_STEPS]

    def undo(self):
        if not self.history:
            return
        self.cells, self.powers = self.history.pop()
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
        px, py = self.canvas.canvasx(event.x) - GAP, self.canvas.canvasy(event.y) - GAP
        gx, rx = divmod(int(px), STEP)
        gy, ry = divmod(int(py), STEP)
        cx, cy = gx + self.min_x, gy + self.min_y
        if px < 0 or py < 0 or rx >= CELL_PX or ry >= CELL_PX or cx > self.max_x or cy > self.max_y:
            return None
        return cx, cy, (ry // SQUARE) * SIZE + rx // SQUARE

    def on_hover(self, event):
        spot = self.spot(event)
        if not spot:
            self.on_leave()
            return
        cx, cy, i = spot
        ox, oy = self.origin(cx, cy)
        sx, sy = ox + (i % SIZE) * SQUARE, oy + (i // SIZE) * SQUARE
        self.canvas.coords(self.cell_box, ox - 2, oy - 2, ox + CELL_PX + 2, oy + CELL_PX + 2)
        self.canvas.coords(self.square_box, sx, sy, sx + SQUARE, sy + SQUARE)
        self.canvas.itemconfig(self.cell_box, state='normal')
        self.canvas.itemconfig(self.square_box, state='normal')
        note = '   (click to create this cell)' if (cx, cy) not in self.cells else ''
        if (cx, cy, i) in self.powers:
            note += f'   this 9 gives {self.powers[(cx, cy, i)]}'
        self.status.config(text=f'Cell ({cx}, {cy})   square ({i % SIZE}, {i // SIZE}){note}')

    def on_leave(self, _event=None):
        self.canvas.itemconfig(self.cell_box, state='hidden')
        self.canvas.itemconfig(self.square_box, state='hidden')
        self.status.config(text='')

    def on_click(self, event):
        self.on_paint(event, clicked=True)

    def on_paint(self, event, clicked=False):
        spot = self.spot(event)
        one_click_tool = self.tool in ('9', DELETE)       # these act on clicks, not drags
        if not spot or (one_click_tool and not clicked):
            return
        cx, cy, i = spot
        if self.tool == DELETE:
            if (cx, cy) in self.cells:
                self.ask_delete_cell(cx, cy)
            return
        if self.tool == '9':
            self.ask_power_up(cx, cy, i, event)
            return
        if (cx, cy) in self.cells and self.cells[(cx, cy)][i] == self.tool:
            return                          # nothing to change
        self.remember()
        if (cx, cy) not in self.cells:      # clicking a dashed cell creates it
            before = self.origin(cx, cy)
            self.cells[(cx, cy)] = blank_cell()
            self.redraw()
            self.keep_in_place(cx, cy, before)
        if self.tool == 'u':                # only one start: move it here
            for (x, y), squares in self.cells.items():
                for j, char in enumerate(squares):
                    if char == 'u':
                        self.set_square(x, y, j, EMPTY)
        self.set_square(cx, cy, i, self.tool)
        self.on_hover(event)

    def keep_in_place(self, cx, cy, before):
        """After the grid grows left or up, scroll so the clicked cell stays under the mouse."""
        after = self.origin(cx, cy)
        self.canvas.xview_scroll(int(after[0] - before[0]), 'units')
        self.canvas.yview_scroll(int(after[1] - before[1]), 'units')

    def ask_power_up(self, cx, cy, i, event):
        """A popup with a dropdown of every power-up. OK places the 9."""
        if not self.kinds:
            messagebox.showerror('No power-ups found', f'Could not read "enum PowerUp" from {LEVEL_H}.')
            return
        names = [name for name, _ in self.kinds]
        about = dict(self.kinds)
        bg, text = self.theme('bar'), self.theme('text')
        win = tk.Toplevel(self, bg=bg)
        win.title('Power-up')
        win.transient(self)
        win.resizable(False, False)
        win.geometry(f'+{event.x_root + 12}+{event.y_root + 12}')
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
            if (cx, cy) not in self.cells:
                self.cells[(cx, cy)] = blank_cell()
                self.redraw()
            if self.cells[(cx, cy)][i] != '9':
                self.set_square(cx, cy, i, '9')
            self.powers[(cx, cy, i)] = name
            self.update_label(cx, cy, i)
            self.mark_dirty()

        buttons = tk.Frame(win, pady=8, bg=bg)
        buttons.pack()
        look = dict(width=8, bg=self.theme('button'), fg=text, activebackground=self.theme('selected'), activeforeground=text)
        tk.Button(buttons, text='OK', command=place, **look).pack(side='left', padx=4)
        tk.Button(buttons, text='Cancel', command=win.destroy, **look).pack(side='left', padx=4)
        win.bind('<Return>', lambda e: place())
        win.bind('<Escape>', lambda e: win.destroy())
        match_title_bar(win, self.dark)
        win.grab_set()                      # the level waits until you choose

    def ask_delete_cell(self, cx, cy):
        """Empty cells go right away. Cells with anything in them ask first."""
        has_blocks = any(char != EMPTY for char in self.cells[(cx, cy)])
        if has_blocks and not messagebox.askyesno('Delete cell', f'Cell ({cx}, {cy}) has blocks in it. Delete it anyway?'):
            return
        self.delete_cell(cx, cy)

    def on_right_click(self, event):
        spot = self.spot(event)
        if not spot or spot[:2] not in self.cells:
            return
        cx, cy, i = spot
        menu = tk.Menu(self, tearoff=0)
        menu.add_command(label='Clear this square', command=lambda: self.clear_square(cx, cy, i))
        menu.add_command(label=f'Clear cell ({cx}, {cy})', command=lambda: self.clear_cell(cx, cy))
        menu.add_separator()
        menu.add_command(label=f'Delete cell ({cx}, {cy})', command=lambda: self.delete_cell(cx, cy))
        menu.tk_popup(event.x_root, event.y_root)

    def clear_square(self, cx, cy, i):
        self.remember()
        self.set_square(cx, cy, i, EMPTY)

    def clear_cell(self, cx, cy):
        self.remember()
        for i in range(SIZE * SIZE):
            self.set_square(cx, cy, i, EMPTY)

    def delete_cell(self, cx, cy):
        self.remember()
        del self.cells[(cx, cy)]
        self.powers = {key: name for key, name in self.powers.items() if key[:2] != (cx, cy)}
        self.redraw()
        self.mark_dirty()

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
            self.cells, self.powers = read_level(path)
        except (OSError, ValueError) as error:
            messagebox.showerror('Could not open level', str(error))
            return
        self.path, self.dirty, self.history = path, False, []
        self.redraw()
        self.update_title()

    def save_file(self):
        os.makedirs(LEVELS_DIR, exist_ok=True)
        path = filedialog.asksaveasfilename(initialdir=LEVELS_DIR, title='Save level', defaultextension='.level',
                                            initialfile=os.path.basename(self.path) if self.path else 'my_level.level',
                                            filetypes=[('Level files', '*.level')])
        if not path:
            return False
        try:
            write_level(path, self.cells, self.powers)
        except OSError as error:
            messagebox.showerror('Could not save level', str(error))
            return False
        self.path, self.dirty = path, False
        self.update_title()
        return True

    def export(self):
        problem = level_problems(self.cells, self.powers, self.kinds)
        if problem:
            messagebox.showerror('Level not exported', problem)
            return
        try:
            export_to_header(self.cells, self.powers)
        except (OSError, ValueError) as error:
            messagebox.showerror('Could not export', str(error))
            return
        messagebox.showinfo('Exported', f'The level is now in {LEVEL_H}.\nUpload the sketch to play it.')

    def quit_app(self):
        if self.okay_to_lose_changes():
            self.destroy()


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == '--make-icon':   # used by build_exe.bat
        write_ico(sys.argv[2])
    else:
        LevelMaker().mainloop()
