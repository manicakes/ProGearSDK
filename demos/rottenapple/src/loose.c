/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* See loose.h. The world of physics.h is the ground from above. A pixel down the picture is twice
 * as far as one to the side, but nobody sees that they are not quite round. */

#include "loose.h"
#include "effects.h"
#include "foes.h"
#include "hero.h"
#include "place.h"
#include "subway_data.h"
#include "world.h"

#define LOOSE 3

/* art/rolling.py: 4 turns, and 4 steps of rolling for each */
static const struct {
    const Look *look;
    u8 ground; /* Line of its frame that is on the floor */
    u8 radius;
    u8 sound;
    fixed damping;
} kinds[] = {
    [LOOSE_CAN] = {&look_soda_can, 11, 5, NGSFX_TIN, FIX(0.012)},
    [LOOSE_BLUE_CAN] = {&look_blue_can, 11, 5, NGSFX_TIN, FIX(0.015)},
    [LOOSE_BOTTLE] = {&look_bottle, 19, 7, NGSFX_GLASS, FIX(0.02)},
};

enum { HOPS = 1, SPINS };

static struct {
    NGActorHandle actor;
    NGBodyHandle body;
    fixed way;    /* That it has rolled */
    fixed speed;  /* Up, while it is in the air */
    u8 turn;      /* 0 to 3 */
    u8 flies;     /* 0, HOPS or SPINS */
    u8 wait;      /* Frames until it can turn again */
    u8 was_heard; /* Frames until one hears it again */
} loose[LOOSE];

static const Loose *list;
static u8 count;
static NGPhysWorldHandle ground;

/* The hero's, and those of one other who is close to one of the things */
static NGBodyHandle hero_feet, other_feet;
static u8 hero_is_close;
static u8 other; /* 0: nobody, 1: the passer, 2 and up: a foe */
static u8 busy;  /* One of them moves */
static u8 waited;
static u8 shaking; /* So many still have to jump */

#define ENOUGH_LINES 330

#define NOWHERE FIX(-200)

static NGBodyHandle create_feet(void) {
    NGBodyHandle feet = NGPhysBodyCreateAABB(ground, NOWHERE, 0, FIX(15), FIX(4));
    NGPhysBodySetStatic(feet, 1);
    return feet;
}

static s16 where(u8 i) {
    return (s16)FIX_INT(loose[i].body->pos.x);
}

static void put(u8 i, s16 x, s16 y) {
    NGPhysBodySetPos(loose[i].body, FIX(x), FIX(y));
    NGPhysBodySetVel(loose[i].body, 0, 0);
    busy = 1;
}

void LooseReset(void) {
    for (u8 i = 0; i < count; i++)
        put(i, list[i].places[0].x, list[i].places[0].y);
}

void LooseCreate(const Loose *new_list, u8 new_count, s16 length, u8 rough) {
    list = new_list;
    count = new_count;
    other = hero_is_close = shaking = 0;
    ground = NGPhysWorldCreateIn(&ng_arena_state, (u8)(count + 2));
    NGPhysWorldSetBounds(ground, FIX(6), FIX(length - 6), FIX(240), FIX(290));
    for (u8 i = 0; i < count; i++) {
        u8 kind = list[i].kind;
        NGLitHandle light;
        const NGVisualAsset *asset = kinds[kind].look->asset;
        NGActorHandle a = LookCreate(kinds[kind].look, 0, WALK_BOTTOM, 0, &light);
        NGActorSetAnchorPixels(a, (s16)(asset->width_pixels >> 1), kinds[kind].ground);
        NGActorSetDepthFromY(a, 1);
        NGLitSetPriority(light, NG_LIT_LOW);
        NGBodyHandle b = NGPhysBodyCreateCircle(ground, 0, 0, FIX(kinds[kind].radius));
        NGPhysBodySetRestitution(b, FIX(0.45));
        NGPhysBodySetDamping(b, kinds[kind].damping << rough);
        NGActorAttachBody(a, b, 0, 0);
        loose[i].actor = a;
        loose[i].body = b;
        loose[i].way = loose[i].speed = 0;
        loose[i].turn = loose[i].flies = loose[i].wait = loose[i].was_heard = 0;
    }
    hero_feet = create_feet();
    other_feet = create_feet();
    LooseReset();
}

