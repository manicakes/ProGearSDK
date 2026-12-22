/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#include <debug.h>
#include <ng_arena.h>
#include <ng_hardware.h>
#include <ng_interrupt.h>
#include <ng_fix.h>
#include <ng_vramq.h>
#include <camera.h>
#include <engine.h>
#include <hitbox.h>
#include <ng_math.h>

#include "sdk_internal.h"

#ifdef NG_DEBUG_DISABLE
void _NGDebugFrameStart(void) {}
void _NGDebugFrameEnd(void) {}
#else

static u8 g_enabled = 0;

static u16 g_frame_start_line;
static u16 g_frame_lines;      /* last completed frame */
static u16 g_peak_frame_lines; /* worst since the last reset */

static u16 g_sprites; /* last frame's busiest scanline */
static u16 g_sprite_line;
static u16 g_peak_sprites; /* worst since the last reset */
static u16 g_peak_sprite_line;

static u8 g_overran;        /* did the last frame miss its VBlank? */
static u16 g_overrun_count; /* how many have since the last reset */

/*
 * The LSPC reports the scanline being drawn in the top nine bits of its mode
 * register. Reading it twice a frame turns it into a clock: the difference is
 * how many scanlines of real time the work in between consumed, which is what
 * a frame budget actually means on this hardware. No instruction counting and
 * no emulator assistance, so it measures the real machine.
 */
static u16 raster_line(void) {
    return (u16)((NG_REG_LSPCMODE >> 7) & 0x1FF);
}

void NGDebugSetEnabled(u8 enabled) {
    g_enabled = enabled ? 1 : 0;
    if (!g_enabled) {
        g_frame_lines = 0;
        g_sprites = 0;
    }
}

u8 NGDebugIsEnabled(void) {
    return g_enabled;
}

void _NGDebugFrameStart(void) {
    if (!g_enabled)
        return;
    g_frame_start_line = raster_line();
}

void _NGDebugFrameEnd(void) {
    if (!g_enabled)
        return;

    /* The counter is offset by 0xF8 and cycles once per frame, so raw readings
     * stay congruent modulo the frame length across the wrap (511 + 1 = 512,
     * and 512 mod 264 = 248, the first value again). Differencing modulo the
     * frame length is therefore correct without unpicking the offset; VBlanks
     * counted since the frame began supply the whole frames. */
    u16 lines = (u16)(raster_line() + NG_DEBUG_FRAME_LINES - g_frame_start_line);
    while (lines >= NG_DEBUG_FRAME_LINES)
        lines = (u16)(lines - NG_DEBUG_FRAME_LINES);

    u16 vblanks = _NGEngineElapsedVBlanks();
    g_overran = (vblanks >= NGEngineGetFrameInterval()) ? 1 : 0;
    if (g_overran)
        g_overrun_count++;

    /* The frame starts a few lines after its VBlank does. In that short stretch
     * the next VBlank is already counted but a whole frame has not yet passed. */
    if (vblanks > 0 && lines > NG_DEBUG_FRAME_LINES - 16)
        vblanks--;
    g_frame_lines = (vblanks > 3) ? (u16)999 : (u16)(vblanks * NG_DEBUG_FRAME_LINES + lines);
    if (g_frame_lines > g_peak_frame_lines) {
        g_peak_frame_lines = g_frame_lines;
    }

    _NGGraphicPeakSpriteLoad(&g_sprites, &g_sprite_line);
    if (g_sprites > g_peak_sprites) {
        g_peak_sprites = g_sprites;
        g_peak_sprite_line = g_sprite_line;
    }
}

u16 NGDebugFrameLines(void) {
    return g_frame_lines;
}

u16 NGDebugPeakFrameLines(void) {
    return g_peak_frame_lines;
}

u16 NGDebugPeakSpritesPerLine(void) {
    return g_sprites;
}

u16 NGDebugPeakSpriteLine(void) {
    return g_sprite_line;
}

u8 NGDebugSpritesOverBudget(void) {
    return (g_sprites > NG_DEBUG_SPRITES_PER_LINE) ? 1 : 0;
}

/* ============================================================
 * Box overlay
 * ============================================================ */

/* Cells written last call, so they can be erased without disturbing anything
 * else on the fix layer. Sized for a busy scene: a 32x32 box is 12 outline
 * cells, so this covers roughly 30 boxes. */
