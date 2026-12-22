"""
cast.py - Draws everybody into sheets, and writes down where their hands and waists are
"""

import sys
from pathlib import Path

import numpy as np

import moves_foes
import moves_lou
import people
from figure import Joints
from pixels import ASSETS, Palette, image
from render import render, sum_normals, to_pixels, turn

PITCH = 7                               # Seen from a little above
SRC = Path(__file__).resolve().parent.parent / 'src'

# Frame size, and the point in it that stands on the ground
SIZES = {'lou': ((208, 176), (104, 160)), 'razor': ((208, 176), (104, 160)),
         'slick': ((208, 176), (104, 160)), 'tank': ((224, 192), (112, 176)),
         'lord': ((384, 336), (192, 304))}

# These lie on the ground, or touch it with whatever is lowest
GROUNDED = {'roll': range(1, 5), 'elbow': [2], 'flat': range(9), 'rise': range(9), 'suplex': [4],
            'driver': [2, 11], 'special': []}


def moves(who):
    return moves_lou.MOVES if who == 'lou' else moves_foes.moves(who)


def window(model, size, origin, zoom):
    """The part of the frame that has something in it"""
    b = np.array(model.bounds, float)
    view = turn('x', -PITCH)[:3, :3]
    p, r = b[:, :3] @ view * zoom, b[:, 3] * zoom + 2
    x0, x1 = origin[0] + (p[:, 0] - r).min(), origin[0] + (p[:, 0] + r).max()
    y0, y1 = origin[1] - (p[:, 1] + r).max(), origin[1] - (p[:, 1] - r).min()
    return (max(int(x0), 0), max(int(y0), 0), min(int(x1) + 1, size[0]),
            min(int(y1) + 1, size[1]))


def draw(who, name, i, p):
    """The pixels of a frame, its grip and its share of the light"""
    body, look, dress = people.CAST[who]
    who = who.split('_')[0]
    size, origin = SIZES[who]
    j = Joints(body, p)
    model = dress(j)
    x0, y0, x1, y1 = window(model, size, origin, body.size)
    pic = render(model, (x1 - x0, y1 - y0), (origin[0] - x0, origin[1] - y0), pitch=PITCH,
                 zoom=body.size, samples=4)
    part = to_pixels(pic, look.tones)
    light = sum_normals(pic, part)
    px = np.zeros((size[1], size[0]), np.int32)
    px[y0:y1, x0:x1] = part
    rows = np.nonzero(px.any(1))[0]
    down = 0
    if i in GROUNDED.get(name, ()):
        down = origin[1] + 1 - rows[-1]
        px = np.roll(px, down, 0)
    if px[0].any() or px[-1].any() or px[:, 0].any() or px[:, -1].any():
        print(f'{who} {name}{i} does not fit', px[0].any(), px[-1].any(), px[:, 0].any(),
              px[:, -1].any())
    wide = np.nonzero(px.any(0))[0]
    if wide[-1] - wide[0] >= 192:       # The most that the sprites of a trimmed frame can have
        print(f'{who} {name}{i} is {wide[-1] - wide[0] + 1} pixels wide')
    if who == 'lou' and name in moves_lou.GRIPS:
        g = moves_lou.GRIPS[name][i]
        at = (g[0], g[1], g[2] if len(g) > 2 else 0)
    elif who == 'lou' and name == 'swing':
        at = (j.arm['r'][2] + j.arm['l'][2]) / 2
    elif name == 'swung':
        at = j.point((0, 2, 0))
    else:                               # The waist, between hips and chest
        at = j.point(j.hips[:3, 3] * 0.45 + j.chest[:3, 3] * 0.55)
    x, y, _ = pic.project(at)
    return px, (round(x + x0 - origin[0]), round(origin[1] - y - y0 - down)), light


def job(args):
    who, name, i, p = args
    return draw(who, name, i, p)


def frames(who):
    """The boss has all frames with his sign twice: the text would be mirrored to one side"""
    out = [(who, name, i, p) for name, _, _, poses in moves(who) for i, p in enumerate(poses)]
    if who == 'lord':
        out += [('lord_left', name, i, p) for _, name, i, p in out if p['tool'] is not None]
    return out


CODE = {'lou': 'LOU', 'razor': 'RAZOR', 'slick': 'SLICK', 'tank': 'TANK', 'lord': 'LORD'}
LEFT = 57                               # Frames before the ones for looking to the left


