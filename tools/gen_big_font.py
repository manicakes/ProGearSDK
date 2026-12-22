#!/usr/bin/env python3
# This file is part of ProGearSDK.
# Copyright (c) 2024-2025 ProGearSDK contributors
# SPDX-License-Identifier: MIT

"""
Draw demos/showcase/assets/big_font.png: 16x32 characters from the space to '_',
made from the letters in genfont.py, with an outline and a gradient
"""

from pathlib import Path

from PIL import Image

from genfont import char_to_pixels

OUT = Path(__file__).resolve().parent.parent / 'demos' / 'showcase' / 'assets' / 'big_font.png'
FIRST, LAST, PER_ROW = 0x20, 0x5F, 16
SHADES = [(255, 248, 176), (255, 232, 104), (255, 208, 48), (255, 176, 24), (248, 136, 16),
          (232, 96, 16), (200, 56, 16)]
OUTLINE = (56, 8, 24)


def double(pixels):
    """Scale2x: twice as large, with round corners"""
    size = (len(pixels[0]), len(pixels))

    def at(x, y):
        return pixels[y][x] if 0 <= x < size[0] and 0 <= y < size[1] else 0

    out = [[0] * (2 * size[0]) for _ in range(2 * size[1])]
    for y in range(size[1]):
        for x in range(size[0]):
            p, up, down, left, right = at(x, y), at(x, y - 1), at(x, y + 1), at(x - 1, y), at(x + 1, y)
            if up != down and left != right:
                quad = (left if left == up else p, right if up == right else p,
                        left if left == down else p, right if down == right else p)
            else:
                quad = (p,) * 4
            out[2 * y][2 * x], out[2 * y][2 * x + 1] = quad[0], quad[1]
            out[2 * y + 1][2 * x], out[2 * y + 1][2 * x + 1] = quad[2], quad[3]
    return out


def draw(char):
    img = Image.new('RGBA', (16, 32), (0, 0, 0, 0))
    big = double(char_to_pixels(char))
    # 16x16, stretched to 26 rows below 3 empty ones
    rows = [big[y * 16 // 26] for y in range(26)]

    def on(x, y):
        return 0 <= x < 16 and 0 <= y < 26 and rows[y][x]

    for y in range(-1, 27):
        for x in range(16):
            if on(x, y):
                color = SHADES[y * len(SHADES) // 26]
            elif any(on(x + dx, y + dy) for dx in (-1, 0, 1) for dy in (-1, 0, 1)):
                color = OUTLINE
            else:
                continue
            img.putpixel((x, y + 3), color + (255,))
    return img


def main():
    count = LAST - FIRST + 1
    sheet = Image.new('RGBA', (16 * PER_ROW, 32 * (count // PER_ROW)), (0, 0, 0, 0))
    for i in range(count):
        sheet.paste(draw(chr(FIRST + i)), (i % PER_ROW * 16, i // PER_ROW * 32))
    sheet.save(OUT)
    print(OUT)


if __name__ == '__main__':
    main()