static void hear(u8 i, u8 priority) {
    if (loose[i].was_heard || !WorldIsNear(where(i)))
        return;
    loose[i].was_heard = 24;
    NGSfxPlayPriority(kinds[list[i].kind].sound, WorldPan(loose[i].body->pos.x), priority);
}

static void throw_up(u8 i, fixed speed) {
    loose[i].flies = SPINS;
    busy = 1;
    loose[i].speed = speed + ((fixed)(Random() & 63) << 8);
}

/* The things come first in a collision, because they were there before the feet */
static void on_touch(NGCollision *c, void *unused) {
    (void)unused;
    u8 i = 0;
    while (loose[i].body != c->body_a)
        i++;
    if (c->body_b != hero_feet && c->body_b != other_feet) {
        hear(i, NG_SFX_PRIORITY_LOW);
        return;
    }
    NGVec2 kick = c->body_b->vel;
    if (loose[i].flies || !(kick.x | kick.y))
        return;
    throw_up(i, FIX(1.5));
    fixed aside = ((fixed)(Random() & 127) - 64) << 9; /* Nobody hits it in the middle */
    /* Faster than the foot, so that it is ahead of whoever kicks it */
    NGPhysBodyApplyImpulse(c->body_a, kick.x + (kick.x >> 1), kick.y + aside);
    hear(i, c->body_b == hero_feet ? NG_SFX_PRIORITY_NORMAL : NG_SFX_PRIORITY_LOW);
}

void LooseTremble(void) {
    u8 i = (game.frame >> 4) & 3; /* One after the other */
    if ((game.frame & 15) || i >= count || loose[i].flies || !WorldIsNear(where(i)))
        return;
    loose[i].flies = HOPS;
    loose[i].speed = FIX(0.6);
    busy = 1;
}

/* A heavy hit has enough to show already, so they jump up one after the other after that */
static void shake_next(void) {
    u8 i = --shaking;
    if (loose[i].flies || !WorldIsNear(where(i)))
        return;
    throw_up(i, FIX(1));
    NGPhysBodyApplyImpulse(loose[i].body, ((fixed)(Random() & 127) - 64) << 9, 0);
}

void LooseShake(void) {
    shaking = count;
}

void LooseThrow(u8 number, s16 x, s16 y, fixed vx) {
    put(number, x, y);
    NGPhysBodySetVel(loose[number].body, vx, FIX(0.4));
    NGActorSetElevation(loose[number].actor, FIX(36));
    throw_up(number, FIX(3));
}

/* What lies like this rolls to where it goes: 0 up and down, 2 to the sides, and 1 and 3 between
 * them */
static u8 turn_for(fixed x, fixed y) {
    fixed far_x = FIX_ABS(x), far_y = FIX_ABS(y);
    if (far_y > far_x * 2)
        return 0;
    if (far_x > far_y * 2)
        return 2;
    return (x ^ y) < 0 ? 1 : 3;
}

/* Returns whether it still moves */
static u8 roll(u8 i) {
    fixed x = loose[i].body->vel.x, y = loose[i].body->vel.y * 2;
    if (loose[i].was_heard)
        loose[i].was_heard--;
    if (!(x | y) && !loose[i].flies)
        return loose[i].was_heard;
    if (loose[i].wait) {
        loose[i].wait--;
    } else if (loose[i].flies == SPINS) {
        loose[i].turn = (u8)((loose[i].turn + 1) & 3);
        loose[i].wait = 3;
    } else if (FIX_ABS(x) + FIX_ABS(y) > FIX(0.3)) {
        /* The shorter way around */
        u8 to_go = (u8)((turn_for(x, y) - loose[i].turn) & 3);
        if (to_go) {
            loose[i].turn = (u8)((loose[i].turn + (to_go == 3 ? 3 : 1)) & 3);
            loose[i].wait = 7;
        }
    }
    if (loose[i].flies && NGActorFall(loose[i].actor, &loose[i].speed, FIX(0.16))) {
        if (loose[i].flies == SPINS) {
            loose[i].was_heard = 0;
            hear(i, NG_SFX_PRIORITY_LOW);
        }
        loose[i].flies = 0;
    }
    fixed way = loose[i].turn < 2 ? y : -x;
    if (loose[i].turn & 1)
        way += loose[i].turn == 1 ? -x : -y;
    loose[i].way += way - (way >> 2);
    NGActorSetFrame(loose[i].actor, (u8)(loose[i].turn << 2 | ((loose[i].way >> 18) & 3)));
    return 1;
}

