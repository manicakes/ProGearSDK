"""boss.py - The Leviathan: head, body segments and tail of a mechanical sea serpent"""

from pathlib import Path

import numpy as np

from pixels import Palette, save, sheet
from render import Model, Ramp, chain, mean_normals, move, render, to_pixels, turn

PALETTE = Palette('boss',
                  line='080c20',
                  shell='0c2840 105060 188078 40b890 a0f0c0',
                  gold='583018 a86020 e8a838 ffe890',
                  dark='181830 303858 586890',
                  glow='e02040 ff9040')
P = PALETTE
SHELL, GOLD, DARK, GLOW, TOOTH = range(5)
RAMPS = [Ramp(P.shell, gain=0.92, shine=0.4, gloss=20, rim=0.3),
         Ramp(P.gold, gain=0.95, shine=0.45, gloss=16),
         Ramp(P.line + P.dark, gain=1.15, shine=0.4, gloss=10, rim=0.3),
         Ramp(P.glow + P.gold[3:], glow=0.3),
         Ramp(P.dark[2:] + P.shell[4:], gain=1.4)]
LIGHT = (0.35, 0.8, 0.5)


def head(jaw=0.0, pitch=0.0):
    """Looks to the left. `jaw` goes from closed to open"""
    m = Model()
    m.base = chain(turn('z', pitch), move(0, 0, 0))
    # Neck and skull
    m.cylinder(DARK, 14, 26, move(24, -2, 0), round_=3, group=1)
    m.torus(GOLD, 14.5, 2.6, move(33, -2, 0), group=2)
    m.torus(GOLD, 14.0, 2.0, move(24, -2, 0), group=2)
    m.sphere(SHELL, (24, 17, 18), move(6, 4, 0), group=3)
    m.limb(SHELL, (0, 4, 0), (-36, -1, 0), 15, 8.5, group=3, blend=8)
    # Brow, cheeks and snout ridges
    for s in (-1, 1):
        m.limb(SHELL, (10, 15, s * 11), (-16, 10, s * 11.5), 5.5, 3.6, group=4 + s)
        m.sphere(DARK, (6.5, 4.6, 3.5), move(-9, 5.4, s * 13.2), group=6 + s)
        m.sphere(GLOW, (4.2, 2.6, 3), chain(move(-10, 5.2, s * 15), turn('z', 14)), group=9 + s)
        m.limb(GOLD, (-34, 3, s * 5), (-14, 1.5, s * 12.5), 1.6, 1.8, group=12 + s)
        # Horns sweep back
        m.limb(GOLD, (12, 16, s * 9), (30, 27, s * 14), 4.6, 3.2, group=15 + s)
        m.limb(GOLD, (30, 27, s * 14), (50, 29, s * 17), 3.2, 0.7, group=15 + s, blend=2)
        # Gills
        for i in range(3):
            m.limb(DARK, (13 + i * 5, 6, s * 17.6), (16 + i * 5, -8, s * 16.6), 1.3, 1.3,
                   group=20 + i)
        m.sphere(DARK, (1.6, 1.4, 1.2), move(-41, 1.5, s * 4.6), group=30)
    # Crest
    for i, (x, h) in enumerate(((-12, 7), (-2, 12), (9, 17), (21, 15))):
        m.wedge(GOLD if i % 2 else SHELL, (9, h * 1.6, 3), 0.15,
                chain(move(x, 15, 0), turn('z', -38)), group=40 + i, round_=0.6)
    # Mouth: upper teeth, lower jaw on its hinge
    m.box(DARK, (40, 4, 15), move(-18, -6.5, 0), round_=2, group=50)
    for i in range(6):
        for s in (-1, 1):
            m.limb(TOOTH, (-39 + i * 5.6, -6, s * (4.8 + i * 1.1)),
                   (-40 + i * 5.6, -11 - (i == 1) * 3, s * (4.6 + i * 1.1)), 1.7, 0.4, group=60)
    hinge = chain(move(4, -8, 0), turn('z', 4 + 30 * jaw))
    m.limb(SHELL, (2, -3, 0), (-37, -4, 0), 9.5, 5.2, at=hinge, group=70)
    m.box(DARK, (36, 3, 12), chain(hinge, move(-17, 2.2, 0)), round_=1.4, group=71)
    m.limb(GOLD, (-38, -6.5, 0), (-6, -11.5, 0), 1.8, 2.6, at=hinge, group=72)
    for i in range(5):
        for s in (-1, 1):
            m.limb(TOOTH, (-35 + i * 6, 1.5, s * (3.6 + i * 1.1)),
                   (-35.5 + i * 6, 6.4 + (i == 0) * 2, s * (3.6 + i * 1.1)), 1.6, 0.4, at=hinge,
                   group=73)
    if jaw > 0.3:
        m.sphere(GLOW, (9 * jaw, 5.5 * jaw, 6), move(-7, -9.5, 0), group=74)
    m.sphere(DARK, (7, 7, 3), move(4, -8, 16), group=75)
    m.sphere(GOLD, (3.4, 3.4, 3), move(4, -8, 18), group=76)
    return m