#define DEBUG_MAX_BOX_CELLS 384

static u16 *g_cells;
static u16 g_cell_count;
static u8 g_box_pal[8]; /* indexed by NGBoxKind bit position */

static inline void put_cell(u8 cx, u8 cy, u16 vram_word) {
    if (cx >= NG_FIX_WIDTH || cy < NG_FIX_VISIBLE_TOP || cy > NG_FIX_VISIBLE_BOTTOM)
        return;
    if (g_cell_count >= DEBUG_MAX_BOX_CELLS)
        return;

    NGVramQPut((u16)(NG_FIX_VRAM + ((u16)cx << 5) + cy), vram_word);
    g_cells[g_cell_count++] = (u16)(((u16)cx << 8) | cy);
}

void NGDebugClearBoxes(void) {
    for (u16 i = 0; i < g_cell_count; i++) {
        u16 cell = g_cells[i];
        NGVramQPut((u16)(NG_FIX_VRAM + ((cell >> 8) << 5) + (cell & 0xFFu)), 0);
    }
    g_cell_count = 0;
}

void NGDebugSetBoxPalette(u8 kind, u8 palette) {
    for (u8 bit = 0; bit < 8; bit++) {
        if (kind & (u8)(1 << bit)) {
            g_box_pal[bit] = palette;
        }
    }
}

static u8 box_kind_palette(u8 kind) {
    for (u8 bit = 0; bit < 8; bit++) {
        if (kind & (u8)(1u << bit)) {
            return g_box_pal[bit];
        }
    }
    return 0;
}

/* Outline one screen-space rectangle, snapped outward to whole cells. */
static void draw_box_outline(s16 x, s16 y, u16 w, u16 h, u8 pal, u16 font_base) {
    if (w == 0 || h == 0)
        return;

    /* Snap outward: a box covering any part of a cell lights that cell, so an
     * outline never reads as smaller than the box actually is. */
    s16 cx0 = (s16)(x >> 3);
    s16 cy0 = (s16)((y >> 3) + NG_FIX_VISIBLE_TOP);
    s16 cx1 = (s16)((x + (s16)w - 1) >> 3);
    s16 cy1 = (s16)(((y + (s16)h - 1) >> 3) + NG_FIX_VISIBLE_TOP);

    if (cx1 < 0 || cy1 < NG_FIX_VISIBLE_TOP || cx0 >= NG_FIX_WIDTH || cy0 > NG_FIX_VISIBLE_BOTTOM)
        return;
    if (cx0 < 0)
        cx0 = 0;
    if (cy0 < NG_FIX_VISIBLE_TOP)
        cy0 = NG_FIX_VISIBLE_TOP;
    if (cx1 >= NG_FIX_WIDTH)
        cx1 = NG_FIX_WIDTH - 1;
    if (cy1 > NG_FIX_VISIBLE_BOTTOM)
        cy1 = NG_FIX_VISIBLE_BOTTOM;

    u16 pal_bits = (u16)((u16)(pal & 0x0Fu) << 12);
    u16 w_corner = (u16)(pal_bits | (u16)(font_base + '+'));
    u16 w_horiz = (u16)(pal_bits | (u16)(font_base + '-'));
    u16 w_vert = (u16)(pal_bits | (u16)(font_base + '|'));

    for (s16 cx = cx0; cx <= cx1; cx++) {
        u16 word = (cx == cx0 || cx == cx1) ? w_corner : w_horiz;
        put_cell((u8)cx, (u8)cy0, word);
        if (cy1 != cy0) {
            put_cell((u8)cx, (u8)cy1, word);
        }
    }
    for (s16 cy = (s16)(cy0 + 1); cy < cy1; cy++) {
        put_cell((u8)cx0, (u8)cy, w_vert);
        if (cx1 != cx0) {
            put_cell((u8)cx1, (u8)cy, w_vert);
        }
    }
}

