"""
pictures.py - Which drawings each move shows

The game counts in frames of a move: this one is the blow, that one holds somebody. Each of them
is a run of drawings here, which starts at the pose of its own frame and moves on to the next one.
So the rules of the fight do not change when a move gets more drawings.

A drawing is 'file:number', and may have changes behind it:
    /90     turned by so many degrees, clockwise
    +4,-8   moved to the right and down
    *0.95   smaller, around the point on the ground
    <0.9    and narrower: a frame can be 192 pixels wide
    !       not put on the ground, because it is in the air
"""

import re


def run(text):
    """'idle:0 idle:1' or, shorter, 'idle:0,1'"""
    out = []
    for word in text.split():
        name, rest = word.split(':')
        numbers, changes = re.match(r'([\d;]+)(.*)', rest).groups()
        change = dict(angle=0, x=0, y=0, size=1.0, wide=1.0, air='!' in changes)
        for sign, value in re.findall(r'([/+*<])([-\d.,]+)', changes):
            if sign == '/':
                change['angle'] = float(value)
            elif sign == '*':
                change['size'] = float(value)
            elif sign == '<':
                change['wide'] = float(value)
            else:
                change['x'], change['y'] = (int(v) for v in value.split(','))
        out += [(name, int(n), change) for n in numbers.split(';')]
    return out


def move(name, ticks, text):
    """The frames of a move are separated by |. ticks: how long each of them is shown"""
    runs = [run(t) for t in text.split('|')]
    ticks = [ticks] * len(runs) if isinstance(ticks, int) else ticks
    if len(ticks) != len(runs):
        raise ValueError(f'{name}: {len(runs)} frames, {len(ticks)} times')
    return name, ticks, runs


LOU = [
    move('idle', 9, 'idle:0;1 | idle:2;3 | idle:4;5 | idle:6;7'),
    move('walk', 6, 'walk:0;1 | walk:2 | walk:3;4 | walk:5 | walk:6;7 | walk:8 | walk:9;10 | walk:11'),
    move('jab', [3, 6, 5], 'jab:1 | jab:2;5 | jab:4;3;1'),
    move('cross', [4, 7, 6], 'cross:2 cross:5*1.02 | cross:6;7*1.05 | cross:6*1.05 cross:5*1.02 cross:1'),
    move('upper', [5, 4, 8, 9], 'upper:1;2;3 | upper:4;5 | upper:6;7 | upper:7;5;1'),
    move('kick', [6, 8, 8], 'kick:3;4;5 | kick:6;7 kick_far:0 | kick:6;5;3;1'),
    move('lariat', 3, 'lariat:1 | lariat:5 | lariat:2 | lariat:8 | lariat:7 | lariat:3 | lariat:6 |'
                      'lariat:0'),
    move('jump', [8, 14, 10], 'crouch:3 jump:2!+0,8 jump:3!+0,28 jump:4!+0,30 |'
                              'jump:5!+0,28 jump:6!+0,24 | jump:7!+0,16 jump:8!+0,8'),
    move('jumpkick', [4, 9], 'jumpkick:1;2!*1.12 | jumpkick:3;4;5!*1.12'),
    move('elbow', [6, 8, 10], 'jump:4!+0,30 elbow:2;3!*1.1 | elbow:4;5!*1.1 | elbowed:0*1.1'),
    move('parry', [2, 6, 12], 'parry:1 | parry:2;5 | parry:4;1'),
    move('roll', 4, 'crouch:2;3 | tuck:0/45 tuck:0/90 | tuck:0/135 tuck:0/180 |'
                    'tuck:0/225 tuck:0/270 | tuck:0/315 tuck:0 | crouch:3;1'),
    move('grab', [5, 8], 'grab:1;2 | grab:3;5'),
    move('hold', 8, 'hold:0;2 | hold:4;6'),
    move('headbutt', [7, 9], 'butt:1;2 butt_back:0 | butt:6;7'),
    move('knee', [7, 9], 'knee:1;2;3 | knee:4;5'),
    move('suplex', [9, 6, 6, 5, 8], 'suplex1:0;1;3 | suplex1:4;5 | suplex1:7 suplex2:1;2 |'
                                    'suplex2:3;4;5 | suplex2:6;7'),
    move('press', [9, 8, 20, 6, 8], 'press1:0;1;2 | press1:3;4;5 | press1:6;7;8;9 |'
                                    'press2:2;3;4 | press2:6;7'),
    move('driver', [9, 9, 10, 2, 2, 2, 2, 2, 2, 2, 2, 20],
         'driver1:0;1;2 | driver1:3;4;5 | driver2:2;3;5 | driver2:5! | spin:1! | spin:5! | spin:2! |'
         'spin:8! | spin:7! | spin:3! | spin:0! | sit:0'),
    move('lift', [10, 9], 'lift:0;1;2*1.08 | lift2:5;6;7*1.15'),
    move('swing', 3, ' | '.join(f'swing:{n}*1.15' for n in (1, 5, 2, 8, 7, 3, 6, 0))),
    move('stomp', [8, 13], 'stomp1:2;3;5 | stomp2:4;5'),
    move('riposte', [11, 15, 13], 'riposte1:2;4;5 | riposte2:2;3*1.05 riposte2:4*1.09 |'
                                'riposte2:5*1.15 riposte2:6*1.16 riposte1:1'),
    move('hurt', [7, 9], 'hurt1:4;5 | hurt2:5;4;2'),
    move('fall', [12, 9], 'fall:0! fall:1! fall:2! | fall:3! fall:4! fall:5!'),
    move('flat', 1, 'flat:0'),
    move('rise', 6, 'rise:0 | rise:1;2 | rise:3*0.87 crouch:2;1'),
    move('win', [8, 8, 24], 'win1:4;7 | win2:1;2 | win2:3;4;5;6'),
]

