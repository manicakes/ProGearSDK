"""effects.py - Sparks, fire, steam, dust, shadows, birds, neon and what drops out of trash cans"""

import math

import numpy as np

import moves_foes
import people
from cast import PITCH
from figure import Joints
from pixels import Palette, noise, save, sheet
from render import Model, Tones, move, render, to_pixels, turn

HIT = Palette('hit', hot='ffffff fff0a0 f8c038 e87818 a83018', cold='c8f8ff 58d0f8 2878d8 203880',
              dust='38303c 5c5058 887c7c', blood='c8c0c8')
FIRE = Palette('fire', flame='902018 d84818 f89028 f8d858 fffce0', smoke='201828 342c40 4c4458')
STEAM = Palette('steam', body='443c58 5c5470 787090 9c94b0')
SHADOW = Palette('shadow', dark='0c0a14')
BIRD = Palette('bird', line='14101c', grey='383448 5c5870 8884a0 b8b8cc', neck='286858', red='d06050',
               paper='686070 a8a098 dcd4c0 f8f0e0', rat='3c2c2c 604840')
FOOD = Palette('food', line='180c14', bun='804018 c87830 f0b868', red='981c20 d83828 f87058',
               green='2c6c30 60a840', cheese='f8d050 fff0a0', white='c8c0c0 fcf8f0')
NEON = Palette('neon', dark='28182c 443048', pink='80184c f83890 ffb0d8', cyan='104868 28c8e8 c0ffff',
               gold='703810 f8a820 fff0b0', green='186038 40e070')


def grid(size):
    h, w = size
    y, x = np.mgrid[0:h, 0:w]
    return x + 0.5 - w / 2, h / 2 - y - 0.5


def star(size, points, outer, inner, turn_, colors, hollow=0.0):
    """Rings of a jagged star, from the outside in"""
    x, y = grid((size, size))
    r, a = np.hypot(x, y), np.arctan2(y, x) + turn_
    saw = np.abs(((a * points / (2 * math.pi)) % 1) * 2 - 1)
    out = np.zeros((size, size), np.int32)
    for i, color in enumerate(colors):
        k = 1 - i / len(colors) * 0.72
        edge = (inner + (outer - inner) * saw ** 1.6) * k
        out[r < edge] = color
    out[r < hollow] = 0
    return out


def hits():
    """64x64: a blow (4), a heavy blow (5), a parry (6)"""
    h, c = HIT.hot, HIT.cold
    out = [
        star(64, 7, 14, 7, 0.2, [h[3], h[2], h[0]]),
        star(64, 7, 23, 8, 0.3, [h[3], h[2], h[1], h[0]]),
        star(64, 7, 26, 6, 0.4, [h[4], h[3], h[2]], 7),
        star(64, 7, 28, 3, 0.45, [h[4], h[3]], 15),
        star(64, 9, 20, 11, 0.0, [h[2], h[1], h[0]]),
        star(64, 9, 31, 13, 0.1, [h[4], h[3], h[2], h[1], h[0]]),
        star(64, 9, 31, 11, 0.2, [h[4], h[3], h[2], h[1]], 9),
        star(64, 9, 31, 7, 0.25, [h[4], h[3], h[2]], 17),
        star(64, 9, 31, 4, 0.3, [h[4], h[4]], 23),
    ]
    x, y = grid((64, 64))
    r = np.hypot(x, y)
    for i in range(6):                                      # A cross of light and a ring
        t = i / 5
        reach = (16, 31, 31, 26, 18, 8)[i]
        thick = (4.0, 5.0, 3.6, 2.4, 1.6, 1.0)[i]
        f = np.zeros((64, 64), np.int32)
        ring = 8 + 23 * (1 - (1 - t) ** 2)
        f[(r < ring) & (r > ring - 5 * (1 - t) - 0.8)] = c[2 if i < 3 else 3]
        f[(r < ring - 1) & (r > ring - 3.5 * (1 - t)) & (i < 4)] = c[1]
        for u, v in ((x, y), (y, x)):
            d = np.abs(v) / np.maximum(thick * (1 - np.abs(u) / reach), 0.01)
            f[(d < 1.6) & (np.abs(u) < reach)] = c[1]
            f[(d < 0.9) & (np.abs(u) < reach)] = c[0]
        u, v = (x + y) / 1.414, (x - y) / 1.414
        for p, q in ((u, v), (v, u)):
            d = np.abs(q) / np.maximum(thick * 0.7 * (1 - np.abs(p) / (reach * 0.6)), 0.01)
            f[(d < 1.0) & (np.abs(p) < reach * 0.6)] = c[1]
        f[r < thick * 1.6] = h[0]
        out.append(f)
    save('hits', sheet(out, 5), HIT)


