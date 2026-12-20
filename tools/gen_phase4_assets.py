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


def gen_boss_rig_assets():
    """Generate articulated Mecha-Dragon boss parts for Phase 4C Skeletal Boss scene."""
    # 1. boss_core.png (64x64): Armored hexagonal reactor hull with crimson trim & cyan eye core
    w, h = 64, 64
    core = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    cpx = core.load()
    # Clean 13-color palette (gunmetal ramp + crimson trim + glowing cyan core)
    METAL = [
        (24, 28, 42, 255),
        (46, 54, 78, 255),
        (78, 90, 122, 255),
        (124, 140, 178, 255),
        (192, 210, 238, 255),
    ]
    CRIMSON = [(110, 20, 34, 255), (188, 36, 54, 255), (248, 86, 86, 255)]
    CYAN = [(24, 148, 218, 255), (86, 224, 255, 255), (232, 252, 255, 255)]
    GOLD = (248, 206, 82, 255)

    for y in range(h):
        for x in range(w):
            dx = x - 31.5
            dy = y - 31.5
            ax = abs(dx)
            ay = abs(dy)
            # Swept armored mecha-dragon silhouette (horns + wide shoulders + lower carapace)
            in_body = (ax * 0.85 + ay * 0.95) < 33.0 and ax < 29.0 and ay < 28.0
            in_horn = (y < 14 and ax > 10.0 and ax < 22.0 and (ax - (14 - y) * 0.7) < 16.0)
            if not (in_body or in_horn):
                continue

            # Lighting direction from upper-left
            shade = 0.55 - (dx * 0.012) - (dy * 0.014)
            dist_c = math.sqrt(dx * dx + (dy - 4.0) ** 2)

            if dist_c < 9.5:
                # Glowing central reactor core
                if dist_c < 3.6:
                    cpx[x, y] = CYAN[2]
                elif dist_c < 6.4:
                    cpx[x, y] = CYAN[1]
                elif dist_c < 8.2:
                    cpx[x, y] = CYAN[0]
                else:
                    cpx[x, y] = GOLD
            elif abs(dy + 11.0) < 3.2 and ax < 14.0 and ax > 2.5:
                # Twin glowing crimson optical visor slits
                cpx[x, y] = CRIMSON[2] if ax < 9.0 else CRIMSON[1]
            elif in_horn:
                cpx[x, y] = GOLD if dy < -24.0 else CRIMSON[1]
            else:
                # Armor panel seams and beveled rim
                edge = max(ax / 29.0, ay / 28.0, (ax * 0.85 + ay * 0.95) / 33.0)
                if edge > 0.88:
                    cpx[x, y] = METAL[0]
                elif edge > 0.78 and (ay < 12.0 or dy > 8.0):
                    cpx[x, y] = CRIMSON[1] if shade > 0.45 else CRIMSON[0]
                elif abs(dx) < 1.3 or abs(dy + 4.0) < 1.1:
                    cpx[x, y] = METAL[0]
                else:
                    lvl = max(0, min(4, int(shade * 4.8)))
                    cpx[x, y] = METAL[lvl]
    core.save(OUT_DIR / "boss_core.png")

    # 2. boss_joint.png (16x16): Shaded metallic limb segment / shoulder sphere
    joint = Image.new("RGBA", (16, 16), (0, 0, 0, 0))
    jpx = joint.load()
    for y in range(16):
        for x in range(16):
            dx = x - 7.5
            dy = y - 7.5
            r = math.sqrt(dx * dx + dy * dy)
            if r > 7.4:
                continue
            if r > 6.3:
                jpx[x, y] = METAL[0]
            else:
                # Specular highlight toward top-left
                hl = math.sqrt((dx + 2.3) ** 2 + (dy + 2.3) ** 2)
                if hl < 2.2:
                    jpx[x, y] = METAL[4]
                elif hl < 4.5:
                    jpx[x, y] = METAL[3]
                elif r < 2.8:
                    jpx[x, y] = CRIMSON[2]
                elif dx + dy < 2.5:
                    jpx[x, y] = METAL[2]
                else:
                    jpx[x, y] = METAL[1]
    joint.save(OUT_DIR / "boss_joint.png")

    # 3. boss_claw.png (16x16): Plasma gauntlet / diamond pincer claw
    claw = Image.new("RGBA", (16, 16), (0, 0, 0, 0))
    clpx = claw.load()
    CLAW_HOT = [(186, 48, 20, 255), (248, 134, 34, 255), (255, 224, 96, 255), (255, 252, 224, 255)]
    for y in range(16):
        for x in range(16):
            dx = x - 7.5
            dy = y - 7.5
            r = abs(dx) + abs(dy)
            if r > 8.2:
                continue
            if r > 7.0:
                clpx[x, y] = CLAW_HOT[0]
            elif r > 5.0:
                clpx[x, y] = CLAW_HOT[1]
            elif r > 2.6:
                clpx[x, y] = CLAW_HOT[2]
            else:
                clpx[x, y] = CLAW_HOT[3]
    claw.save(OUT_DIR / "boss_claw.png")

    # 4. boss_tail.png (16x16): Glowing electric cyan-violet energy tail orb
    tail = Image.new("RGBA", (16, 16), (0, 0, 0, 0))
    tpx = tail.load()
    TAIL_PAL = [
        (36, 18, 84, 255),
        (92, 34, 168, 255),
        (36, 152, 232, 255),
        (114, 234, 255, 255),
        (244, 254, 255, 255),
    ]
    for y in range(16):
        for x in range(16):
            dx = x - 7.5
            dy = y - 7.5
            r = math.sqrt(dx * dx + dy * dy)
            if r > 7.3:
                continue
            if r > 6.1:
                tpx[x, y] = TAIL_PAL[0]
            elif r > 4.6:
                tpx[x, y] = TAIL_PAL[1]
            elif r > 3.1:
                tpx[x, y] = TAIL_PAL[2]
            elif r > 1.6:
                tpx[x, y] = TAIL_PAL[3]
            else:
                tpx[x, y] = TAIL_PAL[4]
    tail.save(OUT_DIR / "boss_tail.png")


