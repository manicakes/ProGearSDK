/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file transition.c
 * @brief Covers the screen tile by tile, and shows it again.
 *
 * While a transition runs or covers the screen, the functions of ng_fix.h draw to a hidden copy
 * of the fix layer (ng_fix_layer). What is on the screen is written only here: for each tile the
 * one from the copy, or one of the cover. Tiles that are partly covered are transparent and
 * replace a letter, so letters stay until their place is half covered.
 *
 * Odd and even columns take turns, each at 30 Hz. One that is clear or covered from top to bottom
 * is left alone, unless the game has drawn in it.
 */

#include <transition.h>
#include <ng_fix.h>
#include <ng_interrupt.h>
#include <ng_math.h>
#include <ng_palette.h>
#include <ng_vramq.h>

#include "sdk_internal.h"
#include "transition_maps.h"

#define ROWS   (NG_FIX_VISIBLE_BOTTOM + 1 - NG_FIX_VISIBLE_TOP)
#define PLACES 128

/* ---- Wipes ---- */

/* The maps around the focus go this far in all directions */
#define NEAR_X (NG_FIX_WIDTH - 1)
#define NEAR_Y (ROWS - 1)
#define COLUMN (2 * NEAR_Y + 1)
#define CENTER (NEAR_X * COLUMN + NEAR_Y)

const NGWipe NGWipe_everywhere = {.map = ramp_map};
const NGWipe NGWipe_right = {.map = ramp_map, .step_x = 1};
const NGWipe NGWipe_left = {.map = ramp_map, .step_x = 1, .reversed = 1};
const NGWipe NGWipe_down = {.map = ramp_map, .step_y = 1};
const NGWipe NGWipe_up = {.map = ramp_map, .step_y = 1, .reversed = 1};
const NGWipe NGWipe_diagonal = {.map = ramp_map, .step_x = 1, .step_y = 1};
const NGWipe NGWipe_blinds = {.map = slats_map, .step_x = 1, .last = 7};
const NGWipe NGWipe_curtain_in = {
    .map = sides_map + NEAR_X, .step_x = 1, .around = 1, .reversed = 1};
const NGWipe NGWipe_curtain_out = {.map = sides_map + NEAR_X, .step_x = 1, .around = 1};
const NGWipe NGWipe_box_in = {
    .map = box_map + CENTER, .step_x = COLUMN, .step_y = 1, .around = 1, .reversed = 1};
const NGWipe NGWipe_box_out = {.map = box_map + CENTER, .step_x = COLUMN, .step_y = 1, .around = 1};
const NGWipe NGWipe_circle_in = {
    .map = circle_map + CENTER, .step_x = COLUMN, .step_y = 1, .around = 1, .reversed = 1};
const NGWipe NGWipe_circle_out = {
    .map = circle_map + CENTER, .step_x = COLUMN, .step_y = 1, .around = 1};
const NGWipe NGWipe_clock = {
    .map = clock_map + CENTER, .step_x = COLUMN, .step_y = 1, .around = 1, .last = 95};
const NGWipe NGWipe_patches = {.map = patches_map, .step_x = ROWS, .step_y = 1, .last = 63};
const NGWipe NGWipe_scattered = {.map = scattered_map, .step_x = ROWS, .step_y = 1, .last = 63};

/* ---- Tiles ---- */

#define STEPS 16

const NGWipeTiles NGWipeTiles_dots = {NG_WIPE_TILES, 1, STEPS, 0};
const NGWipeTiles NGWipeTiles_diamonds = {NG_WIPE_TILES + STEPS + 1, 2, STEPS, 1};
const NGWipeTiles NGWipeTiles_burn = {NG_WIPE_TILES + 5 * (STEPS + 1), 4, STEPS, 0};

/* ---- The one that runs ---- */

enum { OFF, PREPARING, RUNNING, COVERED };
enum { MIXED, ALL_CLEAR, ALL_COVERED };

/* The copy of the layer is made over some frames, before anything is covered */
#define COLUMNS_PER_FRAME 10

/* Frames until the last tiles are on the screen, if the engine works ahead */
#define FRAMES_TO_SHOW 2

