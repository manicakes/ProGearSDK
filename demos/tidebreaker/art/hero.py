"""hero.py - The runner: an armored figure with an arm cannon"""

import math

import numpy as np

from pixels import Palette, save, sheet
from render import Model, Ramp, chain, move, render, to_pixels, turn

PALETTE = Palette('hero',
                  line='101028',
                  suit='182040 283868 4060a0',
                  plate='505878 8890b0 c0d0e0 f8f8f8',
                  trim='881830 d83840 f88868',
                  light='0898c8 58f0f8 f0fff8')

SUIT, PLATE, TRIM, LIGHT, STEEL = range(5)
P = PALETTE
RAMPS = [Ramp(P.line + P.suit, gain=1.15, shine=0.25, gloss=12, rim=0.7),
         Ramp(P.plate, gain=0.98, shine=0.3, gloss=26),
         Ramp(P.trim, gain=0.95, shine=0.2),
         Ramp(P.light, glow=0.45),
         Ramp(P.line + P.suit[1:2] + P.plate[:3], gain=1.1, shine=0.6, gloss=16)]

SIZE, ORIGIN = (96, 80), (40, 8)
UPPER_LEG, LOWER_LEG, UPPER_ARM, LOWER_ARM = 12.5, 13.5, 9.0, 9.0


def direction(degrees):
    """0 points down, 90 forward"""
    a = math.radians(degrees)
    return np.array([math.sin(a), -math.cos(a), 0.0])


def leg(m, hip, angle, knee, foot, g):
    k = hip + UPPER_LEG * direction(angle)
    a = k + LOWER_LEG * direction(angle - knee)
    m.limb(SUIT, hip, k, 4.0, 3.2, group=g)
    m.limb(SUIT, k, a, 3.0, 2.6, group=g, blend=1)
    shin = direction(angle - knee)
    front = np.array([-shin[1], shin[0], 0])
    m.limb(PLATE, k + shin * 1.0 + front * 0.6, a - shin * 0.5, 3.6, 4.2, group=g + 1)
    m.sphere(TRIM, 2.7, move(*(k + front * 1.8)), group=g + 2)
    tip = direction(angle - knee + 90 + foot)
    m.limb(PLATE, a + shin * 1.6 - tip * 1.0, a + shin * 2.2 + tip * 5.5, 3.0, 2.0, group=g + 3)
    return a


def arm(m, shoulder, angle, elbow, g, cannon=False, spread=0):
    e = shoulder + UPPER_ARM * direction(angle) + np.array([0, 0, spread])
    f = direction(angle + elbow)
    w = e + LOWER_ARM * f
    m.sphere(PLATE, (4.4, 4.2, 3.6), move(*(shoulder + np.array([0, 1.0, np.sign(shoulder[2])]))),
             group=g)
    m.limb(SUIT, shoulder, e, 2.8, 2.5, group=g + 1)
    if cannon:
        m.limb(STEEL, e, e + f * 7, 3.4, 4.2, group=g + 2)
        m.limb(PLATE, e + f * 5, e + f * 9, 4.6, 4.4, group=g + 3)
        m.limb(STEEL, e + f * 9, e + f * 13, 3.4, 3.2, group=g + 4)
        m.sphere(LIGHT, 2.4, move(*(e + f * 14.4)), group=g + 5)
    else:
        m.limb(PLATE, e, w, 2.9, 3.5, group=g + 2)
        m.sphere(SUIT, 2.9, move(*(w + f * 2)), group=g + 3)


