"""
panel.py - The control panel that the tutorial shows

The drawings have a stick with four buttons, the same with the buttons down, the stick in four
directions, and a steel plate. Here they are screwed together.
"""

import sys
from pathlib import Path

import numpy as np
from PIL import Image

from drawings import whole
from letters import around
from pixels import ASSETS
from things import flat

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / 'tools'))
from genfont import char_to_pixels  # noqa: E402

WIDTH = 208
STICK = (34, 44)                        # Where the middle of its washer and the lower edge are
BUTTONS, LOW = (80, 112, 144, 176), 31  # Their middle, and the lower edge
NAMES = {'A': (250, 90, 80), 'B': (250, 210, 60), 'C': (90, 220, 120), 'D': (110, 160, 255)}


def pieces(a):
    """What stands side by side in a drawing"""
    used = a[..., 3].any(0)
    edges = np.flatnonzero(np.diff(np.concatenate([[False], used, [False]]).astype(int)))
    return [a[:, x0:x1] for x0, x1 in edges.reshape(-1, 2)]


def paste(to, a, x, y):
    h, w = a.shape[:2]
    to[y:y + h, x:x + w][a[..., 3] > 0] = a[a[..., 3] > 0]


def stick(a):
    """In a frame of 48x64, its washer always in the same place"""
    washer = np.flatnonzero(a[52, :, 3])
    out = np.zeros((64, 48, 4), np.uint8)
    x = 24 - (washer[0] + washer[-1] + 1) // 2
    paste(out, a[:, :48 - x], x, 0)     # One black pixel of the ball is too many
    return out


def leaned(a, rows):
    """Pushed away the shaft looks longer, at rest shorter: some of its lines twice, or not"""
    top, shaft, low = a[:36], a[36:36 + abs(rows)], a[36 + abs(rows):]
    lines = [top, shaft, shaft, low] if rows > 0 else [top, low]
    out = np.concatenate(lines)
    return out[rows:] if rows > 0 else np.concatenate([np.zeros_like(shaft), out])


def plate(buttons):
    a = whole('pad_plate')[0]
    middle = a.shape[1] // 2
    more = np.repeat(a[:, middle:middle + 1], WIDTH - a.shape[1], 1)
    a = np.concatenate([a[:, :middle], more, a[:, middle:]], 1)
    for x, b, (name, color) in zip(BUTTONS, buttons, NAMES.items()):
        lines = np.flatnonzero(b[..., 3].any(1))
        b = b[lines[0]:lines[-1] + 1]
        paste(a, b, x - b.shape[1] // 2, LOW + 1 - len(b))
        face = np.pad(np.array(char_to_pixels(name), bool), 1)
        for mask, c in ((np.any(around(face), 0), (14, 12, 20)), (face, color)):
            ys, xs = np.nonzero(mask)
            a[ys + LOW + 1, xs + x - 5] = (*c, 255)
    return a


def make():
    """
    The plate with all buttons up, and with all of them down. Each button fills four tiles, so
    that the game can lay one that is down over the others
    """
    rest, *up = pieces(whole('pad')[0])
    down = pieces(whole('pad_down')[0])[1:]
    both = np.concatenate([plate(up), plate(down)])
    Image.fromarray(both).save(ASSETS / 'panel.png', optimize=True)

    drawing = np.concatenate(whole('pad_tilt'), 1)
    left, right, away, near = (stick(a) for a in pieces(drawing))
    flat('stick', [leaned(stick(rest), -2), left, right, leaned(away, 2), near])


if __name__ == '__main__':
    make()
