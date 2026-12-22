"""
people.py - Who wears what
"""

import numpy as np

from figure import Body
from pixels import Palette
from render import Model, Tones, chain, frame, move, turn


class Look:
    """The materials of somebody, by name, with their tones"""

    def __init__(self, palette, **tones):
        self.palette = palette
        self.names = list(tones)
        self.tones = list(tones.values())
        self.write = 1                  # -1 for text on a figure that is shown mirrored

    def __getattr__(self, name):
        try:
            return self.__dict__['names'].index(name)
        except ValueError:
            raise AttributeError(name) from None


# === Parts that people share ===

def torso(m, j, chest, belly, hips, w=1.0, d=1.0, fat=0.0, pecs=None, hip_w=1.0):
    C, H = j.chest, j.hips
    mid = (C[:3, 3] * 0.42 + H[:3, 3] * 0.58)
    M = C.copy()
    M[:3, 3] = mid + C[:3, 0] * (0.6 + fat * 0.55)
    m.sphere(hips, (8.4 * d, 8.0, 9.6 * hip_w), H @ move(-0.4, -0.5, 0), group=1)
    m.sphere(belly, ((7.6 + fat) * d, 9.5 + fat * 0.35, (9.6 + fat * 0.7) * w), M, group=1,
             blend=3.5)
    m.sphere(chest, (9.2 * d, 11.5, 13.2 * w), C @ move(0, 1.0, 0), group=1, blend=3.0)
    for s in (1, -1):
        m.sphere(chest, (5.0 * d, 9.0, 5.0 * w), C @ move(-2.5, -1.5, s * 9.0 * w), group=1,
                 blend=2.5)
        if pecs is not None:
            m.sphere(pecs, (4.6 * d, 5.0, 6.4 * w), C @ move(6.2 * d, 3.6, s * 5.9 * w)
                     @ turn('x', s * 12), group=1, blend=1.0)


def neck(m, j, skin, r=5.0, traps=1.0, w=1.0):
    C = j.chest
    m.limb(skin, C[:3, 3] + C[:3, 1] * 8, j.head[:3, 3] + j.head[:3, 1] * 4, r + 0.8, r, group=2)
    for s in (1, -1):
        m.limb(skin, (0.0, 13.0, 0), (0, 8.8, s * 12.5 * w), 3.4 * traps, 3.2 * traps, at=C, group=2,
               blend=2.5)


def arm(m, j, s, skin, r=1.0, sleeve=None, cuff=None, length=1.0, glove=None, tape=None,
        delt=1.0):
    """An upper arm, a forearm and a hand. `sleeve` covers `length` of the arm (1 to the elbow,
    2 to the wrist)."""
    shoulder, elbow, wrist = j.arm[s]
    sign = 1 if s == 'r' else -1
    upper = sleeve if sleeve is not None and length >= 0.6 else skin
    fore = sleeve if sleeve is not None and length >= 1.6 else skin
    out = j.chest[:3, 2] * sign
    g = 3 if s == 'r' else 4
    m.sphere(sleeve if sleeve is not None else skin, 7.0 * r * delt, move(*(shoulder - out * 0.8)),
             group=g)
    m.limb(upper, shoulder, elbow, 5.6 * r, 4.4 * r, group=g, blend=2.0)
    U = frame(shoulder, elbow - shoulder, wrist - elbow + (0.01, 0.02, 0))
    n = np.linalg.norm(elbow - shoulder)
    m.sphere(upper, (6.5, 4.5 * r, 4.7 * r), U @ move(n * 0.55, 1.5 * r, 0), group=g, blend=1.5)
    m.sphere(upper, (7.0, 4.2 * r, 4.6 * r), U @ move(n * 0.5, -1.7 * r, 0), group=g, blend=1.5)
    m.limb(fore, elbow, wrist, 4.5 * r, 3.1 * r, group=g, blend=1.2)
    F = frame(elbow, wrist - elbow, (0, 0, 1.0))
    n = np.linalg.norm(wrist - elbow)
    m.sphere(fore, (7.2, 4.9 * r, 5.0 * r), F @ move(n * 0.32, 0, 0), group=g, blend=1.5)
    if tape is not None:
        m.limb(tape, wrist + (elbow - wrist) * 0.34, wrist, 4.0 * r, 3.5 * r, group=g)
    if cuff is not None:
        m.limb(cuff, wrist + (elbow - wrist) * 0.2, wrist + (elbow - wrist) * 0.05, 4.4 * r,
               4.2 * r, group=g)
    hand(m, j, s, glove if glove is not None else skin, r)


