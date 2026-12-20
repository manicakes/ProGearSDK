#!/usr/bin/env python3
"""Unit tests for tools/progear_assets.py."""

import os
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
        """pack_scb1_entry packs 20-bit tile indices and flip/auto-anim flags."""
        e = progear_assets.pack_scb1_entry(0xA1234, h_flip=1, v_flip=1, auto_anim=2)
        self.assertEqual((e >> 16) & 0xFFFF, 0x1234)
        self.assertEqual(e & 0xFF, (0xA << 4) | (2 << 2) | 0x02 | 0x01)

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
