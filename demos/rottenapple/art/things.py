"""
things.py - Traffic and what stands on the pavement, as 3D models like the people
"""

import numpy as np

import people
from cast import PITCH
from pixels import ASSETS, Palette, save, sheet
from render import Model, Tones, chain, move, render, to_pixels, turn

CAB = Palette('cab', line='100c18', body='7c4410 c87c18 f0b428 fce078', glass='141c38 30487c 7098c0',
              black='242030 484458', chrome='808498 d8dce8', red='c82828', lamp='fff8d0', white='f0e8d8')
SEDAN = Palette('sedan', line='100c18', body='2c1830 582848 8c4060 c87890', glass='141c38 30487c 7098c0',
                black='242030 484458', chrome='808498 d8dce8', red='c82828', lamp='fff8d0',
                white='f0e8d8')
VAN = Palette('van', line='100c18', body='545868 888ca0 b8bccc e8ecf4', glass='141c38 30487c 7098c0',
              black='242030 484458', chrome='808498 d8dce8', red='c82828', lamp='fff8d0',
              white='f0e8d8')
STREET = Palette('street', line='100c18', red='581820 a02c28 e05840', green='143028 2c5c44 609c70',
                 grey='34303c 64606c a09ca4 dcd8d8', gold='d8a838', glow='ffe090 fffff0', blue='28406c')


def materials(p):
    """Index by name"""
    names = {
        'body': Tones(p.body, gain=1.1, bias=0.04, shine=0.25),
        'glass': Tones(p.glass, gain=1.0, shine=0.4),
        'black': Tones([p.line[0], *p.black], gain=0.9),
        'chrome': Tones([p.black[1], *p.chrome], gain=1.2, shine=0.4),
        'red': Tones([p.body[0], p.red[0]], gain=1.0, bias=0.4),
        'lamp': Tones(p.lamp, glow=0.0, weight=1.5),
        'white': Tones([p.chrome[0], p.white[0]], gain=1.2, bias=0.2),
        'line': Tones([p.line[0]]),
    }
    return {n: i for i, n in enumerate(names)}, list(names.values())


def wheel(m, k, x, z, r=9.0):
    at = move(x, r, z) @ turn('y', 90)
    m.cylinder(k['black'], r, 7, at, round_=1.5, group=50)
    m.cylinder(k['chrome'], r * 0.55, 8, at, round_=1.0, group=51)
    m.cylinder(k['black'], r * 0.2, 9, at, group=52)


def car(k, taxi=False, turned=0):
    """Boxy, as they were. Looks along x"""
    m = Model()
    m.box(k['body'], (138, 17, 52), move(0, 19, 0), round_=4.0, group=1)
    m.box(k['body'], (46, 7, 50), move(45, 25, 0), round_=3.0, group=1, blend=2)
    m.box(k['body'], (34, 7, 50), move(-50, 25, 0), round_=3.0, group=1, blend=2)
    m.wedge(k['glass'], (78, 17, 47), 0.72, move(-8, 35, 0), round_=2.0, group=2)
    m.box(k['body'], (54, 4, 36), move(-8, 44, 0), round_=1.8, group=3)
    for x in (-36, -8, 20):                                 # Pillars between the windows
        m.limb(k['body'], (x * 1.0, 28, 23.8), (-8 + (x + 8) * 0.74, 43, 17.5), 1.6, group=4)
    m.box(k['black'], (140, 2.4, 53), move(0, 16, 0), round_=0.5, group=5)
    for x in (-8, 20, -36):                                 # Doors
        m.box(k['line'], (0.9, 14, 1.2), move(x, 21, 25.6), group=6)
    for x in (2, -27):
        m.box(k['chrome'], (6, 1.6, 2), move(x, 25, 26), group=7)
    for x in (70, -70):
        m.box(k['chrome'], (5, 5, 54), move(x, 13, 0), round_=1.5, group=8)
    for z in (18, -18):
        m.box(k['lamp'], (3, 5.5, 9), move(69, 22, z), round_=1.0, group=9)
        m.box(k['red'], (3, 6, 10), move(-69, 22, z), round_=1.0, group=10)
    m.box(k['lamp'], (4, 4, 1.4), move(66, 22, 25.6), round_=0.5, group=9)
    m.box(k['red'], (5, 4, 1.4), move(-65, 22, 25.6), round_=0.5, group=10)
    for x in (43, -44):                                     # Wheel arches
        m.cylinder(k['line'], 11.5, 6, move(x, 9.5, 24.4) @ turn('y', 90), group=11)
        for z in (23.5, -23.5):
            wheel(m, k, x, z)
    m.limb(k['black'], (24, 27, 26), (24, 31, 27.5), 1.8, group=12)
    if taxi:
        m.box(k['lamp'], (16, 5, 7), move(-8, 48.5, 0), round_=1.0, group=13)
        for i in range(-13, 14):                            # Checkers
            for row in range(2):
                if (i + row) % 2 == 0:
                    m.box(k['line'], (3.0, 2.2, 1.2), move(i * 3.0 - 8, 19.2 - row * 2.2, 25.8),
                          group=14)
    return m


