"""
render.py - Draws 3D figures as pixel art

A model is a list of solids (spheres, boxes, tapered limbs ...), each with a material. They
are ray marched at several samples per pixel. A pixel takes the material that most of its
samples hit, and one tone of that material. Nothing is blended, so edges stay as hard as in
hand drawn sprites.

The tones are chosen by direction as much as by brightness, because the game lights its
palettes: one tone of a material is kept for what faces away to the back, and lights up when
something bright passes behind the figure.

Coordinates: x to the right, y up, z towards the viewer. One unit is one pixel.
"""

import math

import numpy as np
from numba import njit, prange

SPHERE, BOX, LIMB, CYLINDER, TORUS, WEDGE = range(6)


# === Transformations ===

def move(x=0, y=0, z=0):
    m = np.eye(4)
    m[:3, 3] = (x, y, z)
    return m


def turn(axis, degrees):
    a = math.radians(degrees)
    c, s = math.cos(a), math.sin(a)
    m = np.eye(4)
    i, j = {'x': (1, 2), 'y': (2, 0), 'z': (0, 1)}[axis]
    m[i, i], m[i, j], m[j, i], m[j, j] = c, -s, s, c
    return m


def chain(*matrices):
    out = np.eye(4)
    for m in matrices:
        out = out @ m
    return out


def frame(at, x, up=(0, 1, 0)):
    """A place whose x axis points along `x`"""
    x = np.array(x, float)
    x /= max(np.linalg.norm(x), 1e-9)
    up = np.array(up, float)
    z = np.cross(x, up)
    if np.linalg.norm(z) < 1e-3:
        z = np.cross(x, (0.3, 0.1, 1.0))
    z /= np.linalg.norm(z)
    m = np.eye(4)
    m[:3, 0], m[:3, 1], m[:3, 2], m[:3, 3] = x, np.cross(z, x), z, at
    return m


class Model:
    """Solids in the order they were added. `blend` rounds the seam to the ones before that
    have the same group, and `cut` solids take away from everything before them."""

    def __init__(self):
        self.rows, self.bounds = [], []
        self.base = np.eye(4)
        self.scale = 1.0

    def add(self, kind, material, size, at=None, blend=0.0, group=0, cut=False, round_=0.0):
        m = self.base @ (np.eye(4) if at is None else at)
        inv = np.linalg.inv(m)
        size = list(size) + [0.0] * (4 - len(size))
        a, b, c, _ = size
        center, r = m[:3, 3], 0.0
        if kind == SPHERE:
            r = max(a, b, c)
        elif kind in (BOX, WEDGE):
            r = math.sqrt(a * a + b * b + c * c) * (max(1.0, size[3]) if kind == WEDGE else 1)
        elif kind == LIMB:
            center, r = (m @ (c / 2, 0, 0, 1))[:3], c / 2 + max(a, b)
        elif kind == CYLINDER:
            r = math.hypot(a, b)
        else:
            r = a + b
        self.rows.append([kind, material, *size, round_, blend, group, 1.0 if cut else 0.0,
                          *inv[:3].reshape(-1)])
        self.bounds.append([*center, r + blend])
        return self

    def sphere(self, material, r, at=None, **k):
        r = (r, r, r) if np.isscalar(r) else r
        return self.add(SPHERE, material, r, at, **k)

    def box(self, material, size, at=None, round_=0.0, **k):
        return self.add(BOX, material, [s / 2 for s in size], at, round_=round_, **k)

    def cylinder(self, material, r, length, at=None, round_=0.0, **k):
        """Along the x axis"""
        return self.add(CYLINDER, material, (r, length / 2), at, round_=round_, **k)

    def torus(self, material, r, thick, at=None, **k):
        """Around the x axis"""
        return self.add(TORUS, material, (r, thick), at, **k)

    def wedge(self, material, size, top, at=None, round_=0.0, **k):
        """A box whose top (y) is `top` times as wide (x) and deep (z) as its bottom"""
        return self.add(WEDGE, material, [size[0] / 2, size[1] / 2, size[2] / 2, top], at,
                        round_=round_, **k)

    def limb(self, material, a, b, ra, rb=None, at=None, **k):
        """From point a to point b, with the radius at either end"""
        a, b = np.array(a, float), np.array(b, float)
        length = max(np.linalg.norm(b - a), 1e-4)
        rb = ra if rb is None else rb
        if length <= abs(ra - rb) + 1e-3:
            length = abs(ra - rb) + 1e-2
        m = frame(a, b - a)
        return self.add(LIMB, material, (ra, rb, length), m if at is None else at @ m, **k)


