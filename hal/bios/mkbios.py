#!/usr/bin/env python3
"""
mkbios.py - Pack the system ROM of the SDK into a neogeo.zip that MAME accepts

Every file is generated: the 68000 program from bios.s, a silent Z80 program, a
blank fix font and a computed sprite-shrink table. MAME sees that they are not the
official ones. It says so, and in a window it waits for a key then.
"""

import sys
import zipfile

BIOS_SIZE = 0x20000


def shrink_table():
    """Lines kept at each vertical shrink level, spread evenly.

    Stands in for the console's 000-lo ROM, whose exact choice of lines differs.
    """
    order = sorted(range(256), key=lambda i: int(f'{i:08b}'[::-1], 2))
    table = bytearray()
    for level in range(256):
        kept = bytes(sorted(order[:level + 1]))
        table += kept + b'\xff' * (256 - len(kept))
    return bytes(table)


def main():
    program, output = sys.argv[1:]
    with open(program, 'rb') as f:
        bios = f.read()
    if len(bios) != BIOS_SIZE:
        sys.exit(f'mkbios: expected {BIOS_SIZE} bytes, got {len(bios)}')
    swapped = bytearray(BIOS_SIZE)
    swapped[0::2], swapped[1::2] = bios[1::2], bios[0::2]
    z80 = b'\xf3\x18\xfe'.ljust(0x20000, b'\x00')   # di; jr $
    with zipfile.ZipFile(output, 'w', zipfile.ZIP_DEFLATED) as z:
        z.writestr('sp-s2.sp1', bytes(swapped))
        z.writestr('sm1.sm1', z80)
        z.writestr('sfix.sfix', bytes(0x20000))
        z.writestr('000-lo.lo', shrink_table() * 2)


if __name__ == '__main__':
    main()
