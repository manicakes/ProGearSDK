#!/usr/bin/env python3
# This file is part of ProGearSDK.
# Copyright (c) 2024-2025 ProGearSDK contributors
# SPDX-License-Identifier: MIT

"""Generate procedural showcase artwork for Phase 4 demos.

Produces crisp, deterministic PNGs in demos/showcase/assets/:
- highcolor_vista.png       (320x224 painterly twilight nebula for mode: highcolor)
- emblem_diffuse.png / _normal.png  (96x96 3D beveled shield relief for mode: normal_lit)
- orb_diffuse.png / _normal.png     (64x64 metallic sphere for mode: normal_lit)
- crystal_auto4.png         (128x32 4-frame hardware auto-animated plasma crystal)
"""

import math
import os
from pathlib import Path
from PIL import Image

OUT_DIR = Path(__file__).resolve().parent.parent / "demos" / "showcase" / "assets"


def clamp_u8(v):
    return max(0, min(255, int(round(v))))


def encode_normal(nx, ny, nz):
    """Encode screen-space unit normal (+X right, +Y down, +Z toward viewer) into RGB."""
    length = math.sqrt(nx * nx + ny * ny + nz * nz)
    if length > 1e-6:
        nx, ny, nz = nx / length, ny / length, nz / length
    else:
        nx, ny, nz = 0.0, 0.0, 1.0
    return (
        clamp_u8(nx * 127.0 + 128.0),
        clamp_u8(ny * 127.0 + 128.0),
        clamp_u8(nz * 127.0 + 128.0),
        255,
    )


def gen_highcolor_vista():
    """320x224 painterly nebula + aurora + silhouetted temple vista (high-color showcase)."""
    w, h = 320, 224
    img = Image.new("RGBA", (w, h))
    px = img.load()

    # Smooth twilight sky stops (y_norm -> RGB)
    sky_stops = [
        (0.00, (10, 6, 34)),
        (0.25, (24, 14, 68)),
        (0.48, (72, 22, 92)),
        (0.64, (168, 46, 98)),
        (0.76, (238, 114, 68)),
        (0.84, (252, 198, 92)),
        (1.00, (36, 22, 48)),
    ]

    def sample_sky(t):
        for i in range(len(sky_stops) - 1):
            t0, c0 = sky_stops[i]
            t1, c1 = sky_stops[i + 1]
            if t <= t1:
                u = (t - t0) / max(1e-6, t1 - t0)
                return (
                    c0[0] + (c1[0] - c0[0]) * u,
                    c0[1] + (c1[1] - c0[1]) * u,
                    c0[2] + (c1[2] - c0[2]) * u,
                )
        return sky_stops[-1][1]

    horizon_y = 172

    for y in range(h):
        for x in range(w):
            if y < horizon_y:
                t = y / float(horizon_y)
                r, g, b = sample_sky(t * 0.84)

                # Swirling emerald/cyan aurora ribbons in upper sky
                a_center1 = 44.0 + 18.0 * math.sin(x * 0.025 + 0.6) + 8.0 * math.sin(x * 0.06)
                d1 = abs(y - a_center1)
                if d1 < 28.0:
                    w1 = math.exp(-(d1 * d1) / 210.0) * (0.55 + 0.45 * math.sin(x * 0.04))
                    r += 24.0 * w1
                    g += 210.0 * w1
                    b += 195.0 * w1

                a_center2 = 76.0 + 14.0 * math.cos(x * 0.02 - 0.5)
                d2 = abs(y - a_center2)
                if d2 < 26.0:
                    w2 = math.exp(-(d2 * d2) / 180.0) * (0.5 + 0.5 * math.cos(x * 0.035 + 1.0))
                    r += 165.0 * w2
                    g += 62.0 * w2
                    b += 225.0 * w2

                # Luminous setting sun/nebula orb behind center-left horizon
                sx, sy = 76.0, 148.0
                sd = math.sqrt((x - sx) ** 2 + (y - sy) ** 2)
                if sd < 62.0:
                    glow = math.exp(-(sd * sd) / 720.0)
                    r += 190.0 * glow
                    g += 130.0 * glow
                    b += 55.0 * glow
                if sd < 20.0:
                    core = 1.0 - sd / 20.0
                    r += 90.0 * core
                    g += 105.0 * core
                    b += 70.0 * core

                # Distant mountain silhouettes with subtle atmospheric rim tint
                m_far = 148.0 - 26.0 * abs(math.sin(x * 0.017 + 0.8)) - 10.0 * math.sin(x * 0.05)
                m_near = 160.0 - 18.0 * abs(math.sin(x * 0.029 - 1.1)) - 7.0 * math.cos(x * 0.07)
                if y >= m_near:
                    depth = (y - m_near) / max(1.0, horizon_y - m_near)
                    r = 32.0 + 18.0 * (1.0 - depth)
                    g = 16.0 + 10.0 * (1.0 - depth)
                    b = 46.0 + 22.0 * (1.0 - depth)
                elif y >= m_far:
                    depth = (y - m_far) / max(1.0, horizon_y - m_far)
                    r = 62.0 + 28.0 * (1.0 - depth)
                    g = 24.0 + 16.0 * (1.0 - depth)
                    b = 76.0 + 24.0 * (1.0 - depth)
                else:
                    # Crisp stars in upper zenith
                    if y < 95 and ((x * 73 + y * 151) & 255) == 0:
                        r, g, b = min(255, r + 150), min(255, g + 160), min(255, b + 190)
            else:
                # Reflective twilight temple water/marble floor with warm sun & cyan reflections
                dy = (y - horizon_y) / float(h - horizon_y)
                r = 36.0 * (1.0 - dy * 0.65) + 12.0
                g = 20.0 * (1.0 - dy * 0.65) + 10.0
                b = 58.0 * (1.0 - dy * 0.50) + 18.0

                # Shimmering sun reflection streak on left
                ripple = 5.0 * math.sin(y * 0.55)
                dx_sun = abs((x - 76.0) + ripple)
                sun_w = 18.0 + dy * 28.0
                if dx_sun < sun_w:
                    sf = (1.0 - dx_sun / sun_w) ** 2 * (1.0 - dy * 0.45)
                    r += 210.0 * sf
                    g += 125.0 * sf
                    b += 45.0 * sf

                # Cyan crystal reflection on right
                dx_cyn = abs((x - 246.0) - ripple * 0.7)
                cyn_w = 22.0 + dy * 24.0
                if dx_cyn < cyn_w:
                    cf = (1.0 - dx_cyn / cyn_w) ** 2 * (1.0 - dy * 0.35)
                    r += 20.0 * cf
                    g += 165.0 * cf
                    b += 205.0 * cf

                # Subtle horizontal stone/water tile grooves
                if (y - horizon_y) % 9 == 0:
                    r *= 0.80
                    g *= 0.80
                    b *= 0.85

            px[x, y] = (clamp_u8(r), clamp_u8(g), clamp_u8(b), 255)

    img.save(OUT_DIR / "highcolor_vista.png")


