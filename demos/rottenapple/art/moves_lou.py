"""
moves_lou.py - Every pose of Lou, frame by frame

`MOVES` is a list of (name, ticks per frame, loops, poses). The grapples have a `grip`: the point
of the hero, in his units, where the waist of the victim is.
"""

from math import cos, radians, sin

from figure import mix, pose

IDLE = pose(at=(0, 46), r=(8, -9, 13), l=(21, -5, -5), twist=8, re=(-0.8, -1, 0.5))
UP = pose(IDLE, at=(0, 49), lean=2)


def breathe():
    a = IDLE
    b = pose(IDLE, at=(0.4, 45), r=(8.5, -10.5, 13), l=(21, -7, -5), lean=8, look=(2, 24, 0))
    return [a, mix(a, b, 0.6), b, mix(a, b, 0.5)]


def walk():
    """Eight steps. One foot on the ground moves back evenly, the other one swings forward."""
    out = []
    for i in range(8):
        feet = {}
        for s, phase, z in (('r', i, 7), ('l', (i + 4) % 8, -6)):
            if phase < 5:                                   # On the ground
                x = 15 - phase * 7.5
                feet[s] = ((x, 0, z), 12 if phase == 0 else (-16 if phase == 4 else 0))
            else:
                x = (-13, 2, 14)[phase - 5]
                feet[s] = ((x, (7, 6, 3)[phase - 5], z), (-28, -4, 14)[phase - 5])
        a = (i - 1) / 8 * 6.283
        swing = cos(a)
        out.append(pose(
            IDLE, at=(0, 47 + (0.0, -1.2, 0.2, 1.0)[i % 4]), lean=9, twist=4 - swing * 14,
            rf=feet['r'][0], rp=feet['r'][1], lf=feet['l'][0], lp=feet['l'][1],
            r=(4 - swing * 11, -14 + abs(swing) * 2, 14), l=(16 + swing * 9, -10, -8), rt=16,
            lt=12))
    return out


# === Fists and feet ===

JAB = [
    pose(IDLE, at=(3, 46), twist=-6, l=(30, -1, -4), r=(5, -8, 13), lean=9),
    pose(IDLE, at=(6, 45), twist=26, l=(45, 1, -8), r=(-2, -9, 13), lean=11, lf=(17, 0, -6)),
    pose(IDLE, at=(4, 46), twist=14, l=(32, -3, -6), r=(4, -9, 13), lean=9, lf=(15, 0, -6)),
]
CROSS = [
    pose(IDLE, at=(4, 45), twist=0, r=(0, -4, 14), l=(20, -4, -8), lean=9, lf=(17, 0, -6)),
    pose(IDLE, at=(11, 44), twist=-78, face=22, r=(45, 1, 4), l=(-4, -8, -12), lean=15,
         lf=(20, 0, -6), rf=(-14, 2, 7), rp=-28, look=(4, 16, 0)),
    pose(IDLE, at=(8, 45), twist=-48, face=28, r=(32, -4, 6), l=(4, -8, -10), lean=11,
         lf=(19, 0, -6), rf=(-13, 1, 7), rp=-14),
]
UPPER = [
    pose(IDLE, at=(5, 38), twist=22, r=(-6, -26, 14), l=(20, -4, -8), lean=20, lf=(17, 0, -6)),
    pose(IDLE, at=(10, 42), twist=-30, r=(22, -20, 8), l=(6, -8, -10), lean=12, lf=(19, 0, -6)),
    pose(IDLE, at=(13, 50), twist=-74, face=24, r=(26, 26, 5), l=(-6, -14, -11), lean=-4,
         lf=(19, 0, -6), rf=(-8, 4, 7), rp=-40, look=(-20, 20, 0)),
    pose(IDLE, at=(11, 48), twist=-60, face=26, r=(18, 27, 6), l=(-4, -14, -11), lean=-2,
         lf=(18, 0, -6), rf=(-8, 2, 7), rp=-24, look=(-14, 22, 0)),
]
KICK = [                                                    # A boot to the stomach
    pose(IDLE, at=(3, 48), rf=(4, 22, 8), rp=10, r=(-8, -8, 14), l=(14, -6, -10), lean=0, lt=10),
    pose(IDLE, at=(7, 48), face=20, rf=(45, 44, 6), rp=62, rt=4, r=(-12, -12, 14), l=(4, -6, -12),
         lean=-24, twist=-20, lf=(6, 0, -5), lt=24),
    pose(IDLE, at=(6, 48), face=24, rf=(28, 30, 7), rp=36, rt=8, r=(-8, -10, 14), l=(8, -6, -12),
         lean=-12, twist=-10, lf=(6, 0, -5), lt=20),
]
LARIAT_ARMS = dict(r=(2, 2, 34), l=(2, 2, -34), rh='fist', lh='fist', lean=0, twist=0)


