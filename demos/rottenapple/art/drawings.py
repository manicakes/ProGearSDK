"""
drawings.py - From the drawings to clean pictures with 15 colors

The drawings in drawn/ come from Retro Diffusion (see retro.py). Most files hold one or more
pictures of the same size, and drawn/places.json has that size. Fighters are on canvases with as
many of them as fit, so that all were drawn in one go and look alike. For those it says where each
picture is, and where it goes in the frame of its character: file, x, y, width, height, x, y.
"""

import json
from functools import lru_cache
from pathlib import Path

import numpy as np
from PIL import Image

DRAWN = Path(__file__).resolve().parent / 'drawn'
GRAY = 128                              # The background of sheets that have no transparency


@lru_cache(None)
def places():
    return json.loads((DRAWN / 'places.json').read_text())


def spread(ok, seeds):
    """Everything that hangs together with the seeds"""
    h, w = ok.shape
    seen = np.zeros(ok.shape, bool)
    todo = [s for s in seeds if ok[s]]
    for s in todo:
        seen[s] = True
    while todo:
        y, x = todo.pop()
        for v, u in ((y + 1, x), (y - 1, x), (y, x + 1), (y, x - 1)):
            if 0 <= v < h and 0 <= u < w and ok[v, u] and not seen[v, u]:
                seen[v, u] = True
                todo.append((v, u))
    return seen


def parts(mask):
    """The separate pieces of a mask, the largest one first"""
    left, out = mask.copy(), []
    while left.any():
        piece = spread(left, [tuple(np.argwhere(left)[0])])
        left &= ~piece
        out.append(piece)
    return sorted(out, key=lambda p: -p.sum())


def cut_out(im, keep=1):
    """Without the background, and without dust and dots around the figure"""
    a = np.array(im.convert('RGBA'))
    h, w = a.shape[:2]
    solid = a[..., 3] > 127
    if solid.all():                     # Gray inside of the figure is cloth, so from the edge on
        gray = (abs(a[..., :3].astype(int) - GRAY) < 14).all(-1)
        edge = [(y, x) for y in range(h) for x in (0, w - 1)]
        edge += [(y, x) for x in range(w) for y in (0, h - 1)]
        solid = ~spread(gray, edge)
    body = np.zeros((h, w), bool)
    for p in parts(solid)[:keep]:
        body |= p
    a[..., 3] = np.where(body, 255, 0)
    a[~body] = 0
    return a


def cells(name):
    _, _, w, h = places()[name]
    im = Image.open(DRAWN / f'{name}.png').convert('RGBA')
    return [im.crop((x, y, x + w, y + h))
            for y in range(0, im.height, h) for x in range(0, im.width, w)]


@lru_cache(None)
def pictures(name):
    """All pictures of a file, cut out: each has one figure"""
    return [cut_out(im) for im in cells(name)]


def whole(name):
    """All pictures of a file, with everything that is in them"""
    out = []
    for im in cells(name):
        a = np.array(im)
        a[a[..., 3] < 128] = 0
        a[a[..., 3] > 0, 3] = 255
        out.append(a)
    return out


def put(a, size, x, y):
    """A picture in a frame of this size. What does not fit is reported"""
    out = np.zeros((size[1], size[0], 4), np.uint8)
    h, w = a.shape[:2]
    x0, y0, x1, y1 = max(x, 0), max(y, 0), min(x + w, size[0]), min(y + h, size[1])
    out[y0:y1, x0:x1] = a[y0 - y:y1 - y, x0 - x:x1 - x]
    lost = (a[..., 3] > 0).sum() - (out[..., 3] > 0).sum()
    if lost:
        print(f'    {lost} pixels outside of the frame')
    return out


# === Turning. Three times twice as large with clean diagonals, and then the nearest pixel ===

def twice(a):
    p = np.pad(a, ((1, 1), (1, 1), (0, 0)), mode='edge').astype(np.int32)
    code = (p[..., 0] << 24) ^ (p[..., 1] << 16) ^ (p[..., 2] << 8) ^ p[..., 3]
    e, up, down = code[1:-1, 1:-1], code[:-2, 1:-1], code[2:, 1:-1]
    left, right = code[1:-1, :-2], code[1:-1, 2:]
    pup, pdown, pleft, pright = p[:-2, 1:-1], p[2:, 1:-1], p[1:-1, :-2], p[1:-1, 2:]
    pe = p[1:-1, 1:-1]
    del e
    out = np.repeat(np.repeat(pe, 2, 0), 2, 1)

    def corner(y, x, s, t, pick, other_s, other_t):
        take = (s == t) & (s != other_s) & (t != other_t)
        out[y::2, x::2][take] = pick[take]

    corner(0, 0, left, up, pleft, down, right)
    corner(0, 1, up, right, pright, left, down)
    corner(1, 0, down, left, pleft, right, up)
    corner(1, 1, right, down, pright, up, left)
    return out.astype(np.uint8)