def hand(m, j, s, skin, r=1.0):
    shoulder, elbow, wrist = j.arm[s]
    sign = 1 if s == 'r' else -1
    kind = j.pose[s + 'h']
    F = frame(wrist, wrist - elbow, (0, 1.0, 0.2))
    g = 5 if s == 'r' else 6
    if kind == 'fist':
        m.box(skin, (8.2 * r, 8.4 * r, 7.6 * r), F @ move(3.6 * r, 0, 0), round_=3.0 * r, group=g)
        m.limb(skin, (2.0 * r, 3.6 * r, sign * 2.0 * r), (6.0 * r, 2.8 * r, sign * 3.8 * r),
               1.7 * r, at=F, group=g + 10)
    elif kind == 'grab':
        m.box(skin, (6.5 * r, 8.4 * r, 4.4 * r), F @ move(3.0 * r, 0, 0), round_=2.0 * r, group=g)
        for i in range(3):
            y = (i - 1) * 3.0 * r
            m.limb(skin, (5.6 * r, y, 0), (8.6 * r, y, -sign * 2.0 * r), 1.7 * r, 1.6 * r, at=F,
                   group=g, blend=0.4)
            m.limb(skin, (8.6 * r, y, -sign * 2.0 * r), (8.0 * r, y * 0.9, -sign * 5.4 * r),
                   1.6 * r, 1.4 * r, at=F, group=g + 10)
        m.limb(skin, (2.4 * r, 4.0 * r, 0), (5.6 * r, 6.2 * r, -sign * 3.0 * r), 1.8 * r, at=F,
               group=g + 10)
    else:                                                   # An open hand
        m.box(skin, (7.0 * r, 8.0 * r, 3.8 * r), F @ move(3.2 * r, 0, 0), round_=1.8 * r, group=g)
        for i in range(4):
            y = (i - 1.5) * 2.3 * r
            m.limb(skin, (6.0 * r, y * 0.9, 0), (12.0 * r, y * 1.5, sign * 0.6), 1.45 * r, 1.2 * r,
                   at=F, group=g + 10 + i)
        m.limb(skin, (1.5 * r, 3.5 * r, 0), (6.0 * r, 8.0 * r, sign * 0.5), 1.6 * r, 1.3 * r, at=F,
               group=g + 20)


def leg(m, j, s, cloth, shoe, sole=None, r=1.0, loose=0.0, boot=1.0, cuff=None, long_=1.0):
    hip, knee, ankle, F = j.leg[s]
    g = 7 if s == 'r' else 8
    m.limb(cloth, hip, knee, 8.2 * r + loose * 0.6, 5.5 * r + loose, group=g)
    T = frame(hip, knee - hip, F[:3, 0])
    n = np.linalg.norm(knee - hip)
    m.sphere(cloth, (10.0, 6.8 * r + loose * 0.5, 7.0 * r + loose * 0.5), T @ move(n * 0.42, 1.2, 0),
             group=g, blend=2.0)
    low = ankle + (knee - ankle) * (0.42 * boot)
    end = low if boot > 0 else ankle + F[:3, 1] * 0.5
    m.limb(cloth, knee, end, 5.3 * r + loose, 4.6 * r + loose * 1.2, group=g, blend=1.5)
    K = frame(knee, ankle - knee, -F[:3, 0])
    m.sphere(cloth, (7.5, 5.6 * r + loose, 5.4 * r + loose), K @ move(7.5, 1.3, 0), group=g,
             blend=1.5)
    if cuff is not None:
        m.limb(cuff, low + (knee - ankle) * 0.02, low - (knee - ankle) * 0.07, 5.8 * r + loose,
               5.6 * r + loose, group=g + 10)
    foot(m, j, s, shoe, sole if sole is not None else shoe, r, boot)