def van(k):
    m = Model()
    m.box(k['body'], (112, 60, 54), move(-16, 44, 0), round_=3.0, group=1)
    m.box(k['body'], (32, 30, 52), move(54, 28, 0), round_=4.0, group=2)
    m.wedge(k['glass'], (34, 20, 49), 0.6, move(47, 48, 0) @ turn('z', 6), round_=2.0, group=3)
    m.box(k['black'], (142, 5, 53), move(0, 13, 0), round_=1.0, group=4)
    m.box(k['chrome'], (4, 5, 55), move(71, 14, 0), round_=1.0, group=5)
    m.box(k['lamp'], (3, 6, 1.6), move(67, 25, 25.6), round_=0.5, group=6)
    m.box(k['red'], (4, 7, 1.6), move(-70, 21, 27.0), round_=0.5, group=7)
    for y in (24, 64):
        m.box(k['line'], (106, 1.0, 1.0), move(-16, y, 27.0), group=8)
    for x in (45, -44):
        m.cylinder(k['line'], 12, 6, move(x, 9.5, 25.0) @ turn('y', 90), group=9)
        wheel(m, k, x, 24.5, 9.5)
    # Paint on its side
    rng = np.random.default_rng(4)
    from city import letter, smooth
    x = -68
    for char, mat in zip('PORKY', ('red', 'black', 'red', 'black', 'red')):
        g = smooth(letter(char))
        for j, i in zip(*np.nonzero(g)):
            m.box(k[mat], (1.7, 2.3, 0.8), move(x + i * 1.6 + (7 - j) * 0.3, 60 - j * 2.2, 27.2),
                  group=20)
        x += g.shape[1] * 1.6
    del rng
    return m


def traffic():
    """Two frames each: the wheels turn. The light comes from the shops behind and above"""
    for name, pal, make in (('cab', CAB, lambda k: car(k, True)), ('sedan', SEDAN, car),
                            ('van', VAN, van)):
        k, tones = materials(pal)
        h = 96 if name == 'van' else 64
        frames = []
        for f in range(2):
            m = make(k)
            for x in (43, -44):
                m.box(k['black'], (14, 2.5, 2), move(x, 9, 28) @ turn('z', 45 * f), group=60)
            pic = render(m, (160, h), (80, h - 6), pitch=PITCH + 3, zoom=1.0, samples=4)
            frames.append(to_pixels(pic, tones))
        save(name, sheet(frames), pal)


# === On the pavement ===

def street_tones():
    p = STREET
    names = {
        'red': Tones(p.red, gain=1.1, bias=0.02, shine=0.3),
        'green': Tones(p.green, gain=1.1, bias=0.02, shine=0.2),
        'grey': Tones(p.grey, gain=1.05, shine=0.2),
        'iron': Tones([p.line[0], p.grey[0], p.grey[1]], gain=1.0, shine=0.3),
        'gold': Tones([p.red[0], p.gold[0]], gain=1.1, bias=0.2),
        'glow': Tones([p.glow[0]], glow=0.0),
        'hot': Tones([p.glow[1]], glow=0.0),
        'blue': Tones([p.line[0], p.blue[0], p.grey[2]], gain=0.9),
        'rust': Tones([p.line[0], *p.red], gain=0.8),
        'white': Tones([p.grey[2], p.grey[3]], gain=1.3, bias=0.2),
    }
    return {n: i for i, n in enumerate(names)}, list(names.values())


def hydrant(k):
    m = Model()
    up = turn('z', 90)
    m.cylinder(k['red'], 9, 4, move(0, 2, 0) @ up, round_=1, group=1)
    m.cylinder(k['red'], 6.8, 24, move(0, 14, 0) @ up, round_=1, group=1)
    m.cylinder(k['red'], 8.2, 3, move(0, 25, 0) @ up, round_=1, group=2)
    m.sphere(k['red'], (7, 6.5, 7), move(0, 27, 0), group=2)
    m.cylinder(k['gold'], 2.4, 5, move(0, 34, 0) @ up, group=3)
    m.cylinder(k['red'], 3.4, 24, move(0, 18, 0), round_=1, group=4)
    m.cylinder(k['gold'], 4.2, 3, move(11, 18, 0), round_=1, group=5)
    m.cylinder(k['gold'], 4.2, 3, move(-11, 18, 0), round_=1, group=5)
    m.cylinder(k['gold'], 5.0, 4, move(0, 17, 7) @ turn('y', 90), round_=1, group=6)
    return m


