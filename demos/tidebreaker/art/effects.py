"""effects.py - Explosions, sparks, shots, smoke and splashes"""

import math

import numpy as np

from pixels import Palette, noise, save, sheet

FIRE = Palette('fire',
               smoke='201828 382c40 584858',
               flame='902020 d84018 f88820 f8d040 fff8c0',
               shot='1858c0 28a8f0 98f0ff ffffff',
               hot='c01860 ff5090')
WATER = Palette('splash', foam='205078 3888b0 78c0d8 c8f0f8 ffffff')


def grid(size):
    h, w = size
    y, x = np.mgrid[0:h, 0:w]
    return (x + 0.5 - w / 2), (h / 2 - y - 0.5)


def explosion(size=96, count=13, seed=3):
    """Balls of fire that push each other outwards, cool down and turn into smoke"""
    rng = np.random.default_rng(seed)
    x, y = grid((size, size))
    puffs = [(0, 0, 0.40, 0)]
    for _ in range(9):
        a, d = rng.uniform(0, 2 * math.pi), rng.uniform(0.35, 0.75)
        puffs.append((math.cos(a) * d, math.sin(a) * d, rng.uniform(0.17, 0.30),
                      rng.uniform(0, 0.22)))
    textures = [noise((size, size), (5, 5), seed + i, 3) for i in range(len(puffs))]
    f = FIRE
    ramp = np.array([f.flame[4], f.flame[3], f.flame[2], f.flame[1], f.flame[0], f.smoke[2],
                     f.smoke[1], f.smoke[0]])
    frames = []
    for i in range(count):
        t = 0.05 + 0.95 * i / (count - 1)
        out = np.zeros((size, size), np.int32)
        reach = size / 2 * (0.25 + 0.75 * (1 - (1 - t) ** 3))
        order = sorted(range(len(puffs)), key=lambda k: puffs[k][3])
        for k in reversed(order):
            px, py, r, late = puffs[k]
            life = (t - late) / (1 - late)
            if life <= 0:
                continue
            rise = 0.16 * size * life * life
            radius = size * r * (0.35 + 0.65 * min(1, life * 3.4))
            dx, dy = x - px * reach * 0.72, y - py * reach * 0.72 - rise
            d = np.hypot(dx, dy) / radius
            n = np.roll(textures[k], (int(i * 2.2), i), (0, 1))
            body = 1 - d + (n - 0.5) * 0.9
            hole = life * 1.25 - 0.42
            mask = body > max(0.06, hole)
            light = np.clip((dy - dx * 0.4) / radius, -1, 1)
            heat = life * 7.6 + d * 2.0 - (n - 0.5) * 3.2 - 0.8 - light * (0.4 + life)
            out[mask] = ramp[np.clip(heat, 0, 7).astype(int)][mask]
        frames.append(out)
    return frames


def flame(size=80):
    """What the leviathan breathes: a ball of fire that grows on its way"""
    out = []
    for i, s in enumerate((30, 44, 56, 66, 74, 80)):
        picture, edge = np.zeros((size, size), np.int32), (size - s) // 2
        picture[edge:edge + s, edge:edge + s] = explosion(s, seed=11)[2 + i]
        out.append(picture)
    return out


def flash(size=32):
    """Muzzle flash, 3 frames, pointing right"""
    f = FIRE
    x, y = grid((size, size))
    out = []
    for i, (length, width) in enumerate(((15, 6), (13, 4.5), (8, 3))):
        u = x + size / 2 - 1
        d = np.abs(y) / np.maximum(width * np.clip(1 - u / (2 * length), 0, 1), 0.01)
        star = np.abs(y) + np.abs(x + size / 2 - 5) * 2.2 < 11 - 3 * i
        shape = np.where((d < 1) | star, 1, 0)
        core = np.where((d < 0.5) & (u < 1.4 * length), 1, 0)
        out.append(np.where(core, f.shot[3], np.where(shape, f.shot[2 - (i == 2)], 0)))
    return out


def shots():
    """32x16: two frames of the normal shot, two of an enemy's, and a spark"""
    f = FIRE
    x, y = grid((16, 32))
    out = []
    for i in range(2):
        d = np.hypot((x - 4) / (11 if x is None else 1), y)
        body = (np.abs(y) < 3.2 * np.sqrt(np.clip(1 - ((x - 3) / (12 - i)) ** 2, 0, 1)))
        tail = (np.abs(y) < 1.6) & (x > -15 + 3 * i) & (x < 0)
        core = (np.abs(y) < 1.6) & (np.abs(x - 5) < 7)
        out.append(np.where(core, f.shot[3], np.where(body, f.shot[2], np.where(tail, f.shot[1], 0))))
    for i in range(2):
        r = np.hypot(x, y)
        ring = r < 6.6 - i * 0.6
        out.append(np.where(r < 2.4 + i * 0.7, f.flame[4], np.where(r < 4.4, f.hot[1],
                                                                   np.where(ring, f.hot[0], 0))))
    return out