def gen_emblem_normal_lit():
    """96x96 3D beveled octagonal gold & slate shield relief (diffuse + tangent normal)."""
    size = 96
    cx = cy = (size - 1) / 2.0
    diff = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    norm = Image.new("RGBA", (size, size), (128, 128, 255, 0))
    dpx = diff.load()
    npx = norm.load()

    for y in range(size):
        for x in range(size):
            dx = x - cx
            dy = y - cy
            ax = abs(dx)
            ay = abs(dy)

            # Octagon signed distance: max(ax, ay, (ax + ay) / sqrt(2))
            oct_r = max(ax, ay, (ax + ay) * 0.70710678)
            if oct_r > 44.0:
                continue

            # Determine surface normal & material albedo by sculptural region
            # 1. Outer beveled gold frame (35..44)
            if oct_r > 35.0:
                # Pick dominant octagonal facet outward direction
                if (ax + ay) * 0.70710678 >= max(ax, ay) - 0.5:
                    fx = 0.7071 if dx >= 0 else -0.7071
                    fy = 0.7071 if dy >= 0 else -0.7071
                elif ax >= ay:
                    fx, fy = (1.0 if dx >= 0 else -1.0), 0.0
                else:
                    fx, fy = 0.0, (1.0 if dy >= 0 else -1.0)

                if oct_r > 40.0:
                    # Outer descending chamfer
                    nx, ny, nz = fx * 0.78, fy * 0.78, 0.62
                elif oct_r < 37.5:
                    # Inner bevel sloping into recessed medallion
                    nx, ny, nz = -fx * 0.72, -fy * 0.72, 0.69
                else:
                    # Flat gold crown
                    nx, ny, nz = fx * 0.12, fy * 0.12, 0.99

                albedo = (236, 188, 78)  # Sculpted gold/bronze

            else:
                # Inner recessed slate stone with raised 3D star-pyramid crystal relief
                # 4-pointed star / faceted diamond relief
                star_d = (ax + ay) * 0.85
                diag_d = max(ax, ay)
                if star_d < 26.0:
                    # Raised 4-facet beveled pyramid in center
                    if star_d < 8.0:
                        # Central rounded ruby/gold boss
                        r_boss = math.sqrt(dx * dx + dy * dy)
                        if r_boss < 7.5:
                            nx = dx / 9.0
                            ny = dy / 9.0
                            nz = math.sqrt(max(0.05, 1.0 - nx * nx - ny * ny))
                            albedo = (242, 108, 92)  # Central carved ruby gem
                        else:
                            nx = (0.75 if dx >= 0 else -0.75)
                            ny = (0.75 if dy >= 0 else -0.75)
                            nz = 0.55
                            albedo = (232, 194, 96)
                    else:
                        # Crisp 4-quadrant chiseled pyramid slopes
                        nx = 0.76 if dx >= 0 else -0.76
                        ny = 0.76 if dy >= 0 else -0.76
                        nz = 0.52
                        albedo = (224, 186, 92)
                elif diag_d < 28.0 and (ax < 6.0 or ay < 6.0):
                    # Cardinal raised cross bars with steep side bevels
                    if ax < 6.0:
                        nx = (0.80 if dx >= 0 else -0.80) if ax > 2.5 else 0.0
                        ny = (0.55 if dy >= 0 else -0.55) if ay > 24.0 else 0.0
                        nz = 0.65
                    else:
                        nx = (0.55 if dx >= 0 else -0.55) if ax > 24.0 else 0.0
                        ny = (0.80 if dy >= 0 else -0.80) if ay > 2.5 else 0.0
                        nz = 0.65
                    albedo = (198, 210, 224)  # Brushed steel bars
                else:
                    # Carved slate background with subtle radial dome curvature
                    nx = dx / 95.0
                    ny = dy / 95.0
                    nz = 0.96
                    albedo = (112, 134, 168)  # Blue-gray stone slab

            dpx[x, y] = (albedo[0], albedo[1], albedo[2], 255)
            npx[x, y] = encode_normal(nx, ny, nz)

    diff.save(OUT_DIR / "emblem_diffuse.png")
    norm.save(OUT_DIR / "emblem_normal.png")


