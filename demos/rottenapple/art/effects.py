"""
effects.py - Impacts, dust, fire, steam, food and neon signs
"""

import numpy as np

from drawings import find_colors, to_colors, whole
from pixels import Palette, save, sheet
from things import dimmed, flat, standing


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
    flat('steam', [dimmed(a, (.50, .48, .68)) for a in whole('steam')])
    flat('food', [standing(a, (32, 32)) for a in whole('food')])
    flat('sign', [whole('stop')[0]])
    neon()
    shadows()


if __name__ == '__main__':
    make()
