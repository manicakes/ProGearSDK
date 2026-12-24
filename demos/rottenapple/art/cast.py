"""
cast.py - Puts the drawings of everybody into sheets, and writes down which frame of a move has
which pictures, where their hands and waists are, and how light falls on their colors
"""

import colorsys
from functools import lru_cache
from multiprocessing import Pool

import numpy as np
from PIL import Image

import drawings
from grips import GRIPS
from light import HEAD, SRC, facing, material
from pictures import MOVES
from pixels import ASSETS, PALETTES, Palette, image

FLOOR = 3                               # The lowest pixel of who stands, below the origin
WIDEST = 192                            # What the sprites of a trimmed frame can have
COLUMNS = 10

# Frame size, and the point in it that stands on the ground
SIZES = {'lou': ((208, 176), (104, 160)), 'razor': ((208, 176), (104, 160)),
         'slick': ((208, 176), (104, 160)), 'tank': ((224, 192), (112, 176)),
         'lord': ((384, 336), (192, 304))}

# Colors that have to be there, however small the things are: the black of the cane
FIXED = {'lord': [(66, 49, 82)]}


@lru_cache(None)
def canvas(name):
    return np.array(Image.open(drawings.DRAWN / f'{name}.png').convert('RGBA'))


@lru_cache(None)
def drawing(who, name, number, angle=0, dx=0, dy=0, air=False):
    """A drawing in the frame of its character, in all of its colors, and only the body of it"""
    size, origin = SIZES[who]
    file, x, y, w, h, to_x, to_y, *out = drawings.places()[f'{who}_{name}:{number}']
    a = canvas(file)[y:y + h, x:x + w]
    left, top, right, bottom = out or (0, 0, 0, 0)
    body = np.zeros_like(a)
    body[top:h - bottom, left:w - right] = a[top:h - bottom, left:w - right]
    # A quarter turn is around the middle of the body, so there is as much on both sides of it
    wide, high = max(left, right), max(top, bottom)
    room = ((high - top, high - bottom), (wide - left, wide - right), (0, 0))
    a, body = (np.rot90(np.pad(p, room), -angle // 90) for p in (a, body))
    to_x += left - wide + (w - left - right + 2 * wide - a.shape[1]) // 2 + dx
    to_y += top - high + (h - top - bottom + 2 * high - a.shape[0]) // 2 + dy
    a, body = (drawings.put(p, size, to_x, to_y) for p in (a, body))
    if not air:                         # On its feet, or whatever is the lowest
        down = origin[1] + FLOOR - np.nonzero(a[..., 3].any(1))[0][-1]
        a, body = (drawings.put(p, size, 0, down) for p in (a, body))
    return a, body


def frames(who):
    """All pictures in order: the move, its frame, the number in the run, the pixels, the body"""
    out = []
    for name, _, runs in MOVES[who]:
        for i, r in enumerate(runs):
            for k, (source, number, c) in enumerate(r):
                out.append((name, i, k, *drawing(who, source, number, c['angle'], c['x'], c['y'],
                                                 c['air'])))
    return out


def grip(who, name, i, k, a):
    """Where somebody holds, or is held: x to the front of the feet, y up"""
    _, (ox, oy) = SIZES[who]
    if who == 'lou':
        n = sum(len(r) for r in dict((m, r) for m, _, r in MOVES[who])[name][:i]) + k
        return GRIPS[name][n] if name in GRIPS else (0, 60)
    ys, xs = np.nonzero(a[..., 3])
    if name == 'swung':                 # By the feet: they are at the left, above, or below
        at = [xs < xs.min() + 14, xs < xs.min() + 14, ys < ys.min() + 14, ys > ys.max() - 14,
              xs < xs.min() + 14][i]
        ys, xs = ys[at], xs[at]
    if name == 'drop':                  # Around the belly, so that the head is between his knees
        return round(float(xs.mean())) - ox, oy - round(ys.min() + 0.62 * float(np.ptp(ys)))
    return round(float(xs.mean())) - ox, oy - round(float(ys.mean()))


# === Sheets and tables ===

CODE = ('lou', 'razor', 'slick', 'tank', 'lord')


# Others of the gang wear something else, and are somebody else: hues from and to, the new hue
# (or none), and factors for saturation and lightness
OTHERS = {
    'razor': [(300, 345, 128, 0.9, 0.95), (190, 225, 352, 0.95, 0.9), (0, 50, None, 1.0, 0.82)],
    'slick': [(335, 12, 222, 0.95, 1.05), (13, 45, None, 0.8, 1.45)],
    'tank': [(37, 58, 285, 0.62, 0.95), (345, 12, 95, 0.8, 0.9), (13, 36, None, 1.0, 0.72)],
}


def other(colors, rules):
    """The same person in other clothes"""
    out = []
    for r, g, b in colors:
        h, l, s = colorsys.rgb_to_hls(r / 255, g / 255, b / 255)
        for lo, hi, hue, more, light in rules:
            at = h * 360
            if s > 0.16 and ((lo <= at <= hi) if lo < hi else (at >= lo or at <= hi)):
                h = h if hue is None else hue / 360
                s, l = min(s * more, 1), min(l * light, 0.93)
                break
        out.append(tuple(round(v * 31) * 255 // 31 for v in colorsys.hls_to_rgb(h, l, s)))
    return out


def make_one(who):
    size, origin = SIZES[who]
    pictures = frames(who)
    fixed = FIXED.get(who, [])
    rgba = [a for *_, a, _ in pictures]
    colors = drawings.find_colors(rgba, 15 - len(fixed))
    colors = np.array(sorted([*map(tuple, colors), *fixed], key=lambda c: drawings.lab(c)[..., 0]))
    cells = [drawings.without_specks(drawings.to_colors(a, colors), colors, 30) for a in rgba]
    points, low = [], []
    for (name, i, k, _, body), px in zip(pictures, cells):
        points.append(grip(who, name, i, k, body))
        low.append(int(np.nonzero(body[..., 3].any(1))[0][-1]) - origin[1])
        wide = np.nonzero(px.any(0))[0]
        if wide[-1] - wide[0] >= WIDEST:
            print(f'    {who} {name}{i}.{k} is {wide[-1] - wide[0] + 1} pixels wide')
    rows = -(-len(cells) // COLUMNS)
    sheet = np.zeros((rows * size[1], COLUMNS * size[0]), np.uint8)
    for n, px in enumerate(cells):
        y, x = n // COLUMNS * size[1], n % COLUMNS * size[0]
        sheet[y:y + size[1], x:x + size[0]] = px
    p = Palette.of(who, colors)
    image(sheet, p).save(ASSETS / f'{who}.png', optimize=True)
    out = dict(palette=p, facing=facing(cells, colors, 6), points=points, low=low)
    if who in OTHERS:
        out['other'] = Palette.of(who + '2', other(colors, OTHERS[who]))
    print(f'    {who}: {len(cells)} pictures')
    return out


def rows(items, count):
    return ['    ' + ', '.join(items[i:i + count]) + ',' for i in range(0, len(items), count)]


def runs(who):
    """For each frame its first picture, their number, and how long each is shown"""
    out, first = [], 0
    for _, ticks, moves in MOVES[who]:
        for t, r in zip(ticks, moves):
            out.append(f'{{{first}, {len(r)}, {max(1, -(-t // len(r)))}}}')
            first += len(r)
    return out


def tables(results):
    """Numbers of the frames, their pictures, where to hold them, and how light falls on them"""
    h = [HEAD, '#ifndef CAST_DATA_H', '#define CAST_DATA_H', '', '#include <dynlight.h>', '']
    for who, prefix in (('lou', 'LOU'), ('razor', 'FOE')):
        n = 0
        h.append('enum {')
        for name, _, moves in MOVES[who]:
            h.append(f'    {prefix}_{name.upper()} = {n},')
            h.append(f'    {prefix}_{name.upper()}_COUNT = {len(moves)},')
            n += len(moves)
        h += [f'    {prefix}_FRAMES = {n},', '};', '']
    h += ['/* A frame of a move is a run of pictures, and the last one stays */',
          'typedef struct {', '    u16 picture;', '    u8 count;',
          '    u8 ticks; /* How long each of them is shown */', '} FrameRun;', '',
          '/* A point of a picture, from the feet: x to the front, y up. What holds or is held */',
          'typedef struct {', '    s16 x, y;', '    s16 low; /* The lowest pixel, below the feet */',
          '} FramePoint;', '']
    c = [HEAD, '#include "cast_data.h"', '', '#include <progear_assets.h>', '']
    for who in CODE:
        d = results[who]
        h += [f'extern const FrameRun {who}_runs[];', f'extern const FramePoint {who}_points[];',
              f'extern const NGDynLightMaterial {who}_material;']
        c += [f'const FrameRun {who}_runs[] = {{', *rows(runs(who), 7), '};', '']
        c += [f'const FramePoint {who}_points[] = {{',
              *rows([f'{{{x}, {y}, {low}}}' for (x, y), low in zip(d['points'], d['low'])], 6),
              '};', '']
        c.append(material(d['palette'], d['facing'], f'{who}_material'))
        if 'other' in d:
            h.append(f'extern const NGDynLightMaterial {who}2_material;')
            c.append(material(d['other'], d['facing'], f'{who}2_material'))
    h += ['', '#endif', '/* clang-format on */', '']
    c += ['/* clang-format on */', '']
    SRC.mkdir(exist_ok=True)
    (SRC / 'cast_data.h').write_text('\n'.join(h))
    (SRC / 'cast_data.c').write_text('\n'.join(c))


def make():
    with Pool() as pool:
        results = dict(zip(CODE, pool.map(make_one, CODE, chunksize=1)))
    for r in results.values():
        for p in (r['palette'], r.get('other')):
            if p:
                PALETTES[p.name] = p
    tables(results)


if __name__ == '__main__':
    make()