def hero(near=(0, 0), far=(0, 0), near_arm=(0, 20), far_arm=(0, 20), lean=0, pelvis=(0, 28),
         head=0, foot=(0, 0), cannon=True, twist=0):
    """Angles in degrees: (hip, knee) of the legs, (shoulder, elbow) of the arms. The near
    side is the right one of the figure, which looks to the right."""
    m = Model()
    p = np.array([pelvis[0], pelvis[1], 0.0])
    up = -direction(-lean)
    side = np.array([math.sin(math.radians(twist)), 0, math.cos(math.radians(twist))])
    chest = p + up * 13
    leg(m, p + np.array([0, 0, -3.6]), *far, foot[1], 100)
    arm(m, chest + up * 2.5 - side * 7.4, *far_arm, 200)
    leg(m, p + np.array([0, 0, 3.6]), *near, foot[0], 300)
    body = chain(move(*p), turn('z', -lean), turn('y', twist))
    m.sphere(SUIT, (4.8, 4.4, 5.2), chain(body, move(0, 1, 0)), group=1)
    m.limb(SUIT, p, chest, 4.2, 5.0, group=1, blend=3)
    m.torus(TRIM, 4.6, 1.3, chain(body, move(0, 4, 0), turn('z', 90)), group=2)
    m.sphere(PLATE, (6.2, 6.6, 7.2), chain(body, move(0.6, 12.5, 0)), group=3)
    m.box(SUIT, (14, 1.2, 1.4), chain(body, move(2, 10.5, 0), turn('z', -8)), group=4)
    m.sphere(LIGHT, (1.6, 1.9, 1.9), chain(body, move(6.2, 13.4, 0)), group=5)
    # The pack on the back
    m.box(STEEL, (5, 9, 8), chain(body, move(-6.4, 13, 0)), round_=1.5, group=6)
    # Scarf around the neck. Its end is not in the picture: the game lets it blow
    m.torus(TRIM, 3.9, 1.9, chain(body, move(0, 18.6, 0), turn('z', 82)), group=7)
    h = chain(body, move(0.8, 25, 0), turn('z', lean * 0.6 + head))
    m.sphere(PLATE, (7.0, 7.2, 6.6), h, group=8)
    m.box(SUIT, (7, 6.4, 11.6), chain(h, move(4.0, -0.4, 0)), round_=2.2, group=9)
    m.box(LIGHT, (6, 3.0, 10.4), chain(h, move(5.0, 0.3, 0)), round_=1.4, group=10)
    m.sphere(TRIM, (2.0, 2.6, 1.6), chain(h, move(-1.2, 0, 6.2)), group=11)
    m.limb(TRIM, (-1, 6.5, 0), (-7.5, 9.5, 0), 1.8, 0.8, at=h, group=12)
    arm(m, chest + up * 2.5 + side * 7.4, *near_arm, 400, cannon=cannon)
    return m


def draw(model, yaw=36):
    return to_pixels(render(model, SIZE, ORIGIN, yaw=yaw, pitch=8), RAMPS, outline=P.line[0],
                     crease=3.0)


# === Movements ===

def cycle(phase, keys):
    """Smooth periodic curve through (phase, value) keys"""
    t = np.array([k[0] for k in keys])
    v = np.array([k[1] for k in keys], float)
    t3 = np.concatenate([t - 1, t, t + 1])
    v3 = np.concatenate([v, v, v])
    i = np.searchsorted(t3, phase, side='right') - 1
    t0, t1 = t3[i], t3[i + 1]
    d0 = (v3[i + 1] - v3[i - 1]) / (t3[i + 1] - t3[i - 1])
    d1 = (v3[i + 2] - v3[i]) / (t3[i + 2] - t3[i])
    s, h = (phase - t0) / (t1 - t0), t1 - t0
    return ((1 + 2 * s) * (1 - s) ** 2 * v3[i] + s * (1 - s) ** 2 * h * d0 +
            s * s * (3 - 2 * s) * v3[i + 1] + s * s * (s - 1) * h * d1)


HIP = [(0, 38), (0.12, 24), (0.25, 2), (0.4, -26), (0.5, -36), (0.65, -8), (0.8, 42), (0.92, 52)]
KNEE = [(0, 18), (0.12, 36), (0.25, 28), (0.4, 14), (0.5, 38), (0.65, 98), (0.8, 98), (0.92, 48)]
FOOT = [(0, 8), (0.12, 0), (0.4, -25), (0.5, -45), (0.7, -30), (0.9, 5)]


def run_frame(i, count, shoot):
    t = i / count
    a, b = t % 1, (t + 0.5) % 1
    bob = 1.8 * math.cos(4 * math.pi * (t - 0.42))
    swing = math.cos(2 * math.pi * t)
    return hero(near=(cycle(a, HIP), cycle(a, KNEE)), far=(cycle(b, HIP), cycle(b, KNEE)),
                foot=(cycle(a, FOOT), cycle(b, FOOT)),
                near_arm=(72, 18) if shoot else (-10 - 38 * swing, 75),
                far_arm=(-5 + 42 * swing, 85), lean=16, pelvis=(0, 26.5 + bob),
                twist=0 if shoot else 8 * swing)


