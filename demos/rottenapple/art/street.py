"""
street.py - Ninth Avenue: houses, sky, train and pavement

The drawings show parts of the street by day. This joins them behind the pillars of the elevated
line and lets the night fall: everything gets dark and blue, and pools of light surround whatever
shines, in its own color.
"""

import numpy as np
from PIL import Image

from drawings import DRAWN, find_colors, spread, to_colors
from pixels import ASSETS, Palette, save

HOUSES = 992                            # The rest of the street is the lot at the river
LENGTH = 1312
HEIGHT = 160
RAILS = 79                              # Here the train runs


def load(name):
    return np.array(Image.open(DRAWN / f'{name}.png').convert('RGBA'))


def picture(a, name):
    out = a.astype(np.uint8)
    out[out[..., 3] < 128] = 0
    Image.fromarray(out).save(ASSETS / f'{name}.png', optimize=True)


# === The houses ===

def without_sky(a, color, below=()):
    """The light sky away, from the top on, and what is seen of it below the rails"""
    near = abs(a[..., :3].astype(int) - np.array(color)).sum(-1) < 60
    out = a.copy()
    out[spread(near, [(0, x) for x in range(a.shape[1])] + list(below))] = 0
    solid = out[..., 3] > 0
    rim = solid & ~(np.roll(solid, 1, 0) & np.roll(solid, -1, 0) & np.roll(solid, 1, 1) &
                    np.roll(solid, -1, 1))
    c = out.astype(int)
    out[rim & (c[..., 2] > c[..., 0] + 40) & (c[..., 2] > 120)] = 0
    return out


def as_colored(band, like):
    """Moves the colors of a strip to those of another one"""
    s, t = band[..., 3] > 0, like[..., 3] > 0
    out = band.astype(float)
    for k in range(3):
        a, b = out[..., k][s], like[..., k][t]
        out[..., k] = np.clip((out[..., k] - a.mean()) / a.std() * b.std() + b.mean(), 0, 255)
    out[..., 3] = band[..., 3]
    return out.astype(np.uint8)


def joined():
    """Three drawings that meet behind pillars, below one railway"""
    day = (147, 205, 233)
    a = without_sky(load('street_a'), day)
    b = load('street_b')
    c = without_sky(load('street_c'), (147, 210, 243),
                    [(y, x) for y in range(86, 140) for x in range(116, 512)])
    out = np.zeros((HEIGHT, LENGTH, 4), np.uint8)
    out[:, :494] = a[:, :494]
    out[:, 494:986] = b[:, 8:500]
    out[:, 986:] = c[:, 116:116 + LENGTH - 986]
    girder = b[80:90, 20:480]
    out[RAILS:100, :494] = as_colored(a[RAILS:100, :494], girder)
    out[66:RAILS, 986:] = 0
    deck = as_colored(a[RAILS:100, 20:470], girder)
    out[RAILS:100, 986:] = np.concatenate([deck, deck], 1)[:, 60:60 + LENGTH - 986]
    out[152:160] = np.tile(a[152:160, 100:228], (1, 11, 1))[:, :LENGTH]
    hole = out[147:152, :, 3] == 0
    out[147:152][hole] = a[147:152, 300:301].repeat(LENGTH, 1)[hole]
    # The sky behind the billboard and the wreck
    x, y = np.arange(LENGTH), np.arange(HEIGHT)[:, None]
    light = abs(out[..., :3].astype(int) - (150, 210, 240)).sum(-1) < 90
    out[light & (y < 112) & ((x > 400) & (x < 496) | (x > 986))] = 0
    return out


WARM, PINK, CYAN = (1.0, .66, .28), (.95, .25, .6), (.2, .7, .95)
GREEN, GOLD = (.35, .95, .45), (1.05, .8, .3)

