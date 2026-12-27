#!/usr/bin/env python3
"""
run.py - Run a cartridge in headless MAME and report its test results

The cartridge directory comes from `neo_cart.py mame`. The system ROM is the one from
hal/bios, so no official file is needed.

Usage:
    run.py --cart build/test_actor/mame --bios ../../hal/build/bios test_actor
    run.py --cart ../../demos/showcase/build/mame --bios ../../hal/build/bios \\
           --smoke 600 --press 60:J,80:A showcase
"""

import argparse
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent


def find_mame():
    return (os.environ.get('MAME') or shutil.which('mame')
            or shutil.which('mame', path='/usr/games'))


def main():
    parser = argparse.ArgumentParser(description=__doc__.strip().splitlines()[0])
    parser.add_argument('name')
    parser.add_argument('--cart', required=True, help='directory with hash/ and roms/')
    parser.add_argument('--bios', required=True, help='directory with neogeo.zip')
    parser.add_argument('--smoke', type=int, metavar='FRAMES',
                        help='pass if the cartridge runs this long without a fault')
    parser.add_argument('--press', default='', help='scripted input, frame:button,...')
    parser.add_argument('--snap', help='directory for a final screenshot')
    parser.add_argument('--timeout', type=int, default=180, help='seconds')
    args = parser.parse_args()

    mame = find_mame()
    if not mame:
        sys.exit('run.py: mame not found; install it or set MAME')

    env = dict(os.environ)
    if args.smoke:
        env['RT_FRAMES'], env['RT_SMOKE'] = str(args.smoke), '1'
    if args.press:
        env['RT_PRESS'] = args.press
    if args.snap:
        env['RT_SNAP'] = '1'

    cart = Path(args.cart).resolve()
    # Settings, NVRAM and memory cards must not carry over between runs
    with tempfile.TemporaryDirectory() as home:
        command = [
            mame, 'neogeo', args.name,
            '-hashpath', str(cart / 'hash'),
            '-rompath', f'{cart / "roms"};{Path(args.bios).resolve()}',
            '-homepath', home, '-cfg_directory', home, '-nvram_directory', home,
            '-snapshot_directory', str(Path(args.snap).resolve()) if args.snap else home,
            '-video', 'none', '-sound', 'none', '-nothrottle', '-skip_gameinfo',
            '-autoboot_delay', '0', '-autoboot_script', str(HERE / 'rt.lua'),
        ]
        try:
            run = subprocess.run(command, env=env, cwd=home, timeout=args.timeout,
                                 stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
            output = run.stdout
        except subprocess.TimeoutExpired as e:
            output = (e.stdout or b'').decode(errors='replace') + '\nRT @result hang'

    result = None
    print(f'--- {args.name}')
    for line in output.splitlines():
        if line.startswith('RT @result '):
            result = line.split()[-1]
        elif line.startswith('RT '):
            print(line[3:])
    if result is None:
        print(output)
        result = 'no result'
    print(f'{"PASS" if result == "pass" else "FAIL"} {args.name}'
          f'{"" if result == "pass" else f" ({result})"}')
    sys.exit(0 if result == 'pass' else 1)


if __name__ == '__main__':
    main()
