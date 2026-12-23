/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* Lou has got hold of somebody. For each frame of his there is one of theirs, and in the
 * pictures of both there is the point where they touch: the generator writes down where his
 * hands and their waist are. Because all of them have these frames, the boss flies like anybody else. */

#include "effects.h"
#include "game_hud.h"
#include "hero.h"
#include "stage.h"
#include "world.h"

#define FRONT 0x01 /* The victim is in front of him */
#define SAME  0x02 /* ... looks in the same direction */
#define STAND 0x04 /* ... stands on its own feet */
#define FLOOR 0x08 /* ... lies on the ground */

typedef struct {
    u8 frame;
    u8 flags;
} Grip;

#define FIRST LOU_GRAB
static const Grip grips[LOU_SWING + LOU_SWING_COUNT - FIRST] = {
    [LOU_GRAB - FIRST] = {FOE_HELD, STAND},
    [LOU_GRAB + 1 - FIRST] = {FOE_HELD, STAND},
    [LOU_HOLD - FIRST] = {FOE_HELD, STAND},
    [LOU_HOLD + 1 - FIRST] = {FOE_HELD + 1, STAND},
    [LOU_HEADBUTT - FIRST] = {FOE_HELD, STAND},
    [LOU_HEADBUTT + 1 - FIRST] = {FOE_HURT, STAND},
    [LOU_KNEE - FIRST] = {FOE_HELD + 1, STAND},
    [LOU_KNEE + 1 - FIRST] = {FOE_KNEED, STAND},
    [LOU_SUPLEX - FIRST] = {FOE_HELD, STAND},
    [LOU_SUPLEX + 1 - FIRST] = {FOE_TURN + 1, 0},
    [LOU_SUPLEX + 2 - FIRST] = {FOE_TURN + 2, 0},
    [LOU_SUPLEX + 3 - FIRST] = {FOE_TURN + 4, 0},
    [LOU_SUPLEX + 4 - FIRST] = {FOE_TURN + 5, FLOOR},
    [LOU_PRESS - FIRST] = {FOE_TURN + 7, 0},
    [LOU_PRESS + 1 - FIRST] = {FOE_TURN + 6, 0},
    [LOU_PRESS + 2 - FIRST] = {FOE_TURN + 6, 0},
    [LOU_PRESS + 3 - FIRST] = {FOE_TURN + 6, 0},
    [LOU_PRESS + 4 - FIRST] = {FOE_TURN + 6, 0},
    /* Upside down, and around in eight steps */
    [LOU_DRIVER - FIRST] = {FOE_TURN + 1, 0},
    [LOU_DRIVER + 1 - FIRST] = {FOE_DROP, 0},
    [LOU_DRIVER + 2 - FIRST] = {FOE_DROP, 0},
    [LOU_DRIVER + 3 - FIRST] = {FOE_DROP, 0},
    [LOU_DRIVER + 4 - FIRST] = {FOE_DROP + 1, FRONT},
    [LOU_DRIVER + 5 - FIRST] = {FOE_DROP + 2, FRONT},
    [LOU_DRIVER + 6 - FIRST] = {FOE_DROP + 1, FRONT | SAME},
    [LOU_DRIVER + 7 - FIRST] = {FOE_DROP, SAME},
    [LOU_DRIVER + 8 - FIRST] = {FOE_DROP + 4, SAME},
    [LOU_DRIVER + 9 - FIRST] = {FOE_DROP + 3, 0},
    [LOU_DRIVER + 10 - FIRST] = {FOE_DROP + 4, 0},
    [LOU_DRIVER + 11 - FIRST] = {FOE_DROP, FLOOR},
    /* By the feet, head outwards */
    [LOU_LIFT - FIRST] = {FOE_FLAT, STAND},
    [LOU_LIFT + 1 - FIRST] = {FOE_SWUNG, SAME},
    [LOU_SWING - FIRST] = {FOE_SWUNG, SAME},
    [LOU_SWING + 1 - FIRST] = {FOE_SWUNG + 1, SAME | FRONT},
    [LOU_SWING + 2 - FIRST] = {FOE_SWUNG + 2, SAME | FRONT},
    [LOU_SWING + 3 - FIRST] = {FOE_SWUNG + 1, FRONT},
    [LOU_SWING + 4 - FIRST] = {FOE_SWUNG, 0},
    [LOU_SWING + 5 - FIRST] = {FOE_SWUNG + 4, 0},
    [LOU_SWING + 6 - FIRST] = {FOE_SWUNG + 3, SAME},
    [LOU_SWING + 7 - FIRST] = {FOE_SWUNG + 4, SAME},
};

