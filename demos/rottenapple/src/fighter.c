/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* Lou and the gang have the same structure, and so the same rules: this moves, drops and
 * lights them. */

#include "fighter.h"
#include "effects.h"
#include "world.h"

#define GRAVITY FIX(0.36)

const Body bodies[KINDS] = {
    [KIND_LOU] = {&NGVisualAsset_lou,
                  lou_points,
                  {&lou_material, &lou_material},
                  104,
                  160,
                  256,
                  15,
                  100,
                  1,
                  120,
                  100},
    [KIND_RAZOR] = {&NGVisualAsset_razor,
                    razor_points,
                    {&razor_material, &razor2_material},
                    104,
                    160,
                    249,
                    15,
                    98,
                    1,
                    56,
                    46},
    [KIND_SLICK] = {&NGVisualAsset_slick,
                    slick_points,
                    {&slick_material, &slick2_material},
                    104,
                    160,
                    249,
                    15,
                    98,
                    1,
                    46,
                    38},
    [KIND_TANK] = {&NGVisualAsset_tank,
                   tank_points,
                   {&tank_material, &tank2_material},
                   112,
                   176,
                   278,
                   20,
                   108,
                   2,
                   112,
                   76},
    [KIND_LORD] = {&NGVisualAsset_lord,
                   lord_points,
                   {&lord_material, &lord_material},
                   192,
                   304,
                   405,
                   30,
                   160,
                   3,
                   460,
                   130},
};

void FighterCreate(Fighter *f, u8 palette) {
    f->palette = palette;
    f->actor = NG_ACTOR_INVALID;
    f->shadow = NGActorCreate(&NGVisualAsset_shadow);
    NGActorSetAnchorPixels(f->shadow, 48, 8);
    NGActorAddToScene(f->shadow, 0, 0, Z_SHADOW);
    NGActorSetVisible(f->shadow, 0);
    f->state = ST_GONE;
    f->visible = 0;
    NGLightingExcludePalette(palette);
}

void FighterDress(Fighter *f, Kind kind, u8 variant) {
    const Body *b = &bodies[kind];
    f->kind = (u8)kind;
    f->body = b;
    f->actor = NGActorCreate(b->asset);
    NGActorSetAnchorPixels(f->actor, b->origin_x, b->origin_y);
    NGActorAddToScene(f->actor, FIX(-300), FIX(-300), 100);
    NGActorSetPalette(f->actor, f->palette);
    NGActorSetFrame(f->actor, 0);
    NGActorSetFrame(f->shadow, b->shadow);
    NGDynLightPrepMaterial(b->materials[variant], &f->light);
    f->h = f->vx = f->vy = f->vh = 0;
    f->life = (s16)b->life;
    f->posture = 0;
    f->flash = f->safe = 0;
    f->left = 0;
    f->in_front = 0;
    f->frame = 0;
    f->visible = 1;
    FighterSetState(f, ST_STAND);
    FighterUpdateLight(f);
}

void FighterUndress(Fighter *f) {
    if (f->actor != NG_ACTOR_INVALID)
        NGActorDestroy(f->actor);
    f->actor = NG_ACTOR_INVALID;
    f->state = ST_GONE;
    f->visible = 0;
    NGActorSetVisible(f->shadow, 0);
}

void FighterSetState(Fighter *f, State state) {
    f->state = (u8)state;
    f->step = f->ticks = 0;
    f->timer = 0;
    f->landed = 0;
}

void FighterShow(Fighter *f, u8 frame) {
    f->frame = frame;
}

u8 FighterAnimate(Fighter *f, u8 first, u8 count, u8 ticks) {
    u8 around = 0;
    if (++f->ticks >= ticks) {
        f->ticks = 0;
        if (++f->step >= count) {
            f->step = 0;
            around = 1;
        }
    }
    f->frame = (u8)(first + f->step);
    return around;
}

/* === Attacks === */

void FighterAttack(Fighter *f, const Attack *attack) {
    FighterSetState(f, ST_ATTACK);
    f->attack = attack;
    f->frame = attack->frame;
    f->vx = f->vy = 0;
}

u8 FighterIsHitting(const Fighter *f) {
    return f->step >= f->attack->hit_from && f->step <= f->attack->hit_to;
}

