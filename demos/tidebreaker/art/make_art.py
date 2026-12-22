#!/usr/bin/env python3
"""
make_art.py - Draws every picture and sound of the demo into assets/

The results are in the repository, so this is only needed after changing something here.
It needs numpy, numba, Pillow and PyYAML:

    python3 art/make_art.py             # Everything, in about a minute
    python3 art/make_art.py hero sound  # Only these modules
"""

import sys

import boss
import effects
import foes
import hero
import lettering
import scenery
import sound
import train
from pixels import write_palettes

MODULES = {m.__name__: m for m in (sound, effects, scenery, lettering, foes, train, boss, hero)}


def main():
    for name in sys.argv[1:] or MODULES:
        print(name)
        MODULES[name].make()
    train.track()
    write_palettes()


if __name__ == '__main__':
    main()
