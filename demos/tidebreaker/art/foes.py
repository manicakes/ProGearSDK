"""foes.py - Drones and what they carry"""

import math

from pixels import Palette, save, sheet
from render import Model, Ramp, chain, move, render, to_pixels, turn

PALETTE = Palette('drone',
                  line='140818',
                  hull='38203c 78304c c85048 f89058 ffd890',
                  steel='282840 505070 8c90ac d0d4e4',
                  eye='10a0c0 80f8f8',
                  rotor='a898b8')
P = PALETTE
HULL, STEEL, EYE, ROTOR = range(4)
RAMPS = [Ramp(P.hull, gain=1.0, shine=0.45, gloss=18, rim=0.3),
         Ramp(P.line + P.steel, gain=1.1, shine=0.5, gloss=14),
         Ramp(P.eye, glow=0.35),
         Ramp(P.rotor + P.steel[3:], glow=0.3)]

CRATE = Palette('crate',
                line='181018',
                wood='4a2c20 805030 b87c40 e0b060',
                band='303848 586478 98a8b8',
                mark='c83028 f8c838',
                pick='106840 28c070 a8ffc0')


def drone(spin):
    m = Model()
    m.sphere(HULL, (13, 9, 11), group=1)
    m.torus(STEEL, 11.6, 1.8, turn('z', 90), group=2)
    m.sphere(STEEL, (6.5, 6.5, 6.5), move(-9.5, -1, 0), group=3)
    m.sphere(EYE, (4.4, 4.4, 4.4), move(-13, -1, 0), group=4)
    m.limb(STEEL, (4, -7, 0), (-6, -13, 0), 2.6, 1.8, group=5)
    m.wedge(HULL, (9, 9, 2.4), 0.3, chain(move(12, 6, 0), turn('z', -40)), group=6, round_=0.6)
    for s in (-1, 1):
        m.limb(STEEL, (1, 3, s * 8), (2, 7, s * 17), 2.2, 1.8, group=7 + s)
        m.cylinder(STEEL, 2.2, 5, chain(move(2, 9, s * 17), turn('z', 90)), group=9 + s)
        a = chain(move(2, 12, s * 17), turn('y', spin * s))
        m.box(ROTOR, (21, 0.8, 2.6), a, group=11 + s)
    return m


def drone_frame(i, yaw):
    return to_pixels(render(drone(i * 45 + 20), (48, 48), (24, 22), yaw=yaw, pitch=14), RAMPS,
                     outline=P.line[0], crease=3.0)


def crate_frame(angle):
    c = CRATE
    ramps = [Ramp(c.wood, gain=1.0), Ramp(c.band, gain=1.1, shine=0.4), Ramp(c.mark, gain=1.2)]
    m = Model()
    m.base = turn('z', angle)
    m.box(0, (22, 22, 22), round_=0.8, group=1)
    for y in (-9.6, 9.6):
        m.box(1, (23.6, 4, 23.6), move(0, y, 0), round_=0.5, group=2)
    for x in (-9.6, 9.6):
        m.box(1, (4, 23.6, 23.6), move(x, 0, 0), round_=0.5, group=2)
    m.box(2, (3, 14, 23.4), turn('z', 45), group=3)
    m.box(2, (3, 14, 23.4), turn('z', -45), group=3)
    return to_pixels(render(m, (48, 48), (24, 24), yaw=-14, pitch=10), ramps, outline=c.line[0],
                     crease=2.0)


def pickup_frame(i, count):
    """A capsule with energy that turns"""
    c = CRATE
    ramps = [Ramp(c.pick, glow=0.35), Ramp(c.band, gain=1.1, shine=0.5)]
    m = Model()
    m.base = chain(turn('z', 18), turn('y', 180 * i / count))
    m.limb(0, (0, -3, 0), (0, 3, 0), 4.4, group=1)
    m.torus(1, 4.8, 1.4, chain(move(0, 5, 0), turn('z', 90)), group=2)
    m.torus(1, 4.8, 1.4, chain(move(0, -5, 0), turn('z', 90)), group=3)
    m.box(1, (1.6, 11, 11.6), group=4)
    return to_pixels(render(m, (32, 32), (16, 16), pitch=10), ramps, outline=c.line[0], crease=2.0)


def make():
    save('drone', sheet([drone_frame(i % 4, y) for y in (-32, 0, 32) for i in range(4)], 4), PALETTE)
    save('crate', sheet([crate_frame(i * 11.25) for i in range(8)]), CRATE)
    save('pickup', sheet([pickup_frame(i, 6) for i in range(6)]), CRATE)


if __name__ == '__main__':
    make()