u8 FighterUpdateAttack(Fighter *f) {
    const Attack *a = f->attack;
    if (++f->ticks >= a->ticks[f->step]) {
        f->ticks = 0;
        if (++f->step >= a->steps) {
            f->h = 0;
            return 1;
        }
        if (f->step == a->hit_from)
            NGSfxPlayPan(a->swing_sound, WorldPan(f->x));
    }
    f->frame = (u8)(a->frame + f->step);
    if (FighterIsHitting(f)) {
        f->x += Ahead(f, (fixed)a->speed << 12);
        if (a->flags & ATK_HOP)
            f->h = FIX(9);
    } else {
        f->h = 0;
    }
    return 0;
}

u8 AttackReaches(const Attack *a, const Fighter *from, const Fighter *to) {
    s16 dy = (s16)(FighterY(to) - FighterY(from));
    if (dy > a->depth || dy < -a->depth)
        return 0;
    s16 dx = (s16)(FighterX(to) - FighterX(from));
    if (from->left)
        dx = (s16)-dx;
    if ((a->flags & ATK_AROUND) && dx < 0)
        dx = (s16)-dx;
    u8 half = to->body->half_width;
    if (dx < a->near - half || dx > a->far + half)
        return 0;
    if (to->state == ST_LIE)
        return a->flags & ATK_DOWN;
    s16 feet = (s16)(FIX_INT(to->h) - FIX_INT(from->h));
    return feet <= a->high && feet + to->body->tall >= a->low;
}

/* === Falling === */

void FighterLaunch(Fighter *f, fixed vx, fixed vh) {
    FighterSetState(f, ST_FALL);
    f->vx = vx;
    f->vy = 0;
    f->vh = vh;
    f->bounces = 0;
    f->in_front = 0;
}

u8 FighterUpdateFall(Fighter *f) {
    f->x += f->vx;
    f->h += f->vh;
    f->vh -= GRAVITY;
    /* Until the lowest point of the picture is on the ground */
    fixed ground = FIX(f->body->points[f->frame].low);
    if (ground > 0)
        ground = 0;
    if (f->h > ground || f->vh > 0)
        return 0;
    f->h = ground;
    if (!f->bounces && f->vh < FIX(-3)) {
        /* Once up again, and lower */
        f->bounces = 1;
        f->vh = (-f->vh * 3) >> 3;
        f->vx >>= 1;
        EffectDust(f->x, f->y);
        if (f->kind == KIND_LORD) {
            WorldShake(4, 16);
            EffectWave(f->x, f->y);
            NGSfxPlayPriority(NGSFX_SLAM, NG_PAN_CENTER, NG_SFX_PRIORITY_MAX);
        } else {
            NGSfxPlayPan(NGSFX_SMACK, WorldPan(f->x));
        }
        return 0;
    }
    f->vx = f->vh = 0;
    return 1;
}

/* === Picture === */

/* The boss carries a sign with text. These frames exist a second time for looking to
 * the left, or it would be mirrored */
#define SIGN_FRAMES 25 /* The first ones: standing, walking and attacks */
#define SIGN_LEFT   FOE_FRAMES

static u8 picture_of(const Fighter *f) {
    if (f->kind != KIND_LORD || !f->left)
        return f->frame;
    if (f->frame < SIGN_FRAMES)
        return (u8)(f->frame + SIGN_LEFT);
    if (f->frame >= FOE_TAUNT)
        return (u8)(f->frame - FOE_TAUNT + SIGN_LEFT + SIGN_FRAMES);
    return f->frame;
}

void FighterDraw(Fighter *f) {
    if (f->state == ST_GONE)
        return;
    NGActorSetVisible(f->actor, f->visible);
    NGActorSetFrame(f->actor, picture_of(f));
    NGActorSetHFlip(f->actor, f->left);
    NGActorSetPos(f->actor, f->x, f->y - f->h);
    u8 z = DepthOf(FighterY(f));
    NGActorSetZ(f->actor, (u8)(z + f->in_front));

    NGActorSetVisible(f->shadow, f->visible);
    NGActorSetPos(f->shadow, f->x, f->y + FIX(1));
}

void FighterUpdateLight(Fighter *f) {
    if (f->state == ST_GONE)
        return;
    NGColor *colors = NGPalQueueAlloc(f->palette);
    if (!colors)
        return;
    if (f->flash && --f->flash) {
        for (u8 i = 2; i < 16; i++)
            colors[i] = NG_RGB(31, 30, 26);
        colors[1] = NG_RGB(24, 10, 8);
    } else {
        s16 y = (s16)(FIX_INT(f->y - f->h) - (f->body->tall >> 1));
        NGDynLightComputePreppedFlipped(&world_light, &f->light, FighterX(f), y, f->left, 0,
                                        colors);
    }
    colors[0] = NG_COLOR_REFERENCE;
}