# === Ray marching ===

@njit(cache=True, fastmath=True)
def _solid(row, x, y, z):
    px = row[10] * x + row[11] * y + row[12] * z + row[13]
    py = row[14] * x + row[15] * y + row[16] * z + row[17]
    pz = row[18] * x + row[19] * y + row[20] * z + row[21]
    kind, a, b, c, d, r = int(row[0]), row[2], row[3], row[4], row[5], row[6]
    if kind == 2:
        rho = math.sqrt(py * py + pz * pz)
        sb = (a - b) / c
        ca = math.sqrt(max(1.0 - sb * sb, 1e-9))
        k = -sb * rho + ca * px
        if k < 0.0:
            return math.sqrt(rho * rho + px * px) - a
        if k > ca * c:
            return math.sqrt(rho * rho + (px - c) ** 2) - b
        return rho * ca + px * sb - a
    if kind == 0:
        k0 = math.sqrt((px / a) ** 2 + (py / b) ** 2 + (pz / c) ** 2)
        if a == b and b == c:
            return (k0 - 1.0) * a
        k1 = math.sqrt((px / (a * a)) ** 2 + (py / (b * b)) ** 2 + (pz / (c * c)) ** 2)
        return k0 * (k0 - 1.0) / max(k1, 1e-9)
    if kind == 1 or kind == 5:
        scale = 1.0
        if kind == 5:
            t = min(max((py + b) / (2 * b), 0.0), 1.0)
            w = 1.0 + (d - 1.0) * t
            a, c = max(a * w, 0.01), max(c * w, 0.01)
            scale = 0.8
        qx, qy, qz = abs(px) - a + r, abs(py) - b + r, abs(pz) - c + r
        outside = math.sqrt(max(qx, 0.0) ** 2 + max(qy, 0.0) ** 2 + max(qz, 0.0) ** 2)
        return (outside + min(max(qx, max(qy, qz)), 0.0) - r) * scale
    if kind == 3:
        qx = math.sqrt(py * py + pz * pz) - a + r
        qy = abs(px) - b + r
        return min(max(qx, qy), 0.0) + math.sqrt(max(qx, 0.0) ** 2 + max(qy, 0.0) ** 2) - r
    q = math.sqrt(py * py + pz * pz) - a
    return math.sqrt(q * q + px * px) - b


@njit(cache=True, fastmath=True)
def _scene(rows, ids, x, y, z):
    best, material, last, last_group = 1e9, -1, 1e9, -1
    for i in ids:
        row = rows[i]
        d = _solid(row, x, y, z)
        if row[9] > 0:
            if -d > best:
                best = -d
                material = int(row[1]) if row[1] >= 0 else material
            continue
        k = row[7]
        if k > 0 and int(row[8]) == last_group:
            h = min(max(0.5 + 0.5 * (last - d) / k, 0.0), 1.0)
            joined = last * (1 - h) + d * h - k * h * (1 - h)
            last = joined
            if joined < best:
                if d < best or material < 0:
                    material = int(row[1])
                best = joined
        else:
            last, last_group = d, int(row[8])
            if d < best:
                best, material = d, int(row[1])
    return best, material


CELL = 6.0


def _grid(bounds, view, margin):
    """Which solids can matter for a ray, by where it goes through the plane of the view"""
    p = bounds[:, :3] @ view
    r = bounds[:, 3] + margin
    x0, y0 = (p[:, 0] - r).min() - CELL, (p[:, 1] - r).min() - CELL
    w = int((p[:, 0] + r).max() - x0) // int(CELL) + 2
    h = int((p[:, 1] + r).max() - y0) // int(CELL) + 2
    cx = x0 + (np.arange(w) + 0.5) * CELL
    cy = y0 + (np.arange(h) + 0.5) * CELL
    reach = r + CELL * 0.71
    lists, start = [], [0]
    for y in cy:
        near = np.abs(p[:, 1] - y) < reach
        for x in cx:
            i = np.nonzero(near & ((p[:, 0] - x) ** 2 + (p[:, 1] - y) ** 2 < reach ** 2))[0]
            lists.append(i)
            start.append(start[-1] + len(i))
    items = np.concatenate(lists).astype(np.int64) if start[-1] else np.zeros(1, np.int64)
    return x0, y0, w, h, np.array(start), items


