"""
subway.py - 50th Street station, and a train of the C line

The walls and floors are pictures that the game lights place by place, so no light is in them. Each
place is 16 pixels wide and as high as a band of rows, and has 15 colors of its own.
"""

import numpy as np

from drawings import find_colors, parts, put, spread, to_colors, whole, without_specks
from pixels import Palette, save
from rolling import BLUE, RED, bottle, can
from street import load, picture, seam
from things import dimmed, flat, lit, shining, write_looks

# === Cutting out. The sheets have a plain background, but not always the same gray ===

def near(a, color, much):
    return (abs(a[..., :3].astype(int) - color) < much).all(-1)


def edge_of(solid):
    p = np.pad(solid, 1)
    return solid & ~(p[:-2, 1:-1] & p[2:, 1:-1] & p[1:-1, :-2] & p[1:-1, 2:])


def cut(name, x, y, w, h, keep=1, holes=0):
    """One thing from a sheet. Its outline is dark, so light pixels at the edge are what is left of
    the background. `holes` cuts out what can be seen through it, too, from that many pixels on"""
    a = load(name)[y:y + h, x:x + w].copy()
    if (a[..., 3] > 127).all():
        ring = np.concatenate([a[0], a[-1], a[:, 0], a[:, -1]])[:, :3]
        back = np.median(ring, 0).astype(int)
        gray = near(a, back, 13)
        rim = [(v, u) for v in range(h) for u in (0, w - 1)]
        rim += [(v, u) for u in range(w) for v in (0, h - 1)]
        solid = ~spread(gray, rim)
        if holes:
            for p in parts(solid & near(a, back, 7)):
                if p.sum() >= holes:
                    solid &= ~p
    else:
        solid = a[..., 3] > 127
        back = np.array((170, 170, 170))
    light = a[..., :3].astype(int)
    for _ in range(3):                  # Gray like the background, but a little off
        solid &= ~(edge_of(solid) & (np.ptp(light, -1) < 26) & (light.min(-1) > back.min() - 34) &
                   (light.max(-1) < back.max() + 60))
    body = np.zeros(solid.shape, bool)
    for p in parts(solid)[:keep]:
        body |= p
    a[~body] = 0
    a[body, 3] = 255
    return a


