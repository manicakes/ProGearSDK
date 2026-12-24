"""
street.py - Ninth Avenue: houses and the road before them, sky, train and pavement

Three drawings show parts of the street at night, with the light that falls out of its shops. This
joins them behind the pillars of the elevated line, and makes the houses above it dark.
"""

import numpy as np
from PIL import Image

from drawings import DRAWN, find_colors, spread, to_colors, without_specks
from pixels import ASSETS, Palette, save

HOUSES = 992                            # The rest of the street is the lot at the river
LENGTH = 1312
HEIGHT = 160
ROAD = 18                               # It begins above the last line of the houses
RAILS = 79                              # Here the train runs


def load(name):
    return np.array(Image.open(DRAWN / f'{name}.png').convert('RGBA'))


def picture(a, name, count=0):
    """For the high color mode. It looks calmer with one set of colors for all of it"""
    out = a.astype(np.uint8)
    out[out[..., 3] < 128] = 0
    if count:
        colors = find_colors([out], count)
        n = to_colors(out, colors)
        out[..., :3] = np.vstack([[0, 0, 0], colors])[without_specks(n, colors, 25)]
    Image.fromarray(out).save(ASSETS / f'{name}.png', optimize=True)


# === The houses ===

SKY = (34, 25, 61)


def without_sky(a, below=0):
    """The sky away, from the top on. Below the rails too, as far down as this line"""
    near = abs(a[..., :3].astype(int) - SKY).sum(-1) < 9
    seeds = [(0, x) for x in range(a.shape[1])]
    if below:
        near[below:] = False
        seeds += [(y, x) for y in range(RAILS, below) for x in range(116, a.shape[1])]
    out = a.copy()
    out[spread(near, seeds)] = 0
    return out


def like(band, other):
    """Moves the colors of a piece to those of another one"""
    s, t = band[..., 3] > 0, other[..., 3] > 0
    out = band.astype(float)
    for k in range(3):
        a, b = out[..., k][s], other[..., k][t].astype(float)
        out[..., k] = np.clip((out[..., k] - a.mean()) / a.std() * b.std() + b.mean(), 0, 255)
    out[..., 3] = band[..., 3]
    return out.astype(np.uint8)


# Light of other colors than the drawing has: x, y, to x, y, and from dark to bright
COLD = (14, 18, 40), (40, 92, 124), (96, 176, 196), (206, 246, 244)
GREEN = (10, 26, 30), (24, 92, 64), (76, 168, 100), (214, 240, 190)
RED = (30, 12, 28), (132, 28, 44), (214, 60, 60), (252, 200, 160)
PINK = (40, 14, 48), (150, 34, 104), (240, 84, 156), (255, 190, 220)
TINTS = [((297, 98, 347, 150), COLD), ((19, 98, 53, 122), GREEN), ((66, 111, 107, 122), RED),
         ((224, 98, 254, 111), PINK)]


def tinted(a):
    """Not every shop has the same lamps"""
    out = a.copy()
    for (x0, y0, x1, y1), ramp in TINTS:
        part = out[y0:y1, x0:x1]
        c = part[..., :3].astype(int)
        warm = c[..., 0] > c[..., 2] * 1.12
        light = (c * (.35, .45, .2)).sum(-1)
        for k in range(3):
            part[..., k][warm] = np.interp(light, (20, 90, 160, 235), [r[k] for r in ramp])[warm]
    return out


PILLARS = (8, 20), (106, 116), (198, 208), (287, 297), (396, 407), (490, 502)


def iron(a, other):
    """The rails and their pillars are green everywhere"""
    a[RAILS:100] = like(a[RAILS:100], other[80:90, 320:380])
    for x0, x1 in PILLARS:
        a[100:150, x0:x1] = like(a[100:150, x0:x1], other[100:150, 8:17])
    return a


