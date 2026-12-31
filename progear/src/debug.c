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
void _NGDebugUploaded(void) {}
void _NGDebugEngineStart(void) {}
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

/* ============================================================
 * Zones
 * ============================================================ */

/* The first ones belong to the engine */
enum { ZONE_UPLOAD, ZONE_GAME, ZONE_ENGINE, ZONE_USER, ZONE_COUNT = ZONE_USER + NG_PROFILE_ZONES };

#define PROFILE_FRAMES      16 /* A power of two */

typedef struct {
    const char *name;
    u16 start;
    u16 lines;                    /* In this frame so far */
    u16 last;                     /* In the last frame */
    u16 sum, longest;             /* Of the frames so far */
    u16 shown_sum, shown_longest; /* Of the last PROFILE_FRAMES */
} Zone;

static Zone g_zones[ZONE_COUNT] = {
    [ZONE_UPLOAD] = {.name = "VBLANK"},
    [ZONE_GAME] = {.name = "GAME"},
    [ZONE_ENGINE] = {.name = "ENGINE"},
};
static u8 g_zone_frames;

/* The list on screen. After the first time, each call writes one line of it: they change
 * only every PROFILE_FRAMES, and it should take little of the time that it shows */
static u8 g_list_row = 0xFF; /* First row, 0xFF: not shown yet */
static u8 g_list_zone;       /* The one written last */

static void begin_zone(Zone *z) {
    z->start = raster_line();
}

static void end_zone(Zone *z) {
    u16 lines = (u16)(raster_line() + NG_DEBUG_FRAME_LINES - z->start);
    while (lines >= NG_DEBUG_FRAME_LINES)
        lines = (u16)(lines - NG_DEBUG_FRAME_LINES);
    z->lines = (u16)(z->lines + lines);
}

static void end_frame_of_zones(void) {
    g_zone_frames = (u8)((g_zone_frames + 1) & (PROFILE_FRAMES - 1));
    for (u8 i = 0; i < ZONE_COUNT; i++) {
        Zone *z = &g_zones[i];
        z->last = z->lines;
        z->sum = (u16)(z->sum + z->lines);
        if (z->lines > z->longest)
            z->longest = z->lines;
        z->lines = 0;
        if (g_zone_frames == 0) {
            z->shown_sum = z->sum;
            z->shown_longest = z->longest;
            z->sum = 0;
            z->longest = 0;
        }
    }
}

void NGProfileBegin(u8 zone, const char *name) {
    if (!g_enabled || zone >= NG_PROFILE_ZONES)
        return;
    g_zones[ZONE_USER + zone].name = name;
    begin_zone(&g_zones[ZONE_USER + zone]);
}

void NGProfileEnd(u8 zone) {
    if (g_enabled && zone < NG_PROFILE_ZONES && g_zones[ZONE_USER + zone].name)
        end_zone(&g_zones[ZONE_USER + zone]);
}

u16 NGProfileGetLines(u8 zone) {
    return (zone < NG_PROFILE_ZONES) ? g_zones[ZONE_USER + zone].last : 0;
}

/* The upload is done, and the game runs until _NGDebugEngineStart() */
void _NGDebugUploaded(void) {
    if (!g_enabled)
        return;
    /* VBlank starts at 0x1F0, and the count goes on at 0xF8 after 0x1FF */
    u16 line = raster_line();
    g_zones[ZONE_UPLOAD].lines = (u16)((line >= 0x1F0) ? line - 0x1F0 : line - 0xF8 + 16);
    begin_zone(&g_zones[ZONE_GAME]);
}

void _NGDebugEngineStart(void) {
    if (!g_enabled)
        return;
    end_zone(&g_zones[ZONE_GAME]);
    begin_zone(&g_zones[ZONE_ENGINE]);
}

u16 NGDebugVBlankLines(void) {
    return g_zones[ZONE_UPLOAD].last;
}

void NGDebugSetEnabled(u8 enabled) {
    g_enabled = enabled ? 1 : 0;
    g_list_row = 0xFF;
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

    end_zone(&g_zones[ZONE_ENGINE]);
    end_frame_of_zones();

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

    _NGFixDrawsAt(cx, 1);
    NGVramQPut((u16)(ng_fix_layer + ((u16)cx << 5) + cy), vram_word);
    g_cells[g_cell_count++] = (u16)(((u16)cx << 8) | cy);
}

void NGDebugClearBoxes(void) {
    for (u16 i = 0; i < g_cell_count; i++) {
        u16 cell = g_cells[i];
        _NGFixDrawsAt((u8)(cell >> 8), 1);
        NGVramQPut((u16)(ng_fix_layer + ((cell >> 8) << 5) + (cell & 0xFFu)), 0);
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

        NGRect box;
        _NGResolveBox(&snap, b, &box);
        s16 left = (s16)(box.x - view.x);
        s16 top = (s16)(box.y - view.y);
        s16 right = _NGScalePixels((s16)(left + (s16)box.w), view.scale);
        s16 bottom = _NGScalePixels((s16)(top + (s16)box.h), view.scale);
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
    if (length > NG_FIX_SAFE_WIDTH)
        length = NG_FIX_SAFE_WIDTH;
    _NGFixDrawsAt(NG_FIX_SAFE_LEFT, (u8)length);
    u16 *out = NGVramQRun((u16)(ng_fix_layer + (NG_FIX_SAFE_LEFT << 5) + row), 32, length);
    for (u16 i = 0; i < length; i++)
        out[i] = (u16)(font_base + (u8)buf[i]);
}

#define PROFILE_WIDTH 20

void NGDebugDrawProfile(u8 row) {
    if (!g_enabled)
        return;
    u16 font_base = NGTextGetFont();
    u8 all = (row != g_list_row);
    g_list_row = row;
    do {
        g_list_zone = (u8)((g_list_zone + 1 < ZONE_COUNT) ? g_list_zone + 1 : 0);
    } while (!g_zones[g_list_zone].name);

    for (u8 i = 0; i < ZONE_COUNT && row < NG_FIX_HEIGHT; i++) {
        const Zone *z = &g_zones[i];
        if (!z->name)
            continue;
        if (!all && i != g_list_zone) {
            row++;
            continue;
        }

        /* NAME     123.4 PK200 */
        char buf[PROFILE_WIDTH];
        char *p = buf;
        const char *name = z->name;
        while (p < buf + 8)
            *p++ = *name ? *name++ : ' ';
        *p++ = ' ';
        p = fmt_u16_3(p, (u16)(z->shown_sum / PROFILE_FRAMES));
        *p++ = '.';
        *p++ = (char)('0' + ((z->shown_sum % PROFILE_FRAMES) * 10) / PROFILE_FRAMES);
        *p++ = ' ';
        *p++ = 'P';
        *p++ = 'K';
        p = fmt_u16_3(p, z->shown_longest);

        u16 length = (u16)(p - buf);
        _NGFixDrawsAt(NG_FIX_SAFE_LEFT, (u8)length);
        u16 *out = NGVramQRun((u16)(ng_fix_layer + (NG_FIX_SAFE_LEFT << 5) + row), 32, length);
        for (u16 c = 0; c < length; c++)
            out[c] = (u16)(font_base + (u8)buf[c]);
        row++;
    }
}

#endif /* !NG_DEBUG_DISABLE */
