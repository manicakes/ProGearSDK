"""
moves_foes.py - Every pose of the gang and the boss

All of them have the same moves with the same number of frames, so the game can treat a giant
like anybody else. That matters most for the grapples: whoever is held, thrown, swung or lying
on the ground goes through the same frames.
"""

from math import cos, radians, sin

from figure import mix, pose

GUARD = pose(at=(0, 46), r=(8, -9, 13), l=(21, -5, -5), twist=8, re=(-0.8, -1, 0.5))


def idle(a, sink=1.0):
    b = pose(a, at=(a['at'][0] + 0.4, a['at'][1] - sink),
             r=(a['r'][0] + 0.6, a['r'][1] - 1.6, a['r'][2]),
             l=(a['l'][0], a['l'][1] - 2.0, a['l'][2]), lean=a['lean'] + 2)
    return [a, mix(a, b, 0.6), b, mix(a, b, 0.5)]


def walk(a, stride=14.0, bounce=1.0, swing=9.0, lift=6.0, arms=True):
    """Six steps"""
    out = []
    for i in range(6):
        feet = {}
        for s, phase, z in (('r', i, 7), ('l', (i + 3) % 6, -6)):
            if phase < 4:
                x = stride - phase * stride * 2 / 3
                feet[s] = ((x, 0, z), 12 if phase == 0 else (-16 if phase == 3 else 0))
            else:
                feet[s] = ((-stride * 0.45 if phase == 4 else stride * 0.55, lift, z),
                           -24 if phase == 4 else 8)
        c = cos((i - 0.5) / 6 * 6.283)
        k = dict(at=(a['at'][0], a['at'][1] + (0.0, -0.8, 1.0)[i % 3] * bounce), lean=a['lean'] + 3,
                 twist=a['twist'] - c * 10, rf=feet['r'][0], rp=feet['r'][1], lf=feet['l'][0],
                 lp=feet['l'][1], rt=16, lt=12)
        if arms:
            k['r'] = (a['r'][0] - 3 - c * swing, a['r'][1] - 3, a['r'][2])
            k['l'] = (a['l'][0] - 3 + c * swing, a['l'][1] - 3, a['l'][2])
        out.append(pose(a, **k))
    return out


# === What happens to them ===

LIMP = pose(at=(0, 48), lean=-10, rf=(-5, 6, 8), lf=(13, 11, -7), rp=-26, lp=-14,
            look=(-18, 24, 0), r=(6, 6, 22), l=(20, 16, -14), rh='open', lh='open', twist=6)
DEAD = pose(LIMP, lean=-4, r=(2, -18, 22), l=(12, -16, -20), rf=(-7, 3, 8), lf=(9, 6, -7),
            look=(-10, 24, 0))


def turned(p, angle, **changes):
    """Turned around the waist, which is at the origin of the frame"""
    return pose(p, spin=angle, pivot=(0, 56), **changes)


HURT = [
    pose(GUARD, at=(-4, 46), lean=-22, look=(-26, 30, 10), r=(0, -4, 20), l=(18, 8, -12), rh='open',
         lh='open', twist=10),
    pose(GUARD, at=(-3, 41), lean=40, look=(22, 24, 0), r=(11, -20, 8), l=(15, -21, -4), twist=-4),
]
DAZED = [                                                   # The guard is broken: wide open
    pose(GUARD, at=(-5, 42), lean=-14, look=(-16, 34, 14), r=(-6, 4, 28), l=(14, 12, -26), rh='open',
         lh='open', twist=22, rf=(-17, 0, 9), lf=(15, 0, -9), lp=12),
    pose(GUARD, at=(-3, 38), lean=6, look=(12, 34, -10), r=(2, -22, 20), l=(12, -20, -16), rh='open',
         lh='open', twist=14, rf=(-17, 0, 9), lf=(15, 0, -9)),
]
HELD = [
    pose(GUARD, at=(-1, 44), lean=14, look=(-12, 20, 6), r=(13, -4, 14), l=(18, 4, -12), rh='open',
         lh='open', twist=-4, rf=(-13, 0, 7), lf=(9, 0, -6)),
    pose(GUARD, at=(-2, 45), lean=10, look=(-20, 26, -8), r=(17, 2, 13), l=(14, -6, -13), rh='open',
         lh='open', twist=4, rf=(-13, 0, 7), lf=(9, 2, -6), lp=8),
]
KNEED = [pose(GUARD, at=(-6, 46), lean=48, look=(10, 20, 0), r=(8, -20, 12), l=(12, -18, -10),
              rh='open', lh='open', twist=0, rf=(-14, 3, 7), rp=-30, lf=(2, 2, -6), lp=-20)]