def can(k, bent=0, lid=True, tilt=0):
    m = Model()
    m.base = move(0, 14 if tilt else 0, 0) @ turn('z', tilt)
    up = turn('z', 90)
    m.cylinder(k['grey'], 13.5 - bent * 1.5, 38, move(0, 20, 0) @ up, round_=1.5, group=1)
    for i in range(12):                                     # Ribs
        a = i * 30
        m.limb(k['grey'], (13.2 * np.cos(np.radians(a)), 3, 13.2 * np.sin(np.radians(a))),
               (13.2 * np.cos(np.radians(a)), 36, 13.2 * np.sin(np.radians(a))), 1.0, group=1,
               blend=0.6)
    for y in (4, 37):
        m.cylinder(k['iron'], 14.3, 1.8, move(0, y, 0) @ up, group=2)
    if lid:
        m.sphere(k['grey'], (14, 4.5, 14), move(0, 39, 0), group=3)
        m.torus(k['iron'], 3, 0.9, move(0, 43.5, 0) @ turn('y', 90), group=4)
    else:
        m.cylinder(k['iron'], 12, 1, move(0, 38.5, 0) @ up, group=3)
        for x, y, z, c in ((-4, 41, 2, 'white'), (5, 40, 3, 'green'), (0, 42, -4, 'rust')):
            m.sphere(k[c], 5, move(x, y, z), group=5 + x)
    if bent:
        m.sphere(k['grey'], (7, 9, 5), move(4, 22, 15), cut=True)
    return m


def barrel(k):
    m = Model()
    up = turn('z', 90)
    m.cylinder(k['rust'], 14, 42, move(0, 21, 0) @ up, round_=1.5, group=1)
    for y in (2, 14, 28, 41):
        m.cylinder(k['rust'], 14.9, 1.8, move(0, y, 0) @ up, round_=0.6, group=2)
    for i in range(7):                                      # Holes that the fire shines through
        a = np.radians(20 + i * 24)
        m.sphere(k['glow'], (1.7, 2.6, 1.7), move(14.2 * np.cos(a), 21 + (i % 2) * 14 - 7,
                                                 14.2 * np.sin(a)), group=3)
    m.cylinder(k['hot'], 12.0, 1.0, move(0, 42.2, 0) @ up, group=4)
    return m