def gen_scaler3d_assets():
    """Generate 3D Super-Scaler & C-ROM Flipbook assets for Phase 4D."""
    # 1. portal_flipbook.png (1024x64 = 16 frames of 64x64): Swirling 3D energy vortex
    fw, fh, nframes = 64, 64, 16
    portal = Image.new("RGBA", (fw * nframes, fh), (0, 0, 0, 0))
    ppx = portal.load()
    # Clean 13-color luminous vortex palette
    V_PAL = [
        (22, 8, 56, 255),
        (48, 16, 114, 255),
        (92, 26, 178, 255),
        (164, 42, 224, 255),
        (232, 76, 212, 255),
        (36, 128, 228, 255),
        (56, 198, 248, 255),
        (134, 238, 255, 255),
        (240, 252, 255, 255),
        (255, 226, 120, 255),
    ]
    for f in range(nframes):
        ox = f * fw
        phase = f * (2.0 * math.pi / nframes)
        pulse = 1.0 + 0.06 * math.sin(phase * 2.0)
        for y in range(fh):
            for x in range(fw):
                dx = (x - 31.5) / 29.0
                dy = (y - 31.5) / 29.0
                r = math.sqrt(dx * dx + dy * dy) / pulse
                if r > 1.0:
                    continue
                ang = math.atan2(dy, dx)
                # 3-arm logarithmic plasma spiral rotating smoothly across 16 frames
                spiral = math.sin(3.0 * ang + 6.5 * r - phase * 2.0)
                ring = math.sin(10.0 * r - phase * 2.0)
                if r < 0.22:
                    # Bright singularity core
                    ppx[ox + x, y] = V_PAL[8] if r < 0.12 else V_PAL[7]
                elif r > 0.86:
                    # Event horizon rim with orbiting golden sparks
                    spark = math.sin(4.0 * ang - phase)
                    if spark > 0.82:
                        ppx[ox + x, y] = V_PAL[9]
                    elif r < 0.94:
                        ppx[ox + x, y] = V_PAL[6] if spiral > 0.0 else V_PAL[3]
                    else:
                        ppx[ox + x, y] = V_PAL[1]
                else:
                    val = spiral * 0.65 + ring * 0.35 + (1.0 - r) * 0.6
                    if val > 1.05:
                        ppx[ox + x, y] = V_PAL[8]
                    elif val > 0.78:
                        ppx[ox + x, y] = V_PAL[7]
                    elif val > 0.50:
                        ppx[ox + x, y] = V_PAL[6]
                    elif val > 0.24:
                        ppx[ox + x, y] = V_PAL[5] if spiral > 0.0 else V_PAL[4]
                    elif val > -0.05:
                        ppx[ox + x, y] = V_PAL[3]
                    elif val > -0.35:
                        ppx[ox + x, y] = V_PAL[2]
                    elif val > -0.65:
                        ppx[ox + x, y] = V_PAL[1]
                    else:
                        ppx[ox + x, y] = V_PAL[0]
    portal.save(OUT_DIR / "portal_flipbook.png")

    # 2. drone_360.png (80x16 = 5 frames of 16x16 covering yaw 0..180 deg)
    # Rendered by rotating a 3D ellipsoid hull + front visor + rear ion thruster + wing pods
    drone = Image.new("RGBA", (80, 16), (0, 0, 0, 0))
    dpx = drone.load()
    D_HULL = [(36, 44, 66, 255), (78, 94, 128, 255), (142, 166, 206, 255), (218, 232, 248, 255)]
    D_VISOR = [(220, 44, 32, 255), (255, 194, 68, 255)]
    D_THRUST = [(32, 178, 248, 255), (216, 250, 255, 255)]
    D_WING = [(154, 34, 64, 255), (228, 76, 98, 255)]

    for f in range(5):
        ox = f * 16
        yaw = f * (math.pi / 4.0)  # 0, 45, 90, 135, 180 degrees
        cy, sy = math.cos(yaw), math.sin(yaw)
        for y in range(16):
            for x in range(16):
                # Screen-space sample in [-1, 1]
                sx = (x - 7.5) / 6.8
                sy_p = (y - 7.5) / 6.8
                # Central metallic body sphere (radius 0.72) + protruding side wings
                r2 = sx * sx + sy_p * sy_p
                hit_body = r2 <= 0.56
                # Check rotated side wing pods (local x = +/-0.82, y = 0, z = 0)
                wx_l, wz_l = -0.82 * cy, -0.82 * sy
                wx_r, wz_r = 0.82 * cy, 0.82 * sy
                hit_wl = ((sx - wx_l) ** 2 + (sy_p * 1.4) ** 2) <= 0.13
                hit_wr = ((sx - wx_r) ** 2 + (sy_p * 1.4) ** 2) <= 0.13

                if hit_body:
                    sz = math.sqrt(max(0.0, 0.56 - r2))
                    # Transform surface point back into drone local space (inverse yaw)
                    lx = sx * cy - sz * sy
                    lz = sx * sy + sz * cy
                    # Front optic visor (+Z local face)
                    if lz > 0.34 and abs(sy_p) < 0.24 and abs(lx) < 0.42:
                        dpx[ox + x, y] = D_VISOR[1] if abs(lx) < 0.18 else D_VISOR[0]
                    # Rear glowing ion thruster (-Z local face)
                    elif lz < -0.36 and (lx * lx + sy_p * sy_p) < 0.14:
                        dpx[ox + x, y] = D_THRUST[1] if (lx * lx + sy_p * sy_p) < 0.05 else D_THRUST[0]
                    else:
                        # Directional lighting from upper-left-front
                        ndotl = max(0.0, (-0.4 * sx - 0.5 * sy_p + 0.75 * sz) / 0.75)
                        lvl = min(3, int(ndotl * 3.8))
                        dpx[ox + x, y] = D_HULL[lvl]
                elif hit_wl or hit_wr:
                    front_wing = (wz_l >= 0.0 and hit_wl) or (wz_r >= 0.0 and hit_wr)
                    dpx[ox + x, y] = D_WING[1] if front_wing else D_WING[0]
    drone.save(OUT_DIR / "drone_360.png")

    # 3. pillar_3d.png (16x16): Neon-cyan cyber canyon pylon / beacon
    pillar = Image.new("RGBA", (16, 16), (0, 0, 0, 0))
    plpx = pillar.load()
    P_BODY = [(22, 18, 44, 255), (48, 40, 88, 255), (86, 74, 142, 255)]
    P_NEON = [(32, 198, 248, 255), (186, 248, 255, 255), (255, 96, 188, 255)]
    for y in range(16):
        for x in range(16):
            if x < 2 or x > 13:
                continue
            if y < 2 or y > 13:
                plpx[x, y] = P_NEON[2] if (4 <= x <= 11) else P_BODY[0]
            elif x == 2 or x == 13:
                plpx[x, y] = P_NEON[0]
            elif x == 3 or x == 12:
                plpx[x, y] = P_BODY[0]
            elif 6 <= x <= 9 and (y % 4 != 0):
                plpx[x, y] = P_NEON[1] if (x == 7 or x == 8) else P_NEON[0]
            else:
                plpx[x, y] = P_BODY[2] if x < 8 else P_BODY[1]
    pillar.save(OUT_DIR / "pillar_3d.png")


