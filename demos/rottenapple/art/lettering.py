"""lettering.py - Letters, the title and portraits"""

import sys
from pathlib import Path

import numpy as np

from drawings import find_colors, lab, to_colors, whole
from pixels import PALETTES, Palette, save, save_indexed, sheet
from things import flat

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / 'tools'))
from genfont import char_to_pixels  # noqa: E402



def letters():
    """
    Two palettes for the same letters. The W of the drawing is not one, so it is made here, in the
    colors that its lines have in the other letters
    """
    cells = whole('letters')
    for a in cells:                     # White dots in the holes
        a[a[..., 2] > 120] = 0
    colors = np.array(find_colors(cells, 7, rare=0.2))
    px = [to_colors(a, colors) for a in cells]
    w = ord('W') - 32
    body = lab(colors)[:, 0] > 45       # The rest is their side
    front = np.array([False, *body])
    rows = []
    for y in range(32):
        line = np.concatenate([px[c][y] for c in range(33, 59) if c != w])
        line = line[front[line]]
        rows.append(np.bincount(line).argmax() if len(line) else 0)
    rows = [r or max(rows[max(y - 3, 0):y + 4]) for y, r in enumerate(rows)]
    ys = np.nonzero(front[px[ord('V') - 32]].any(1))[0]
    top, low = ys[0], ys[-1]
    face = np.zeros((32, 16), bool)
    for x0, x1, y0, y1 in ((2, 6, top, low - 1), (11, 15, top, low - 1), (7, 10, top + 9, low - 3),
                           (3, 14, low - 5, low - 2), (3, 7, low - 2, low + 1),
                           (10, 14, low - 2, low + 1)):
        face[y0:y1, x0:x1] = True
    side = np.bincount(np.concatenate([p[(p > 0) & ~front[p]] for p in px[33:59]])).argmax()
    out = np.zeros((32, 16), px[w].dtype)
    for y in range(31, -1, -1):
        for x in range(16):
            if face[y, x]:
                out[y, x] = rows[y]
            elif (x < 15 and y and face[y - 1, x + 1]) or (y and face[y - 1, x]) or (
                    x < 15 and face[y, x + 1]):
                out[y, x] = side
    px[w] = out
    # The same by night: red gets blue
    r, g, b = colors.T
    cold = np.clip(np.stack([g * 0.85 - 20, g * 0.75 + r * 0.25, r * 1.05], 1), 0, 255)
    for name, c in (('letters', colors), ('letters_cold', cold)):
        save(name, sheet(px, 16), Palette.of(name, c))


def portraits():
    """40x40, with a frame"""
    for name in ('lou', 'lord'):
        a = whole(f'face_{name}')[0][1:41, 4:44].copy()
        a[0], a[-1], a[:, 0], a[:, -1] = [(12, 8, 24, 255)] * 4
        # The asset tool makes a palette for the fix layer from the colors that it finds
        colors = np.array(find_colors([a], 15))
        p = Palette.of(f'portrait_{name}', colors)
        save(p.name, to_colors(a, colors), PALETTES.pop(p.name))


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
    letters()
    flat('title', whole('title'))
    portraits()


if __name__ == '__main__':
    make()