def framed(a, size, low=2):
    """In the middle of a frame, with its lowest pixel some lines above the end of it"""
    ys, xs = np.nonzero(a[..., 3])
    a = a[ys.min():ys.max() + 1, xs.min():xs.max() + 1]
    return put(a, size, (size[0] - a.shape[1]) // 2, size[1] - low - a.shape[0])


def bent(a, much, foot=0, hand=None):
    """Somebody in a train that sways. The feet stay, and so does a hand that holds on to
    something. In between each line goes as far as a bent rod would"""
    ys = np.flatnonzero(a[..., 3].any(1))
    top, low = ys[0], ys[-1] - foot
    out = np.zeros_like(a)
    for y in range(a.shape[0]):
        up = min(max(low - y, 0) / (low - top), 1)
        x = np.sin(up * np.pi) if hand else up**1.5
        out[y] = np.roll(a[y], round(much * x), 0)
    return out


def shorter(a, places):
    """Take lines out where one looks like the next, so that no other pixel changes. `places` has
    the first and last line of each place, and how many"""
    a = a.astype(int)
    gone = []
    for first, last, count in places:
        for _ in range(count):          # Not two next to each other, as long as there are others
            def cost(y):
                close = min((abs(y - g) for g in gone), default=9)
                return abs(a[y] - a[y + 1]).sum() + (4000 if close < 2 else 0)
            gone.append(min((y for y in range(first, last) if y not in gone), key=cost))
    kept = np.delete(a, gone, 0)
    return np.pad(kept, ((len(gone), 0), (0, 0), (0, 0))).astype(np.uint8)


def nodding(a, neck, down):
    """The head sinks, and what is below the neck stays"""
    out = a.copy()
    out[:neck] = 0
    moved = a[:neck]
    there = moved[..., 3] > 0
    out[down:neck + down][there] = moved[there]
    return out


# === The station ===

BLACK = (10, 9, 14, 255)
TUBE = (236, 244, 232, 255), (196, 214, 198, 255)
FAR_TUBES = range(40, 1024, 176)        # The game has the same numbers


def paste(a, b, x, y):
    h, w = b.shape[:2]
    there = b[..., 3] > 0
    a[y:y + h, x:x + w][there] = b[there]


def station():
    """The other side of the tracks: two drawings, which meet in a joint of the tiles"""
    a, b = load('station_a'), load('station_b')
    b[:158] = b[2:].copy()              # Its stripes are a little lower
    b[76:92, 200:236] = b[76, 196]      # A dark spot was on the poster, instead of a rat
    paste(b, cut('rats', 0, 0, 48, 48)[24:], 196, 72)
    both = np.concatenate([a, b], 1)
    for x in FAR_TUBES:                 # Lamps at the ceiling. Everything else is dark without them
        both[22:29, x - 25:x + 25] = BLACK
        both[23, x - 24:x + 24] = (120, 124, 122, 255)
        both[25:27, x - 23:x + 23] = TUBE[0]
        both[27, x - 23:x + 23] = TUBE[1]
    picture(both, 'station')


PLATE = 368                             # Of both drawings, so that they go on after 704 pixels


def endless(a, b, height, bright, width=PLATE):
    """Two drawings of a floor that meet at crooked lines, and so go on forever"""
    both = []
    for p in (a, b):
        rgb = p[:height, :width, :3].astype(float)
        both.append(np.clip(rgb * (np.array(bright) / rgb[height // 2:].mean((0, 1))), 0, 255))
    a, b, o = *both, 16
    whole = np.concatenate([a[:, o:-o], seam(a[:, -o:], b[:, :o]), b[:, o:-o],
                            seam(b[:, -o:], a[:, :o])], 1)
    return np.dstack([whole, np.full(whole.shape[:2], 255)]).astype(np.uint8)


def platform():
    picture(endless(load('platform_a'), load('platform_b'), 80, (176, 174, 168)), 'platform')


# === The train, from outside ===

CAR = 40, 472                           # From one end of a car to the other in the drawing
GAP = 16
DOOR = 52, 26, 132, 138                 # One door with its frame, in the drawing
LEAVES = 58, 91, 124                    # Left edge, middle and right edge of what moves
SILL = 135


def in_the_tunnel(a):
    """Dark steel, windows with light in them, and what falls out of them"""
    rgb = a[..., :3].astype(float)
    window = (rgb[..., 0] > 215) & (rgb[..., 1] > 165) & (rgb[..., 2] < 200)
    window[:30], window[84:] = False, False
    sign = (rgb[..., 0] > 200) & (rgb[..., 1] < 170) & (np.arange(a.shape[0])[:, None] < 52)
    inside = (rgb[..., 0] > 100) & (rgb[..., 0] > rgb[..., 2] * 1.3)
    inside[:36], inside[83:] = False, False
    glow = np.zeros(a.shape[:2])
    for r in range(1, 40):
        glow[r:] = np.maximum(glow[r:], window[:-r] * (1 - r / 40))
    steps = np.select([glow > .7, glow > .4, glow > .1], [.5, .3, .12], 0)[..., None]
    dark = rgb * ((.50, .51, .60) + steps * (1, .82, .5))
    keep = window | sign | inside
    dark[keep] = rgb[keep]
    out = a.copy()
    out[..., :3] = np.clip(dark, 0, 255)
    return out


def interior():
    """What one sees through an open door"""
    a = load('car').astype(float)
    a[..., :3] = np.clip(a[..., :3] * (1.14, 1.08, .92), 0, 255)
    return a.astype(np.uint8)[32:, 160:]


def trains():
    a = in_the_tunnel(load('subway'))
    a = np.concatenate([a, np.zeros((16, a.shape[1], 4), np.uint8)])[:144]
    a[:, 380:472] = a[:, 50:142]        # A piece of graffiti was on the second door
    car = a[:, CAR[0]:CAR[1]].copy()
    car[:, 0] = car[:, -1] = 0          # Its ends are a little round
    car[:, 1] = car[:, -2] = BLACK
    car[0:2, :4] = car[0:2, -4:] = 0
    gap = np.zeros((144, GAP, 4), np.uint8)
    gap[6:130] = (14, 13, 18, 255)      # The bellows between the cars
    gap[6:130, 1::3] = (34, 32, 40, 255)
    gap[118:124] = (52, 48, 50, 255)
    picture(np.concatenate([car, gap], 1), 'subway', 48)

    x0, y0, x1, y1 = DOOR
    left, middle, right = LEAVES
    room = interior()
    frames = []
    for k in range(5):
        f = a.copy()
        open_ = k * 7 + (k > 0) * 2
        f[34:SILL, left:right] = room[:SILL - 34, 14:14 + right - left]
        for y in range(28, SILL):       # The leaves go into the wall
            f[y, left:middle - open_] = a[y, left + open_:middle]
            f[y, middle + open_:right] = a[y, middle:right - open_]
        f[28:34, left:right] = a[28:34, left:right]
        frames.append(put(f[y0:y1, x0:x1], (80, 112), 0, 0))
    picture(np.concatenate(frames, 1), 'doorway', 30)


# === The ride ===

GLASS = (218, 292, 48, 95), (98, 121, 50, 93), (132, 156, 50, 93)
RIDE = 768


def riding():
    a = load('car')
    dark = a[..., :3].astype(int).max(-1) < 62
    for x0, x1, y0, y1 in GLASS:        # The tunnel moves behind the windows
        for shift in (-256, 0, 256):
            l, r = max(x0 + shift, 0), min(x1 + shift, 512)
            if l < r:
                part = dark[y0:y1, l:r]
                hole = max(parts(part), key=np.sum) if part.any() else part
                for p in parts(part):
                    if p.sum() > 60:
                        a[y0:y1, l:r][p] = 0
    a = dimmed(a, (.97, 1, .86))        # Old fluorescent tubes. Their light in the game is white
    whole_car = np.concatenate([a, a[:, :RIDE - 512]], 1)
    picture(whole_car, 'car')
    # Gray without any color stays gray in all light. A little color turns into tiles in green and
    # purple when it is dark, because there are so few dark colors
    floor = load('car_floor')
    floor[..., :3] = (floor[..., :3] @ np.array((.3, .59, .11)))[..., None]
    picture(endless(floor[8:], np.roll(floor, 170, 1)[8:], 64, (148, 148, 148), 400), 'car_floor')


def rushing(a, far, count, name):
    """What goes by so fast that it is only stripes: each pixel is what passes in one frame"""
    rgb = a[..., :3].astype(float)
    soft = sum(np.roll(rgb, k, 1) for k in range(far)) / far
    out = a.copy()
    out[..., :3] = np.clip(soft, 0, 255)
    colors = find_colors([out], count)
    n = without_specks(to_colors(out, colors), colors)
    save(name, n, Palette.of(name, colors))


LAMP = 256                              # Where the lamp is in the picture of the tunnel


def outside():
    """The tunnel with its lamps, a station without a stop, and another train"""
    a = load('tunnel')[12:60].copy()
    rgb = a[..., :3].astype(float) * (.52, .50, .60)
    y, x = np.mgrid[0:48, 0:512]
    far = np.hypot((x - LAMP) * .5, y - 14)
    for reach, light in ((62, .35), (40, .8), (22, 1.6)):   # Light in steps
        rgb = np.where((far < reach)[..., None], a[..., :3] * np.array((1.5, 1.05, .5)) * light, rgb)
    a[..., :3] = np.clip(rgb, 0, 255)
    a[9:19, LAMP - 14:LAMP + 14, :3] = (255, 226, 150)
    rushing(a, 12, 15, 'tunnel')

    b = load('station_a')[33:81].copy()
    b[..., :3] = np.clip(b[..., :3] * 1.18, 0, 255)
    rushing(b[:, :352], 12, 15, 'passing')

    c = in_the_tunnel(load('subway'))[35:83]
    c = c[:, CAR[0]:CAR[1]].copy()
    c = np.concatenate([c, np.full((48, GAP, 4), (14, 13, 18, 255), np.uint8)], 1)
    rushing(c, 26, 15, 'alongside')


# === People ===

# Clothes that had the color of the background, so parts of them are missing in these lines
WHITE = {'walk_boy': (36, 67)}


def closed(a, top, low):
    for y in range(top, low):
        xs = np.flatnonzero(a[y, :, 3])
        for x0, x1 in zip(xs, xs[1:]):
            if 1 < x1 - x0 < 15:
                a[y, x0 + 1:x1] = (206, 210, 222, 255)


GREEN = 60, 190, 90                     # Behind some loops


def loop(name, count=8):
    """The pictures of a loop, cut out"""
    a = load(name)
    w, h = LOOPS[name]
    if (a[..., 3] > 127).all():
        a[near(a, GREEN, 24)] = 0
    out = []
    for i in range(count):
        x, y = i % (a.shape[1] // w) * w, i // (a.shape[1] // w) * h
        f = a[y:y + h, x:x + w].copy()
        solid = f[..., 3] > 127
        body = np.zeros(solid.shape, bool)
        for p in parts(solid)[:1]:
            body |= p
        f[~body] = 0
        if name in WHITE:
            closed(f, *WHITE[name])
        if name in FACES:
            with_face(f, *FACES[name])
        out.append(f)
    return out


# What two faces lost when they became loops: nose, mouth and wrinkles. Where the skin begins at the
# forehead is the first line, and its middle the middle one
FACES = {'bags_idle': ((222, 164, 123), {'s': (186, 112, 80), 'm': (120, 46, 40)}, 5, (
            '...ss...ss...',
            '.............',
            '.............',
            '...ss...ss...',
            '......s......',
            '.....sss.....',
            '..s.......s..',
            '...s.....s...',
            '.....mmm.....')),
         'girl_idle': ((131, 65, 49), {'m': (82, 32, 24)}, 11, (
            '......mm.....',
            '.............',
            '.............',
            '....mmmmm....'))}


def with_face(f, skin, colors, down, marks):
    ys, xs = np.nonzero(near(f, skin, 12) & (np.arange(len(f)) < 40)[:, None])
    top = ys.min()
    low = ys <= top + 12
    middle = int(xs[low].min() + xs[low].max()) // 2
    for y, row in enumerate(marks):
        for x, c in enumerate(row):
            at = top + down + y, middle - len(row) // 2 + x
            if c in colors and near(f[at], skin, 12):
                f[at] = (*colors[c], 255)
    if 's' in colors:                   # The neck has a color that nobody misses
        f[near(f, (131, 90, 98), 12)] = (*colors['s'], 255)


LOOPS = {'newspaper_wind': (80, 128), 'sax_play': (72, 120), 'beggar_cup': (96, 96),
         'walk_suit': (80, 128), 'walk_coat': (80, 128), 'walk_boy': (80, 128),
         'walk_nurse': (80, 128), 'office_idle': (64, 128), 'bags_idle': (80, 112),
         'police_idle': (64, 128), 'girl_idle': (72, 128),
         'rat_runs': (64, 48), 'rat_carries': (64, 48)}


def musicians():
    case = cut('commuters', 86, 222, 58, 34)
    frames = []
    for f in loop('sax_play'):
        f[:, 57:] = np.where((np.arange(120) < 90)[:, None, None], f[:, 57:], 0)
        out = put(f, (128, 128), 4, 8)
        paste(out, case, 62, 94)
        frames.append(out)
    lit('sax', frames)
    drums = []
    for i in range(3):
        a = cut('drummer', i * 128, 0, 128, 121, holes=6)
        drums.append(put(a, (96, 128), -18, 5))
    lit('drummer', drums)


def waiting():
    lit('reader', [put(f, (80, 128), 0, 0) for f in loop('newspaper_wind')])
    for name in ('beggar_cup', 'office_idle', 'bags_idle', 'police_idle', 'girl_idle'):
        lit(name.split('_')[0], [put(f, (f.shape[1] + 15 & ~15, f.shape[0]), 0, 0)
                                 for f in loop(name)])
    for name in ('walk_suit', 'walk_coat', 'walk_boy', 'walk_nurse'):
        lit(name, loop(name))
    lit('welder', [framed(cut('commuters', 432, 160, 80, 96), (64, 96))])


SEATED = ('sleeper', 'student', None, 'nun', 'punk', 'granddad', 'clerk', 'shopper')


def riders():
    """They sway with the train: to the left, not at all, and to the right"""
    for i, name in enumerate(SEATED):
        if not name:
            continue
        a = framed(cut('riders', i * 64, 0, 64, 108), (64, 112))
        frames = [bent(a, k, 34) for k in (-2, 0, 2)]
        if name == 'sleeper':           # His head sinks, and he wakes up
            neck = np.flatnonzero(a[..., 3].any(1))[0] + 29
            frames += [nodding(a, neck, 2), nodding(a, neck, 4)]
        lit(name, frames)
    for name, x, w in (('kid', 0, 60), ('skater', 58, 66)):
        a = framed(cut('riders_b', x, 32, w, 96), (64, 96))
        lit(name, [bent(a, k, 30) for k in (-2, 0, 2)])
    for i, name in enumerate(('holder_a', 'holder_b', 'holder_c', 'veteran')):
        holds = name != 'veteran'
        a = framed(cut('riders', i * 128, 108, 128, 148, holes=4 * holds), (80, 144))
        if holds:                       # Arm, coat, trousers. Then the hand is at the bar, and
            a = shorter(a, ((15, 27, 7), (58, 86, 5), (112, 132, 5)))   # open where it comes out
            a[25:28, 57:66] = 0
        lit(name, [bent(a, k, hand=holds) for k in (-4, -2, 0, 2, 4)])


# === Things ===

def strap(swing):
    """It hangs from the bar, and all of them swing together"""
    a = np.zeros((48, 32, 4), np.uint8)
    edge, dark, leather, light = (24, 18, 20), (74, 50, 40), (112, 80, 58), (150, 112, 80)
    for y in range(26):
        x = 13 + round(swing * (y / 26) ** 1.3)
        a[y, x:x + 6, :3] = (edge, dark, leather, leather, light, edge)
        a[y, x:x + 6, 3] = 255
    a[24, x:x + 6] = (*edge, 255)
    # The handle: a ring that is flat at its lower side
    white, gray, shade = (226, 222, 206), (168, 166, 156), (104, 104, 104)
    ring = ('....eeeeee....',
            '...ewwwwwwe...',
            '..ewweeeewge..',
            '..ewe....ege..',
            '.ewe......ege.',
            '.ewe......ege.',
            'ewe........ege',
            'ewe........ese',
            'ewweeeeeeeegse',
            'eggggggggggsse',
            '.essssssssse..',
            '..eeeeeeeee...')
    colors = {'e': edge, 'w': white, 'g': gray, 's': shade}
    left = x - 4 + (swing > 0) - (swing < 0)
    for y, row in enumerate(ring):
        for u, c in enumerate(row):
            if c != '.':
                a[24 + y, left + u] = (*colors[c], 255)
    return a


def furniture():
    def thing(x, y, w, h, **more):
        return cut('station_things', x, y, w, h, **more)
    lit('column', [framed(thing(2, 76, 58, 180), (64, 176), 0)])
    lit('bench', [framed(thing(68, 68, 136, 60, holes=6), (144, 64))])
    lit('soda', [framed(thing(212, 40, 62, 102), (64, 112))],
        lambda a: shining(a, (225, 215, 170), (256, 256, 236)) &
        (np.arange(112)[:, None] < 60), 2)
    lit('barricade', [framed(thing(278, 62, 106, 82, holes=6), (112, 96))],
        lambda a: (np.arange(96)[:, None] < 34) & (a[..., 0] > 190) & (a[..., 2] < 150), 3)
    lit('basket', [framed(thing(382, 58, 54, 84), (64, 96))])
    lit('phone', [framed(thing(446, 58, 52, 84), (64, 96))])
    tools = [framed(thing(134, 202, 52, 42), (64, 64)), framed(thing(232, 184, 68, 58), (64, 64))]
    lit('tools', tools)
    lit('lantern', [framed(thing(196, 192, 28, 50, holes=6), (32, 64))],
        lambda a: shining(a, (240, 200, 110), (256, 256, 256)), 2)
    lit('strap', [strap(k) for k in (-7, -4, 0, 4, 7)])
    lit('soda_can', can(RED))
    lit('blue_can', can(BLUE))
    lit('bottle', bottle())
    lit('sign', [put(thing(68, 0, 152, 46), (160, 48), 4, 0)],
        lambda a: a[..., :3].min(-1) > 150, 1)
    tube = put(thing(228, 0, 122, 30), (128, 32), 3, 0)
    on = shining(tube, (220, 200, 150), (256, 256, 256))
    tube[on] = np.where(tube[on][:, :3].sum(1, keepdims=True) > 690, TUBE[0], TUBE[1])
    p = flat('tube', [tube])
    dark = [(c[0] // 4, c[1] // 4, c[2] // 3) if min(c) > 170 else c for c in p.colors[1:]]
    Palette.of('tube_off', dark)


def animals():
    """One runs, sits up, and runs with a slice of pizza"""
    def runs(name):
        return [put(f, (48, 32), -8, -9) for f in loop(name, 4)]
    sits = put(cut('rats', 48, 0, 48, 48, holes=4), (48, 32), 0, -14)
    lit('rats', [*runs('rat_runs'), sits, *runs('rat_carries')])


def arcs():
    """Blue light that is too bright to look at"""
    colors = (24, 40, 120), (48, 96, 216), (120, 184, 255), (224, 244, 255)
    p = Palette.of('arc', colors)
    rng = np.random.default_rng(5)
    v, u = np.mgrid[0:48, 0:48] - 23.5
    frames = []
    for size in (5, 8, 6, 9):
        px = np.zeros((48, 48), np.int32)
        r = np.hypot(u, v)
        for k, c in ((1.9, 1), (1.4, 2), (1, 3), (.55, 4)):
            px[r < size * k] = c
        for turn in rng.uniform(0, 2 * np.pi, 7):       # Rays, thinner at their ends
            for far in range(size, rng.integers(size + 6, 23)):
                y, x = round(23.5 + far * np.sin(turn)), round(23.5 + far * np.cos(turn))
                px[y, x] = max(px[y, x], 4 if far < size + 4 else 3 if far < size + 8 else 2)
        frames.append(px)
    save('arc', np.concatenate(frames, 1), p)


def make():
    station()
    platform()
    trains()
    riding()
    outside()
    musicians()
    waiting()
    riders()
    furniture()
    animals()
    arcs()
    write_looks('subway')


if __name__ == '__main__':
    make()
