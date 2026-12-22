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
static u16 batch_capacity;

static u32 batch_scb1[NG_SPRITE_BATCH_MAX];
static u16 batch_scb2[NG_SPRITE_BATCH_MAX];
static u16 batch_scb3[NG_SPRITE_BATCH_MAX];
static u16 batch_scb4[NG_SPRITE_BATCH_MAX];
static u8 batch_count;

static u32 loaded_scb1[NG_SPRITE_BATCH_MAX]; /* Tiles the sprites hold */
static u8 loaded_count;                      /* Sprites whose tiles are known */
static u8 drawn_count;                       /* Sprites on screen */

void _NGSpriteBatchReset(void) {
    batch_count = 0;
    drawn_count = 0;
}

void _NGSpriteBatchSetBand(u16 first, u16 count) {
    batch_first = first;
    batch_capacity = (count < NG_SPRITE_BATCH_MAX) ? count : NG_SPRITE_BATCH_MAX;
    batch_count = 0;
    drawn_count = 0;
    loaded_count = 0;
}

void NGSpriteBatchClear(void) {
    batch_count = 0;
}

u8 NGSpriteBatchCount(void) {
    return batch_count;
}

u8 NGSpriteBatchPushScaled(s16 screen_x, s16 screen_y, u32 scb1_entry, u8 palette, u8 shrink_h,
                           u8 shrink_v) {
    if (batch_count >= batch_capacity)
        return 0;
    if (screen_x <= -TILE_SIZE || screen_x >= (s16)SCREEN_WIDTH || screen_y <= -TILE_SIZE ||
        screen_y >= (s16)SCREEN_HEIGHT) {
        return 0;
    }

    u8 i = batch_count++;
    u32 tile = (scb1_entry & 0xFFFF00FFu) | ((u32)palette << 8);
    batch_scb1[i] = tile;
    if (!_NGPalIsShadowed(palette) && (i >= loaded_count || tile != loaded_scb1[i])) {
        /* Lighting has to know the palettes on screen */
        _NGPaletteMaskSet(_ng_lighting_new_palettes, palette);
        _ng_lighting_new = 1;
    }
    batch_scb2[i] = (u16)(((u16)(shrink_h & 0x0Fu) << 8) | shrink_v);
    batch_scb3[i] = NGSpriteSCB3(screen_y, 1);
    batch_scb4[i] = NGSpriteSCB4(screen_x);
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
    u8 count = batch_count;

    for (u8 i = 0; i < count; i++) {
        u16 address = (u16)(NG_SCB1_BASE + ((batch_first + i) << 6));
        u32 tile = batch_scb1[i];
        if (i >= loaded_count) {
            /* A shrunk sprite shows the rows below its tile as well */
            NGVramQFill((u16)(address + 2), 1, 0, 30);
            loaded_count = (u8)(i + 1);
        } else if (tile == loaded_scb1[i]) {
            continue;
        }
        loaded_scb1[i] = tile;
        u16 *out = NGVramQRun(address, 1, 2);
        out[0] = (u16)(tile >> 16);
        out[1] = (u16)tile;
    }

    if (count) {
        queue_words((u16)(NG_SCB2_BASE + batch_first), batch_scb2, count);
        queue_words((u16)(NG_SCB3_BASE + batch_first), batch_scb3, count);
        queue_words((u16)(NG_SCB4_BASE + batch_first), batch_scb4, count);
    }
    if (count < drawn_count)
        NGVramQFill((u16)(NG_SCB3_BASE + batch_first + count), 1, 0, (u16)(drawn_count - count));
    drawn_count = count;

    /* Games push the batch again every frame, but not while paused */
    if (!NGEngineIsPaused())
        batch_count = 0;
}

void _NGSpriteBatchCollectPalettes(u8 *mask) {
    u8 count = (batch_count > drawn_count) ? batch_count : drawn_count;
    for (u8 i = 0; i < count; i++)
        _NGPaletteMaskSet(mask, (u8)(batch_scb1[i] >> 8));
}

void _NGSpriteBatchAddLoad(s16 *delta, u8 shift) {
    for (u8 i = 0; i < drawn_count; i++) {
        s16 top = (s16)((496 - (batch_scb3[i] >> 7)) & 0x1FF);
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
