"""
render.py - Draws small 3D models as pixel art

A model is a list of solids (spheres, boxes, tapered limbs ...), each with a material.
They are ray marched at several samples per pixel. A pixel then takes one material, the
one most of its samples hit, and one step of that material's color ramp. There is no
blending between colors, so edges stay as hard as in hand drawn sprites, and an outline
separates the figure from the background.

Coordinates: x right, y up, z towards the viewer, one unit is one pixel.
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


class Model:
    """Solids in the order they were added. `blend` rounds the seam to the ones before
    that have the same group, and `cut` solids take away from everything before them."""

    def __init__(self):
        self.rows = []
        self.base = np.eye(4)

    def add(self, kind, material, size, at=None, blend=0.0, group=0, cut=False, round_=0.0):
        m = self.base @ (np.eye(4) if at is None else at)
        inv = np.linalg.inv(m)
        size = list(size) + [0.0] * (4 - len(size))
        self.rows.append([kind, material, *size, round_, blend, group, 1.0 if cut else 0.0,
                          *inv[:3].reshape(-1)])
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
        d = b - a
        length = max(np.linalg.norm(d), 1e-6)
        x = d / length
        up = np.array([0, 0, 1.0]) if abs(x[2]) < 0.9 else np.array([0, 1.0, 0])
        y = np.cross(up, x)
        y /= np.linalg.norm(y)
        m = np.eye(4)
        m[:3, 0], m[:3, 1], m[:3, 2], m[:3, 3] = x, y, np.cross(x, y), a
        m = m if at is None else at @ m
        return self.add(LIMB, material, (ra, ra if rb is None else rb, length), m, **k)

    def array(self):
        return np.array(self.rows, dtype=np.float64)


# === Ray marching ===

@njit(cache=True, fastmath=True)
def _solid(row, x, y, z):
    px = row[10] * x + row[11] * y + row[12] * z + row[13]
    py = row[14] * x + row[15] * y + row[16] * z + row[17]
    pz = row[18] * x + row[19] * y + row[20] * z + row[21]
    kind, a, b, c, d, r = int(row[0]), row[2], row[3], row[4], row[5], row[6]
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
    if kind == 2:
        ra, rb, h = a, b, c
        rho = math.sqrt(py * py + pz * pz)
        sb = min(max((ra - rb) / h, -0.999), 0.999)
        ca = math.sqrt(1.0 - sb * sb)
        k = -sb * rho + ca * px
        if k < 0.0:
            return math.sqrt(rho * rho + px * px) - ra
        if k > ca * h:
            return math.sqrt(rho * rho + (px - h) ** 2) - rb
        return rho * ca + px * sb - ra
    if kind == 3:
        qx = math.sqrt(py * py + pz * pz) - a + r
        qy = abs(px) - b + r
        return min(max(qx, qy), 0.0) + math.sqrt(max(qx, 0.0) ** 2 + max(qy, 0.0) ** 2) - r
    q = math.sqrt(py * py + pz * pz) - a
    return math.sqrt(q * q + px * px) - b


@njit(cache=True, fastmath=True)
def _scene(rows, x, y, z):
    best, material, last, last_group = 1e9, -1, 1e9, -1
    for i in range(rows.shape[0]):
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


@njit(cache=True, fastmath=True, parallel=True)
def _march(rows, view, w, h, ox, oy, zoom, samples, near, far, light):
    n = samples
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
            t, m = 0.0, -1
            for _ in range(160):
                d, m = _scene(rows, x + dx * t, y + dy * t, z + dz * t)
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
            gx = _scene(rows, x + e, y, z)[0] - _scene(rows, x - e, y, z)[0]
            gy = _scene(rows, x, y + e, z)[0] - _scene(rows, x, y - e, z)[0]
            gz = _scene(rows, x, y, z + e)[0] - _scene(rows, x, y, z - e)[0]
            g = max(math.sqrt(gx * gx + gy * gy + gz * gz), 1e-9)
            gx, gy, gz = gx / g, gy / g, gz / g
            hit[iy, ix], depth[iy, ix] = m, near - t
            normal[iy, ix, 0] = gx
            normal[iy, ix, 1] = gy
            normal[iy, ix, 2] = gz
            occlusion, weight = 0.0, 1.0
            for i in range(1, 5):
                step = 0.8 * i
                d = _scene(rows, x + gx * step, y + gy * step, z + gz * step)[0]
                occlusion += (step - d) * weight
                weight *= 0.6
            ao[iy, ix] = min(max(1.0 - 0.45 * occlusion, 0.0), 1.0)
            # Shadow of the key light
            s = 0.8
            for _ in range(40):
                d = _scene(rows, x + light[0] * s + gx * 0.3, y + light[1] * s + gy * 0.3,
                           z + light[2] * s + gz * 0.3)[0]
                if d < 0.05:
                    shade[iy, ix] = 0.0
                    break
                s += max(d, 0.3)
                if s > 70:
                    break
    return hit, normal, depth, ao, shade


class Picture:
    """Samples of a rendered model, before colors are chosen"""

    def __init__(self, hit, normal, depth, ao, shade, view, samples):
        self.hit, self.normal, self.depth = hit, normal @ view, depth
        self.ao, self.shade, self.samples = ao, shade, samples


KEY = np.array([-0.45, 0.75, 0.5])


def render(model, size, origin=None, yaw=0, pitch=0, roll=0, samples=4, near=300, far=300,
           light=KEY, zoom=1.0):
    """`origin` is the pixel where (0,0,0) appears, from the bottom left: the middle of
    the bottom edge if left out. The light comes from a direction relative to the viewer."""
    w, h = size
    ox, oy = origin if origin else (w / 2, 0)
    view = chain(turn('y', yaw), turn('x', -pitch), turn('z', roll))[:3, :3]
    light = np.array(light, float) / np.linalg.norm(light)
    out = _march(model.array(), view, w, h, float(ox), float(h - oy), float(zoom),
                 samples, float(near),
                 float(far), view @ light)
    return Picture(*out, view, samples)


# === From samples to pixels ===

class Ramp:
    """Palette indexes of a material from dark to light. `gain` and `bias` place its
    brightness, `shine` adds a highlight, `glow` ignores the light."""

    def __init__(self, colors, gain=1.0, bias=0.0, shine=0.0, gloss=24, rim=0.0, glow=None):
        self.colors, self.gain, self.bias = list(colors), gain, bias
        self.shine, self.gloss, self.rim, self.glow = shine, gloss, rim, glow


def to_pixels(pic, ramps, light=KEY, outline=1, outline_inside=None, crease=2.5, coverage=0.45,
              fill=0.35, clean=True):
    """Palette indexes, 0 is transparent. `outline` is the index drawn around the figure,
    `outline_inside` one for creases, or None to darken them by a step."""
    n = pic.samples
    h, w = pic.hit.shape[0] // n, pic.hit.shape[1] // n
    light = np.array(light, float) / np.linalg.norm(light)
    half = light + np.array([0, 0, 1.0])
    half /= np.linalg.norm(half)
    N = pic.normal
    diffuse = np.clip(N @ light, 0, 1) * pic.shade
    sky = 0.5 + 0.5 * N[..., 1]
    base = (fill * (0.4 + 0.6 * sky) + (1.05 - fill) * diffuse) * (0.35 + 0.65 * pic.ao)
    spec = np.clip(N @ half, 0, 1)
    rim = np.clip(1 - N[..., 2], 0, 1) ** 3 * np.clip(0.3 + N[..., 1], 0, 1)

    def blocks(a):
        return a.reshape(h, n, w, n).transpose(0, 2, 1, 3).reshape(h, w, n * n)

    hit, B, S, R, D = (blocks(a) for a in (pic.hit, base, spec, rim, pic.depth))
    G = blocks(pic.shade)
    out = np.zeros((h, w), np.int32)
    level = np.full((h, w), -1, np.int32)
    chosen = np.full((h, w), -1, np.int32)
    depth = np.full((h, w), -1e9)
    for y in range(h):
        for x in range(w):
            ids = hit[y, x]
            solid = ids >= 0
            if solid.sum() < coverage * n * n:
                continue
            m = np.bincount(ids[solid]).argmax()
            mask = ids == m
            r = ramps[m]
            v = B[y, x][mask].mean() * r.gain + r.bias
            if r.shine:
                v += r.shine * ((S[y, x][mask] ** r.gloss) * (0.3 + 0.7 * G[y, x][mask])).mean()
            v += r.rim * R[y, x][mask].mean()
            if r.glow is not None:
                v = r.glow + 0.4 * (N[..., 2][y * n + n // 2, x * n + n // 2])
            chosen[y, x] = m
            level[y, x] = int(np.clip(v * len(r.colors), 0, len(r.colors) - 1))
            depth[y, x] = np.median(D[y, x][solid])

    if clean:
        level = _despeckle(chosen, level)
    for y in range(h):
        for x in range(w):
            if chosen[y, x] >= 0:
                out[y, x] = ramps[chosen[y, x]].colors[level[y, x]]
    # Creases: where something is well behind its neighbor
    if crease:
        for y in range(h):
            for x in range(w):
                m = chosen[y, x]
                if m < 0 or ramps[m].glow is not None:
                    continue
                for dy, dx in ((0, 1), (1, 0), (0, -1), (-1, 0)):
                    a, b = y + dy, x + dx
                    if 0 <= a < h and 0 <= b < w and chosen[a, b] >= 0 and \
                            depth[a, b] - depth[y, x] > crease:
                        out[y, x] = (outline_inside if outline_inside is not None else
                                     ramps[m].colors[max(level[y, x] - 2, 0)])
                        break
    if outline:
        inside = chosen >= 0
        near = np.zeros_like(inside)
        near[1:] |= inside[:-1]
        near[:-1] |= inside[1:]
        near[:, 1:] |= inside[:, :-1]
        near[:, :-1] |= inside[:, 1:]
        out[near & ~inside] = outline
    return out


def _despeckle(chosen, level):
    """Give lone pixels the step of their surroundings"""
    out = level.copy()
    h, w = level.shape
    for y in range(h):
        for x in range(w):
            m = chosen[y, x]
            if m < 0:
                continue
            around = [level[y + dy, x + dx] for dy in (-1, 0, 1) for dx in (-1, 0, 1)
                      if (dy or dx) and 0 <= y + dy < h and 0 <= x + dx < w
                      and chosen[y + dy, x + dx] == m]
            if len(around) >= 5 and around.count(level[y, x]) <= 1:
                out[y, x] = max(set(around), key=around.count)
    return out


def mean_normals(pic, pixels, count=16):
    """The average direction that each palette index faces, for light that moves"""
    n = pic.samples
    middle = pic.normal[n // 2::n, n // 2::n]
    solid = pic.hit[n // 2::n, n // 2::n] >= 0
    out = np.zeros((count, 3))
    for i in range(1, count):
        out[i] = middle[(pixels == i) & solid].sum(0)
    return out
