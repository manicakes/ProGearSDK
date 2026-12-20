#!/usr/bin/env python3
"""Unit tests for tools/progear_assets.py."""

import os
import sys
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


if __name__ == "__main__":
    unittest.main()
