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

    @classmethod
    def of(cls, name, colors):
        """From a list of colors"""
        p = cls(name)
        p.colors += [tuple(int(v) >> 3 << 3 | int(v) >> 5 for v in c) for c in colors]
        if len(p.colors) > 16:
            raise ValueError(f'{name}: {len(colors)} colors')
        return p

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


def write_palettes(every):
    """All of them, or only the new ones into those that are there"""
    path = ASSETS / 'palettes.yaml'
    lines = {}
    if not every:
        for line in path.read_text().splitlines()[2:]:
            lines[line.split(':')[0].strip()] = line
    lines |= {p.name: p.yaml() for p in PALETTES.values()}
    path.write_text('\n'.join(['# Written by art/make_art.py', 'palettes:', *lines.values()]) + '\n')
