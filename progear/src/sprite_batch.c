/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file sprite_batch.c
 * @brief Fast single-tile sprites for particles and projectiles.
 *
 * Pushes store the register values the sprites need, so drawing copies them.
 */

#include <engine.h>

#include "graphic_internal.h"
#include "sdk_internal.h"

static u16 batch_first; /* Hardware sprites, set by the band layout */

/* The register values of the sprites, in an array for each register. One pointer moves
 * through all of them, because the arrays follow each other. */
enum {
    TILE = 0 * NG_SPRITE_BATCH_MAX, /* The two words of SCB1 */
    ATTRIBUTES = 1 * NG_SPRITE_BATCH_MAX,
    SHRINK = 2 * NG_SPRITE_BATCH_MAX,
    Y = 3 * NG_SPRITE_BATCH_MAX,
    X = 4 * NG_SPRITE_BATCH_MAX,
    LOADED_TILE = 5 * NG_SPRITE_BATCH_MAX, /* What the sprites hold */
    LOADED_ATTRIBUTES = 6 * NG_SPRITE_BATCH_MAX,
    BATCH_WORDS = 7 * NG_SPRITE_BATCH_MAX,
};
static u16 batch[BATCH_WORDS];
static u16 *batch_next = batch; /* Where the next sprite goes, in the first array */
static u16 *batch_limit = batch;

static u8 loaded_count; /* Sprites that were in use since the band was set */
static u8 drawn_count;  /* Sprites on screen */
static u8 told;         /* The palette that lighting was told of last, in this frame */

void _NGSpriteBatchReset(void) {
    batch_next = batch;
    drawn_count = 0;
}

void _NGSpriteBatchSetBand(u16 first, u16 count) {
    batch_first = first;
    batch_next = batch;
    batch_limit = batch + ((count < NG_SPRITE_BATCH_MAX) ? count : NG_SPRITE_BATCH_MAX);
    drawn_count = 0;
    loaded_count = 0;
    /* No tile has these values */
    for (u16 i = LOADED_TILE; i < BATCH_WORDS; i++)
        batch[i] = 0xFFFF;
}

void NGSpriteBatchClear(void) {
    batch_next = batch;
}

u8 NGSpriteBatchCount(void) {
    return (u8)(batch_next - batch);
}

/* Lighting has to know the palettes on screen */
static void __attribute__((noinline)) use_palette(u8 palette) {
    told = palette;
    if (_NGPalIsShadowed(palette))
        return;
    _NGPaletteMaskSet(_ng_lighting_new_palettes, palette);
    _ng_lighting_new = 1;
}

/* Games call this for every bullet and spark. The upper and lower half of a register
 * are written as bytes, because the 68000 needs long to shift them together. */
u8 NGSpriteBatchPushScaled(s16 screen_x, s16 screen_y, u32 scb1_entry, u8 palette, u8 shrink_h,
                           u8 shrink_v) {
    u16 *next = batch_next;
    if (next >= batch_limit || (u16)(screen_x + TILE_SIZE - 1) >= SCREEN_WIDTH + TILE_SIZE - 1)
        return 0;
    next[X] = NGSpriteSCB4(screen_x);
    if ((u16)(screen_y + TILE_SIZE - 1) >= SCREEN_HEIGHT + TILE_SIZE - 1)
        return 0;
    next[Y] = NGSpriteSCB3(screen_y, 1);
    batch_next = next + 1;

    u8 *bytes = (u8 *)&next[SHRINK];
    bytes[0] = shrink_h & 0x0Fu;
    bytes[1] = shrink_v;
    bytes = (u8 *)&next[ATTRIBUTES];
    bytes[0] = palette;
    bytes[1] = (u8)scb1_entry;
    next[TILE] = (u16)(scb1_entry >> 16);
    if (palette != told &&
        (next[TILE] != next[LOADED_TILE] || next[ATTRIBUTES] != next[LOADED_ATTRIBUTES]))
        use_palette(palette);
    return 1;
}

u8 NGSpriteBatchPush(s16 screen_x, s16 screen_y, u32 scb1_entry, u8 palette) {
    return NGSpriteBatchPushScaled(screen_x, screen_y, scb1_entry, palette, 0x0Fu, 0xFFu);
}

static void queue_words(u16 address, const u16 *src, u16 count) {
    u16 *out = NGVramQRun(address, 1, count);
    while (count--)
        *out++ = *src++;
}

void _NGSpriteBatchDraw(void) {
    u8 count = NGSpriteBatchCount();

    u16 *sprite = batch;
    u16 address = (u16)(NG_SCB1_BASE + (batch_first << 6));
    for (u8 i = 0; i < count; i++, sprite++, address = (u16)(address + 64)) {
        u16 tile = sprite[TILE];
        u16 attributes = sprite[ATTRIBUTES];
        if (tile == sprite[LOADED_TILE] && attributes == sprite[LOADED_ATTRIBUTES])
            continue;
        if (i >= loaded_count) {
            /* A shrunk sprite shows the rows below its tile as well */
            NGVramQFill((u16)(address + 2), 1, 0, 30);
            loaded_count = (u8)(i + 1);
        }
        sprite[LOADED_TILE] = tile;
        sprite[LOADED_ATTRIBUTES] = attributes;
        u16 *out = NGVramQRun(address, 1, 2);
        out[0] = tile;
        out[1] = attributes;
    }

    if (count) {
        queue_words((u16)(NG_SCB2_BASE + batch_first), &batch[SHRINK], count);
        queue_words((u16)(NG_SCB3_BASE + batch_first), &batch[Y], count);
        queue_words((u16)(NG_SCB4_BASE + batch_first), &batch[X], count);
    }
    if (count < drawn_count)
        NGVramQFill((u16)(NG_SCB3_BASE + batch_first + count), 1, 0, (u16)(drawn_count - count));
    drawn_count = count;
    told = 0; /* Nothing in the batch uses this one */

    /* Games push the batch again every frame, but not while paused */
    if (!NGEngineIsPaused())
        batch_next = batch;
}

void _NGSpriteBatchCollectPalettes(u8 *mask) {
    u8 count = NGSpriteBatchCount();
    if (count < drawn_count)
        count = drawn_count;
    for (u8 i = 0; i < count; i++)
        _NGPaletteMaskSet(mask, (u8)(batch[ATTRIBUTES + i] >> 8));
}

void _NGSpriteBatchAddLoad(s16 *delta, u8 shift) {
    for (u8 i = 0; i < drawn_count; i++) {
        s16 top = (s16)((496 - (batch[Y + i] >> 7)) & 0x1FF);
        s16 bottom = (s16)(top + TILE_SIZE - 1);
        if (bottom >= 512) {
            top = 0; /* partly above the screen */
            bottom = (s16)(bottom - 512);
        }
        if (bottom >= (s16)SCREEN_HEIGHT)
            bottom = SCREEN_HEIGHT - 1;
        delta[top >> shift]++;
        delta[(bottom >> shift) + 1]--;
    }
}
