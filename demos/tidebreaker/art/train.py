"""train.py - The train, as tiles and a map for Tiled, and what stands next to the track"""

import numpy as np
from PIL import Image

from pixels import ASSETS, Palette, save, sheet
from render import Model, Ramp, move, render, to_pixels, turn, chain

PALETTE = Palette('train',
                  line='100c20',
                  hull='1c2040 303860 485888 7088b0 a8c0d8',
                  warm='703040 c86048 f8b070',
                  mark='e0a020',
                  light='40d8e8 e0ffff',
                  dark='181828 2c2c48')
P = PALETTE
HULL, WARM, MARK, LIGHT, DARK, ROOF = range(6)
RAMPS = [Ramp(P.hull, gain=0.9, shine=0.35, gloss=20),
         Ramp(P.warm, gain=1.0, shine=0.3),
         Ramp(P.dark[1:] + P.mark, gain=1.6),
         Ramp(P.light, glow=0.4),
         Ramp(P.line + P.dark + P.hull[1:2], gain=1.0, shine=0.2),
         Ramp(P.hull[1:4], gain=0.95)]

LENGTH, HEIGHT = 1024, 128
ROOF_Y = 56             # The line that feet touch, from the bottom of the picture
DEPTH = 34


def car(m, x0, x1, kind):
    """A car from x0 to x1. Its roof is at y = 0"""
    length, middle = x1 - x0, (x0 + x1) / 2
    at = lambda x, y, z=0: move(middle + x, y, z)
    m.box(HULL, (length, 44, DEPTH), at(0, -23), round_=5, group=1)
    m.box(ROOF, (length - 8, 3, DEPTH - 6), at(0, -0.6), round_=1, group=2)
    front = DEPTH / 2
    # Belt lines, skirt, lamps along the edge of the roof
    m.box(WARM, (length - 4, 3, 2), at(0, -9, front), group=3)
    m.box(DARK, (length - 6, 10, 3), at(0, -42, front - 0.5), group=4, round_=1)
    m.box(DARK, (length - 16, 9, 1.6), at(0, -21, front), group=5, round_=0.6)
    count = int((length - 20) // 24)
    for i in range(count):
        x = (i - (count - 1) / 2) * 24
        lit = (i * 7 + int(x0)) % 5
        if kind == 'coach':
            m.box(LIGHT if lit else DARK, (17, 6.4, 1.6), at(x, -21, front + 0.5), group=6,
                  round_=0.6)
        elif kind == 'cargo':
            m.box(HULL, (3, 28, 3), at(x, -22, front + 1), group=7)
        m.box(DARK, (1.2, 2.4, DEPTH - 5), at(x + 12, 0.4), group=8)
    for i in range(int(length // 32)):
        m.box(MARK, (6, 1.4, 1.4), at((i - (length // 32 - 1) / 2) * 32, -3.0, front + 0.3), group=9)
    for s in (-1, 1):
        m.box(DARK, (4, 40, DEPTH - 6), at(s * (length / 2 + 0.5), -24), group=10, round_=1)


def coupling(m, x0, x1):
    m.box(DARK, (x1 - x0 + 8, 6, 12), move((x0 + x1) / 2, -36, 0), group=20, round_=1)
    m.cylinder(HULL, 4, x1 - x0 - 6, move((x0 + x1) / 2, -30, 0), group=21, round_=1)


def crate_stack(m, x0, wide, tall, z=-1):
    """Containers that can be climbed"""
    m.box(WARM, (wide, tall, 26), move(x0 + wide / 2, tall / 2, z), round_=1, group=30)
    for i in range(int(wide // 8) - 1):
        m.box(WARM, (2.4, tall - 6, 2), move(x0 + 8 + i * 8, tall / 2, z + 13), group=31)
    for y in (1.6, tall - 1.6):
        m.box(HULL, (wide + 1, 3.4, 27.4), move(x0 + wide / 2, y, z), group=32, round_=0.5)
    for x in (1.6, wide - 1.6):
        m.box(HULL, (3.4, tall, 27.4), move(x0 + x, tall / 2, z), group=33, round_=0.5)


CARS = ((16, 304, 'coach'), (336, 656, 'cargo'), (688, 1008, 'coach'))
STACKS = ((416, 64, 32), (512, 48, 48), (832, 64, 32))


def picture():
    m = Model()
    for x0, x1, kind in CARS:
        car(m, x0, x1, kind)
    for (_, a, _), (b, _, _) in zip(CARS, CARS[1:]):
        coupling(m, a, b)
    for x0, wide, tall in STACKS:
        crate_stack(m, x0, wide, tall)
    # Antenna mast and vents
    for x in (72, 232, 944):
        m.box(HULL, (20, 5, 12), move(x, 1.5, -5), round_=1.5, group=40)
        m.box(DARK, (16, 2, 1), move(x, 1.6, 1.2), group=41)
    # The view is from slightly above: one part of depth shows as 0.3 of height
    return to_pixels(render(m, (LENGTH, HEIGHT), (0, ROOF_Y), pitch=17, samples=3), RAMPS,
                     outline=P.line[0], crease=3.0)


def solid(tx, ty):
    """Is the tile solid? Tiles count from the top left"""
    y = (HEIGHT - ROOF_Y) - ty * 16         # Height above the roof of its upper edge
    middle = tx * 16 + 8
    if y <= 8:
        return any(a <= middle < b for a, b, _ in CARS)
    return any(a <= middle < a + wide and y <= tall + 8 for a, wide, tall in STACKS)


def write_map(name, layer, cells, w, h, sheet_rows, solid_tiles=()):
    """A map for Tiled that uses the tiles in train.png"""
    props = ''.join(f'  <tile id="{i}"><properties><property name="solid" type="bool" '
                    f'value="true"/></properties></tile>\n' for i in sorted(solid_tiles))
    data = ',\n'.join(','.join(str(c) for c in cells[r * w:r * w + w]) for r in range(h))
    (ASSETS / name).write_text(f'''<?xml version="1.0" encoding="UTF-8"?>
<map version="1.10" orientation="orthogonal" renderorder="right-down" width="{w}" height="{h}" tilewidth="16" tileheight="16" infinite="0">
 <tileset firstgid="1" name="train" tilewidth="16" tileheight="16" tilecount="{sheet_rows * SHEET}" columns="{SHEET}">
  <image source="train.png" width="{SHEET * 16}" height="{sheet_rows * 16}"/>
{props} </tileset>
 <layer id="1" name="{layer}" width="{w}" height="{h}">
  <data encoding="csv">
{data}
  </data>
 </layer>
</map>
''')


SHEET = 32              # Tiles in a row of train.png
SHOWN = 64              # Height of the part that is a level. Containers above it are actors


def make():
    pixels = picture()
    top = (HEIGHT - SHOWN) // 16
    # Every different tile once. The first is empty, the second marks what is solid
    tiles, cells = [np.zeros((16, 16), np.int32), np.full((16, 16), P.dark[1], np.int32)], []
    numbers = {t.tobytes(): i for i, t in enumerate(tiles)}
    for ty in range(top, HEIGHT // 16):
        for tx in range(LENGTH // 16):
            tile = pixels[ty * 16:ty * 16 + 16, tx * 16:tx * 16 + 16]
            key = tile.tobytes()
            if key not in numbers:
                numbers[key] = len(tiles)
                tiles.append(tile)
            cells.append(numbers[key] + 1 if numbers[key] else 0)
    rows = -(-len(tiles) // SHEET)
    out = np.zeros((rows * 16, SHEET * 16), np.int32)
    for i, tile in enumerate(tiles):
        y, x = i // SHEET * 16, i % SHEET * 16
        out[y:y + 16, x:x + 16] = tile
    save('train', out, PALETTE)
    w, h = LENGTH // 16, HEIGHT // 16
    write_map('train.tmx', 'Train', cells, w, h - top, rows)
    # Where one can stand. This map is never shown
    write_map('train_solid.tmx', 'Solid', [2 * solid(x, y) for y in range(h) for x in range(w)],
              w, h, rows, [1])
    save('containers', sheet([pixels[:HEIGHT - SHOWN, x0 - 16:x0 + 80] for x0, _, _ in STACKS]),
         PALETTE)
    return pixels


def track():
    """The beam the train rides on (repeats every 128 pixels) and a mast in front"""
    m = Model()
    m.box(HULL, (200, 9, 14), move(64, 12, 0), round_=1, group=1)
    m.box(DARK, (200, 5, 12), move(64, 5, 0), group=2)
    for i in range(-1, 6):
        m.box(HULL, (3, 14, 15), move(i * 32 + 16, 10, 0), group=3)
    m.box(LIGHT, (7, 2.4, 2), move(64, 13, 7.4), group=4)
    beam = to_pixels(render(m, (128, 32), (0, 8), pitch=12), RAMPS, outline=P.line[0], crease=3.0)
    save('beam', beam, PALETTE)

    m = Model()
    m.box(HULL, (11, 240, 11), move(0, 120, 0), round_=2, group=1)
    m.box(DARK, (5, 240, 3), move(0, 120, 5), group=2)
    for y in range(20, 240, 40):
        m.box(HULL, (17, 5, 15), move(0, y, 0), round_=1.5, group=3)
        m.box(LIGHT, (3, 8, 2), move(0, y + 18, 6), group=4)
    m.box(MARK, (13, 4, 13), move(0, 60, 0), group=5)
    mast = to_pixels(render(m, (32, 224), (16, 0), yaw=22, pitch=0), RAMPS, outline=P.line[0],
                     crease=3.0)
    save('mast', mast, PALETTE)


if __name__ == '__main__':
    from pixels import image
    image(make(), PALETTE).save(ASSETS.parent / 'build_train_preview.png')
    track()
