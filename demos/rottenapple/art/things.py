"""
things.py - What drives, walks, flies and stands in the street

Most of it is lit by the game, so the colors are those of the day. What shines by itself has the
last colors of a palette, which the light leaves alone.
"""

import numpy as np

from drawings import find_colors, parts, put, to_colors, whole, without_specks
from light import HEAD, SRC, facing, material
from pixels import Palette, save, sheet

LIT = []                                # Name of the palette, material, and how many colors shine


def shining(a, least=(235, 210, 0), most=(256, 256, 236)):
    c = a[..., :3].astype(int)
    return (a[..., 3] > 0) & (c >= least).all(-1) & (c < most).all(-1)


def standing(a, size):
    """Cut out, in the middle of a frame, with its lowest pixel in the last line but two"""
    ys, xs = np.nonzero(a[..., 3])
    a = a[ys.min():ys.max() + 1, xs.min():xs.max() + 1]
    if a.shape[1] > size[0] or a.shape[0] > size[1]:
        raise ValueError(f'{a.shape[1]}x{a.shape[0]} does not fit into {size}')
    return put(a, size, (size[0] - a.shape[1]) // 2, size[1] - 2 - a.shape[0])


def dimmed(a, factors):
    out = a.copy()
    out[..., :3] = np.clip(a[..., :3] * np.array(factors), 0, 255)
    return out


def flat(name, frames, columns=0, palette=None):
    """Frames with a palette of their own, or one that is there already"""
    colors = np.array(palette.colors[1:]) if palette else find_colors(frames, 15)
    palette = palette or Palette.of(name, colors)
    save(name, sheet([without_specks(to_colors(a, colors), colors, 40) for a in frames], columns),
         palette)
    return palette


def lit(name, frames, glow=None, count=2):
    """Frames for the light of the game. `glow` says which pixels shine by themselves"""
    masks = [glow(a) if glow else np.zeros(a.shape[:2], bool) for a in frames]
    dark, bright = [], []
    for a, m in zip(frames, masks):
        d, b = a.copy(), a.copy()
        d[m], b[~m] = 0, 0
        dark.append(d)
        bright.append(b)
    count = count if glow else 0
    colors = np.array(find_colors(dark, 15 - count))
    shine = np.array(find_colors(bright, count)) if count else colors[:0]
    cells = []
    for d, b, m in zip(dark, bright, masks):
        px = without_specks(to_colors(d, colors), colors, 40)
        if count:
            px[m] = to_colors(b, shine)[m] + len(colors)
        cells.append(px)
    p = Palette.of(name, [*colors, *shine])
    save(name, sheet(cells), p)
    LIT.append((name, material(p, facing(cells, [*colors, *shine]), f'{name}_material'), count))


# === Vehicles. They drive to the right, and their wheels turn ===

HUBS = {'cab': ((37, 54), (123, 54)), 'sedan': ((36, 54), (123, 54)),
        'van': ((36, 85), (127, 85))}


def vehicles():
    for name, hubs in HUBS.items():
        a = whole(name)[0]
        lamps = shining(a)              # They are close to the lights of the shops
        a[~lamps] = dimmed(a, (.76, .76, .80) if name == 'van' else (.86, .86, .90))[~lamps]
        if name == 'van':
            a[70:76, 149:154, :3] = (255, 236, 150)
        frames = []
        for step in range(4):
            f = a.copy()
            for x, y in hubs:           # Quarter turns, so that no pixel changes its shape
                f[y - 8:y + 8, x - 8:x + 8] = np.rot90(a[y - 8:y + 8, x - 8:x + 8], -step)
            frames.append(f)
        # Headlights and the sign on the roof
        front = lambda f: shining(f) & ((np.arange(160) > 142) | (np.arange(len(f))[:, None] < 13))
        lit(name, frames, front if name != 'van' else
            lambda f: shining(f, (250, 230, 140), (256, 240, 160)), 1)


# === Furniture of the street ===

def with_street_sign(a):
    """The drawing had one with half a name on it. This one is plain: the camera steps back in a
    fight, the hardware leaves out columns then, and nobody can read small letters. The post was in
    two pieces as well, which did not stand on each other"""
    black, steel, white = (4, 8, 8, 255), (126, 134, 132, 255), (232, 238, 228, 255)
    green, light, dark = (18, 124, 74, 255), (40, 158, 98, 255), (10, 92, 58, 255)
    out = a.copy()
    out[:44] = 0
    out[:44, :-3] = a[:44, 3:]
    for y in range(44, 93):             # Nothing but post, from a piece where it is clean
        out[y] = 0
        out[y, 16:24] = a[64 + (y - 44) % 16, 16:24]
    out[44:48, 15:25] = black           # Where it gets thicker
    out[45:47, 16:24] = a[70, 16:24]
    for y in (52, 58):                  # Two straps around the post hold the plate
        out[y - 1:y + 2, 15:26] = black
        out[y, 16:26] = steel
    out[50:61, 25:48] = black
    out[51:60, 26:47] = white
    out[52:59, 27:46] = green
    out[52, 27:46], out[58, 27:46] = light, dark
    return out


def in_sodium_light(px):
    """The street lamps of the 80s were not white, but amber"""
    dark, amber, bright = (168, 78, 20), (255, 160, 44), (255, 214, 104)
    grey = px[:, :3].mean(1)
    px = px.copy()
    for k in range(3):
        px[:, k] = np.interp(grey, (130, 208, 236), (dark[k], amber[k], bright[k]))
    return px


def furniture():
    for name, size in (('hydrant', (48, 64)), ('mailbox', (48, 80)), ('booth', (80, 160)),
                       ('sacks', (80, 64))):
        lit(name, [standing(whole(name)[0], size)])
    lit('can', [dimmed(standing(a, (64, 80)), (.8, .8, .84)) for a in whole('cans')])
    lit('barrel', [standing(whole('barrel')[0], (48, 80))],
        lambda a: shining(a, (225, 105, 0), (256, 256, 96)), 3)
    # The lamp is wide at the top only. A piece is cut out of the post: one should see its light
    a = whole('lamp')[0]
    a = np.concatenate([a[:104], a[172:]])
    a = put(a, (96, 160), 0, 158 - np.nonzero(a[..., 3].any(1))[0][-1] - 1)
    a = with_street_sign(a)
    night, bulb = dimmed(a, (.72, .70, .92)), shining(a)
    night[bulb] = in_sodium_light(a[bulb])
    a = night
    colors = find_colors([a], 15)
    p = Palette.of('lamp', colors)
    px = to_colors(a, colors)
    save('lamp', px[:48], p)
    save('post', px[48:, :48], p)


# === People on the other side of the street, where it is dark ===

def walkers():
    for name in ('walker_a', 'walker_b', 'walker_c'):
        flat(name, [put(dimmed(a, (.66, .58, .84)), (48, 64), 0, 8) for a in whole(name)])


# === Birds, rats and paper ===

def small(a, x, w):
    return standing(a[:, x:x + w], (32, 32))


def flying(a):
    """Without the feathers above it: only the largest piece"""
    out = a.copy()
    out[~parts(a[..., 3] > 0)[0]] = 0
    ys, xs = np.nonzero(out[..., 3])
    return put(out, (32, 32), 16 - round(xs.mean()), 16 - round(ys.mean()))


def animals():
    a = whole('birds')[0]
    sits = [small(a, x, w) for x, w in ((3, 28), (39, 32), (80, 29))]
    night = (.72, .68, .92)
    flat('birds', [dimmed(f, night) for f in [*sits, *(flying(f) for f in whole('pigeon'))]])
    a = whole('litter')[0]
    boxes = ((0, 26), (30, 31), (65, 32), (101, 26), (128, 21), (154, 18), (178, 25), (208, 25),
             (237, 19))
    p = flat('litter', [dimmed(small(a, x, w), night) for x, w in boxes])
    # Paper where there is no night, but old lamps
    light = [min(230, int(sum(c) * 0.45)) for c in p.colors[1:]]
    Palette.of('paper', [(v, v * 0.97, v * 0.84) for v in light])


def write_looks(name):
    """The same for things that decor.c puts into a scene"""
    c = [HEAD, f'#include "{name}_data.h"', '', '#include <progear_assets.h>', '']
    h = [HEAD, f'#ifndef {name.upper()}_DATA_H', f'#define {name.upper()}_DATA_H', '',
         '#include "decor.h"', '']
    for thing, text, count in LIT:
        h.append(f'extern const Look look_{thing};')
        c += ['static ' + text,
              f'const Look look_{thing} = {{&NGVisualAsset_{thing}, &{thing}_material, {count}}};',
              '']
    LIT.clear()
    (SRC / f'{name}_data.h').write_text('\n'.join(h + ['', '#endif', '/* clang-format on */', '']))
    (SRC / f'{name}_data.c').write_text('\n'.join(c + ['/* clang-format on */', '']))


def write_lit(name):
    """What the light of the game has to know about everything since the last call"""
    guard = f'{name.upper()}_DATA_H'
    h = [HEAD, f'#ifndef {guard}', f'#define {guard}', '', '#include <dynlight.h>', '',
         '/* The last colors of some palettes shine by themselves */']
    c = [HEAD, f'#include "{name}_data.h"', '', '#include <progear_assets.h>', '']
    for thing, text, count in LIT:
        h += [f'#define {thing.upper()}_SHINES {count}',
              f'extern const NGDynLightMaterial {thing}_material;']
        c.append(text)
    LIT.clear()
    (SRC / f'{name}_data.h').write_text('\n'.join(h + ['', '#endif', '/* clang-format on */', '']))
    (SRC / f'{name}_data.c').write_text('\n'.join(c + ['/* clang-format on */', '']))


def make():
    vehicles()
    furniture()
    walkers()
    animals()
    write_lit('things')


if __name__ == '__main__':
    make()
