#!/usr/bin/env python3
"""
neo_cart.py - Turn build outputs into NeoGeo cartridge ROM images

Every image is checked against its hardware limit. Data that does not fit is an
error: nothing is ever cut to size.

Commands:
    prom    Linked 68000 image -> P-ROM (byte-swapped, padded)
    mrom    Z80 driver (Intel HEX) + sample tables + song -> M-ROM
    srom    Fix layer tiles -> S-ROM
    crom    Sprite tiles -> C-ROM half
    vrom    ADPCM samples -> V-ROM
    zip     All ROMs -> zip with cartridge-style file names
    mame    All ROMs -> MAME software-list cartridge (hash/ and roms/)
"""

import argparse
import hashlib
import os
import sys
import zipfile
import zlib
from xml.sax.saxutils import escape, quoteattr

KB = 1024
MB = 1024 * KB

P_FIXED = 1 * MB            # permanently mapped at 0x000000
P_MAX = 9 * MB              # fixed bank + 8 switchable 1 MB banks
S_SIZE = 128 * KB
S_TILES = 0x400 * 32
M_SIZE = 128 * KB
C_MAX = 64 * MB             # per half; 20-bit tile numbers x 64 bytes
V_MAX = 16 * MB             # 24-bit sample addresses

# Z80 ROM layout (see hal/z80/driver.s)
M_TABLES = 0x1800
M_SONG = 0x2000
M_END = 0xF800              # Z80 work RAM starts here


class CartError(Exception):
    """A ROM image that cannot be built as asked."""


def read(path):
    with open(path, 'rb') as f:
        return f.read()


def write(path, data):
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    with open(path, 'wb') as f:
        f.write(data)


def pad_to(data, size, what, fill=b'\xff'):
    if len(data) > size:
        raise CartError(f'{what} is {len(data):,} bytes, {len(data) - size:,} over '
                        f'the {size:,} byte limit')
    return data + fill * (size - len(data))


def pad_pow2(data, minimum, maximum, what, fill=b'\xff'):
    """Pad to the next power of two between minimum and maximum."""
    if len(data) > maximum:
        pad_to(data, maximum, what)
    size = minimum
    while size < len(data):
        size *= 2
    return pad_to(data, min(size, maximum), what, fill)


def swap16(data):
    out = bytearray(data)
    out[0::2], out[1::2] = data[1::2], data[0::2]
    return bytes(out)


DEFAULT_TITLE = b'@GAME TITLE HERE'     # hal/src/ng_arcade.c


def fill_header(image, title):
    """Complete the cartridge header with what is known only after linking."""
    if image[0x100:0x107] != b'NEO-GEO':
        raise CartError('the program does not begin with the header from crt0.s')
    ngh = image[0x108:0x10A].hex()
    if not ngh.isdigit() or ngh == '0000':
        raise CartError(f'NEO_NGH is {ngh}, it must be 0001 to 9999')
    size = len(image)
    image = bytearray(image)
    image[0x10A:0x10E] = size.to_bytes(4, 'big')
    settings = int.from_bytes(image[0x116:0x11A], 'big')
    if image[settings:settings + 16] == DEFAULT_TITLE:
        name = title.upper().encode('ascii', 'replace')[:16].ljust(16)
        image[settings:settings + 16] = name
    return bytes(image)


def build_prom(image, title=None):
    """Byte-swap a linked 68000 image and pad it to a P-ROM size."""
    if len(image) & 1:
        image += b'\xff'
    if len(image) <= P_FIXED:
        image = pad_pow2(image, 128 * KB, P_FIXED, 'P-ROM')
    else:
        banks = pad_pow2(image[P_FIXED:], 1 * MB, P_MAX - P_FIXED, 'Banked P-ROM data')
        image = image[:P_FIXED] + banks
    if title is not None:
        image = fill_header(image, title)
    return swap16(image)


def parse_ihex(text):
    """Parse Intel HEX into a dict-free flat image starting at address 0."""
    image = bytearray()
    for number, line in enumerate(text.splitlines(), 1):
        line = line.strip()
        if not line:
            continue
        if line[0] != ':':
            raise CartError(f'line {number}: not Intel HEX')
        record = bytes.fromhex(line[1:])
        if sum(record) & 0xFF:
            raise CartError(f'line {number}: bad checksum')
        count, address, kind = record[0], record[1] << 8 | record[2], record[3]
        if kind == 1:
            break
        if kind != 0:
            raise CartError(f'line {number}: unsupported record type {kind}')
        if len(image) < address + count:
            image.extend(b'\xff' * (address + count - len(image)))
        image[address:address + count] = record[4:4 + count]
    return bytes(image)