def wave():
    """Somebody heavy hits the ground: a ring of dust, 128x48, 5 frames"""
    d, out = HIT.dust, []
    x, y = grid((48, 128))
    for i in range(5):
        t = (i + 1) / 5
        f = np.zeros((48, 128), np.int32)
        reach = 52 * (1 - (1 - t) ** 2) + 4
        size = 9.5 * (1 - t * 0.55)
        for k in range(18):
            a = k * 2 * math.pi / 18 + 0.2
            px, py = math.cos(a) * reach, math.sin(a) * reach * 0.24 - 10 + 7 * t * (1 - t) * 4 * 0.4
            r = size * (0.7 + 0.5 * ((k * 7) % 5) / 5)
            q = np.hypot(x - px, (y - py) * 1.15) / r
            m = q < 1 - 0.25 * t
            tone = np.where((y - py) - (x - px) * 0.3 > r * 0.25, d[2], np.where(
                (y - py) > -r * 0.4, d[1], d[0]))
            f[m] = tone[m]
        if i == 0:
            f[(np.hypot(x / 30, (y + 12) / 5) < 1)] = HIT.hot[1]
        out.append(f)
    save('wave', sheet(out), HIT)


def dust():
    d, out = HIT.dust, []
    x, y = grid((32, 32))
    for i in range(5):
        t = i / 4
        n = noise((32, 32), (4, 4), 80 + i, 2)
        f = np.zeros((32, 32), np.int32)
        for px, py, r in ((-6, -8, 6), (5, -9, 5), (0, -5, 7)):
            q = np.hypot(x - px * (1 + t), y - py * (1 - t * 0.7)) / (r * (0.6 + 0.8 * t))
            body = 1 - q + (n - 0.5) * 0.9
            m = body > 0.05 + 0.55 * t
            f[m] = np.where((y - py)[m] > 0, d[2], d[1])
        out.append(f)
    save('dust', sheet(out), HIT)


def fire():
    """Flames out of a barrel: 32x48, 8 frames that repeat"""
    f, out = FIRE.flame, []
    x, y = grid((48, 32))
    big = noise((96, 32), (12, 4), 7, 3, wrap=(True, False))
    for i in range(8):
        n = np.roll(big, i * 12, 0)[:48] if False else big[(np.arange(48) + i * 12) % 96]
        h = (y + 24) / 48
        width = 12.5 * (1 - h) ** 0.75 + 1
        d = np.abs(x + 3 * np.sin(h * 5 + i * math.pi / 4) * h) / width
        heat = (1 - d) * 1.1 + (n - 0.5) * 1.5 - h * 0.62 + 0.1
        frame = np.zeros((48, 32), np.int32)
        for level, color in zip((0.12, 0.32, 0.52, 0.72, 0.95), f):
            frame[(heat > level) & (d < 1.3)] = color
        out.append(frame)
    save('fire', sheet(out), FIRE)


def steam():
    """Out of a manhole: 48x96, 8 frames that repeat. Full of holes, so one sees through"""
    p, out = STEAM.body, []
    x, y = grid((96, 48))
    big = noise((192, 48), (16, 5), 17, 3, wrap=(True, False), gain=0.6)
    for i in range(8):
        n = big[(np.arange(96) + i * 24) % 192]
        h = (y + 48) / 96
        width = 5 + 17 * h
        d = np.abs(x + 4 * np.sin(h * 4 + i * math.pi / 4) * h) / width
        body = 0.86 - d * 0.5 + (n - 0.5) * 1.5 - h ** 2 * 0.80
        frame = np.zeros((96, 48), np.int32)
        for level, color in zip((0.26, 0.42, 0.58, 0.74), p):
            frame[body > level] = color
        ys, xs = np.mgrid[0:96, 0:48]
        thin = (h > 0.35) & ((xs + ys) % 2 == 0) & (body < 0.5)
        frame[thin] = 0
        out.append(frame)
    save('steam', sheet(out), STEAM)


def shadows():
    """96x16: four sizes"""
    x, y = grid((16, 96))
    out = []
    for w in (18, 26, 34, 46):
        out.append(np.where((x / w) ** 2 + (y / (3.4 + w * 0.09)) ** 2 < 1, SHADOW.dark[0], 0))
    save('shadow', sheet(out), SHADOW)