def enlarge(a):
    return twice(twice(twice(a)))


# === Colors ===

def lab(c):
    c = np.asarray(c, float) / 255
    c = np.where(c > 0.04045, ((c + 0.055) / 1.055)**2.4, c / 12.92)
    m = np.array([[0.4124, 0.2126, 0.0193], [0.3576, 0.7152, 0.1192], [0.1805, 0.0722, 0.9505]])
    x = c @ m / np.array([0.9505, 1, 1.089])
    f = np.where(x > 0.008856, np.cbrt(x), 7.787 * x + 16 / 116)
    return np.stack([116 * f[..., 1] - 16, 500 * (f[..., 0] - f[..., 1]),
                     200 * (f[..., 1] - f[..., 2])], -1)


def find_colors(frames, count=15, rare=0.62):
    """The colors that serve all frames best. What there is little of, like gold, counts too"""
    px = np.concatenate([f[f[..., 3] > 0][:, :3] for f in frames])
    c, n = np.unique(px >> 2 << 2, axis=0, return_counts=True)
    keep = n > max(4, n.sum() * 2e-6)
    c, n = c[keep], n[keep]**rare
    space = lab(c)
    centers = [int(np.argmin(space[:, 0]))]
    far = ((space - space[centers[0]])**2).sum(1)
    while len(centers) < count:
        k = int(np.argmax(far * n**0.5))
        centers.append(k)
        far = np.minimum(far, ((space - space[k])**2).sum(1))
    mean = space[centers]
    for _ in range(40):
        near = ((space[:, None] - mean[None])**2).sum(-1).argmin(1)
        mean = np.array([np.average(space[near == k], axis=0, weights=n[near == k])
                         if (near == k).any() else mean[k] for k in range(count)])
    out = [np.average(c[near == k], axis=0, weights=n[near == k]) if (near == k).any()
           else np.zeros(3) for k in range(count)]
    out = np.array([np.round(v / 255 * 31) * 255 / 31 for v in out])
    return out[np.argsort(lab(out)[:, 0])]


def to_colors(a, colors, never=()):
    """Numbers of colors from 1, and 0 where nothing is"""
    solid = a[..., 3] > 0
    c, back = np.unique(a[solid][:, :3], axis=0, return_inverse=True)
    far = ((lab(c)[:, None] - lab(colors)[None])**2).sum(-1)
    far[:, list(never)] = np.inf
    near = far.argmin(1) + 1
    out = np.zeros(a.shape[:2], np.int32)
    out[solid] = near[back.reshape(-1)]
    return out


def neighbors(px, y, x):
    """What is at a distance in a picture of color numbers, and 0 beyond its edge"""
    out = np.zeros_like(px)
    h, w = px.shape
    out[max(-y, 0):h - max(y, 0), max(-x, 0):w - max(x, 0)] = \
        px[max(y, 0):h - max(-y, 0), max(x, 0):w - max(-x, 0)]
    return out


AROUND = [(y, x) for y in (-1, 0, 1) for x in (-1, 0, 1) if (y, x) != (0, 0)]


def without_specks(px, colors, contrast=1e9, rounds=3):
    """Pixels that no neighbor shares its color with get that of the neighbor most like it. The
    ones that stand out more than `contrast` stay, like the light in an eye"""
    space = np.vstack([[1e4] * 3, lab(np.array(colors))])
    for _ in range(rounds):
        around = np.stack([neighbors(px, y, x) for y, x in AROUND])
        alone = (px > 0) & ~(around == px).any(0)
        far = ((space[around] - space[px])**2).sum(-1)**0.5
        near = far.argmin(0)
        alone &= far.min(0) < contrast
        if not alone.any():
            break
        px = np.where(alone, np.take_along_axis(around, near[None], 0)[0], px)
    return px