TURN = [turned(LIMP, a) for a in range(0, 360, 45)]
HANG = pose(LIMP, r=(6, 24, 16), l=(8, 25, -14), rf=(-7, 6, 9), lf=(9, 9, -9), lean=2, twist=0, face=0,
            look=(-10, 0, 0), rp=-20, lp=-20)
DROP = [turned(pose(HANG, yaw=y), 180) for y in (0, -45, -90, 90, 45)]


def swung():
    """Held by the feet, face up, the head outwards: to the right, the viewer, and away"""
    return [pose(LIMP, at=(0, 50), lean=-8, face=20, twist=0, r=(6, 10, 24), l=(8, 12, -24),
                 rf=(1, 0, 6), lf=(1, 0, -6), rp=-50, lp=-50, look=(-24, 30, 0), yaw=180, spin=84,
                 pivot=(0, 0), shift=(-50, 34), orbit=o) for o in (0, -45, -90, 90, 45)]


FLAT = [
    pose(DEAD, at=(0, 50), lean=0, face=36, twist=0, look=(-6, 30, 10), rf=(-5, 4, 8), lf=(8, 8, -7),
         r=(-6, -20, 18), l=(6, -4, -30), rp=-30, lp=-20, spin=-90, pivot=(0, 50), shift=(0, -41),
         re=(-0.4, -1, 1), rt=50, lt=20),
    pose(DEAD, at=(0, 46), lean=26, face=36, twist=0, look=(24, 30, 0), rf=(22, 14, 8),
         lf=(28, 18, -7), r=(20, -2, 18), l=(24, 8, -16), rp=0, lp=0, spin=-90, pivot=(0, 46),
         shift=(0, -37), rt=30, lt=20),
]
RISE = [
    pose(GUARD, at=(-10, 13), lean=-14, r=(-18, -19, 16), l=(14, -8, -10), rh='open', rf=(18, 0, 9),
         lf=(24, 0, -6), rp=14, lp=10, look=(20, 26, 0)),
    pose(GUARD, at=(-2, 23), lean=42, r=(12, -24, 14), l=(20, -16, -8), rf=(-17, 5, 8), rp=-50,
         lf=(13, 0, -6), look=(4, 24, 0)),
    pose(GUARD, at=(0, 36), lean=26, r=(2, -20, 14), l=(16, -20, -8), look=(-8, 24, 0), rk=10,
         lk=10),
]

# === Razor ===

RAZOR = pose(GUARD, at=(0, 44), lean=12, r=(10, -12, 13), l=(23, -4, -6), look=(-4, 26, 6),
             rf=(-15, 0, 8), lf=(15, 0, -6))
RAZOR_MOVES = dict(
    idle=idle(RAZOR, 1.6),
    walk=walk(RAZOR, 14, 1.2),
    attack=[
        pose(RAZOR, at=(-2, 44), twist=30, r=(-12, -4, 16), l=(22, -4, -6), lean=4),
        pose(RAZOR, at=(9, 43), twist=-72, face=22, r=(44, 2, 4), l=(-2, -8, -12), lean=16,
             lf=(20, 0, -6), rf=(-14, 2, 7), rp=-28),
        pose(RAZOR, at=(8, 43), twist=24, l=(44, 0, -8), r=(-4, -8, 13), lean=14, lf=(20, 0, -6)),
        pose(RAZOR, at=(6, 44), twist=10, l=(30, -4, -6), r=(4, -9, 13), lean=11, lf=(18, 0, -6)),
        RAZOR,
    ],
    heavy=[                                                 # A kick to the head
        pose(RAZOR, at=(-3, 43), twist=30, r=(-10, -4, 16), l=(20, 4, -8), lean=6, rf=(-16, 0, 8)),
        pose(RAZOR, at=(4, 49), rf=(-10, 24, 12), rp=-30, r=(-6, 0, 18), l=(18, 4, -12), lean=-6,
             lf=(4, 0, -5), lt=30),
        pose(RAZOR, at=(6, 50), face=24, rf=(42, 62, 5), rp=70, rt=4, r=(-18, -8, 16), l=(8, -2, -16),
             lean=-34, twist=-10, lf=(4, 0, -5), lt=40),
        pose(RAZOR, at=(5, 49), face=26, rf=(24, 34, 7), rp=30, rt=8, r=(-10, -8, 15), l=(12, -4, -13),
             lean=-16, twist=-6, lf=(4, 0, -5), lt=30),
        pose(RAZOR, at=(3, 45), rf=(-6, 6, 8), rp=-10),
    ],
    special=[                                               # A flying knee
        pose(RAZOR, at=(-2, 33), lean=32, r=(-8, -16, 16), l=(14, -18, -8), look=(-12, 24, 0)),
        pose(RAZOR, at=(0, 50), lean=2, rf=(-14, 10, 7), rp=-50, lf=(16, 30, -6), lp=-20,
             r=(-6, 4, 16), l=(20, 10, -8)),
        pose(RAZOR, at=(0, 52), lean=-12, face=20, rf=(20, 30, 6), rp=-30, lf=(-12, 14, -7), lp=-50,
             r=(-14, -8, 16), l=(22, 6, -10)),
        pose(RAZOR, at=(0, 34), lean=28, r=(2, -20, 14), l=(18, -18, -8)),
        pose(RAZOR, at=(0, 40), lean=18),
    ],
    taunt=[
        pose(RAZOR, at=(0, 47), lean=-2, r=(20, -4, 14), l=(2, -22, -14), rh='open', look=(-10, 34, 10)),
        pose(RAZOR, at=(0, 46), lean=0, r=(12, 4, 14), l=(2, -22, -14), rh='open', look=(-14, 34, 10)),
    ],
)

