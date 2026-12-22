"""
pixels.py - Palettes, indexed pictures and small drawing helpers
"""

from pathlib import Path

import numpy as np
from PIL import Image

ASSETS = Path(__file__).resolve().parent.parent / 'assets'
PALETTES = {}


def rgb(text):
    """'ff8040' as the closest color that the console has"""
    c = [int(text[i:i + 2], 16) for i in (0, 2, 4)]
    return tuple((v >> 3) << 3 | (v >> 3) >> 2 for v in c)


def neogeo(c):
    r, g, b = (v >> 3 for v in c)
    return ((r & 1) << 14 | (g & 1) << 13 | (b & 1) << 12 |
            (r >> 1) << 8 | (g >> 1) << 4 | (b >> 1))


class Palette:
    """Named ramps of up to 15 colors in all: Palette('hero', skin='6b3a2a c97b52', ...)"""

    def __init__(self, name, **ramps):
        self.name, self.colors, self.ramps = name, [(255, 0, 255)], {}
        for ramp, colors in ramps.items():
            indexes = []
            for color in colors.split():
                if color.startswith('@'):       # A color of an earlier ramp: @steel.0
                    other, i = color[1:].split('.')
                    indexes.append(self.ramps[other][int(i)])
                    continue
                c = rgb(color)
                if c not in self.colors[1:]:
                    self.colors.append(c)
                indexes.append(self.colors.index(c, 1))
            self.ramps[ramp] = indexes
        if len(self.colors) > 16:
            raise ValueError(f'{name}: {len(self.colors) - 1} colors')
        PALETTES[name] = self

    def __getattr__(self, name):
        try:
            return self.__dict__['ramps'][name]
        except KeyError:
            raise AttributeError(name) from None

    def yaml(self):
        colors = [0x8000] + [neogeo(c) for c in self.colors[1:]]
        colors += [0x8000] * (16 - len(colors))
        return f"  {self.name}: {{ colors: [{', '.join(f'0x{c:04X}' for c in colors)}] }}"


def image(indexes, palette):
    table = np.array(palette.colors + [(0, 0, 0)] * (16 - len(palette.colors)), np.uint8)
    rgba = np.zeros((*indexes.shape, 4), np.uint8)
    rgba[..., :3] = table[indexes]
    rgba[..., 3] = np.where(indexes > 0, 255, 0)
    rgba[indexes == 0] = 0
    return Image.fromarray(rgba, 'RGBA')


def sheet(frames, columns=0):
    """Frames of the same size next to each other"""
    columns = columns or len(frames)
    h, w = frames[0].shape
    rows = -(-len(frames) // columns)
    out = np.zeros((rows * h, columns * w), np.int32)
    for i, f in enumerate(frames):
        y, x = i // columns * h, i % columns * w
        out[y:y + h, x:x + w] = f
    return out


def save(name, indexes, palette):
    ASSETS.mkdir(exist_ok=True)
    image(np.asarray(indexes), palette).save(ASSETS / f'{name}.png', optimize=True)


def save_indexed(name, indexes, palette):
    """For palettes that the game sets: the numbers of the colors count, not how they look"""
    ASSETS.mkdir(exist_ok=True)
    out = Image.fromarray(np.asarray(indexes, np.uint8), 'P')
    out.putpalette([v for color in palette.colors for v in color])
    out.save(ASSETS / f'{name}.png', optimize=True, bits=4)


def write_palettes():
    lines = ['# Written by art/make_art.py', 'palettes:']
    lines += [p.yaml() for p in PALETTES.values()]
    (ASSETS / 'palettes.yaml').write_text('\n'.join(lines) + '\n')


def noise(shape, cells, seed, octaves=4, wrap=(False, False), gain=0.5):
    """Fractal value noise from 0 to 1. `cells` (y, x) are the cells of the first octave,
    and `wrap` makes the edges fit together."""
    rng = np.random.default_rng(seed)
    h, w = shape
    total, weight, norm = np.zeros(shape), 1.0, 0.0
    cy, cx = cells
    for _ in range(octaves):
        grid = rng.random((cy + 1, cx + 1))
        if wrap[0]:
            grid[-1] = grid[0]
        if wrap[1]:
            grid[:, -1] = grid[:, 0]
        y, x = np.arange(h) * cy / h, np.arange(w) * cx / w
        y0, x0 = y.astype(int), x.astype(int)
        fy, fx = y - y0, x - x0
        fy, fx = fy * fy * (3 - 2 * fy), fx * fx * (3 - 2 * fx)
        a = grid[np.ix_(y0, x0)] * (1 - fx) + grid[np.ix_(y0, x0 + 1)] * fx
        b = grid[np.ix_(y0 + 1, x0)] * (1 - fx) + grid[np.ix_(y0 + 1, x0 + 1)] * fx
        total += weight * (a * (1 - fy)[:, None] + b * fy[:, None])
        norm += weight
        weight *= gain
        cy, cx = cy * 2, cx * 2
    return total / norm


def steps(values, thresholds, indexes):
    """Values as flat color steps: indexes[0] below the first threshold, and so on"""
    return np.asarray(indexes)[np.digitize(values, thresholds)]


def majority(indexes, iterations=1):
    """Give pixels that differ from most of their eight neighbors the color of these"""
    out = np.asarray(indexes).copy()
    for _ in range(iterations):
        p = np.pad(out, 1, mode='edge')
        around = np.stack([p[1 + dy:p.shape[0] - 1 + dy, 1 + dx:p.shape[1] - 1 + dx]
                           for dy in (-1, 0, 1) for dx in (-1, 0, 1) if dy or dx])
        same = (around == out).sum(0)
        best, count = out.copy(), np.zeros(out.shape, int)
        for v in np.unique(out):
            c = (around == v).sum(0)
            best = np.where(c > count, v, best)
            count = np.maximum(c, count)
        out = np.where((same <= 1) & (count >= 5), best, out)
    return out