def joined():
    """Three drawings that meet behind pillars, below one railway"""
    b = without_sky(load('street_b'))
    a = tinted(iron(without_sky(load('street_a')), b))
    c = without_sky(load('street_c'), 104)
    out = np.zeros((HEIGHT, LENGTH, 4), np.uint8)
    out[:, :494] = a[:, :494]
    out[:, 494:986] = b[:, 8:500]
    out[:, 986:] = c[:, 116:116 + LENGTH - 986]
    out[66:RAILS, 986:] = 0
    deck = a[RAILS:98, 20:470]
    out[RAILS:98, 986:] = np.concatenate([deck, deck], 1)[:, 60:60 + LENGTH - 986]
    out[98:100, 986:] = (10, 9, 14, 255)
    out[100:152, 1152:1166] = b[100:152, 4:18]  # One more pillar in front
    out[152:160] = np.tile(a[152:160, 100:228], (1, 11, 1))[:, :LENGTH]
    return out


BILLBOARD = 402, 34, 494, 73
WALLS = 48                              # Colors above the railway, and in the rest of the street
SHOPS = 64


def unlit(a):
    """The walls above the railway. Not the windows with somebody at home, and the billboard"""
    c = a[..., :3].astype(int)
    out = (c[..., 0] <= 200) | (c[..., 1] <= 140) | (c[..., 0] - c[..., 2] <= 70)
    x0, y0, x1, y1 = BILLBOARD
    out[y0:y1, x0:x1] = False
    out[RAILS:] = False
    return out & (a[..., 3] > 0)


def night(colors):
    """The shops are what one should look at, so the houses above them are dark, and a little blue
    from the sky. A curve and not a factor, or nobody would see the bricks any more"""
    return 255 * (np.array(colors) / 255)**1.3 * (.62, .60, .80)


NIGHT = np.array((44, 37, 62))
GLOW = (.05, .16), (.20, .55), (.42, 1.0)  # From this light of a shop on, so much of it


def road(a):
    """The road at the feet of the houses, with the light that falls out of the shops. It belongs to
    their picture and moves with it, so it needs no sprites of its own"""
    asphalt = pavement()[:ROAD] / 100
    for x0, x1 in GRATES:
        asphalt[13:, x0:x1] = asphalt[13:, 2 * x0 - x1:x0]
    asphalt = np.concatenate([asphalt] * 2, 1)[:, :LENGTH]
    shop = a[104:150, :, :3].astype(float) / 255
    shop = np.where(shop.max(-1, keepdims=True) > .5, shop, 0).mean(0)
    near = np.exp(-(np.arange(-40, 41) / 16.)**2)
    shop = np.dstack([np.convolve(shop[:, k], near / near.sum(), 'same') for k in range(3)])[0]
    light = shop.max(-1)
    color = (shop / np.maximum(light, .01)[:, None])**1.6
    out = np.zeros((ROAD, LENGTH, 3))
    for y in range(ROAD):
        falls = light * (1 - y / 26)
        steps = np.zeros(LENGTH)
        for start, much in GLOW:
            steps[falls > start] = much
        out[y] = asphalt[y] * (NIGHT * (1 - .7 * steps[:, None]) + 118 * steps[:, None] * color)
    return np.dstack([np.clip(out, 0, 255), np.full(out.shape[:2], 255)]).astype(np.uint8)


def houses():
    a = joined()
    dark = unlit(a)
    for where, count in ((dark, WALLS), (~dark, SHOPS)):
        part = a * where[..., None]
        colors = find_colors([part], count)
        n = to_colors(part, colors)[where]
        a[where, :3] = np.vstack([[0, 0, 0], night(colors) if count == WALLS else colors])[n]
    # Nothing shines through below the rails
    low = a[RAILS + 2:]
    low[:, :HOUSES][low[:, :HOUSES, 3] < 128] = (17, 14, 36, 255)
    below = road(a)                     # In colors that the houses have already
    colors = np.unique(a[a[..., 3] == 255][:, :3], axis=0)
    below[..., :3] = np.vstack([[0, 0, 0], colors])[to_colors(below, colors)]
    a = np.concatenate([a[:HEIGHT + 16 - ROAD], below])
    picture(a[:, :HOUSES], 'block')
    # From the rails on. Nothing is above them, and a row of empty tiles costs as many sprites
    # as any other, on the lines where the train passes
    picture(a[RAILS + 1:, HOUSES:], 'lot')