def lariat():
    """Arms out, spinning like a top. Half the turn is the other half mirrored"""
    out = []
    for i in range(8):
        out.append(pose(IDLE, at=(0, 45), face=i * 45, look=(0, i * 45, 0), rt=i * 45, lt=i * 45,
                        side=0, **ring(i * 45)))
    return out


def ring(degrees, reach=34.0, high=2.0, feet=9.0, lean=0):
    """Arms stretched to both sides of somebody who turns on the spot"""
    a = radians(degrees)
    # The right side points to the viewer at 0 and turns with the body
    side = (-sin(a), cos(a))
    front = (cos(a), sin(a))
    x, z = side
    return dict(r=(x * reach, high, z * reach), l=(-x * reach, high, -z * reach), lean=lean,
                twist=0, re=(-front[0], -0.4, -front[1]), le=(-front[0], -0.4, -front[1]),
                rf=(x * feet + front[0] * -2, 0, z * feet + front[1] * -2),
                lf=(-x * feet + front[0] * 3, 3 if degrees % 90 else 0,
                    -z * feet + front[1] * 3))


# === In the air ===

CROUCH = pose(IDLE, at=(0, 34), lean=26, r=(2, -20, 14), l=(16, -20, -8), look=(-8, 24, 0),
              rk=10, lk=10)
JUMP = [
    CROUCH,
    pose(IDLE, at=(0, 50), lean=4, rf=(-10, 14, 7), rp=-40, lf=(8, 22, -6), lp=-20, r=(4, 6, 15),
         l=(20, 10, -8)),
    pose(IDLE, at=(0, 50), lean=10, rf=(-12, 20, 7), rp=-50, lf=(12, 18, -6), lp=-10,
         r=(2, -4, 16), l=(22, 2, -10)),
]
JUMP_KICK = [
    pose(IDLE, at=(0, 50), lean=-10, rf=(12, 26, 7), rp=0, lf=(4, 22, -6), lp=-20, r=(-10, -6, 14),
         l=(16, 0, -10)),
    pose(IDLE, at=(0, 50), lean=-22, face=16, twist=-16, rf=(44, 34, 6), rp=40, rt=4,
         lf=(2, 26, -6), lp=-30, r=(-18, -8, 14), l=(10, 4, -14)),
]
ELBOW = [                                                   # From above, onto somebody who lies
    pose(IDLE, at=(0, 50), lean=24, r=(-2, 22, 12), l=(24, 6, -8), re=(1, 0.4, 0.6), rf=(-16, 22, 7),
         rp=-50, lf=(6, 26, -6), lp=-30, look=(20, 24, 0)),
    pose(IDLE, at=(0, 36), lean=64, face=20, r=(14, -1, 8), re=(0.6, -1.6, 0.4), l=(8, 10, -14),
         rf=(-30, 24, 7), rp=-60, lf=(-24, 32, -6), lp=-60, look=(-20, 24, 0)),
    pose(IDLE, at=(-4, 13), lean=78, face=16, r=(15, 2, 10), re=(0.6, -1.6, 0.4), l=(12, 6, -14),
         rf=(-44, 1, 8), rp=-70, lf=(-36, 10, -8), lp=-70, look=(-34, 24, 0)),
]

# === Defence ===

PARRY = [
    pose(IDLE, at=(2, 45), twist=20, l=(24, 13, -4), r=(6, -8, 13), le=(0.4, -1, -0.4), lh='open',
         lean=4, look=(0, 20, 0)),
    pose(IDLE, at=(6, 44), twist=-24, l=(24, 15, 12), r=(-8, -10, 13), le=(0.6, -1, -0.2),
         lh='open', lean=8, lf=(18, 0, -6), look=(0, 26, 0)),
    pose(IDLE, at=(3, 45), twist=-6, l=(24, 6, 6), r=(2, -10, 13), lh='open', lean=6,
         lf=(16, 0, -6)),
]
TUCK = pose(IDLE, at=(0, 25), lean=62, rf=(3, 9, 7), lf=(8, 9, -6), rp=-10, lp=-10, r=(14, -22, 9),
            l=(18, -22, -8), look=(38, 16, 0), rk=6, lk=6, twist=0, face=30)
