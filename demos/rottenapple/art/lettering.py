"""lettering.py - Letters, the title and portraits"""

import numpy as np

import people
from city import smooth
from figure import Joints
from genfont import char_to_pixels  # city.py has set the path to it
from moves_foes import LORD
from moves_lou import IDLE
from pixels import Palette, noise, save, save_indexed, sheet
from render import Model, Tones, move, render, to_pixels, turn

LETTERS = Palette('letters', line='100818 3c1428', hot='b02020 e05020 f89828 f8d850 fffff0',
                  cold='1848a0 2890e0 78d8f8')
TITLE = Palette('title', line='0c0814 2c1024', gold='804010 c87818 f0b020 f8e070 fffce0',
                red='601020 a81c28 e03830 f87850', green='1c5028 48a038 a0e060', brown='5c3018')


def glyph(char, width, height, slant=0):
    """A letter as a mask, `slant` pixels further right at the top"""
    a = np.array(char_to_pixels(char), bool)
    for _ in range(3):
        a = smooth(a)
    columns = np.where(a.any(0))[0]
    if len(columns):
        a = a[:, columns[0]:columns[-1] + 1]
    rows = np.where(np.array(char_to_pixels('H')).any(1))[0]
    a = a[rows[0] * 8:(rows[-1] + 1) * 8]
    ys = (np.arange(height) + 0.5) / height * a.shape[0]
    out = np.zeros((height, width + slant), bool)
    for y in range(height):
        shift = slant * (1 - (y + 0.5) / height)
        xs = (np.arange(width + slant) + 0.5 - shift) / width * a.shape[1]
        inside = (xs >= 0) & (xs < a.shape[1])
        out[y, inside] = a[int(ys[y]), xs[inside].astype(int)]
    return out


def grow(mask, r=1):
    out = mask.copy()
    for _ in range(r):
        p = np.pad(out, 1)
        out = np.zeros_like(mask)
        for dy in range(3):
            for dx in range(3):
                out |= p[dy:dy + mask.shape[0], dx:dx + mask.shape[1]]
    return out


