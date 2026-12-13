"""LevelMaker: draw Pixel Game levels, save them, and export them into the sketch.

Folder layout (the "parent" folder):
    pixel_game/       the Arduino sketch. Export writes into pixel_game/level.h
    levels/           saved .level files
    levelmaker/       this script, and build_exe.bat
    LevelMaker.exe    made by build_exe.bat

Run it with:  python levelmaker/levelmaker.py

Controls:
    left click / drag      paint the selected block (clicking a dashed cell creates it).
                           Placing a 9 (or clicking one) asks which power-up it gives.
    right click            clear a square, clear a cell, or delete a cell
    mouse wheel            scroll (hold Shift to scroll sideways)
"""
import os
import re
import sys
import tkinter as tk
from tkinter import filedialog, messagebox, ttk

SIZE = 9                 # squares per side of a cell
SQUARE = 24              # screen pixels per square
GAP = 8                  # screen pixels between cells
CELL_PX = SIZE * SQUARE
STEP = CELL_PX + GAP
EMPTY = 'n'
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
    ('h', 'Silver enemy. Fires fast and sees ghosts. Only its own shot, reflected back, kills it.'),
    ('d', 'Key. Blinking orange. Each one opens one key door.'),
    ('D', 'Key door. Solid orange. Walk into it with a key to open it.'),
    ('9', 'Power-up. Blinking pink. When you place one, you pick which power-up it gives. '
          'The small letters under it show which.'),
    ('8', 'Sword upgrade. Blinking white. 1st: your swing spins to all four sides. 2nd: all eight squares.'),
    ('x', 'Moving wall, left and right. Starts moving right, bounces off walls and edges.'),
    ('y', 'Moving wall, up and down. Starts moving up, bounces off walls and edges.'),
    ('X', 'Phasing wall, left and right. Starts right, passes through walls, bounces off edges.'),
    ('Y', 'Phasing wall, up and down. Starts up, passes through walls, bounces off edges.'),
] + [(door, f'Door {door}. Yellow. Opened by stepping on button {door.lower()} in the same cell.') for door in 'IJKLM'] \
  + [(btn, f'Button {btn}. Blinking yellow. Stepping on it opens every {btn.upper()} door in its cell.') for btn in 'ijklm']


# =====================================================================
# Folders
# =====================================================================
def parent_folder():
    if getattr(sys, 'frozen', False):        # running as LevelMaker.exe, which sits in the parent folder
        return os.path.dirname(sys.executable)
    return os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


PARENT = parent_folder()
LEVELS_DIR = os.path.join(PARENT, 'levels')
LEVEL_H = os.path.join(PARENT, 'pixel_game', 'level.h')
START_MARK = '// LEVELMAKER START'
END_MARK = '// LEVELMAKER END'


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
    lines = ['# Pixel Game level, made with LevelMaker']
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
    lines = ['const Cell LEVEL[] = {']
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
# The app
# =====================================================================
class Tooltip:
    """A little box that appears next to a widget while the mouse is over it."""

    def __init__(self, widget, text):
        self.widget, self.text, self.tip = widget, text, None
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
        tk.Label(self.tip, text=self.text, justify='left', wraplength=300, bg='#ffffe0',
                 relief='solid', borderwidth=1, padx=6, pady=4).pack()

    def hide(self, _event=None):
        if self.tip:
            self.tip.destroy()
            self.tip = None