# x, y, radius and color
LAMPS = [
    # Deli, 418, pawn shop, bar, laundry, TV repairs, and the billboard of the Landlord
    (40, 104, 30, GREEN), (34, 128, 34, WARM), (88, 104, 26, WARM), (80, 130, 36, WARM),
    (157, 104, 52, GOLD), (150, 128, 44, WARM), (239, 104, 44, PINK), (232, 124, 40, WARM),
    (320, 104, 38, CYAN), (322, 132, 44, CYAN), (371, 104, 30, WARM), (375, 130, 30, PINK),
    (33, 60, 20, WARM), (98, 60, 20, WARM), (340, 60, 20, WARM), (373, 60, 20, WARM),
    (448, 30, 56, (.75, .7, .6)), (448, 70, 40, (.3, .28, .2)),
    # Hotel, pizza, arcade, keys, liquors
    (549, 102, 60, (1.0, .25, .35)), (549, 140, 44, (.6, .15, .25)), (652, 100, 46, WARM),
    (652, 132, 44, WARM), (747, 104, 56, (.25, .65, 1.0)), (747, 134, 54, (.45, .4, 1.0)),
    (837, 106, 36, (1.0, .5, .2)), (925, 104, 60, (1.0, .4, .25)), (925, 134, 58, (1.0, .65, .25)),
    # The lot: somebody made a fire
    (1040, 140, 46, (1.1, .5, .15)), (1150, 96, 50, (.35, .7, .8)), (1260, 96, 50, (.9, .5, .2)),
    (1100, 128, 34, PINK), (1220, 128, 34, CYAN),
]
LAMPS += [(x, y, r, (.9, .6, .3)) for x, y, r in (
    (618, 40, 24), (676, 40, 26), (795, 40, 24), (845, 42, 22), (871, 40, 24), (912, 48, 20),
    (967, 49, 20), (871, 70, 22), (842, 70, 18))]

# What shines by itself: letters and windows, from x, y to x, y, and how light it is by day
GLOWS = [
    ((24, 99, 54, 111), (150, 255, 170), 150, 0), ((76, 99, 99, 111), (255, 220, 140), 150, 0),
    ((121, 98, 194, 112), (255, 200, 80), 150, 0), ((225, 98, 253, 111), (255, 130, 200), 150, 0),
    ((299, 98, 341, 111), (130, 240, 255), 150, 0), ((362, 98, 384, 111), (255, 200, 130), 150, 0),
    ((22, 52, 40, 68), (255, 215, 120), 190, 60), ((90, 52, 105, 70), (255, 215, 120), 190, 60),
    ((332, 50, 348, 70), (255, 215, 120), 190, 60), ((364, 50, 380, 70), (255, 215, 120), 190, 60),
]
# These rooms are lit
ROOMS = [((18, 120, 52, 147), (1.5, 1.25, .8)), ((66, 120, 108, 147), (1.5, 1.25, .8)),
         ((212, 115, 254, 140), (1.45, 1.0, .9)), ((295, 124, 350, 147), (1.1, 1.45, 1.6))]
# The windows of the houses in the middle, which shine as they are
WINDOWS = [(596, 24, 692, 54), (788, 32, 803, 50), (838, 32, 853, 50), (864, 32, 879, 50),
           (840, 60, 853, 78), (864, 60, 879, 78), (902, 38, 922, 60), (958, 38, 976, 60)]


def night(a):
    h, w = a.shape[:2]
    y, x = np.mgrid[0:h, 0:w]
    rgb = a[..., :3].astype(float)
    # The drawing in the middle was dark already, but not as dark
    ramp = np.clip((x - 488) / 12, 0, 1) * (1 - np.clip((x - 980) / 12, 0, 1))
    light = (np.array((.36, .36, .60)) * (1 - ramp)[..., None] +
             np.array((.46, .44, .66)) * ramp[..., None])
    for cx, cy, r, color in LAMPS:
        near = np.clip(1 - np.hypot(x - cx, (y - cy) * 1.15) / r, 0, 1)**1.5
        light = light + near[..., None] * np.array(color)
    gray = rgb.mean(-1, keepdims=True)
    out = (gray + (rgb - gray) * 1.12) * np.clip(light, 0, 1.3)

    top, low = rgb.max(-1), rgb.min(-1)
    for (x0, y0, x1, y1), color, least, strong in GLOWS:
        shines = np.zeros((h, w), bool)
        part = np.s_[y0:y1, x0:x1]
        shines[part] = (top[part] > least) & ((top - low)[part] >= strong)
        out[shines] = rgb[shines] / 255 * np.array(color) * 1.08
    own = np.zeros((h, w), bool)
    for x0, y0, x1, y1 in WINDOWS:
        own[y0:y1, x0:x1] = True
    own &= (rgb[..., 0] > rgb[..., 2] * 1.1) & (top > 165) & (rgb[..., 1] > rgb[..., 0] * 0.62)
    own[86:148, 498:984] = (top > 185)[86:148, 498:984]
    out[own] = rgb[own] * 1.04
    for (x0, y0, x1, y1), color in ROOMS:
        out[y0:y1, x0:x1] *= np.array(color)
    return np.dstack([np.clip(out, 0, 255), a[..., 3]])