def gen_copper_and_ship_assets():
    """Generate crisp OutRun road, sports car, water reflection, tunnel, and 3D starfighter."""
    # 1. copper_road.png (384x64): Classic OutRun 3D highway strip (32px tileable Y stripe pair)
    w, h = 384, 64
    road = Image.new("RGBA", (w, h), (0, 0, 0, 255))
    rpx = road.load()
    GRASS_LT = (44, 176, 68, 255)
    GRASS_DK = (28, 134, 52, 255)
    CURB_RED = (232, 42, 42, 255)
    CURB_WHT = (248, 248, 248, 255)
    ASPH_LT = (74, 78, 92, 255)
    ASPH_DK = (58, 62, 74, 255)
    LANE_YEL = (252, 214, 56, 255)
    EDGE_WHT = (224, 228, 236, 255)

    for y in range(h):
        band = (y % 32) < 16
        for x in range(w):
            dx = abs(x - 191.5)
            if dx > 86.0:
                # Lush alternating grass verges with subtle mowing strips
                rpx[x, y] = GRASS_LT if band else GRASS_DK
            elif dx > 74.0:
                # Classic red & white alternating OutRun rumble curbs
                rpx[x, y] = CURB_RED if band else CURB_WHT
            elif dx > 71.0:
                # Crisp white shoulder edge line
                rpx[x, y] = EDGE_WHT
            elif dx < 3.2 and ((y % 32) < 14):
                # Dashed golden-yellow center highway divider
                rpx[x, y] = LANE_YEL
            else:
                # Charcoal asphalt with subtle alternating texture bands
                rpx[x, y] = ASPH_LT if band else ASPH_DK
    road.save(OUT_DIR / "copper_road.png")

    # 2. copper_car.png (48x32): Sleek red OutRun-style rear-view arcade sports coupe
    car = Image.new("RGBA", (48, 32), (0, 0, 0, 0))
    cpx = car.load()
    C_OUT = (20, 14, 24, 255)
    C_TIRE = (34, 36, 44, 255)
    C_RED_DK = (144, 18, 28, 255)
    C_RED = (218, 32, 42, 255)
    C_RED_HI = (252, 108, 96, 255)
    C_GLASS = (44, 82, 134, 255)
    C_GL_HI = (138, 206, 248, 255)
    C_TAIL = (255, 224, 72, 255)
    C_CHROME = (204, 214, 228, 255)

    for y in range(32):
        for x in range(48):
            dx = abs(x - 23.5)
            # Ground shadow underneath car
            if 26 <= y <= 30 and dx <= 21.0:
                cpx[x, y] = C_OUT
            # Wide rear tires (left and right)
            if 20 <= y <= 29 and 11.5 <= dx <= 19.5:
                cpx[x, y] = C_TIRE if y < 28 else C_OUT
            # Main lower rear fender & bumper
            if 13 <= y <= 25 and dx <= (20.5 - max(0.0, (16 - y) * 0.6)):
                if y == 13 or y == 25 or dx > 19.3:
                    cpx[x, y] = C_OUT
                elif 16 <= y <= 19 and 9.0 <= dx <= 17.5:
                    # Bright glowing amber/red wrap-around tail-lights
                    cpx[x, y] = C_TAIL if dx > 13.5 else C_RED_HI
                elif 21 <= y <= 23 and 5.0 <= dx <= 8.5:
                    # Twin chrome exhaust ports
                    cpx[x, y] = C_CHROME if y == 22 else C_OUT
                elif 21 <= y <= 23 and dx <= 3.5:
                    # Rear license plate highlight
                    cpx[x, y] = C_TAIL
                elif y <= 15:
                    cpx[x, y] = C_RED_HI
                elif y >= 22:
                    cpx[x, y] = C_RED_DK
                else:
                    cpx[x, y] = C_RED
            # Cabin roof & tinted rear windshield
            if 5 <= y <= 13 and dx <= (11.5 + (y - 5) * 0.85):
                if y == 5 or dx > (10.3 + (y - 5) * 0.85):
                    cpx[x, y] = C_OUT
                elif y == 6:
                    cpx[x, y] = C_RED_HI
                elif 7 <= y <= 11 and dx <= (9.0 + (y - 7) * 0.6):
                    cpx[x, y] = C_GL_HI if (y == 8 and x < 26) else C_GLASS
                else:
                    cpx[x, y] = C_RED
            # Wide rear racing spoiler
            if 11 <= y <= 13 and dx <= 21.5 and dx >= 14.5:
                cpx[x, y] = C_RED_HI if y == 11 else C_RED_DK
    car.save(OUT_DIR / "copper_car.png")

    # 3. copper_sun.png (32x32): OutRun retro synthwave slatted golden-orange setting sun
    sun = Image.new("RGBA", (32, 32), (0, 0, 0, 0))
    spx = sun.load()
    SUN_RAMP = [
        (255, 250, 184, 255),
        (255, 224, 96, 255),
        (255, 168, 52, 255),
        (244, 96, 56, 255),
        (206, 42, 82, 255),
    ]
    for y in range(32):
        for x in range(32):
            dx = x - 15.5
            dy = y - 15.5
            if dx * dx + dy * dy <= 14.5 * 14.5:
                # Classic retro sunset horizontal cut lines on lower half
                if y >= 19 and (y % 4 == 0):
                    continue
                idx = min(4, int((y / 32.0) * 5.0))
                spx[x, y] = SUN_RAMP[idx]
    sun.save(OUT_DIR / "copper_sun.png")

    # 4. copper_water.png (384x64): Shimmering sunset ocean & reflected sun-pillar texture
    water = Image.new("RGBA", (384, 64), (0, 0, 0, 255))
    wpx = water.load()
    W_DEEP = (10, 26, 68, 255)
    W_MID = (18, 52, 108, 255)
    W_LIGHT = (34, 96, 154, 255)
    W_FOAM = (86, 162, 206, 255)
    W_MTN = (32, 14, 54, 255)
    W_SUN1 = (255, 228, 126, 255)
    W_SUN2 = (248, 152, 72, 255)
    W_SUN3 = (196, 76, 84, 255)

    for y in range(64):
        wave_band = (y % 8) < 3
        for x in range(384):
            dx = abs(x - 191.5)
            # Upside-down reflected mountain silhouettes near top of water strip
            mtn_h = 10.0 + 12.0 * abs(math.sin(x * 0.022 + 0.5)) + 6.0 * math.sin(x * 0.055)
            # Reflected golden sun-pillar shimmering down the center
            sun_w = 24.0 + (y * 0.35) + 6.0 * math.sin(y * 0.45)
            if dx < sun_w * 0.38 and ((y % 4) != 3):
                wpx[x, y] = W_SUN1 if y < 34 else W_SUN2
            elif dx < sun_w * 0.72 and ((y % 4) < 2):
                wpx[x, y] = W_SUN2 if y < 40 else W_SUN3
            elif dx < sun_w and ((y % 6) < 2):
                wpx[x, y] = W_SUN3
            elif y < mtn_h and dx > sun_w * 0.65:
                wpx[x, y] = W_MTN if (y % 4 != 0) else W_DEEP
            else:
                # Shimmering horizontal ocean wave bands
                if wave_band and ((x + y * 5) % 24) < 10:
                    wpx[x, y] = W_FOAM if y < 18 else W_LIGHT
                elif (y % 4) < 2:
                    wpx[x, y] = W_MID
                else:
                    wpx[x, y] = W_DEEP
    water.save(OUT_DIR / "copper_water.png")

    # 5. copper_tunnel.png (384x32): Sci-fi neon hyperspace corridor ribs & energy grid
    tun = Image.new("RGBA", (384, 32), (0, 0, 0, 255))
    tpx = tun.load()
    T_BG1 = (12, 8, 32, 255)
    T_BG2 = (24, 16, 56, 255)
    T_RING = (46, 214, 255, 255)
    T_RING_HI = (220, 250, 255, 255)
    T_RAIL = (244, 68, 178, 255)
    T_GLOW = (128, 36, 148, 255)

    for y in range(32):
        ring_line = (y == 0 or y == 1 or y == 16)
        for x in range(384):
            dx = abs(x - 191.5)
            rail = ((x % 32) < 3)
            if ring_line:
                tpx[x, y] = T_RING_HI if (y == 0 and dx < 120) else T_RING
            elif rail:
                tpx[x, y] = T_RAIL if ((y % 16) < 8) else T_GLOW
            elif (y % 16) < 8:
                tpx[x, y] = T_BG2
            else:
                tpx[x, y] = T_BG1
    tun.save(OUT_DIR / "copper_tunnel.png")

    # 6. ship_3d.png (32x16): Arcade Space Harrier / After Burner rear-view delta starfighter
    ship = Image.new("RGBA", (32, 16), (0, 0, 0, 0))
    shpx = ship.load()
    S_OUT = (18, 20, 36, 255)
    S_BODY = (168, 186, 218, 255)
    S_HI = (238, 246, 255, 255)
    S_WING = (64, 114, 198, 255)
    S_TIP = (232, 52, 74, 255)
    S_ENG = (74, 236, 255, 255)
    S_ENG2 = (255, 244, 168, 255)

    for y in range(16):
        for x in range(32):
            dx = abs(x - 15.5)
            # Swept delta wings + central fuselage + vertical stabilizer fin
            in_fin = (y <= 6 and dx <= 1.8)
            in_hull = (4 <= y <= 13 and dx <= (4.0 + (y - 4) * 1.4))
            if not (in_fin or in_hull):
                continue
            if y == 13 or (in_hull and dx > (2.8 + (y - 4) * 1.4)):
                shpx[x, y] = S_OUT
            elif in_fin:
                shpx[x, y] = S_TIP if y <= 2 else S_HI
            elif 9 <= y <= 12 and 2.0 <= dx <= 5.5:
                # Glowing twin cyan/white ion afterburners
                shpx[x, y] = S_ENG2 if (10 <= y <= 11 and 3.0 <= dx <= 4.5) else S_ENG
            elif dx > 11.0:
                shpx[x, y] = S_TIP
            elif dx > 6.5:
                shpx[x, y] = S_WING
            elif y <= 7:
                shpx[x, y] = S_HI
            else:
                shpx[x, y] = S_BODY
    ship.save(OUT_DIR / "ship_3d.png")


def main():
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    gen_highcolor_vista()
    gen_emblem_normal_lit()
    gen_orb_normal_lit()
    gen_crystal_auto4()
    gen_boss_rig_assets()
    gen_scaler3d_assets()
    gen_copper_and_ship_assets()
    print(f"Generated Phase 4 showcase assets in {OUT_DIR}")


if __name__ == "__main__":
    main()