def make_one(who):
    jobs = frames(who)
    done = [job(a) for a in jobs]
    size, origin = SIZES[who]
    columns = 10
    rows = -(-len(done) // columns)
    sheet = np.zeros((rows * size[1], columns * size[0]), np.int32)
    light = np.zeros((16, 3))
    low = []
    for n, (px, _, l) in enumerate(done):
        y, x = n // columns * size[1], n % columns * size[0]
        sheet[y:y + size[1], x:x + size[0]] = px
        light += l
        low.append(int(np.nonzero(px.any(1))[0][-1]) - origin[1])
    image(sheet, people.CAST[who][1].palette).save(ASSETS / f'{who}.png', optimize=True)
    np.savez(ASSETS.parent / 'build' / f'{who}.npz', grips=np.array([g for _, g, _ in done]),
             light=light, low=np.array(low))
    print(who, len(done), 'frames')


HEAD = '''/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* Written by art/cast.py */

/* clang-format off */
'''


# Others of the gang wear something else, and are somebody else
OTHERS = {
    'razor': Palette('razor2', line='140c1c', skin='301c1c 644030 a47048 d8a878',
                     hair='1c5834 30b058 98f088', denim='3c1c2c 743448 b06070',
                     black='242030 44404c 706c7c', white='e8e4e0'),
    'slick': Palette('slick2', line='140c1c', skin='583034 9c5c4c d49470 f8cca4',
                     suit='182c5c 2850a0 508ce0', white='807c94 c8c4d0 fcf8f0', hair='602c18 a05828',
                     gold='a87018 f8c848'),
    'tank': Palette('tank2', line='140c1c', skin='2c1c1c 603c30 986444 c89464',
                    shirt='342044 684084 a470c0', pants='30303c 505468 7c84a0', beard='1c1418 403038',
                    white='e8e0d0'),
}


def material(palette, light, name, specular=8):
    """For NGDynLight: the colors as they are, and where they face"""
    lines = [f'const NGDynLightMaterial {name} = {{', f'    .palette = NGPAL_{palette.name.upper()},',
             '    .bucket_count = 15,', f'    .specular = {specular},', '    .buckets = {']
    for i in range(1, 16):
        color = palette.colors[i] if i < len(palette.colors) else (0, 0, 0)
        n = light[i]
        n = n / max(np.linalg.norm(n), 1e-6) if np.linalg.norm(n) > 1 else np.zeros(3)
        r, g, b = (v >> 3 for v in color)
        x, y, z = (int(round(v * 126)) for v in (n[0], -n[1], n[2]))
        lines.append(f'        {{{r}, {g}, {b}, {x}, {y}, {z}}},')
    return '\n'.join(lines + ['    },', '};', ''])


def tables():
    """Numbers of the frames, where to hold them, and how light falls on them"""
    h = [HEAD, '#ifndef CAST_DATA_H', '#define CAST_DATA_H', '', '#include <dynlight.h>', '']
    for who, prefix in (('lou', 'LOU'), ('razor', 'FOE')):
        n = 0
        h.append('enum {')
        for name, _, _, poses in moves(who):
            h.append(f'    {prefix}_{name.upper()} = {n},')
            h.append(f'    {prefix}_{name.upper()}_COUNT = {len(poses)},')
            n += len(poses)
        h += [f'    {prefix}_FRAMES = {n},', '};', '']
    h += ['/* A point of a frame, from the feet: x to the front, y up. What holds or is held */',
          'typedef struct {', '    s16 x, y;', '    s16 low; /* The lowest pixel, below the feet */',
          '} FramePoint;', '']
    c = [HEAD, '#include "cast_data.h"', '', '#include <progear_assets.h>', '']
    for who, name in CODE.items():
        d = np.load(ASSETS.parent / 'build' / f'{who}.npz')
        h.append(f'extern const FramePoint {who}_points[];')
        h.append(f'extern const NGDynLightMaterial {who}_material;')
        c.append(f'const FramePoint {who}_points[] = {{')
        points = [f'{{{x}, {y}, {low}}}' for (x, y), low in zip(d['grips'], d['low'])]
        for i in range(0, len(points), 6):
            c.append('    ' + ', '.join(points[i:i + 6]) + ',')
        c += ['};', '']
        c.append(material(people.CAST[who][1].palette, d['light'], f'{who}_material'))
        if who in OTHERS:
            h.append(f'extern const NGDynLightMaterial {who}2_material;')
            c.append(material(OTHERS[who], d['light'], f'{who}2_material'))
    # The pavement: it faces up and to the viewer. Darker things face away
    from city import GROUND
    light = np.zeros((16, 3))
    light[1:] = (0, 90, 80)
    h.append('extern const NGDynLightMaterial ground_material;')
    c.append(material(GROUND, light, 'ground_material', 4))
    h += ['', '#endif', '/* clang-format on */', '']
    c += ['/* clang-format on */', '']
    SRC.mkdir(exist_ok=True)
    (SRC / 'cast_data.h').write_text('\n'.join(h))
    (SRC / 'cast_data.c').write_text('\n'.join(c))


def make(names=tuple(CODE)):
    (ASSETS.parent / 'build').mkdir(exist_ok=True)
    for who in names:
        make_one(who)
    tables()


if __name__ == '__main__':
    make(sys.argv[1:] or tuple(CODE))
