#!/usr/bin/env python3
"""
retro.py - Asks Retro Diffusion (https://retrodiffusion.ai) for a drawing

The pictures of this demo are its work. drawn/prompts.json has what was asked for each file in
drawn/. Nearly all requests also had a picture to begin with, which decides about pose and size:
one of an older version of this demo, whose people were 3D models. Where prompts.json has an
input_image, the drawing itself takes that part now. Loops need --image: the picture that they
begin with. The result is not saved in here, so look at it first, and read STYLE.md before asking
for something new:

    export RETRO_DIFFUSION_KEY=...      # From your account. Never put it into a file here
    python3 art/retro.py lou_0 --cost
    python3 art/retro.py lou_0 --image poses.png --seed 12 -o /tmp/lou.png
    python3 art/retro.py --prompt "A parking meter, dented" --size 64x96 -o /tmp/meter.png

Then put it into drawn/, its place into drawn/places.json, and run make_art.py.
"""

import argparse
import base64
import io
import json
import os
import sys
import time
import urllib.error
import urllib.request
from pathlib import Path

from PIL import Image

API = 'https://api.retrodiffusion.ai/v2'
DRAWN = Path(__file__).resolve().parent / 'drawn'
PROMPTS = DRAWN / 'prompts.json'


def call(path, body=None):
    key = os.environ.get('RETRO_DIFFUSION_KEY')
    if not key:
        sys.exit('RETRO_DIFFUSION_KEY is not set')
    request = urllib.request.Request(
        API + path, None if body is None else json.dumps(body).encode(),
        {'X-RD-Token': key, 'Content-Type': 'application/json', 'User-Agent': 'pixel-client'})
    try:
        with urllib.request.urlopen(request, timeout=120) as answer:
            return json.load(answer)
    except urllib.error.HTTPError as e:
        sys.exit(f'{e.code}: {e.read().decode()[:400]}')


def encoded(path):
    """A picture as the service takes it: without transparency, on gray"""
    picture = Image.open(path).convert('RGBA')
    flat = Image.new('RGB', picture.size, (128, 128, 128))
    flat.paste(picture, (0, 0), picture)
    data = io.BytesIO()
    flat.save(data, 'PNG')
    return base64.b64encode(data.getvalue()).decode()


def main():
    parser = argparse.ArgumentParser(description='Asks Retro Diffusion for a drawing')
    parser.add_argument('name', nargs='?', help='what to ask for again, from prompts.json')
    parser.add_argument('--prompt', help='something else')
    parser.add_argument('--style')
    parser.add_argument('--size', help='for example 128x144')
    parser.add_argument('--seed', type=int)
    parser.add_argument('--image', help='a picture to begin with')
    parser.add_argument('--strength', type=float, help='how far to go away from it (0.5)')
    parser.add_argument('--reference', action='append', default=[], help='what it should look like')
    parser.add_argument('--cost', action='store_true', help='only say what it costs')
    parser.add_argument('-o', '--output')
    args = parser.parse_args()

    known = json.loads(PROMPTS.read_text())
    if args.name and args.name not in known:
        parser.error(f'{args.name} is not in prompts.json')
    ask = known.get(args.name, {'style': 'rd_core__default', 'width': 128, 'height': 128, 'seed': 1})
    if not args.name and not args.prompt:
        parser.error('a name or a prompt is needed')
    if not args.cost and not args.output:
        parser.error('-o is needed')
    width, height = map(int, args.size.split('x')) if args.size else (ask['width'], ask['height'])
    body = {'prompt': args.prompt or ask['prompt'], 'prompt_style': args.style or ask['style'],
            'width': width, 'height': height, 'num_images': 1,
            'seed': ask['seed'] if args.seed is None else args.seed}
    image = args.image or (DRAWN / ask['input_image'] if 'input_image' in ask else None)
    references = args.reference or [DRAWN / r for r in ask.get('reference_images', [])]
    if image:
        body.update(input_image=encoded(image), strength=args.strength or ask.get('strength', 0.5))
    if references:
        body['reference_images'] = [encoded(r) for r in references]

    if 'animation' in body['prompt_style']:     # Eight pictures. The last one is the input image
        body.pop('strength', None)
        body.update(frames_duration=8, loop_animation=True, return_spritesheet=True, remove_bg=True)

    cost = call('/inferences', dict(body, check_cost=True))['balance_cost']
    print(f'${cost}')
    if args.cost:
        return
    task = call('/inferences', body)['task_id']
    while True:
        time.sleep(3)
        state = call('/inferences/tasks/' + task)
        if state['status'] == 'failed':
            sys.exit(state['error'])
        if state['status'] == 'succeeded':
            break
    Path(args.output).write_bytes(base64.b64decode(state['result']['base64_images'][0]))
    print(args.output)


if __name__ == '__main__':
    main()