def build_mrom(driver, tables=b'', song=b''):
    """Combine the Z80 driver with its sample tables and song data."""
    image = bytearray(pad_to(b'', M_SIZE, 'M-ROM'))
    limit = M_TABLES if tables else M_END
    code_end = len(driver)
    if tables:
        # The driver reserves the table area, so its image may reach into it.
        # Only real code there is a problem.
        reserved = driver[M_TABLES:]
        if any(b not in (0x00, 0xFF) for b in reserved):
            raise CartError(f'the Z80 driver has code past 0x{M_TABLES:04X}, where the '
                            'sample tables go')
        code_end = min(code_end, M_TABLES)
    if code_end > limit:
        raise CartError(f'the Z80 driver ends at 0x{code_end:04X}, past 0x{limit:04X}')
    image[0:len(driver)] = driver
    if tables:
        if len(tables) > M_SONG - M_TABLES:
            raise CartError(f'sample tables are {len(tables):,} bytes, limit '
                            f'{M_SONG - M_TABLES:,}')
        image[M_TABLES:M_TABLES + len(tables)] = tables
    if song:
        if len(song) > M_END - M_SONG:
            raise CartError(f'song data is {len(song):,} bytes, limit {M_END - M_SONG:,}')
        image[M_SONG:M_SONG + len(song)] = song
    return bytes(image)


def build_srom(font, tiles=b''):
    """The system font, then the tiles of the game (see FIX_TILE_START in progear_assets.py)"""
    image = bytearray(pad_to(font, S_SIZE, 'S-ROM', b'\x00'))
    if S_TILES + len(tiles) > S_SIZE:
        raise CartError(f'{len(tiles) // 32} fix layer tiles, limit {(S_SIZE - S_TILES) // 32}')
    image[S_TILES:S_TILES + len(tiles)] = tiles
    return bytes(image)


def build_crom(data):
    return pad_pow2(data, 1 * MB, C_MAX, 'C-ROM half', b'\x00')


def build_vrom(data):
    return pad_pow2(data, 512 * KB, V_MAX, 'V-ROM', b'\x00')


ROM_KEYS = ('p1', 's1', 'm1', 'v1', 'c1', 'c2')


def load_roms(args):
    return {key: read(getattr(args, key)) for key in ROM_KEYS}