# === Slick ===

SLICK = pose(GUARD, at=(0, 43), lean=14, r=(16, -12, 12), l=(14, -4, -12), twist=-14, face=34,
             look=(-6, 24, 0), rf=(-15, 0, 8), lf=(15, 0, -6), lh='open')
SLICK_MOVES = dict(
    idle=idle(SLICK, 1.8),
    walk=walk(SLICK, 13, 1.4, 6),
    attack=[                                                # A slash from above
        pose(SLICK, at=(-3, 45), twist=24, r=(-6, 22, 16), l=(20, 0, -8), lean=0),
        pose(SLICK, at=(7, 42), twist=-50, face=24, r=(36, 6, 6), l=(0, -8, -14), lean=18,
             lf=(20, 0, -6), rf=(-14, 1, 7), rp=-20),
        pose(SLICK, at=(9, 40), twist=-70, face=22, r=(28, -22, 2), l=(-4, -10, -14), lean=26,
             lf=(21, 0, -6), rf=(-14, 2, 7), rp=-26),
        pose(SLICK, at=(6, 42), twist=-40, r=(20, -16, 8), lean=18, lf=(18, 0, -6)),
        SLICK,
    ],
    heavy=[                                                 # A lunge with the point ahead
        pose(SLICK, at=(-8, 38), twist=44, r=(-22, -6, 16), l=(26, 2, -6), lean=10, rf=(-20, 0, 8),
             lf=(12, 0, -6), re=(-1, 0.3, 0.4)),
        pose(SLICK, at=(-9, 36), twist=50, r=(-25, -6, 16), l=(27, 3, -6), lean=12, rf=(-20, 0, 8),
             lf=(12, 0, -6), re=(-1, 0.3, 0.4)),
        pose(SLICK, at=(18, 35), twist=-84, face=16, r=(47, 0, 2), l=(-16, -6, -14), lean=26,
             lf=(30, 0, -6), rf=(-18, 3, 7), rp=-36, look=(-4, 14, 0)),
        pose(SLICK, at=(17, 36), twist=-80, face=18, r=(42, -4, 3), l=(-14, -8, -14), lean=24,
             lf=(29, 0, -6), rf=(-16, 2, 7), rp=-30, look=(0, 14, 0)),
        pose(SLICK, at=(8, 40), twist=-40, r=(26, -10, 8), lean=18, lf=(20, 0, -6)),
    ],
    special=[                                               # A slide
        pose(SLICK, at=(-2, 32), lean=30, r=(-4, -18, 16), l=(16, -14, -8)),
        pose(SLICK, at=(-6, 22), lean=-30, face=26, r=(-20, -14, 16), l=(10, 6, -14), rf=(24, 4, 6),
             rp=20, lf=(10, 2, -8), lp=0),
        pose(SLICK, at=(-10, 14), lean=-44, face=20, r=(-20, -14, 16), l=(10, 8, -14), rf=(36, 3, 5),
             rp=30, rt=6, lf=(8, 3, -8), lp=0, lk=30),
        pose(SLICK, at=(-4, 24), lean=20, r=(8, -20, 14), l=(18, -14, -8), rf=(16, 0, 8), lf=(-8, 3, -6),
             lp=-40),
        pose(SLICK, at=(0, 36), lean=22),
    ],
    taunt=[
        pose(SLICK, at=(0, 47), lean=-4, r=(14, 14, 14), l=(4, -20, -14), look=(-8, 36, 8)),
        pose(SLICK, at=(0, 46), lean=-2, r=(22, 10, 12), l=(4, -20, -14), look=(-4, 36, -4)),
    ],
)