def sparks():
    """16x16, for the sprite batch: warm, warm, warm, cold, cold, a star to see when dazed,
    two pieces of a trash can, and what glints on a weapon (3)"""
    h, c, d = HIT.hot, HIT.cold, HIT.dust
    x, y = grid((16, 16))
    r, m = np.hypot(x, y), np.abs(x) + np.abs(y)
    out = [np.where(m < 2.4, h[0], np.where(m < 4.4, h[1], np.where(m < 5.8, h[2], 0))),
           np.where(m < 2.4, h[1], np.where(m < 4.0, h[2], 0)),
           np.where(m < 2.4, h[3], 0),
           np.where(m < 2.4, c[0], np.where(m < 4.4, c[1], np.where(m < 5.8, c[2], 0))),
           np.where(m < 2.4, c[1], np.where(m < 4.0, c[2], 0)),
           star(16, 5, 8, 3.4, math.pi / 10, [h[3], h[2], h[1]]),
           np.where((np.abs(x + y * 0.5) < 5) & (np.abs(y - x * 0.3) < 2.4),
                    np.where(y - x * 0.3 > 0.6, HIT.blood[0], d[1]), 0),
           np.where((np.abs(x) < 2.6) & (np.abs(y + x * 0.4) < 3.2), np.where(x < 0, d[2], d[1]), 0)]
    for reach in (4, 8, 6):
        f = np.zeros((16, 16), np.int32)
        for u, v in ((x, y), (y, x)):
            f[np.abs(v) < 1.6 * (1 - np.abs(u) / reach)] = c[1]
            f[np.abs(v) < 1.0 * (1 - np.abs(u) / reach)] = c[0]
        out.append(f)
    save('sparks', sheet(out), HIT)


# === Birds, paper, rats ===

def bird_look():
    p = BIRD
    return [Tones(p.grey, gain=1.1, bias=0.05), Tones([p.neck[0]]), Tones([p.line[0]]),
            Tones([p.red[0]]), Tones([p.line[0], p.grey[0], p.grey[1]], gain=1.0)]


def pigeon(wing=None, peck=0):
    m = Model()
    m.base = move(0, 5.5, 0) if wing is None else move(0, 0, 0)
    m.sphere(0, (5.2, 3.3, 3.0), turn('z', 14), group=1)
    m.limb(4, (-4, -0.6, 0), (-9, -1.6 + (1 if wing else 0), 0), 1.6, 1.0, group=1, blend=0.8)
    hx, hy = (5.0, 4.4) if not peck else (7.5, -2.5)
    m.limb(1, (3.4, 1.0, 0), (hx, hy, 0), 2.0, 1.5, group=1, blend=0.8)
    m.sphere(0, 1.9, move(hx + 0.4, hy + 0.6, 0), group=2)
    m.limb(3, (hx + 1.6, hy + 0.4, 0), (hx + 3.4, hy - 0.2, 0), 0.7, group=3)
    m.sphere(2, 0.6, move(hx + 1.0, hy + 1.0, 1.6), group=4)
    if wing is None:
        m.sphere(4, (4.6, 2.2, 1.0), move(-1.2, 0.4, 2.8) @ turn('z', 10), group=5)
        for x in (-0.5, 1.5):
            m.limb(3, (x, -2.6, 0.5), (x, -5.0, 0.5), 0.5, group=6)
    else:
        for s in (1, -1):
            tip = np.array([-2.0, math.sin(wing) * 9, s * (3 + math.cos(wing) * 7)])
            m.limb(0, (0.6, 1.0, s * 1.5), tip * 0.55 + (0.6, 0.6, 0), 1.5, 1.4, group=7 + s)
            m.limb(4, tip * 0.55 + (0.6, 0.6, 0), tip, 1.5, 0.7, group=7 + s, blend=0.6)
    return m