typedef enum {
    MOVE_NONE,
    MOVE_BUTT,
    MOVE_KNEE,
    MOVE_SUPLEX,
    MOVE_PRESS,
    MOVE_DRIVER,
    MOVE_SWING
} Move;
static u8 move;
static u8 turns;

/* How far away somebody of this size stands */
static s16 arm_length(const Fighter *v) {
    return (s16)(30 + ((12 * v->body->size) >> 8));
}

void GrapplePlaceVictim(void) {
    if (!hero.victim)
        return;
    Fighter *f = &hero.f, *v = &hero.victim->f;
    const Grip *g = &grips[f->frame - FIRST];
    u8 same = g->flags & SAME;
    v->left = same ? f->left : !f->left;
    v->frame = g->frame;
    v->in_front = (g->flags & FRONT) ? 1 : -1;
    v->y = f->y;
    const FramePoint *his = &lou_points[FighterPicture(f)];
    if (g->flags & STAND) {
        s16 x = g->frame == FOE_FLAT ? (s16)((36 * v->body->size) >> 8) : arm_length(v);
        v->x = f->x + Ahead(f, FIX(x + his->x));
        v->h = 0;
        return;
    }
    if (g->flags & FLOOR)
        FighterHoldPicture(v);
    const FramePoint *theirs = &v->body->points[FighterPicture(v)];
    s16 x = (s16)(his->x + (same ? -theirs->x : theirs->x));
    s16 h = (s16)(his->y - theirs->y);
    v->x = f->x + Ahead(f, FIX(x));
    v->h = f->h + FIX(h);
    /* Heads of large people would go into the ground */
    if ((g->flags & FLOOR) || v->h < FIX(theirs->low))
        v->h = FIX(theirs->low);
}

static void show(u8 frame) {
    hero.f.frame = frame;
    GrapplePlaceVictim();
}

/* === Getting hold of somebody === */

static void take(Foe *foe) {
    hero.victim = foe;
    foe->attacks = 0;
    foe->broken = 0;
    foe->combo = 0;
    foe->f.vx = foe->f.vy = foe->f.vh = 0;
    FighterSetState(&foe->f, ST_HELD);
    foe_shown = foe;
    hero.butts = 0;
    hero.combo = 0;
}

void GrappleBegin(Foe *foe) {
    Fighter *f = &hero.f;
    f->left = foe->f.x < f->x;
    take(foe);
    if (foe == boss)
        StageDropSign();
    /* Nobody is pulled, he steps up to them */
    f->x = foe->f.x - Ahead(f, FIX(arm_length(&foe->f)));
    f->y = foe->f.y;
    FighterSetState(f, ST_HOLD);
    move = MOVE_NONE;
    NGSfxPlayPan(NGSFX_GRAB, WorldPan(f->x));
    WorldSetZoom(NG_CAM_SCALE_100, 5);
    show(LOU_HOLD);
    HudTeachGrips(1);
}

void GrappleFeet(Foe *foe) {
    Fighter *f = &hero.f;
    f->left = foe->f.x < f->x;
    take(foe);
    f->x = foe->f.x - Ahead(f, FIX((36 * foe->f.body->size) >> 8));
    f->y = foe->f.y;
    FighterSetState(f, ST_THROW);
    move = MOVE_SWING;
    turns = 0;
    NGSfxPlayPan(NGSFX_GRAB, WorldPan(f->x));
    show(LOU_LIFT);
}

static void let_go(void) {
    if (hero.victim)
        hero.victim->f.in_front = 0;
    hero.victim = 0;
    HudTeachGrips(0);
}

void GrappleBreak(void) {
    Foe *foe = hero.victim;
    let_go();
    if (!foe)
        return;
    foe->f.h = 0;
    FighterSetState(&foe->f, ST_STAND);
    foe->f.frame = FOE_IDLE;
    foe->rest = 10;
}

static void stand(void) {
    FighterSetState(&hero.f, ST_STAND);
    hero.f.frame = LOU_IDLE;
    hero.f.h = 0;
}

/* === In a hold === */

static void begin(Move m, u8 frame) {
    move = (u8)m;
    turns = 0;
    FighterSetState(&hero.f, ST_THROW);
    HudTeachGrips(0);
    show(frame);
}