void NGDebugDrawBoxes(NGActorHandle actor, u8 kinds) {
    if (!g_enabled)
        return;

    NGActorBoxSnap snap;
    if (!_NGActorGetBoxSnap(actor, kinds, &snap))
        return;

    if (!g_cells) {
        g_cells = NG_ARENA_ALLOC_ARRAY(&ng_arena_persistent, u16, DEBUG_MAX_BOX_CELLS);
        if (!g_cells)
            return;
    }

    u16 font_base = NGTextGetFont();
    NGCameraView view;
    _NGCameraGetView(&view);

    const NGBox *boxes = &snap.asset->boxes[snap.fb->first_box];
    u8 count = snap.fb->box_count;

    for (u8 i = 0; i < count; i++) {
        const NGBox *b = &boxes[i];
        if (!(b->kind & kinds))
            continue;

        s16 local_x = snap.h_flip ? (s16)(snap.width_px - b->x - (s16)b->w) : b->x;
        s16 local_y = snap.v_flip ? (s16)(snap.height_px - b->y - (s16)b->h) : b->y;
        s16 left = (s16)(snap.origin_x + local_x - view.x);
        s16 top = (s16)(snap.origin_y + local_y - view.y);
        s16 right = _NGScalePixels((s16)(left + (s16)b->w), view.scale);
        s16 bottom = _NGScalePixels((s16)(top + (s16)b->h), view.scale);
        left = _NGScalePixels(left, view.scale);
        top = _NGScalePixels(top, view.scale);

        draw_box_outline(left, top, (u16)(right - left), (u16)(bottom - top),
                         box_kind_palette(b->kind), font_base);
    }
}

u8 NGDebugFrameOverran(void) {
    return g_overran;
}

u16 NGDebugOverrunCount(void) {
    return g_overrun_count;
}

void NGDebugResetPeaks(void) {
    g_overrun_count = 0;
    g_overran = 0;
    g_peak_frame_lines = 0;
    g_peak_sprites = 0;
    g_peak_sprite_line = 0;
}

/* Fast 3-digit right-aligned formatter (0..999) without division */
static char *fmt_u16_3(char *p, u16 v) {
    u8 h = 0;
    while (v >= 100) {
        v = (u16)(v - 100);
        h++;
    }
    u8 t = 0;
    while (v >= 10) {
        v = (u16)(v - 10);
        t++;
    }
    *p++ = h ? (char)('0' + h) : ' ';
    *p++ = (h || t) ? (char)('0' + t) : ' ';
    *p++ = (char)('0' + v);
    return p;
}

/* Fast natural-width u16 formatter (0..65535) without varargs or 32-bit div */
static char *fmt_u16_var(char *p, u16 v) {
    char tmp[5];
    u8 n = 0;
    do {
        u16 q, r;
        NG_DIVU16(v, 10, q, r);
        tmp[n++] = (char)('0' + r);
        v = q;
    } while (v > 0);
    while (n > 0) {
        *p++ = tmp[--n];
    }
    return p;
}

void NGDebugDrawHUD(u8 row) {
    if (!g_enabled || row >= NG_FIX_HEIGHT)
        return;

    /* Format directly without generic varargs printf parsing */
    char buf[40];
    char *p = buf;
    *p++ = 'C';
    *p++ = 'P';
    *p++ = 'U';
    p = fmt_u16_3(p, g_frame_lines);
    *p++ = ' ';
    *p++ = 'P';
    *p++ = 'K';
    p = fmt_u16_3(p, g_peak_frame_lines);
    *p++ = g_overrun_count ? '!' : ' ';
    p = fmt_u16_var(p, g_overrun_count);
    *p++ = ' ';
    *p++ = 'S';
    *p++ = 'P';
    *p++ = 'R';
    p = fmt_u16_3(p, g_sprites);
    *p++ = ' ';
    *p++ = 'P';
    *p++ = 'K';
    p = fmt_u16_3(p, g_peak_sprites);
    *p++ = '@';
    p = fmt_u16_3(p, g_peak_sprite_line);
    *p++ = (g_peak_sprites > NG_DEBUG_SPRITES_PER_LINE) ? '!' : ' ';
    u8 dropped = NGGraphicGetDropped();
    *p++ = dropped ? 'D' : ' ';
    *p++ = dropped ? (char)('0' + ((dropped > 9) ? 9 : dropped)) : ' ';

    u16 font_base = NGTextGetFont();
    u16 length = (u16)(p - buf);
    if (length > NG_FIX_WIDTH - 1)
        length = NG_FIX_WIDTH - 1;
    u16 *out = NGVramQRun((u16)(NG_FIX_VRAM + (1 << 5) + row), 32, length);
    for (u16 i = 0; i < length; i++)
        out[i] = (u16)(font_base + (u8)buf[i]);
}

#endif /* !NG_DEBUG_DISABLE */