def houses():
    a = night(joined())
    # Nothing shines through below the rails
    low = a[RAILS + 2:]
    low[low[..., 3] < 128] = (17, 14, 36, 255)
    picture(a[:, :HOUSES], 'block')
    # From the rails on. Nothing is above them, and a row of empty tiles costs as many sprites
    # as any other, on the lines where the train passes
    picture(a[RAILS + 1:, HOUSES:], 'lot')


# === The sky ===

MOON = (253, 26, 16)                    # Middle and radius in the drawing
MOON_X, MOON_Y = 352, 76                # Where it can be seen above the houses


def low_moon(a):
    """The game shows only the lower half of the sky, so the moon has to come down, behind the
    towers"""
    x, y, r = MOON
    out = a.copy()
    v, u = np.mgrid[0:a.shape[0], 0:a.shape[1]]
    old = np.hypot(u - x, v - y) < r + 1.5
    out[old] = np.roll(a, 48, 1)[old]
    new = np.hypot(u - MOON_X, v - MOON_Y) < r + 1.5
    light = a[..., :3].astype(int).sum(-1) > 150    # Towers are darker than the sky
    moon = np.roll(a, (MOON_Y - y, MOON_X - x), (0, 1))
    put_there = new & light & (moon[..., :3].astype(int).sum(-1) > 420)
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
    picture(a[:112], 'skyline')


def flat(name, a, colors=None, count=15):
    """A picture with one palette of its own"""
    colors = find_colors([a], count) if colors is None else colors
    p = Palette.of(name, colors)
    save(name, to_colors(a, np.array(colors)), p)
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
    picture(np.roll(out, -7, 0), 'train')  # 40 lines high, from its roof to its wheels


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


def ground():
    a, b = load('ground_a')[8:104], load('ground_b')
    b = np.concatenate([b[:1], b[:95]])
    both = []
    for p in (a, b):
        rgb = p[..., :3].astype(float)
        mean = rgb[30:].mean((0, 1))
        both.append(np.clip(rgb * (np.array((172, 170, 172)) / mean), 0, 255))
    a, b = both
    o = OVERLAP
    whole = np.concatenate([a[:, o:-o], seam(a[:, -o:], b[:, :o]), b[:, o:-o],
                            seam(b[:, -o:], a[:, :o])], 1)
    h, w = whole.shape[:2]
    whole = np.dstack([whole, np.full((h, w), 255)]).astype(np.uint8)
    p = flat('ground', whole)
    wide, length = w // 16, 160
    data = ',\n'.join(','.join(str(y * wide + x % wide + 1) for x in range(length))
                      for y in range(6))
    (ASSETS / 'ground.tmx').write_text(f'''<?xml version="1.0" encoding="UTF-8"?>
<map version="1.10" orientation="orthogonal" width="{length}" height="6" tilewidth="16" tileheight="16">
 <tileset firstgid="1" name="ground" tilewidth="16" tileheight="16" tilecount="{wide * 6}" columns="{wide}">
  <image source="ground.png" width="{w}" height="96"/>
 </tileset>
 <layer id="1" name="ground" width="{length}" height="6">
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