# === Tank ===

TANK = pose(GUARD, at=(0, 46), lean=8, r=(9, -14, 18), l=(22, -12, -10), twist=6, look=(4, 26, 0),
            rf=(-13, 0, 9), lf=(13, 0, -8), rk=8, lk=8)
RUN = pose(TANK, at=(6, 40), lean=48, twist=-40, face=20, r=(22, -10, 4), l=(4, -16, -14),
           look=(-24, 16, 0))
TANK_MOVES = dict(
    idle=idle(TANK, 1.4),
    walk=walk(TANK, 11, 0.8, 7, 4),
    attack=[                                                # Both fists from above
        pose(TANK, at=(-3, 47), lean=-14, twist=0, r=(4, 30, 7), l=(6, 30, -5), re=(0.4, 0, 1),
             le=(0.6, 0, -1), look=(-10, 24, 0)),
        pose(TANK, at=(-4, 47), lean=-20, twist=0, r=(-2, 31, 7), l=(0, 31, -5), re=(0.4, 0, 1),
             le=(0.6, 0, -1), look=(-14, 24, 0)),
        pose(TANK, at=(9, 38), lean=44, twist=-6, face=20, r=(27, -16, 6), l=(28, -16, -5),
             lf=(20, 0, -8), rf=(-14, 2, 9), rp=-20, look=(10, 16, 0)),
        pose(TANK, at=(8, 37), lean=46, twist=-6, face=20, r=(24, -20, 6), l=(25, -20, -5),
             lf=(19, 0, -8), rf=(-14, 2, 9), rp=-20, look=(10, 16, 0)),
        pose(TANK, at=(4, 42), lean=24),
    ],
    heavy=[                                                 # A charge, head down
        pose(TANK, at=(-7, 41), lean=26, twist=20, r=(-6, -20, 20), l=(18, -14, -10), rf=(-20, 0, 9),
             lf=(10, 0, -8), look=(-8, 24, 0)),
        pose(RUN, rf=(-14, 3, 8), rp=-34, lf=(18, 4, -7), lp=8),
        pose(RUN, at=(6, 42), rf=(0, 10, 8), rp=-20, lf=(4, 0, -7)),
        pose(RUN, rf=(18, 4, 8), rp=8, lf=(-14, 3, -7), lp=-34),
        pose(TANK, at=(-4, 40), lean=-10, twist=10, r=(-4, 4, 22), l=(20, 8, -14), rh='open', lh='open',
             rf=(-16, 0, 9), lf=(18, 0, -8), lp=20),
    ],
    special=[                                               # The belly
        pose(TANK, at=(-5, 45), lean=20, twist=10, r=(-4, -22, 20), l=(12, -20, -14)),
        pose(TANK, at=(8, 46), lean=-22, twist=0, r=(-12, -10, 24), l=(4, -6, -24), rh='open',
             lh='open', lf=(16, 0, -8), look=(-10, 24, 0)),
        pose(TANK, at=(9, 46), lean=-26, twist=0, r=(-14, -8, 24), l=(2, -4, -24), rh='open',
             lh='open', lf=(16, 0, -8), look=(-10, 24, 0)),
        pose(TANK, at=(4, 46), lean=-6, r=(0, -14, 22), l=(14, -12, -16)),
        TANK,
    ],
    taunt=[
        pose(TANK, at=(0, 48), lean=-6, r=(10, -14, 18), l=(16, -12, -6), rh='open', lh='open',
             look=(-14, 34, 0)),
        pose(TANK, at=(0, 47), lean=-2, r=(12, -17, 18), l=(18, -15, -6), rh='open', lh='open',
             look=(-6, 34, 0)),
    ],
)

# === The Landlord ===

LORD = pose(GUARD, at=(0, 47), lean=2, twist=10, r=(6, -9, 17), l=(20, -10, -12), look=(6, 28, 0),
            rf=(-13, 0, 9), lf=(13, 0, -8), tool=(-1, 0.72, 0.35), rk=4, lk=4)