static void update_hold(void) {
    Fighter *f = &hero.f;
    Stick s = HeroStick();
    u8 ahead = s.x && (s.x < 0) == f->left;
    u8 back = s.x && !ahead;
    f->timer++;
    show((u8)(LOU_HOLD + ((f->timer >> 3) & 1)));

    if (HeroWants(WISH_A)) {
        if (ahead)
            begin(MOVE_PRESS, LOU_PRESS);
        else if (back)
            begin(MOVE_SUPLEX, LOU_SUPLEX);
        else
            begin(MOVE_BUTT, LOU_HEADBUTT);
    } else if (HeroWants(WISH_B)) {
        begin(MOVE_DRIVER, LOU_DRIVER);
    } else if (HeroWants(WISH_C)) {
        begin(MOVE_KNEE, LOU_KNEE);
    } else if (HeroWants(WISH_D)) {
        begin(MOVE_SWING, LOU_LIFT);
        NGSfxPlayPan(NGSFX_SMACK, WorldPan(f->x));
        WorldShake(2, 8);
    } else if (f->timer > (hero.victim->f.kind == KIND_LORD ? 130 : 180)) {
        /* They push him away */
        Foe *foe = hero.victim;
        GrappleBreak();
        foe->rest = 0;
        FighterSetState(f, ST_HURT);
        f->vx = Ahead(f, FIX(-3));
        NGSfxPlayPan(NGSFX_GRAB, WorldPan(f->x));
    }
}

/* === The moves === */

/* The next frame of a move after some time. Returns the step, once for each */
static u8 advance(const u8 *ticks, u8 first) {
    Fighter *f = &hero.f;
    if (++f->ticks < ticks[f->step]) {
        GrapplePlaceVictim();
        return 0;
    }
    f->ticks = 0;
    f->step++;
    show((u8)(first + f->step));
    return f->step;
}

/* Somebody hits the ground, and so does whoever stands around */
static void slam(u8 damage, u8 strength) {
    Foe *foe = hero.victim;
    Fighter *v = &foe->f;
    FoeDamage(foe, damage, 40);
    HudAddHit();
    GameFreeze((u8)(6 + strength * 3));
    WorldShake((u8)(2 + strength * 2), (u8)(14 + strength * 8));
    WorldFlash(v->x, v->y - FIX(20), 31, 26, 15);
    EffectWave(v->x, v->y);
    EffectHit(v->x, v->y, FIX(14), SPARK_HEAVY);
    NGSfxPlayPriority(NGSFX_SLAM, NG_PAN_CENTER, NG_SFX_PRIORITY_MAX);
    FoesShake(v->x, v->y, (s16)(50 + strength * 18), (u8)(6 + strength * 3), foe);
    StageShake();
    StageStrike(FighterX(v), FighterY(v), 40);
}

/* They bounce once, and stay there */
static void release_on_ground(fixed vx) {
    Foe *foe = hero.victim;
    let_go();
    foe->f.h = 0;
    foe->f.left = vx > 0;
    FoeThrow(foe, vx, FIX(2.4), 0);
    foe->slammed = 1;
    foe->f.bounces = 1;
    if (foe->f.life <= 0) {
        NGSfxPlayPriority(foe == boss ? NGSFX_GROWL : NGSFX_SCREAM, WorldPan(foe->f.x),
                          NG_SFX_PRIORITY_HIGH);
        StageFoeFell(foe);
    }
}

/* Out of his hands, and into the others */
static void release_in_air(fixed vx, fixed vh) {
    Foe *foe = hero.victim;
    let_go();
    if (foe->f.kind >= KIND_TANK)
        vx = (vx * 3) >> 2;
    foe->f.left = vx > 0;
    fixed h = foe->f.h;
    FoeThrow(foe, vx, vh, 2);
    foe->f.h = h;
    NGSfxPlayPan(NGSFX_SWING, WorldPan(hero.f.x));
}

static void get_up(u8 wait) {
    FighterSetState(&hero.f, ST_RISE);
    hero.f.step = 1;
    hero.f.timer = wait;
}

static void update_butt(void) {
    static const u8 ticks[2] = {7, 9};
    u8 knee = move == MOVE_KNEE;
    u8 step = advance(ticks, knee ? LOU_KNEE : LOU_HEADBUTT);
    Foe *foe = hero.victim;
    if (step == 1) {
        s16 height = (s16)(knee ? foe->f.body->tall / 2 : foe->f.body->tall - 16);
        FoeDamage(foe, knee ? 9 : 8, 12);
        HudAddHit();
        EffectHit(foe->f.x - Ahead(&hero.f, FIX(10)), foe->f.y, FIX(height), SPARK_HEAVY);
        NGSfxPlayPan(NGSFX_SMACK, WorldPan(hero.f.x));
        GameFreeze(5);
        WorldShake(2, 6);
    } else if (step == 2) {
        hero.f.frame = LOU_HOLD;
        if (++hero.butts < 3 && foe->f.life > 0) {
            FighterSetState(&hero.f, ST_HOLD);
            hero.f.timer = 40;
            move = MOVE_NONE;
            HudTeachGrips(1);
            show(LOU_HOLD);
            return;
        }
        /* That was enough */
        release_in_air(Ahead(&hero.f, FIX(2.8)), FIX(3.4));
        stand();
    }
}

