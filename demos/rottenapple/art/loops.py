"""
loops.py - Somebody who stands and breathes, made of one drawing

A drawing for each step would have a new face, new hands and new folds every time, and all of that
flickers. So here the parts of one body move against each other by whole pixels, like in games of
the time: the feet stay, and what is higher up sinks more, and a little later.
"""

import numpy as np

# How far down and to the front head, body and thighs are, in each of eight steps
BREATH = (((0, 0), (0, 0), (0, 0)), ((0, 0), (1, 0), (0, 0)), ((1, 0), (1, 0), (1, 0)),
          ((2, 1), (2, 1), (1, 0)), ((3, 1), (2, 1), (1, 0)), ((2, 1), (2, 0), (1, 0)),
          ((2, 0), (1, 0), (0, 0)), ((1, 0), (0, 0), (0, 0)))
SWAY = (((0, 0), (0, 0), (0, 0)), ((1, 1), (0, 1), (0, 0)), ((2, 2), (1, 1), (0, 0)),
        ((2, 2), (1, 1), (0, 1)), ((1, 1), (1, 1), (0, 0)), ((0, -1), (0, 0), (0, 0)),
        ((0, -2), (0, -1), (0, 0)), ((0, -1), (0, -1), (0, 0)))
STRUGGLE = (((0, 0), (0, 0), (0, 0)), ((0, 1), (0, 0), (0, 0)), ((1, 1), (0, 1), (0, 0)),
            ((1, 0), (1, 1), (0, 0)), ((1, -1), (1, 0), (0, 0)), ((1, -1), (0, 0), (0, 0)),
            ((0, 0), (0, -1), (0, 0)), ((0, 0), (0, 0), (0, 0)))

# Where neck, belt and knees are, in lines from the top of the drawing
LOOPS = {
    'lou_idle': (BREATH, 28, 66, 88),
    'lou_hold': (BREATH, 28, 64, 88),
    'razor_idle': (BREATH, 38, 76, 98),
    'razor_held': (STRUGGLE, 40, 70, 90),
    'razor_dazed': (SWAY, 40, 74, 96),
    'slick_idle': (BREATH, 34, 62, 86),
    'slick_held': (STRUGGLE, 34, 62, 86),
    'slick_dazed': (SWAY, 34, 66, 90),
    'tank_idle': (BREATH, 28, 70, 92),
    'tank_held': (STRUGGLE, 28, 66, 88),
    'tank_dazed': (SWAY, 30, 72, 96),
    # The coat hides his neck and belt
    'lord_idle': (BREATH, 60, 104, 146),
    'lord_held': (STRUGGLE, 50, 100, 140),
    'lord_dazed': (SWAY, 70, 110, 146),
}


def step(a, name, number):
    """The picture of one step"""
    moves, *cuts = LOOPS[name]
    lines = np.nonzero(a[..., 3].any(1))[0]
    top, end = lines[0], lines[-1] + 1
    neck, belt, knees = (top + c for c in cuts)
    out = np.zeros_like(a)
    head, body, thighs = moves[number]
    # Each part lies over the one below it, and so hides the cut
    for first, last, (down, front) in ((knees, end, (0, 0)), (belt, knees, thighs),
                                       (neck, belt, body), (top, neck, head)):
        part = np.zeros_like(a)
        part[first + down:last + down + 1] = np.roll(a[first:last + 1], front, 1)
        solid = part[..., 3] > 0
        out[solid] = part[solid]
    return out
