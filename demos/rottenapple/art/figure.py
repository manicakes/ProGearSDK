"""
figure.py - The people of the game: a skeleton, poses, and flesh

Everybody shares one skeleton. A pose says where the hips are, how the spine leans and turns,
and where hands and feet go. Knees and elbows follow from that (inverse kinematics), so a foot
that is on the ground stays there. Lengths in poses are in units of the hero's pixels, and a
bigger body scales them.

The figure looks along x. Its right side (hand `r`, foot `r`) is the near one, at positive z.
"""

import math

import numpy as np

from render import Model, chain, frame, move, turn

BASE = dict(
    at=(0, 47),            # The hips: x, height
    depth=0,               # ... and z
    face=38,               # How far the hips turn towards the viewer
    twist=0,               # How much further the chest turns
    lean=6,                # The spine leans forward
    side=0,                # ... or towards the viewer
    look=(0, 24, 0),       # Head: down, towards the viewer, tilted
    r=(13, -5, 9),         # Hands, from the middle between the shoulders
    l=(20, -2, -7),
    re=(-0.5, -1, 0.7),    # Where the elbows point
    le=(-0.3, -1, -0.7),
    rh='fist', lh='fist',
    rf=(-13, 0, 7),        # Feet: x, height of the sole, z
    lf=(13, 0, -6),
    rp=0, lp=0,            # Pitch of the feet, toes up is positive
    rt=30, lt=18,          # Where the toes point, towards the viewer
    rk=0, lk=0,            # Knees: outwards
    spin=0, pivot=None,    # The whole figure turned clockwise, around a point
    yaw=0,                 # ... and around its upright axis, before that
    orbit=0,               # Around the origin, after that
    shift=(0, 0),
    tool=None,             # Where a long thing in the near hand points
)


def pose(base=None, **changes):
    out = dict(BASE if base is None else base)
    for k in changes:
        if k not in BASE:
            raise KeyError(k)
    out.update(changes)
    return out


def mix(a, b, t):
    out = {}
    for k in BASE:
        p, q = a[k], b[k]
        if isinstance(p, str) or p is None or q is None:
            out[k] = p if t < 0.5 else q
        elif isinstance(p, tuple):
            out[k] = tuple(u + (v - u) * t for u, v in zip(p, q))
        else:
            out[k] = p + (q - p) * t
    return out


class Body:
    """Proportions, in pixels of a hero of size 1"""

    def __init__(self, size=1.0, spine=20.0, neck=15.5, shoulders=14.5, hips=6.0, upper=17.5,
                 fore=17.0, thigh=24.0, shin=23.0, ankle=5.0, reach=1.0, stance=1.0, girth=1.0):
        self.size = size
        self.spine, self.neck, self.shoulders, self.hips = spine, neck, shoulders, hips
        self.upper, self.fore, self.thigh, self.shin, self.ankle = upper, fore, thigh, shin, ankle
        self.reach, self.stance, self.girth = reach, stance, girth


def bend(a, b, la, lb, pole):
    """The joint between two bones of these lengths, and where the far end really is"""
    v = b - a
    d = max(np.linalg.norm(v), 1e-6)
    u = v / d
    far = min(max(d, abs(la - lb) + 0.5), la + lb - 0.15)
    b = a + u * far
    along = (la * la - lb * lb + far * far) / (2 * far)
    out = math.sqrt(max(la * la - along * along, 0))
    pole = np.array(pole, float)
    w = pole - u * (pole @ u)
    if np.linalg.norm(w) < 1e-3:
        w = np.cross(u, (0, 0, 1.0))
    w /= max(np.linalg.norm(w), 1e-6)
    return a + u * along + w * out, b


class Joints:
    """Where everything is for a pose. `hips`, `chest` and `head` are places with axes:
    x to the front, y up, z to the right of the figure."""

    def __init__(self, body, p):
        b = body
        self.body, self.pose = body, p
        P = np.array([p['at'][0] * b.stance, p['at'][1], p['depth']], float)
        P[1] *= (b.thigh + b.shin + b.ankle) / 52.0
        upright = chain(turn('x', p['side']), turn('z', -p['lean']))
        self.hips = chain(move(*P), turn('z', -p['lean'] * 0.35), turn('y', -p['face']))
        chest = P + upright[:3, :3] @ (0, b.spine, 0)
        self.chest = chain(move(*chest), upright, turn('y', -p['face'] - p['twist']))
        neck = (self.chest @ (0.5, b.neck * 0.62, 0, 1))[:3]
        down, toward, tilt = p['look']
        self.neck = neck
        self.head = chain(move(*neck), turn('y', -toward), turn('z', -down), turn('x', tilt),
                          move(1.5, 1.5, 0))
        middle = (self.chest @ (0, 6.5, 0, 1))[:3]
        self.middle = middle
        self.arm = {}
        for s, sign in (('r', 1), ('l', -1)):
            shoulder = (self.chest @ (0.5, 6.0, sign * b.shoulders, 1))[:3]
            goal = middle + np.array(p[s], float) * b.reach
            elbow, wrist = bend(shoulder, goal, b.upper, b.fore, p[s + 'e'])
            self.arm[s] = (shoulder, elbow, wrist)
        self.leg = {}
        for s, sign in (('r', 1), ('l', -1)):
            hip = (self.hips @ (0, -1.5, sign * b.hips, 1))[:3]
            x, y, z = p[s + 'f']
            toe = math.radians(p[s + 't'])
            pitch = math.radians(p[s + 'p'])
            heading = np.array([math.cos(toe), 0, math.sin(toe)])
            # The sole is at the height. The ankle is above the heel
            foot = np.array([x * b.stance, y, z * b.stance])
            up = np.array([0, 1.0, 0]) * math.cos(pitch) - heading * math.sin(pitch)
            lift = max(-math.sin(pitch), 0) * 9.0
            ankle = foot + up * b.ankle + np.array([0, lift, 0])
            out = p[s + 'k'] / 30.0
            pole = heading + np.array([0, 0.15, sign * out])
            knee, ankle = bend(hip, ankle, b.thigh, b.shin, pole)
            along = heading * math.cos(pitch) + np.array([0, math.sin(pitch), 0])
            self.leg[s] = (hip, knee, ankle, frame(ankle, along, up))
        # The whole figure
        pivot = p['pivot'] if p['pivot'] is not None else tuple(P)
        self.whole = chain(turn('y', p['orbit']), move(p['shift'][0], p['shift'][1]), move(*pivot), turn('z', -p['spin']),
                           move(*[-v for v in pivot]), move(P[0], 0, 0), turn('y', -p['yaw']),
                           move(-P[0], 0, 0))
    def point(self, p):
        return (self.whole @ (*p, 1))[:3]