def foot(m, j, s, shoe, sole, r=1.0, boot=1.0):
    hip, knee, ankle, F = j.leg[s]
    g = 9 if s == 'r' else 19
    b = j.body.ankle
    if boot > 0:
        m.limb(shoe, ankle + (knee - ankle) * (0.42 * boot), ankle, 5.2 * r, 4.7 * r, group=g)
    m.limb(shoe, (-1.5, 0.2, 0), (4.0, -0.6, 0), 4.6 * r, 4.4 * r, at=F, group=g, blend=1.5)
    m.sphere(shoe, (6.4 * r, 3.7 * r, 4.8 * r), F @ move(8.2 * r, -b + 3.6, 0), group=g, blend=2.0)
    m.box(sole, (20.0 * r, 2.4, 9.2 * r), F @ move(4.2 * r, -b + 1.0, 0), round_=1.1, group=g + 10)


def head(m, j, look, skin='skin', hair='hair', size=1.0, jaw=1.0, brow=None, shades=None,
         wide=1.0):
    """The bare head. Hair and hats come from the costume."""
    H = j.head @ np.diag([size, size, size, 1.0])
    sk = getattr(look, skin)
    m.sphere(sk, (8.0, 8.4, 7.0 * wide), H @ move(-0.4, 9.4, 0), group=30)
    m.box(sk, (11.0, 8.0 * jaw, 10.4 * wide), H @ move(1.6, 4.4, 0) @ turn('z', -8), round_=3.4,
          group=30, blend=2.5)
    m.sphere(sk, (2.8, 2.6, 3.2 * jaw), H @ move(6.0, 1.7, 0), group=30, blend=1.6)     # Chin
    m.limb(sk, (7.0, 10.0, 0), (9.6, 6.7, 0), 1.3, 1.9, at=H, group=30, blend=0.8)      # Nose
    for s in (1, -1):
        m.sphere(sk, (2.2, 2.9, 1.3), H @ move(-0.8, 7.8, s * 7.2 * wide), group=31 + s)
        if shades is None:
            m.box(look.white, (1.6, 1.9, 3.4), H @ move(6.5, 9.1, s * 3.3), round_=0.5, group=33)
            m.sphere(look.dark, (1.0, 1.25, 1.0), H @ move(7.4, 9.1, s * 3.0), group=34)
        m.limb(sk if brow is None else brow, (7.0, 11.1, s * 1.2), (5.8, 11.8, s * 5.6), 1.25, 1.1,
               at=H, group=35 + s)
    if shades is not None:
        for s in (1, -1):
            m.box(shades, (2.0, 4.0, 5.8), H @ move(7.4, 9.2, s * 3.5) @ turn('y', s * 14),
                  round_=0.8, group=33)
            m.limb(shades, (6.0, 10.2, s * 6.0), (-0.5, 9.6, s * 7.3 * wide), 0.8, at=H, group=33)
    return H


# === Lou, the super of 418 Ninth Avenue ===

LOU = Body(size=1.05, shoulders=15.0)

lou_palette = Palette(
    'lou', line='140c1c', skin='5c2c28 9c5438 d4865c f4bc8c', shirt='6c6878 b4b0b4 f0ece0',
    jeans='1c2448 304878 5078a8', leather='381c1c 74401c b07830', metal='@shirt.1', red='b02828')

lou_look = Look(
    lou_palette,
    skin=Tones(lou_palette.skin, gain=1.12, bias=0.02),
    shirt=Tones(lou_palette.shirt, gain=1.1, bias=0.06),
    jeans=Tones(lou_palette.jeans, gain=1.1, bias=0.0),
    leather=Tones(lou_palette.leather, gain=1.0),
    hair=Tones([lou_palette.line[0], lou_palette.leather[0], lou_palette.leather[1]], gain=0.8),
    white=Tones([lou_palette.shirt[2]], weight=2.2),
    dark=Tones([lou_palette.line[0]], weight=2.6),
    stache=Tones([lou_palette.line[0], lou_palette.leather[0]], gain=1.0, weight=1.7),
    tape=Tones(lou_palette.shirt, gain=1.0, bias=0.1),
    steel=Tones([lou_palette.jeans[0], *lou_palette.shirt], gain=1.0),
    red=Tones([lou_palette.leather[0], lou_palette.red[0]], gain=1.0, bias=0.2),
)


