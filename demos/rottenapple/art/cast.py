"""
cast.py - Puts the drawings of everybody into sheets, and writes down which frame of a move has
which pictures, where their hands and waists are, and how light falls on their colors
"""

import colorsys
from functools import lru_cache
from multiprocessing import Pool

import numpy as np

import drawings
import sign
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

# The hues of what everybody wears, and is lighter in some drawings than in others: from, to
CLOTH = {'razor': (190, 225), 'slick': (345, 12), 'tank': (38, 52), 'lord': (270, 300)}

# Colors that have to be there, however small the things are
FIXED = {'lord': [(200, 24, 32), (156, 156, 168)]}

# Red dots in the purple fur, and red hands
FUR, SKIN = (0.55, 0.35, 0.62), (1.0, 0.62, 0.48)
REPAIRS = {'lord_dazed': FUR, 'lord_bounce': SKIN, 'lord_stand': SKIN, 'lord_rise': SKIN}

# Where the head of the boss hangs together with his vest
HEADS = {('lord_rise', 0): (50, 88, 92, 119), ('lord_swung1', 0): (144, 124, 178, 160),
         ('lord_swung2', 0): (90, 80, 121, 106), ('lord_swung3', 0): (74, 28, 92, 44),
         ('lord_smash', 0): (116, 64, 150, 99), ('lord_raise', 3): (102, 54, 142, 90),
         ('lord_raise', 4): (103, 55, 143, 91),
         ('lord_raise', 5): (112, 62, 151, 98)}

STANDS = ('walk', 'raise', 'smash', 'sweep', 'wind', 'stomp', 'hurt', 'dazed', 'laugh')


def middle(a):
    ys, xs = np.nonzero(a[..., 3])
    return (xs.min() + xs.max() + 1) / 2, (ys.min() + ys.max() + 1) / 2


def cloth(who, name):
    """How light the cloth is in a file: the upper quarter of its pixels"""
    lo, hi = CLOTH[who]
    px = np.concatenate([p[p[..., 3] > 0][:, :3] for p in drawings.pictures(f'{who}_{name}')])
    hue, value, strong = drawings.hue(px)
    ours = strong & ((hue >= lo) & (hue <= hi) if lo < hi else (hue >= lo) | (hue <= hi))
    return np.percentile(value[ours], 75) if ours.sum() > 100 else None


@lru_cache(None)
def gain(who, name):
    """Some drawings are darker than the first one, and are made as light as that"""
    if who not in CLOTH:
        return 1.0
    a, b = cloth(who, 'idle'), cloth(who, name)
    return float(np.clip(a / b, 0.85, 1.45)) if a and b else 1.0


@lru_cache(None)
def drawing(who, name, number, angle, dx, dy, factor, wide, air):
    """A drawing in the frame of its character, in all of its colors"""
    size, origin = SIZES[who]
    x, y, _, _ = drawings.places()[f'{who}_{name}']
    a = drawings.pictures(f'{who}_{name}')[number]
    if f'{who}_{name}' in REPAIRS:
        a = drawings.repaired(a, REPAIRS[f'{who}_{name}'])
    if who == 'lord':
        a = drawings.new_suit(a, HEADS.get((f'{who}_{name}', number)), name in STANDS)
    a = drawings.lighter(a, gain(who, name))
    if angle == 180:                    # On its canvas: it may be too tall for the frame
        a, angle = a[::-1, ::-1], 0
    a = drawings.put(a, size, x + dx, y + dy)
    if who == 'lou':
        a = drawings.smooth_cloth(a)
    if factor != 1 or wide != 1:
        a = drawings.grown(a, factor, origin, wide)
    if angle:
        a = drawings.turned(a, angle, middle(a))
    if not air:                         # On its feet, or whatever is the lowest
        low = np.nonzero(a[..., 3].any(1))[0][-1]
        a = drawings.put(a, size, 0, origin[1] + FLOOR - low)
    return a


def frames(who):
    """All pictures in order: the move, its frame, the number in the run, and the pixels"""
    out = []
    for name, _, runs in MOVES[who]:
        for i, r in enumerate(runs):
            for k, (source, number, c) in enumerate(r):
                out.append((name, i, k, drawing(who, source, number, c['angle'], c['x'], c['y'],
                                                c['size'], c['wide'], c['air'])))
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
    rgba = [a for _, _, _, a in pictures]
    if who == 'lord':                   # The signs are painted anew, so that one can read them
        found = [sign.find(a) for a in rgba]
        plain = [a if s is None else sign.without(a, s) for a, s in zip(rgba, found)]
    else:
        found, plain = [None] * len(rgba), rgba
    colors = drawings.find_colors(plain, 15 - len(fixed))
    colors = np.array(sorted([*map(tuple, colors), *fixed], key=lambda c: drawings.lab(c)[..., 0]))
    red = colors.tolist().index(list(fixed[0])) if fixed else None
    cells = [drawings.to_colors(a, colors, () if s or red is None else (red,))
             for a, s in zip(rgba, found)]
    left = []                           # What has a sign, for looking to the left
    if who == 'lord':
        paint = sign.Paint(colors, red)
        for n, s in enumerate(found):
            if s:
                left.append(n)
                cells.append(paint(cells[n], s, True))
                cells[n] = paint(cells[n], s, False)
    points, low = [], []
    for (name, i, k, a), px in zip(pictures, cells):
        points.append(grip(who, name, i, k, a))
        low.append(int(np.nonzero(px.any(1))[0][-1]) - origin[1])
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
    out = dict(palette=p, facing=facing(cells, colors, 6), points=points, low=low, left=left)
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
          '} FramePoint;', '',
          '/* The sign of the boss has text on it. This is what its picture is when he looks to the',
          ' * left, or 0 */', 'extern const u16 lord_left[];', '']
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
    count, left = len(results['lord']['points']), results['lord']['left']
    c += ['const u16 lord_left[] = {',
          *rows([str(count + left.index(n)) if n in left else '0' for n in range(count)], 16),
          '};', '']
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