def birds():
    """32x32: standing, pecking (2), flying (6)"""
    frames = []
    for m in (pigeon(), pigeon(peck=1), pigeon(peck=0)):
        frames.append(to_pixels(render(m, (32, 32), (15, 30), yaw=-8, pitch=8, samples=4),
                                bird_look(), coverage=0.35))
    frames[2] = np.roll(frames[2], -1, 1)
    for a in (1.2, 0.5, -0.4, -1.0, -0.4, 0.5):
        frames.append(to_pixels(render(pigeon(a), (32, 32), (15, 16), yaw=-20, pitch=16, samples=4),
                                bird_look(), coverage=0.35))
    # A rat, running
    p = BIRD
    look = [Tones(p.rat, gain=1.1), Tones([p.line[0]]), Tones([p.red[0]])]
    for i in range(2):
        m = Model()
        m.sphere(0, (6.5, 3.6, 3.2), move(-1, 5, 0), group=1)
        m.limb(0, (4, 5, 0), (9, 4, 0), 2.6, 1.0, group=1, blend=1)
        m.sphere(0, 1.4, move(5, 7.4, 1.4), group=2)
        m.sphere(1, 0.6, move(7.4, 5.4, 1.4), group=3)
        m.limb(2, (-7, 4.5, 0), (-14, 4 + i * 2, 0), 0.8, 0.5, group=4)
        for x, s in ((-4, 1), (3, -1)):
            m.limb(0, (x, 3, 1.5), (x + (2 if i else -2) * s, 0.6, 1.5), 1.1, 0.8, group=5)
        frames.append(to_pixels(render(m, (32, 32), (16, 30), pitch=6, samples=4), look,
                                coverage=0.35))
    # A newspaper, tumbling
    look = [Tones(p.paper, gain=1.1, bias=0.1), Tones([p.paper[0]])]
    for i in range(6):
        m = Model()
        m.base = move(0, 0, 0) @ turn('z', i * 30) @ turn('x', i * 60 + 30)
        for s in (1, -1):
            wing = turn('z', s * 24)
            m.box(0, (11, 0.8, 15), wing @ move(s * 5.5, 0, 0), round_=0.3, group=1)
            for k in range(4):
                m.box(1, (7, 1.2, 0.8), wing @ move(s * 5.5, 0, -5 + k * 3), group=2)
        frames.append(to_pixels(render(m, (32, 32), (16, 16), pitch=20, samples=4), look,
                                coverage=0.4))
    save('birds', sheet(frames), BIRD)


# === Pickups ===

def food():
    """32x32: a hot dog, a slice of pizza, a chicken"""
    p = FOOD
    look = [Tones(p.bun, gain=1.1, bias=0.05), Tones(p.red, gain=1.1, shine=0.4),
            Tones(p.cheese, gain=1.0, bias=0.2), Tones(p.green, gain=1.1),
            Tones(p.white, gain=1.2, bias=0.1), Tones([p.bun[0], p.bun[1]], shine=0.4)]
    a = Model()
    a.limb(0, (-9, 5, 3), (9, 5, 3), 4.2, group=1)
    a.limb(0, (-9, 5, -3), (9, 5, -3), 4.4, group=1)
    a.limb(1, (-12, 8.4, 0), (12, 8.4, 0), 3.0, group=2)
    for i in range(9):
        a.sphere(2, 1.1, move(-9 + i * 2.2, 11.2, 1.2 * (-1) ** i), group=3)
    b = Model()
    tilt = move(0, 9, 0) @ turn('x', 50) @ turn('y', -90)
    for i in range(12):
        w = 1.2 + i * 1.6
        b.box(2, (2.2, 2.2, w), tilt @ move(-10 + i * 1.7, 0, 0), round_=0.5, group=1)
    b.limb(0, (10.5, 0.5, -11), (10.5, 0.5, 11), 2.4, at=tilt, group=2)
    for x, z in ((6.5, -5), (6, 4.5), (1, 0), (-4, 0.4)):
        b.sphere(1, (2.4, 1.2, 2.4), tilt @ move(x, 1.6, z), group=3)
    c = Model()
    c.sphere(5, (10, 7.5, 8), move(-1, 9, 0), group=1)
    c.limb(5, (4, 8, 5), (10, 13, 6), 4.0, 2.4, group=1, blend=1.5)
    c.limb(4, (10, 13, 6), (13, 16, 6), 1.2, group=2)
    c.sphere(4, (15, 1.4, 11), move(0, 1.5, 0), group=3)
    c.sphere(3, (3, 2, 3), move(-9, 3.4, 7), group=4)
    frames = [to_pixels(render(m, (32, 32), (16, 26), pitch=22, samples=4), look)
              for m in (a, b, c)]
    save('food', sheet(frames), FOOD)


# === Neon ===

def tube(points, size, dark, mid, light, thick=1.0):
    """A bent tube with a halo, lit and dark"""
    h, w = size
    y, x = np.mgrid[0:h, 0:w] + 0.5
    d = np.full((h, w), 1e9)
    for line in points:
        for (x0, y0), (x1, y1) in zip(line, line[1:]):
            vx, vy = x1 - x0, y1 - y0
            t = np.clip(((x - x0) * vx + (y - y0) * vy) / max(vx * vx + vy * vy, 1e-6), 0, 1)
            d = np.minimum(d, np.hypot(x - x0 - t * vx, y - y0 - t * vy))
    d /= thick
    on = np.where(d < 0.75, light, np.where(d < 1.7, mid, np.where(d < 2.7, dark, 0)))
    off = np.where(d < 0.75, NEON.dark[1], np.where(d < 1.7, NEON.dark[0], 0))
    return on, off


