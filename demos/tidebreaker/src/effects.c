/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* What flies and burns. Large effects are actors from pools. Sparks have no actor, they
 * go straight into the sprite batch. */

#include "effects.h"
#include "world.h"

typedef struct {
    NGActorHandle actor;
    fixed x, y, vx, vy;
} Puff;

static NGPool explosions, rings, smokes, splashes;

static void init_pool(NGPool *pool, const NGVisualAsset *asset, u8 capacity, u8 z) {
    NGPoolConfig config = {
        .arena = &ng_arena_state,
        .stride = sizeof(Puff),
        .capacity = capacity,
        .asset = asset,
        .z = z,
        .anchor = NG_ANCHOR_CENTER,
    };
    NGPoolInit(pool, &config);
}

/* === Sparks: 12.4 fixed point, on the screen === */

#define SPARKS 24

typedef struct {
    s16 x, y, vx, vy;
    u8 life;
    u8 tile; /* Of the three or two sizes */
    u8 falls;
} Spark;

static Spark sparks[SPARKS];
static u8 next_spark;
static const u32 *spark_tiles;

static Spark *add_spark(void) {
    Spark *s = &sparks[next_spark];
    if (++next_spark == SPARKS)
        next_spark = 0;
    return s;
}

void EffectSparks(fixed x, fixed y, u8 count, SparkKind kind) {
    s16 sx, sy;
    WorldToScreen(FIX_INT(x), FIX_INT(y), &sx, &sy);
    while (count--) {
        Spark *s = add_spark();
        angle_t angle = (angle_t)Random();
        s16 speed = RandomBetween(16, 64);
        s->x = (s16)(sx << 4);
        s->y = (s16)(sy << 4);
        s->vx = (s16)(NGMuls16((s16)(NGCos(angle) >> 8), speed) >> 8);
        s->vy = (s16)((NGMuls16((s16)(NGSin(angle) >> 8), speed) >> 8) - 12);
        s->life = (u8)RandomBetween(12, 26);
        s->tile = (kind == SPARK_ICE) ? 3 : 0;
        s->falls = 3;
    }
}

void EffectGather(fixed x, fixed y, SparkKind kind) {
    s16 sx, sy;
    WorldToScreen(FIX_INT(x), FIX_INT(y), &sx, &sy);
    Spark *s = add_spark();
    angle_t angle = (angle_t)Random();
    s16 dx = (s16)(NGCos(angle) >> 11), dy = (s16)(NGSin(angle) >> 11); /* 32 pixels */
    s->x = (s16)((sx + dx) << 4);
    s->y = (s16)((sy + dy) << 4);
    s->vx = (s16)-dx;
    s->vy = (s16)-dy;
    s->life = 15;
    s->tile = (kind == SPARK_ICE) ? 3 : 0;
    s->falls = 0;
}

static void update_sparks(void) {
    for (u8 i = 0; i < SPARKS; i++) {
        Spark *s = &sparks[i];
        if (!s->life)
            continue;
        s->life--;
        s->x = (s16)(s->x + s->vx);
        s->y = (s16)(s->y + s->vy);
        s->vy = (s16)(s->vy + s->falls);
        u8 tile = s->tile;
        if (s->life < 8)
            tile = (tile == 0 && s->life < 4) ? 2 : (u8)(tile + 1);
        NGSpriteBatchPush((s16)((s->x >> 4) - 8), (s16)((s->y >> 4) - 8), spark_tiles[tile],
                          NGPAL_FIRE);
    }
}

/* === Actors === */

static Puff *spawn(NGPool *pool, fixed x, fixed y, u16 scale) {
    Puff *p = NGPoolSpawn(pool);
    if (!p) {
        /* The oldest one makes room */
        p = NGPoolFirst(pool);
        NGPoolRetire(pool, p);
        p = NGPoolSpawn(pool);
        if (!p)
            return p;
    }
    p->x = x;
    p->y = y;
    p->vx = 0;
    p->vy = 0;
    NGActorSetPos(p->actor, x, y);
    NGActorSetScale(p->actor, scale, scale);
    NGActorSetAnim(p->actor, 0);
    NGActorAnimRestart(p->actor);
    return p;
}

void EffectExplosion(fixed x, fixed y, u16 scale) {
    Puff *p = spawn(&explosions, x, y, scale);
    if (!p)
        return;
    p->vx = FIX(-0.6);
    p->vy = FIX(-0.3);
    NGActorSetHFlip(p->actor, Random() & 1);
}

void EffectRing(fixed x, fixed y) {
    spawn(&rings, x, y, NG_GRAPHIC_SCALE_ONE);
}

void EffectSmoke(fixed x, fixed y) {
    Puff *p = spawn(&smokes, x, y, NG_GRAPHIC_SCALE_ONE);
    if (p) {
        p->vx = FIX(-1.6);
        p->vy = FIX(-0.7);
        NGActorSetFlicker(p->actor, 1);
    }
}

void EffectSplash(fixed x, u16 scale) {
    Puff *p = spawn(&splashes, x, FIX(ROOF_Y + 4), scale);
    if (!p)
        return;
    p->vx = FIX(-1.0);
    /* Behind the train */
    NGActorSetLayer(p->actor, NG_GRAPHIC_LAYER_BACKGROUND);
    NGActorSetAnchor(p->actor, NG_ANCHOR_BOTTOM);
}

static void update_pool(NGPool *pool) {
    NG_POOL_FOREACH(Puff, p, pool) {
        if (NGActorAnimDone(p->actor)) {
            NGPoolRetire(pool, p);
            continue;
        }
        if (p->vx && !(game.frame & 1)) { /* Slow enough for half the steps */
            p->x += p->vx << 1;
            p->y += p->vy << 1;
            NGActorSetPos(p->actor, p->x, p->y);
        }
    }
}

void EffectsInit(void) {
    init_pool(&explosions, &NGVisualAsset_explosion, 5, Z_EXPLOSION);
    init_pool(&rings, &NGVisualAsset_ring, 2, Z_RING);
    init_pool(&smokes, &NGVisualAsset_smoke, 4, Z_SMOKE);
    init_pool(&splashes, &NGVisualAsset_splash, 3, Z_BOSS_NECK + 1);
    for (u8 i = 0; i < SPARKS; i++)
        sparks[i].life = 0;
    spark_tiles = NGVisualAsset_sparks.tilemap;
}

void EffectsUpdate(void) {
    update_pool(&explosions);
    update_pool(&rings);
    update_pool(&smokes);
    update_pool(&splashes);
    update_sparks();
}