def lou(j):
    m, k = Model(), lou_look
    m.base = j.whole.copy()
    torso(m, j, k.shirt, k.shirt, k.jeans, pecs=k.shirt)
    C, H = j.chest, j.hips
    # A tank top: the upper chest is bare, with straps over it
    m.sphere(k.skin, (8.6, 6.4, 11.0), C @ move(1.1, 8.0, 0), group=1)
    for s in (1, -1):
        m.limb(k.shirt, (8.0, 5.0, s * 6.4), (2.0, 13.0, s * 7.2), 2.2, 2.0, at=C, group=20 + s)
    neck(m, j, k.skin, r=5.4, traps=1.15)
    # Belt with a buckle, keys and a wrench in the back pocket
    m.cylinder(k.leather, 9.4, 3.6, H @ move(-0.3, 6.0, 0) @ turn('z', 90), round_=1.0, group=22)
    m.box(k.steel, (2.0, 3.6, 4.6), H @ move(8.9, 6.0, 0), round_=0.6, group=23)
    m.torus(k.steel, 2.6, 0.8, H @ move(3.5, 1.6, 10.2) @ turn('y', 80), group=24)
    m.limb(k.red, (-7.2, 5.0, 6.0), (-8.6, 13.5, 7.2), 1.6, 1.4, at=H, group=25)
    m.box(k.steel, (3.0, 4.0, 6.0), H @ move(-8.9, 14.5, 7.6), round_=1.0, group=26)
    for s in 'rl':
        leg(m, j, s, k.jeans, k.leather, r=1.02, boot=0.8)
        arm(m, j, s, k.skin, r=1.14, tape=k.tape, delt=1.08)
    h = head(m, j, k, jaw=1.08, brow=k.stache)
    m.sphere(k.hair, (8.3, 7.0, 7.5), h @ move(-1.7, 12.0, 0), group=36)
    m.sphere(k.hair, (4.4, 5.4, 7.4), h @ move(-4.4, 8.6, 0), group=36, blend=1.0)
    for s in (1, -1):
        m.limb(k.hair, (1.8, 9.6, s * 6.9), (2.2, 6.4, s * 6.4), 1.3, 0.9, at=h, group=37 + s)
        m.limb(k.stache, (8.9, 5.0, s * 0.6), (7.3, 3.2, s * 4.6), 1.6, 1.0, at=h, group=39)
    return m


# === Razor: mohawk, denim vest, torn jeans ===

RAZOR = Body(size=1.02, shoulders=12.6, hips=5.4, spine=19.5, girth=0.86)

razor_palette = Palette(
    'razor', line='140c1c', skin='5c3440 a4604c dc9870 f8c8a0', hair='781858 d02c80 ff78b0',
    denim='28344c 50688c 8ca4bc', black='242030 44404c 706c7c', white='e8e4e0')


def razor_look(p):
    return Look(
        p,
        skin=Tones(p.skin, gain=1.12, bias=0.02),
        hair=Tones(p.hair, gain=1.1, bias=0.05),
        denim=Tones(p.denim, gain=1.1),
        black=Tones([p.line[0], *p.black], gain=0.9),
        white=Tones([p.white[0]], weight=2.2),
        dark=Tones([p.line[0]], weight=2.6),
        steel=Tones([p.black[1], p.denim[2], p.white[0]], gain=1.2),
        boots=Tones([p.line[0], *p.black], gain=0.85, shine=0.5),
    )