def shifted(mask, x, y):
    out = np.zeros_like(mask)
    out[max(y, 0):, max(x, 0):] = mask[:mask.shape[0] - max(y, 0), :mask.shape[1] - max(x, 0)]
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
            m = glyph(chr(code), 6 if narrow else 11, 24, 2)
            x = 4 if narrow else 1
            mask[3:27, x:x + m.shape[1]] = m
            shades = np.array(ramp)[(np.arange(32) - 3).clip(0, 23) * len(ramp) // 24]
            f[shifted(grow(mask), 1, 2) | shifted(grow(mask), 0, 1)] = c.line[1]
            f[grow(mask)] = c.line[0]
            f = np.where(mask, shades[:, None], f)
            f[mask & ~np.roll(mask, 1, 0)] = c.hot[4]
        frames.append(f)
    return frames


def word(out, text, x, y, width, height, gap, ramp, depth):
    """Fat letters with sides, chipped like old paint"""
    c = TITLE
    mask = np.zeros(out.shape, bool)
    for i, char in enumerate(text):
        m = grow(np.pad(glyph(char, width - 2, height - 2), 1))
        dy = (0, 2, -1, 1, -2, 1)[i % 6]
        mask[y + dy:y + dy + m.shape[0], x:x + m.shape[1]] |= m
        x += width + gap
    side = np.zeros_like(mask)
    for k in range(1, depth + 1):
        side |= shifted(mask, k, k)
    out[grow(mask | side, 2)] = c.line[0]
    out[side] = c.line[1]
    n = noise(out.shape, (12, 36), 4, 3)
    shades = np.array(ramp)[np.clip((np.arange(out.shape[0]) - y) * len(ramp) // height, 0,
                                    len(ramp) - 1)]
    out[mask] = np.broadcast_to(shades[:, None], out.shape)[mask]
    out[mask & (n > 0.70)] = c.line[1]
    out[mask & ~shifted(mask, 0, 1)] = ramp[0] if ramp[0] != ramp[1] else c.gold[4]
    out[mask & ~np.roll(mask, 1, 0)] = c.gold[4]
    out[mask & ~np.roll(mask, 1, 1) & (n < 0.6)] = c.gold[4]


def apple():
    """With a bite, brown where it was bitten, and somebody at home"""
    c = TITLE
    look = [Tones(c.red, gain=1.1, bias=0.05, shine=0.6), Tones([c.brown[0], c.gold[1], c.gold[2]]),
            Tones(c.green, gain=1.1, bias=0.1), Tones([c.brown[0]]), Tones([c.line[0]], weight=2.0),
            Tones([c.gold[4]], weight=1.5)]
    m = Model()
    m.sphere(0, (25, 23, 23), move(-3, 24, 0), group=1)
    m.sphere(0, (22, 20, 21), move(8, 27, 0), group=1, blend=5)
    m.sphere(1, (15, 13, 30), move(30, 32, 8), cut=True)
    m.sphere(1, (13, 11, 30), move(32, 18, 8), cut=True)
    m.sphere(1, (16, 17, 8), move(9, 26, 0), group=2)
    m.limb(3, (2, 43, 0), (6, 56, 0), 2.2, 1.6, group=3)
    m.sphere(2, (10, 4.5, 2.5), move(15, 54, 0) @ turn('z', 24), group=4)
    m.limb(2, (12, 20, 8), (22, 22, 14), 4.4, 4.2, group=5)                # The worm
    m.limb(2, (22, 22, 14), (27, 31, 15), 4.2, 4.6, group=5, blend=1)
    m.sphere(5, 2.4, move(28.5, 33.5, 18.5), group=6)
    m.sphere(4, 1.2, move(29.5, 33.5, 20.6), group=7)
    return to_pixels(render(m, (80, 72), (36, 66), yaw=10, pitch=4, samples=5), look,
                     outline=c.line[0])


def title():
    c = TITLE
    out = np.zeros((112, 288), np.int32)
    word(out, 'ROTTEN', 14, 12, 30, 34, 4, [c.gold[3], c.gold[3], c.gold[2], c.gold[2], c.gold[1],
                                          c.gold[0]], 4)
    word(out, 'APPLE', 10, 54, 36, 44, 5, [c.red[3], c.red[2], c.red[2], c.red[1], c.red[1],
                                         c.red[0]], 5)
    a = apple()
    x, y = 206, 38
    part = out[y:y + a.shape[0], x:x + a.shape[1]]
    part[a > 0] = a[a > 0]
    save('title', out, c)


def portraits():
    """32x32, with a background in the darkest colors of the palette"""
    for name, p, at, zoom in (('lou', IDLE, (13, 0), 1.55), ('lord', dict(LORD, tool=None), (13, 0), 1.3)):
        body, look, dress = people.CAST[name]
        q = dict(p, look=(0, 30, 0), r=(4, -26, 14), l=(12, -26, -10))
        j = Joints(body, q)
        head = j.head[:3, 3]
        origin = (at[0] - head[0] * zoom, 31 + (head[1] - 1) * zoom)
        px = to_pixels(render(dress(j), (32, 32), origin, yaw=0, pitch=3, zoom=zoom, samples=5),
                       look.tones)
        back = look.palette.jeans[0] if name == 'lou' else look.palette.fur[0]
        px[px == 0] = back
        px[0], px[-1], px[:, 0], px[:, -1] = 1, 1, 1, 1
        save('portrait_' + name, px, look.palette)


def fonts():
    """
    For the fix layer, 32 characters per line. The letters are color 1, as the palettes
    of the text have it, with a shadow in color 2, or on a ground of color 2 for boxes
    """
    cells = [np.array(char_to_pixels(chr(c)), dtype=np.uint8) for c in range(32, 128)]
    text = np.vstack([np.hstack(cells[i:i + 32]) for i in range(0, 96, 32)])
    shadow = np.zeros_like(text)
    for y in range(0, text.shape[0], 8):
        for x in range(0, text.shape[1], 8):
            cell = text[y:y + 8, x:x + 8]
            dark = np.zeros_like(cell)
            dark[:, 1:] |= cell[:, :-1]
            dark[1:, :] |= cell[:-1, :]
            dark[1:, 1:] |= cell[:-1, :-1]
            shadow[y:y + 8, x:x + 8] = np.where(cell, 1, dark * 2)
    colors = Palette('fonts', letter='f8f8f8', ground='100818')
    save_indexed('font', shadow, colors)
    save_indexed('font_box', np.where(text, 1, 2), colors)


def make():
    fonts()
    c = LETTERS
    save('letters', sheet(letters([c.hot[3], c.hot[3], c.hot[2], c.hot[2], c.hot[1], c.hot[0]]), 16), c)
    save('letters_cold', sheet(letters([c.hot[4], c.cold[2], c.cold[2], c.cold[1], c.cold[1],
                                        c.cold[0]]), 16), c)
    title()
    portraits()


if __name__ == '__main__':
    make()