static void update_suplex(void) {
    static const u8 ticks[5] = {9, 6, 6, 5, 24};
    u8 step = advance(ticks, LOU_SUPLEX);
    if (step == 1)
        NGSfxPlayPan(NGSFX_HYA, WorldPan(hero.f.x));
    if (step == 4)
        slam(24, 1);
    if (step == 5) {
        hero.f.frame = LOU_SUPLEX + 4;
        release_on_ground(Ahead(&hero.f, FIX(-1.2)));
        get_up(2);
    }
}

static void update_press(void) {
    static const u8 ticks[5] = {9, 8, 20, 6, 18};
    u8 step = advance(ticks, LOU_PRESS);
    if (step == 1)
        NGSfxPlayPan(NGSFX_HYA, WorldPan(hero.f.x));
    if (step == 4)
        release_in_air(Ahead(&hero.f, FIX(6)), FIX(2.8));
    if (step == 5)
        stand();
}

static void update_driver(void) {
    static const u8 ticks[4] = {9, 9, 10, 1};
    Fighter *f = &hero.f;
    if (f->step < 3) {
        if (advance(ticks, LOU_DRIVER) != 3)
            return;
        f->vh = FIX(8.4);
        f->timer = 0;
        WorldSetZoom(ZOOM_FAR, 5);
        EffectDust(f->x, f->y);
        NGSfxPlayPan(NGSFX_HYA, WorldPan(f->x));
        return;
    }
    if (f->step == 3) { /* Up, around, and down */
        f->h += f->vh;
        f->vh -= FIX(0.4);
        f->timer++;
        if ((f->timer & 15) == 1)
            NGSfxPlayPan(NGSFX_SWING, WorldPan(f->x));
        if (f->h > 0) {
            show((u8)(LOU_DRIVER + 3 + ((f->timer >> 1) & 7)));
            return;
        }
        f->h = 0;
        f->step = 4;
        f->timer = 0;
        show(LOU_DRIVER + 11);
        WorldSetZoom(NG_CAM_SCALE_100, 24);
        slam(40, 3);
        game.slow = 24;
        HudShout("PILEDRIVER!");
        return;
    }
    if (++f->timer == 16)
        release_on_ground(Ahead(f, FIX(1.6)));
    if (f->timer > 26)
        get_up(1);
}

/* With somebody by the feet, around and around */
static const Attack swing_hit = {LOU_SWING,  1,
                                 {1},        0,
                                 0,          {0, 104, 0, 90, 26},
                                 16,         20,
                                 HIT_FAR,    ATK_HEAVY | ATK_AROUND,
                                 0,          NGSFX_SWING,
                                 NGSFX_SMACK};

static void update_swing(void) {
    static const u8 ticks[2] = {10, 9};
    Fighter *f = &hero.f;
    if (!turns) {
        if (advance(ticks, LOU_LIFT) != 2)
            return;
        turns = 1;
        f->step = f->ticks = 0;
        show(LOU_SWING);
        NGSfxPlayPan(NGSFX_HYA, WorldPan(f->x));
        return;
    }
    /* Faster and faster */
    u8 time = turns < 2 ? 5 : turns < 3 ? 4 : 3;
    if (++f->ticks >= time) {
        f->ticks = 0;
        if (++f->step == 8) {
            f->step = 0;
            turns++;
        }
        if ((f->step & 3) == 0) {
            NGSfxPlayPan(NGSFX_SWING, WorldPan(f->x));
            f->landed = (u8)(1 << (hero.victim - foes));
        }
    }
    show((u8)(LOU_SWING + f->step));
    FoesStrike(&swing_hit, f);
    StageStrike(FighterX(f), FighterY(f), 84);
    /* Out to the front after three rounds, or to where the player points */
    if (turns < 4)
        return;
    Stick s = HeroStick();
    u8 to_back = s.x && (s.x < 0) != f->left;
    if (f->step != (to_back ? 4 : 0))
        return;
    fixed vx = Ahead(f, to_back ? FIX(-6.4) : FIX(6.4));
    if (to_back)
        f->left ^= 1;
    release_in_air(vx, FIX(2.6));
    stand();
}

void GrappleUpdate(void) {
    if (hero.f.state == ST_HOLD) {
        update_hold();
        return;
    }
    switch (move) {
        case MOVE_BUTT:
        case MOVE_KNEE:
            update_butt();
            break;
        case MOVE_SUPLEX:
            update_suplex();
            break;
        case MOVE_PRESS:
            update_press();
            break;
        case MOVE_DRIVER:
            update_driver();
            break;
        default:
            update_swing();
            break;
    }
}