# === The sky ===

MOON = (253, 26, 16)                    # Middle and radius in the drawing
MOON_X, MOON_Y = 352, 62                # Where it can be seen above the houses


def low_moon(a):
    """The game shows only the lower half of the sky, so the moon has to come down, behind the
    towers"""
    x, y, r = MOON
    out = a.copy()
    v, u = np.mgrid[0:a.shape[0], 0:a.shape[1]]
    light = a[..., :3].astype(int).sum(-1)
    # Where it was, each line gets the sky that is left and right of it. Not the spire before it
    old = (np.hypot(u - x, v - y) < r + 2) & ((light > 250) | (v < y + r - 3))
    for row in np.flatnonzero(old.any(1)):
        xs = np.flatnonzero(old[row])
        out[row, xs] = a[row, np.where(xs < x, x - r - 4, x + r + 4)]
    # The towers have a dark edge, and the sky ends at the first one in each column. Lit windows
    # and light walls further down are no sky, or the moon would shine through the towers
    open_sky = np.logical_and.accumulate((light > 150) | (v < MOON_Y - r - 2), 0)
    # Notches in a roof would be bright now, so those of up to four pixels are closed
    roof = open_sky.sum(0)
    near = [np.roll(roof, k) for k in range(-2, 3)]
    low = np.min(near, 0)
    level = np.max([np.roll(low, k) for k in range(-2, 3)], 0)
    far = np.hypot(u - MOON_X, v - MOON_Y)
    out[open_sky & (v >= level) & (far < r + 2)] = (8, 6, 28, 255)
    open_sky &= v < level

    moon = np.roll(a, (MOON_Y - y, MOON_X - x), (0, 1))
    clean = moon[..., 0] > 220          # At its edge are pixels that are half old sky
    put_there = open_sky & ((far < r - 4) | (far < r + 1.5) & clean)
    out[put_there] = moon[put_there]
    return out


def sky():
    a = low_moon(load('sky')).astype(float)
    y = np.arange(a.shape[0])[:, None, None] / a.shape[0]
    rgb = a[..., :3]
    dark = rgb * (np.array((.62, .52, .86)) * (1 - y) + np.array((.60, .46, .66)) * y)
    bright = rgb.min(-1) > 120          # The moon, and lit windows
    yellow = (rgb[..., 0] > 170) & (rgb[..., 1] > 130) & (y[..., 0] > 0.5) & (rgb[..., 2] < 190)
    keep = bright | yellow & (rgb[..., 1] > rgb[..., 0] * 0.72)
    dark[keep] = rgb[keep]
    a[..., :3] = dark
    # The rails hide what is further down, and a line of the picture can not have many sprites
    picture(a[:112], 'skyline', 48)


def flat(name, a, colors=None, count=15, clean=True):
    """A picture with one palette of its own"""
    colors = np.array(find_colors([a], count) if colors is None else colors)
    p = Palette.of(name, colors)
    n = to_colors(a, colors)
    save(name, without_specks(n, colors) if clean else n, p)
    return p


def clouds():
    a = load('clouds')
    a[..., :3] = a[..., :3] * np.array((.62, .56, .78))
    flat('clouds', a)


# === The train. Its first car is at the right ===