def razor(j, k):
    m = Model()
    m.base = j.whole.copy()
    torso(m, j, k.denim, k.skin, k.black, w=0.86, d=0.86, hip_w=0.86)
    C, H = j.chest, j.hips
    m.sphere(k.skin, (8.6, 10.5, 6.0), C @ move(1.2, 0.5, 0), group=1)      # The open vest
    m.sphere(k.skin, (6.6, 5.0, 9.0), C @ move(1.0, 8.6, 0), group=1, blend=1.0)
    for s in (1, -1):
        m.limb(k.denim, (6.2, 6.0, s * 6.6), (-1.0, 12.6, s * 5.6), 2.4, 2.4, at=C, group=20 + s)
        m.limb(k.denim, (6.9, 5.0, s * 6.4), (6.5, -9.0, s * 5.4), 1.8, 1.8, at=C, group=22 + s)
    neck(m, j, k.skin, r=4.2, traps=0.8, w=0.85)
    m.cylinder(k.black, 8.0, 3.2, H @ move(-0.3, 5.6, 0) @ turn('z', 90), round_=1.0, group=24)
    m.box(k.steel, (2.0, 3.4, 4.0), H @ move(7.6, 5.6, 0), round_=0.6, group=25)
    m.torus(k.steel, 3.4, 0.8, H @ move(2.0, 0.5, 8.4) @ turn('y', 80), group=26)
    for s in 'rl':
        leg(m, j, s, k.black, k.boots, r=0.84, boot=1.0)
        hip, knee, ankle, F = j.leg[s]                                      # A torn knee
        m.sphere(k.skin, (2.6, 3.4, 3.4), move(*knee) @ move(3.6, 0.5, 1.6), group=60)
        arm(m, j, s, k.skin, r=0.88, cuff=k.black, delt=0.95)
        shoulder, elbow, wrist = j.arm[s]
        m.sphere(k.denim, (5.6, 5.0, 5.0), move(*(shoulder + C[:3, 1] * 2.0)), group=61)
    h = head(m, j, k, size=0.98, jaw=0.96)
    for i in range(7):                                                      # The mohawk
        a = -62 + i * 25
        m.limb(k.hair, (0, 7.0, 0), (0, 17.5 - abs(i - 2) * 0.5, 0), 2.2, 1.0,
               at=h @ move(-0.8, 9.0, 0) @ turn('z', -40 + i * 26), group=62, blend=0.6)
    return m


# === Slick: track suit, headband, switchblade ===

SLICK = Body(size=1.02, shoulders=12.4, hips=5.4, spine=19.5)

slick_palette = Palette(
    'slick', line='140c1c', skin='38201c 6c4030 a46c48 d09868', suit='581824 a02430 e04c40',
    white='807c94 c8c4d0 fcf8f0', hair='241c28 483c44', gold='a87018 f8c848')


def slick_look(p):
    return Look(
        p,
        skin=Tones(p.skin, gain=1.15, bias=0.04),
        suit=Tones(p.suit, gain=1.1, bias=0.02),
        stripe=Tones(p.white, gain=1.1, bias=0.1, weight=1.5),
        shoes=Tones(p.white, gain=1.1, bias=0.05),
        hair=Tones([p.line[0], *p.hair], gain=0.9),
        white=Tones([p.white[2]], weight=2.2),
        dark=Tones([p.line[0]], weight=2.6),
        gold=Tones([*p.gold], gain=1.2, weight=1.6),
        steel=Tones(p.white, gain=1.3, bias=0.2, weight=1.6),
    )


