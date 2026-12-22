/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#include <pool.h>
#include <ng_hardware.h>
#include <ng_string.h>

#include "sdk_internal.h"

/* In front of each entity. Walking the pool only has to add and test, there is no
 * index to compute. */
typedef struct {
    u8 alive;
    u8 index;
} Slot;

static inline Slot *slot_of(const void *entity) {
    return (Slot *)(void *)((u8 *)(uintptr_t)entity - sizeof(Slot));
}

static inline Slot *next_slot(const NGPool *pool, const Slot *slot) {
    return (Slot *)(void *)((u8 *)(uintptr_t)slot + pool->step);
}

static void add_slots(NGPool *pool, u8 count) {
    while (count--) {
        Slot *slot = (Slot *)(void *)pool->end;
        slot->alive = 0;
        slot->index = pool->capacity++;
        pool->end += pool->step;
    }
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
    pool->step = (u16)(((cfg->stride + 1u) & ~1u) + sizeof(Slot));
    pool->capacity = 0; /* Nothing to spawn until there is memory */
    pool->count = 0;
    pool->actors = 0;

    pool->data = (u8 *)NGArenaAlloc(cfg->arena, NGMulu16(pool->step, cfg->capacity));
    pool->end = pool->data;
    if (!pool->data)
        return 0;

    if (!cfg->asset) {
        add_slots(pool, cfg->capacity);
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
        add_slots(pool, 1);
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

    Slot *slot = (Slot *)(void *)pool->data;
    while (slot->alive)
        slot = next_slot(pool, slot);

    /* Clear to a known state, then restore the actor binding so callers
     * never have to remember to reattach it. */
    void *entity = slot + 1;
    memset(entity, 0, pool->stride);
    if (pool->actors) {
        *(NGActorHandle *)entity = pool->actors[slot->index];
        NGActorSetVisible(pool->actors[slot->index], 1);
    }
    slot->alive = 1;
    pool->count++;
    return entity;
}

static void retire(NGPool *pool, Slot *slot) {
    if (pool->actors)
        NGActorSetVisible(pool->actors[slot->index], 0);
    slot->alive = 0;
    pool->count--;
}

void NGPoolRetire(NGPool *pool, void *entity) {
    if (!pool || !entity)
        return;
    Slot *slot = slot_of(entity);
    if ((u8 *)slot < pool->data || (u8 *)slot >= pool->end || !slot->alive)
        return;
    retire(pool, slot);
}

void NGPoolRetireAll(NGPool *pool) {
    if (!pool)
        return;
    for (Slot *slot = (Slot *)(void *)pool->data; pool->count; slot = next_slot(pool, slot)) {
        if (slot->alive)
            retire(pool, slot);
    }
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

/* The first live entity from a slot on */
static inline void *find_alive(const NGPool *pool, const u8 *slot) {
    const u8 *end = pool->end;
    u16 step = pool->step;
    for (; slot < end; slot += step) {
        if (((const Slot *)(const void *)slot)->alive)
            return (u8 *)(uintptr_t)slot + sizeof(Slot);
    }
    return 0;
}

void *NGPoolFirst(const NGPool *pool) {
    if (!pool || pool->count == 0)
        return 0;
    return find_alive(pool, pool->data);
}

void *NGPoolNext(const NGPool *pool, const void *entity) {
    if (!pool || !entity)
        return 0;
    return find_alive(pool, (const u8 *)entity - sizeof(Slot) + pool->step);
}
