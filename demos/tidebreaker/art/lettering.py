"""lettering.py - Letters, the title, portraits, the weather"""

import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / 'tools'))
from genfont import char_to_pixels  # noqa: E402

import boss  # noqa: E402
import hero  # noqa: E402
from pixels import Palette, noise, save, save_indexed, sheet  # noqa: E402
from render import render, to_pixels  # noqa: E402

LETTERS = Palette('letters', line='100820 402060', tone='1868c0 28a0e8 60d0f8 b0f0ff ffffff',
                  hot='a02040 e84848 f88840 f8d060')
TITLE = Palette('title', line='080418 281048', sky='1840a0 3088e0 88d0f8 f0ffff',
                land='401030 902838 e06030 f8a840 fff0a0', edge='ffffff 7080c0', sea='38e0d0 107890')
RAIN = Palette('rain', drop='6080c0 a0c0f0 e0f0ff')
BOLT = Palette('bolt', core='ffffff c0d8ff 7088f0 4040a0')
FRAME = Palette('portrait_back', back='181038 382058 602868')


def scale2x(a):
    """Twice as large, with round corners"""
    p = np.pad(a, 1)
    c, up, down, left, right = p[1:-1, 1:-1], p[:-2, 1:-1], p[2:, 1:-1], p[1:-1, :-2], p[1:-1, 2:]
    edge = (up != down) & (left != right)
    out = np.zeros((2 * a.shape[0], 2 * a.shape[1]), a.dtype)
    out[0::2, 0::2] = np.where(edge & (left == up), left, c)
    out[0::2, 1::2] = np.where(edge & (up == right), right, c)
    out[1::2, 0::2] = np.where(edge & (left == down), left, c)
    out[1::2, 1::2] = np.where(edge & (down == right), right, c)
    return out


def glyph(char, width, height, slant):
    """A letter as a mask, `slant` pixels further right at the top"""
    a = np.array(char_to_pixels(char), int)
    for _ in range(3):
        a = scale2x(a)
    columns = np.where(a.any(0))[0]
    if len(columns):
        a = a[:, columns[0]:columns[-1] + 1]
    rows = np.where(np.array(char_to_pixels('H')).any(1))[0]
    a = a[rows[0] * 8:(rows[-1] + 1) * 8]
    ys = (np.arange(height) + 0.5) / height * a.shape[0]
    out = np.zeros((height, width + slant), int)
    for y in range(height):
        shift = slant * (1 - (y + 0.5) / height)
        xs = (np.arange(width + slant) + 0.5 - shift) / width * a.shape[1]
        inside = (xs >= 0) & (xs < a.shape[1])
        out[y, inside] = a[int(ys[y]), xs[inside].astype(int)]
    return out


def grow(mask, r=1, square=True):
    out = mask.copy()
    for _ in range(r):
        p = np.pad(out, 1)
        near = p[1:-1, 1:-1] | p[:-2, 1:-1] | p[2:, 1:-1] | p[1:-1, :-2] | p[1:-1, 2:]
        if square:
            near |= p[:-2, :-2] | p[2:, 2:] | p[:-2, 2:] | p[2:, :-2]
        out = near
    return out