class LevelMaker(tk.Tk):
    def __init__(self):
        super().__init__()
        self.geometry('1100x760')
        self.cells = {(0, 0): blank_cell()}
        self.cells[(0, 0)][4 * SIZE + 4] = 'u'
        self.powers = {}
        self.path, self.dirty, self.tool = None, False, 'w'
        self.kinds = read_power_kinds()      # [(name, description)] from level.h
        self.texts = {}                      # (cell x, cell y, square) -> the canvas text showing it
        self.labels = {}                     # (cell x, cell y, square) -> the small power-up name under a 9
        self.build_menu()
        self.build_toolbar()
        self.build_canvas()
        self.protocol('WM_DELETE_WINDOW', self.quit_app)
        self.redraw()
        self.update_title()

    # ---------- Layout ----------
    def build_menu(self):
        bar = tk.Menu(self)
        file_menu = tk.Menu(bar, tearoff=0)
        file_menu.add_command(label='Open...', accelerator='Ctrl+O', command=self.open_file)
        file_menu.add_command(label='Save...', accelerator='Ctrl+S', command=self.save_file)
        file_menu.add_command(label='Export to level.h', accelerator='Ctrl+E', command=self.export)
        bar.add_cascade(label='File', menu=file_menu)
        self.config(menu=bar)
        self.bind_all('<Control-o>', lambda e: self.open_file())
        self.bind_all('<Control-s>', lambda e: self.save_file())
        self.bind_all('<Control-e>', lambda e: self.export())

    def build_toolbar(self):
        bar = tk.Frame(self, bg='#d8d8d8', padx=6, pady=6)
        bar.pack(side='left', fill='y')
        self.tool_labels = {}
        for i, (char, tip) in enumerate(TILES):
            label = tk.Label(bar, text=char, font=FONT, width=2, bg='white', relief='raised', borderwidth=2)
            label.grid(row=i // 2, column=i % 2, padx=2, pady=2)
            label.bind('<Button-1>', lambda e, c=char: self.select_tool(c))
            Tooltip(label, tip)
            self.tool_labels[char] = label
        self.select_tool(self.tool)

    def build_canvas(self):
        self.status = tk.Label(self, anchor='w', padx=8, bg='#efefef')
        self.status.pack(side='bottom', fill='x')
        area = tk.Frame(self)
        area.pack(side='left', fill='both', expand=True)
        self.canvas = tk.Canvas(area, bg='#bfbfbf', highlightthickness=0, xscrollincrement=1, yscrollincrement=1)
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

    def select_tool(self, char):
        self.tool_labels[self.tool].config(bg='white', relief='raised')
        self.tool = char
        self.tool_labels[char].config(bg='#ffd84a', relief='sunken')

    # ---------- Drawing ----------
    def origin(self, cx, cy):
        """Top-left screen pixel of a cell."""
        return GAP + (cx - self.min_x) * STEP, GAP + (cy - self.min_y) * STEP

    def redraw(self):
        """Draws every cell, plus a ring of dashed cells around them that you can click to create."""
        c = self.canvas
        c.delete('all')
        self.texts, self.labels = {}, {}
        xs = [x for x, _ in self.cells] or [0]
        ys = [y for _, y in self.cells] or [0]
        self.min_x, self.max_x, self.min_y, self.max_y = min(xs) - 1, max(xs) + 1, min(ys) - 1, max(ys) + 1
        for cy in range(self.min_y, self.max_y + 1):
            for cx in range(self.min_x, self.max_x + 1):
                ox, oy = self.origin(cx, cy)
                if (cx, cy) not in self.cells:
                    c.create_rectangle(ox, oy, ox + CELL_PX, oy + CELL_PX, fill='#d4d4d4', outline='#9a9a9a', dash=(4, 4))
                    c.create_text(ox + CELL_PX / 2, oy + CELL_PX / 2, text='+', fill='#9a9a9a', font=('Consolas', 28))
                    continue
                for i, char in enumerate(self.cells[(cx, cy)]):
                    x0, y0 = ox + (i % SIZE) * SQUARE, oy + (i // SIZE) * SQUARE
                    c.create_rectangle(x0, y0, x0 + SQUARE, y0 + SQUARE, fill='white', outline='#dddddd')
                    self.texts[(cx, cy, i)] = c.create_text(x0 + SQUARE / 2, y0 + SQUARE / 2 - 2, text=self.shown(char), font=FONT)
                    self.labels[(cx, cy, i)] = c.create_text(x0 + SQUARE / 2, y0 + SQUARE - 4, text='', font=SMALL_FONT, fill='#c0208f')
                    self.update_label(cx, cy, i)
        self.cell_box = c.create_rectangle(0, 0, 0, 0, outline='#2f6fd6', width=3, state='hidden')
        self.square_box = c.create_rectangle(0, 0, 0, 0, outline='#e03030', width=2, state='hidden')
        width = GAP + (self.max_x - self.min_x + 1) * STEP
        height = GAP + (self.max_y - self.min_y + 1) * STEP
        c.config(scrollregion=(0, 0, width, height))

    @staticmethod
    def shown(char):
        return '' if char == EMPTY else char

    def set_square(self, cx, cy, i, char):
        self.cells[(cx, cy)][i] = char
        if char != '9':
            self.powers.pop((cx, cy, i), None)
        self.canvas.itemconfig(self.texts[(cx, cy, i)], text=self.shown(char))
        self.update_label(cx, cy, i)
        self.mark_dirty()

    def update_label(self, cx, cy, i):
        """Under a 9: the first three letters of the power-up it gives."""
        self.canvas.itemconfig(self.labels[(cx, cy, i)], text=self.powers.get((cx, cy, i), '')[:3])

    # ---------- Mouse ----------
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
        if not spot or (self.tool == '9' and not clicked):   # 9s are placed one click at a time
            return
        cx, cy, i = spot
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
        if self.tool == '9':
            self.ask_power_up(cx, cy, i, event)
        elif self.cells[(cx, cy)][i] != self.tool:
            self.set_square(cx, cy, i, self.tool)
        self.on_hover(event)

    def ask_power_up(self, cx, cy, i, event):
        """A popup with a dropdown of every power-up. OK places the 9."""
        if not self.kinds:
            messagebox.showerror('No power-ups found', f'Could not read "enum PowerUp" from {LEVEL_H}.')
            return
        names = [name for name, _ in self.kinds]
        about = dict(self.kinds)
        win = tk.Toplevel(self)
        win.title('Power-up')
        win.transient(self)
        win.resizable(False, False)
        win.geometry(f'+{event.x_root + 12}+{event.y_root + 12}')
        tk.Label(win, text=f'Which power-up does the 9 at cell ({cx}, {cy}), square ({i % SIZE}, {i // SIZE}) give?',
                 padx=10, pady=8).pack()
        choice = ttk.Combobox(win, values=names, state='readonly', width=24)
        choice.set(self.powers.get((cx, cy, i), names[0]))
        choice.pack(padx=10)
        description = tk.Label(win, text=about[choice.get()], wraplength=320, fg='#555555', padx=10, pady=6)
        description.pack()
        choice.bind('<<ComboboxSelected>>', lambda e: description.config(text=about[choice.get()]))

        def place():
            name = choice.get()             # read it before closing: the dropdown goes away with the window
            win.destroy()
            if self.cells[(cx, cy)][i] != '9':
                self.set_square(cx, cy, i, '9')
            self.powers[(cx, cy, i)] = name
            self.update_label(cx, cy, i)
            self.mark_dirty()

        buttons = tk.Frame(win, pady=8)
        buttons.pack()
        tk.Button(buttons, text='OK', width=8, command=place).pack(side='left', padx=4)
        tk.Button(buttons, text='Cancel', width=8, command=win.destroy).pack(side='left', padx=4)
        win.bind('<Return>', lambda e: place())
        win.bind('<Escape>', lambda e: win.destroy())
        win.grab_set()                      # the level waits until you choose

    def keep_in_place(self, cx, cy, before):
        """After the grid grows left or up, scroll so the clicked cell stays under the mouse."""
        after = self.origin(cx, cy)
        self.canvas.xview_scroll(int(after[0] - before[0]), 'units')
        self.canvas.yview_scroll(int(after[1] - before[1]), 'units')

    def on_right_click(self, event):
        spot = self.spot(event)
        if not spot or spot[:2] not in self.cells:
            return
        cx, cy, i = spot
        menu = tk.Menu(self, tearoff=0)
        menu.add_command(label='Clear this square', command=lambda: self.set_square(cx, cy, i, EMPTY))
        menu.add_command(label=f'Clear cell ({cx}, {cy})', command=lambda: self.clear_cell(cx, cy))
        menu.add_separator()
        menu.add_command(label=f'Delete cell ({cx}, {cy})', command=lambda: self.delete_cell(cx, cy))
        menu.tk_popup(event.x_root, event.y_root)

    def clear_cell(self, cx, cy):
        for i in range(SIZE * SIZE):
            self.set_square(cx, cy, i, EMPTY)

    def delete_cell(self, cx, cy):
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
        self.title(f'LevelMaker - {name}' + (' *' if self.dirty else ''))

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
        self.path, self.dirty = path, False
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
    LevelMaker().mainloop()