def slick(j, k):
    m = Model()
    m.base = j.whole.copy()
    torso(m, j, k.suit, k.suit, k.suit, w=0.9, d=0.92, hip_w=0.94)
    C, H = j.chest, j.hips
    m.cylinder(k.suit, 9.4, 3.4, H @ move(-0.2, 6.6, 0) @ turn('z', 90), round_=1.6, group=24)
    m.limb(k.stripe, (9.6, 5.0, 0), (8.4, -11.0, 0), 0.9, at=C, group=27)
    for s in (1, -1):                                                       # Collar
        m.limb(k.suit, (5.8, 9.6, s * 3.4), (-3.0, 12.4, s * 4.6), 2.2, 2.4, at=C, group=20)
    m.torus(k.gold, 5.2, 0.9, C @ move(3.6, 8.0, 0) @ turn('z', 68), group=28)
    neck(m, j, k.skin, r=4.2, traps=0.7, w=0.8)
    for s, sign in (('r', 1), ('l', -1)):
        leg(m, j, s, k.suit, k.shoes, r=0.84, loose=0.7, boot=0.0)
        hip, knee, ankle, F = j.leg[s]
        out = np.array([0, 0, sign * 1.0]) * 6.0
        m.limb(k.stripe, hip + out * 1.35 + (0, -4, 0), knee + out * 1.02, 1.3, 1.1, group=70)
        m.limb(k.stripe, knee + out * 1.02, ankle + out * 0.85 + (0, 3, 0), 1.1, 1.1, group=70)
        arm(m, j, s, k.suit if False else k.skin, r=0.86, sleeve=k.suit, length=2.0)
        shoulder, elbow, wrist = j.arm[s]
        side = np.array([0, 0, sign * 4.6])
        m.limb(k.stripe, shoulder + side * 1.25 + (0, 2, 0), elbow + side * 0.98, 1.2, 1.0, group=71)
        m.limb(k.stripe, elbow + side * 0.98, wrist + side * 0.7, 1.0, 1.0, group=71)
    if j.pose['rh'] == 'fist':                                              # The blade
        shoulder, elbow, wrist = j.arm['r']
        F = frame(wrist, wrist - elbow, (0, 1.0, 0.2))
        m.box(k.steel, (13.0, 3.0, 1.0), F @ move(13.5, 2.6, 0) @ turn('z', 14), round_=0.3, group=72)
        m.box(k.dark, (3.0, 3.0, 2.4), F @ move(6.6, 1.6, 0) @ turn('z', 14), round_=0.6, group=73)
    h = head(m, j, k, size=0.98, jaw=0.98, brow=k.hair)
    m.sphere(k.hair, (8.6, 6.8, 7.8), h @ move(-1.4, 13.2, 0), group=36)
    m.sphere(k.hair, (4.6, 6.0, 7.6), h @ move(-4.6, 9.2, 0), group=36, blend=1.0)
    m.cylinder(k.stripe, 8.8, 2.6, h @ move(-0.4, 12.2, 0) @ turn('z', 86), round_=0.9, group=37)
    for i in (0, 1):
        m.limb(k.stripe, (-8.6, 11.8, 1 - i * 2), (-13.5, 7.0 - i * 3, 2 - i * 4), 1.3, 1.0, at=h,
               group=38)
    return m


# === Tank: too big for his shirt ===

TANK = Body(size=1.14, shoulders=17.0, hips=7.6, spine=20.0, upper=17.0, fore=16.5, thigh=22.0,
            shin=21.0, neck=14.5)

tank_palette = Palette(
    'tank', line='140c1c', skin='582c2c 985044 cc8060 f0b48c', shirt='3c2c14 80641c c8a030',
    pants='2c2c34 4c5048 787c64', beard='401c14 883418', white='e8e0d0')


def tank_look(p):
    return Look(
        p,
        skin=Tones(p.skin, gain=1.12, bias=0.02),
        shirt=Tones(p.shirt, gain=1.1, bias=0.04),
        pants=Tones(p.pants, gain=1.1, bias=0.0),
        boots=Tones([p.line[0], p.pants[0], p.pants[1]], gain=0.95, shine=0.3),
        hair=Tones([p.line[0], *p.beard], gain=1.0),
        cap=Tones([p.beard[0], p.beard[1]], gain=1.0, bias=0.1),
        white=Tones([p.white[0]], weight=2.2),
        dark=Tones([p.line[0]], weight=2.6),
        steel=Tones([p.pants[1], p.pants[2], p.white[0]], gain=1.2),
    )


def tank(j, k):
    m = Model()
    m.base = j.whole.copy()
    torso(m, j, k.shirt, k.shirt, k.pants, w=1.16, d=1.3, fat=5.0, hip_w=1.25)
    C, H = j.chest, j.hips
    low = H @ move(5.0, 6.0, 0)
    m.sphere(k.skin, (8.0, 6.5, 10.5), low, group=1, blend=0.6)             # The belly shows
    neck(m, j, k.skin, r=6.6, traps=1.3, w=1.1)
    m.cylinder(k.boots, 11.6, 3.4, H @ move(0.0, 2.6, 0) @ turn('z', 84), round_=1.0, group=24)
    for s in (1, -1):                                                       # Braces
        m.limb(k.cap, (9.6, 7.0, s * 7.5), (11.4, -9.0, s * 6.0), 1.5, at=C, group=27)
        m.limb(k.cap, (9.6, 7.0, s * 7.5), (0.0, 13.0, s * 7.8), 1.5, at=C, group=27)
    for s in 'rl':
        leg(m, j, s, k.pants, k.boots, r=1.2, loose=0.6, boot=0.7)
        arm(m, j, s, k.skin, r=1.32, sleeve=k.shirt, length=0.0, cuff=k.boots, delt=1.1)
    h = head(m, j, k, size=1.02, jaw=1.15, wide=1.12, brow=k.hair)
    m.sphere(k.cap, (8.9, 7.6, 8.4), h @ move(-0.9, 12.6, 0), group=36)     # A wool hat
    m.cylinder(k.hair, 8.9, 2.8, h @ move(-0.6, 12.4, 0) @ turn('z', 88), round_=1.2, group=37)
    m.sphere(k.hair, (6.2, 6.0, 7.6), h @ move(2.8, 1.6, 0), group=38)      # A beard
    m.sphere(k.hair, (3.0, 5.0, 8.4), h @ move(-0.5, 5.5, 0), group=38, blend=1.0)
    m.sphere(k.skin, (1.6, 0.9, 2.6), h @ move(8.8, 3.6, 0), group=39)
    return m