LORD_MOVES = dict(
    idle=idle(LORD, 1.2),
    walk=walk(LORD, 12, 0.8, 0, 4, arms=False),
    attack=[                                                # The sign from above, both hands
        pose(LORD, at=(-3, 48), lean=-10, twist=10, r=(-4, 25, 10), l=(4, 14, 4), tool=(-0.9, 0.55, 0.1),
             look=(0, 24, 0), le=(0.6, -0.4, -0.6)),
        pose(LORD, at=(-5, 49), lean=-18, twist=14, r=(-10, 27, 10), l=(0, 18, 4), tool=(-1, 0.1, 0.1),
             look=(-4, 24, 0), le=(0.6, -0.4, -0.6)),
        pose(LORD, at=(8, 42), lean=30, twist=-24, face=22, r=(25, -6, 6), l=(13, -13, 0),
             tool=(1, -0.74, 0.05), lf=(20, 0, -8), rf=(-9, 2, 9), rp=-20, look=(12, 18, 0)),
        pose(LORD, at=(8, 41), lean=34, twist=-24, face=22, r=(23, -10, 6), l=(11, -16, 0),
             tool=(1, -0.80, 0.05), lf=(20, 0, -8), rf=(-9, 2, 9), rp=-20, look=(12, 18, 0)),
        pose(LORD, at=(3, 45), lean=14, twist=0, r=(20, -8, 12), l=(12, -12, -8), tool=(0.8, 0.5, 0.1)),
    ],
    heavy=[                                                 # A sweep at the height of the knees
        pose(LORD, at=(-4, 40), lean=10, twist=60, r=(-20, -10, 14), l=(10, -8, 10), tool=(-1, -0.15, 0.2),
             rf=(-17, 0, 9), lf=(14, 0, -8)),
        pose(LORD, at=(-5, 38), lean=14, twist=70, r=(-22, -14, 10), l=(6, -10, 12),
             tool=(-1, -0.25, 0.1), rf=(-17, 0, 9), lf=(14, 0, -8)),
        pose(LORD, at=(6, 36), lean=24, twist=-20, face=26, r=(24, -18, 14), l=(4, -14, -10),
             tool=(1, -0.42, 0.75), lf=(19, 0, -8), rf=(-15, 0, 9)),
        pose(LORD, at=(8, 37), lean=22, twist=-70, face=22, r=(25, -14, -6), l=(-6, -10, -14),
             tool=(1, -0.2, -0.7), lf=(19, 0, -8), rf=(-9, 2, 9), rp=-16),
        pose(LORD, at=(3, 43), lean=10, twist=-20, r=(16, -8, 12), tool=(0.4, 1, 0)),
    ],
    special=[                                               # A foot that shakes the street
        pose(LORD, at=(-1, 47), lean=-6, rf=(2, 16, 9), rp=10, r=(0, -4, 20), l=(18, 0, -14)),
        pose(LORD, at=(-2, 49), lean=-12, rf=(16, 34, 9), rp=16, r=(-4, 2, 21), l=(18, 8, -16), lf=(4, 0, -7)),
        pose(LORD, at=(6, 42), lean=16, rf=(20, 0, 9), rp=0, r=(4, -8, 20), l=(18, -8, -14),
             lf=(-6, 0, -7), lp=-10),
        pose(LORD, at=(6, 41), lean=18, rf=(20, 0, 9), rp=0, r=(5, -10, 20), l=(18, -10, -14),
             lf=(-6, 0, -7), lp=-10),
        pose(LORD, at=(2, 45), lean=8, rf=(8, 2, 9)),
    ],
    taunt=[                                                 # Laughing
        pose(LORD, at=(0, 49), lean=-14, look=(-22, 34, 0), r=(4, -7, 18), l=(14, -16, -2), lh='open'),
        pose(LORD, at=(0, 47), lean=-6, look=(-10, 34, 0), r=(5, -10, 18), l=(15, -18, -2), lh='open'),
    ],
)

FOES = {'razor': RAZOR_MOVES, 'slick': SLICK_MOVES, 'tank': TANK_MOVES, 'lord': LORD_MOVES}


def moves(who):
    m = FOES[who]
    return [
        ('idle', 9, True, m['idle']),
        ('walk', 6, True, m['walk']),
        ('attack', 6, False, m['attack']),
        ('heavy', 6, False, m['heavy']),
        ('special', 6, False, m['special']),
        ('hurt', 6, False, HURT),
        ('dazed', 14, True, DAZED),
        ('held', 8, True, HELD),
        ('kneed', 8, False, KNEED),
        ('turn', 4, True, TURN),
        ('drop', 4, True, DROP),
        ('swung', 4, True, swung()),
        ('flat', 6, False, FLAT),
        ('rise', 7, False, RISE),
        ('taunt', 10, True, m['taunt']),
    ]
