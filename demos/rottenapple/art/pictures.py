"""
pictures.py - Which drawings each move shows

The game counts in frames of a move: this one is the blow, that one holds somebody. Each of them
is a run of drawings here, which starts at the pose of its own frame and moves on to the next one.
So the rules of the fight do not change when a move gets more drawings.

A drawing is 'file:number', and may have changes behind it:
    /90     turned clockwise, by quarters only: anything else would break the pixels
    +4,-8   moved to the right and down
    !       not put on the ground, because it is in the air

Standing, holding, being held and being dazed are loops of eight drawings. The first one is the
drawing that other moves begin and end with.
"""

import re


def run(text):
    """'idle:0 idle:1' or, shorter, 'idle:0,1'"""
    out = []
    for word in text.split():
        name, rest = word.split(':')
        numbers, changes = re.match(r'([\d;]+)(.*)', rest).groups()
        change = dict(angle=0, x=0, y=0, air='!' in changes)
        for sign, value in re.findall(r'([/+])([-\d.,]+)', changes):
            if sign == '/':
                change['angle'] = int(value)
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
    move('idle', 12, 'idle:0;1 | idle:2;3 | idle:4;5 | idle:6;7'),
    move('walk', 6, 'walk:0;1 | walk:2 | walk:3;4 | walk:5 | walk:6;7 | walk:8 | walk:9;10 | walk:11'),
    move('jab', [3, 6, 5], 'jab:1 | jab:2;5 | jab:4;3;1'),
    move('cross', [4, 7, 6], 'cross:2 cross:5 | cross:6;7 | cross:6 cross:5 cross:1'),
    move('upper', [5, 4, 8, 9], 'upper:1;2;3 | upper:4;5 | upper:6;7 | upper:7;5;1'),
    move('kick', [6, 8, 8], 'kick:3;4;5 | kick:6;7 kick_far:0 | kick:6;5;3;1'),
    move('lariat', 3, 'lariat:1 | lariat:5 | lariat:2 | lariat:8 | lariat:7 | lariat:3 | lariat:6 |'
                      'lariat:0'),
    move('jump', [8, 14, 10], 'crouch:3 jump:2!+0,8 jump:3!+0,28 jump:4!+0,30 |'
                              'jump:5!+0,28 jump:6!+0,24 | jump:7!+0,16 jump:8!+0,8'),
    move('jumpkick', [4, 9], 'jumpkick:1;2! | jumpkick:3;4;5!'),
    move('elbow', [6, 8, 10], 'jump:4!+0,30 elbow:2;3! | elbow:4;5! | elbowed:0'),
    move('parry', [2, 6, 12], 'parry:1 | parry:2;5 | parry:4;1'),
    move('roll', 4, 'crouch:2;3 | tuck:1 tuck:0/90 | tuck:1/90 tuck:0/180 |'
                    'tuck:1/180 tuck:0/270 | tuck:1/270 tuck:0 | crouch:3;1'),
    move('grab', [5, 8], 'grab:1;2 | grab:3;5'),
    move('hold', 16, 'hold:0;1;2;3 | hold:4;5;6;7'),
    move('headbutt', [7, 9], 'butt:1;2 butt_back:0 | butt:6;7'),
    move('knee', [7, 9], 'knee:1;2;3 | knee:4;5'),
    move('suplex', [9, 6, 6, 5, 8], 'suplex1:0;1;3 | suplex1:4;5 | suplex1:7 suplex2:1;2 |'
                                    'suplex2:3;4;5 | suplex2:6;7'),
    move('press', [9, 8, 20, 6, 8], 'press1:0;1;2 | press1:3;4;5 | press1:6;7;8;9 |'
                                    'press2:2;3;4 | press2:6;7'),
    move('driver', [9, 9, 10, 2, 2, 2, 2, 2, 2, 2, 2, 20],
         'driver1:0;1;2 | driver1:3;4;5 | driver2:2;3;5 | driver2:5! | spin:1! | spin:5! | spin:2! |'
         'spin:8! | spin:7! | spin:3! | spin:0! | sit:0'),
    move('lift', [10, 9], 'lift:0;1;2 | lift2:5;6;7'),
    move('swing', 3, ' | '.join(f'swing:{n}' for n in (1, 5, 2, 8, 7, 3, 6, 0))),
    move('stomp', [8, 13], 'stomp1:2;3;5 | stomp2:4;5'),
    move('riposte', [11, 15, 13], 'riposte1:2;4;5 | riposte2:2;3 riposte2:4 |'
                                'riposte2:5 riposte2:6 riposte1:1'),
    move('hurt', [7, 9], 'hurt1:4;5 | hurt2:5;4;2'),
    move('fall', [12, 9], 'fall:0! fall:1! fall:2! | fall:3! fall:4! fall:5!'),
    move('flat', 1, 'flat:0'),
    move('rise', 6, 'rise:0 | rise:1;2 | rise:3 crouch:2;1'),
    move('win', [8, 8, 24], 'win1:4;7 | win2:1;2 | win2:3;4;5;6'),
]