def gang(limp, attack, heavy, special, hurt, rise, taunt, swung2='', held=1, away=-20):
    """What they all have. limp: how far the drawing of a limp body has to be turned to be
    upright. From there it goes around in 16 steps, two for each frame"""
    around = ' | '.join(f'limp:0/{(limp + a * 45) % 360}! limp:0/{(limp + a * 45 + 22.5) % 360}!'
                        for a in range(8))
    return [
        move('idle', 9, 'idle:0;1 | idle:2;3 | idle:4;5 | idle:6;7'),
        move('walk', 6, 'walk:0;1 | walk:2;3 | walk:4;5 | walk:6;7 | walk:8;9 | walk:10;11'),
        move('attack', *attack),
        move('heavy', *heavy),
        move('special', *special),
        move('hurt', 8, hurt),
        move('dazed', 16, 'dazed:0;1;2;3 | dazed:4;5;6;7'),
        move('held', 8, f'held:0;2*{held} | held:4;6*{held}'),
        move('kneed', 8, 'kneed:0'),
        move('turn', 5, around),
        # Upside down: from the side, seen from the back, and from the front
        move('drop', 4, 'hang:1/180! | hang:0/180! | hang:3/180! | hang:2/180! | hang:5/180!'),
        # By the feet: to the side, to us, and away from us. swung4 also goes up, as it is far away
        move('swung', 4, f'swung0:0! | swung1:0! | swung2:0!{swung2} | swung3:0! | swung4:0/{away}!'),
        move('flat', 8, 'flat:0 | bounce:0'),
        move('rise', 8, rise),
        move('taunt', 7, taunt),
    ]


MOVES = {'lou': LOU}

MOVES['razor'] = gang(
    50,
    ([17, 5, 5, 6, 8], 'punch1:0;1;2 | punch1:5*1.06 | punch2:3;5*1.06 | punch2:4;2*1.06 |'
                         'crouch:1'),
    ([14, 12, 7, 7, 10], 'kick:1;2;3 | kick:4*1.05 kick:5*1.09 | kick:6;7*1.16 |'
                            'kick:6*1.16 kick:5*1.09 | kick:3;1'),
    ([22, 9, 9, 7, 10], 'crouch:1;2 crouch:3*1.08 | knee:1;2;3*1.1 | knee:4;5!*1.1 |'
                          'crouch:3*1.08 | crouch:2;1'),
    'hurt1:3;4;5 | hurt2:3;2', 'rise:0;1;2 | rise:3;4;5 | crouch:3*1.08 crouch:1',
    'taunt:5;6 | taunt:7;6', held=1.05)

MOVES['slick'] = gang(
    50,
    ([18, 5, 6, 6, 8], 'slash1:1;2;3;5 | slash2:3;4 | slash2:5;6 | slash2:7 | crouch:1'),
    ([14, 16, 7, 9, 10], 'stab1:1;2;3 | stab1:4;5 stab2:2 | stab2:3;4 | stab2:5 | crouch:2;1'),
    ([18, 11, 13, 7, 9], 'crouch:1;2 | slide:2;3;4 | slide:5 | slide:4;3 | crouch:2;1'),
    'hurt1:3;4;5 | hurt2:3;2', 'rise:0;1;2 | rise:3;4 | crouch:2;1', 'taunt:3;4 | taunt:5;6')

MOVES['tank'] = gang(
    30,
    ([14, 15, 7, 12, 10], 'smash1:1;2;3 | smash1:4;5*1.05 smash2:1*1.05 | smash2:3;4;5 |'
                          'smash2:5 | smash2:3 lower:1'),
    ([26, 11, 11, 11, 14], 'lower:1;2;3 | charge:0;1 | charge:2;3 | charge:4;5 | stop:2;3;4;5'),
    ([16, 7, 9, 9, 8], 'belly:1;2 | belly:3;4 | belly:5;6;7 | belly:5;4 | belly:2;1'),
    'hurt1:2;3;4 | hurt2:2 hurt2:3*1.12', 'rise:0;1 | rise:2;3 | lower:2;1', 'taunt:4;5 | taunt:6;7',
    held=1.12)

MOVES['lord'] = gang(
    50,
    ([16, 22, 6, 18, 14], 'raise:1;2;3 | raise:4;5 | smash:3;4 | smash:5*0.94<0.88 | smash:4 raise:1'),
    ([16, 18, 7, 7, 14], 'wind:1;2;3 | wind:4;5*0.97 | sweep:2;3;4*0.98 | sweep:5*0.95<0.93 |'
                          'sweep:4*0.98 wind:1'),
    ([16, 24, 6, 14, 14], 'stomp:1;2 | stomp:3;4;5 | stomp:3;1 | idle:0 | idle:1;2'),
    'hurt:0;1 | hurt:4;5', 'rise:0;1;2 | rise:3;4;5 | stand:1;2;3', 'laugh:2;3;4 | laugh:5;4;3',
    '*0.88')