def gen_orb_normal_lit():
    """64x64 sculpted metallic geodesic sphere with true analytical 3D normals."""
    size = 64
    cx = cy = (size - 1) / 2.0
    radius = 28.5
    diff = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    norm = Image.new("RGBA", (size, size), (128, 128, 255, 0))
    dpx = diff.load()
    npx = norm.load()

    for y in range(size):
        for x in range(size):
            dx = (x - cx) / radius
            dy = (y - cy) / radius
            r2 = dx * dx + dy * dy
            if r2 > 1.0:
                continue
            nz = math.sqrt(max(0.0, 1.0 - r2))
            nx, ny = dx, dy

            # Engraved metallic equatorial band + meridian grooves
            if abs(dy) < 0.14:
                albedo = (240, 198, 96)  # Gold equatorial ring
                if abs(dy) > 0.09:
                    ny += 0.45 if dy > 0 else -0.45
            else:
                albedo = (164, 216, 240)  # Chrome-cyan alloy shell

            dpx[x, y] = (albedo[0], albedo[1], albedo[2], 255)
            npx[x, y] = encode_normal(nx, ny, nz)

    diff.save(OUT_DIR / "orb_diffuse.png")
    norm.save(OUT_DIR / "orb_normal.png")


def gen_crystal_auto4():
    """128x32 (4 frames x 32x32) hardware auto-animated plasma crystal."""
    fw, fh = 32, 32
    img = Image.new("RGBA", (fw * 4, fh), (0, 0, 0, 0))
    px = img.load()

    # Palette colors (clean 10-color luminous cyan/magenta crystal ramp)
    for f in range(4):
        ox = f * fw
        phase = f * (math.pi * 0.5)
        for y in range(fh):
            for x in range(fw):
                dx = x - 15.5
                dy = y - 15.5
                # Tall diamond crystal silhouette
                diamond = abs(dx) / 9.5 + abs(dy) / 14.5
                if diamond <= 1.0:
                    # Animated plasma energy band sweeping upward across 4 frames
                    band = math.sin((y * 0.42) + phase)
                    core = 1.0 - diamond
                    bright = core * 0.65 + (band * 0.5 + 0.5) * 0.35
                    if dx < 0:
                        bright = min(1.0, bright + 0.14)  # Left facet brighter
                    if bright > 0.80:
                        col = (248, 252, 255, 255)
                    elif bright > 0.62:
                        col = (140, 244, 255, 255)
                    elif bright > 0.44:
                        col = (52, 196, 242, 255)
                    elif bright > 0.28:
                        col = (28, 118, 212, 255)
                    else:
                        col = (24, 52, 138, 255)
                    px[ox + x, y] = col
                else:
                    # Orbiting sparkle motes around the crystal
                    for m in range(2):
                        ang = phase + m * math.pi
                        mx = 15.5 + 11.5 * math.cos(ang)
                        my = 15.5 + 6.5 * math.sin(ang)
                        if (x - mx) ** 2 + (y - my) ** 2 <= 2.2:
                            px[ox + x, y] = (255, 232, 128, 255)

    img.save(OUT_DIR / "crystal_auto4.png")


def main():
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    gen_highcolor_vista()
    gen_emblem_normal_lit()
    gen_orb_normal_lit()
    gen_crystal_auto4()
    print(f"Generated Phase 4B showcase assets in {OUT_DIR}")


if __name__ == "__main__":
    main()
