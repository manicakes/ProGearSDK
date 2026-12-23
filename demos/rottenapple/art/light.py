"""
light.py - How light falls on drawings

NGDynLight lights palettes: each color has a direction in which its pixels face. The drawings have
no such thing, so this guesses one from where on a figure a color is, and how bright it is.
"""

from pathlib import Path

import numpy as np

import drawings

SRC = Path(__file__).resolve().parent.parent / 'src'

HEAD = '''/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* Written by art/make_art.py */

/* clang-format off */
'''


def normals(px):
    """Where every pixel would face if the figure was blown up like a balloon"""
    solid = (px > 0).astype(float)
    height = np.zeros(px.shape)
    for r in (2, 4, 8):
        soft = solid
        for _ in range(3):
            soft = sum(np.roll(soft, s, 0) for s in range(-r, r + 1)) / (2 * r + 1)
            soft = sum(np.roll(soft, s, 1) for s in range(-r, r + 1)) / (2 * r + 1)
        height += soft * r * 2.2
    dy, dx = np.gradient(height)
    n = np.dstack([-dx, dy, np.full(px.shape, 0.55)])
    return n / np.linalg.norm(n, axis=-1, keepdims=True)


def facing(pictures, colors, step=1):
    """
    The direction of each color. The painter had a light above in mind: light colors are where it
    falls, and dark ones are in the folds and below. That is most of it, and the rest is where on
    the body a color is found
    """
    total = np.zeros((16, 3))
    for px in pictures[::step]:
        n = normals(px)
        for c in range(1, 16):
            total[c] += n[px == c].sum(0)
    mean = total / np.maximum(np.linalg.norm(total, axis=1, keepdims=True), 1e-6)
    center = mean[1:].mean(0)
    light = drawings.lab(np.array(colors))[:, 0]
    out = np.zeros((16, 3))
    for c in range(1, len(colors) + 1):
        up = np.clip((light[c - 1] - 38) / 45, -0.75, 0.8)
        x, y = (mean[c, :2] - center[:2]) * 1.6
        v = np.array([np.clip(x, -0.6, 0.6), np.clip(up + y * 0.6, -0.9, 0.9), 0.62])
        out[c] = v / np.linalg.norm(v)
    return out


def material(p, light, name):
    """For NGDynLight: the colors as they are, and where they face. Highlights are in the drawing
    already, and without specular light the engine takes half of the time"""
    lines = [f'const NGDynLightMaterial {name} = {{', f'    .palette = NGPAL_{p.name.upper()},',
             '    .bucket_count = 15,', '    .specular = 0,', '    .buckets = {']
    for i in range(1, 16):
        color = p.colors[i] if i < len(p.colors) else (0, 0, 0)
        r, g, b = (v >> 3 for v in color)
        x, y, z = (int(round(v * 126)) for v in (light[i][0], -light[i][1], light[i][2]))
        lines.append(f'        {{{r}, {g}, {b}, {x}, {y}, {z}}},')
    return '\n'.join(lines + ['    },', '};', ''])
