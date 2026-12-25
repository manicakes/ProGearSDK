"""
rolling.py - Small round things that roll over a floor: a can, a bottle

They are too small to draw them in 16 positions and keep their shape. So this turns an outline
around an axis, as on a lathe, and puts the points of the surface where one would see them.
"""

import numpy as np

EDGE = (24, 18, 20, 255)
LIGHT = np.array((-.35, .45, .82))      # To the right, to us, up
SEEN = np.array((0, .87, .5))           # Where we are
FINE = 4                                # So many points next to each other for a pixel


def lathe(size, ground, outline, ramps, paint, turn, roll):
    """
    outline: radius at each half pixel of its length
    ramps:   colors of each material from dark to light
    paint:   function of the place on the axis from its middle, and of the angle around it, both
             arrays, that gives the numbers of materials
    turn:    0 to 3, 45 degrees each. 0 lies across the picture and rolls towards us
    roll:    0 to 3. It looks the same after half a turn
    """
    w, h = size
    angle = turn * np.pi / 4
    axis = np.array((np.cos(angle), np.sin(angle), 0))
    ahead = np.array((-np.sin(angle), np.cos(angle), 0))
    up = np.array((0, 0, 1))
    outline = np.asarray(outline, float)
    biggest, length = outline.max(), len(outline) / 2

    # Its side, and the two ends
    at, around = np.meshgrid(np.arange(0, length, .1), np.radians(np.arange(0, 360, 3)))
    at, around = at.ravel(), around.ravel()
    index = np.minimum((at * 2).astype(int), len(outline) - 1)
    radius = np.interp(at * 2, np.arange(len(outline)), outline)
    steep = np.gradient(outline)[index] * 2
    out = np.cos(around)[:, None] * up + np.sin(around)[:, None] * ahead
    points = [(at - length / 2)[:, None] * axis + radius[:, None] * out]
    normals = [out - steep[:, None] * axis]
    materials = [paint(at - length / 2, (around - roll * np.pi / 4) % np.pi)]
    for end, r in ((-1, outline[0]), (1, outline[-1])):
        a, b = np.meshgrid(np.arange(0, r, .12), np.radians(np.arange(0, 360, 5)))
        disc = np.cos(b.ravel())[:, None] * up + np.sin(b.ravel())[:, None] * ahead
        points.append(end * length / 2 * axis + a.ravel()[:, None] * disc)
        normals.append(np.repeat(end * axis[None], a.size, 0))
        materials.append(np.full(a.size, len(ramps) - 1))
    points, normals = np.concatenate(points) + biggest * up, np.concatenate(normals)
    materials = np.concatenate(materials)
    normals /= np.linalg.norm(normals, axis=1, keepdims=True)

    steps = len(ramps[0])
    bright = np.searchsorted((.05, .45, .72, .95), normals @ LIGHT)
    shown = normals @ SEEN > 0
    x = ((points[:, 0] + w / 2) * FINE).astype(int)
    y = ((points[:, 1] * .5 - points[:, 2] * .87 + ground) * FINE).astype(int)
    order = np.argsort(points @ SEEN)   # What is closest comes last
    order = order[shown[order]]
    fine = np.full((h * FINE, w * FINE), -1)
    fine[y[order], x[order]] = (materials * steps + bright)[order]

    # Each pixel has the color that most of it has
    table = np.array(ramps).reshape(-1, 3)
    a = np.zeros((h, w, 4), np.uint8)
    for v in range(h):
        for u in range(w):
            part = fine[v * FINE:(v + 1) * FINE, u * FINE:(u + 1) * FINE].ravel()
            part = part[part >= 0]
            if len(part) > FINE * FINE * .45:
                a[v, u] = (*table[np.bincount(part).argmax()], 255)
    solid = np.pad(a[..., 3] > 0, 1)
    near = solid[:-2, 1:-1] | solid[2:, 1:-1] | solid[1:-1, :-2] | solid[1:-1, 2:]
    a[near & (a[..., 3] == 0)] = EDGE
    return a


TIN = (70, 74, 84), (120, 126, 138), (168, 172, 182), (190, 196, 206), (228, 232, 238)
LID = (92, 96, 106), (92, 96, 106), (120, 126, 138), (120, 126, 138), (168, 172, 182)
PAPER = (110, 100, 88), (156, 146, 130), (196, 186, 166), (220, 212, 192), (240, 232, 212)


def can(paint):
    """`paint` are its five colors from dark to light"""
    def label(at, around):
        text = (abs(at) < 3.2) & (around < .95)
        return np.where(abs(at) > 5, 1, np.where(text, 2, 0))
    outline = [3.4, 3.9] + [4.1] * 24 + [3.9, 3.4]
    return [lathe((16, 16), 11, outline, (paint, TIN, PAPER, LID), label, turn, roll)
            for turn in range(4) for roll in range(4)]


def bottle():
    glass = (44, 24, 14), (74, 40, 18), (108, 60, 24), (140, 84, 36), (232, 196, 132)
    gold = (110, 76, 30), (150, 108, 44), (190, 146, 66), (214, 172, 88), (238, 206, 130)
    def label(at, around):
        paper = (at > -8.5) & (at < -1) & (around < 1.9)
        return np.where(at > 8.6, 1, np.where(paper, 2, 0))
    neck = [4.1 - 2.4 * np.sin(k / 9 * np.pi / 2)**1.4 for k in range(10)]
    outline = [3.7] + [4.1] * 24 + neck + [1.7] * 7 + [2.1] * 3
    dark = ((44, 24, 14),) * 5
    return [lathe((32, 32), 19, outline, (glass, gold, PAPER, dark), label, turn, roll)
            for turn in range(4) for roll in range(4)]


RED = (92, 16, 24), (120, 20, 28), (150, 26, 34), (206, 44, 44), (236, 104, 84)
BLUE = (20, 34, 84), (28, 46, 112), (36, 66, 150), (52, 104, 200), (120, 172, 236)