@njit(cache=True, fastmath=True)
def _cell(grid, view, x, y, z):
    x0, y0, w, h, start, items = grid
    cx = int((view[0, 0] * x + view[1, 0] * y + view[2, 0] * z - x0) // CELL)
    cy = int((view[0, 1] * x + view[1, 1] * y + view[2, 1] * z - y0) // CELL)
    if cx < 0 or cy < 0 or cx >= w or cy >= h:
        return items[:0]
    c = cy * w + cx
    return items[start[c]:start[c + 1]]


@njit(cache=True, fastmath=True, parallel=True)
def _march(rows, view, grid, lview, lgrid, w, h, ox, oy, n, near, far, light, zoom):
    hit = np.full((h * n, w * n), -1, np.int32)
    normal = np.zeros((h * n, w * n, 3))
    depth = np.full((h * n, w * n), -1e9)
    ao = np.ones((h * n, w * n))
    shade = np.ones((h * n, w * n))
    dx, dy, dz = -view[0, 2], -view[1, 2], -view[2, 2]
    for iy in prange(h * n):
        for ix in range(w * n):
            sx = ((ix + 0.5) / n - ox) / zoom
            sy = (oy - (iy + 0.5) / n) / zoom
            x = view[0, 0] * sx + view[0, 1] * sy + view[0, 2] * near
            y = view[1, 0] * sx + view[1, 1] * sy + view[1, 2] * near
            z = view[2, 0] * sx + view[2, 1] * sy + view[2, 2] * near
            ids = _cell(grid, view, x, y, z)
            if len(ids) == 0:
                continue
            t, m = 0.0, -1
            for _ in range(140):
                d, m = _scene(rows, ids, x + dx * t, y + dy * t, z + dz * t)
                if d < 0.02:
                    break
                t += d * 0.9
                if t > near + far:
                    m = -1
                    break
            if m < 0 or t > near + far:
                continue
            x, y, z = x + dx * t, y + dy * t, z + dz * t
            e = 0.05
            gx = _scene(rows, ids, x + e, y, z)[0] - _scene(rows, ids, x - e, y, z)[0]
            gy = _scene(rows, ids, x, y + e, z)[0] - _scene(rows, ids, x, y - e, z)[0]
            gz = _scene(rows, ids, x, y, z + e)[0] - _scene(rows, ids, x, y, z - e)[0]
            g = max(math.sqrt(gx * gx + gy * gy + gz * gz), 1e-9)
            gx, gy, gz = gx / g, gy / g, gz / g
            hit[iy, ix], depth[iy, ix] = m, near - t
            normal[iy, ix, 0], normal[iy, ix, 1], normal[iy, ix, 2] = gx, gy, gz
            occlusion, weight = 0.0, 1.0
            for i in range(1, 5):
                step = 1.0 * i
                d = _scene(rows, ids, x + gx * step, y + gy * step, z + gz * step)[0]
                occlusion += max(step - d, 0.0) * weight
                weight *= 0.6
            ao[iy, ix] = min(max(1.0 - 0.38 * occlusion, 0.0), 1.0)
            ids = _cell(lgrid, lview, x, y, z)
            s = 1.0
            for _ in range(40):
                d = _scene(rows, ids, x + light[0] * s + gx * 0.4, y + light[1] * s + gy * 0.4,
                           z + light[2] * s + gz * 0.4)[0]
                if d < 0.05:
                    shade[iy, ix] = 0.0
                    break
                s += max(d, 0.4)
                if s > 90:
                    break
    return hit, normal, depth, ao, shade


class Picture:
    """Samples of a rendered model, before colors are chosen"""

    def __init__(self, hit, normal, depth, ao, shade, view, samples, place, zoom):
        self.hit, self.normal, self.depth = hit, normal @ view, depth
        self.ao, self.shade, self.samples = ao, shade, samples
        self.view, self.place, self.zoom = view, place, zoom

    def project(self, point):
        """The pixel (x, y) where a point of the model is, and its depth"""
        p = np.asarray(point, float) @ self.view
        return p[0] * self.zoom + self.place[0], self.place[1] - p[1] * self.zoom, p[2]


KEY = np.array([0.42, 0.78, 0.52])


def render(model, size, origin, yaw=0, pitch=0, samples=4, light=KEY, zoom=1.0):
    """`origin` is the pixel, from the top left, where (0,0,0) appears. The light comes from
    a direction relative to the viewer, `zoom` is the size of a unit in pixels."""
    w, h = size
    near = far = 400
    view = chain(turn('y', yaw), turn('x', -pitch))[:3, :3]
    light = np.array(light, float) / np.linalg.norm(light)
    toward = view @ light
    side = np.cross((0.1, 0.2, 1.0) if abs(toward[2]) < 0.8 else (0, 1.0, 0), toward)
    side /= np.linalg.norm(side)
    lview = np.column_stack([side, np.cross(toward, side), toward])
    rows, bounds = np.array(model.rows, float), np.array(model.bounds, float)
    out = _march(rows, view, _grid(bounds, view, 4.5), lview, _grid(bounds, lview, 2.0), w, h,
                 float(origin[0]), float(origin[1]), samples, float(near), float(far), toward, float(zoom))
    return Picture(*out, view, samples, origin, zoom)


# === From samples to pixels ===

class Tones:
    """Palette indexes of a material: `back` for what faces away behind, then from dark to
    light. `gain` and `bias` place its brightness, `shine` adds a highlight. Small things with a
    `weight` above 1 win a pixel with fewer samples."""

    def __init__(self, colors, back=None, gain=1.0, bias=0.0, shine=0.0, gloss=20, glow=None,
                 weight=1.0):
        self.colors, self.back, self.weight = list(colors), back, weight
        self.gain, self.bias, self.shine, self.gloss, self.glow = gain, bias, shine, gloss, glow


@njit(cache=True)
def _choose(hit, base, spec, depth, nx, back_light, n, coverage, gain, bias, shine, gloss, count,
            has_back, glow, weight):
    h, w = hit.shape[0] // n, hit.shape[1] // n
    chosen = np.full((h, w), -1, np.int32)
    level = np.full((h, w), -1, np.int32)
    far = np.full((h, w), -1e9)
    votes = np.zeros(len(gain), np.int32)
    for y in range(h):
        for x in range(w):
            votes[:] = 0
            solid = 0
            for j in range(n):
                for i in range(n):
                    m = hit[y * n + j, x * n + i]
                    if m >= 0:
                        votes[m] += 1
                        solid += 1
            if solid < coverage * n * n:
                continue
            m = np.argmax(votes * weight)
            v = d = back = 0.0
            for j in range(n):
                for i in range(n):
                    a, b = y * n + j, x * n + i
                    if hit[a, b] == m:
                        v += base[a, b] * gain[m] + bias[m] + shine[m] * spec[a, b] ** gloss[m]
                        back += back_light[a, b]
                    if hit[a, b] >= 0:
                        d = max(d, depth[a, b] + 1000)
            v /= votes[m]
            back /= votes[m]
            chosen[y, x] = m
            far[y, x] = d - 1000
            if glow[m] >= 0:
                level[y, x] = min(int(glow[m] * count[m]), count[m] - 1)
            elif has_back[m] and back > 0.42 and v < 0.66:
                level[y, x] = -2
            else:
                level[y, x] = min(max(int(v * count[m]), 0), count[m] - 1)
    return chosen, level, far


@njit(cache=True)
def _despeckle(chosen, level):
    """Give lone pixels the tone of their surroundings"""
    out = level.copy()
    h, w = level.shape
    for y in range(h):
        for x in range(w):
            m = chosen[y, x]
            if m < 0:
                continue
            count, same = 0, 0
            tally = np.zeros(12, np.int32)
            for dy in (-1, 0, 1):
                for dx in (-1, 0, 1):
                    a, b = y + dy, x + dx
                    if (dy or dx) and 0 <= a < h and 0 <= b < w and chosen[a, b] == m:
                        count += 1
                        same += level[a, b] == level[y, x]
                        tally[level[a, b] + 2] += 1
            if count >= 5 and same <= 1:
                out[y, x] = np.argmax(tally) - 2
    return out


def to_pixels(pic, tones, light=KEY, outline=1, crease=2.5, soft_crease=None, coverage=0.45,
              fill=0.34):
    """Palette indexes, 0 is transparent. `outline` is the index around the figure. Where one
    part is more than `crease` in front of another, a dark line separates them."""
    n = pic.samples
    light = np.array(light, float) / np.linalg.norm(light)
    half = light + np.array([0, 0, 1.0])
    half /= np.linalg.norm(half)
    N = pic.normal
    diffuse = np.clip(N @ light, 0, 1) * (0.25 + 0.75 * pic.shade)
    sky = 0.5 + 0.5 * N[..., 1]
    base = (fill * (0.35 + 0.65 * sky) + (1.08 - fill) * diffuse) * (0.35 + 0.65 * pic.ao)
    spec = np.clip(N @ half, 0, 1) * (0.3 + 0.7 * pic.shade)
    back = np.clip(-N[..., 0] * 1.1 - 0.25 + 0.25 * N[..., 1], 0, 1)
    arr = [np.array([getattr(t, k) for t in tones], float) for k in ('gain', 'bias', 'shine',
                                                                    'gloss')]
    count = np.array([len(t.colors) for t in tones], np.int32)
    chosen, level, depth = _choose(
        pic.hit, base, spec, pic.depth, N[..., 0], back, n, coverage, *arr, count,
        np.array([t.back is not None for t in tones]),
        np.array([-1.0 if t.glow is None else t.glow for t in tones]),
        np.array([t.weight for t in tones], float))
    level = _despeckle(chosen, level)
    h, w = chosen.shape
    out = np.zeros((h, w), np.int32)
    for m, t in enumerate(tones):
        mine = chosen == m
        table = np.array(t.colors + [t.back if t.back is not None else t.colors[0]] * 2)
        out[mine] = table[np.where(level[mine] == -2, len(t.colors), level[mine])]
    darker = np.zeros((h, w), np.int32)
    for m, t in enumerate(tones):
        table = np.array([t.colors[max(i - 2, 0)] for i in range(len(t.colors))] + [t.colors[0]])
        mine = chosen == m
        darker[mine] = table[np.where(level[mine] == -2, len(t.colors), level[mine])]
    # A line where something is well behind its neighbor
    behind = np.zeros((h, w))
    for dy, dx in ((0, 1), (1, 0), (0, -1), (-1, 0)):
        other = np.full((h, w), -1e9)
        a = depth[max(dy, 0):h + min(dy, 0), max(dx, 0):w + min(dx, 0)]
        other[max(-dy, 0):h + min(-dy, 0), max(-dx, 0):w + min(-dx, 0)] = a
        behind = np.maximum(behind, np.where((other > -1e8) & (chosen >= 0), other - depth, 0))
    glows = np.isin(chosen, [m for m, t in enumerate(tones) if t.glow is not None])
    out = np.where((behind > crease) & ~glows, darker, out)
    out = np.where((behind > crease * 2.4) & ~glows, outline, out)
    if outline:
        inside = chosen >= 0
        near = np.zeros_like(inside)
        near[1:] |= inside[:-1]
        near[:-1] |= inside[1:]
        near[:, 1:] |= inside[:, :-1]
        near[:, :-1] |= inside[:, 1:]
        out[near & ~inside] = outline
    return out


def sum_normals(pic, pixels, count=16):
    """The sum of the directions that each palette index faces, for light that moves"""
    n = pic.samples
    middle = pic.normal[n // 2::n, n // 2::n]
    solid = pic.hit[n // 2::n, n // 2::n] >= 0
    out = np.zeros((count, 3))
    for i in range(1, count):
        out[i] = middle[(pixels == i) & solid].sum(0)
    return out