ROLL = [pose(CROUCH, at=(4, 28), lean=44, look=(24, 20, 0))]
ROLL += [pose(TUCK, spin=a, pivot=(6, 22), shift=(0, s)) for a, s in ((60, -4), (150, -1), (240, -3),
                                                                      (320, -2))]
ROLL += [pose(CROUCH, at=(-2, 30))]

# === Grapples ===

GRAB = [
    pose(IDLE, at=(3, 45), twist=0, r=(20, 0, 14), l=(28, 0, -8), rh='grab', lh='grab', lean=12),
    pose(IDLE, at=(8, 44), twist=-6, face=20, r=(33, 1, 8), l=(35, 1, -8), rh='grab', lh='grab',
         lean=18, lf=(18, 0, -6)),
]
HOLD = [
    pose(IDLE, at=(2, 45), face=24, twist=-8, r=(25, 2, 9), l=(27, 3, -8), rh='grab', lh='grab',
         lean=6),
    pose(IDLE, at=(3, 44), face=24, twist=-4, r=(25, 1, 9), l=(27, 2, -8), rh='grab', lh='grab',
         lean=9),
]
HEADBUTT = [
    pose(HOLD[0], at=(-2, 46), lean=-14, look=(-26, 14, 0), r=(27, 1, 9), l=(29, 2, -8)),
    pose(HOLD[0], at=(9, 45), lean=30, look=(24, 14, 0), r=(18, 4, 10), l=(20, 5, -9)),
]
KNEE = [
    pose(HOLD[0], at=(0, 46), lean=2, rf=(-4, 10, 8), rp=-30, r=(23, 4, 9), l=(25, 5, -8)),
    pose(HOLD[0], at=(6, 50), lean=-10, rf=(14, 24, 7), rp=-46, r=(18, -2, 10), l=(20, -1, -9),
         look=(10, 20, 0)),
]

GRIPS = {}


def grip(name, *points):
    GRIPS[name] = points


SUPLEX = [
    pose(IDLE, at=(4, 36), face=16, twist=0, lean=34, r=(24, -14, 9), l=(24, -14, -9), rh='grab',
         lh='grab', lf=(15, 0, -9), rf=(-9, 0, 9), look=(-24, 14, 0)),
    pose(IDLE, at=(2, 48), face=16, twist=0, lean=-8, r=(20, 4, 9), l=(20, 4, -9), rh='grab',
         lh='grab', lf=(11, 0, -9), rf=(-9, 0, 9), look=(-20, 14, 0)),
    pose(IDLE, at=(4, 45), face=16, twist=0, lean=-44, r=(6, 27, 9), l=(6, 27, -9), rh='grab',
         lh='grab', lf=(10, 0, -9), rf=(-8, 0, 9), look=(-26, 14, 0)),
    pose(IDLE, at=(6, 36), face=16, twist=0, lean=-96, r=(-20, 18, 9), l=(-20, 18, -9), rh='grab',
         lh='grab', lf=(10, 0, -9), rf=(-6, 0, 9), look=(-36, 14, 0), rp=-14, lp=-10),
    pose(IDLE, at=(8, 26), face=16, twist=0, lean=-122, r=(-22, 2, 9), l=(-22, 2, -9), rh='grab',
         lh='grab', lf=(16, 0, -9), rf=(0, 0, 9), look=(-30, 14, 0), rp=-20, lp=-14),
]
grip('suplex', (31, 46), (22, 70), (-8, 104), (-46, 58), (-52, 24))

PRESS = [                                                   # Over the head, and away
    pose(IDLE, at=(3, 34), face=20, twist=0, lean=36, r=(22, -20, 9), l=(24, -18, -9), rh='grab',
         lh='grab', lf=(16, 0, -8), rf=(-11, 0, 8), look=(-20, 16, 0)),
    pose(IDLE, at=(2, 44), face=26, twist=0, lean=6, r=(14, 8, 12), l=(20, 10, -10), rh='open',
         lh='open', lf=(13, 0, -8), rf=(-11, 0, 8), look=(-16, 20, 0)),
    pose(IDLE, at=(0, 48), face=34, twist=0, lean=-4, r=(-8, 32, 12), l=(12, 33, -10), rh='open',
         lh='open', lf=(12, 0, -8), rf=(-12, 0, 8), look=(-26, 24, 0), re=(-0.6, 0, 1),
         le=(1, 0, -1)),
    pose(IDLE, at=(-3, 46), face=34, twist=0, lean=-18, r=(-14, 29, 12), l=(5, 32, -10), rh='open',
         lh='open', lf=(13, 0, -8), rf=(-12, 0, 8), look=(-16, 24, 0), re=(-0.6, 0, 1),
         le=(1, 0, -1)),
    pose(IDLE, at=(11, 42), face=14, twist=-14, lean=38, r=(30, 6, 9), l=(33, 6, -9), rh='open',
         lh='open', lf=(20, 0, -8), rf=(-14, 3, 8), rp=-30, look=(-24, 14, 0)),
]
grip('press', (30, 40), (22, 74), (2, 116), (-10, 112), (44, 74))

