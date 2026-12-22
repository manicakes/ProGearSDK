#!/usr/bin/env python3
"""
showcase.py - Open one showcase scene through its menus and play it for a while

Drives the same menus a player would, so it also covers screen switching. Fails
if the 68000 faults. Usage: showcase.py SCENE [run.py options]
"""

import re
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
SHOWCASE = HERE.parent.parent / 'demos' / 'showcase'

SCENES = re.findall(r'^#define DEMO_ID_(\w+)\s+\d+',
                    (SHOWCASE / 'src' / 'demo_ids.h').read_text(), re.M)
PAGE = int(re.search(r'#define NG_SCENE_MENU_PAGE\s+(\d+)',
                     (SHOWCASE / 'src' / 'scenemenu.h').read_text()).group(1))
BALL_MENU_ACTIONS = 5       # items above "Scenes" in the first scene's menu
PLAY_FRAMES = 420


def script(scene):
    """Build "frame:button" input that opens a scene, then plays it."""
    keys, frame = [], 60

    def press(key, times=1, gap=12):
        nonlocal frame
        for _ in range(times):
            keys.append(f'{frame}:{key}')
            frame += gap

    index = SCENES.index(scene)
    press('S', gap=50)
    press('J', BALL_MENU_ACTIONS)
    press('A', gap=30)
    for _ in range(index // PAGE):
        press('J', PAGE)
        press('A', gap=30)
    press('J', index % PAGE)
    press('A', gap=90)
    for key in 'RALBJCUD':
        press(key, gap=30)
    return ','.join(keys), frame + PLAY_FRAMES


def main():
    scene = sys.argv[1].upper()
    keys, frames = script(scene)
    print(f'=== {scene.lower()}', flush=True)
    sys.exit(subprocess.call([sys.executable, str(HERE / 'run.py'), '--smoke', str(frames),
                              '--press', keys, *sys.argv[2:], 'showcase']))


if __name__ == '__main__':
    main()
