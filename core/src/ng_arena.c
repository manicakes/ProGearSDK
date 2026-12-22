/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#include <ng_arena.h>
#include <ng_log.h>

#if defined(__m68k__) && !defined(__CPPCHECK__)
extern u8 __ram_free_start[];
extern u8 __ram_free_end[];
#else
static u8 host_ram_pool[NG_ARENA_PERSISTENT_SIZE + NG_ARENA_STATE_SIZE + NG_ARENA_FRAME_SIZE];
#endif

NGArena ng_arena_persistent;
NGArena ng_arena_state;
NGArena ng_arena_frame;

static u32 arena_total_free;
static u32 reserved; /* bytes in front of the arenas */

void NGArenaInit(NGArena *arena, void *buffer, u32 size) {
    arena->base = (u8 *)buffer;
    arena->current = arena->base;
    arena->end = arena->base + size;
}

void *NGArenaAlloc(NGArena *arena, u32 size) {
    if (!arena || !arena->base) {
        return 0;
    }
    unsigned long addr = (unsigned long)arena->current;
    u8 *aligned = (u8 *)((addr + 3UL) & ~3UL); /* 4-byte alignment for m68k */
    if (aligned < arena->current || aligned > arena->end) {
        return 0;
    }
    if (size > (u32)(arena->end - aligned)) {
        NG_LOG("arena full: %lu bytes wanted, %lu of %lu left", size, (u32)(arena->end - aligned),
               (u32)(arena->end - arena->base));
        return 0;
    }

    arena->current = aligned + size;
    return aligned;
}

void NGArenaReset(NGArena *arena) {
    arena->current = arena->base;
}

NGArenaMark NGArenaSave(NGArena *arena) {
    return arena->current;
}

void NGArenaRestore(NGArena *arena, NGArenaMark mark) {
    arena->current = mark;
}

u32 NGArenaUsed(NGArena *arena) {
    return (u32)(arena->current - arena->base);
}

u32 NGArenaRemaining(NGArena *arena) {
    return (u32)(arena->end - arena->current);
}

void NGArenaSystemInitPool(void *pool, u32 pool_size, u32 persistent_size, u32 frame_size) {
    u8 *base = (u8 *)pool;

    /* Align base up to 4 bytes */
    unsigned long addr = (unsigned long)base;
    unsigned long aligned_addr = (addr + 3UL) & ~3UL;
    u32 pad = (u32)(aligned_addr - addr);
    if (pad >= pool_size) {
        pool_size = 0;
    } else {
        base = (u8 *)aligned_addr;
        pool_size -= pad;
    }

    /* Round partition sizes to 4-byte boundaries and clamp safely */
    persistent_size = (persistent_size + 3u) & ~3u;
    frame_size = (frame_size + 3u) & ~3u;

    if (persistent_size > pool_size) {
        persistent_size = pool_size & ~3u;
    }
    u32 after_persistent = pool_size - persistent_size;
    if (frame_size > after_persistent) {
        frame_size = after_persistent & ~3u;
    }
    u32 state_size = after_persistent - frame_size;

    arena_total_free = pool_size;
    NGArenaInit(&ng_arena_persistent, base, persistent_size);
    NGArenaInit(&ng_arena_frame, base + persistent_size, frame_size);
    NGArenaInit(&ng_arena_state, base + persistent_size + frame_size, state_size);
}

/* All RAM that the program does not use itself */
static u8 *free_ram(u32 *size) {
#if defined(__m68k__) && !defined(__CPPCHECK__)
    unsigned long start = ((unsigned long)&__ram_free_start[0] + 3UL) & ~3UL;
    unsigned long end = (unsigned long)&__ram_free_end[0];
    *size = (end > start) ? (u32)(end - start) : 0;
    return (u8 *)start;
#else
    *size = (u32)sizeof(host_ram_pool);
    return host_ram_pool;
#endif
}

void NGArenaSystemConfigure(u32 persistent_size, u32 frame_size) {
    u32 size;
    u8 *ram = free_ram(&size);
    NGArenaSystemInitPool(ram + reserved, size - reserved, persistent_size, frame_size);
}

void *NGArenaSystemReserve(u32 size) {
    u32 total;
    u8 *ram = free_ram(&total);
    size = (size + 3u) & ~3u;
    if (size > total - reserved) {
        NG_LOG("not enough RAM: %lu bytes wanted, %lu left", size, total - reserved);
        return 0;
    }
    u32 *out = (u32 *)(void *)(ram + reserved);
    reserved += size;
    for (u32 i = 0; i < size / 4; i++)
        out[i] = 0;
    return out;
}

void NGArenaSystemRelease(void) {
    reserved = 0;
}

void NGArenaSystemInit(void) {
    NGArenaSystemConfigure(NG_ARENA_PERSISTENT_SIZE, NG_ARENA_FRAME_SIZE);
}

u32 NGArenaSystemTotalFree(void) {
    return arena_total_free;
}