def letters(ramp):
    """16x32 characters from the space to '_'"""
    c = LETTERS
    frames = []
    for code in range(0x20, 0x60):
        f = np.zeros((32, 16), np.int32)
        if code != 0x20:
            narrow = chr(code) in "I!.,:;'()[]|1"
            mask = np.zeros((32, 16), bool)
            m = glyph(chr(code), 7 if narrow else 11, 24, 3) > 0
            mask[4:28, (3 if narrow else 1):(3 if narrow else 1) + m.shape[1]] = m
            shades = np.array(ramp)[(np.arange(32) - 4).clip(0, 23) * len(ramp) // 24]
            f[grow(mask)] = c.line[0]
            f = np.where(mask, shades[:, None], f)
            top = mask & ~np.roll(mask, 1, 0)
            f[top] = c.tone[4]
        frames.append(f)
    return frames


def title():
    """Chrome letters: the sky above, a horizon, and land below"""
    text, width, height, slant, gap = 'TIDEBREAKER', 23, 44, 9, 1
    c = TITLE
    out = np.zeros((64, 288), np.int32)
    mask = np.zeros((64, 288), bool)
    x = 8
    for char in text:
        wide = 9 if char == 'I' else width
        m = glyph(char, wide, height, slant) > 0
        mask[8:8 + height, x:x + m.shape[1]] |= m
        x += wide + gap
    shade = np.zeros(64, int)
    bands = [(c.sky[0], 4), (c.sky[1], 6), (c.sky[2], 6), (c.sky[3], 5), (c.land[0], 3),
             (c.land[1], 5), (c.land[2], 6), (c.land[3], 5), (c.land[4], 4)]
    y = 8
    for color, tall in bands:
        shade[y:y + tall] = color
        y += tall
    around = grow(mask, 2)
    shadow = np.zeros_like(mask)
    shadow[4:, 4:] = grow(mask, 1)[:-4, :-4]
    out[shadow] = c.line[1]
    out[around] = c.line[0]
    out = np.where(mask, shade[:, None], out)
    lit = mask & (~np.roll(mask, 1, 0) | ~np.roll(mask, 1, 1))
    dim = mask & (~np.roll(mask, -1, 0) | ~np.roll(mask, -1, 1))
    out[dim] = c.edge[1]
    out[lit] = c.edge[0]
    # A wave cuts through the letters
    xs = np.arange(288)
    wave = 36 + 5.5 * np.sin(xs / 288 * 6 * np.pi) + 2 * np.sin(xs / 288 * 14 * np.pi + 1)
    for i in xs:
        a = int(round(wave[i]))
        for y in range(a, a + 5):
            if mask[y, i]:
                out[y, i] = c.sea[0] if y < a + 2 else c.sea[1]
            elif around[y, i]:
                out[y, i] = c.line[0]
    save('title', out, c)


def rain():
    """64x64 streaks that repeat in all directions, and fall by a quarter in each frame"""
    rng = np.random.default_rng(2)
    frames = [np.zeros((64, 64), np.int32) for _ in range(4)]
    for _ in range(15):
        x0, y0, length = rng.integers(0, 64), rng.integers(0, 64), rng.integers(6, 15)
        color = RAIN.drop[int(rng.choice([0, 0, 1, 1, 2]))]
        for i, f in enumerate(frames):
            for k in range(length):
                y = y0 + i * 16 + k
                f[y % 64, (x0 - (y - y0) // 2) % 64] = color
    save('rain', sheet(frames), RAIN)


def bolt():
    c = BOLT.core
    frames = []
    for seed in (4, 9):
        rng = np.random.default_rng(seed)
        f = np.zeros((128, 64), np.int32)

        def branch(x, y, end, thick, drift):
            while y < end:
                step = int(rng.integers(4, 10))
                nx = np.clip(x + drift + rng.normal(0, 6), 4, 59)
                for k in range(step):
                    if y + k >= 128:
                        break
                    px = x + (nx - x) * k / step
                    for w, color in ((thick + 3, c[3]), (thick + 1.5, c[2]), (thick, c[1]),
                                     (thick - 1, c[0])):
                        if w <= 0:
                            continue
                        a, b = int(px - w / 2), int(px + w / 2) + 1
                        row = f[y + k, max(a, 0):b]
                        row[:] = np.where((row == 0) | (row > color), color, row)
                x, y = nx, y + step
                if thick > 2 and rng.random() < 0.28:
                    branch(x, y, min(y + int(rng.integers(20, 46)), 124), thick - 1.6,
                           rng.choice([-4, 4]))

        branch(32, 0, 128, 3, 0)
        frames.append(f)
    save('bolt', sheet(frames), BOLT)


def portraits():
    model = hero.hero(near=(0, 0), far=(0, 0), near_arm=(20, 40), far_arm=(-10, 40), lean=4,
                      twist=-6)
    h = to_pixels(render(model, (32, 32), (14, -72), yaw=42, pitch=4, zoom=1.7), hero.RAMPS,
                  outline=hero.P.line[0], crease=3)
    save('portrait_hero', h, hero.PALETTE)
    save('portrait_boss', boss.portrait(), boss.PALETTE)


def fonts():
    """
    For the fix layer, 32 characters per line. The letters are color 1, as the palettes
    of the text have it, with a shadow in color 2, or on a ground of color 2 for boxes
    """
    letters_ = [np.array(char_to_pixels(chr(c)), dtype=np.uint8) for c in range(32, 128)]
    text = np.vstack([np.hstack(letters_[i:i + 32]) for i in range(0, 96, 32)])
    shadow = np.zeros_like(text)
    for y in range(0, text.shape[0], 8):
        for x in range(0, text.shape[1], 8):
            cell = text[y:y + 8, x:x + 8]
            dark = np.zeros_like(cell)
            dark[:, 1:] |= cell[:, :-1]
            dark[1:, :] |= cell[:-1, :]
            dark[1:, 1:] |= cell[:-1, :-1]
            shadow[y:y + 8, x:x + 8] = np.where(cell, 1, dark * 2)
    colors = Palette('fonts', letter='f8f8f8', ground='100828')
    save_indexed('font', shadow, colors)
    save_indexed('font_box', np.where(text, 1, 2), colors)


def make():
    fonts()
    c = LETTERS
    save('letters', sheet(letters([c.tone[3], c.tone[2], c.tone[2], c.tone[1], c.tone[1], c.tone[0]]),
                          16), c)
    save('letters_hot', sheet(letters([c.hot[3], c.hot[3], c.hot[2], c.hot[2], c.hot[1], c.hot[0]]),
                              16), c)
    title()
    rain()
    bolt()
    portraits()


if __name__ == '__main__':
    make()