# === The Landlord ===

LORD = Body(size=1.66, shoulders=17.0, hips=6.8, spine=21.0, upper=17.5, fore=16.5, thigh=22.0,
            shin=21.5, neck=15.0)

lord_palette = Palette(
    'lord', line='140c1c', skin='583034 98584c d08c6c f4c09c', fur='341040 682470 a848a0 dc88c8',
    suit='e8dcc8 a89c94 605868', gold='a86c18 fcd048', red='c02028')


def lord_look(p):
    return Look(
        p,
        skin=Tones(p.skin, gain=1.12, bias=0.02),
        fur=Tones(p.fur, gain=1.05, bias=0.02),
        suit=Tones(p.suit[::-1], gain=1.1, bias=0.06),
        shoes=Tones([p.line[0], p.fur[0], p.suit[2]], gain=0.9, shine=0.5),
        gold=Tones([p.gold[0], p.gold[1]], gain=1.1, bias=0.1, weight=1.5),
        white=Tones([p.suit[0]], weight=1.6),
        dark=Tones([p.line[0]], weight=1.6),
        shades=Tones([p.line[0], p.fur[0]], gain=0.6, shine=0.6, weight=1.5),
        red=Tones([p.red[0]], weight=1.0),
        steel=Tones([p.suit[2], p.suit[1], p.suit[0]], gain=1.1),
    )


def lord(j, k):
    m = Model()
    m.base = j.whole.copy()
    rng = np.random.default_rng(3)
    torso(m, j, k.suit, k.suit, k.suit, w=1.1, d=1.18, fat=3.0, hip_w=1.1)
    C, H = j.chest, j.hips
    # An open fur coat over a white suit
    for s in (1, -1):
        m.sphere(k.fur, (9.5, 14.0, 7.5), C @ move(-3.0, -1.0, s * 11.0), group=40, blend=2.0)
        m.limb(k.fur, (7.0, 10.0, s * 8.0), (7.5, -10.0, s * 10.0), 4.6, 4.2, at=C, group=41 + s)
        m.limb(k.fur, (7.5, -10.0, s * 10.0), (5.0, -30.0, s * 12.5), 4.4, 5.0, at=C, group=41 + s,
               blend=1.0)
    m.sphere(k.fur, (7.0, 16.0, 15.0), C @ move(-5.5, -2.0, 0), group=40, blend=2.0)
    m.sphere(k.fur, (6.5, 19.0, 14.5), H @ move(-6.0, -4.0, 0), group=40, blend=3.0)
    for i in range(9):                                                      # The collar
        a = (i - 4) / 4 * 2.2
        p = (-2.0 - 6.0 * np.cos(a) * 0.7 + 3.0, 11.5 - abs(i - 4) * 0.9, 11.0 * np.sin(a))
        m.sphere(k.fur, 4.6, C @ move(*p), group=45)
    neck(m, j, k.skin, r=6.0, traps=0.9)
    for i in range(9):                                                      # Gold
        a = (i - 4) / 4 * 1.25
        m.sphere(k.gold, 1.5, C @ move(9.8 - abs(i - 4) * 0.55, 8.5 - 11.5 * np.cos(a) + 2.5,
                                       8.0 * np.sin(a)), group=46)
    m.sphere(k.gold, (1.6, 3.2, 3.2), C @ move(12.0, -3.0, 0), group=47)
    for s in 'rl':
        leg(m, j, s, k.suit, k.shoes, r=1.08, loose=0.7, boot=0.0)
        arm(m, j, s, k.skin, r=1.25, sleeve=k.fur, length=2.0, delt=1.25)
        shoulder, elbow, wrist = j.arm[s]
        for t in (0.0, 0.33, 0.66, 1.0):                                    # Bushy sleeves
            m.sphere(k.fur, 6.6 - t * 0.8, move(*(elbow + (wrist - elbow) * t * 0.72)), group=48,
                     blend=0.8)
        m.sphere(k.fur, 7.4, move(*((shoulder + elbow) / 2)), group=49)
    h = head(m, j, k, size=1.0, jaw=1.2, wide=1.1, shades=k.shades)
    m.sphere(k.gold, 1.5, h @ move(-0.4, 4.6, 8.4), group=50)
    m.limb(k.dark, (8.0, 3.3, 1.5), (12.0, 2.6, 3.4), 1.2, 1.2, at=h, group=51)   # A cigar
    m.sphere(k.red, 1.3, h @ move(12.4, 2.6, 3.6), group=52)
    m.cylinder(k.fur, 8.8, 9.0, h @ move(-1.0, 17.0, 0) @ turn('z', 82), round_=2.0, group=53)
    m.cylinder(k.fur, 14.5, 2.0, h @ move(-0.4, 12.8, 0) @ turn('z', 82), round_=0.9, group=54)
    m.cylinder(k.gold, 9.1, 2.4, h @ move(-0.6, 14.6, 0) @ turn('z', 82), round_=0.4, group=55)
    if j.pose['tool'] is not None:
        stop_sign(m, j, k)
    return m