def train():
    a, b = load('train_a'), load('train_b')
    cars = [a[:, 0:159], a[:, 159:320], b[:, 20:160], a[:, 0:159], b[:, 160:301]]
    out = np.zeros((48, 800, 4))
    x = 800
    for car in reversed(cars):
        w = car.shape[1]
        x -= w
        low = np.nonzero(car[..., 3].any(1))[0][-1]
        part = out[:, x:x + w]
        moved = np.roll(car, 46 - low, 0)
        part[moved[..., 3] > 0] = moved[moved[..., 3] > 0]
    rgb = out[..., :3]
    lit = (rgb[..., 0] > 200) & (rgb[..., 1] > 170) & (rgb[..., 2] < 170)
    dark = rgb * np.array((.56, .55, .78))
    dark[lit] = rgb[lit] * np.array((1.04, 1.02, .95))
    rgb[:] = np.clip(dark, 0, 255)
    # The light falls out of the windows, down on the graffiti
    glow = lit.astype(float)
    for r in range(1, 9):
        glow = np.maximum(glow, np.roll(lit, r, 0) * (1 - r / 9))
    warm = 1 + 0.55 * glow[..., None] * ~lit[..., None]
    rgb[:] = np.clip(rgb * warm, 0, 255)
    out = np.roll(out, -7, 0)           # 40 lines high, from its roof to its wheels
    out[40:] = 0
    picture(out, 'train', 48)


# === The pavement. The game lights it, so there is no light in it, and the colors are bright ===

def seam(a, b):
    """Two strips that show the same place: a crooked cut where they differ least"""
    cost = abs(a[..., :3].astype(float) - b[..., :3]).sum(-1)
    total = cost.copy()
    h, w = cost.shape
    for y in range(1, h):
        p = np.pad(total[y - 1], 1, constant_values=1e9)
        total[y] += np.minimum(np.minimum(p[:-2], p[1:-1]), p[2:])
    x = int(total[-1].argmin())
    out = b.copy()
    for y in range(h - 1, -1, -1):
        out[y, :x] = a[y, :x]
        if y:
            left = max(x - 1, 0)
            x = left + int(total[y - 1, left:x + 2].argmin())
    return out


OVERLAP = 16


GRATES = (150, 192), (730, 772)         # At the edge of the pavement


def pavement():
    """Two drawings that meet at crooked lines, and so go on forever. The road is at the top"""
    a, b = load('ground_a')[8:106], load('ground_b')
    b = np.concatenate([b[:1], b[:97]])
    both = []
    for p in (a, b):
        rgb = p[..., :3].astype(float)
        mean = rgb[30:].mean((0, 1))
        both.append(np.clip(rgb * (np.array((204, 202, 204)) / mean), 0, 255))
    a, b = both
    o = OVERLAP
    return np.concatenate([a[:, o:-o], seam(a[:, -o:], b[:, :o]), b[:, o:-o],
                           seam(b[:, -o:], a[:, :o])], 1)


def ground():
    whole = pavement()
    for x0, x1 in GRATES:               # Their upper edge was on the road
        whole[ROAD:ROAD + 2, x0:x1] = whole[ROAD - 2:ROAD, x0:x1]
    whole = whole[ROAD:]
    h, w = whole.shape[:2]
    whole = np.dstack([whole, np.full((h, w), 255)]).astype(np.uint8)
    p = flat('ground', whole, clean=False)  # Concrete has a grain
    wide, length, rows = w // 16, 160, h // 16
    data = ',\n'.join(','.join(str(y * wide + x % wide + 1) for x in range(length))
                      for y in range(rows))
    (ASSETS / 'ground.tmx').write_text(f'''<?xml version="1.0" encoding="UTF-8"?>
<map version="1.10" orientation="orthogonal" width="{length}" height="{rows}" tilewidth="16" tileheight="16">
 <tileset firstgid="1" name="ground" tilewidth="16" tileheight="16" tilecount="{wide * rows}" columns="{wide}">
  <image source="ground.png" width="{w}" height="{h}"/>
 </tileset>
 <layer id="1" name="ground" width="{length}" height="{rows}">
  <data encoding="csv">
{data}
</data>
 </layer>
</map>
''')
    return p


def make():
    ASSETS.mkdir(exist_ok=True)
    houses()
    sky()
    clouds()
    train()
    ground()


if __name__ == '__main__':
    make()
