#!/usr/bin/env python3
"""Unit tests for tools/progear_assets.py."""

import os
import re
import subprocess
import sys
import tempfile
import unittest

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(REPO_ROOT, "tools"))

import progear_assets  # noqa: E402


def decode_crom_tile(c1_data, c2_data):
    """Reference NeoGeo hardware C-ROM decoder (native orientation, h_flip=0).

    NeoGeo C-ROM hardware layout:
      Block 0: Top-Right    (x=8..15, y=0..7)
      Block 1: Bottom-Right (x=8..15, y=8..15)
      Block 2: Top-Left     (x=0..7,  y=0..7)
      Block 3: Bottom-Left  (x=0..7,  y=8..15)
    Within each 8-pixel row byte, bit 0 (LSB) is the leftmost pixel.
    """
    tile = [[0] * 16 for _ in range(16)]
    blocks = [(8, 0), (8, 8), (0, 0), (0, 8)]
    byte_idx = 0
    for bx, by in blocks:
        for row in range(8):
            bp0 = c1_data[byte_idx]
            bp1 = c1_data[byte_idx + 1]
            bp2 = c2_data[byte_idx]
            bp3 = c2_data[byte_idx + 1]
            byte_idx += 2
            for col in range(8):
                px = (
                    (((bp0 >> col) & 1) << 0)
                    | (((bp1 >> col) & 1) << 1)
                    | (((bp2 >> col) & 1) << 2)
                    | (((bp3 >> col) & 1) << 3)
                )
                tile[by + row][bx + col] = px
    return tile