STROKES = {
    'B': [[(0, 0), (0, 8), (4, 8), (5, 6), (4, 4), (0, 4)], [(4, 4), (5, 2), (4, 0), (0, 0)]],
    'A': [[(0, 8), (2.5, 0), (5, 8)], [(1, 5), (4, 5)]],
    'R': [[(0, 8), (0, 0), (4, 0), (5, 2), (4, 4), (0, 4)], [(2.5, 4), (5, 8)]],
    'H': [[(0, 0), (0, 8)], [(5, 0), (5, 8)], [(0, 4), (5, 4)]],
    'O': [[(1, 0), (4, 0), (5, 1.5), (5, 6.5), (4, 8), (1, 8), (0, 6.5), (0, 1.5), (1, 0)]],
    'T': [[(0, 0), (5, 0)], [(2.5, 0), (2.5, 8)]],
    'E': [[(5, 0), (0, 0), (0, 8), (5, 8)], [(0, 4), (4, 4)]],
    'L': [[(0, 0), (0, 8), (5, 8)]],
}


def write(text, x, y, step=0, down=0, scale=1.0):
    out = []
    for i, c in enumerate(text):
        for line in STROKES[c]:
            out.append([(x + i * step + px * scale, y + i * down + py * scale) for px, py in line])
    return out


def neon():
    """48x64, each lit and dark: HOTEL downwards, a cocktail glass, a slice of pizza, a joystick"""
    n, size = NEON, (64, 48)
    signs = [
        [(write('HOTEL', 21, 3, down=12), n.pink)],
        [([[(17, 33), (31, 33), (24, 42), (17, 33)], [(24, 42), (24, 51)], [(20, 52), (28, 52)]],
          n.cyan), ([[(27, 37), (33, 28)]], n.pink)],
        [([[(13, 32), (34, 30), (27, 53), (13, 32)]], n.gold),
         ([[(21, 36), (22, 36)], [(28, 35), (28, 36)], [(26, 43), (26, 44)]], n.pink)],
        [([[(17, 47), (31, 47), (31, 52), (17, 52), (17, 47)], [(24, 46), (26, 37)]], n.cyan),
         ([[(25, 32), (28, 32), (28, 35), (25, 35), (25, 32)]], n.pink)],
    ]
    frames = []
    for i, sign in enumerate(signs):
        lit, off = np.zeros(size, np.int32), np.zeros(size, np.int32)
        for lines, ramp in sign:
            a, b = tube(lines, size, *ramp, thick=0.75 if i else 1.0)
            lit, off = np.where(a > 0, a, lit), np.where(b > 0, b, off)
        frames += [lit, off]
    save('neon', sheet(frames), n)


# === People on the other side ===

WALKERS = Palette('walkers', line='140c1c', skin='6c4030 c88460', coat='28344c 486080 7890a8',
                  other='54401c 94702c c8a44c', dark='242030 403c50', pale='887c88 c8c0c0', hair='2c1814')
# The same two on another day
Palette('walkers2', line='140c1c', skin='4c2c24 905c44', coat='4c1c30 88304c b85868',
        other='1c4444 307870 60a898', dark='242030 403c50', pale='887c88 c8c0c0', hair='140c14')


def walkers():
    """32x48: two people, six steps each, about a third of our size"""
    p = WALKERS
    frames = []
    for who, coat in (('slick', p.other), ('razor', p.coat)):
        body, look, dress = people.CAST[who]
        tones = {
            'skin': Tones(p.skin), 'hair': Tones(p.hair), 'denim': Tones(coat, gain=1.1),
            'suit': Tones(coat, gain=1.1), 'black': Tones([p.line[0], *p.dark]),
            'boots': Tones([p.line[0]]), 'white': Tones([p.skin[1]]), 'dark': Tones([p.line[0]]),
            'steel': Tones([p.dark[1]]), 'gold': Tones(coat), 'stripe': Tones(coat),
            'shoes': Tones(p.pale)}
        for step in moves_foes.FOES[who]['walk']:
            q = dict(step, r=(step['r'][0] - 6, -24, 10), l=(step['l'][0] - 10, -24, -8), lean=3,
                     rh='open', at=(0, 50))
            pic = render(dress(Joints(body, q)), (32, 48), (15, 44), pitch=PITCH, zoom=0.36, samples=5)
            frames.append(to_pixels(pic, [tones[n] for n in look.names], crease=9.0))
    save('walkers', sheet(frames), p)


def make():
    hits()
    wave()
    dust()
    fire()
    steam()
    shadows()
    sparks()
    birds()
    food()
    neon()
    walkers()


if __name__ == '__main__':
    make()
