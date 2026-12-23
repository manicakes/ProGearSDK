"""
drawings.py - From the drawings to clean pictures with 15 colors

The drawings in drawn/ come from Retro Diffusion (see retro.py). Each file there holds one or more
pictures of the same size, and drawn/places.json says where such a picture goes in the frame of
its character: x, y, width, height. This cuts them out, takes away what the model has left around
the figure, and gives all pictures of a character the same colors.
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


def grown(a, factor, origin, wide=1.0):
    """Larger or smaller around a point, with hard pixels"""
    h, w = a.shape[:2]
    big = enlarge(a)
    ys = np.clip(np.round(((np.arange(h) - origin[1] + 0.5) / factor + origin[1]) * 8 - 0.5), 0,
                 h * 8 - 1).astype(int)
    xs = np.clip(np.round(((np.arange(w) - origin[0] + 0.5) / factor / wide + origin[0]) * 8 - 0.5), 0,
                 w * 8 - 1).astype(int)
    return big[ys][:, xs]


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


def turned(a, degrees, center):
    """Clockwise around a point of the frame, for angles that are not quarters too"""
    h, w = a.shape[:2]
    big = enlarge(a)
    t = np.radians(degrees)
    c, s = np.cos(t), np.sin(t)
    ys, xs = np.mgrid[0:h, 0:w]
    dx, dy = xs + 0.5 - center[0], ys + 0.5 - center[1]
    u = ((c * dx + s * dy + center[0]) * 8).astype(int)
    v = ((-s * dx + c * dy + center[1]) * 8).astype(int)
    ok = (u >= 0) & (v >= 0) & (u < w * 8) & (v < h * 8)
    out = np.zeros_like(a)
    out[ok] = big[v[ok], u[ok]]
    return out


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


def hue(px):
    """Hue from 0 to 360 and lightness of pixels, and whether they have a color at all"""
    c = px.astype(float)
    top, low = c.max(-1), c.min(-1)
    d = np.maximum(top - low, 1)
    r, g, b = c[..., 0], c[..., 1], c[..., 2]
    h = np.where(top == r, (g - b) / d % 6, np.where(top == g, (b - r) / d + 2, (r - g) / d + 4))
    return h * 60, top, (top - low > 40) & (top > 60)


def lighter(a, factor):
    if factor == 1:
        return a
    out = a.copy()
    out[..., :3] = np.clip(a[..., :3] * float(factor), 0, 255)
    return out


def repaired(a, factors):
    """Red dots, where nothing is red, get the color of what is around them"""
    c = a[..., :3].astype(int)
    red = (a[..., 3] > 0) & (c[..., 0] > 105) & (c[..., 1] < 80) & (c[..., 2] < 105)
    red &= c[..., 0] > c[..., 2] * 1.35
    out = a.copy()
    out[red, :3] = (c[red][:, :1] * np.array(factors)).astype(np.uint8)
    return out


def smooth_cloth(a):
    """Stripes of one pixel in white cloth, which are in some drawings of a shirt and not in
    others, become plain cloth"""
    f = a.astype(float)
    light = f[..., :3].mean(-1)
    plain = (f[..., :3].max(-1) - f[..., :3].min(-1) < 40) & (light > 120) & (a[..., 3] > 0)
    out = a.copy()
    left, right = np.roll(plain, 1, 1), np.roll(plain, -1, 1)
    # Whatever is between two columns of white belongs to it, unless it is dark
    between = left & right & (a[..., 3] > 0) & (light > 95)
    mean = (np.roll(f, 1, 1) + np.roll(f, -1, 1) + 2 * np.where(plain[..., None], f, (np.roll(
        f, 1, 1) + np.roll(f, -1, 1)) / 2)) / 4
    out[between] = mean[between].astype(np.uint8)
    out[..., 3] = a[..., 3]
    return out


def density(mask, r):
    """What part of the square around each pixel is in a mask"""
    m = np.pad(mask.astype(float), ((r + 1, r), (r + 1, r))).cumsum(0).cumsum(1)
    n = 2 * r + 1
    return (m[n:, n:] - m[:-n, n:] - m[n:, :-n] + m[:-n, :-n]) / (n * n)


# From how light it was to the new colors
SUIT = (70, 120, 165, 215), ((14, 34, 66), (32, 92, 118), (78, 170, 180), (158, 234, 226))


def new_suit(a, head=None, stands=False):
    """Cream trousers, and the vest above them, become turquoise. In the light of a fire, cream or
    white ones look like bare legs. In some drawings the head, a rectangle, hangs together with
    the vest"""
    c = a[..., :3].astype(int)
    r, g, b = c[..., 0], c[..., 1], c[..., 2]
    warm = (a[..., 3] > 0) & (r > g) & (g > b) & (r - b > 24) & (b * 100 > r * 34)
    if head:
        x, y, right, bottom = head
        warm[y:bottom, x:right] = False
    cream = warm & (r > 205) & (b > 125)
    pieces = [p for p in parts(warm & (r > 120)) if p.sum() > 24]
    ours = np.zeros(warm.shape, bool)
    for p in pieces:                    # Trousers are large, and nothing else is
        if p.sum() > 700 and cream[p].mean() > 0.2:
            ours |= p
    if stands:                          # Then what is far down is a leg, also behind the other one
        rows = np.nonzero(a[..., 3].any(1))[0]
        knee = rows[0] + (rows[-1] - rows[0]) * 0.72
        for p in pieces:
            if np.nonzero(p)[0].mean() > knee:
                ours |= p
    near = density(ours, 5) > 0         # The vest touches them. Hands are more red
    for p in pieces:
        if (p & near).sum() > 4 and np.median(b[p] / r[p]) > 0.56:
            ours |= p
    for _ in range(2):                  # The lines of the folds
        ours |= warm & (r > 84) & (density(ours, 1) > 0.4)
    light = (0.35 * r + 0.45 * g + 0.2 * b)[ours]
    out = a.copy()
    for i in range(3):
        out[ours, i] = np.interp(light, SUIT[0], [c[i] for c in SUIT[1]]).astype(np.uint8)
    return out
