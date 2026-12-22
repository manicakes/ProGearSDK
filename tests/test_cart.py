"""Host tests for tools/neo_cart.py."""

import sys
import tempfile
import unittest
import xml.etree.ElementTree as ElementTree
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'tools'))

import neo_cart  # noqa: E402

KB, MB = neo_cart.KB, neo_cart.MB


def ihex(address, data):
    body = bytes([len(data), address >> 8, address & 0xFF, 0]) + data
    return ':' + (body + bytes([-sum(body) & 0xFF])).hex() + '\n'


class PRom(unittest.TestCase):
    def test_swaps_bytes_and_pads(self):
        rom = neo_cart.build_prom(b'\x12\x34\x56')
        self.assertEqual(len(rom), 128 * KB)
        self.assertEqual(rom[:4], b'\x34\x12\xff\x56')

    def test_banked_data_starts_at_one_megabyte(self):
        image = bytes(MB) + b'\xab\xcd'
        rom = neo_cart.build_prom(image)
        self.assertEqual(len(rom), 2 * MB)
        self.assertEqual(rom[MB:MB + 2], b'\xcd\xab')

    def test_too_large_is_an_error(self):
        with self.assertRaises(neo_cart.CartError):
            neo_cart.build_prom(bytes(neo_cart.P_MAX + 2))


class Header(unittest.TestCase):
    def image(self, ngh=b'\x01\x23'):
        image = bytearray(0x400)
        image[0x100:0x108] = b'NEO-GEO\0'
        image[0x108:0x10A] = ngh
        image[0x116:0x11A] = (0x300).to_bytes(4, 'big')
        image[0x300:0x310] = neo_cart.DEFAULT_TITLE
        return bytes(image)

    def test_size_and_title(self):
        rom = neo_cart.swap16(neo_cart.build_prom(self.image(), 'My Game'))
        self.assertEqual(rom[0x10A:0x10E], (128 * KB).to_bytes(4, 'big'))
        self.assertEqual(rom[0x300:0x310], b'MY GAME         ')

    def test_own_title_stays(self):
        image = self.image().replace(neo_cart.DEFAULT_TITLE, b'THE REAL TITLE  ')
        rom = neo_cart.swap16(neo_cart.build_prom(image, 'My Game'))
        self.assertEqual(rom[0x300:0x310], b'THE REAL TITLE  ')

    def test_impossible_game_numbers(self):
        for ngh in (b'\0\0', b'\x12\xAB'):
            with self.assertRaises(neo_cart.CartError):
                neo_cart.build_prom(self.image(ngh), '')


class MRom(unittest.TestCase):
    def test_parts_land_at_their_addresses(self):
        rom = neo_cart.build_mrom(b'\xf3', b'\x01\x02', b'\x03\x04')
        self.assertEqual(rom[0], 0xF3)
        self.assertEqual(rom[0x1800:0x1802], b'\x01\x02')
        self.assertEqual(rom[0x2000:0x2002], b'\x03\x04')

    def test_driver_code_over_the_tables_is_an_error(self):
        with self.assertRaises(neo_cart.CartError):
            neo_cart.build_mrom(bytes(0x1800) + b'\xc9', b'\x01')

    def test_oversized_song_is_an_error(self):
        with self.assertRaises(neo_cart.CartError):
            neo_cart.build_mrom(b'\xf3', b'', bytes(0xF800 - 0x2000 + 1))


class IntelHex(unittest.TestCase):
    def test_records_and_gaps(self):
        text = ihex(0, b'\x01\x02') + ihex(4, b'\x05') + ':00000001ff\n'
        self.assertEqual(neo_cart.parse_ihex(text), b'\x01\x02\xff\xff\x05')

    def test_bad_checksum(self):
        with self.assertRaises(neo_cart.CartError):
            neo_cart.parse_ihex(':0100000001ff\n')


class Sizes(unittest.TestCase):
    def test_nothing_is_cut_to_size(self):
        tiles = bytes(range(256)) * (3 * MB // 256)
        rom = neo_cart.build_crom(tiles)
        self.assertEqual(len(rom), 4 * MB)
        self.assertEqual(rom[:len(tiles)], tiles)
        with self.assertRaises(neo_cart.CartError):
            neo_cart.build_srom(bytes(neo_cart.S_SIZE + 1))
        rom = neo_cart.build_srom(b'\x11' * neo_cart.S_SIZE, b'\x22' * 64)
        self.assertEqual(rom[neo_cart.S_TILES - 1:neo_cart.S_TILES + 65],
                         b'\x11' + b'\x22' * 64 + b'\x11')
        with self.assertRaises(neo_cart.CartError):
            neo_cart.build_srom(b'', bytes(neo_cart.S_SIZE - neo_cart.S_TILES + 32))
        with self.assertRaises(neo_cart.CartError):
            neo_cart.build_vrom(bytes(neo_cart.V_MAX + 1))


class SoftwareList(unittest.TestCase):
    def test_board_type(self):
        """Without it, MAME picks the type of the board at random (see write_mame)"""
        roms = {key: bytes(16) for key in neo_cart.ROM_KEYS}
        with tempfile.TemporaryDirectory() as directory:
            neo_cart.write_mame(directory, roms, 'game', 'Game', '2024', 'Me')
            tree = ElementTree.parse(Path(directory) / 'hash' / 'neogeo.xml')
        part = tree.find('software/part')
        self.assertEqual({f.get('name'): f.get('value') for f in part.findall('feature')},
                         {'slot': 'rom'})


if __name__ == '__main__':
    unittest.main()
