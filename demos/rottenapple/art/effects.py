"""
effects.py - Impacts, dust, fire, steam, food and neon signs
"""

import numpy as np

from drawings import find_colors, to_colors, whole, without_specks
from pixels import Palette, save, sheet
from things import dimmed, flat, standing


# Four kinds of puffs: how far to the side, how large, and the balls that they are made of, each
# with its place and size in parts of the size of the puff
PUFFS = [(-.7, 1.0, ((-.45, .10, .75), (.40, -.15, .85), (.05, .40, .65))),
         (.8, .75, ((.35, .20, .80), (-.40, -.10, .70), (.10, -.45, .60))),
         (.0, 1.3, ((-.50, .05, .60), (.10, -.25, .80), (.55, .20, .55))),
         (.5, .65, ((.00, .00, 1.0), (-.60, .30, .50), (.50, -.30, .55)))]


def steam():
    """Puffs that rise, drift off and dissolve. In eight pictures each of them gets to where the
    next one of its kind was, so there is no end to it"""
    tones = np.array([(58, 54, 92), (80, 76, 120), (110, 106, 152)])
    v, u = np.mgrid[0:96, 0:64] + 0.5
    cells = []
    for step in range(8):
        px = np.zeros((96, 64), int)
        for n in range(11, -1, -1):     # The old ones are behind
            age = (n + step / 2) / 12
            if age >= 1:
                continue
            side, large, balls = PUFFS[n % 4]
            y = 94 - 80 * age**0.85
            x = 22 + 18 * age**1.3 + side * (1 + 13 * age)
            r = large * (3 + 12 * age**0.8) * min(1, (1 - age) * 2.2)
            for dx, dy, size in balls:
                p, q, r1 = u - x - dx * r, v - y - dy * r, max(size * r, 1e-3)
                ball = np.hypot(p, q) < r1
                light = (-p * 0.45 - q * 0.9) / r1
                px[ball] = (1 + (light > -0.5).astype(int) + (light > 0.45))[ball]
        cells.append(without_specks(px, tones, rounds=4))
    save('steam', sheet(cells), Palette.of('steam', tones))


def wave():
    """The ring gets larger, and what is left of it is dust and embers"""
    frames = [a.copy() for a in whole('wave')]
    last = frames[-1].copy()
    light = last[..., :3].astype(int).sum(-1)
    last[light > 420] = 0
    y, x = np.mgrid[0:last.shape[0], 0:last.shape[1]]
    last[(x + 2 * y) % 5 == 0] = 0
    flat('wave', [*frames, last])


def neon():
    """Four signs. When one fails it has the second palette"""
    a = whole('neon')[0]
    frames = []
    for x0, x1 in ((16, 36), (63, 84), (108, 135), (161, 179)):
        f = np.zeros((64, 32, 4), np.uint8)
        part = a[:, x0:x1]
        at = (32 - part.shape[1]) // 2
        f[:, at:at + part.shape[1]] = part
        frames.append(f)
    colors = np.array(find_colors(frames, 15))
    save('neon', sheet([to_colors(f, colors) for f in frames]), Palette.of('neon', colors))
    gray = colors.mean(1, keepdims=True)
    Palette.of('neon_off', np.clip((colors * 0.4 + gray * 0.6) * np.array((.30, .26, .42)), 0, 255))


def shadows():
    """96x16: four sizes"""
    y, x = np.mgrid[0:16, 0:96] - np.array([7.5, 47.5])[:, None, None]
    out = [(x / w)**2 + (y / (3.4 + w * 0.09))**2 < 1 for w in (18, 26, 34, 46)]
    save('shadow', sheet([o.astype(np.int32) for o in out]), Palette('shadow', dark='080610'))


def make():
    flat('hits', whole('hits'), 5)
    flat('sparks', whole('sparks'))
    wave()
    flat('dust', [dimmed(a, (.8, .74, .86)) for a in whole('dust')])
    flat('fire', whole('fire'))
    steam()
    flat('food', [standing(a, (32, 32)) for a in whole('food')])
    flat('sign', [whole('stop')[0]])
    neon()
    shadows()


if __name__ == '__main__':
    make()