def booth(k):
    m = Model()
    m.box(k['iron'], (34, 4, 32), move(0, 2, 0), round_=1, group=1)
    m.box(k['green'], (36, 12, 34), move(0, 108, 0), round_=1.5, group=2)
    m.box(k['white'], (30, 6, 1), move(0, 108, 17.4), group=3)
    for x in (-16, 16):
        for z in (-15, 15):
            m.box(k['iron'], (3, 104, 3), move(x, 54, z), group=4)
    m.box(k['iron'], (33, 24, 2), move(0, 16, -15), group=5)
    m.box(k['iron'], (2, 24, 30), move(-16, 16, 0), group=5)
    m.box(k['iron'], (2, 24, 30), move(16, 16, 0), group=5)
    m.box(k['grey'], (15, 24, 8), move(0, 66, -11), round_=1.5, group=6)
    m.box(k['iron'], (9, 5, 2), move(0, 72, -6.4), group=7)
    for i in range(9):
        m.sphere(k['white'], 1.0, move((i % 3 - 1) * 3, 65 - (i // 3) * 3, -6.6), group=8)
    m.limb(k['iron'], (-9, 74, -7), (-9, 58, -7), 2.2, group=9)
    m.box(k['iron'], (22, 2, 14), move(0, 52, -9), group=10)
    m.box(k['white'], (3, 9, 12), move(0, 48, -8), group=11)
    m.box(k['glow'], (26, 1.5, 24), move(0, 101, 0), group=12)
    return m


def mailbox(k):
    m = Model()
    for x in (-9, 9):
        for z in (-8, 8):
            m.box(k['iron'], (3, 10, 3), move(x, 5, z), group=1)
    m.box(k['blue'], (24, 34, 24), move(0, 26, 0), round_=1, group=2)
    m.cylinder(k['blue'], 12, 24, move(0, 43, 0) @ turn('y', 90) @ turn('y', 90), round_=1, group=2)
    m.box(k['iron'], (1.5, 5, 18), move(11.6, 47, 0), group=3)
    m.box(k['white'], (12, 7, 1), move(0, 34, 12.3), group=4)
    m.box(k['red'], (12, 2, 1.2), move(0, 32, 12.4), group=5)
    return m


def sacks(k):
    m = Model()
    for x, y, z, r in ((-13, 10, 0, 12), (10, 11, 2, 13), (-1, 9, 9, 11), (0, 22, -2, 11)):
        m.sphere(k['iron'], (r, r * 0.92, r * 0.9), move(x, y, z), group=1, blend=1.2)
        m.limb(k['iron'], (x, y + r * 0.7, z), (x + 2, y + r * 1.25, z), 3, 1.2, group=1, blend=1)
    return m


def post(k, light=True):
    """A street lamp"""
    m = Model()
    m.cylinder(k['iron'], 5.5, 12, move(0, 6, 0) @ turn('z', 90), round_=1.5, group=1)
    m.limb(k['green'], (0, 10, 0), (0, 206, 0), 3.4, 2.2, group=1)
    m.limb(k['green'], (0, 200, 0), (12, 216, 0), 2.0, 1.8, group=2)
    m.limb(k['green'], (12, 216, 0), (36, 219, 0), 1.8, 1.8, group=2, blend=1)
    m.box(k['iron'], (22, 6, 12), move(44, 219, 0), round_=2.5, group=3)
    m.box(k['hot'], (17, 2.5, 9), move(44, 215.5, 0), round_=1, group=4)
    m.box(k['green'], (30, 9, 1.5), move(6, 172, 3), round_=0.4, group=5)      # 9 Av
    from city import letter
    x = -5
    for char in '9 AV':
        if char == ' ':
            x += 3
            continue
        g = letter(char)
        for j, i in zip(*np.nonzero(g)):
            m.box(k['white'], (1.0, 1.0, 1), move(x + i, 175 - j, 4), group=6)
        x += g.shape[1] + 1
    return m


def props():
    k, tones = street_tones()
    for name, models, size, origin in (
            ('hydrant', [hydrant(k)], (32, 48), (16, 44)),
            ('can', [can(k), can(k, 1, False), can(k, 1, False, -90)], (64, 64), (32, 56)),
            ('barrel', [barrel(k)], (48, 64), (24, 58)),
            ('booth', [booth(k)], (48, 128), (24, 120)),
            ('mailbox', [mailbox(k)], (48, 64), (24, 58)),
            ('sacks', [sacks(k)], (64, 48), (32, 42)),
            ('post', [post(k)], (80, 240), (16, 232))):
        frames = []
        for m in models:
            pic = render(m, size, origin, yaw=-24 if name in ('booth', 'mailbox') else 0,
                         pitch=PITCH + 3, samples=4)
            px = to_pixels(pic, tones)
            if name == 'can' and len(frames) == 2:          # On its side: on the ground
                rows = np.nonzero(px.any(1))[0]
                px = np.roll(px, origin[1] - rows[-1], 0)
                cols = np.nonzero(px.any(0))[0]
                px = np.roll(px, origin[0] - (cols[0] + cols[-1]) // 2, 1)
            frames.append(px)
        if name == 'post':      # The pole is one sprite wide, and the arm no higher than it has to be
            save('post', frames[0][64:, 8:24], STREET)
            save('lamp', frames[0][:64], STREET)
            continue
        save(name, sheet(frames), STREET)


def sign():
    """What the landlord drops when somebody lifts him: 112x48, flat on the ground"""
    who = people.CAST['lord'][1]
    k = {n: i for i, n in enumerate(who.names)}
    m = Model()
    at = move(24, 2, 0) @ turn('x', -90)
    for size, mat, z in ((34, 'white', 0), (30.4, 'red', 0.8)):
        for a in range(4):
            m.box(k[mat], (size, size * 0.414, 1.6), at @ move(0, 0, z) @ turn('z', a * 45),
                  group=1 + (mat == 'red'))
    dot = 34 * 0.78 / 23
    for n, letter in enumerate('STOP'):
        for y, row in enumerate(people.LETTERS[letter].split()):
            for x, on in enumerate(row):
                if on == '1':
                    m.box(k['white'], (dot * 1.15, dot * 1.5, 1.6),
                          at @ move((n * 6 + x - 11) * dot, (3 - y) * dot * 1.4, 1.5), group=3)
    m.limb(k['steel'], (-54, 2, 3), (6, 2, 1), 1.8, group=4)
    pic = render(m, (128, 48), (60, 34), pitch=38, samples=4, zoom=1.2)
    save('sign', to_pixels(pic, who.tones), who.palette)


def make():
    ASSETS.mkdir(exist_ok=True)
    traffic()
    props()
    sign()


if __name__ == '__main__':
    make()