def gang(first, attack, heavy, special, hurt, rise, taunt):
    """What they all have. first: in which of 16 steps around a limp body starts, so that it is
    upright. There are four drawings of it, and the others are quarter turns of those"""
    steps = [(first + s) % 16 for s in range(16)]
    limp = [f'limp:{s % 4}/{s // 4 * 90}!' for s in steps]
    around = ' | '.join(' '.join(limp[i:i + 2]) for i in range(0, 16, 2))
    return [
        move('idle', 12, 'idle:0;1 | idle:2;3 | idle:4;5 | idle:6;7'),
        move('walk', 6, 'walk:0;1 | walk:2;3 | walk:4;5 | walk:6;7 | walk:8;9 | walk:10;11'),
        move('attack', *attack),
        move('heavy', *heavy),
        move('special', *special),
        move('hurt', 8, hurt),
        move('dazed', 32, 'dazed:0;1;2;3 | dazed:4;5;6;7'),
        move('held', 16, 'held:0;1;2;3 | held:4;5;6;7'),
        move('kneed', 8, 'kneed:0'),
        move('turn', 5, around),
        # Upside down: from the side, seen from the back, and from the front
        move('drop', 4, 'hang:1/180! | hang:0/180! | hang:3/180! | hang:2/180! | hang:5/180!'),
        # By the feet: to the side, to us, and away from us. swung4 also goes up, as it is far away
        move('swung', 4, 'swung0:0! | swung1:0! | swung2:0! | swung3:0! | swung4:0!'),
        move('flat', 8, 'flat:0 | bounce:0'),
        move('rise', 8, rise),
        move('taunt', 7, taunt),
    ]


MOVES = {'lou': LOU}

MOVES['razor'] = gang(
    2,
    ([17, 5, 5, 6, 8], 'punch1:0;1;2 | punch1:5 | punch2:3;5 | punch2:4;2 |'
                         'crouch:1'),
    ([14, 12, 7, 7, 10], 'kick:1;2;3 | kick:4 kick:5 | kick:6;7 |'
                            'kick:6 kick:5 | kick:3;1'),
    ([22, 9, 9, 7, 10], 'crouch:1;2 crouch:3 | knee:1;2;3 | knee:4;5! |'
                          'crouch:3 | crouch:2;1'),
    'hurt1:3;4;5 | hurt2:3;2', 'rise:0;1;2 | rise:3;4;5 | crouch:3 crouch:1',
    'taunt:5;6 | taunt:7;6')

MOVES['slick'] = gang(
    2,
    ([18, 5, 6, 6, 8], 'slash1:1;2;3;5 | slash2:3;4 | slash2:5;6 | slash2:7 | crouch:1'),
    ([14, 16, 7, 9, 10], 'stab1:1;2;3 | stab1:4;5 stab2:2 | stab2:3;4 | stab2:5 | crouch:2;1'),
    ([18, 11, 13, 7, 9], 'crouch:1;2 | slide:2;3;4 | slide:5 | slide:4;3 | crouch:2;1'),
    'hurt1:3;4;5 | hurt2:3;2', 'rise:0;1;2 | rise:3;4 | crouch:2;1', 'taunt:3;4 | taunt:5;6')

MOVES['tank'] = gang(
    1,
    ([14, 15, 7, 12, 10], 'smash1:1;2;3 | smash1:4;5 smash2:1 | smash2:3;4;5 |'
                          'smash2:5 | smash2:3 lower:1'),
    ([26, 11, 11, 11, 14], 'lower:1;2;3 | charge:0;1 | charge:2;3 | charge:4;5 | stop:2;3;4;5'),
    ([16, 7, 9, 9, 8], 'belly:1;2 | belly:3;4 | belly:5;6;7 | belly:5;4 | belly:2;1'),
    'hurt1:2;3;4 | hurt2:2 hurt2:3', 'rise:0;1 | rise:2;3 | lower:2;1', 'taunt:4;5 | taunt:6;7')

MOVES['lord'] = gang(
    2,
    ([16, 22, 6, 18, 14], 'raise:1;2;3 | raise:4;5 | smash:3;4 | smash:5 | smash:4 raise:1'),
    ([16, 18, 7, 7, 14], 'wind:1;2;3 | wind:4;5 | sweep:2;3;4 | sweep:5 |'
                          'sweep:4 wind:1'),
    ([16, 24, 6, 14, 14], 'stomp:1;2 | stomp:3;4;5 | stomp:3;1 | idle:0 | idle:1;2'),
    'hurt:0;1 | hurt:4;5', 'rise:0;1;2 | rise:3;4;5 | stand:1;3', 'laugh:2;3;4 | laugh:5;4;3')
