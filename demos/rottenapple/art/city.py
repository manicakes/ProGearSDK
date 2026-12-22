"""
city.py - Ninth Avenue in 1986: the block across the street, the skyline, the sky, the road

The pictures are painted in full color with few tones, then light falls on them in flat steps.
The asset compiler divides them between palettes, tile by tile (mode: highcolor).
"""

import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / 'tools'))
from genfont import char_to_pixels  # noqa: E402

from PIL import Image  # noqa: E402

from pixels import ASSETS, Palette, image, noise, save  # noqa: E402

# Heights in the world. The view shows 224 of the 304 lines when it is not zoomed out
RAIL, DECK, SHOPS, BASE = 120, 134, 136, 186
WIDTH = 1312
LOT = 928


def hexes(text):
    return [np.array([int(c[i:i + 2], 16) for i in (0, 2, 4)], float) for c in text.split()]


BRICK = hexes('2c1820 482430 64303a 803c40 9c5048')
BROWN = hexes('241c24 3c2c30 584038 745444 947058')
STONE = hexes('242430 3c3c4c 585868 787884 9c9ca0')
SOOT = hexes('181824 282838 3a3a4e 50506a 6c6c88')
TAN = hexes('342830 54403c 7c6048 a08058 c4a470')
STEEL = hexes('10181c 1c2c30 2c4444 446060 6c8c84')
IRON = hexes('0c0c14 1c1c28 34343c 54545c')
GLASS = hexes('10142c 1c2448 2c3c68 486090')
WARM = hexes('9c5018 d08028 f8b848 fce890')
WOOD = hexes('28140c 482414 6c3c1c 905828')
PAPER = hexes('585058 8c8480 c0b8a8 ece4d0')
NIGHT = np.array([0, 0, 0], float)


def tone(color):
    """'ff8040' as a color"""
    return hexes(color)[0]


