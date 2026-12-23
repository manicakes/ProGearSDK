/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file graphic_lines.c
 * @brief Sprites per scanline.
 *
 * The LSPC draws the first 96 sprites that it finds on a line and leaves out the
 * rest, which are those in front. Rather than losing the player and the UI, a
 * game can name graphics that may be left out: they take turns, so that all of
 * them are seen, only not in every frame.
 */

#include "graphic_internal.h"
#include <engine.h>
#include "sdk_internal.h"

#define LINE_LIMIT 96

/* Sprites are counted in strips of this many lines to save time */
#define STRIP_SHIFT 3
#define STRIPS      (SCREEN_HEIGHT >> STRIP_SHIFT)

u8 _ng_graphic_flickers;

/* First and last line of a graphic on screen. Returns 0 if there are none. */
static u8 lines_of(const NGGraphic *g, s16 *top, s16 *bottom) {
    if (!g->active || !g->hw_first || !g->shown)
        return 0;
    *top = 0;
    *bottom = SCREEN_HEIGHT - 1;
    if (g->terrain)
        return 1;
    u8 rows = g->shapes ? g->hw_shape->rows : g->num_rows;
    s16 first = (s16)(g->screen_y + g->offset_y);
    s16 last = (s16)(first + scale_px((s16)(rows * TILE_SIZE), g->scale_y) - 1);
    if (first > 0)
        *top = first;
    if (last < *bottom)
        *bottom = last;
    return (*top <= *bottom) ? 1 : 0;
}

/**
 * Peak number of sprites on any one scanline, for NGDebug.
 *
 * Each graphic adds its columns at its first line and takes them off after its
 * last, so one pass over the lines gives the sum.
 */
void _NGGraphicPeakSpriteLoad(u16 *out_peak, u16 *out_line) {
    u32 storage[(SCREEN_HEIGHT + 2) / 2]; /* longs, to skip two empty lines at once */
    s16 *delta = (s16 *)storage;
    for (u16 i = 0; i < (SCREEN_HEIGHT + 2) / 2; i++)
        storage[i] = 0;

    const NGGraphic *g = _ng_graphics;
    for (u8 i = _ng_graphic_limit; i > 0; i--, g++) {
        s16 top, bottom;
        if (g->left_out || !lines_of(g, &top, &bottom))
            continue;
        delta[top] = (s16)(delta[top] + g->shown);
        delta[bottom + 1] = (s16)(delta[bottom + 1] - g->shown);
    }
    _NGSpriteBatchAddLoad(delta, 0);

    s16 peak = 0, load = 0;
    u16 peak_line = 0;
    for (u16 y = 0; y < SCREEN_HEIGHT; y = (u16)(y + 2)) {
        if (storage[y >> 1] == 0)
            continue;
        for (u16 line = y; line < y + 2; line++) {
            load = (s16)(load + delta[line]);
            if (load > peak) {
                peak = load;
                peak_line = line;
            }
        }
    }
    *out_peak = (u16)peak;
    *out_line = peak_line;
}

/* A graphic that may be left out, and the strips that it covers */
typedef struct {
    NGGraphic *g;
    u8 first, last;
    u8 was_left_out;
} Candidate;

/* Count the sprites and list the candidates. Returns how many those are. */
static u8 count_sprites(s16 *load, Candidate *candidates) {
    Candidate *candidate = candidates;
    NGGraphic *g = _ng_graphics;
    for (u8 i = _ng_graphic_limit; i > 0; i--, g++) {
        if (!g->hw_first)
            continue;
        s16 top = 0;
        s16 bottom = SCREEN_HEIGHT - 1;
        if (g->ring || g->shapes) {
            if (!lines_of(g, &top, &bottom))
                continue;
        } else {
            s16 last = (s16)(g->screen_y + g->box_h - 1);
            if (g->screen_y > 0)
                top = g->screen_y;
            if (last < bottom)
                bottom = last;
            if (top > bottom)
                continue;
        }
        top >>= STRIP_SHIFT;
        bottom >>= STRIP_SHIFT;
        load[top] = (s16)(load[top] + g->shown);
        load[bottom + 1] = (s16)(load[bottom + 1] - g->shown);
        if (g->flicker && !g->ring) {
            candidate->g = g;
            candidate->first = (u8)top;
            candidate->last = (u8)bottom;
            candidate->was_left_out = g->left_out;
            g->left_out = 0;
            candidate++;
        }
    }
    return (u8)(candidate - candidates);
}

/* Take a graphic out if that helps. Returns how many strips are still too full. */
static u8 leave_out(const Candidate *candidate, s16 *load, u8 full) {
    s16 *strip = &load[candidate->first];
    const s16 *end = &load[candidate->last + 1];
    while (*strip <= LINE_LIMIT) {
        if (++strip == end)
            return full;
    }
    candidate->g->left_out = 1;
    s16 columns = candidate->g->shown;
    for (strip = &load[candidate->first]; strip != end; strip++) {
        s16 before = *strip;
        *strip = (s16)(before - columns);
        if (before > LINE_LIMIT && *strip <= LINE_LIMIT)
            full--;
    }
    return full;
}

void _NGGraphicShareLines(void) {
    static u8 turn; /* The graphic to start with, so that all of them are seen */
    if (!_ng_graphic_flickers)
        return;

    s16 load[STRIPS + 1] = {0};
    Candidate candidates[NG_ENGINE_LIMIT];
    u8 count = count_sprites(load, candidates);
    if (!count)
        return;
    _NGSpriteBatchAddLoad(load, STRIP_SHIFT);

    u8 full = 0;
    s16 sum = 0;
    s16 *strip = load;
    for (u8 i = STRIPS; i > 0; i--) {
        sum = (s16)(sum + *strip);
        *strip++ = sum;
        if (sum > LINE_LIMIT)
            full++;
    }

    if (full) {
        u8 next = 0;
        while (next < count && candidates[next].g->index < turn)
            next++;
        for (u8 i = count; full && i > 0; i--, next++) {
            if (next >= count)
                next = 0;
            full = leave_out(&candidates[next], load, full);
            if (candidates[next].g->left_out)
                turn = (u8)(candidates[next].g->index + 1);
        }
    }

    const Candidate *candidate = candidates;
    for (; count > 0; count--, candidate++) {
        const NGGraphic *g = candidate->g;
        if (g->left_out) /* In every frame: it may have been drawn again */
            NGVramQPut((u16)(NG_SCB3_BASE + g->hw_first), 0);
        else if (candidate->was_left_out)
            NGVramQPut((u16)(NG_SCB3_BASE + g->hw_first), g->scb3);
    }
}
