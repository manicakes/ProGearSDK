#!/usr/bin/env python3
"""
make_art.py - Draws every picture and sound of the demo into assets/

The results are in the repository, so this is only needed after changing something here.
It needs numpy, numba, Pillow and PyYAML:

    python3 art/make_art.py             # Everything, in about three minutes
    python3 art/make_art.py city sound  # Only these modules
"""

import sys

import cast
import city
import effects
import lettering
import sound
import things
from pixels import write_palettes

MODULES = {m.__name__: m for m in (sound, city, things, effects, lettering, cast)}


def main():
    for name in sys.argv[1:] or MODULES:
        print(name)
        MODULES[name].make()
    write_palettes()


if __name__ == '__main__':
    main()
