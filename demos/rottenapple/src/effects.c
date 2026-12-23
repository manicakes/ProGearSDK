/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* Impacts are actors from pools. Sparks, stars and scrap have no actor, they go straight
 * into the sprite batch. */

#include "effects.h"
#include "world.h"

typedef struct {
    NGActorHandle actor;
} Puff;

static NGPool hits, waves, dusts;
static const u32 *bit_tiles;

static void init_pool(NGPool *pool, const NGVisualAsset *asset, u8 capacity, NGAnchor anchor) {
    NGPoolConfig config = {
        .arena = &ng_arena_state,
        .stride = sizeof(Puff),
        .capacity = capacity,
        .asset = asset,
        .z = Z_EFFECT,
        .anchor = anchor,
    };
    NGPoolInit(pool, &config);
}

static Puff *spawn(NGPool *pool, fixed x, fixed y, u8 anim) {
    Puff *p = NGPoolSpawn(pool);
    if (!p) {
        /* The oldest one makes room */
        NGPoolRetire(pool, NGPoolFirst(pool));
        p = NGPoolSpawn(pool);
        if (!p)
            return p;
    }
    NGActorSetPos(p->actor, x, y);
    NGActorSetAnim(p->actor, anim);
    NGActorAnimRestart(p->actor);
    return p;
}

void EffectHit(fixed x, fixed y, fixed h, u8 kind) {
    Puff *p = spawn(&hits, x, y - h, kind);
    if (p)
        NGActorSetHFlip(p->actor, Random() & 1);
    if (kind != SPARK_LIGHT)
        EffectBits(x, y, h, 7, kind == SPARK_PARRY ? BIT_COLD : BIT_HOT);
}

void EffectWave(fixed x, fixed y) {
    Puff *p = spawn(&waves, x, y + FIX(9), 0);
    if (p)
        NGActorSetZ(p->actor, (u8)(NGSceneGroundZ(FIX_INT(y)) - 4));
}

void EffectDust(fixed x, fixed y) {
    Puff *p = spawn(&dusts, x, y + FIX(3), 0);
    if (p)
        NGActorSetZ(p->actor, (u8)(NGSceneGroundZ(FIX_INT(y)) + 2));
}

/* === Bits: 12.4 fixed point, on the screen === */

#define BITS 20

typedef struct {
    s16 x, y, vx, vy;
    u8 life;
    u8 tile;
} Bit;

static Bit bits[BITS];
static u8 next_bit;

static Bit *add_bit(void) {
    Bit *b = &bits[next_bit];
    if (++next_bit == BITS)
        next_bit = 0;
    return b;
}

void EffectBits(fixed x, fixed y, fixed h, u8 count, u8 tile) {
    s16 sx, sy;
    NGCameraWorldToScreen(x, y - h, &sx, &sy);
    sx = (s16)(sx << 4);
    sy = (s16)(sy << 4);
    while (count--) {
        Bit *b = add_bit();
        u16 random = Random();
        angle_t angle = (angle_t)random;
        s16 speed = (s16)(16 + ((random >> 8) & 31) + ((random >> 13) << 1));
        b->x = sx;
        b->y = sy;
        b->vx = (s16)(NGMuls16((s16)(NGCos(angle) >> 8), speed) >> 8);
        b->vy = (s16)((NGMuls16((s16)(NGSin(angle) >> 8), speed) >> 8) - 24);
        b->life = (u8)(12 + (Random() & 15));
        b->tile = (tile == BIT_SCRAP) ? (u8)(BIT_SCRAP + (count & 1)) : tile;
    }
}

static void update_bits(void) {
    for (u8 i = 0; i < BITS; i++) {
        Bit *b = &bits[i];
        if (!b->life)
            continue;
        b->life--;
        b->x = (s16)(b->x + b->vx);
        b->y = (s16)(b->y + b->vy);
        b->vy = (s16)(b->vy + 4);
        u8 tile = b->tile;
        if (tile == BIT_HOT && b->life < 9)
            tile = b->life < 5 ? 2 : 1;
        else if (tile == BIT_COLD && b->life < 8)
            tile = 4;
        NGSpriteBatchPush((s16)((b->x >> 4) - 8), (s16)((b->y >> 4) - 8), bit_tiles[tile],
                          NGPAL_SPARKS);
    }
}

/* === Around heads === */

void EffectStars(fixed x, fixed y, s16 height) {
    s16 sx, sy;
    NGCameraWorldToScreen(x, y - FIX(height), &sx, &sy);
    for (u8 i = 0; i < 3; i++) {
        angle_t a = (angle_t)(game.frame * 5 + i * 85);
        s16 dx = (s16)((NGCos(a) * 20) >> 16), dy = (s16)((NGSin(a) * 5) >> 16);
        NGSpriteBatchPush((s16)(sx + dx - 8), (s16)(sy + dy - 8), bit_tiles[BIT_STAR],
                          NGPAL_SPARKS);
    }
}

#define WARNING_FRAMES 22

static struct {
    fixed x, y;
    u8 frames;
    u8 danger;
} warning;

void EffectWarning(fixed x, fixed y, s16 height, u8 danger) {
    warning.x = x;
    warning.y = y - FIX(height);
    warning.frames = WARNING_FRAMES;
    warning.danger = danger;
}

static void update_warning(void) {
    if (!warning.frames)
        return;
    warning.frames--;
    s16 x, y;
    NGCameraWorldToScreen(warning.x, warning.y, &x, &y);
    x = (s16)(x - 8);
    if (warning.danger) {
        /* The exclamation mark of the large letters */
        if (!(warning.frames & 2)) {
            const u32 *tiles = NGVisualAsset_letters.tilemap + ('!' - ' ') * 2;
            NGSpriteBatchPush(x, (s16)(y - 34), tiles[0], NGPAL_LETTERS);
            NGSpriteBatchPush(x, (s16)(y - 18), tiles[1], NGPAL_LETTERS);
        }
    } else if (warning.frames > WARNING_FRAMES - 12) {
        u8 step = (u8)((WARNING_FRAMES - warning.frames) >> 2);
        NGSpriteBatchPush(x, (s16)(y - 12), bit_tiles[BIT_GLINT + step], NGPAL_SPARKS);
    }
}

/* === All of it === */

static void update_pool(NGPool *pool) {
    NG_POOL_FOREACH(Puff, p, pool) {
        if (NGActorAnimDone(p->actor))
            NGPoolRetire(pool, p);
    }
}

void EffectsInit(void) {
    init_pool(&hits, &NGVisualAsset_hits, 3, NG_ANCHOR_CENTER);
    init_pool(&waves, &NGVisualAsset_wave, 2, NG_ANCHOR_BOTTOM);
    init_pool(&dusts, &NGVisualAsset_dust, 3, NG_ANCHOR_BOTTOM);
    for (u8 i = 0; i < BITS; i++)
        bits[i].life = 0;
    warning.frames = 0;
    bit_tiles = NGVisualAsset_sparks.tilemap;
}

void EffectsUpdate(void) {
    update_pool(&hits);
    update_pool(&waves);
    update_pool(&dusts);
    update_bits();
    update_warning();
}
