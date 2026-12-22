#!/usr/bin/env python3
# This file is part of ProGearSDK.
# Copyright (c) 2024-2025 ProGearSDK contributors
# SPDX-License-Identifier: MIT

"""
Draw the fix layer art of the engine: progear/assets/ui/gauge.png and frame.png

The pixels are palette indices: 1 is the text color, 2 the background, 3 and 4
are grays, and 12 to 15 belong to gauges (see NGGaugeSetColors()).
"""

from pathlib import Path

from PIL import Image

UI = Path(__file__).resolve().parent.parent / 'progear' / 'assets' / 'ui'

PREVIEW = [(255, 0, 255), (255, 255, 255), (0, 0, 0), (136, 136, 136), (204, 204, 204)] + \
          [(255, 0, 255)] * 7 + [(247, 214, 33), (222, 115, 16), (231, 33, 33), (49, 49, 74)]

# Rows of a gauge: full, lost, empty
GAUGE = '21CCDDD2' + '21EEEEE2' + '22FFFFF2'


def draw_frame():
    """Nine parts of a frame, then the sign that there is more to read"""
    size = 24
    middle = [[0] * size for _ in range(size)]
    for y in range(size):
        for x in range(size):
            edge = min(x, y, size - 1 - x, size - 1 - y)
            corner = min(x, size - 1 - x) + min(y, size - 1 - y)
            if corner < 3:
                color = 0
            elif edge == 0 or corner == 3:
                color = 2
            elif edge == 1 or corner == 4:
                color = 1
            elif edge == 2 or corner == 5:
                color = 3
            else:
                color = 2
            middle[y][x] = color
    more = ["22222222", "22222222", "21111122", "22111222", "22212222", "22222222", "22222222",
            "22222222"]
    img = Image.new('P', (80, 8))
    for i in range(9):
        for y in range(8):
            for x in range(8):
                img.putpixel((i * 8 + x, y), middle[(i // 3) * 8 + y][(i % 3) * 8 + x])
    for y in range(8):
        for x in range(8):
            img.putpixel((72 + x, y), int(more[y][x]))
    return img


def draw_gauge():
    img = Image.new('P', (8, 24))
    for y, color in enumerate(GAUGE):
        for x in range(8):
            img.putpixel((x, y), int(color, 16))
    return img


def main():
    for name, img in (('gauge', draw_gauge()), ('frame', draw_frame())):
        img.putpalette([v for color in PREVIEW for v in color])
        img.save(UI / f'{name}.png', bits=4)
        print(f'{UI / name}.png')


if __name__ == '__main__':
    main()