class Canvas:
    def __init__(self, w, h):
        self.w, self.h = w, h
        self.px = np.zeros((h, w, 3))
        self.a = np.zeros((h, w), bool)
        self.glow = np.zeros((h, w), bool)          # Shines by itself: no shading
        self.light = np.zeros((h, w, 3))

    def rect(self, x, y, w, h, color, glow=False):
        x0, y0, x1, y1 = max(int(x), 0), max(int(y), 0), min(int(x + w), self.w), min(int(y + h), self.h)
        if x1 > x0 and y1 > y0:
            self.px[y0:y1, x0:x1] = color
            self.a[y0:y1, x0:x1] = True
            self.glow[y0:y1, x0:x1] = glow

    def dot(self, x, y, color, glow=False):
        self.rect(x, y, 1, 1, color, glow)

    def line(self, x0, y0, x1, y1, color, thick=1):
        n = int(max(abs(x1 - x0), abs(y1 - y0))) + 1
        for i in range(n):
            t = i / max(n - 1, 1)
            self.rect(round(x0 + (x1 - x0) * t), round(y0 + (y1 - y0) * t), thick, thick, color)

    def lamp(self, x, y, radius, color, squash=1.0, strength=1.0):
        yy, xx = np.mgrid[0:self.h, 0:self.w]
        d = np.hypot(xx - x, (yy - y) * squash) / radius
        self.light += (np.clip(1 - d, 0, 1) ** 1.3)[..., None] * np.array(color, float) * strength

    def text(self, x, y, text, color, glow=False, gap=1, tall=7, shadow=None):
        for char in text:
            if char == ' ':
                x += 3
                continue
            m = letter(char)
            if tall != 7:
                m = m[(np.arange(tall) * 7 // tall)]
            for j, i in zip(*np.nonzero(m)):
                if shadow is not None:
                    self.dot(x + i + 1, y + j + 1, shadow)
            for j, i in zip(*np.nonzero(m)):
                self.dot(x + i, y + j, color, glow)
            x += m.shape[1] + gap
        return x


def letter(char):
    m = np.array(char_to_pixels(char), bool)
    columns = np.nonzero(m.any(0))[0]
    return m[0:7, columns[0]:columns[-1] + 1]


def text_width(text, gap=1):
    return sum(3 if c == ' ' else letter(c).shape[1] + gap for c in text) - gap


# === Walls ===

def bricks(c, x, y, w, h, ramp, rng):
    """Courses of four lines, with single bricks darker or lighter and soot from above"""
    c.rect(x, y, w, h, ramp[2])
    for j in range(0, int(h), 4):
        c.rect(x, y + j + 3, w, 1, ramp[1])
        shift = 0 if (j // 4) % 2 else 4
        for i in range(-shift, int(w), 8):
            r = rng.random()
            if r < 0.16:
                x0 = max(i, 0)
                c.rect(x + x0, y + j, min(i + 7, w) - x0, 3, ramp[3 if r < 0.07 else 1])
    for _ in range(int(w * h / 900)):               # Streaks of soot
        sx, sy = x + rng.integers(0, max(int(w) - 3, 1)), y + rng.integers(0, max(int(h) - 8, 1))
        for k in range(int(rng.integers(6, 22))):
            if sy + k < y + h and rng.random() < 0.8:
                c.rect(sx, sy + k, 2, 1, ramp[1])
    c.rect(x, y, 1, h, ramp[3])
    c.rect(x + w - 2, y, 2, h, ramp[1])


def window(c, x, y, w, h, kind, trim, rng):
    c.rect(x - 1, y - 3, w + 2, 2, trim[3])         # Lintel and sill
    c.rect(x - 1, y - 1, w + 2, 1, trim[0])
    c.rect(x - 1, y + h, w + 2, 2, trim[4])
    c.rect(x - 1, y + h + 2, w + 2, 1, trim[0])
    if kind == 'boards':
        c.rect(x, y, w, h, WOOD[1])
        for j in range(0, h, 4):
            c.rect(x, y + j, w, 3, WOOD[2 + (j // 4) % 2])
        c.line(x, y + h - 2, x + w - 2, y + 1, WOOD[3], 2)
        return
    lit = kind in ('lit', 'curtain', 'person', 'tv')
    if kind == 'tv':
        c.rect(x, y, w, h, tone('304878'), True)
        c.rect(x + 1, y + h // 2, w - 2, h // 2, tone('5880b8'), True)
        c.rect(x + 2, y + h - 5, 4, 3, tone('c0e0f8'), True)
    elif lit:
        c.rect(x, y, w, h, WARM[2], True)
        c.rect(x, y, w, 2, WARM[1], True)
        c.rect(x + 1, y + h // 2, w - 2, 1, WARM[3], True)
        if kind == 'curtain':
            c.rect(x, y, w // 3, h, WARM[1], True)
            c.rect(x + w - w // 3, y, w // 3, h, WARM[1], True)
            c.rect(x, y + 2, 1, h - 2, WARM[0], True)
        if kind == 'person':
            c.rect(x + w // 2 - 2, y + 5, 4, 4, IRON[1], True)
            c.rect(x + w // 2 - 3, y + 9, 7, h - 9, IRON[1], True)
    else:
        c.rect(x, y, w, h, GLASS[1])
        c.rect(x, y, w, 3, GLASS[0])
        for k in range(h):                          # The sky in the glass
            a = x + w - 3 - k // 2
            if a >= x:
                c.rect(a, y + k, 2, 1, GLASS[2])
        if rng.random() < 0.4:
            c.rect(x, y, w, int(rng.integers(3, h // 2 + 2)), PAPER[1])     # A blind
    c.rect(x, y + h // 2, w, 1, IRON[1])
    c.rect(x + w // 2, y, 1, h, IRON[1])
    if kind == 'ac':
        c.rect(x + 1, y + h - 6, w - 2, 7, STONE[3])
        c.rect(x + 1, y + h - 6, w - 2, 1, STONE[4])
        for k in range(2, w - 3, 2):
            c.rect(x + k, y + h - 4, 1, 4, STONE[1])


def cornice(c, x, y, w, ramp):
    c.rect(x - 2, y, w + 4, 2, ramp[4])
    c.rect(x - 2, y + 2, w + 4, 3, ramp[3])
    c.rect(x - 1, y + 5, w + 2, 1, ramp[0])
    for i in range(0, int(w), 6):
        c.rect(x + i + 1, y + 6, 3, 4, ramp[3])
        c.rect(x + i + 1, y + 10, 3, 1, ramp[0])


def fire_escape(c, x, tops, w, bottom):
    """Platforms with railings below the windows, and stairs between them"""
    for i, y in enumerate(tops):
        for k in range(2):                          # A shadow on the wall
            c.rect(x + 3, y + 4 + k * 3, w, 1, IRON[0])
        c.rect(x, y, w, 2, IRON[3])
        c.rect(x, y + 2, w, 1, IRON[0])
        c.rect(x, y - 9, w, 1, IRON[3])
        for k in range(0, w + 1, 3):
            c.rect(x + min(k, w - 1), y - 9, 1, 9, IRON[2])
        if i + 1 < len(tops):
            down = tops[i + 1]
            a, b = (x + 4, x + w - 8) if i % 2 else (x + w - 8, x + 4)
            c.line(a, y + 2, b, down - 1, IRON[1], 2)
            c.line(a + 2, y + 2, b + 2, down - 1, IRON[3], 1)
        elif bottom:
            c.rect(x + 6, y + 2, 1, bottom - y, IRON[2])
            c.rect(x + 11, y + 2, 1, bottom - y, IRON[2])
            for k in range(y + 4, bottom, 3):
                c.rect(x + 7, k, 4, 1, IRON[2])


TAGS = [tone(c) for c in ('d83878', '38a8c8', 'e8a030', '80c048', 'c8c8d8', '9050c8')]


WORDS = 'ZEKE KAOS ROT SMOG 9TH LOU FLEA TAXI RATZ BYTE KOZ JINX DUKE MOE'.split()


def smooth(m):
    """Twice as large, with round corners"""
    p = np.pad(m, 1)
    c, up, down, left, right = p[1:-1, 1:-1], p[:-2, 1:-1], p[2:, 1:-1], p[1:-1, :-2], p[1:-1, 2:]
    edge = (up != down) & (left != right)
    out = np.zeros((2 * m.shape[0], 2 * m.shape[1]), bool)
    out[0::2, 0::2] = np.where(edge & (left == up), left, c)
    out[0::2, 1::2] = np.where(edge & (up == right), right, c)
    out[1::2, 0::2] = np.where(edge & (left == down), left, c)
    out[1::2, 1::2] = np.where(edge & (down == right), right, c)
    return out


def tag(c, x, y, w, h, rng, color=None, fat=False, word=None):
    """Somebody was here: fat letters that lean, dance and overlap"""
    color = TAGS[rng.integers(len(TAGS))] if color is None else color
    word = WORDS[rng.integers(len(WORDS))] if word is None else word
    masks = [smooth(letter(k)) for k in word]
    while len(masks) > 1 and sum(m.shape[1] - 1 for m in masks) > w:
        masks.pop()
    total = sum(m.shape[1] - 1 for m in masks)
    px = x + max((w - total) // 2, 0)
    for m in masks:
        rows = np.linspace(0, 13.99, h).astype(int)
        m = m[rows]
        py = y + int(rng.integers(-1, 2))
        lean = [int(3 - 5 * j / h) for j in range(h)]
        spots = [(px + i + lean[j], py + j) for j, i in zip(*np.nonzero(m))]
        for i, j in spots:
            c.rect(i - 1, j - 1, 4, 4, color * 0.22)
        inside = set(spots)
        for i, j in spots:
            top = (i, j - 1) not in inside
            c.dot(i, j, np.minimum(color * 1.35 + 30, 255) if top else
                  color * (1.0 if j - py < h * 0.6 else 0.72))
        px += m.shape[1] - 1


# === Shops ===

SIGNS = {}


def shop(c, x, w, name, kind, rng, board=None, ink=None, glow=True):
    """From the sign to the pavement"""
    top, base = SHOPS, BASE
    board = tone('a02020') if board is None else board
    ink = tone('fcf0c0') if ink is None else ink
    c.rect(x, top, w, base - top, SOOT[1])
    c.rect(x, top, w, 13, board)
    c.rect(x, top, w, 1, board * 1.3)
    c.rect(x, top + 12, w, 1, board * 0.45)
    tw = text_width(name)
    c.text(x + (w - tw) // 2, top + 3, name, ink, glow, shadow=board * 0.4)
    y = top + 14
    h = base - y
    if kind == 'shut':                              # A shutter, and what was sprayed on it
        for j in range(0, h - 1, 3):
            c.rect(x + 2, y + j, w - 4, 2, STONE[2])
            c.rect(x + 2, y + j, w - 4, 1, STONE[3])
            c.rect(x + 2, y + j + 2, w - 4, 1, STONE[0])
        c.rect(x, y, 2, h, STONE[1])
        c.rect(x + w - 2, y, 2, h, STONE[1])
        n = max(1, w // 34)
        for i in range(n):
            tag(c, x + 4 + i * (w - 8) // n, y + 7 + rng.integers(0, 6), (w - 10) // n, 18, rng)
        c.rect(x, base - 2, w, 2, STONE[0])
        return
    door = 14
    glass = w - door - 6
    for part, (gx, gw) in enumerate(((x + 2, glass), (x + w - door - 2, door))):
        c.rect(gx, y, gw, h - (6 if part == 0 else 1), IRON[0])
        c.rect(gx + 1, y + 1, gw - 2, h - (8 if part == 0 else 3), WARM[1], True)
        c.rect(gx + 1, y + 1, gw - 2, 7, WARM[2], True)
        c.rect(gx + 1, y + 1, gw - 2, 2, WARM[3], True)
    c.rect(x + 2, base - 6, glass, 6, WOOD[2])
    c.rect(x + 2, base - 6, glass, 1, WOOD[3])
    dx = x + w - door - 2
    c.rect(dx + 1, y + 18, door - 2, h - 19, WOOD[1])
    c.rect(dx + 3, y + 21, door - 6, h - 25, WOOD[2])
    c.rect(dx + door - 4, y + 19, 1, 3, WARM[2])
    floor = base - 7
    if kind == 'deli':
        for row in range(3):
            c.rect(x + 3, floor - 5 - row * 8, glass - 2, 1, WOOD[1], True)
            for i in range(x + 4, x + glass - 1, 3):
                color = [tone(v) for v in ('c03028', '48803c', 'e8d8a8', '3868a0', 'd87828')][
                    rng.integers(5)]
                t = int(rng.integers(3, 6))
                c.rect(i, floor - 5 - row * 8 - t, 2, t, color, True)
    elif kind == 'bar':
        c.rect(x + 3, y + 1, glass - 2, h - 8, tone('4c1c18'), True)
        c.rect(x + 3, y + 12, glass - 2, 1, tone('983820'), True)
        for i in range(x + 6, x + glass - 6, 13):
            c.rect(i, y + 14, 4, 4, IRON[1], True)
            c.rect(i - 1, y + 18, 6, 12, IRON[1], True)
    elif kind == 'pawn':
        for i in range(x + 5, x + glass - 8, 11):
            c.rect(i, floor - 13, 8, 7, IRON[1], True)
            c.rect(i + 1, floor - 12, 5, 5, tone('5890b0'), True)
            c.rect(i + 1, floor - 5, 7, 2, tone('b88828'), True)
            c.rect(i + 2, floor - 24, 2, 8, tone('a85828'), True)
            c.rect(i + 1, floor - 19, 4, 4, tone('a85828'), True)
        for i in range(x + 3, x + glass, 5):         # Bars
            c.rect(i, y + 1, 1, h - 8, IRON[1], True)
    elif kind == 'pizza':
        c.rect(x + 3, floor - 11, glass - 2, 11, tone('d8d0c0'), True)
        c.rect(x + 3, floor - 11, glass - 2, 2, tone('b03028'), True)
        for i in range(x + 8, x + glass - 6, 16):
            c.rect(i, floor - 26, 5, 5, tone('9c5c40'), True)
            c.rect(i - 1, floor - 28, 7, 2, PAPER[3], True)
            c.rect(i - 2, floor - 21, 9, 10, PAPER[3], True)
    elif kind == 'arcade':
        c.rect(x + 3, y + 1, glass - 2, h - 8, tone('201040'), True)
        for i, s in enumerate(range(x + 6, x + glass - 8, 12)):
            c.rect(s, floor - 23, 9, 23, IRON[1], True)
            c.rect(s + 1, floor - 20, 7, 7, TAGS[i % 4], True)
            c.rect(s + 1, floor - 23, 7, 2, TAGS[(i + 2) % 5], True)
    elif kind == 'laundry':
        c.rect(x + 3, y + 8, glass - 2, h - 15, tone('78a0a0'), True)
        for i in range(x + 5, x + glass - 8, 12):
            c.rect(i, floor - 13, 10, 13, PAPER[3], True)
            c.rect(i + 2, floor - 10, 6, 6, GLASS[2], True)
    c.rect(x + 2, y, glass, 1, IRON[0])
    for i in range(x + 2 + glass // 2, x + 3 + glass // 2):
        c.rect(i, y, 1, h - 6, IRON[0], True)


def awning(c, x, y, w, a, b):
    for i in range(w):
        for j in range(9):
            shift = i + (j // 3)
            if 0 <= i < w:
                c.rect(x + i, y + j, 1, 1, a if (i // 5) % 2 else b)
    c.rect(x, y, w, 1, tone('e8e0d0'))
    for i in range(0, w, 5):
        c.rect(x + i + 1, y + 9, 3, 1, a if (i // 5) % 2 else b)
    c.rect(x, y + 10, w, 1, IRON[0])


# === The elevated line ===

PILLARS = (-4, 100, 194, 275, 388, 500, 600, 686, 808, 902, 990, 1080, 1170, 1260)


def deck(c):
    w = c.w
    c.rect(0, RAIL, w, 14, STEEL[2])
    c.rect(0, RAIL, w, 1, STEEL[4])
    c.rect(0, RAIL + 1, w, 2, STEEL[3])
    c.rect(0, RAIL + 3, w, 1, STEEL[0])
    c.rect(0, RAIL + 11, w, 2, STEEL[3])
    c.rect(0, RAIL + 13, w, 1, STEEL[0])
    for x in range(0, w, 16):                       # Lattice
        for k in range(7):
            c.rect(x + k, RAIL + 4 + k, 2, 1, STEEL[3])
            c.rect(x + 15 - k, RAIL + 4 + k, 2, 1, STEEL[1])
        c.rect(x, RAIL + 3, 1, 9, STEEL[1])
    for x in range(2, w, 6):                        # The ends of the ties
        c.rect(x, RAIL - 2, 3, 2, WOOD[1])
    c.rect(0, RAIL - 3, w, 1, STONE[3])
    for y in range(3):                              # It darkens what is below
        c.px[RAIL + 14 + y * 2:RAIL + 16 + y * 2] *= 0.5 + y * 0.18
    for x in PILLARS:
        pillar(c, x)


def pillar(c, x):
    top = RAIL + 14
    c.rect(x, top, 10, BASE + 3 - top, STEEL[1])
    c.rect(x, top, 2, BASE + 3 - top, STEEL[3])
    c.rect(x + 8, top, 2, BASE + 3 - top, STEEL[0])
    for y in range(top, BASE, 8):
        for k in range(4):
            c.rect(x + 2 + k, y + k, 2, 1, STEEL[2])
            c.rect(x + 6 - k, y + 4 + k, 2, 1, STEEL[2])
    for k in range(6):                              # Brackets
        c.rect(x - 6 + k, top, 1, k + 1, STEEL[2])
        c.rect(x + 15 - k, top, 1, k + 1, STEEL[1])
    c.rect(x - 2, BASE, 14, 4, STEEL[0])
    c.rect(x - 2, BASE, 14, 1, STEEL[3])


# === Houses ===

def house(c, x, w, top, ramp, trim, rng, floors=None, step=30, kinds=None, escape=None, win=10,
          bottom=SHOPS):
    bricks(c, x, top, w, bottom - top, ramp, rng)
    cornice(c, x, top, w, trim)
    count = max(1, int((w - 8) // (win + 10)))
    gap = (w - count * win) / (count + 1)
    rows = []
    y = SHOPS - 34
    while y > top + 12:
        rows.append(y)
        y -= step
    kinds = kinds or ['dark'] * 5 + ['lit'] * 3 + ['curtain'] * 3 + ['ac'] * 2 + ['person', 'tv',
                                                                               'boards']
    for y in rows:
        for i in range(count):
            window(c, round(x + gap + i * (win + gap)), y, win, 16, kinds[rng.integers(len(kinds))],
                   trim, rng)
    if escape is not None:
        tops = sorted(r + 20 for r in rows)
        fire_escape(c, x + escape, tops, min(46, w - escape - 4), 0)


def tower_tank(c, x, y):
    """A water tank on legs"""
    for k in (0, 6, 12):
        c.rect(x + 1 + k, y - 10, 1, 10, IRON[1])
    c.line(x + 1, y - 9, x + 13, y - 2, IRON[1])
    c.rect(x - 1, y - 28, 17, 18, WOOD[1])
    for k in range(0, 17, 3):
        c.rect(x - 1 + k, y - 28, 1, 18, WOOD[0])
    c.rect(x - 1, y - 28, 3, 18, WOOD[2])
    c.rect(x - 1, y - 24, 17, 1, IRON[2])
    c.rect(x - 1, y - 14, 17, 1, IRON[2])
    for k in range(7):
        c.rect(x - 2 + k, y - 29 - k // 1, 19 - 2 * k, 1, WOOD[1 if k % 2 else 2])


def antenna(c, x, y):
    c.rect(x, y - 16, 1, 16, IRON[2])
    for k, w in ((0, 9), (3, 7), (6, 5)):
        c.rect(x - w // 2, y - 15 + k, w, 1, IRON[2])


def billboard(c, x, y, w, h, lines, back, ink, legs):
    c.rect(x + 4, y + h, 2, legs, IRON[1])
    c.rect(x + w - 6, y + h, 2, legs, IRON[1])
    c.line(x + 4, y + h + legs - 1, x + w - 6, y + h, IRON[1])
    c.rect(x - 1, y - 1, w + 2, h + 2, IRON[2])
    c.rect(x, y, w, h, back)
    c.rect(x, y, w, 1, back * 1.25)
    ty = y + (h - len(lines) * 9 + 1) // 2
    for line in lines:
        c.text(x + (w - text_width(line)) // 2, ty, line, ink)
        ty += 9


def fence(c, x, w, top, bottom):
    """Chain links between posts"""
    for y in range(top, bottom):
        for i in range(w):
            if (i + y) % 6 == 0 or (i - y) % 6 == 0:
                c.dot(x + i, y, STONE[2])
    c.rect(x, top - 1, w, 1, STONE[4])
    for i in range(0, w, 26):
        c.rect(x + i, top - 3, 2, bottom - top + 3, STONE[3])


def behind(c, x, w, rng):
    """What one sees under the tracks where no house is: dark blocks far away. Nothing is left
    open here, so the skyline needs no sprites on these lines."""
    c.rect(x, SHOPS - 2, w, BASE - SHOPS + 2, tone('241c44'))
    i = 0
    while i < w:
        wide, top = int(rng.integers(12, 28)), SHOPS + int(rng.integers(0, 22))
        wide = min(wide, w - i)
        c.rect(x + i, top, wide, BASE - top, tone('181434') if (i // 7) % 2 else tone('1e183c'))
        for y in range(top + 4, BASE - 14, 5):
            for k in range(3, wide - 2, 4):
                if rng.random() < 0.22:
                    c.rect(x + i + k, y, 2, 2, tone(('f8c060', 'a06840', '707098')[rng.integers(3)]),
                           True)
        i += wide
    c.rect(x, BASE - 5, w, 5, IRON[1])


def block():
    rng = np.random.default_rng(12)
    c = Canvas(WIDTH, 192)
    # --- Lou's corner ---
    house(c, 0, 104, 84, BRICK, STONE, rng, escape=40)
    shop(c, 0, 58, 'DELI', 'deli', rng, tone('186848'), tone('fce890'))
    awning(c, 0, SHOPS + 13, 42, tone('186848'), tone('d8d0b8'))
    shop(c, 58, 46, '418', 'shut', rng, SOOT[2], PAPER[3], False)
    house(c, 106, 92, 104, BROWN, TAN, rng)
    shop(c, 106, 92, 'PAWN LOANS', 'pawn', rng, tone('d8a018'), tone('301018'), False)
    tower_tank(c, 150, 104)
    house(c, 200, 78, 66, SOOT, STONE, rng, escape=16)
    shop(c, 200, 78, 'BAR', 'bar', rng, tone('302040'), tone('ff70a0'))
    house(c, 280, 110, 86, BRICK, TAN, rng)
    shop(c, 280, 62, 'WASH', 'laundry', rng, tone('2868a0'), tone('f0f8ff'))
    shop(c, 342, 48, 'TV', 'shut', rng, tone('903020'), PAPER[3], False)
    antenna(c, 300, 86)
    antenna(c, 368, 86)
    # --- A gap in the row of houses ---
    bricks(c, 390, 96, 22, BASE - 96, BRICK, rng)
    behind(c, 412, 96, rng)
    fence(c, 412, 96, 150, BASE)
    billboard(c, 413, 86, 94, 30, ['LORD REALTY', 'WE OWN IT'], tone('d8c890'), tone('a02020'), 20)
    for i in range(9):                              # What people left there
        x = 414 + rng.integers(0, 86)
        w, h = rng.integers(6, 15), rng.integers(4, 12)
        c.rect(x, BASE - h, w, h, [WOOD[1], STONE[1], IRON[2], BROWN[1]][rng.integers(4)])
        c.rect(x, BASE - h, w, 1, [WOOD[3], STONE[3], IRON[3], BROWN[3]][rng.integers(4)])
    # --- The second row ---
    house(c, 508, 96, 80, TAN, STONE, rng, escape=30)
    shop(c, 508, 96, 'HOTEL ASTRO', 'bar', rng, tone('601828'), tone('fcd870'))
    house(c, 606, 84, 104, BRICK, STONE, rng)
    shop(c, 606, 84, 'PIZZA', 'pizza', rng, tone('b02820'), tone('f8f0d8'))
    awning(c, 606, SHOPS + 13, 64, tone('b02820'), tone('e8e0c8'))
    house(c, 692, 120, 62, SOOT, BROWN, rng, escape=60)
    shop(c, 692, 74, 'ARCADE', 'arcade', rng, tone('281058'), tone('50f0f0'))
    shop(c, 766, 46, 'KEYS', 'shut', rng, tone('b88018'), tone('201018'), False)
    tower_tank(c, 652, 104)
    house(c, 814, 90, 86, BROWN, STONE, rng)
    shop(c, 814, 90, 'LIQUORS', 'deli', rng, tone('a81830'), tone('fcf0a0'))
    antenna(c, 850, 86)
    # --- The lot at the river ---
    bricks(c, 904, 108, 14, BASE - 108, BROWN, rng)
    behind(c, 918, 394, rng)
    fence(c, 918, 394, 152, BASE)
    for i in range(26):
        x = 920 + rng.integers(0, 380)
        w, h = rng.integers(8, 22), rng.integers(4, 16)
        k = rng.integers(4)
        c.rect(x, BASE - h, w, h, [WOOD[1], STONE[1], IRON[1], BRICK[1]][k])
        c.rect(x, BASE - h, w, 1, [WOOD[3], STONE[3], IRON[3], BRICK[3]][k])
    for x, w, color in ((950, 70, 'a03030'), (1150, 78, '305890'), (1236, 60, '487038')):
        container(c, x, BASE - 30, w, tone(color), rng)
    billboard(c, 998, 140, 76, 28, ['EVICTION', 'SALE'], tone('d8c890'), tone('a02020'), 18)
    # Pavement
    c.rect(0, BASE, c.w, 6, STONE[2])
    c.rect(0, BASE, c.w, 1, STONE[4])
    for x in range(0, c.w, 18):
        c.rect(x, BASE + 1, 1, 3, STONE[1])
    c.rect(0, BASE + 4, c.w, 2, STONE[1])
    for x, col in ((118, 0), (232, 1), (330, 3), (540, 2), (760, 4), (846, 5)):
        tag(c, x, 98, 44, 13, rng, TAGS[col])
    deck(c)
    for x in range(30, c.w, 124):                   # A signal lamp on the deck
        c.rect(x, RAIL - 3, 1, 3, IRON[2])
    lights(c)
    out = finish(c, levels=6)
    road = road_strip()
    out = np.vstack([out, np.hstack([road] * (c.w // road.shape[1] + 1))[:, :c.w]])
    # What is empty at the top needs no sprites. There is more of it at the lot, a layer of its own
    Image.fromarray(out[48:, :LOT], 'RGBA').save(ASSETS / 'block.png')
    Image.fromarray(out[112:, LOT:], 'RGBA').save(ASSETS / 'lot.png')


def container(c, x, y, w, color, rng):
    c.rect(x, y, w, BASE - y, color * 0.6)
    for i in range(0, w, 4):
        c.rect(x + i, y + 2, 2, BASE - y - 4, color * 0.85)
    c.rect(x, y, w, 2, color * 1.1)
    c.rect(x, BASE - 2, w, 2, color * 0.35)
    tag(c, x + 6, y + 7, w - 12, 16, rng)


def lights(c):
    warm, pink, cyan = (1.0, 0.62, 0.28), (1.0, 0.2, 0.45), (0.2, 0.85, 0.95)
    for x, w, color, s in ((28, 60, warm, 1.0), (150, 60, warm, 0.7), (238, 56, pink, 1.0),
                           (310, 50, (0.6, 0.85, 1.0), 0.9), (556, 70, warm, 0.9),
                           (646, 64, warm, 1.1), (728, 58, cyan, 1.1), (858, 60, warm, 1.0)):
        c.lamp(x, SHOPS + 22, w * 1.3, color, 0.8, s)
    for x in range(960, WIDTH, 150):
        c.lamp(x, 150, 70, warm, 1.0, 0.7)
    for x in (88, 420, 596, 806):
        c.lamp(x, 158, 58, warm, 1.0, 0.8)


def finish(c, levels=6, ambient=(0.50, 0.46, 0.66)):
    """Light in flat steps, colors of the console"""
    light = np.minimum(c.light, 1.0)
    light = np.round(light * levels) / levels
    fall = np.linspace(0, 1, c.h)[:, None, None]
    base = np.array(ambient) * (0.92 + 0.12 * np.round(fall * 4) / 4)
    shaded = c.px * np.where(c.glow[..., None], 1.0, np.minimum(base + light * 0.85, 1.25))
    rgb = np.clip(shaded, 0, 255).astype(int) >> 3
    out = np.zeros((c.h, c.w, 4), np.uint8)
    out[..., :3] = rgb << 3 | rgb >> 2
    out[..., 3] = np.where(c.a, 255, 0)
    out[~c.a] = 0
    return out


# === Behind everything ===

SKYLINE = Palette('skyline', far='30204c 3c2858 4c3064', mid='201840 281e48 342656', near='141030 1c1638',
                  lamp='f8c060 c07850 80608c 9098c0', red='e03040')
CLOUDS = Palette('clouds', body='38285c 4c3068 683c70 8c4c70 b86470')
MOON = Palette('moon', body='f8f0d0 e8d8b0 c8b090', glow='6c5080 503c70')


def skyline():
    """A strip of 512 pixels that repeats"""
    rng = np.random.default_rng(5)
    w, h = 512, 80
    out = np.zeros((h, w), np.int32)
    p = SKYLINE

    def tower(x, wide, top, color, edge, windows, dark):
        for i in range(int(wide)):
            out[top:, (x + i) % w] = edge if i < 2 else color
        if windows:
            for y in range(top + 4, h - 2, 4):
                for i in range(3, int(wide) - 2, 3):
                    r = rng.random()
                    if r < windows:
                        out[y:y + 2, (x + i) % w] = p.lamp[int(rng.choice(4, p=(.3, .25, .3, .15)))]
                    elif r < windows + 0.25:
                        out[y:y + 2, (x + i) % w] = dark

    for _ in range(26):
        tower(int(rng.integers(0, w)), rng.integers(14, 34), int(rng.integers(38, 70)), p.far[1],
              p.far[2], 0.10, p.far[0])
    # The two that everybody knew
    for x in (96, 124):
        tower(x, 20, 14, p.far[1], p.far[2], 0.0, p.far[0])
        for i in range(2, 20, 2):
            out[18:, x + i] = p.far[0]
        out[18:22, x:x + 20] = p.far[0]
    out[2:14, 106] = p.far[2]
    out[2, 106] = p.red[0]
    for _ in range(17):
        tower(int(rng.integers(0, w)), rng.integers(16, 36), int(rng.integers(48, 78)), p.mid[1],
              p.mid[2], 0.16, p.mid[0])
    # A tall one with steps and a mast
    for k, (wide, top) in enumerate(((44, 62), (34, 46), (24, 30), (14, 22), (6, 12))):
        tower(330 - wide // 2, wide, top, p.mid[1], p.mid[2], 0.2 if k < 3 else 0, p.mid[0])
    out[0:12, 329:331] = p.mid[2]
    out[0, 329:331] = p.red[0]
    # ... and one with a crown
    tower(440, 28, 44, p.mid[1], p.mid[2], 0.2, p.mid[0])
    for k in range(18):
        half = int(13 * (1 - (k / 18) ** 0.6))
        out[43 - k, 454 - half:455 + half] = p.lamp[1] if k % 4 == 1 else p.mid[2]
    out[14:27, 454] = p.mid[2]
    for _ in range(18):
        tower(int(rng.integers(0, w)), rng.integers(20, 44), int(rng.integers(66, 80)), p.near[1],
              p.near[1], 0.10, p.near[0])
    # The moon stands behind it, on this picture as that saves the sprites of a layer
    picture = np.asarray(image(out, p)).copy()
    disc = np.asarray(image(moon(), MOON))
    part = picture[4:52, 200:248]
    free = (part[..., 3] == 0) & (disc[..., 3] > 0)
    part[free] = disc[free]
    Image.fromarray(picture, 'RGBA').save(ASSETS / 'skyline.png')


def clouds():
    h, w = 64, 512
    p = CLOUDS.body
    n = noise((h, w), (3, 7), 21, octaves=5, wrap=(False, True), gain=0.55)
    y = np.linspace(-1, 1, h)[:, None]
    d = n - 0.40 - 0.42 * np.abs(y) ** 2.2
    lower = np.roll(d, 5, 0)
    out = np.zeros((h, w), np.int32)
    solid = d > 0.05
    out[solid] = p[1]
    out[d > 0.14] = p[0]
    rim = solid & (np.roll(d, -4, 0) < 0.06)            # The city lights them from below
    out[rim] = p[3]
    out[solid & (np.roll(d, -2, 0) < 0.05)] = p[4]
    out[solid & ~rim & (np.roll(d, -8, 0) < 0.06)] = p[2]
    del lower
    save('clouds', out, CLOUDS)


def moon():
    yy, xx = np.mgrid[0:48, 0:48]
    r = np.hypot(xx - 23.5, yy - 23.5)
    m = np.zeros((48, 48), np.int32)
    m[r < 23] = MOON.glow[1]
    m[r < 19] = MOON.glow[0]
    m[r < 14.5] = MOON.body[0]
    shade = np.hypot(xx - 19, yy - 20)
    m[(r < 14.5) & (shade > 14)] = MOON.body[1]
    for x, y_, s in ((19, 19, 3), (28, 24, 4), (22, 30, 2.5), (29, 15, 2)):
        m[(np.hypot(xx - x, yy - y_) < s) & (r < 14)] = MOON.body[2]
    return m


# === The train ===

def train():
    """Two cars, 160 pixels each, and the head of the train. Lit, full, and covered in paint"""
    rng = np.random.default_rng(31)
    cars = []
    for kind in range(3):
        c = Canvas(160, 48)
        body, dark, roof = tone('8c3434'), tone('4c1c28'), tone('5c5468')
        c.rect(1, 6, 158, 31, body)
        c.rect(1, 3, 158, 4, roof)
        c.rect(4, 2, 152, 1, tone('8c84a0'))
        for x in (20, 60, 100, 134):
            c.rect(x, 0, 12, 3, tone('3c3848'))
        c.rect(1, 7, 158, 1, tone('c05c50'))
        c.rect(1, 34, 158, 3, dark)
        c.rect(0, 6, 1, 31, IRON[0])
        c.rect(159, 6, 1, 31, IRON[0])
        # Undercarriage
        c.rect(6, 37, 148, 3, IRON[1])
        for x in (14, 34, 116, 136):
            c.rect(x, 37, 10, 8, IRON[1])
            c.rect(x + 1, 38, 8, 7, IRON[2])
            c.rect(x + 3, 40, 4, 4, IRON[3])
        doors = (28, 74, 120)
        for x in range(6, 150, 11):
            if any(abs(x + 4 - d - 6) < 10 for d in doors) or (kind == 2 and x > 128):
                continue
            c.rect(x - 1, 9, 10, 10, IRON[0])
            c.rect(x, 10, 8, 8, WARM[3], True)
            c.rect(x, 16, 8, 2, WARM[2], True)
            if rng.random() < 0.55:
                hx = x + 1 + rng.integers(0, 4)
                c.rect(hx, 13, 4, 5, IRON[1], True)
                c.rect(hx, 12, 3, 3, tone(['805040', 'a87050', '503028'][rng.integers(3)]), True)
        for d in doors:
            if kind == 2 and d == 120:
                d = 112
            c.rect(d - 1, 8, 14, 27, IRON[0])
            c.rect(d, 9, 12, 26, tone('6c2c30'))
            c.rect(d + 1, 11, 4, 9, WARM[3], True)
            c.rect(d + 7, 11, 4, 9, WARM[3], True)
            c.rect(d + 5, 9, 2, 26, IRON[1])
        # Paint over everything below the windows, and over some of them
        for x, w, col, word in ((4, 48, 0, 'KAOS'), (54, 50, 1, 'ZEKE'), (106, 50, 2, 'ROT')) if kind == 0 \
                else ((4, 60, 3, 'SMOG'), (66, 40, 5, 'JINX'), (108, 50, 0, 'FLEA')) if kind == 1 \
                else ((4, 50, 1, 'BYTE'), (56, 46, 2, 'DUKE')):
            tag(c, x, 19, w, 16, rng, TAGS[col], word=word)
        if kind == 2:                                   # The cab
            c.rect(136, 9, 10, 10, IRON[0])
            c.rect(137, 10, 8, 8, tone('304878'), True)
            c.rect(150, 6, 10, 31, tone('6c2c30'))
            c.rect(156, 10, 3, 9, tone('88b0d8'), True)
            c.rect(156, 24, 4, 5, tone('fffff0'), True)
            c.rect(157, 23, 3, 1, WARM[2], True)
            c.rect(156, 30, 3, 2, tone('e03030'), True)
        cars.append(finish(c, ambient=(0.9, 0.85, 1.0)))
    Image.fromarray(np.hstack([cars[i] for i in (0, 1, 0, 1, 2)]), 'RGBA').save(ASSETS / 'train.png')


# === The road and the pavement ===

GROUND = Palette('ground', road='14121c 1c1a26 262432 34323e', slab='2c2834 403c48 54505a 6c6870 8c8688 b0a8a0',
                 water='1c2440 344878', paint='a09870', dirt='382c28')


def road_strip():
    """Asphalt on the far side, 256x16. Goes on forever, and moves with the houses"""
    rng = np.random.default_rng(8)
    g = GROUND
    n = noise((16, 256), (2, 16), 3, octaves=4, wrap=(False, True))
    out = np.where(n > 0.60, g.road[3], np.where(n > 0.46, g.road[2], g.road[1]))
    out[0:2] = g.road[0]
    for _ in range(26):
        out[rng.integers(2, 16), rng.integers(0, 256)] = g.slab[2]
    for x in range(0, 256, 64):
        for k in range(28):
            for y in range(2):
                out[12 + y, (x + k + y) % 256] = g.paint[0] if (k * 7 + y * 3) % 11 else g.road[3]
    return np.asarray(image(out, g))


def pavement(kind, rng):
    """128x96: road, curb and slabs with joints that lean"""
    g = GROUND
    h, w = 96, 128
    out = np.zeros((h, w), np.int32)
    n = noise((h, w), (5, 8), 40, octaves=4, wrap=(False, True))        # The same for all kinds
    fine = np.random.default_rng(77).random((h, w))
    out[:] = np.where(n > 0.62, g.road[3], np.where(n > 0.45, g.road[2], g.road[1]))
    out[(fine > 0.985)] = g.slab[1]
    top = 20                                            # The curb
    out[top - 5:top - 1] = g.road[0]
    out[top - 3:top - 1][n[top - 3:top - 1] > 0.5] = g.dirt[0]
    out[top - 1] = g.slab[4]
    out[top:top + 2] = g.slab[5]
    out[top + 2] = g.slab[3]
    slab = n[top + 3:]
    y = np.arange(h - top - 3)[:, None]
    x = np.arange(w)[None, :]
    color = np.where(slab > 0.66, g.slab[3], np.where(slab > 0.34, g.slab[2], g.slab[1]))
    lean = (x + y // 2) % 64
    rows = np.array([0, 13, 29, 49])
    joint = np.isin(y, rows) & True
    column = np.zeros((h - top - 3, w), bool)
    for i, a in enumerate(rows):
        b = rows[i + 1] if i + 1 < len(rows) else h - top - 3
        column[a:b] = ((x + y // 2 + (i % 2) * 32) % 64 == 0)[a:b]
    for shift, tint in ((1, g.slab[4]), (0, g.slab[0])):
        color = np.where(np.roll(joint | column, shift, 0 if shift else 1) & ((fine[top + 3:] > 0.25) | (shift == 0)),
                         tint, color)
    del lean
    f = fine[top + 3:]
    color[(f > 0.992)] = g.slab[0]
    color[(f < 0.004)] = g.slab[5]
    out[top + 3:] = color

    def blot(cx, cy, rx, ry, c, edge=None, seed=1):
        yy, xx = np.mgrid[0:h, 0:w]
        dx = (xx - cx + w / 2) % w - w / 2
        k = noise((h, w), (12, 12), seed, wrap=(True, True)) * 0.9
        d = np.hypot(dx / rx, (yy - cy) / ry) + k - 0.45
        out[(d < 1.0) & (yy > top + 3)] = c
        if edge is not None:
            out[(d < 0.86) & (yy > top + 3)] = edge

    if kind == 1:                                       # A puddle
        blot(70, 66, 34, 10, g.road[1], g.water[0], 5)
        yy, xx = np.mgrid[0:h, 0:w]
        wet = out == g.water[0]
        out[wet & (yy % 4 == 1) & (noise((h, w), (24, 4), 6, wrap=(True, True)) > 0.52)] = g.water[1]
        out[wet & ~np.roll(wet, 1, 0)] = g.slab[4]
    if kind == 2:                                       # A grate over the subway
        for y0 in range(34, 58):
            for x0 in range(20, 84):
                a = x0 - (y0 - 34) // 2
                edge = y0 in (34, 57) or x0 in (20, 83)
                out[y0, a] = g.slab[4] if edge else (g.road[0] if (x0 % 4 < 2) or y0 == 46 else g.slab[1])
    if kind == 3:                                       # A manhole
        yy, xx = np.mgrid[0:h, 0:w]
        r = np.hypot((xx - 60) / 24, (yy - 70) / 9)
        out[r < 1.12] = g.slab[0]
        out[r < 1.0] = g.slab[2]
        out[(r < 0.9) & ((xx // 3 + yy // 2) % 2 == 0)] = g.slab[1]
        out[(r < 1.0) & (r > 0.9)] = g.slab[3]
    if kind == 4:                                       # Cracks and oil
        blot(36, 78, 24, 7, g.slab[1], g.slab[0], 9)
        px, py = 90, top + 6
        for _ in range(64):
            px += int(rng.integers(-1, 2))
            py += int(rng.random() < 0.75)
            if py < h:
                out[py, px % w] = g.slab[0]
                if rng.random() < 0.3:
                    out[py, (px + 1) % w] = g.slab[4]
        for _ in range(16):
            gx, gy = rng.integers(0, w), rng.integers(top + 8, h)
            out[gy, gx:gx + 2] = g.road[1]
    return out


ORDER = [0, 1, 4, 3, 0, 2, 4, 1, 0, 3, 4, 0, 1, 2, 0, 4, 3, 1, 4, 0]


def ground():
    rng = np.random.default_rng(14)
    parts = [pavement(k, rng) for k in range(5)]
    save('ground', np.hstack(parts), GROUND)
    # The map: which part follows which
    wide = 5 * 8
    rows = []
    for y in range(6):
        rows.append(','.join(str(y * wide + part * 8 + x + 1) for part in ORDER for x in range(8)))
    w = len(ORDER) * 8
    data = ',\n'.join(rows)
    (ASSETS / 'ground.tmx').write_text(f'''<?xml version="1.0" encoding="UTF-8"?>
<map version="1.10" orientation="orthogonal" width="{w}" height="6" tilewidth="16" tileheight="16">
 <tileset firstgid="1" name="ground" tilewidth="16" tileheight="16" tilecount="{wide * 6}" columns="{wide}">
  <image source="ground.png" width="{wide * 16}" height="96"/>
 </tileset>
 <layer id="1" name="ground" width="{w}" height="6">
  <data encoding="csv">
{data}
</data>
 </layer>
</map>
''')


def make():
    ASSETS.mkdir(exist_ok=True)
    block()
    skyline()
    clouds()
    train()
    ground()


if __name__ == '__main__':
    make()