static struct {
    u8 state;
    u8 reveals;
    u8 prepared; /* Columns */
    u8 frame, frames;
    u8 whole; /* All columns in the next frame, not every other one */
    u8 wait;  /* Everything is drawn, but not on the screen yet */
    const u8 *map;
    s8 step_x, step_y;
    u8 low, range; /* Places in the order that are on the screen */
    u8 reversed;
    u8 has_corners;          /* The first and last place of a column are at its ends or the focus */
    s16 to_bottom, to_focus; /* From the first tile of a column in the map */
    NGWipeTiles tiles;
    u16 clear, half, covered;  /* What the fix layer needs for a clear tile */
    u32 speed;                 /* Steps in a frame, 16.16 */
    u32 delay;                 /* Steps from one place to the next */
    s16 steps_parts[4][6];     /* See prepare_patterns() */
    u8 looks[NG_FIX_WIDTH];    /* Of each column */
    u32 letters[NG_FIX_WIDTH]; /* Rows in it that are not empty in the copy, from bit 31 on */
} now;

static u8 focus_x = NG_FIX_WIDTH / 2, focus_y = ROWS / 2;

static u8 tile_at(s16 pixel, u8 count) {
    s16 tile = (s16)(pixel >> 3);
    return (u8)(tile < 0 ? 0 : tile >= count ? count - 1 : tile);
}

void NGTransitionSetFocus(s16 x, s16 y) {
    focus_x = tile_at(x, NG_FIX_WIDTH);
    focus_y = tile_at(y, ROWS);
}

/* VRAM gives data 16 cycles after it got the address */
#define VRAM_WAIT() __asm__ volatile("nop\n nop")

/* In two parts, because raster effects can not wait for longer than a line */
static void read_column(u16 address, u16 *out) {
    for (u8 part = 0; part < 2; part++) {
        u16 sr = NGInterruptDisable();
#ifdef __CPPCHECK__
        volatile u16 *vram = (volatile u16 *)NG_VRAM_BASE;
        for (u8 i = 0; i < ROWS / 2; i++) {
            vram[0] = address++;
            *out++ = vram[1];
        }
#else
        __asm__ volatile("    .rept   %c[rows]\n"
                         "    move.w  %[address], (%[vram])\n"
                         "    addq.w  #1, %[address]\n"
                         "    nop\n"
                         "    nop\n"
                         "    move.w  2(%[vram]), (%[out])+\n"
                         "    .endr\n"
                         : [address] "+d"(address), [out] "+a"(out)
                         : [vram] "a"(NG_VRAM_BASE), [rows] "i"(ROWS / 2)
                         : "memory", "cc");
#endif
        NGInterruptRestore(sr);
    }
}

static void write_column(u16 address, const u16 *in) {
    u16 sr = NGInterruptDisable();
    NG_VRAM_DECLARE_BASE();
    NG_VRAM_SETUP_FAST(address, 1);
    for (u8 i = 0; i < ROWS / 4; i++) {
        NG_VRAM_WRITE_FAST(*in++);
        NG_VRAM_WRITE_FAST(*in++);
        NG_VRAM_WRITE_FAST(*in++);
        NG_VRAM_WRITE_FAST(*in++);
    }
    NGInterruptRestore(sr);
}

static u16 top_of(u8 x) {
    return (u16)((x << 5) + NG_FIX_VISIBLE_TOP);
}

static u32 find_letters(const u16 *column) {
    u16 space = (u16)(NGTextGetFont() + ' ');
    u32 rows = 0;
    for (u8 y = 0; y < ROWS; y++) {
        u16 letter = *column++ & 0xFFF;
        rows <<= 1;
        if (letter && letter != space)
            rows |= 1;
    }
    return rows << (32 - ROWS);
}

/* From the screen to the copy */
static void copy_column(u8 x) {
    u16 column[ROWS];
    ng_fix_touched[x] = 0;
    read_column((u16)(NG_FIX_VRAM + top_of(x)), column);
    write_column((u16)(_NG_FIX_HIDDEN + top_of(x)), column);
    now.letters[x] = find_letters(column);
}

static void prepare(u8 columns) {
    while (columns-- && now.prepared < NG_FIX_WIDTH)
        copy_column(now.prepared++);
    if (now.prepared < NG_FIX_WIDTH)
        return;
    /* What the game changed in the meantime */
    for (u8 x = 0; x < NG_FIX_WIDTH; x++) {
        if (ng_fix_touched[x])
            copy_column(x);
    }
    ng_fix_layer = _NG_FIX_HIDDEN;
    now.state = RUNNING;
}

