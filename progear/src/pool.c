/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#include <pool.h>
#include <ng_hardware.h>
#include <ng_string.h>

#include "sdk_internal.h"

/* Liveness is a bitmap rather than a per-slot flag: iteration can then skip a
 * whole word of dead slots at a time, which matters for pools that are mostly
 * empty most of the time - the usual case for bullets and effects. */
static u8 slot_alive(const NGPool *pool, u8 index) {
    return (pool->alive[index >> 5] >> (index & 31)) & 1u;
}

static void slot_set(NGPool *pool, u8 index) {
    pool->alive[index >> 5] |= (u32)1u << (index & 31);
}

static void slot_clear(NGPool *pool, u8 index) {
    pool->alive[index >> 5] &= ~((u32)1u << (index & 31));
}

static inline void *slot_data(const NGPool *pool, u8 index) {
    return pool->data + (u16)((u16)index * pool->stride);
}

/* Compute slot index from entity pointer without software 32-bit division:
 * for stride in [2..1024] and index in [0..63], ((offset * inv_stride) >> 16)
 * is mathematically exact and compiles to a single 68000 MULU.W + SWAP. */
static inline u8 slot_index(const NGPool *pool, const void *entity) {
    u16 offset = (u16)((const u8 *)entity - pool->data);
    if (pool->stride == 1)
        return (u8)offset;
    return (u8)(((u32)offset * (u32)pool->inv_stride) >> 16);
}

/* Find the first live slot at or after start_idx, skipping empty 32-bit bitmap
 * words in a single branch. Returns pool->capacity if no live slot remains. */
static u8 find_next_alive(const NGPool *pool, u8 start_idx) {
    u8 cap = pool->capacity;
    if (start_idx >= cap)
        return cap;

    u8 word_idx = (u8)(start_idx >> 5);
    u8 bit = (u8)(start_idx & 31);
    u8 num_words = (u8)((cap + 31) >> 5);

    while (word_idx < num_words) {
        u32 word = pool->alive[word_idx] >> bit;
        if (word != 0) {
            u8 idx = (u8)((word_idx << 5) + bit);
            while ((word & 1u) == 0) {
                word >>= 1;
                idx++;
            }
            return (idx < cap) ? idx : cap;
        }
        word_idx++;
        bit = 0;
    }
    return cap;
}

u8 NGPoolInit(NGPool *pool, const NGPoolConfig *cfg) {
    if (!pool || !cfg || !cfg->arena || cfg->stride == 0 || cfg->capacity == 0)
        return 0;
    if (cfg->capacity > NG_POOL_MAX_CAPACITY)
        return 0;
    /* The actor handle is written into the entity's first field, so a stride
     * smaller than that would corrupt whatever follows. */
    if (cfg->asset && cfg->stride < sizeof(NGActorHandle))
        return 0;

    if (cfg->stride > 1024)
        return 0;

    pool->stride = cfg->stride;
    if (cfg->stride == 1) {
        pool->inv_stride = 0;
    } else {
        /* One-time setup division (16-bit dividend <= 66559): use hardware DIVU.W
         * via u32 constant expression or single init compute */
        u32 num = 65536u + (u32)cfg->stride - 1u;
        u16 q, r;
        NG_DIVU16(num, cfg->stride, q, r);
        (void)r;
        pool->inv_stride = q;
    }
    pool->capacity = 0; /* Nothing to spawn until there is memory */
    pool->count = 0;
    pool->actors = 0;
    for (u8 i = 0; i < (NG_POOL_MAX_CAPACITY + 31) / 32; i++) {
        pool->alive[i] = 0;
    }

    pool->data = (u8 *)NGArenaAlloc(cfg->arena, (u32)cfg->stride * cfg->capacity);
    if (!pool->data)
        return 0;

    if (!cfg->asset) {
        pool->capacity = cfg->capacity;
        return 1;
    }

    pool->actors = (NGActorHandle *)NGArenaAlloc(cfg->arena, sizeof(NGActorHandle) * cfg->capacity);
    if (!pool->actors)
        return 0;

    /* Create every actor up front and leave it in the scene, hidden. Spawning
     * is then a visibility change: no actor allocation, and no shifting of
     * sprite indices that would force neighbouring graphics to redraw. */
    for (u8 i = 0; i < cfg->capacity; i++) {
        NGActorHandle a = NGActorCreate(cfg->asset);
        if (a == NG_ACTOR_INVALID)
            return 0; /* Keep what we got */
        pool->actors[i] = a;
        pool->capacity = (u8)(i + 1);
        NGActorSetAnchor(a, cfg->anchor);
        NGActorSetDepthFromY(a, cfg->depth_from_y);
        NGActorAddToScene(a, 0, 0, cfg->z);
        NGActorSetVisible(a, 0);
    }
    return 1;
}

void *NGPoolSpawn(NGPool *pool) {
    if (!pool || pool->count >= pool->capacity)
        return 0;

    for (u8 i = 0; i < pool->capacity; i++) {
        if (slot_alive(pool, i))
            continue;

        void *entity = slot_data(pool, i);

        /* Clear to a known state, then restore the actor binding so callers
         * never have to remember to reattach it. */
        memset(entity, 0, pool->stride);
        if (pool->actors) {
            *(NGActorHandle *)entity = pool->actors[i];
            NGActorSetVisible(pool->actors[i], 1);
        }

        slot_set(pool, i);
        pool->count++;
        return entity;
    }
    return 0;
}

void NGPoolRetire(NGPool *pool, void *entity) {
    if (!pool || !entity)
        return;

    u8 i = slot_index(pool, entity);
    if (i >= pool->capacity || !slot_alive(pool, i))
        return;

    if (pool->actors && pool->actors[i] != NG_ACTOR_INVALID) {
        NGActorSetVisible(pool->actors[i], 0);
    }
    slot_clear(pool, i);
    pool->count--;
}

void NGPoolRetireAll(NGPool *pool) {
    if (!pool)
        return;
    for (u8 i = 0; i < pool->capacity; i++) {
        if (!slot_alive(pool, i))
            continue;
        if (pool->actors && pool->actors[i] != NG_ACTOR_INVALID) {
            NGActorSetVisible(pool->actors[i], 0);
        }
        slot_clear(pool, i);
    }
    pool->count = 0;
}

u8 NGPoolCount(const NGPool *pool) {
    return pool ? pool->count : 0;
}

u8 NGPoolCapacity(const NGPool *pool) {
    return pool ? pool->capacity : 0;
}

u8 NGPoolIsFull(const NGPool *pool) {
    return (pool && pool->count >= pool->capacity) ? 1 : 0;
}

void *NGPoolFirst(const NGPool *pool) {
    if (!pool || pool->count == 0)
        return 0;
    u8 i = find_next_alive(pool, 0);
    return (i < pool->capacity) ? slot_data(pool, i) : 0;
}

void *NGPoolNext(const NGPool *pool, const void *entity) {
    if (!pool || !entity || pool->count == 0)
        return 0;
    u8 i = find_next_alive(pool, (u8)(slot_index(pool, entity) + 1));
    return (i < pool->capacity) ? slot_data(pool, i) : 0;
}