def ball(size=32):
    """The charged shot: 4 frames of a ball with rays"""
    f = FIRE
    x, y = grid((size, size))
    r, a = np.hypot(x, y), np.arctan2(y, x)
    out = []
    for i in range(4):
        wave = 1.6 * np.sin(a * 5 + i * math.pi / 2) + 0.9 * np.sin(a * 3 - i * math.pi / 2)
        out.append(np.where(r < 6.0, f.shot[3], np.where(r < 9 + wave * 0.6, f.shot[2],
                   np.where(r < 11.6 + wave, f.shot[1], np.where(r < 13.0 + wave, f.shot[0], 0)))))
    return out


def ring(size=64, count=6):
    """A shock wave"""
    f = FIRE
    x, y = grid((size, size))
    r = np.hypot(x, y)
    out = []
    for i in range(count):
        t = (i + 1) / count
        outer = size / 2 * (1 - (1 - t) ** 2) - 0.5
        width = 9 * (1 - t) + 1.2
        band = (r < outer) & (r > outer - width)
        color = [f.shot[3], f.shot[3], f.shot[2], f.shot[2], f.shot[1], f.shot[0]][i]
        out.append(np.where(band, color, 0))
    return out


def smoke(size=32, count=6):
    f = FIRE
    x, y = grid((size, size))
    out = []
    for i in range(count):
        t = i / (count - 1)
        n = noise((size, size), (4, 4), 40 + i // 2, 2)
        d = np.hypot(x, y) / (size * (0.2 + 0.26 * t))
        body = 1 - d + (n - 0.5) * 0.8
        shade = np.clip(1.5 + (y - x * 0.4) / size * 4, 0, 2).astype(int)
        out.append(np.where(body > 0.12 + t * 0.42, np.array(f.smoke)[shade], 0))
    return out


def splash(size=(96, 80), count=11):
    """Jets of water that rise and fall apart. The bottom edge is the surface"""
    h, w = size
    ys, xs = np.mgrid[0:h, 0:w]
    x, y = xs + 0.5 - w / 2, h - ys - 0.5
    c = WATER.foam
    rng = np.random.default_rng(8)
    jets = [(a + rng.uniform(-3, 3), rng.uniform(0.85, 1.0) - abs(a) / 105, rng.uniform(0.9, 1.3))
            for a in np.linspace(-48, 48, 13)]
    out = []
    for i in range(count):
        t = (i + 0.7) / count * 1.12
        f = np.zeros(size, np.int32)
        # Drawn from the back (dark, wide) to the front (bright, thin)
        for layer, shrink in ((1, 1.0), (2, 0.72), (3, 0.42)):
            for a, v, wide in jets:
                for k in range(16):
                    s = t - 0.022 * k * (1 + 0.6 * t)
                    if s <= 0:
                        break
                    px = math.sin(math.radians(a)) * s * w * 0.62
                    py = h * 3.9 * v * s * (1 - s / 1.02) * 0.98
                    r = wide * (1.3 + 0.42 * k) * max(1.25 - 1.0 * t, 0.25) * shrink
                    if t > 0.62 and (k + int(a)) % 3 == 1:
                        continue        # Falls apart into drops
                    f[np.hypot(x - px, y - py) < r] = c[layer if k > 2 else min(layer + 1, 4)]
        base = np.abs(x) < w * (0.16 + 0.26 * t)
        f[base & (y < 4 * (1.1 - t))] = c[3]
        out.append(f)
    return out


def tiles():
    """16x16 pieces for the sprite batch: sparks, debris, scarf, rain drop, bubble"""
    f = FIRE
    x, y = grid((16, 16))
    r = np.hypot(x, y)
    diamond = np.abs(x) + np.abs(y)
    cross = np.minimum(np.abs(x) * 3 + np.abs(y), np.abs(y) * 3 + np.abs(x))
    return [np.where(cross < 3.5, f.flame[4], np.where(cross < 7, f.flame[3], 0)),
            np.where(diamond < 2.6, f.flame[4], np.where(diamond < 4.6, f.flame[2], 0)),
            np.where(r < 1.6, f.flame[3], np.where(r < 2.8, f.flame[1], 0)),
            np.where(cross < 3.5, f.shot[3], np.where(cross < 7, f.shot[2], 0)),
            np.where(diamond < 2.6, f.shot[3], np.where(diamond < 4.6, f.shot[1], 0))]


def make():
    save('explosion', sheet(explosion(), 7), FIRE)
    save('flame', sheet(flame()), FIRE)
    save('flash', sheet(flash()), FIRE)
    save('shots', sheet(shots()), FIRE)
    save('ball', sheet(ball()), FIRE)
    save('ring', sheet(ring()), FIRE)
    save('smoke', sheet(smoke()), FIRE)
    save('sparks', sheet(tiles()), FIRE)
    save('splash', sheet(splash()), WATER)


if __name__ == '__main__':
    make()