/* In the next frames, so that one need not look every time */
static u8 will_be_close(const Fighter *f) {
    if (f->state == ST_GONE || f->state == ST_LIE)
        return 0;
    for (u8 i = 0; i < count; i++) {
        if (Distance(where(i), (s16)FIX_INT(f->x)) < 70 &&
            Distance((s16)FIX_INT(loose[i].body->pos.y), (s16)FIX_INT(f->y)) < 24)
            return 1;
    }
    return 0;
}

static void take_away(NGBodyHandle feet) {
    NGPhysBodySetPos(feet, NOWHERE, 0);
    NGPhysBodySetVel(feet, 0, 0);
}

/* Who could kick one of them? Where nobody could, there are no feet either, and nothing to do */
static void find_feet(const Passer *passer) {
    hero_is_close = will_be_close(&hero.f);
    if (!hero_is_close)
        take_away(hero_feet);
    u8 found = passer && !passer->wait;
    for (u8 i = 0; i < FOES && found < 2; i++) {
        if (will_be_close(&foes[i].f))
            found = (u8)(i + 2);
    }
    if (found != other)
        take_away(other_feet);
    other = found;
}

/* `h` is how high he is. Somebody who jumps goes over them */
static void move_feet(NGBodyHandle feet, fixed x, fixed y, fixed h) {
    if (h)
        take_away(feet);
    else if (feet->pos.x == NOWHERE) /* He was not there before, so this is no kick */
        NGPhysBodySetPos(feet, x, y);
    else
        NGPhysBodyMoveTo(feet, x, y);
}

static void go_ahead(u8 i) {
    NGActorSetVisible(loose[i].actor, WorldIsNear(where(i)));
    if (where(i) > view.left - 100 || view.left < 40)
        return;
    for (u8 k = 0; k < LOOSE_PLACES; k++) {
        if (list[i].places[k].x > view.right + 40) {
            put(i, list[i].places[k].x, list[i].places[k].y);
            return;
        }
    }
}

void LooseUpdate(fixed push_x, fixed push_y, const Passer *passer) {
    /* Everything stands still for a moment after a heavy hit, or half of the time */
    if (game.freeze || (game.slow & 1))
        return;
    u8 turn = game.frame & 7;
    if (shaking && (turn & 3) == 3)
        shake_next();
    if (turn < count)
        go_ahead(turn);
    else if (turn == 7)
        find_feet(passer);
    if (!(push_x | push_y) && !busy && !hero_is_close && !other)
        return;

    if (hero_is_close)
        move_feet(hero_feet, hero.f.x, hero.f.y, hero.f.h);
    if (other == 1)
        move_feet(other_feet, passer->x, FIX(passer->y), 0);
    else if (other)
        move_feet(other_feet, foes[other - 2].f.x, foes[other - 2].f.y, foes[other - 2].f.h);
    /* In a fight there may be no time for this. Nobody sees that a can rests for a moment */
    if (NGEngineLinesLeft() < ENOUGH_LINES && ++waited < 4)
        return;
    waited = 0;
    NGPhysWorldSetGravity(ground, push_x, push_y);
    NGPhysWorldUpdate(ground, on_touch, NULL);
    busy = 0;
    for (u8 i = 0; i < count; i++)
        busy |= roll(i);
}