class TestProgearAssets(unittest.TestCase):
    def test_tile_to_crom_native_orientation(self):
        """tile_to_crom encodes in true NeoGeo C-ROM orientation (no H-mirror)."""
        # Asymmetric pattern where every pixel encodes its quadrant & coordinates
        src = [[((y * 3 + x + 1) % 15) + 1 for x in range(16)] for y in range(16)]
        # Distinct corner markers
        src[0][0] = 1    # top-left
        src[0][15] = 2   # top-right
        src[15][0] = 3   # bottom-left
        src[15][15] = 4  # bottom-right

        c1, c2 = progear_assets.tile_to_crom(src)
        self.assertEqual(len(c1), 64)
        self.assertEqual(len(c2), 64)

        decoded = decode_crom_tile(c1, c2)
        self.assertEqual(decoded, src)

    def test_rgb5_to_neogeo_color(self):
        """Pure white (31,31,31) encodes to 0x7FFF without bit 15 dark bit."""
        self.assertEqual(progear_assets.rgb5_to_neogeo_color(31, 31, 31), 0x7FFF)
        self.assertEqual(progear_assets.rgb5_to_neogeo_color(0, 0, 0), 0x0000)
        self.assertEqual(progear_assets.rgb5_to_neogeo_color(31, 0, 0), 0x4F00)
        self.assertEqual(progear_assets.rgb5_to_neogeo_color(0, 31, 0), 0x20F0)
        self.assertEqual(progear_assets.rgb5_to_neogeo_color(0, 0, 31), 0x100F)

    def test_tile_pool_dedup_and_flips(self):
        """TilePool deduplicates empty tiles (to 0), exact, H, V, and HV flips."""
        pool = progear_assets.TilePool(tile_start=512)

        empty = [[0] * 16 for _ in range(16)]
        self.assertEqual(pool.add_tile(empty, dedup=True), (0, 0, 0))
        self.assertEqual(pool.next_tile, 512)

        base = [[0] * 16 for _ in range(16)]
        base[0][0] = 5
        base[0][1] = 6
        base[2][0] = 7

        t0 = pool.add_tile(base, dedup=True)
        self.assertEqual(t0, (512, 0, 0))
        self.assertEqual(pool.next_tile, 513)

        # Exact match
        self.assertEqual(pool.add_tile(base, dedup=True), (512, 0, 0))
        # H-flip match
        h_flip = [list(reversed(row)) for row in base]
        self.assertEqual(pool.add_tile(h_flip, dedup=True), (512, 1, 0))
        # V-flip match
        v_flip = list(reversed(base))
        self.assertEqual(pool.add_tile(v_flip, dedup=True), (512, 0, 1))
        # HV-flip match
        hv_flip = [list(reversed(row)) for row in reversed(base)]
        self.assertEqual(pool.add_tile(hv_flip, dedup=True), (512, 1, 1))
        self.assertEqual(pool.next_tile, 513)
        self.assertEqual(pool.dedup_hits, 4)
        self.assertEqual(pool.empty_hits, 1)

        # Alignment for hardware auto-animation (4 / 8)
        pool.align(4)
        self.assertEqual(pool.next_tile % 4, 0)
        pool.align(8)
        self.assertEqual(pool.next_tile % 8, 0)

    def test_pack_scb1_20bit(self):
        """pack_scb1_entry packs 20-bit tile indices, per-tile palette, and flip/auto-anim flags."""
        e = progear_assets.pack_scb1_entry(0xA1234, h_flip=1, v_flip=1, auto_anim=2, palette=42)
        self.assertEqual((e >> 16) & 0xFFFF, 0x1234)
        self.assertEqual((e >> 8) & 0xFF, 42)
        self.assertEqual(e & 0xFF, (0xA << 4) | (2 << 2) | 0x02 | 0x01)

    def test_brightness_levels(self):
        levels = progear_assets.LEVELS
        self.assertEqual((levels[0], levels[255]), (0, 31))
        self.assertEqual(levels, sorted(levels))
        # The resistor of the highest bit makes 16 brighter than half
        self.assertGreater(138, levels.index(next(v for v in levels if v >= 15.5)))
        self.assertLess(levels[132], 16)

    def test_fit_palette(self):
        # Few colors stay as they are
        few = {(1, 2, 3): 5, (4, 5, 6): 9}
        self.assertEqual(progear_assets._fit_rgb5_palette(few)[1:3], [(4, 5, 6), (1, 2, 3)])
        # A small light on a wall in 24 shades has a color of its own
        many = {(i, i, 24 - i): 40 for i in range(24)}
        many[(31, 28, 4)] = 2
        palette = progear_assets._fit_rgb5_palette(many)
        self.assertEqual(len(palette), 16)
        self.assertIn((31, 28, 4), palette)
        errors = progear_assets._palette_errors(palette, many)
        self.assertLess(max(errors.values()), 10)

    def test_highcolor_and_normal_lit_compilers(self):
        """High-color multi-palette clustering and 6D normal_lit compilation emit valid assets."""
        from PIL import Image

        with tempfile.TemporaryDirectory() as tmpdir:
            # Create a 32x16 2-tile highcolor image with 2 completely different hue zones
            hc_img = Image.new("RGBA", (32, 16))
            for y in range(16):
                for x in range(16):
                    hc_img.putpixel((x, y), (200 + x * 3, 20 + y * 5, 10, 255))
                    hc_img.putpixel((16 + x, y), (10, 120 + y * 8, 200 + x * 3, 255))
            hc_path = os.path.join(tmpdir, "hc.png")
            hc_img.save(hc_path)

            # Create a 16x16 normal-lit image with 2 opposing normal halves
            diff_img = Image.new("RGBA", (16, 16), (200, 180, 100, 255))
            norm_img = Image.new("RGBA", (16, 16))
            for y in range(16):
                for x in range(16):
                    norm_img.putpixel((x, y), (255, 128, 128, 255) if x >= 8 else (0, 128, 128, 255))
            diff_path = os.path.join(tmpdir, "diff.png")
            norm_path = os.path.join(tmpdir, "norm.png")
            diff_img.save(diff_path)
            norm_img.save(norm_path)

            pool = progear_assets.TilePool(tile_start=512)
            pal_reg = {"_next_fix_index": 1, "_numbers": progear_assets.PaletteNumbers()}

            _, hc_info, _ = progear_assets.process_visual_asset(
                {"name": "hc", "source": "hc.png", "mode": "highcolor", "max_palettes": 2},
                tmpdir, pool, pal_reg
            )
            self.assertIsNone(hc_info["palette_name"])
            self.assertEqual(hc_info["palette_idx"], 0)
            self.assertEqual(hc_info["highcolor_palettes"], 2)
            # Two tiles must pick distinct embedded palettes in bits 15..8
            p0 = (hc_info["tilemap"][0] >> 8) & 0xFF
            p1 = (hc_info["tilemap"][1] >> 8) & 0xFF
            self.assertGreaterEqual(p0, 16)
            self.assertGreaterEqual(p1, 16)
            self.assertNotEqual(p0, p1)

            _, nl_info, _ = progear_assets.process_visual_asset(
                {"name": "nl", "source": "diff.png", "normal_map": "norm.png",
                 "mode": "normal_lit", "specular": 20},
                tmpdir, pool, pal_reg
            )
            self.assertIn("normal_lit", nl_info)
            buckets = nl_info["normal_lit"]["buckets"]
            self.assertEqual(len(buckets), 2)
            nxs = sorted(b[3] for b in buckets)
            self.assertLess(nxs[0], -100)
            self.assertGreater(nxs[1], 100)

            # Multi-frame animated normal_lit sprite sheet with boxes & palette_slots
            sheet_d = Image.new("RGBA", (64, 32), (0, 0, 0, 0))
            sheet_n = Image.new("RGBA", (64, 32), (128, 128, 255, 255))
            for f in range(2):
                for y in range(4, 28):
                    for x in range(4, 28):
                        sheet_d.putpixel((f * 32 + x, y), (180, 140, 220, 255))
                        sheet_n.putpixel(
                            (f * 32 + x, y),
                            (240, 128, 160, 255) if x >= 16 else (16, 128, 160, 255),
                        )
            sheet_d.save(os.path.join(tmpdir, "hero_d.png"))
            sheet_n.save(os.path.join(tmpdir, "hero_n.png"))

            used = pal_reg["_numbers"].in_use
            pal_before = used()[-1] + 1
            _, anim_nl, _ = progear_assets.process_visual_asset(
                {
                    "name": "hero_nl",
                    "source": "hero_d.png",
                    "normal_map": "hero_n.png",
                    "mode": "normal_lit",
                    "frame_size": [32, 32],
                    "palette_slots": 3,
                    "animations": {"walk": {"frames": [0, 1], "speed": 6, "loop": True}},
                    "boxes": {"default": {"hurt": "auto", "user1": [6, 0, 20, 10]}},
                },
                tmpdir, pool, pal_reg,
            )
            self.assertEqual(anim_nl["frame_count"], 2)
            self.assertEqual(anim_nl["tiles_per_frame"], 4)
            self.assertEqual(len(anim_nl["tilemap"]), 8)
            self.assertEqual(len(anim_nl["animations"]), 1)
            self.assertEqual(anim_nl["animations"][0]["name"], "walk")
            self.assertGreater(len(anim_nl["boxes"]), 0)
            self.assertEqual(anim_nl["palette_idx"], pal_before)
            self.assertEqual(used()[-1], pal_before + 2)
            self.assertEqual(anim_nl["normal_lit"]["palette_slots"], 3)

            # Sequential normal_lit tileset (is_tileset=True disables tile dedup)
            ts_d = Image.new("RGBA", (32, 16), (120, 120, 140, 255))
            ts_n = Image.new("RGBA", (32, 16), (128, 128, 255, 255))
            ts_d.save(os.path.join(tmpdir, "ts_d.png"))
            ts_n.save(os.path.join(tmpdir, "ts_n.png"))
            start_t = pool.next_tile
            _, ts_info, uniq = progear_assets.process_visual_asset(
                {
                    "name": "ts_nl",
                    "source": "ts_d.png",
                    "normal_map": "ts_n.png",
                    "mode": "normal_lit",
                    "palette_slots": 6,
                },
                tmpdir, pool, pal_reg, is_tileset=True,
            )
            self.assertEqual(ts_info["base_tile"], start_t)
            self.assertEqual(uniq, 2)
            self.assertEqual((ts_info["tilemap"][1] >> 16) & 0xFFFF, start_t + 1)

    def test_trim(self):
        """Trimmed frames cover what is not empty, with as few tiles as possible."""
        self.assertEqual(progear_assets.trim_axis(0, 16, 64), (0, 1))
        self.assertEqual(progear_assets.trim_axis(18, 10, 64), (16, 1))   # stays on the grid
        self.assertEqual(progear_assets.trim_axis(10, 16, 64), (10, 1))   # one instead of two
        self.assertEqual(progear_assets.trim_axis(62, 2, 64), (48, 1))
        self.assertEqual(progear_assets.trim_axis(47, 17, 64), (32, 2))
        for start in range(64):
            for length in range(1, 65 - start):
                first, tiles = progear_assets.trim_axis(start, length, 64)
                self.assertTrue(0 <= first <= start and start + length <= first + tiles * 16 <= 64)

        from PIL import Image
        frames = [Image.new('RGBA', (64, 48)) for _ in range(3)]
        frames[0].paste((255, 0, 0, 255), (30, 5, 35, 40))
        frames[1].paste((255, 0, 0, 255), (0, 0, 64, 48))
        self.assertEqual(progear_assets.trim_frames('x', frames),
                         [(30, 0, 1, 3), (0, 0, 4, 3), (0, 0, 1, 1)])
        with self.assertRaises(progear_assets.ProgearAssetsError):
            progear_assets.trim_frames('x', [Image.new('RGBA', (208, 16), (1, 2, 3, 255))])

    def test_fix_tiles(self):
        """Fonts, pictures and gauges for the fix layer."""
        from PIL import Image

        registry = {'_next_fix_index': 1, 'blue': {'index': 3, 'colors': [(-1, -1, -1), (0, 0, 31)]},
                    'for_sprites': {'index': 20, 'colors': [(-1, -1, -1)]}}
        with tempfile.TemporaryDirectory() as tmp:
            picture = Image.new('RGBA', (16, 8), (0, 0, 0, 0))
            picture.putpixel((9, 0), (0, 0, 255, 255))
            picture.save(os.path.join(tmp, 'picture.png'))
            gauge = Image.new('P', (8, 24))
            for y in range(24):
                for x in range(8):
                    gauge.putpixel((x, y), y // 8 + 1 if x else 7)
            gauge.putpalette([0] * 48)
            gauge.save(os.path.join(tmp, 'gauge.png'))

            def process(**tiles_def):
                return progear_assets.process_fix_tiles(tiles_def, tmp, 0x500, registry)

            info, data = process(name='p', source='picture.png')
            self.assertEqual((info['tile'], info['width'], info['height'], info['kind']),
                             (0x500, 2, 1, 'image'))
            self.assertEqual((info['palette'], registry['p']['index']), (1, 1))
            self.assertEqual(registry['p']['colors'][1], (0, 0, 31))
            self.assertEqual(data[:32], bytes(32))
            self.assertEqual(data[32 + 16], 0x10)  # Column 1: the high half

            info, _ = process(name='q', source='picture.png', palette='blue', font=True)
            self.assertEqual((info['palette'], info['kind']), (3, 'font'))

            info, data = process(name='g', source='gauge.png', indexed=True, gauge=True)
            self.assertEqual((info['count'], len(data)), (90, 90 * 32))

            def row(tile):
                t = data[tile * 32:tile * 32 + 32]
                return [n for i in (16, 24, 0, 8) for n in (t[i] & 15, t[i] >> 4)]

            self.assertEqual(row(0), [7, 3, 3, 3, 3, 3, 3, 3])              # Empty
            self.assertEqual(row(8 * 9 // 2 + 8), [7, 1, 1, 1, 1, 1, 1, 1])  # Full
            self.assertEqual(row(5 * 6 // 2 + 3), [7, 1, 1, 2, 2, 3, 3, 3])
            self.assertEqual(row(45 + 5 * 6 // 2 + 3), [3, 3, 3, 2, 2, 1, 1, 7])

            for bad in ({'source': 'picture.png'},
                        {'name': 'x', 'source': 'picture.png', 'gauge': True},
                        {'name': 'x', 'source': 'picture.png', 'indexed': True},
                        {'name': 'x', 'source': 'picture.png', 'palette': 'missing'},
                        {'name': 'x', 'source': 'picture.png', 'palette': 'for_sprites'}):
                with self.assertRaises(progear_assets.ProgearAssetsError):
                    process(**bad)

    def test_one_name_for_two_palettes(self):
        """A picture on the fix layer makes a palette with its name, and that must not be the one
        of a sprite as well."""
        from PIL import Image
        with tempfile.TemporaryDirectory() as tmp:
            Image.new('RGBA', (8, 8), (255, 0, 0, 255)).save(os.path.join(tmp, 'face.png'))
            for name, ok in (('other', True), ('face', False)):
                path = os.path.join(tmp, 'assets.yaml')
                with open(path, 'w') as f:
                    f.write('fix_tiles:\n  - { name: face, source: face.png }\n'
                            f'palettes:\n  {name}: {{ colors: [0x8000, 0x4F00] }}\n')
                done = subprocess.run([sys.executable, progear_assets.__file__, path, '-o', tmp],
                                      capture_output=True, text=True)
                self.assertEqual(done.returncode == 0, ok, done.stderr)
                self.assertEqual("'face': there is a palette for the fix layer" in done.stderr,
                                 not ok)

    def test_levels(self):
        """What is never on the screen together can have the same palettes."""
        from PIL import Image
        colors = '{ colors: [0x8000, 0x4F00] }'
        config = {
            'game': {},
            'palettes': {name: colors for name in ('sea', 'dusk', 'spare', 'fixed')},
            'visual_assets': [
                {'name': 'hero'}, {'name': 'tiles'}, {'name': 'boat', 'palette': 'sea'},
                {'name': 'taxi'}, {'name': 'house'}],
            'tilemaps': [
                {'name': 'harbor', 'tileset': 'tiles', 'tileset_palettes': [{'palette': 'dusk'}]}],
            'levels': {'docks': ['harbor', 'boat', 'taxi'], 'town': ['house', 'taxi'], 'title': None},
        }
        names, of = progear_assets.process_levels(config)
        self.assertEqual(names, ['docks', 'town', 'title'])
        self.assertEqual(of['tilemaps'], {'harbor': {0}})
        self.assertEqual(of['visual_assets'],
                         {'hero': None, 'tiles': {0}, 'boat': {0}, 'taxi': {0, 1}, 'house': {1}})
        self.assertEqual(of['palettes'], {'sea': {0}, 'dusk': {0}, 'spare': None, 'fixed': None})

        # Someone who is always there needs the palette, and another map the tiles
        config['visual_assets'][0]['palette'] = 'sea'
        config['tilemaps'].append({'name': 'canal', 'tileset': 'tiles'})
        config['levels']['town'].append('canal')
        _, of = progear_assets.process_levels(config)
        self.assertIsNone(of['palettes']['sea'])
        self.assertEqual(of['visual_assets']['tiles'], {0, 1})
        config['levels']['town'].remove('canal')
        self.assertIsNone(progear_assets.process_levels(config)[1]['visual_assets']['tiles'])

        for levels, message in (({'docks': ['taxy']}, "Is it 'taxi'?"),
                                ({'docks': 5}, 'a list of names'), (['taxi'], 'a list each'),
                                ({'count': ['taxi']}, "'count'"), ({'the docks': []}, 'letters')):
            with self.assertRaisesRegex(progear_assets.ProgearAssetsError, re.escape(message)):
                progear_assets.process_levels({**config, 'levels': levels})
        with self.assertRaisesRegex(progear_assets.ProgearAssetsError, 'section'):
            progear_assets.process_levels({'visual_assets': [{'name': 'x', 'level': 'docks'}]})

        # Files add to each other's levels
        merged = progear_assets.merge_configs({'levels': {'docks': ['boat']}},
                                              {'levels': {'docks': 'taxi', 'town': ['house']}})
        self.assertEqual(merged['levels'], {'docks': ['boat', 'taxi'], 'town': ['house']})

        numbers = progear_assets.PaletteNumbers(['docks', 'town'])
        numbers.put(17, 'fixed')
        self.assertEqual(numbers.take('hero'), 16)
        self.assertEqual(numbers.take('taxi', {0, 1}), 18)
        self.assertEqual([numbers.take('boat', {0}), numbers.take('house', {1})], [19, 19])
        # A long row comes from the other end, so that single ones do not get into its way
        self.assertEqual(numbers.take('lamps', {1}, 100), 156)
        self.assertEqual(numbers.take('hero 2'), 20)
        self.assertEqual(numbers.take('crane', {0}, 100), 156)
        for _ in range(135):
            numbers.take('house', {1})
        with self.assertRaises(progear_assets.ProgearAssetsError) as full:
            numbers.take('house', {1})
        self.assertIn("level 'town' has 240 of the 240 for sprites", str(full.exception))
        self.assertIn('house 136, lamps 100', str(full.exception))
        self.assertEqual(numbers.take('boat', {0}), 21)

        # The generated files
        with tempfile.TemporaryDirectory() as tmp:
            for name in ('hero', 'boat', 'house'):
                Image.new('RGBA', (16, 16), (len(name) * 40, 0, 0, 255)).save(
                    os.path.join(tmp, name + '.png'))
            path = os.path.join(tmp, 'assets.yaml')
            with open(path, 'w') as f:
                f.write('visual_assets:\n'
                        '  - { name: boat, source: boat.png }\n'
                        '  - { name: hero, source: hero.png }\n'
                        '  - { name: house, source: house.png, mode: highcolor }\n'
                        'lighting_presets:\n  night: { brightness: 0.5 }\n'
                        'palettes:\n  lamps: { reserve: 5 }\n  spare: { reserve: 2 }\n'
                        'levels:\n  docks: [boat]\n  town: [house, lamps]\n')
            done = subprocess.run([sys.executable, progear_assets.__file__, path, '-o', tmp],
                                  capture_output=True, text=True)
            self.assertEqual(done.returncode, 0, done.stderr)
            self.assertIn("Level 'docks': 1 palette\n", done.stdout)
            self.assertIn("Level 'town': 6 palettes\n", done.stdout)
            self.assertIn('231 palettes left', done.stdout)
            with open(os.path.join(tmp, 'progear_assets.h')) as f:
                header = f.read()
            for line in ('#define NGLEVEL_DOCKS 0 ', '#define NGLEVEL_TOWN 1 ', '#define NGLEVEL_COUNT 2',
                         '#define NGPAL_HERO 23', '#define NGPAL_BOAT 18', '#define NGPAL_HOUSE_P0 24',
                         '#define NGPAL_SPARE 16 ', '#define NGPAL_LAMPS 18 // The first of 5'):
                self.assertIn(line, header)
            with open(os.path.join(tmp, 'progear_assets.c')) as f:
                code = f.read()
            for line in ('NGPalReserve(16, 9);', '_NGLevelInit(_palettes, 1, _levels, 2);',
                         '.levels = (const u8[]){1, NG_LEVEL_END},', 'NGLevelGetCurrent() == 1 && i < 1'):
                self.assertIn(line, code)

        for reserve in ('0', '241', 'many', '4, colors: [0]'):
            with self.assertRaisesRegex(progear_assets.ProgearAssetsError, "'reserve' is a number"):
                registry = {'_numbers': numbers, '_reserved': []}
                key, *more = reserve.split(', ')
                progear_assets.reserve_palettes(
                    registry, 'x', {'reserve': int(key) if key.isdigit() else key,
                                    **({'colors': [0]} if more else {})}, None)

    def test_map_banks(self):
        """Maps fill the banks they may use, and those with a bank stay there."""
        kb = 1024
        assign = progear_assets.assign_map_banks
        maps = [('small', 100 * kb, None), ('big', 900 * kb, None), ('mine', 1000 * kb, 5),
                ('medium', 200 * kb, None)]
        self.assertEqual(assign(maps, [0, 2]), {'big': 0, 'medium': 2, 'small': 0, 'mine': 5})
        self.assertEqual(assign(maps, []), {'mine': 5})
        with self.assertRaises(progear_assets.ProgearAssetsError):
            assign(maps, [0])
        with self.assertRaises(progear_assets.ProgearAssetsError):
            assign([('x', 1, 8)], [])

    def test_soft_dips(self):
        """The settings block of the cartridge header, as the system ROM reads it."""
        block, constants = progear_assets.build_game_info({
            'title': 'My game',
            'soft_dips': [
                {'name': 'Lives', 'choices': [1, 2, 3, 4], 'default': 2},
                {'name': 'Time limit', 'time': '1:30'},
                {'name': 'Demo sound', 'choices': ['With', 'Without'], 'default': 'Without'},
                {'name': 'Continues', 'times': 100},
                {'name': 'Round', 'time': 600},
            ],
        })
        self.assertEqual(block[:16], b'MY GAME         ')
        self.assertEqual(block[16:22], bytes([0x01, 0x30, 0x10, 0x00, 0xFF, 100]))
        self.assertEqual(block[22:32], bytes([0x24, 0x12] + [0] * 8))
        texts = [block[i:i + 12].decode().rstrip() for i in range(32, len(block), 12)]
        self.assertEqual(texts, ['TIME LIMIT', 'ROUND', 'CONTINUES', 'LIVES', '1', '2', '3', '4',
                                 'DEMO SOUND', 'WITH', 'WITHOUT'])
        self.assertEqual(constants, [('LIVES', 4), ('TIME_LIMIT', 0), ('DEMO_SOUND', 5),
                                     ('CONTINUES', 3), ('ROUND', 1)])

        for bad in ({'title': 'More than 16 characters'},
                    {'soft_dips': [{'name': 'X'}]},
                    {'soft_dips': [{'name': 'X', 'time': '40:00'}]},
                    {'soft_dips': [{'name': 'X', 'count': 0}]},
                    {'soft_dips': [{'name': 'X', 'choices': ['A']}]},
                    {'soft_dips': [{'name': 'X', 'count': 1}, {'name': 'Y', 'count': 1}]}):
            with self.assertRaises(progear_assets.ProgearAssetsError):
                progear_assets.build_game_info(bad)

    def test_parse_tmx_flip_bits_and_empty(self):
        """parse_tmx_file decodes Tiled H/V flip bits and preserves NG_TILE_EMPTY."""
        gid_empty = 0
        gid_tile0 = 1
        gid_tile5_h = (1 + 5) | progear_assets.TMX_FLIP_H
        gid_tile300_hv = (1 + 300) | progear_assets.TMX_FLIP_H | progear_assets.TMX_FLIP_V
        tmx_xml = f"""<?xml version="1.0" encoding="UTF-8"?>
<map width="4" height="1" tilewidth="16" tileheight="16">
  <tileset firstgid="1" name="ts" tilewidth="16" tileheight="16" tilecount="400" columns="20">
    <tile id="5"><properties><property name="solid" value="true"/></properties></tile>
  </tileset>
  <layer name="Ground" width="4" height="1">
    <data encoding="csv">{gid_empty},{gid_tile0},{gid_tile5_h},{gid_tile300_hv}</data>
  </layer>
</map>
"""
        with tempfile.NamedTemporaryFile("w", suffix=".tmx", delete=False) as tf:
            tf.write(tmx_xml)
            tmx_path = tf.name
        try:
            w, h, tiles, coll, firstgid = progear_assets.parse_tmx_file(tmx_path)
            self.assertEqual((w, h, firstgid), (4, 1, 1))
            self.assertEqual(tiles[0], progear_assets.NG_TILE_EMPTY)
            self.assertEqual(tiles[1], 0)
            self.assertEqual(tiles[2], 5 | progear_assets.NG_TILE_HFLIP)
            self.assertEqual(tiles[3], 300 | progear_assets.NG_TILE_HFLIP | progear_assets.NG_TILE_VFLIP)
            self.assertEqual(list(coll), [0, 0, 1, 0])
        finally:
            os.unlink(tmx_path)


if __name__ == "__main__":
    unittest.main()