# What is painted on the sign, 5x7 dots per letter
LETTERS = {
    'S': '01110 10001 10000 01110 00001 10001 01110',
    'T': '11111 00100 00100 00100 00100 00100 00100',
    'O': '01110 10001 10001 10001 10001 10001 01110',
    'P': '11110 10001 10001 11110 10000 10000 10000',
}


def stop_sign(m, j, k, r=17.0):
    """Torn out of the ground with its pole. It turns its face to the viewer when it can."""
    shoulder, elbow, wrist = j.arm['r']
    grip = wrist + (wrist - elbow) / np.linalg.norm(wrist - elbow) * 4.5
    d = np.array(j.pose['tool'], float)
    d /= np.linalg.norm(d)
    F = frame(grip, d, np.cross((0, 0, 1.0), d))             # x along the pole, z to the viewer
    m.limb(k.steel, (-12, 0, 0), (32, 0, 0), 1.6, at=F, group=80)
    P = F @ move(34, 0, 1.6) @ turn('z', -90)
    for i in range(2):                                      # Two boxes cut to an octagon
        size, mat, z = ((r * 2, 1.6, k.white, 0.0), (r * 2 - 3.6, 1.6, k.red, 0.6))[i], 0, 0
        width, thick, mat, z = size
        for a in range(4):
            m.box(mat, (width, width * 0.414, thick), P @ move(0, 0, z) @ turn('z', a * 45),
                  round_=0.0, group=81 + i)
    dot = r * 2 * 0.78 / 23
    for n, letter in enumerate('STOP'):
        for y, row in enumerate(LETTERS[letter].split()):
            for x, on in enumerate(row):
                if on == '1':
                    m.box(k.white, (dot * 1.15, dot * 1.5, 1.6),
                          P @ move((n * 6 + x - 11) * dot * k.write, (3 - y) * dot * 1.4, 1.3),
                          group=83)


def mirrored(look):
    look.write = -1
    return look


CAST = {
    'lou': (LOU, lou_look, lambda j: lou(j)),
    'razor': (RAZOR, razor_look(razor_palette), lambda j: razor(j, razor_look(razor_palette))),
    'slick': (SLICK, slick_look(slick_palette), lambda j: slick(j, slick_look(slick_palette))),
    'tank': (TANK, tank_look(tank_palette), lambda j: tank(j, tank_look(tank_palette))),
    'lord': (LORD, lord_look(lord_palette), lambda j: lord(j, lord_look(lord_palette))),
    # Sprites look to the right. This one is for looking to the left, so that one can read it
    'lord_left': (LORD, lord_look(lord_palette),
                  lambda j: lord(j, mirrored(lord_look(lord_palette)))),
}