/* What the fix layer needs for each place in the order */
static void work_out_tiles(u16 *tile_of_place) {
    u8 shift = (u8)(now.tiles.size & 6); /* 1, 4 or 16 tiles in a step */
    u16 steps = now.tiles.steps;
    s32 last = (s32)((u32)steps << 16);
    /* What the divisions left out must not add up to a step */
    s32 done = (s32)(NGMulu16((u16)(now.speed >> 8), now.frame) << 8) +
               (s32)NGMulu16((u16)(now.speed & 0xFF), now.frame) + 0x1000;
    s32 delay = (s32)now.delay;
    u8 reveals = now.reveals;
    u16 clear = now.clear;
    u16 changed = reveals ? clear : now.covered;
    u16 waits = reveals ? now.covered : clear;
    s16 step = now.reversed ? -1 : 1;
    u16 *out = tile_of_place + now.low + (now.reversed ? now.range : 0);

    for (u16 i = (u16)(now.range + 1); i; i--) {
        if (done >= last) {
            *out = changed;
        } else if (done <= 0) {
            *out = waits;
        } else {
            u16 covered = (u16)(done >> 16);
            if (reveals)
                covered = (u16)(steps - covered);
            *out = (u16)(clear + (u16)(covered << shift));
        }
        out += step;
        done -= delay;
    }
}

/* One tile after the other: *out++ = tile_of_place[*map] + part[i & 3], map += step[i & 1] */
static void fill_column(u16 *out, const u8 *map, const u16 *tile_of_place, const s16 *steps_parts) {
#ifdef __CPPCHECK__
    for (u8 i = 0; i < ROWS; i++) {
        *out++ = (u16)(tile_of_place[*map] + steps_parts[2 + (i & 3)]);
        map += steps_parts[i & 1];
    }
#else
#define ONE(step, part)                      \
    "    move.b  (%[map]), %%d0\n"           \
    "    adda.w  " step ", %[map]\n"         \
    "    add.w   %%d0, %%d0\n"               \
    "    move.w  (%[tiles], %%d0.w), %%d1\n" \
    "    add.w   " part ", %%d1\n"           \
    "    move.w  %%d1, (%[out])+\n"
    __asm__ volatile("    movem.w (%[in]), %%d2-%%d7\n"
                     "    moveq   #0, %%d0\n"
                     "    .rept   %c[times]\n" /* clang-format off */
                     ONE("%%d2", "%%d4") ONE("%%d3", "%%d5")
                     ONE("%%d2", "%%d6") ONE("%%d3", "%%d7") /* clang-format on */
                     "    .endr\n"
                     : [out] "+a"(out), [map] "+a"(map)
                     : [tiles] "a"(tile_of_place), [in] "a"(steps_parts), [times] "i"(ROWS / 4)
                     : "d0", "d1", "d2", "d3", "d4", "d5", "d6", "d7", "memory", "cc");
#undef ONE
#endif
}

/* Letters where the cover has not come half the way yet */
static void put_letters(u16 *out, u16 address, u32 rows, u16 half) {
    for (; rows; rows <<= 8, out += 8, address += 8) {
        u8 some = (u8)(rows >> 24);
        if (!some)
            continue;
        u16 *tile = out;
        u16 from = address;
        u16 sr = NGInterruptDisable();
        NG_VRAM_DECLARE_BASE();
        for (; some; some = (u8)(some << 1), tile++, from++) {
            if ((some & 0x80) && *tile < half) {
                NG_VRAM_SET_ADDR_FAST(from);
                VRAM_WAIT();
                *tile = NG_VRAM_READ_FAST();
            }
        }
        NGInterruptRestore(sr);
    }
}

/* Is the column clear or covered from top to bottom? */
static u8 look_at(const u8 *map, const u16 *tile_of_place) {
    u16 one, other;
    if (!now.has_corners && now.step_y) { /* Anything can be anywhere */
        one = tile_of_place[0];
        other = tile_of_place[now.range];
    } else {
        one = tile_of_place[map[0]];
        other = tile_of_place[map[now.to_bottom]];
        u16 middle = tile_of_place[map[now.to_focus]];
        if (one == other)
            other = middle;
    }
    if (one != other)
        return MIXED;
    return one == now.clear ? ALL_CLEAR : one == now.covered ? ALL_COVERED : MIXED;
}