def write_zip(path, files):
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    with zipfile.ZipFile(path, 'w', zipfile.ZIP_DEFLATED, compresslevel=1) as z:
        for name, data in files:
            # A fixed date keeps identical ROMs giving identical zips
            info = zipfile.ZipInfo(name, date_time=(1990, 1, 1, 0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            z.writestr(info, data)


def rom_xml(name, data, offset, loadflag=None):
    flag = f'loadflag="{loadflag}" ' if loadflag else ''
    crc = f'{zlib.crc32(data):08x}'
    sha1 = hashlib.sha1(data).hexdigest()
    return (f'\t\t\t\t<rom {flag}name="{name}" offset="0x{offset:06x}" '
            f'size="0x{len(data):06x}" crc="{crc}" sha1="{sha1}"/>')


def area_xml(name, size, roms, wide=False):
    attrs = 'width="16" endianness="big" ' if wide else ''
    body = '\n'.join(roms)
    return (f'\t\t\t<dataarea name="{name}" {attrs}size="0x{size:06x}">\n{body}\n'
            f'\t\t\t</dataarea>')


def write_mame(outdir, roms, name, title, year, manufacturer):
    """Write a software list with one cartridge, and the ROM zip it names."""
    if not name.replace('_', '').isalnum() or name != name.lower():
        raise CartError(f'MAME needs a lower-case alphanumeric game name, got "{name}"')
    areas = [
        area_xml('maincpu', len(roms['p1']),
                 [rom_xml('p1.bin', roms['p1'], 0, 'load16_word_swap')], wide=True),
        area_xml('fixed', S_SIZE, [rom_xml('s1.bin', roms['s1'], 0)]),
        area_xml('audiocpu', len(roms['m1']), [rom_xml('m1.bin', roms['m1'], 0)]),
        area_xml('ymsnd:adpcma', len(roms['v1']), [rom_xml('v1.bin', roms['v1'], 0)]),
        area_xml('sprites', 2 * len(roms['c1']),
                 [rom_xml('c1.bin', roms['c1'], 0, 'load16_byte'),
                  rom_xml('c2.bin', roms['c2'], 1, 'load16_byte')]),
    ]
    # MAME does not initialize the type of the board if the list has no "slot" feature. At
    # random, it was one with copy protection, whose ROM banks never switch
    xml = f'''<?xml version="1.0"?>
<!DOCTYPE softwarelist SYSTEM "softwarelist.dtd">
<softwarelist name="neogeo" description="ProGearSDK build">
	<software name={quoteattr(name)}>
		<description>{escape(title)}</description>
		<year>{year}</year>
		<publisher>{escape(manufacturer)}</publisher>
		<sharedfeat name="release" value="MVS,AES"/>
		<sharedfeat name="compatibility" value="MVS,AES"/>
		<part name="cart" interface="neo_cart">
			<feature name="slot" value="rom"/>
{chr(10).join(areas)}
		</part>
	</software>
</softwarelist>
'''
    write_zip(os.path.join(outdir, 'roms', 'neogeo', f'{name}.zip'),
              [(f'{key}.bin', roms[key]) for key in ROM_KEYS])
    # Written last: the Makefile uses its date to know the zip is complete
    write(os.path.join(outdir, 'hash', 'neogeo.xml'), xml.encode('utf-8'))


def main():
    parser = argparse.ArgumentParser(description=__doc__.strip().splitlines()[0],
                                     formatter_class=argparse.RawDescriptionHelpFormatter,
                                     epilog=__doc__)
    commands = parser.add_subparsers(dest='command', required=True)

    def command(name, takes_input):
        sub = commands.add_parser(name)
        sub.add_argument('-o', '--output', required=True)
        if takes_input:
            sub.add_argument('input', nargs='?' if name in ('crom', 'vrom') else None,
                             help='input file (omit for an empty ROM)')
        else:
            for key in ROM_KEYS:
                sub.add_argument(f'--{key}', required=True)
        return sub

    command('prom', True).add_argument('--title', help='complete the header, with this title '
                                       'unless the game has its own')
    mrom = command('mrom', True)
    mrom.add_argument('--tables', help='sample tables from progear_assets.py')
    mrom.add_argument('--song', help='song data from ngsong.py')
    command('srom', True).add_argument('--tiles', help='tiles from progear_assets.py')
    command('crom', True)
    command('vrom', True)
    command('zip', False).add_argument('--ngh', type=int, default=999)
    mame = command('mame', False)
    mame.add_argument('--name', required=True, help='software name')
    mame.add_argument('--title', default='ProGear Game')
    mame.add_argument('--year', default='2024')
    mame.add_argument('--manufacturer', default='Homebrew')
    args = parser.parse_args()

    try:
        data = read(args.input) if getattr(args, 'input', None) else b''
        if args.command == 'prom':
            write(args.output, build_prom(data, args.title))
        elif args.command == 'mrom':
            write(args.output, build_mrom(parse_ihex(data.decode('ascii')),
                                          read(args.tables) if args.tables else b'',
                                          read(args.song) if args.song else b''))
        elif args.command == 'srom':
            write(args.output, build_srom(data, read(args.tiles) if args.tiles else b''))
        elif args.command == 'crom':
            write(args.output, build_crom(data))
        elif args.command == 'vrom':
            write(args.output, build_vrom(data))
        elif args.command == 'zip':
            roms = load_roms(args)
            prefix = f'{args.ngh % 1000:03d}'
            write_zip(args.output, [(f'{prefix}-{k}.{k}', roms[k]) for k in ROM_KEYS])
        elif args.command == 'mame':
            write_mame(args.output, load_roms(args), args.name, args.title, args.year,
                       args.manufacturer)
    except (CartError, OSError) as e:
        print(f'neo_cart: error: {e}', file=sys.stderr)
        sys.exit(1)


if __name__ == '__main__':
    main()