DRIVER_HOLD = dict(rh='grab', lh='grab', twist=0)


def driver():
    """The victim hangs upside down in his arms. Down, up while both spin, and down again"""
    out = [
        pose(IDLE, at=(3, 35), face=20, lean=32, r=(24, -14, 9), l=(24, -14, -9), lf=(16, 0, -9),
             rf=(-10, 0, 9), look=(-10, 16, 0), **DRIVER_HOLD),
        pose(IDLE, at=(1, 45), face=20, lean=-6, r=(18, -8, 10), l=(20, -8, -9), lf=(13, 0, -10),
             rf=(-10, 0, 10), look=(-8, 16, 0), **DRIVER_HOLD),
        pose(IDLE, at=(1, 34), face=20, lean=10, r=(18, -12, 10), l=(20, -12, -9), lf=(14, 0, -11),
             rf=(-10, 0, 11), rk=12, lk=12, look=(0, 16, 0), **DRIVER_HOLD),
    ]
    for yaw in (0, 45, 90, 135, 180, 225, 270, 315):
        out.append(pose(IDLE, at=(0, 46), face=6, lean=2, r=(17, -10, 10), l=(17, -10, -10),
                        rf=(6, 12, 13), lf=(6, 12, -13), rp=-24, lp=-24, rk=34, lk=34, rt=20, lt=-20,
                        look=(6, 0, 0), yaw=yaw, **DRIVER_HOLD))
    out.append(pose(IDLE, at=(-4, 14), face=16, lean=14, r=(18, -13, 10), l=(18, -13, -10),
                    rf=(30, 0, 13), lf=(30, 0, -11), rp=50, lp=50, look=(10, 14, 0), rk=16, lk=16,
                    **DRIVER_HOLD))
    return out


grip('driver', (30, 46), (24, 54), (24, 40),
     *[(20 * cos(radians(a)), 46, 20 * sin(radians(a))) for a in range(0, 360, 45)], (21, 22))


def swing():
    """Holding somebody by the feet and turning, eight directions"""
    out = []
    for i in range(8):
        a = radians(i * 45)
        c, s = cos(a), sin(a)
        out.append(pose(
            IDLE, at=(-c * 6, 40), depth=-s * 6, face=i * 45, look=(-6, i * 45, 0), twist=0,
            lean=-16 * c, side=16 * s * -1, r=(c * 27 - s * 5, -9, s * 27 + c * 5),
            l=(c * 27 + s * 5, -9, s * 27 - c * 5), rh='grab', lh='grab',
            re=(-s, -1, c), le=(s, -1, -c),
            rf=(-s * 10 + c * 6, 0, c * 10 + s * 6),
            lf=(s * 10 + c * 6, 3 if i % 2 else 0, -c * 10 + s * 6), rt=i * 45, lt=i * 45))
    return out


SWING_START = [
    pose(IDLE, at=(2, 30), face=24, twist=0, lean=54, r=(26, -26, 8), l=(27, -26, -6), rh='grab',
         lh='grab', lf=(16, 0, -8), rf=(-11, 0, 8), look=(-10, 20, 0)),
    pose(IDLE, at=(-3, 40), face=20, twist=0, lean=4, r=(25, -14, 7), l=(26, -14, -6), rh='grab',
         lh='grab', lf=(13, 0, -8), rf=(-11, 0, 8), look=(4, 20, 0)),
]
STOMP = [
    pose(IDLE, at=(3, 50), rf=(12, 30, 8), rp=14, r=(-8, 2, 16), l=(16, 2, -12), lean=-6,
         look=(26, 24, 0), lf=(2, 0, -5)),
    pose(IDLE, at=(9, 42), rf=(26, 5, 6), rp=0, r=(0, -12, 17), l=(20, -6, -14), lean=20,
         look=(30, 24, 0), lf=(-2, 0, -5), lk=8),
]
RIPOSTE = [                                                 # After a parry: all the weight in one
    pose(IDLE, at=(-6, 40), twist=52, r=(-22, -8, 16), l=(24, -4, -6), lean=12, lf=(15, 0, -6),
         rf=(-20, 0, 7), look=(0, 20, 0), re=(-1, 0.2, 0.4)),
    pose(IDLE, at=(17, 38), twist=-84, face=18, r=(46, -7, 2), l=(-10, -8, -12), lean=26,
         lf=(28, 0, -6), rf=(-18, 2, 7), rp=-34, look=(0, 14, 0)),
    pose(IDLE, at=(18, 40), twist=-76, face=20, r=(42, -3, 3), l=(-8, -10, -12), lean=20,
         lf=(28, 0, -6), rf=(-16, 2, 7), rp=-28, look=(-4, 14, 0)),
]

