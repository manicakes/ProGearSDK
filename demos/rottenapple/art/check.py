#!/usr/bin/env python3
"""
check.py - Looks for what gives generated pictures away (see STYLE.md)

    python3 art/check.py        # Everything in assets/, and says what is over its limit
    python3 art/check.py -v     # All numbers

`make check` runs it, too.

Specks are pixels whose color none of their eight neighbors has. The ones that count are those that
stand out from all of them. What flickers is, in a loop, the part of a figure whose color is not
where the movement around it says that it should be in the next picture. Slabs are its lines that
are in the next picture as they were, only moved: a drawing that was cut up instead of drawn again. A white rim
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
    'station': (1.6, 100), 'platform': (4.5, 64), 'subway': (1.0, 48), 'car': (1.6, 48),
    'car_floor': (1.0, 32), 'tunnel': (0.6, 15), 'passing': (0.6, 15), 'alongside': (0.6, 15),
    'steam': (0.6, 15), 'neon': (2.5, 15), 'walker_a': (1.5, 15), 'walker_b': (1.5, 15), 'walker_c': (1.5, 15),
}

# Who and what is in the subway
SUBWAY = '''sax drummer reader beggar office bags police girl walk_suit walk_coat walk_boy walk_nurse
    welder granddad column bench soda barricade basket phone tools lantern sign rats sleeper student
    nun punk clerk shopper kid skater holder_a holder_b holder_c veteran strap soda_can
    blue_can bottle'''
LIMITS |= {name: (1.0, 15) for name in SUBWAY.split()}

# Percent of an edge that may be white: some sneakers, buckets and shirts are. Not
# for pictures without a background
RIM = 2.0
RIMS = {'drummer': 5.0, 'walk_boy': 4.0, 'clerk': 3.5}
FULL = ('block', 'lot', 'ground', 'train', 'skyline', 'clouds', 'station', 'platform', 'subway', 'car',
        'car_floor', 'tunnel', 'passing', 'alongside')

# Name: frame size, where the loop begins, how many pictures, and percent that may flicker
LOOPS = {
    'lou': (208, 176, 0, 8, 4), 'razor': (208, 176, 0, 8, 4), 'slick': (208, 176, 0, 8, 4),
    'tank': (224, 192, 0, 8, 4), 'lord': (384, 336, 0, 8, 4),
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


REACH = 4                               # How far something may move in one step
SLABS = 30                              # Percent. Cut up drawings have 50, drawn loops up to 18


def around(a, size=7):
    """The sum of a square around each pixel"""
    r = size // 2
    s = np.pad(a, ((r + 1, r), (r + 1, r))).cumsum(0, np.int32).cumsum(1, np.int32)
    return s[size:, size:] - s[:-size, size:] - s[size:, :-size] + s[:-size, :-size]


def loop_of(a, width, height, first, count):
    """The pictures of a loop, without what is empty in all of them"""
    columns = a.shape[1] // width
    a = (a[..., :3] * (a[..., 3:] > 127)).astype(np.int16)
    frames = [a[n // columns * height:(n // columns + 1) * height,
                n % columns * width:(n % columns + 1) * width] for n in range(first, first + count)]
    ys, xs = np.nonzero(np.any(frames, (0, 3)))
    edge = REACH + 1
    return [np.pad(f[ys.min():ys.max() + 1, xs.min():xs.max() + 1],
                   ((edge, edge), (edge, edge), (0, 0))) for f in frames]


def slabs(frames):
    """Percent of the lines that only move. When the parts of a body do that one after the other,
    it looks like a picture on a screen that is too slow"""
    total = 0
    for now, then in zip(frames, frames[1:] + frames[:1]):
        solid = now.any(-1)
        number = solid.sum(1)
        wide = number >= 16
        moved_there = np.zeros(len(now), bool)
        for y in range(-REACH, REACH + 1):
            for x in range(-REACH, REACH + 1):
                same = (np.roll(then, (-y, -x), (0, 1)) == now).all(-1) & solid
                fits = same.sum(1) > 0.95 * number
                if x == y == 0:
                    still = fits
                else:
                    moved_there |= fits
        total += (moved_there & ~still & wide).sum() / wide.sum()
    return 100 * total / len(frames)


def flicker(frames):
    """Percent of a figure that does not go where its surroundings go from one picture of a loop to
    the next: a fold that is gone, a wristband that has another color"""
    edge = REACH + 1
    total = 0
    steps = range(-edge, edge + 1)
    for now, then in zip(frames, frames[1:] + frames[:1]):
        best = np.full(now.shape[:2], 1 << 30, np.int32)
        goes = np.zeros((2, *best.shape), int)
        same = np.zeros((len(steps), len(steps), *best.shape), bool)
        for y in steps:
            for x in steps:
                other = abs(np.roll(then, (-y, -x), (0, 1)) - now).sum(-1)
                same[y + edge, x + edge] = other < 60
                if max(abs(y), abs(x)) <= REACH:
                    fits = around(other) + 40 * (abs(x) + abs(y))
                    better = fits < best
                    best[better] = fits[better]
                    goes[:, better] = [[y + edge], [x + edge]]
        v, u = np.nonzero(now.any(-1))
        y, x = goes[:, v, u]
        # Next to it is near enough: whole pixels are all there is
        there = np.any([same[y + dy, x + dx, v, u]
                        for dy, dx in ((0, 0), (1, 0), (-1, 0), (0, 1), (0, -1))], 0)
        total += 1 - there.mean()
    return 100 * total / len(frames)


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
            found, most = white_rim(a, p), RIMS.get(name, RIM)
            if verbose:
                print(f'{"":10} {found:5.2f}% of its edge is white (of {most})')
            if found > most:
                bad.append(f'{name}: {found:.1f}% of its edge is white, more than {most}')
        if name in LOOPS:
            *loop, most = LOOPS[name]
            frames = loop_of(a, *loop)
            found = flicker(frames)
            cut = slabs(frames)
            if verbose:
                print(f'{"":10} {found:5.1f}% flickers in its first loop (of {most})')
                print(f'{"":10} {cut:5.1f}% of its lines only move there (of {SLABS})')
            if cut > SLABS:
                bad.append(f'{name}: {cut:.0f}% of its lines only move while it stands')
            if found > most:
                bad.append(f'{name}: {found:.1f}% of it flickers while it stands, more than {most}')
    return bad


def main():
    bad = problems('-v' in sys.argv)
    print('\n'.join(bad) or 'The art keeps to its style guide')
    return bool(bad)


if __name__ == '__main__':
    sys.exit(main())
