#!/usr/bin/env python3
"""
check.py - Looks for what gives generated pictures away (see STYLE.md)

    python3 art/check.py        # Everything in assets/, and says what is over its limit
    python3 art/check.py -v     # All numbers

`make check` runs it, too.

Specks are pixels whose color none of their eight neighbors has. The ones that count are those that
stand out from all of them. What flickers is, in a loop, the part of a figure that is another color
in the next picture, after the two have been laid over each other as well as possible. A white rim
is what is left of a white background around a figure.
"""

import sys
from pathlib import Path

import numpy as np
from PIL import Image

ART = Path(__file__).resolve().parent
ASSETS = ART.parent / 'assets'
AROUND = [(y, x) for y in (-1, 0, 1) for x in (-1, 0, 1) if (y, x) != (0, 0)]
STANDS_OUT = 24                         # In lightness, of 255

# Name: percent of specks, and number of colors. Everything has 15 for a palette of the console,
# and what is made of many palettes has a set of colors: the train and the sky one each, the street
# one for its shops and one for the dark walls above them. The pavement is meant to have a grain
LIMITS = {
    'lou': (0.6, 15), 'razor': (0.8, 15), 'slick': (0.8, 15), 'tank': (0.5, 15), 'lord': (0.6, 15),
    'block': (1.6, 115), 'lot': (1.6, 80), 'ground': (6.5, 15), 'train': (1.0, 48),
    'skyline': (1.0, 48), 'clouds': (0.6, 15),
    'cab': (1.0, 15), 'sedan': (1.0, 15), 'van': (1.0, 15), 'can': (1.5, 15), 'booth': (1.5, 15),
    'hydrant': (1.0, 15), 'mailbox': (1.0, 15), 'sacks': (1.5, 15), 'barrel': (1.0, 15),
    'steam': (0.6, 15), 'neon': (2.5, 15), 'walker_a': (1.5, 15), 'walker_b': (1.5, 15), 'walker_c': (1.5, 15),
}

# Percent of an edge that may be white: some sneakers are. Not for pictures without a background
RIM = 2.0
FULL = ('block', 'lot', 'ground', 'train', 'skyline', 'clouds')

# Name: frame size, where the loop begins, how many pictures, and percent that may change
LOOPS = {
    'lou': (208, 176, 0, 8, 18), 'razor': (208, 176, 0, 8, 18), 'slick': (208, 176, 0, 8, 18),
    'tank': (224, 192, 0, 8, 18), 'lord': (384, 336, 0, 8, 18),
}


def load(name):
    a = np.array(Image.open(ASSETS / f'{name}.png').convert('RGBA')).astype(int)
    return a, np.where(a[..., 3] > 127, a[..., 0] << 16 | a[..., 1] << 8 | a[..., 2], -1)


def moved(p, y, x, fill):
    out = np.full_like(p, fill)
    h, w = p.shape
    out[max(y, 0):h + min(y, 0), max(x, 0):w + min(x, 0)] = \
        p[max(-y, 0):h + min(-y, 0), max(-x, 0):w + min(-x, 0)]
    return out


def specks(a, p):
    """Percent of the pixels that are specks and stand out"""
    solid = p >= 0
    light = a[..., 0] * 0.3 + a[..., 1] * 0.59 + a[..., 2] * 0.11
    alone = solid.copy()
    for y, x in AROUND:
        there = moved(p, y, x, -1)
        near = abs(moved(light, y, x, 0.0) - light) <= STANDS_OUT
        alone &= (there != p) & ~((there >= 0) & near)
    return 100 * alone.sum() / solid.sum()


def flicker(p, width, height, first, count):
    """Percent of a figure that changes from one picture of a loop to the next"""
    columns = p.shape[1] // width
    frames = [p[n // columns * height:(n // columns + 1) * height,
                n % columns * width:(n % columns + 1) * width] for n in range(first, first + count)]
    total = 0
    for a, b in zip(frames, frames[1:] + frames[:1]):
        best = 1.0
        for y in range(-3, 4):
            for x in range(-3, 4):
                there = moved(b, y, x, -1)
                both = (a >= 0) & (there >= 0)
                best = min(best, (a != there)[both].mean())
        total += best
    return 100 * total / count


def white_rim(a, p):
    """Percent of the pixels at the edge of a figure that are white or light gray"""
    solid = p >= 0
    edge = np.zeros(p.shape, bool)
    for y, x in ((0, 1), (1, 0), (0, -1), (-1, 0)):
        edge |= solid & (moved(p, y, x, -1) < 0)
    white = (a[..., :3].min(-1) > 195) & (np.ptp(a[..., :3], -1) < 45)
    return 100 * (edge & white).sum() / edge.sum()


def problems(verbose=False):
    bad = []
    for name, (most, colors) in LIMITS.items():
        a, p = load(name)
        found, number = specks(a, p), len(np.unique(p[p >= 0]))
        if verbose:
            print(f'{name:10} {found:5.2f}% specks (of {most}), {number:3} colors (of {colors})')
        if found > most:
            bad.append(f'{name}: {found:.2f}% of it are specks, more than {most}')
        if number > colors:
            bad.append(f'{name}: {number} colors, more than {colors}')
        if name not in FULL:
            found = white_rim(a, p)
            if verbose:
                print(f'{"":10} {found:5.2f}% of its edge is white (of {RIM})')
            if found > RIM:
                bad.append(f'{name}: {found:.1f}% of its edge is white, more than {RIM}')
        if name in LOOPS:
            *loop, most = LOOPS[name]
            found = flicker(p, *loop)
            if verbose:
                print(f'{"":10} {found:5.1f}% changes in its first loop (of {most})')
            if found > most:
                bad.append(f'{name}: {found:.1f}% of it changes while it stands, more than {most}')
    return bad


def main():
    bad = problems('-v' in sys.argv)
    print('\n'.join(bad) or 'The art keeps to its style guide')
    return bool(bad)


if __name__ == '__main__':
    sys.exit(main())