# === Trouble ===

HURT = [
    pose(IDLE, at=(-4, 46), lean=-20, look=(-24, 30, 10), r=(0, -6, 18), l=(18, 6, -12), rh='open',
         lh='open', twist=10),
    pose(IDLE, at=(-3, 42), lean=36, look=(20, 24, 0), r=(12, -20, 8), l=(16, -20, -4), twist=-4),
]
LIMP = pose(IDLE, at=(0, 48), lean=-8, rf=(-4, 4, 8), lf=(12, 10, -7), rp=-26, lp=-14, look=(-16, 24, 0),
            r=(4, 4, 22), l=(20, 14, -14), rh='open', lh='open')
FALL = [
    pose(LIMP, spin=-34, pivot=(0, 44)),
    pose(LIMP, spin=-80, pivot=(0, 40), lean=-14),
]
FLAT = pose(IDLE, at=(0, 50), lean=0, face=36, twist=0, look=(-6, 30, 10), rf=(-6, 4, 8), lf=(8, 9, -7),
            r=(-6, -20, 18), l=(6, -4, -30), rh='open', lh='open', rp=-30, lp=-20, spin=-90,
            pivot=(0, 50), shift=(26, -41), re=(-0.4, -1, 1), rt=50, lt=20)
RISE = [
    pose(IDLE, at=(-10, 13), lean=-14, r=(-18, -19, 16), l=(14, -8, -10), rh='open', rf=(18, 0, 9),
         lf=(24, 0, -6), rp=14, lp=10, look=(20, 26, 0)),
    pose(IDLE, at=(-2, 23), lean=42, r=(12, -24, 14), l=(20, -16, -8), rf=(-17, 5, 8), rp=-50,
         lf=(13, 0, -6), look=(4, 24, 0)),
    pose(CROUCH, at=(0, 36)),
]
WIN = [                                                     # Dusting off, and a thumb up
    pose(IDLE, at=(0, 49), face=50, twist=10, lean=0, r=(9, -9, 16), l=(17, -8, 8), rh='open',
         lh='open', look=(4, 50, 0), rf=(-9, 0, 7), lf=(9, 0, -5)),
    pose(IDLE, at=(0, 49), face=50, twist=10, lean=0, r=(17, -13, 14), l=(9, -5, 13), rh='open',
         lh='open', look=(4, 50, 0), rf=(-9, 0, 7), lf=(9, 0, -5)),
    pose(IDLE, at=(0, 50), face=60, twist=4, lean=-4, r=(20, 25, 10), l=(-2, -26, -4), look=(-6, 56, 0),
         rf=(-9, 0, 7), lf=(9, 0, -5)),
]

MOVES = [
    ('idle', 9, True, breathe()),
    ('walk', 5, True, walk()),
    ('jab', 3, False, JAB),
    ('cross', 4, False, CROSS),
    ('upper', 4, False, UPPER),
    ('kick', 4, False, KICK),
    ('lariat', 2, True, lariat()),
    ('jump', 4, False, JUMP),
    ('jumpkick', 4, False, JUMP_KICK),
    ('elbow', 5, False, ELBOW),
    ('parry', 3, False, PARRY),
    ('roll', 4, False, ROLL),
    ('grab', 4, False, GRAB),
    ('hold', 12, True, HOLD),
    ('headbutt', 5, False, HEADBUTT),
    ('knee', 5, False, KNEE),
    ('suplex', 6, False, SUPLEX),
    ('press', 6, False, PRESS),
    ('driver', 5, False, driver()),
    ('lift', 6, False, SWING_START),
    ('swing', 4, True, swing()),
    ('stomp', 5, False, STOMP),
    ('riposte', 5, False, RIPOSTE),
    ('hurt', 6, False, HURT),
    ('fall', 6, False, FALL),
    ('flat', 6, False, [FLAT]),
    ('rise', 6, False, RISE),
    ('win', 10, False, WIN),
]