static void draw_column(u8 x, const u16 *tile_of_place) {
    const u8 *map = now.map + NGMuls16(now.tiles.joined ? x & ~1 : x, now.step_x);
    u8 looks = look_at(map, tile_of_place);
    u8 is_new = ng_fix_touched[x];

    if (looks == now.looks[x] && (looks == ALL_COVERED || (looks == ALL_CLEAR && !is_new)))
        return;
    now.looks[x] = looks;

    u16 at = top_of(x);
    if (looks != ALL_COVERED && is_new) {
        u16 column[ROWS];
        ng_fix_touched[x] = 0;
        read_column((u16)(_NG_FIX_HIDDEN + at), column);
        now.letters[x] = find_letters(column);
    }
    u16 *out = NGVramQRun((u16)(NG_FIX_VRAM + at), 1, ROWS);
    if (looks == ALL_CLEAR) {
        read_column((u16)(_NG_FIX_HIDDEN + at), out);
        return;
    }

    const s16 *steps_parts = now.steps_parts[x & 3];
    if (now.step_y) {
        fill_column(out, map, tile_of_place, steps_parts);
    } else {
        u16 tile = tile_of_place[*map];
        u16 a = (u16)(tile + steps_parts[2]), b = (u16)(tile + steps_parts[3]),
            c = (u16)(tile + steps_parts[4]), d = (u16)(tile + steps_parts[5]);
        u16 *to = out;
        for (u8 i = 0; i < ROWS / 4; i++) {
            *to++ = a;
            *to++ = b;
            *to++ = c;
            *to++ = d;
        }
    }
    if (looks == MIXED && now.letters[x])
        put_letters(out, (u16)(_NG_FIX_HIDDEN + at), now.letters[x], now.half);
}

static void finish(void) {
    if (!now.reveals) {
        now.state = COVERED;
        return;
    }
    /* What was drawn since the last frame of it */
    for (u8 x = 0; x < NG_FIX_WIDTH; x++) {
        if (ng_fix_touched[x]) {
            u16 column[ROWS];
            read_column((u16)(_NG_FIX_HIDDEN + top_of(x)), column);
            write_column((u16)(NG_FIX_VRAM + top_of(x)), column);
        }
    }
    ng_fix_layer = NG_FIX_VRAM;
    ng_fix_watched = 0;
    now.state = OFF;
    _ng_transition_active = 0;
}

static void update(void) {
    if (now.state == PREPARING) {
        prepare(COLUMNS_PER_FRAME);
        return;
    }
    if (now.state != RUNNING)
        return;
    if (now.wait) {
        if (--now.wait == 0)
            finish();
        return;
    }

    u8 whole = now.whole;
    u8 is_last = (now.frame == now.frames);
    if (!whole && !is_last)
        now.frame++;
    now.whole = 0;

    u16 tile_of_place[PLACES];
    work_out_tiles(tile_of_place);
    static u8 odd;
    odd ^= 1;
    for (u8 x = whole ? 0 : odd; x < NG_FIX_WIDTH; x = (u8)(x + 2 - whole))
        draw_column(x, tile_of_place);
    if (is_last)
        now.wait = FRAMES_TO_SHOW;
}

/* Of a pattern: where to go in the map after the first and the second of two tiles, and which
 * tile of the pattern each of four is */
static void prepare_patterns(void) {
    u8 size = now.tiles.size;
    u8 mask = (u8)(size - 1);
    for (u8 x = 0; x < 4; x++) {
        s16 *p = now.steps_parts[x];
        *p++ = now.tiles.joined ? 0 : now.step_y;
        *p++ = now.tiles.joined ? (s16)(now.step_y * 2) : now.step_y;
        for (u8 y = 0; y < 4; y++)
            *p++ = (s16)(NGMulu16(y & mask, size) + (x & mask));
    }
}

static u8 place_at(u8 x, u8 y) {
    if (now.tiles.joined) {
        x &= (u8)~1;
        y &= (u8)~1;
    }
    return now.map[NGMuls16(x, now.step_x) + NGMuls16(y, now.step_y)];
}