def segment(angle):
    """A piece of the body. At 0 degrees it runs from left to right"""
    m = Model()
    m.base = turn('z', angle)
    m.cylinder(DARK, 11, 34, round_=3, group=1)
    m.limb(SHELL, (-9, 0, 0), (6, 0, 0), 17, 13, group=2)
    m.torus(GOLD, 14.5, 2.2, move(9, 0, 0), group=3)
    m.sphere(GLOW, (4, 4, 3), move(-4, -1, 16), group=4)
    m.torus(GOLD, 4.8, 1.4, chain(move(-4, -1, 15.6), turn('y', 90)), group=5)
    m.wedge(SHELL, (13, 15, 3), 0.2, chain(move(3, 17, 0), turn('z', -24)), round_=0.6, group=6)
    m.wedge(GOLD, (7, 7, 3), 0.3, chain(move(-7, -17, 0), turn('z', 180)), round_=0.6, group=7)
    return m


def tail(angle):
    m = Model()
    m.base = turn('z', angle)
    m.limb(DARK, (-18, 0, 0), (2, 0, 0), 10, 6, group=1)
    m.limb(SHELL, (-14, 0, 0), (-2, 0, 0), 12, 9, group=2)
    m.torus(GOLD, 8, 2, move(1, 0, 0), group=3)
    for s in (-1, 1):
        m.limb(GOLD, (2, 0, 0), (20, 13 * s, 0), 4.4, 0.6, group=4 + s)
        m.limb(SHELL, (2, 0, 0), (13, 5 * s, 0), 4.6, 1.5, group=6 + s)
    m.limb(GLOW, (2, 0, 3), (12, 0, 3), 3, 1, group=9)
    return m


HEAD_SIZE, HEAD_ORIGIN = (128, 112), (60, 58)
JAWS, PITCHES = (0.0, 0.5, 1.0), (-22, 0, 22)
ANGLES = 16


NORMALS = np.zeros((16, 3))


def draw(model, size, origin, yaw, pitch):
    picture = render(model, size, origin, yaw=yaw, pitch=pitch, light=LIGHT)
    pixels = to_pixels(picture, RAMPS, light=LIGHT, outline=P.line[0], crease=3.5)
    NORMALS[:] += mean_normals(picture, pixels)
    return pixels


def head_frame(jaw, pitch):
    return draw(head(jaw, pitch), HEAD_SIZE, HEAD_ORIGIN, -24, 6)


def body_frame(i):
    return draw(segment(360 * i / ANGLES), (64, 64), (32, 32), -14, 6)


def tail_frame(i):
    return draw(tail(360 * i / ANGLES), (64, 64), (32, 32), -14, 6)


def write_light():
    """How each color of the palette faces, so that shots and explosions can light the boss"""
    rows = []
    for i, color in enumerate(PALETTE.colors[1:], 1):
        r, g, b = (c >> 3 for c in color)
        x, y, z = NORMALS[i] / max(np.linalg.norm(NORMALS[i]), 1e-9) * 127
        if i in P.glow or i in P.line:
            x = y = z = 0
        # The console's y points down
        rows.append(f'        {{{r}, {g}, {b}, {round(x)}, {-round(y)}, {round(z)}}},')
    path = Path(__file__).resolve().parent.parent / 'src' / 'boss_light.h'
    path.write_text('''/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* Written by art/boss.py: the color and the mean direction of each palette entry */

#ifndef BOSS_LIGHT_H
#define BOSS_LIGHT_H

#include <dynlight.h>
#include <progear_assets.h>

/* clang-format off */
static const NGDynLightMaterial boss_material = {
    .palette = NGPAL_BOSS,
    .bucket_count = %d,
    .specular = 10,
    .buckets = {
%s
    },
};
/* clang-format on */

#endif
''' % (len(rows), chr(10).join(rows).replace('        ', ' ' * 8)))


def portrait():
    """The head for the HUD, in the frame of the fix layer"""
    return to_pixels(render(head(0.5), (32, 32), (17, 15), yaw=-30, pitch=4, light=LIGHT,
                            zoom=0.40), RAMPS, light=LIGHT, outline=P.line[0], crease=6)


def make():
    save('boss_head', sheet([head_frame(j, p) for p in PITCHES for j in JAWS], 3), PALETTE)
    save('boss_body', sheet([body_frame(i) for i in range(ANGLES)], 8), PALETTE)
    save('boss_tail', sheet([tail_frame(i) for i in range(ANGLES)], 8), PALETTE)
    write_light()


if __name__ == '__main__':
    make()
