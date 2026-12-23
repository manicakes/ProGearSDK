"""
sign.py - The road sign of the Landlord

The drawings have a red octagon at the end of a pole, with something on it that is not always a
word. This finds it and writes STOP on it, upright as the pole has it. When he looks to the left
the console mirrors the picture, so there is a second one with a mirrored word.
"""

import numpy as np

from drawings import enlarge, lab, parts

LETTERS = {
    'S': ('.####.', '##..##', '##....', '##....', '.####.', '....##', '....##', '##..##', '.####.'),
    'T': ('######', '######', '..##..', '..##..', '..##..', '..##..', '..##..', '..##..', '..##..'),
    'O': ('.####.', '##..##', '##..##', '##..##', '##..##', '##..##', '##..##', '##..##', '.####.'),
    'P': ('#####.', '##..##', '##..##', '##..##', '#####.', '##....', '##....', '##....', '##....'),
}


def is_red(a):
    c = a[..., :3].astype(int)
    return (a[..., 3] > 0) & (c[..., 0] > 140) & (c[..., 1] < 75) & (c[..., 2] < 80)


def find(a):
    """Middle, size and direction of the sign: up is away from the pole"""
    red = is_red(a)
    if red.sum() < 500:
        return None
    # The letters cut the red into pieces
    near = red.copy()
    for _ in range(2):
        near |= np.roll(near, 1, 0) | np.roll(near, -1, 0) | np.roll(near, 1, 1) | np.roll(near, -1, 1)
    ys, xs = np.nonzero(parts(near)[0] & red)
    x, y = (xs.min() + xs.max()) / 2, (ys.min() + ys.max()) / 2
    size = (xs.max() - xs.min() + ys.max() - ys.min()) / 4 + 0.5
    # The pole is gray, and its hands are close: whatever is gray around the rim shows the way
    h, w = red.shape
    c = a[..., :3].astype(int)
    gray = (a[..., 3] > 0) & (c.max(-1) - c.min(-1) < 34) & (c.min(-1) > 80) & (c.max(-1) < 215)
    v, u = np.mgrid[0:h, 0:w]
    far = np.hypot(u - x, v - y)
    ring = gray & (far > size + 5) & (far < size + 24)
    if ring.sum() < 12:
        return x, y, size, None
    dx, dy = x - u[ring].mean(), y - v[ring].mean()
    return x, y, size, float(np.degrees(np.arctan2(dx, -dy)))


def without(a, s):
    """For the choice of colors: a sign is only red, and as red as it has to be"""
    out = a.copy()
    out[is_red(a)] = 0
    return out


class Paint:
    """Writes the word on a picture that has its final colors already"""

    def __init__(self, colors, red):
        self.red = red + 1
        light = lab(colors)
        self.ink = int(((light - lab((238, 214, 172)))**2).sum(-1).argmin()) + 1
        # What the drawing has written there: the rim is as light, and stays
        self.old = np.isin(np.arange(len(colors) + 1), np.nonzero(light[:, 0] > 55)[0] + 1)
        lines = ['.'.join(LETTERS[c][row] for c in 'STOP') for row in range(9)]
        word = np.array([[p == '#' for p in line] for line in lines])
        a = np.zeros((word.shape[0] + 4, word.shape[1] + 4, 4), np.uint8)
        a[2:-2, 2:-2][word] = 255
        self.word = enlarge(a)[..., 3] > 0

    def __call__(self, px, s, mirrored):
        x, y, size, up = s
        up = 0 if up is None else up
        h, w = px.shape
        out = px.copy()
        v, u = np.mgrid[0:h, 0:w]
        dx, dy = u - x, v - y
        t = np.radians(up)
        # Along the word, and down its letters
        along, down = dx * np.cos(t) + dy * np.sin(t), -dx * np.sin(t) + dy * np.cos(t)
        side = np.maximum(np.maximum(abs(dx), abs(dy)), (abs(dx) + abs(dy)) / 1.414)
        inside = (side < size) & ((px == self.red) | (self.old[px] & (side < size - 1.5)))
        out[inside] = self.red
        scale = size * 2 * 0.80 / (self.word.shape[1] / 8)
        wide = self.word.shape[1] / 8 * scale / 2
        tall = self.word.shape[0] / 8 * scale * 1.25 / 2
        if mirrored:
            along = -along
        i = ((along + wide) / scale * 8).astype(int)
        j = ((down + tall) / (scale * 1.25) * 8).astype(int)
        ok = inside & (i >= 0) & (j >= 0) & (i < self.word.shape[1]) & (j < self.word.shape[0])
        out[ok] = np.where(self.word[j[ok], i[ok]], self.ink, self.red)
        return out