static void find_range(const NGWipe *wipe) {
    now.low = 0;
    now.range = wipe->last;
    if (wipe->last)
        return;
    const u8 places[5] = {place_at(0, 0), place_at(NEAR_X, 0), place_at(0, NEAR_Y),
                          place_at(NEAR_X, NEAR_Y),
                          wipe->around ? place_at(focus_x, focus_y) : place_at(0, 0)};
    u8 high = now.low = places[0];
    for (u8 i = 1; i < 5; i++) {
        if (places[i] < now.low)
            now.low = places[i];
        if (places[i] > high)
            high = places[i];
    }
    now.range = (u8)(high - now.low);
}

static void set_colors(const NGTransition *t) {
    NGColor c = t->edge;
    /* Hotter is twice as bright: orange becomes yellow */
    u8 r = (u8)(NGColorGetRed(c) * 2 + 2), g = (u8)(NGColorGetGreen(c) * 2 + 2),
       b = (u8)(NGColorGetBlue(c) * 2 + 2);
    NGColor hot = NG_RGB(r > 31 ? 31 : r, g > 31 ? 31 : g, b > 31 ? 31 : b);
    NGPalSetColor(t->palette, 8, t->color);
    NGPalSetColor(t->palette, 9, NGColorBlend(t->color, c, 128));
    NGPalSetColor(t->palette, 10, c);
    NGPalSetColor(t->palette, 11, hot);
}

static void start(const NGTransition *t, u8 reveals) {
    const NGWipe *wipe = t->wipe ? t->wipe : &NGWipe_everywhere;
    u8 was = now.state;

    now.tiles = t->tiles ? *t->tiles : NGWipeTiles_dots;
    u16 in_step = (u16)NGMulu16(now.tiles.size, now.tiles.size);
    now.clear = (u16)(((u16)t->palette << 12) | now.tiles.tile);
    now.half = (u16)(now.clear + NGMulu16(now.tiles.steps >> 1, in_step));
    now.covered = (u16)(now.clear + NGMulu16(now.tiles.steps, in_step));
    now.map = wipe->map;
    now.step_x = wipe->step_x;
    now.step_y = wipe->step_y;
    now.reversed = wipe->reversed;
    now.has_corners = !wipe->last;
    u8 row = now.tiles.joined ? (u8)~1 : (u8)~0;
    now.to_bottom = (s16)NGMuls16(NEAR_Y & row, wipe->step_y);
    now.to_focus = 0;
    if (wipe->around) {
        now.map -= NGMuls16(focus_x, wipe->step_x) + NGMuls16(focus_y, wipe->step_y);
        now.to_focus = (s16)NGMuls16(focus_y & row, wipe->step_y);
    }
    find_range(wipe);
    prepare_patterns();

    /* A tile takes tile_frames, and the first ones are that much ahead of the last ones */
    u8 frames = t->frames ? t->frames : 1;
    u8 tile_frames = t->tile_frames ? t->tile_frames : (u8)(frames / 3);
    if (tile_frames > frames || !now.range)
        tile_frames = frames;
    if (!tile_frames)
        tile_frames = 1;
    now.speed = ((u32)now.tiles.steps << 16) / tile_frames;
    now.delay = now.range ? now.speed * (u8)(frames - tile_frames) / now.range : 0;
    now.frames = frames;
    now.frame = t->frames ? 0 : 1;

    now.reveals = reveals;
    now.whole = (!t->frames || (reveals && was != COVERED));
    now.wait = 0;
    for (u8 x = 0; x < NG_FIX_WIDTH; x++)
        now.looks[x] = was == COVERED ? ALL_COVERED : MIXED;

    set_colors(t);
    if (was == OFF) {
        now.prepared = 0;
        ng_fix_watched = 1;
        for (u8 x = 0; x < NG_FIX_WIDTH; x++)
            ng_fix_touched[x] = 0;
    }
    if (was == OFF || was == PREPARING) {
        now.state = PREPARING;
        if (now.whole)
            prepare(NG_FIX_WIDTH);
    } else {
        now.state = RUNNING;
    }
    _ng_transition_update = update;
    _ng_transition_active = 1;
}

void NGTransitionCover(const NGTransition *t) {
    start(t, 0);
}

void NGTransitionReveal(const NGTransition *t) {
    start(t, 1);
}

u8 NGTransitionIsRunning(void) {
    return now.state == RUNNING || now.state == PREPARING;
}

u8 NGTransitionIsCovered(void) {
    return now.state == COVERED;
}
