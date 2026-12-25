#!/usr/bin/env python3
"""
make_art.py - Makes every picture and sound of the demo in assets/

The pictures come from the drawings in drawn/. The results are in the repository, so this is only
needed after changing something here. It needs numpy, Pillow and PyYAML:

    python3 art/make_art.py               # Everything, in about a minute
    python3 art/make_art.py street sound  # Only these modules
"""

import sys

import cast
import effects
import lettering
import panel
import sound
import street
import subway
import things
from pixels import write_palettes

MODULES = {m.__name__: m for m in (sound, street, subway, things, effects, lettering, panel, cast)}


def main():
    for name in sys.argv[1:] or MODULES:
        print(name)
        MODULES[name].make()
    write_palettes(every=not sys.argv[1:])


if __name__ == '__main__':
    main()
