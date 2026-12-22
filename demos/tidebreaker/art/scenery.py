"""scenery.py - What passes behind the train: clouds, the city, the sea"""

import math

import numpy as np

from pixels import Palette, majority, noise, save, sheet, steps

CLOUD = Palette('cloud', tone='482858 703868 a04870 d86870 f89878 ffc890 fff0c0')
CLOUD_FAR = Palette('cloud_far', tone='602c60 88406c b45870 dc7c74 f8a880')
CITY_FAR = Palette('city_far', tone='6c3464 582c60 482858', window='e88060')
CITY = Palette('city',
               wall='1c1438 281c48 38245c 503070',
               edge='c85870 f89068',
               window='f8c860 fff0b0 60c8e8 2c4878',
               neon='f03878 40e8d8')
SEA = Palette('sea', tone='201848 2c2460 40347c 604890 9c6098 e08888 ffc898')
SUN = Palette('sun', tone='f87840 f8a048 f8c860 fff098 ffffe0', glint='f8a878')
MOON = Palette('moon', tone='7890c0 a8bce0 d8e4f8 f8f8ff', halo='303c70')


def puffs(size, seeds, palette, seed, light=(0.55, 0.5, 0.66), flat=6):
    """Clouds made of balls. They repeat to the left and right"""
    h, w = size
    rng = np.random.default_rng(seed)
    ys, xs = np.mgrid[0:h, 0:w]
    height = np.full(size, -1.0)
    normal = np.zeros((*size, 3))
    for cx, width, tall in seeds:
        base = h - flat
        for _ in range(int(width / 2.6)):
            u = rng.uniform(-1, 1)
            top = tall * (1 - abs(u) ** 1.8)
            r = rng.uniform(0.35, 1.0) * max(top * 0.62, 4)
            x0, y0 = cx + u * width / 2, base - rng.uniform(0, max(top - r, 0)) - r * 0.35
            z0 = rng.uniform(0, 7)
            dx = (xs - x0 + w / 2) % w - w / 2
            dy = ys - y0
            d2 = r * r - dx * dx - dy * dy
            mask = d2 > 0
            z = np.where(mask, np.sqrt(np.maximum(d2, 0)) + z0, -1)
            upper = z > height
            height = np.where(upper, z, height)
            for i, v in enumerate((dx / r, -dy / r, np.sqrt(np.maximum(d2, 0)) / r)):
                normal[..., i] = np.where(upper, v, normal[..., i])
    light = np.array(light) / np.linalg.norm(light)
    n = noise(size, (h // 8, w // 8), seed, 3, (False, True))
    shade = normal @ light + (n - 0.5) * 0.5 - np.clip((ys - (h - flat - 9)) / 14, 0, 1) * 0.55
    count = len(palette.tone)
    out = steps(shade, np.linspace(-0.12, 0.92, count - 1), palette.tone)
    body = (height > 0) & (ys < h - flat + (n - 0.5) * 7)
    return np.where(body, majority(out, 2), 0)


def clouds():
    near = puffs((80, 512), [(70, 150, 62), (214, 96, 34), (330, 170, 70), (462, 90, 40)], CLOUD, 4)
    far = puffs((48, 512), [(40, 120, 26), (150, 110, 34), (262, 90, 20), (365, 140, 38),
                            (478, 80, 22)], CLOUD_FAR, 11)
    save('cloud_near', near, CLOUD)
    save('cloud_far', far, CLOUD_FAR)


def city_far():
    h, w = 64, 512
    rng = np.random.default_rng(3)
    out = np.zeros((h, w), np.int32)
    c = CITY_FAR
    for layer, (count, low, high) in enumerate(((46, 18, 46), (40, 12, 34), (30, 8, 22))):
        for _ in range(count):
            x, wide = int(rng.integers(0, w)), int(rng.integers(7, 22))
            middle = 0.55 + 0.45 * math.cos((x / w * 2 - 0.9) * math.pi)
            tall = int(low + (high - low) * rng.random() * middle + 4)
            xs = np.arange(x, x + wide) % w
            out[h - tall:, xs] = c.tone[layer]
            if rng.random() < 0.4:
                out[h - tall - int(rng.integers(3, 9)):h - tall, (x + wide // 2) % w] = c.tone[layer]
            if rng.random() < 0.4 and wide > 10:
                out[h - tall - 3:h - tall, xs[3:-3]] = c.tone[layer]
            for wy in range(h - tall + 3, h - 3, 4):
                for wx in range(2, wide - 2, 3):
                    if rng.random() < 0.16:
                        out[wy, (x + wx) % w] = c.window[0]
    save('city_far', out, c)


def tower(out, x, wide, tall, rng, c):
    """The sunny side is on the right. A narrow side wall gives it depth"""
    h, w = out.shape
    top = h - tall
    side = max(4, wide // 4)
    front = wide - side

    def box(x0, x1, y0, y1, color):
        out[y0:y1, np.arange(x + x0, x + x1) % w] = color

    box(0, front, top, h, c.wall[1])
    box(front, wide, top, h, c.wall[2])
    box(wide - 1, wide, top, h, c.edge[0])
    box(0, wide, top, top + 1, c.wall[3])
    box(front, wide, top, top + 1, c.edge[1])
    style = rng.integers(0, 4)
    if style == 0:          # Rows of windows
        for wy in range(top + 5, h - 4, 5):
            for wx in range(3, front - 3, 4):
                r = rng.random()
                if r < 0.42:
                    color = c.window[0] if r < 0.3 else c.window[1] if r < 0.34 else c.window[2]
                    box(wx, wx + 2, wy, wy + 2, color)
                else:
                    box(wx, wx + 2, wy, wy + 2, c.wall[0])
    elif style == 1:        # Bands of glass
        for wy in range(top + 6, h - 4, 7):
            box(2, front - 2, wy, wy + 3, c.window[3])
            for wx in range(2, front - 3, 6):
                if rng.random() < 0.35:
                    box(wx, wx + 5, wy, wy + 3, c.window[0])
    elif style == 2:        # Upright strips
        for wx in range(3, front - 2, 5):
            box(wx, wx + 2, top + 5, h, c.wall[0])
            for wy in range(top + 6, h - 6, 3):
                if rng.random() < 0.3:
                    box(wx, wx + 2, wy, wy + 2, c.window[int(rng.integers(0, 3))])
    else:                   # Office floors
        for wy in range(top + 4, h - 3, 4):
            r = rng.random()
            if r < 0.5:
                a = int(rng.integers(2, max(front // 2, 3)))
                box(a, min(a + int(rng.integers(4, front)), front - 2), wy, wy + 1,
                    c.window[0 if r < 0.35 else 2])
    for wy in range(top + 5, h - 4, 6):     # Side wall in the sun
        box(front + 1, wide - 1, wy, wy + 1, c.wall[3])
    # Roof
    r = rng.random()
    if r < 0.35:
        a = front // 2
        tip = top - int(rng.integers(8, 20))
        box(a, a + 1, tip, top, c.wall[3])
        box(a - 1, a + 2, tip + 5, tip + 6, c.wall[3])
        box(a, a + 1, tip, tip + 1, c.neon[0])
    elif r < 0.65:
        box(3, wide - 4, top - 5, top, c.wall[1])
        box(wide - 6, wide - 4, top - 5, top, c.edge[0])
        box(3, wide - 4, top - 5, top - 4, c.wall[3])
    if rng.random() < 0.3 and tall > 50 and wide > 20:     # Neon sign
        color = c.neon[int(rng.integers(0, 2))]
        a = int(rng.integers(3, front - 8))
        y0 = top + 10
        box(a - 1, a + 7, y0 - 1, y0 + 29, c.wall[0])
        for k in range(4):
            y1 = y0 + 1 + k * 7
            pattern = rng.integers(0, 2, (5, 3))
            for py in range(5):
                for px in range(3):
                    if pattern[py, px] or px == 1:
                        box(a + px * 2, a + px * 2 + 2, y1 + py, y1 + py + 1, color)


def city():
    h, w = 112, 512
    rng = np.random.default_rng(21)
    out = np.zeros((h, w), np.int32)
    x = 0
    places = []
    while x < w - 14:
        wide = int(rng.integers(20, 46))
        group = 0.5 + 0.5 * math.sin(x / w * 4 * math.pi + 1)
        places.append((x, wide, int(16 + 64 * group * rng.uniform(0.55, 1) + rng.integers(0, 14))))
        x += wide + int(rng.integers(-6, 5)) + (int(rng.integers(8, 34)) if group < 0.25 else 0)
    for i in list(range(0, len(places), 2)) + list(range(1, len(places), 2)):
        tower(out, *places[i], rng, CITY)
    out[h - 3:] = np.where(out[h - 3:] > 0, CITY.wall[0], 0)
    out[h - 2:] = CITY.wall[0]
    save('city', out, CITY)


def sea():
    """512x80, repeats sideways. The waves get larger towards the bottom, so that each line
    can scroll at the speed of its distance"""
    h, w = 80, 512
    c = SEA
    values = np.zeros((h, w))
    octave = [noise((512, w), (512 // 4, cells), 50 + i, 2, (True, True), 0.45)
              for i, cells in enumerate((128, 64, 32, 16, 8))]
    for r in range(h):
        z = 900 / (r + 5)
        length = 3.5 + r * 0.62
        k = np.clip(math.log2(length / 4), 0, 3.999)
        a, f = int(k), k - int(k)
        v = int(z * 2.2) % 512
        values[r] = octave[a][v] * (1 - f) + octave[a + 1][v] * f
    # Smooth over a few lines further down, where waves are tall
    for r in range(h - 1, 24, -1):
        values[r] = 0.55 * values[r] + 0.45 * values[r - 1]
    values = (values - values.mean(1, keepdims=True)) / values.std(1, keepdims=True)
    depth = np.linspace(0, 1, h)[:, None]
    out = steps(values + 0.35 - depth * 0.7, [-0.75, 0.1, 0.8, 1.35, 1.9, 2.5], c.tone)
    out[:2] = np.array(c.tone)[np.clip(3 + (values[:2] > 0.4) + (values[:2] > 1.3), 0, 6)]
    save('sea', majority(out), c)


def sun():
    size = 80
    ys, xs = np.mgrid[0:size, 0:size]
    r = np.hypot(xs + 0.5 - size / 2, ys + 0.5 - size / 2)
    t = SUN.tone
    disc = steps(ys / size, [0.3, 0.48, 0.64, 0.8], [t[4], t[3], t[2], t[1], t[0]])
    out = np.where(r < 34, disc, 0)
    out = np.where((r >= 34) & (r < 35.5), t[1], out)
    save('sun', out, SUN)


def moon():
    size = 48
    ys, xs = np.mgrid[0:size, 0:size]
    x, y = xs + 0.5 - size / 2, size / 2 - ys - 0.5
    r = np.hypot(x, y)
    c = MOON.tone
    light = (x * -0.35 + y * 0.45) / 17 + 0.62
    out = np.where(r < 17, steps(light, [0.05, 0.3, 0.72], c), 0)
    for cx, cy, cr in ((-5, 5, 4.4), (5, 7, 2.6), (3, -4, 5), (-8, -5, 2.4), (10, -1, 2.2)):
        d = np.hypot(x - cx, y - cy)
        rim = np.hypot(x - cx - 0.8, y - cy + 0.8)
        out = np.where((d < cr) & (r < 16), c[1], out)
        out = np.where((d >= cr) & (rim < cr) & (r < 16), c[3], out)
    out = np.where((r >= 17) & (r < 18), MOON.halo[0], out)
    save('moon', out, MOON)


def make():
    clouds()
    city_far()
    city()
    sea()
    sun()
    moon()


if __name__ == '__main__':
    make()