def idle_frame(i, count, shoot):
    b = math.sin(2 * math.pi * i / count)
    return hero(near=(14, 26), far=(-14, 14), foot=(12, 0),
                near_arm=(76, 14) if shoot else (12 - 2 * b, 48), far_arm=(-18 + 2 * b, 62),
                lean=5 + b, pelvis=(0, 26.4 + 0.7 * b), twist=-6)


FRAMES = {
    'idle': [idle_frame(i, 6, False) for i in range(6)],
    'idle_shoot': [idle_frame(i, 2, True) for i in range(1)],
    'run': [run_frame(i, 12, False) for i in range(12)],
    'run_shoot': [run_frame(i, 12, True) for i in range(12)],
    'jump': [hero(near=(48, 88), far=(-6, 48), foot=(-20, -30), near_arm=(30, 60),
                  far_arm=(-50, 40), lean=8, pelvis=(0, 30)),
             hero(near=(30, 60), far=(-20, 40), foot=(-25, -30), near_arm=(50, 40),
                  far_arm=(-70, 30), lean=4, pelvis=(0, 30)),
             hero(near=(18, 34), far=(-26, 26), foot=(-20, -10), near_arm=(75, 25),
                  far_arm=(-100, 20), lean=-2, pelvis=(0, 30))],
    'jump_shoot': [hero(near=(48, 88), far=(-6, 48), foot=(-20, -30), near_arm=(74, 16),
                        far_arm=(-50, 40), lean=8, pelvis=(0, 30)),
                   hero(near=(18, 34), far=(-26, 26), foot=(-20, -10), near_arm=(74, 16),
                        far_arm=(-90, 20), lean=0, pelvis=(0, 30))],
    'dash': [hero(near=(66, 74), far=(-52, 22), foot=(5, -30), near_arm=(-50, 30),
                  far_arm=(-70, 20), lean=42, pelvis=(-2, 22), head=-14),
             hero(near=(60, 66), far=(-56, 16), foot=(5, -30), near_arm=(-56, 26),
                  far_arm=(-76, 16), lean=46, pelvis=(-2, 21.4), head=-16)],
    'hurt': [hero(near=(30, 40), far=(10, 20), foot=(10, 0), near_arm=(-40, 50),
                  far_arm=(40, 50), lean=-24, pelvis=(0, 26), head=-18)],
    'win': [hero(near=(8, 8), far=(-10, 6), foot=(0, 0), near_arm=(150 + 6 * i, 14),
                 far_arm=(-24, 70), lean=-2, pelvis=(0, 28), head=6, twist=-10)
            for i in range(2)],
}


def scarf():
    """16x16 pieces of a ribbon for the sprite batch: four widths, each in five slopes from
    level to upright. The game mirrors them for the other slopes. Only the long sides have
    an outline, so that the pieces join."""
    pieces = []
    y, x = np.mgrid[0:16, 0:16] - 7.5
    for r, end in ((2.0, 4.6), (2.5, 4.6), (3.0, 4.6), (2.4, 3.4)):
        for slope in range(5):
            a = math.radians(slope * 22.5)
            along = x * math.cos(a) + y * math.sin(a)
            across = y * math.cos(a) - x * math.sin(a)
            shade = np.where(across < -r * 0.3, P.trim[2],
                             np.where(across < r * 0.45, P.trim[1], P.trim[0]))
            piece = np.where((abs(across) < r) & (abs(along) < end), shade, 0)
            edge = (abs(across) >= r) & (abs(across) < r + 1) & (abs(along) < end - 1.2)
            pieces.append(np.where(edge, P.line[0], piece))
    return pieces


def make():
    frames, index = [], {}
    for name, models in FRAMES.items():
        index[name] = (len(frames), len(frames) + len(models) - 1)
        frames += [draw(m) for m in models]
    save('hero', sheet(frames, 8), PALETTE)
    save('scarf', sheet(scarf(), 5), PALETTE)
    return index


if __name__ == '__main__':
    print(make())
