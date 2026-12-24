"""lettering.py - Letters, the title and portraits"""

import sys
from pathlib import Path

import numpy as np

from drawings import find_colors, to_colors, whole, without_specks
from letters import COLORS, letter, shapes
from pixels import PALETTES, Palette, rgb, save, save_indexed, sheet
from things import flat

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / 'tools'))
from genfont import char_to_pixels  # noqa: E402


def letters():
    """Two palettes for the same letters: by night, gold gets blue"""
    px = [letter(s) for s in shapes()]
    colors = np.array([rgb(c) for c in COLORS])
    r, g, b = colors.T
    cold = np.clip(np.stack([g * 0.85 - 20, g * 0.75 + r * 0.25, r * 1.05], 1), 0, 255)
    cold[-1] = colors[-1]
    for name, c in (('letters', colors), ('letters_cold', cold)):
        save(name, sheet(px, 16), Palette.of(name, c))


def portraits():
    """40x40, with a frame"""
    for name, x, y in (('lou', 5, 6), ('lord', 6, 4)):
        a = whole(f'face_{name}')[0][y:y + 40, x:x + 40].copy()
        a[a[..., 3] == 0] = (36, 34, 82, 255)
        a[0], a[-1], a[:, 0], a[:, -1] = [(12, 8, 24, 255)] * 4
        # The asset tool makes a palette for the fix layer from the colors that it finds
        colors = np.array(find_colors([a], 15))
        p = Palette.of(f'portrait_{name}', colors)
        save(p.name, without_specks(to_colors(a, colors), colors, 40), PALETTES.pop(p.name))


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
