/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file graphic.c
 * @brief NGGraphic: sprite groups in layers (see graphic_internal.h).
 */

#include <graphic.h>
#include <visual.h>
#include <lighting.h>
#include <engine.h>
#include <ng_palette.h>

#include "graphic_internal.h"
#include "graphic_slots.h"
#include "sdk_internal.h"

#define LAYER_COUNT  5
#define SPRITE_COUNT 381 /* hardware sprites; 0 is not used */

/* A new frame of animation waits for the next VBlank when less than this many
 * words of the queue are free, so many at once do not cost a frame. */
#define FRAME_RESERVE 256

/* The tables have as many entries as NGEngineInitWith() asks for */
NGGraphic *_ng_graphics;
u8 _ng_graphic_limit;
#define graphics _ng_graphics
static NGGraphic **by_index; /* saves multiplying by their size */
static u8 graphics_initialized;

/* Graphics that changed since they were last drawn */
static NGGraphic **changed_list;
NGGraphic **_ng_changed_end;
#define changed_end _ng_changed_end

/* Hardware sprites have priority by index. Each layer has a band of its own,
 * so what happens in one never moves the sprites of another. */
typedef struct {
    u16 first;
    u16 end;
    u8 count;   /* graphics in order[] */
    u8 dropped; /* those without room for their sprites */
#if NG_DEBUG
    u8 reported; /* the most of them so far */
#endif
    u16 *order; /* back to front: z_order << 8 | index */
} Band;

static Band bands[LAYER_COUNT];
static u8 bands_changed; /* bit per band */
static NGSpriteBands band_sizes;

static const NGSpriteBands default_bands = {
    .background = 116,
    .world = 64,
    .entity = 116,
    .batch = 36,
    .foreground = 26,
    .ui = 22,
};

/* ============================================================
 * Size on screen
 * ============================================================ */

/* Smallest n with n * scale >= value * scale-one, for value * 256 < 64K */
static inline u16 divide_up(u32 value, u16 scale) {
    u16 quotient, remainder;
    NG_DIVU16(value + scale - 1, scale, quotient, remainder);
    (void)remainder;
    return quotient;
}

/* Columns (rows) that cover the screen wherever the first one starts */
static u16 columns_to_cover(u16 scale) {
    if (scale == NG_GRAPHIC_SCALE_ONE)
        return SCREEN_WIDTH / TILE_SIZE + 1;
    u16 cols = (u16)(divide_up(SCREEN_WIDTH / TILE_SIZE * 256u, scale) + 1);
    return (cols > MAX_RING_COLS) ? MAX_RING_COLS : cols;
}

static u16 rows_to_cover(u16 scale) {
    if (scale == NG_GRAPHIC_SCALE_ONE)
        return SCREEN_HEIGHT / TILE_SIZE + 1;
    u16 rows = (u16)(divide_up(SCREEN_HEIGHT / TILE_SIZE * 256u, scale) + 1);
    return (rows > MAX_ROWS) ? MAX_ROWS : rows;
}

/* The 512 pixels that X counts are full, and each line moves by itself */
static inline u8 is_loop(const NGGraphic *g) {
    return (g->line_effect && g->num_cols == 512 / TILE_SIZE && g->scale_x == NG_GRAPHIC_SCALE_ONE)
               ? 1
               : 0;
}

/**
 * Is any part of the graphic on the screen?
 *
 * Sprite coordinates have 9 bits, so a sprite far to the left comes back on the
 * right. What is off screen must not have visible sprites.
 */
static u8 is_on_screen(const NGGraphic *g) {
    s16 x = is_loop(g) ? 0 : g->screen_x;
    s16 y = g->screen_y;
    if (g->terrain) {
        x = (s16)(x + scale_px((s16)-g->src_offset_x, g->scale_x));
        y = (s16)(y + scale_px((s16)-g->src_offset_y, g->scale_y));
    }
    if (y >= (s16)SCREEN_HEIGHT || y + (s16)g->pixels_h <= 0)
        return 0;
    if (g->tile_mode == NG_GRAPHIC_TILE_INFINITE)
        return 1;
    return (x < (s16)SCREEN_WIDTH && x + (s16)g->pixels_w > 0) ? 1 : 0;
}

/* The same for graphics that have g->simple set */
static inline u8 is_simple_on_screen(const NGGraphic *g) {
    s16 x = g->screen_x;
    s16 y = g->screen_y;
    return (x < (s16)SCREEN_WIDTH && y < (s16)SCREEN_HEIGHT && (s16)(x + (s16)g->pixels_w) > 0 &&
            (s16)(y + (s16)g->pixels_h) > 0)
               ? 1
               : 0;
}

static inline void update_quick_shape(NGGraphic *g) {
    g->quick_shape = (g->shapes && g->simple && !(g->flip & NG_GRAPHIC_FLIP_V) &&
                      g->scale_x == NG_GRAPHIC_SCALE_ONE && g->scale_y == NG_GRAPHIC_SCALE_ONE)
                         ? 1
                         : 0;
}

/* Values that follow from the size and scale */
static void update_extent(NGGraphic *g) {
    u16 cols = g->num_cols;
    u16 rows = g->num_rows;
    if (g->terrain || g->shapes) {
        cols = g->src_tiles_w;
        rows = g->src_tiles_h;
    }
    g->pixels_w = (u16)scale_px((s16)(cols << TILE_SHIFT), g->scale_x);
    g->pixels_h = (u16)scale_px((s16)(rows << TILE_SHIFT), g->scale_y);
    /* See height_field() for 16 rows */
    u8 fixed_height = (g->scale_y == NG_GRAPHIC_SCALE_ONE || rows != 16) ? 1 : 0;
    u8 one_place = (cols <= MAX_SIMPLE_COLS && (rows <= MAX_SIMPLE_ROWS || rows == MAX_ROWS));
    g->simple = (!g->ring && one_place && fixed_height) ? 1 : 0;
    update_quick_shape(g);
}

/* Values that follow from the size, source, flip and palette */
static void update_upload(NGGraphic *g) {
    g->whole = (g->scb1_map && !g->shapes && !g->ring && g->num_cols == g->src_tiles_w &&
                g->num_rows == g->src_tiles_h && !(g->flip & NG_GRAPHIC_FLIP_V) &&
                (u16)g->src_offset_x < TILE_SIZE && (u16)g->src_offset_y < TILE_SIZE)
                   ? 1
                   : 0;
    update_quick_shape(g);
    u16 cols = g->ring ? MAX_RING_COLS : g->num_cols;
    g->frame_cost = NGVramQTilesCost((u8)cols, g->num_rows, changes_entries(g));
}

/* Sprites the graphic needs as it is now, 0 = none */
static u8 sprites_wanted(const NGGraphic *g) {
    if (!g->visible || g->pause_hidden || !is_on_screen(g))
        return 0;
    if (!g->ring)
        return (u8)g->num_cols;

    u16 cols = columns_to_cover((g->plan_scale < g->scale_x) ? g->plan_scale : g->scale_x);
    if (cols > SCREEN_WIDTH / TILE_SIZE + 1)
        cols = (u16)(((cols + 2) & ~3u) + 1); /* grow in steps while zooming out */
    if (g->tile_mode != NG_GRAPHIC_TILE_INFINITE) {
        u16 all = g->terrain ? g->src_tiles_w : g->num_cols;
        if (cols > all)
            cols = all;
    }
    /* Another number of columns means loading them all again */
    return (cols > g->hw_cols) ? (u8)cols : g->hw_cols;
}

/* ============================================================
 * Sprite assignment
 * ============================================================ */

/* Hide the sprites of a graphic and give them up */
static void release_sprites(NGGraphic *g) {
    if (!g->hw_first)
        return;
    NGVramQFill((u16)(NG_SCB3_BASE + g->hw_first), 1, 0, g->hw_cols);
    if (g->flicker)
        _ng_graphic_flickers--;
    g->hw_first = 0;
    g->hw_cols = 0;
}

/* Take the graphic out of its band */
static void leave_band(NGGraphic *g) {
    release_sprites(g);
    if (g->band != NO_BAND) {
        bands_changed |= (u8)(1u << g->band);
        g->band = NO_BAND;
    }
    g->wanted = 0;
}

static u8 band_of(const NGGraphic *g) {
    return (g->layer < LAYER_COUNT) ? g->layer : (u8)NG_GRAPHIC_LAYER_ENTITY;
}

/* Put a graphic where it belongs in order[..at]. It is nearly sorted already,
 * so that is close to the end. */
static inline void insert_ordered(const u16 *order, u16 *at, const NGGraphic *g, u8 *changed) {
    u16 key = (u16)(((u16)g->z_order << 8) | g->index);
    while (at != order && at[-1] > key) {
        at[0] = at[-1];
        at--;
        *changed = 1;
    }
    *at = key;
}

/**
 * Bring the order of a band up to date.
 * @return 1 if that means sprites have to be assigned
 */
static u8 update_order(Band *band, u8 index) {
    u16 *order = band->order;
    u16 *out = order;
    u8 changed = 0;
    u8 left = 0;

    for (const u16 *in = order, *last = order + band->count; in != last; in++) {
        NGGraphic *g = by_index[(u8)*in];
        if (g->band != index) {
            left = 1;
            continue;
        }
        if (g->wanted != g->hw_cols) {
            if (!g->wanted) {
                release_sprites(g);
                g->band = NO_BAND;
                left = 1;
                continue;
            }
            changed = 1;
        }
        insert_ordered(order, out++, g, &changed);
    }

    for (NGGraphic **in = changed_list; in != changed_end; in++) {
        NGGraphic *g = *in;
        if (g->active && g->wanted && g->band == NO_BAND && band_of(g) == index) {
            g->band = index;
            changed = 1;
            insert_ordered(order, out++, g, &changed);
        }
    }
    band->count = (u8)(out - order);

    /* When some only left, the others stay unless one had no room before */
    return (changed || (left && band->dropped)) ? 1 : 0;
}

/**
 * Most changes are a bullet or a spark that appears or disappears while the others
 * stay. These two do that alone, without looking at the whole band.
 *
 * It gets sprites if there are enough of them between its neighbours.
 */
static u8 slip_in(NGGraphic *g, u8 wanted) {
    u8 index = band_of(g);
    Band *band = &bands[index];
    if (band->dropped)
        return 0;
    u16 key = (u16)(((u16)g->z_order << 8) | g->index);
    u16 *order = band->order, *last = order + band->count, *at = last;
    while (at != order && at[-1] > key)
        at--;

    u16 lo = band->first, hi = band->end;
    if (at != order) {
        const NGGraphic *left = by_index[(u8)at[-1]];
        if (!left->hw_first)
            return 0;
        lo = (u16)(left->hw_first + left->hw_cols);
    }
    if (at != last) {
        const NGGraphic *right = by_index[(u8)*at];
        if (!right->hw_first)
            return 0;
        hi = right->hw_first;
    }
    s16 spare = (s16)(hi - lo - wanted);
    if (spare < 0)
        return 0;

    /* Leave room where the next ones may need it, like _NGSlotsAssign() */
    if (order == last)
        lo = (index == NG_GRAPHIC_LAYER_BACKGROUND) ? lo : (u16)(lo + (spare >> 1));
    else if ((at != order) == (at != last))
        lo = (u16)(lo + (spare >> 1));
    else if (at == order)
        lo = (u16)(lo + spare);
    for (u16 *to = last; to != at; to--)
        *to = to[-1];
    *at = key;
    band->count++;
    g->band = index;
    g->wanted = wanted;
    g->hw_first = lo;
    g->hw_cols = wanted;
    if (g->flicker)
        _ng_graphic_flickers++;
    touch(g, DIRTY_RANGE);
    return 1;
}

static u8 slip_out(NGGraphic *g) {
    Band *band = &bands[g->band];
    if (band->dropped)
        return 0; /* There is room for another one now */
    release_sprites(g);
    u16 *last = band->order + --band->count, *at = last;
    while ((u8)*at != g->index)
        at--;
    for (; at != last; at++)
        *at = at[1];
    g->band = NO_BAND;
    g->wanted = 0;
    return 1;
}

static void assign_sprites(u8 index) {
    Band *band = &bands[index];
    if (!update_order(band, index))
        return;

    NGSlot slots[NG_ENGINE_LIMIT];
    NGSlot *slot = slots;
    const u16 *last = band->order + band->count;
    for (const u16 *in = band->order; in != last; in++, slot++) {
        const NGGraphic *g = by_index[(u8)*in];
        slot->cols = g->wanted;
        slot->first = (g->wanted <= g->hw_cols) ? g->hw_first : 0;
    }

    band->dropped = _NGSlotsAssign(slots, band->count, band->first, band->end,
                                   index == NG_GRAPHIC_LAYER_BACKGROUND);
#if NG_DEBUG
    if (band->dropped > band->reported) {
        NG_LOG("%d graphics of layer %d hidden: it has %d sprites, see NGGraphicSetBands()",
               band->dropped, index, band->end - band->first);
        band->reported = band->dropped;
    }
#endif

    slot = slots;
    for (const u16 *in = band->order; in != last; in++, slot++) {
        NGGraphic *g = by_index[(u8)*in];
        if (slot->first == g->hw_first && slot->cols == g->hw_cols)
            continue;
        release_sprites(g);
        if (slot->first) {
            if (g->flicker)
                _ng_graphic_flickers++;
            g->hw_first = slot->first;
            g->hw_cols = slot->cols;
            touch(g, DIRTY_RANGE);
        }
    }
}

u8 NGGraphicSetBands(const NGSpriteBands *sizes) {
    if (!sizes)
        sizes = &default_bands;
    u32 total = (u32)sizes->background + sizes->world + sizes->entity + sizes->batch +
                sizes->foreground + sizes->ui;
    if (total > SPRITE_COUNT - 1)
        return 0;

    for (u8 i = 0; i < _ng_graphic_limit; i++) {
        NGGraphic *g = &graphics[i];
        if (g->active) {
            leave_band(g);
            touch(g, DIRTY_WANTED);
        }
    }
    NGVramQFill(NG_SCB3_BASE, 1, 0, SPRITE_COUNT);

    const u16 count[LAYER_COUNT] = {
        [NG_GRAPHIC_LAYER_BACKGROUND] = sizes->background,
        [NG_GRAPHIC_LAYER_WORLD] = sizes->world,
        [NG_GRAPHIC_LAYER_ENTITY] = sizes->entity,
        [NG_GRAPHIC_LAYER_FOREGROUND] = sizes->foreground,
        [NG_GRAPHIC_LAYER_UI] = sizes->ui,
    };
    u16 first = 1;
    for (u8 i = 0; i < LAYER_COUNT; i++) {
        bands[i].first = first;
        first = (u16)(first + count[i]);
        bands[i].end = first;
        if (i == NG_GRAPHIC_LAYER_ENTITY) {
            /* Particles are in front of the entities */
            _NGSpriteBatchSetBand(first, sizes->batch);
            first = (u16)(first + sizes->batch);
        }
    }
    bands_changed = (1u << LAYER_COUNT) - 1;
    band_sizes = *sizes;
    return 1;
}

void NGGraphicGetBands(NGSpriteBands *sizes) {
    if (sizes)
        *sizes = band_sizes;
}

u8 NGGraphicGetDropped(void) {
    u8 total = 0;
    for (u8 i = 0; i < LAYER_COUNT; i++)
        total = (u8)(total + bands[i].dropped);
    return total;
}

/* ============================================================
 * Shrink, Y and X registers
 * ============================================================ */

/* Widths of consecutive columns that start at x. Every column ends where the
 * next begins once both are rounded, so scaled columns have no gaps and stay in
 * place while they scroll. */
static void queue_shrink(u16 first, u16 count, fixed x, fixed step, u16 scale_y) {
    u16 vertical = (u16)(scale_y - 1);
    u16 *out = NGVramQRun((u16)(NG_SCB2_BASE + first), 1, count);
    s16 left = FIX_INT(x);
    while (count--) {
        x += step;
        s16 right = FIX_INT(x);
        s16 width = (s16)(right - left);
        left = right;
        *out++ = (u16)((width > 1) ? (((u16)(width - 1) << 8) | vertical) : vertical);
    }
}

static inline void queue_full_width(const NGGraphic *g) {
    NGVramQFill((u16)(NG_SCB2_BASE + g->hw_first), 1, (u16)(0x0F00u | (g->scale_y - 1)),
                g->hw_cols);
}

/**
 * Height field for SCB3.
 *
 * The hardware squeezes tiles 0-15 into the first scale_y lines of a sprite and
 * 16-31 into the next, and repeats from there in wrap mode. Other heights count
 * lines of the screen: what is left of the last one shows more rows.
 */
static u8 height_field(const NGGraphic *g, u8 num_rows, s16 y) {
    if (g->scale_y == NG_GRAPHIC_SCALE_ONE)
        return num_rows;
    if (num_rows < 16)
        return NGSpriteAdjustedHeight(num_rows, (u8)(g->scale_y - 1));
    if (num_rows > 16 || y >= (s16)(SCREEN_HEIGHT - 2 * g->scale_y))
        return NG_SPRITE_HEIGHT_WRAP;
    /* The repeat would be on screen: leave out the last lines instead */
    return (g->scale_y >= 32) ? (u8)(g->scale_y >> 4) : 1;
}

static u8 sprite_height(const NGGraphic *g) {
    if (g->terrain)
        return NG_SPRITE_HEIGHT_WRAP;
    return height_field(g, g->num_rows, g->screen_y);
}

/* Rows that show below num_rows when the graphic is shrunk to a height field */
static u8 rows_below(const NGGraphic *g, u8 num_rows, u8 height) {
    u8 end = MAX_ROWS;
    if (num_rows < 16) {
        u16 rows = divide_up((u32)height << 8, g->scale_y);
        end = (rows < 16) ? (u8)rows : 16;
    }
    return (u8)(end - num_rows);
}

/* Blank the rows below the graphic that show when it is shrunk */
static void pad_columns(NGGraphic *g) {
    if (g->terrain || g->scale_y == NG_GRAPHIC_SCALE_ONE)
        return;

    u8 pad = rows_below(g, g->num_rows, sprite_height(g));
    if (pad <= g->pad_rows)
        return;

    u16 address = (u16)(NG_SCB1_BASE + (g->hw_first << 6) + (g->num_rows + g->pad_rows) * 2);
    u16 words = (u16)((pad - g->pad_rows) * 2);
    for (u8 i = 0; i < g->hw_cols; i++, address = (u16)(address + 64))
        NGVramQFill(address, 1, 0, words);
    g->pad_rows = pad;
}

/**
 * Position the visible columns.
 *
 * @param head     Sprite offset of the leftmost visible column
 * @param shown    Visible columns
 * @param x        X of the leftmost visible column
 * @param second_x X of the column in the first sprite, if the ring wraps there
 * @param y        Y of the first tile row
 */
static void place_columns(NGGraphic *g, u8 head, u8 shown, s16 x, s16 second_x, s16 y) {
    u16 first = g->hw_first;
    u16 scb3 = NGSpriteSCB3(y, sprite_height(g));
    u8 all = (g->dirty & DIRTY_RANGE) || head != g->head || shown != g->shown;

    g->head = head;
    g->shown = shown;
    u8 second = has_second_chain(g);

    if (all) {
        u16 *out = NGVramQRun((u16)(NG_SCB3_BASE + first), 1, g->hw_cols);
        u8 wrapped = second ? (u8)(head + shown - g->hw_cols) : 0;
        u8 i = 0;
        if (second) {
            *out++ = scb3;
            for (i = 1; i < wrapped; i++)
                *out++ = NG_SPRITE_STICKY_BIT;
        }
        for (; i < head; i++)
            *out++ = 0;
        *out++ = scb3;
        u8 end = second ? g->hw_cols : (u8)(head + shown);
        for (i++; i < end; i++)
            *out++ = NG_SPRITE_STICKY_BIT;
        for (; i < g->hw_cols; i++)
            *out++ = 0;
    } else if (scb3 != g->scb3) {
        NGVramQPut((u16)(NG_SCB3_BASE + first + head), scb3);
        if (second)
            NGVramQPut((u16)(NG_SCB3_BASE + first), scb3);
    }
    g->scb3 = scb3;

    if (all || x != g->head_x)
        NGVramQPut((u16)(NG_SCB4_BASE + first + head), NGSpriteSCB4(x));
    if (second && (all || second_x != g->second_x))
        NGVramQPut((u16)(NG_SCB4_BASE + first), NGSpriteSCB4(second_x));
    g->head_x = x;
    g->second_x = second_x;
}

/* ============================================================
 * Drawing: one sprite per column
 * ============================================================ */

/* Part of a wide graphic is so far off screen that its sprites would come back
 * on the other side: show only the columns on screen. */
static void place_part(NGGraphic *g, fixed step) {
    s16 screen_x = g->screen_x;
    fixed edge = FIX_HALF;
    s16 x = screen_x;
    u8 head = 0;
    for (;;) {
        edge += step;
        s16 right = (s16)(screen_x + FIX_INT(edge));
        if (right > 0 || head + 1 >= g->hw_cols)
            break;
        x = right;
        head++;
    }
    u8 end = (u8)(head + 1);
    while (end < g->hw_cols && screen_x + FIX_INT(edge) < (s16)SCREEN_WIDTH) {
        edge += step;
        end++;
    }
    place_columns(g, head, (u8)(end - head), x, 0, g->screen_y);
}

static void load_columns(NGGraphic *g, s16 first, s16 end) {
    g->cut_rows = 0; /* see cut_top() */
    _NGGraphicLoadColumns(g, first, end);
}

static void draw_fixed(NGGraphic *g) {
    fixed step = (fixed)g->scale_x << 12; /* width of a column */

    if (g->dirty & (DIRTY_TILES | DIRTY_FRAME | DIRTY_RANGE))
        load_columns(g, 0, (s16)g->hw_cols);

    if (g->dirty & (DIRTY_SHRINK | DIRTY_RANGE)) {
        if (g->scale_x == NG_GRAPHIC_SCALE_ONE)
            queue_full_width(g);
        else
            queue_shrink(g->hw_first, g->hw_cols, FIX_HALF, step, g->scale_y);
        pad_columns(g);
    }

    if (g->dirty & (DIRTY_X | DIRTY_Y | DIRTY_SHRINK | DIRTY_RANGE)) {
        /* Only wide ones can reach both ends of the 512 pixels */
        if (g->hw_cols > MAX_SIMPLE_COLS && !is_loop(g) &&
            (g->screen_x < -192 ||
             g->screen_x + scale_px((s16)(g->hw_cols * TILE_SIZE), g->scale_x) > 512))
            place_part(g, step);
        else
            place_columns(g, 0, g->hw_cols, g->screen_x, 0, g->screen_y);
    }
}

/* ============================================================
 * Drawing: trimmed frames
 *
 * The graphic has sprites for its widest frame. A chain ends at a sprite that is
 * not linked and has no height, so another number of columns takes one write
 * there, and one for each column that joins.
 * ============================================================ */

/* Where the frame that the sprites show is in the whole one */
static void update_offset(NGGraphic *g) {
    const NGFrameShape *shape = g->hw_shape;
    s16 x = shape->x;
    s16 y = shape->y;
    if (g->flip & NG_GRAPHIC_FLIP_H)
        x = (s16)((g->src_tiles_w - shape->columns) * TILE_SIZE - x);
    if (g->flip & NG_GRAPHIC_FLIP_V)
        y = (s16)((g->src_tiles_h - shape->rows) * TILE_SIZE - y);
    g->offset_x = scale_px(x, g->scale_x);
    g->offset_y = scale_px(y, g->scale_y);
}

/* Link the first columns of the sprites, and end the chain behind them */
static inline void link_columns(NGGraphic *g, u8 columns) {
    u16 scb3 = (u16)(NG_SCB3_BASE + g->hw_first);
    if (columns > g->shown)
        NGVramQFill((u16)(scb3 + g->shown), 1, NG_SPRITE_STICKY_BIT, (u16)(columns - g->shown));
    if (columns < g->hw_cols)
        NGVramQPut((u16)(scb3 + columns), 0);
    g->shown = columns;
}

/* A new frame of a graphic at full size that is not upside down, which is what
 * most characters do. Whether it moved at the same time makes no difference. */
static void next_shape(NGGraphic *g) {
    const NGFrameShape *shape = g->shape;
    u16 first = g->hw_first;
    u8 columns = shape->columns;
    u8 rows = shape->rows;
    s16 x = shape->x;
    if (g->flip)
        x = (s16)((g->src_tiles_w - columns) * TILE_SIZE - x);
    g->hw_shape = shape;
    g->offset_x = x;
    g->offset_y = shape->y;

    _NGGraphicLoadShape(g);
    if (columns != g->shown)
        link_columns(g, columns);

    u16 scb3 = NGSpriteSCB3((s16)(g->screen_y + shape->y), rows);
    if (scb3 != g->scb3) {
        g->scb3 = scb3;
        NGVramQPut((u16)(NG_SCB3_BASE + first), scb3);
    }
    x = (s16)(x + g->screen_x);
    if (x != g->head_x) {
        g->head_x = x;
        NGVramQPut((u16)(NG_SCB4_BASE + first), NGSpriteSCB4(x));
    }
}

static void draw_shape(NGGraphic *g) {
    u16 first = g->hw_first;
    u8 ranged = g->dirty & DIRTY_RANGE;

    if (g->dirty & (DIRTY_TILES | DIRTY_FRAME | DIRTY_RANGE)) {
        g->hw_shape = g->shape;
        _NGGraphicLoadShape(g);
    }
    if (g->dirty & (DIRTY_SHRINK | DIRTY_RANGE)) {
        if (g->scale_x == NG_GRAPHIC_SCALE_ONE)
            queue_full_width(g);
        else
            queue_shrink(first, g->hw_cols, FIX_HALF, (fixed)g->scale_x << 12, g->scale_y);
    }

    const NGFrameShape *shape = g->hw_shape;
    u8 columns = shape->columns;
    if (g->dirty != DIRTY_X && g->dirty != DIRTY_Y)
        update_offset(g);
    s16 x = (s16)(g->screen_x + g->offset_x);
    s16 y = (s16)(g->screen_y + g->offset_y);
    u8 height = height_field(g, shape->rows, y);

    if (g->scale_y != NG_GRAPHIC_SCALE_ONE &&
        (g->dirty & (DIRTY_TILES | DIRTY_FRAME | DIRTY_RANGE | DIRTY_SHRINK))) {
        u8 below = rows_below(g, shape->rows, height);
        u16 address = (u16)(NG_SCB1_BASE + (first << 6) + shape->rows * 2);
        for (u8 i = 0; below && i < columns; i++, address = (u16)(address + 64))
            NGVramQFill(address, 1, 0, (u16)(below * 2));
    }

    /* The whole frame is on screen, but maybe not this part of it, and if the
     * frame is wide its sprites could come back on the other side */
    u16 scb3 = 0;
    if (g->simple || (x < (s16)SCREEN_WIDTH && y < (s16)SCREEN_HEIGHT &&
                      x + scale_px((s16)(columns * TILE_SIZE), g->scale_x) > 0 &&
                      y + scale_px((s16)(shape->rows * TILE_SIZE), g->scale_y) > 0))
        scb3 = NGSpriteSCB3(y, height);

    if (ranged) {
        u16 *out = NGVramQRun((u16)(NG_SCB3_BASE + first), 1, g->hw_cols);
        *out++ = scb3;
        for (u8 i = 1; i < g->hw_cols; i++)
            *out++ = (i < columns) ? NG_SPRITE_STICKY_BIT : 0;
    } else {
        if (columns != g->shown)
            link_columns(g, columns);
        if (scb3 != g->scb3)
            NGVramQPut((u16)(NG_SCB3_BASE + first), scb3);
    }
    if (ranged || x != g->head_x)
        NGVramQPut((u16)(NG_SCB4_BASE + first), NGSpriteSCB4(x));

    g->head = 0;
    g->shown = columns;
    g->scb3 = scb3;
    g->head_x = x;
}

/* ============================================================
 * Drawing: ring of columns
 * ============================================================ */

static inline s16 min16(s16 a, s16 b) {
    return (a < b) ? a : b;
}

static inline s16 max16(s16 a, s16 b) {
    return (a > b) ? a : b;
}

static void draw_ring(NGGraphic *g) {
    u8 num_sprites = g->hw_cols;
    u16 scale = g->scale_x;
    fixed step = (fixed)scale << 12;
    u8 clipped = (g->tile_mode != NG_GRAPHIC_TILE_INFINITE);

    /* The first column on screen, and where it starts */
    s16 first = 0;
    fixed x = FIX(g->screen_x);
    if (g->terrain || !clipped) {
        first = (s16)(g->src_offset_x >> TILE_SHIFT);
        x += NGMuls16((s16)(((u16)first << TILE_SHIFT) - (u16)g->src_offset_x), (s16)scale) << 8;
        if (clipped && first < 0) {
            x += NGMuls16((s16)-first, (s16)scale) << 12;
            first = 0;
        }
    } else if (g->screen_x < 0) {
        if (scale == NG_GRAPHIC_SCALE_ONE) {
            first = (s16)((-g->screen_x) >> TILE_SHIFT);
        } else {
            u16 remainder;
            NG_DIVU16((u32)(-g->screen_x) << TILE_SHIFT, scale, first, remainder);
            (void)remainder;
        }
        x += NGMuls16(first, (s16)scale) << 12;
    }

    /* The columns up to the right edge */
    s16 left = FIX_INT(x);
    u16 count = columns_to_cover(scale);
    if (left > 0)
        count = divide_up((u32)(SCREEN_WIDTH - left) << TILE_SHIFT, scale);
    if (count > num_sprites)
        count = num_sprites;
    s16 end = (s16)(first + (s16)count);
    if (clipped) {
        s16 all = (s16)(g->terrain ? g->src_tiles_w : g->num_cols);
        if (end > all)
            end = all;
    }

    u8 reload = (g->dirty & (DIRTY_TILES | DIRTY_FRAME | DIRTY_RANGE)) != 0;

    /* The rows, and Y of tile row 0 */
    s16 y = g->screen_y;
    s16 row = 0, row_end = 0;
    if (g->terrain) {
        row = (s16)(g->src_offset_y >> TILE_SHIFT);
        row_end = (s16)(row + (s16)rows_to_cover(g->scale_y));
        if (row >= g->row_end || row_end <= g->row_first)
            reload = 1;

        s16 in_ring = (s16)((row - g->row_base) & (MAX_ROWS - 1));
        s16 top = scale_px((s16)((row - in_ring) * TILE_SIZE - g->src_offset_y), g->scale_y);
        /* Shrunk rows repeat before the 512 lines that Y counts are over, so
         * they must not start further up than this */
        if (reload || (g->scale_y != NG_GRAPHIC_SCALE_ONE && top < (s16)SCREEN_HEIGHT - 512)) {
            reload = 1;
            g->row_base = row;
            top = scale_px((s16)(row * TILE_SIZE - g->src_offset_y), g->scale_y);
        }
        y = (s16)(y + top);
    }

    s16 moved = (s16)(first - g->anchor_col);
    if (first >= g->col_end || end <= g->col_first || moved >= (s16)num_sprites ||
        moved <= -(s16)num_sprites)
        reload = 1;

    if (reload) {
        g->anchor_col = first;
        g->anchor_slot = 0;
        g->col_first = first;
        g->col_end = end;
        g->row_base = row;
        if (g->terrain)
            y = (s16)(g->screen_y + scale_px((s16)(row * TILE_SIZE - g->src_offset_y), g->scale_y));
        g->row_first = row;
        g->row_end = row_end;
        load_columns(g, first, end);
    } else {
        g->anchor_slot = ring_slot(g, first);
        g->anchor_col = first;

        /* Columns and rows stay loaded until others need their place */
        s16 keep_first = max16(g->col_first, (s16)(end - num_sprites));
        s16 keep_end = min16(g->col_end, (s16)(first + num_sprites));

        if (g->terrain) {
            s16 rows_first = max16(g->row_first, (s16)(row_end - MAX_ROWS));
            s16 rows_end = min16(g->row_end, (s16)(row + MAX_ROWS));
            for (s16 i = row; i < rows_first; i++)
                _NGGraphicLoadRow(g, i, keep_first, keep_end);
            for (s16 i = rows_end; i < row_end; i++)
                _NGGraphicLoadRow(g, i, keep_first, keep_end);
            g->row_first = min16(row, rows_first);
            g->row_end = max16(row_end, rows_end);
        }
        if (first < keep_first || end > keep_end) {
            /* New columns get the rows on screen, so that is all there is now */
            g->row_first = row;
            g->row_end = row_end;
            if (first < keep_first)
                load_columns(g, first, keep_first);
            if (end > keep_end)
                load_columns(g, keep_end, end);
        }
        g->col_first = min16(first, keep_first);
        g->col_end = max16(end, keep_end);
    }

    u8 head = g->anchor_slot;
    u8 shown = (u8)(end - first);
    u8 to_wrap = (u8)(num_sprites - head);
    fixed second = 0;
    if (shown > to_wrap)
        second = x + (NGMuls16(to_wrap, (s16)scale) << 12);

    if (scale == NG_GRAPHIC_SCALE_ONE) {
        if (g->dirty & (DIRTY_SHRINK | DIRTY_RANGE))
            queue_full_width(g);
    } else {
        u16 in_first = (shown > to_wrap) ? to_wrap : shown;
        queue_shrink((u16)(g->hw_first + head), in_first, x, step, g->scale_y);
        if (shown > to_wrap)
            queue_shrink(g->hw_first, (u16)(shown - to_wrap), second, step, g->scale_y);
    }
    if (g->dirty & (DIRTY_SHRINK | DIRTY_RANGE))
        pad_columns(g);

    place_columns(g, head, shown, left, FIX_INT(second), y);
}

/**
 * Hide the top of a tall graphic when it is far above the screen.
 *
 * Y counts 512 lines, so a sprite more than 288 lines above the top edge begins
 * again at the bottom of the screen. Only blank tiles prevent that.
 */
static void cut_top(NGGraphic *g) {
    u8 cut = 0;
    if (g->screen_y < (s16)SCREEN_HEIGHT - 512 && g->scale_y == NG_GRAPHIC_SCALE_ONE) {
        s16 rows = (s16)((SCREEN_HEIGHT - 512 - g->screen_y + TILE_SIZE - 1) >> TILE_SHIFT);
        cut = (rows < (s16)g->num_rows) ? (u8)rows : g->num_rows;
    }
    if (cut < g->cut_rows) {
        if (g->ring)
            load_columns(g, g->col_first, g->col_end);
        else
            load_columns(g, 0, (s16)g->hw_cols);
    }
    if (cut > g->cut_rows) {
        u16 address = (u16)(NG_SCB1_BASE + (g->hw_first << 6) + g->cut_rows * 2);
        for (u8 i = 0; i < g->hw_cols; i++, address = (u16)(address + 64))
            NGVramQFill(address, 1, 0, (u16)((cut - g->cut_rows) * 2));
    }
    g->cut_rows = cut;
}

static inline u8 needs_cut(const NGGraphic *g) {
    return (g->num_rows > MAX_SIMPLE_ROWS && g->num_rows < MAX_ROWS) ? 1 : 0;
}

static void draw_graphic(NGGraphic *g) {
    if (g->dirty & DIRTY_RANGE) {
        g->pad_rows = 0;
        g->cut_rows = 0;
    }
    if (g->shapes)
        draw_shape(g);
    else if (g->ring)
        draw_ring(g);
    else
        draw_fixed(g);
    if (needs_cut(g))
        cut_top(g);
    g->dirty = 0;
}

/* ============================================================
 * Frame
 * ============================================================ */

/* A graphic that moved, and has all its columns in one chain */
static inline __attribute__((always_inline)) void move_now(NGGraphic *g) {
    u16 sprite = g->hw_first;
    if ((g->dirty & (DIRTY_X | DIRTY_Y)) == (DIRTY_X | DIRTY_Y)) {
        u16 scb3 = NGSpriteSCB3((s16)(g->screen_y + g->offset_y), (u8)(g->scb3 & 0x3F));
        s16 x = (s16)(g->screen_x + g->offset_x);
        g->scb3 = scb3;
        g->head_x = x;
        NGVramQPut2((u16)(NG_SCB3_BASE + sprite), scb3, (u16)(NG_SCB4_BASE + sprite),
                    NGSpriteSCB4(x));
        return;
    }
    if (g->dirty & DIRTY_Y) {
        u16 scb3 = NGSpriteSCB3((s16)(g->screen_y + g->offset_y), (u8)(g->scb3 & 0x3F));
        g->scb3 = scb3;
        NGVramQPut((u16)(NG_SCB3_BASE + sprite), scb3);
    }
    if (g->dirty & DIRTY_X) {
        g->head_x = (s16)(g->screen_x + g->offset_x);
        NGVramQPut((u16)(NG_SCB4_BASE + sprite), NGSpriteSCB4(g->head_x));
    }
}

static void move_simple(NGGraphic *g) {
    move_now(g);
}

void NGGraphicSystemDraw(void) {
    if (!graphics_initialized)
        return;

    /* Which graphics need sprites, and how many. Those that only moved, which
     * is most of them, are done here. */
    NGGraphic **end = changed_end;
    NGGraphic **left = changed_list;
    for (NGGraphic **in = changed_list; in != end; in++) {
        NGGraphic *g = *in;
        if (g->simple && g->hw_first && !(g->dirty & (u8) ~(DIRTY_X | DIRTY_Y)) &&
            is_simple_on_screen(g)) {
            move_now(g);
            g->dirty = 0;
            g->queued = 0;
            continue;
        }
        *left++ = g;
        if (!g->active)
            continue;
        if (g->dirty & (DIRTY_WANTED | DIRTY_X | DIRTY_Y | DIRTY_SHRINK)) {
            u8 wanted = sprites_wanted(g);
            if (wanted != g->wanted) {
                u8 bit = (u8)(1u << band_of(g));
                u8 alone = !(bands_changed & bit);
                if (alone && g->band == NO_BAND && slip_in(g, wanted))
                    continue;
                if (alone && !wanted && g->hw_first && slip_out(g))
                    continue;
                g->wanted = wanted;
                bands_changed |= bit;
            }
        }
    }
    changed_end = left;

    for (u8 i = 0; bands_changed; i++) {
        u8 bit = (u8)(1u << i);
        if (bands_changed & bit) {
            bands_changed = (u8)(bands_changed & ~bit);
            assign_sprites(i);
        }
    }

    /* Upload everything but new animation frames, which can wait */
    NGGraphic **waiting = changed_list;
    for (NGGraphic **in = changed_list; in != changed_end; in++) {
        NGGraphic *g = *in;
        if (g->active && g->hw_first) {
            u8 new_frame = (g->dirty & (DIRTY_FRAME | DIRTY_TILES | DIRTY_RANGE)) == DIRTY_FRAME;
            if (new_frame && !g->ring) {
                u8 only_moved = !(g->dirty & (u8) ~(DIRTY_X | DIRTY_Y | DIRTY_FRAME));
                if (g->dirty != DIRTY_FRAME && !(g->quick_shape && only_moved)) {
                    if (g->simple && only_moved) {
                        move_simple(g);
                    } else {
                        g->dirty = (u8)(g->dirty & ~DIRTY_FRAME);
                        draw_graphic(g);
                    }
                    g->dirty = DIRTY_FRAME;
                }
                *waiting++ = g;
                continue;
            }
            draw_graphic(g);
        }
        g->dirty = 0;
        g->queued = 0;
    }

    _NGSpriteBatchDraw();

    /* The ones that waited longest are first on the list */
    changed_end = changed_list;
    for (NGGraphic **in = changed_list; in != waiting; in++) {
        NGGraphic *g = *in;
        if (NGVramQFree() < (u16)(g->frame_cost + FRAME_RESERVE) && !NGVramQIsEmpty()) {
            if (g->dirty != DIRTY_FRAME)
                move_simple(g);
            g->dirty = DIRTY_FRAME;
            *changed_end++ = g;
            continue;
        }
        g->cut_rows = 0;
        if (g->whole)
            _NGGraphicLoadFrame(g);
        else if (g->quick_shape)
            next_shape(g);
        else if (g->shapes)
            draw_shape(g);
        else
            load_columns(g, 0, (s16)g->hw_cols);
        if (needs_cut(g))
            cut_top(g);
        g->dirty = 0;
        g->queued = 0;
    }
    _NGGraphicShareLines();
}

void _NGGraphicSystemReserve(u8 count) {
    graphics = NGArenaSystemReserve(NGMulu16(count, sizeof(NGGraphic)));
    by_index = NGArenaSystemReserve((u32)count * sizeof(by_index[0]));
    changed_list = NGArenaSystemReserve((u32)count * sizeof(changed_list[0]));
    u16 *order = NGArenaSystemReserve((u32)count * LAYER_COUNT * sizeof(order[0]));
    _ng_graphic_limit = order ? count : 0;
    for (u8 i = 0; i < LAYER_COUNT; i++, order += count)
        bands[i].order = order;
}

void NGGraphicSystemInit(void) {
    for (u8 i = 0; i < _ng_graphic_limit; i++) {
        by_index[i] = &graphics[i];
        graphics[i].index = i;
        graphics[i].active = 0;
        graphics[i].queued = 0;
        graphics[i].hw_first = 0;
        graphics[i].band = NO_BAND;
    }
    _ng_graphic_flickers = 0;
    changed_end = changed_list;
    for (u8 i = 0; i < LAYER_COUNT; i++) {
        bands[i].count = 0;
        bands[i].dropped = 0;
    }
    NGVramQClear();
    NGGraphicSetBands(NULL);
    graphics_initialized = 1;
}

void NGGraphicSystemReset(void) {
    /* The next scene may take a while to load, so the sprites go now */
    NGVramQClear();
    NGSpriteHideRange(0, SPRITE_COUNT);

    for (u8 i = 0; i < _ng_graphic_limit; i++) {
        graphics[i].active = 0;
        graphics[i].queued = 0;
        graphics[i].hw_first = 0;
        graphics[i].band = NO_BAND;
    }
    _ng_graphic_flickers = 0;
    changed_end = changed_list;
    for (u8 i = 0; i < LAYER_COUNT; i++) {
        bands[i].count = 0;
        bands[i].dropped = 0;
    }
    bands_changed = 0;
    _NGSpriteBatchReset();
}

/* ============================================================
 * Lifecycle
 * ============================================================ */

/* Values that follow from the size, mode and source */
static void update_shape(NGGraphic *g) {
    u16 rows = pixels_to_tiles(g->display_height);
    g->num_cols = pixels_to_tiles(g->display_width);
    g->num_rows = (u8)((rows > MAX_ROWS) ? MAX_ROWS : rows);
    if (g->shapes) {
        g->num_cols = g->shape_columns;
        g->num_rows = g->shape_rows;
    }
    g->terrain = (g->tilemap16 && g->tile_mode == NG_GRAPHIC_TILE_CLIP && g->num_rows == MAX_ROWS &&
                  g->num_cols > SCREEN_WIDTH / TILE_SIZE)
                     ? 1
                     : 0;
    g->ring =
        (g->tile_mode == NG_GRAPHIC_TILE_INFINITE || g->terrain || g->num_cols > MAX_FIXED_COLS)
            ? 1
            : 0;
    update_extent(g);
    update_upload(g);
}

NGGraphic *NGGraphicCreate(const NGGraphicConfig *config) {
    if (!config || config->width == 0 || config->height == 0)
        return NULL;

    NGGraphic *g = graphics;
    const NGGraphic *end = graphics + _ng_graphic_limit;
    while (g != end && g->active)
        g++;
    if (g == end) {
        NG_LOG("no graphic: all %d are in use, see NGEngineInitWith()", _ng_graphic_limit);
        return NULL;
    }

    g->active = 1;
    g->dirty = 0;
    g->band = NO_BAND;
    g->wanted = 0;

    g->flicker = 0;
    g->left_out = 0;
    g->line_effect = 0;
    g->visible = 1;
    g->pause_behavior = NG_PAUSE_KEEP;
    g->pause_hidden = 0;
    g->layer = (u8)config->layer;
    g->z_order = config->z_order;
    g->flip = NG_GRAPHIC_FLIP_NONE;
    g->tile_mode = (u8)config->tile_mode;
    g->screen_x = 0;
    g->screen_y = 0;
    g->display_width = config->width;
    g->display_height = config->height;
    g->scale_x = NG_GRAPHIC_SCALE_ONE;
    g->scale_y = NG_GRAPHIC_SCALE_ONE;
    g->plan_scale = NG_GRAPHIC_SCALE_ONE;
    g->src_offset_x = 0;
    g->src_offset_y = 0;
    g->slice_top = TILE_SIZE;
    g->slice_bottom = TILE_SIZE;
    g->slice_left = TILE_SIZE;
    g->slice_right = TILE_SIZE;

    g->hw_first = 0;
    g->hw_cols = 0;
    g->pad_rows = 0;
    g->head = 0;
    g->shown = 0;
    g->col_first = 0;
    g->col_end = 0;
    g->row_first = 0;
    g->row_end = 0;
    g->row_base = 0;

    NGGraphicSetSourceRaw(g, 0, config->width, config->height, 0);
    touch(g, DIRTY_WANTED);
    return g;
}

void NGGraphicDestroy(NGGraphic *g) {
    if (!g || !g->active)
        return;
    NGGraphicSetFlicker(g, 0);
    leave_band(g);
    g->active = 0;
}

/* ============================================================
 * Source
 * ============================================================ */

/* Common part of the SetSource functions */
static void set_source(NGGraphic *g, u32 base_tile, u16 tiles_w, u16 tiles_h, u8 palette) {
    g->base_tile = base_tile;
    g->effective_base = base_tile;
    g->src_tiles_w = tiles_w;
    g->src_tiles_h = tiles_h;
    g->palette = palette;
    g->map_palette = palette;
    g->bank = NGBankGetCurrent();
    g->anim_frame = 0;
    g->scb1_map = NULL;
    g->frame_scb1 = NULL;
    g->shapes = NULL;
    g->offset_x = 0;
    g->offset_y = 0;
    g->tilemap16 = NULL;
    g->tile_to_palette = NULL;
    g->tile_to_palette_count = 0;
    g->tiles_per_frame = 0;
    g->zone_base_pal = 0;
    g->zone_count = 0;
    g->zone_width_tiles = 0;
    g->zone_split_row = 0;
}

static void collect_table(u8 *mask, const u8 *palettes, u16 count) {
    u8 last = 0;
    for (; count > 0; count--) {
        u8 palette = *palettes++;
        if (palette != last) {
            _NGPaletteMaskSet(mask, palette);
            last = palette;
        }
    }
}

static void collect_palettes(const NGGraphic *g, u8 *mask) {
    _NGPaletteMaskSet(mask, g->palette);
    u8 zones = (u8)(g->zone_split_row ? g->zone_count * 2 : g->zone_count);
    for (u8 z = 0; z < zones; z++)
        _NGPaletteMaskSet(mask, (u8)(g->zone_base_pal + z));
    if (g->tile_to_palette)
        collect_table(mask, g->tile_to_palette, g->tile_to_palette_count);
    if (g->scb1_map && g->palette == NG_PAL_PER_TILE) {
        const u32 *entries = g->frame_scb1;
        u16 count = g->tiles_per_frame;
        if (g->shapes) {
            entries = g->shape->tiles;
            count = (u16)(g->shape->columns * g->shape->rows);
        }
        u8 prev = NGBankOpen(entries, g->bank);
        const u16 *attr = (const u16 *)entries + 1;
        u8 last = 0;
        for (; count > 0; count--, attr += 2) {
            u8 palette = (u8)(*attr >> 8);
            if (palette != last) {
                _NGPaletteMaskSet(mask, palette);
                last = palette;
            }
        }
        NGBankClose(prev);
    }
}

void _NGGraphicCollectPalettes(u8 *mask) {
    for (u8 i = 0; i < _ng_graphic_limit; i++) {
        if (graphics[i].active && graphics[i].layer != NG_GRAPHIC_LAYER_UI)
            collect_palettes(&graphics[i], mask);
    }
    _NGSpriteBatchCollectPalettes(mask);
}

/* Lighting has to know the palettes on screen */
static void palettes_changed(const NGGraphic *g) {
    if (g->layer == NG_GRAPHIC_LAYER_UI)
        return;
    if (g->palette && !g->tile_to_palette && !g->zone_count && _NGPalIsShadowed(g->palette))
        return;
    collect_palettes(g, _ng_lighting_new_palettes);
    _ng_lighting_new = 1;
}

static void source_changed(NGGraphic *g) {
    palettes_changed(g);
    update_shape(g);
    touch(g, DIRTY_TILES | DIRTY_WANTED | DIRTY_X | DIRTY_Y);
}

void NGGraphicSetSource(NGGraphic *g, const NGVisualAsset *asset, u8 palette) {
    if (!g || !asset)
        return;

    set_source(g, asset->base_tile, asset->width_tiles, asset->height_tiles, palette);
    g->scb1_map = asset->tilemap;
    g->frame_scb1 = asset->tilemap;
    g->shapes = asset->shapes;
    g->shape = asset->shapes;
    g->hw_shape = asset->shapes;
    g->shape_columns = asset->shape_columns;
    g->shape_rows = asset->shape_rows;
    g->tiles_per_frame = asset->tiles_per_frame;
    g->map_palette = asset->palette;
    g->bank = asset->bank;
    source_changed(g);

    if (asset->palette_data && palette == asset->palette)
        NGPalQueueSet(palette, asset->palette_data);
}

void NGGraphicSetSourceRaw(NGGraphic *g, u32 base_tile, u16 src_width, u16 src_height, u8 palette) {
    if (!g)
        return;
    u16 tiles_w = pixels_to_tiles(src_width);
    u16 tiles_h = pixels_to_tiles(src_height);
    set_source(g, base_tile, tiles_w, tiles_h, palette);
    g->tiles_per_frame = (u16)(tiles_w * tiles_h);
    source_changed(g);
}

void NGGraphicSetSourceTilemap(NGGraphic *g, u32 base_tile, const u16 *tilemap, u16 map_width,
                               u16 map_height, const u8 *tile_to_palette, u16 tile_to_palette_count,
                               u8 palette) {
    if (!g)
        return;

    /* Lighting zones stay: they belong to the map's place on screen */
    u8 zone_base_pal = g->zone_base_pal;
    u8 zone_count = g->zone_count;
    u8 zone_width_tiles = g->zone_width_tiles;
    u8 zone_split_row = g->zone_split_row;
    set_source(g, base_tile, map_width, map_height, palette);
    g->tilemap16 = tilemap;
    g->tile_to_palette = tile_to_palette;
    g->tile_to_palette_count = tile_to_palette_count ? tile_to_palette_count : 256;
    g->zone_base_pal = zone_base_pal;
    g->zone_count = zone_count;
    g->zone_width_tiles = zone_width_tiles;
    g->zone_split_row = zone_split_row;
    source_changed(g);
}

void NGGraphicSetPalette(NGGraphic *g, u8 palette) {
    if (!g || g->palette == palette)
        return;
    g->palette = palette;
    palettes_changed(g);
    update_upload(g);
    touch(g, DIRTY_TILES);
}

void NGGraphicSetZonePalettes(NGGraphic *g, u8 base_pal, u8 zone_count, u8 zone_width_tiles) {
    if (!g)
        return;

    if (zone_count == 0 || zone_width_tiles == 0 || (u16)base_pal + zone_count > 256u) {
        g->zone_base_pal = 0;
        g->zone_count = 0;
        g->zone_width_tiles = 0;
        g->zone_split_row = 0;
    } else {
        g->zone_base_pal = base_pal;
        g->zone_count = zone_count;
        g->zone_width_tiles = zone_width_tiles;
        if ((u16)base_pal + zone_count * 2u > 256u)
            g->zone_split_row = 0;
        palettes_changed(g);
    }
    touch(g, DIRTY_TILES);
}

void NGGraphicSetZoneSplitRow(NGGraphic *g, u8 split_row) {
    if (!g)
        return;
    if (g->zone_count == 0 || (u16)g->zone_base_pal + g->zone_count * 2u > 256u)
        split_row = 0;
    g->zone_split_row = split_row;
    palettes_changed(g);
    touch(g, DIRTY_TILES);
}

void NGGraphicSetSourceOffset(NGGraphic *g, s16 x, s16 y) {
    if (!g || (g->src_offset_x == x && g->src_offset_y == y))
        return;

    /* Rings scroll by pixels, the others show another part of the source */
    u8 what = DIRTY_X | DIRTY_Y;
    if (!(g->terrain || g->tile_mode == NG_GRAPHIC_TILE_INFINITE)) {
        what = (((g->src_offset_x ^ x) | (g->src_offset_y ^ y)) >> TILE_SHIFT) ? DIRTY_TILES : 0;
    }
    g->src_offset_x = x;
    g->src_offset_y = y;
    if (what & DIRTY_TILES)
        update_upload(g);
    if (what)
        touch(g, what);
}

void NGGraphicSetFrame(NGGraphic *g, u16 frame) {
    if (!g || g->anim_frame == frame)
        return;
    g->anim_frame = frame;
    if (g->shapes) {
        g->shape = &g->shapes[frame];
    } else {
        u32 first = NGMulu16(frame, g->tiles_per_frame);
        if (g->scb1_map)
            g->frame_scb1 = g->scb1_map + first;
        else
            g->effective_base = g->base_tile + first;
    }
    touch(g, DIRTY_FRAME);
}

void NGGraphicInvalidateSource(NGGraphic *g) {
    if (g)
        touch(g, DIRTY_TILES);
}

void NGGraphicDirtyTile(NGGraphic *g, u16 tile_x, u16 tile_y) {
    if (!g || !g->hw_first || (g->dirty & (DIRTY_TILES | DIRTY_RANGE)))
        return;
    /* Tiles that are not loaded are read from the map when they are */
    s16 col = (s16)tile_x;
    s16 row = (s16)tile_y;
    if (!g->terrain) {
        if (!g->ring || g->tile_mode != NG_GRAPHIC_TILE_CLIP || g->src_offset_x || g->flip)
            touch(g, DIRTY_TILES);
        else if (col >= g->col_first && col < g->col_end)
            load_columns(g, col, (s16)(col + 1));
        return;
    }
    if (col >= g->col_first && col < g->col_end && row >= g->row_first && row < g->row_end &&
        tile_y < g->src_tiles_h)
        _NGGraphicLoadTile(g, col, row);
}

/* ============================================================
 * Transform and order
 * ============================================================ */

void NGGraphicSetPosition(NGGraphic *g, s16 x, s16 y) {
    if (g)
        graphic_move(g, x, y);
}

void _NGGraphicSetLineEffect(NGGraphic *g, u8 on) {
    if (g->line_effect == on)
        return;
    g->line_effect = on;
    touch(g, DIRTY_X | DIRTY_WANTED);
}

void NGGraphicSetSize(NGGraphic *g, u16 width, u16 height) {
    if (!g || (g->display_width == width && g->display_height == height))
        return;
    g->display_width = width;
    g->display_height = height;
    source_changed(g);
}

void NGGraphicSetScale(NGGraphic *g, u16 scale) {
    NGGraphicSetScaleXY(g, scale, scale);
}

static inline u16 clamp_scale(u16 scale) {
    if (scale > NG_GRAPHIC_SCALE_ONE)
        return NG_GRAPHIC_SCALE_ONE;
    return scale ? scale : 1;
}

void NGGraphicSetScaleXY(NGGraphic *g, u16 scale_x, u16 scale_y) {
    if (!g)
        return;
    scale_x = clamp_scale(scale_x);
    scale_y = clamp_scale(scale_y);
    if (g->scale_x != scale_x || g->scale_y != scale_y) {
        g->scale_x = scale_x;
        g->scale_y = scale_y;
        update_extent(g);
        touch(g, DIRTY_SHRINK);
    }
}

void _NGGraphicPlanScale(NGGraphic *g, u16 scale) {
    if (g && g->plan_scale != scale) {
        g->plan_scale = scale;
        touch(g, DIRTY_WANTED);
    }
}

void NGGraphicSetFlip(NGGraphic *g, NGGraphicFlip flip) {
    if (!g || g->flip == (u8)flip)
        return;
    g->flip = (u8)flip;
    update_upload(g);
    touch(g, DIRTY_TILES);
}

void NGGraphicSetZOrder(NGGraphic *g, u8 z) {
    if (!g || g->z_order == z)
        return;
    g->z_order = z;
    if (g->band != NO_BAND)
        bands_changed |= (u8)(1u << g->band);
}

void NGGraphicSetFlicker(NGGraphic *g, u8 enabled) {
    if (!g || g->flicker == (enabled ? 1 : 0))
        return;
    if (g->left_out && g->hw_first)
        NGVramQPut((u16)(NG_SCB3_BASE + g->hw_first), g->scb3);
    g->left_out = 0;
    g->flicker = enabled ? 1 : 0;
    if (g->hw_first)
        _ng_graphic_flickers = (u8)(_ng_graphic_flickers + (enabled ? 1 : -1));
}

void NGGraphicSetLayer(NGGraphic *g, NGGraphicLayer layer) {
    if (!g || g->layer == (u8)layer)
        return;
    leave_band(g);
    g->layer = (u8)layer;
    touch(g, DIRTY_WANTED);
}

void NGGraphicSetChainMode(NGGraphic *g, NGGraphicChainMode chain_mode) {
    (void)g;
    (void)chain_mode;
}

void NGGraphicSet9SliceBorders(NGGraphic *g, u8 top, u8 bottom, u8 left, u8 right) {
    if (!g)
        return;
    g->slice_top = top;
    g->slice_bottom = bottom;
    g->slice_left = left;
    g->slice_right = right;
    touch(g, DIRTY_TILES);
}

/* ============================================================
 * Visibility
 * ============================================================ */

void NGGraphicSetVisible(NGGraphic *g, u8 visible) {
    if (!g)
        return;
    visible = visible ? 1 : 0;
    /* What the game asks for while paused counts, not what the pause did */
    if (g->visible != visible || g->pause_hidden) {
        g->visible = visible;
        g->pause_hidden = 0;
        touch(g, DIRTY_WANTED);
    }
}

u8 NGGraphicIsVisible(const NGGraphic *g) {
    return (g && g->visible && !g->pause_hidden) ? 1 : 0;
}

void NGGraphicSetPauseBehavior(NGGraphic *g, u8 behavior) {
    if (!g)
        return;
    g->pause_behavior = (behavior == NG_PAUSE_HIDE) ? NG_PAUSE_HIDE : NG_PAUSE_KEEP;
}

void _NGGraphicApplyPause(u8 paused) {
    for (u8 i = 0; i < _ng_graphic_limit; i++) {
        NGGraphic *g = &graphics[i];
        u8 hidden = (paused && g->pause_behavior == NG_PAUSE_HIDE) ? 1 : 0;
        if (g->active && g->pause_hidden != hidden) {
            g->pause_hidden = hidden;
            touch(g, DIRTY_WANTED);
        }
    }
}

/* ============================================================
 * Manual control and queries
 * ============================================================ */

void NGGraphicCommit(NGGraphic *g) {
    if (g && g->active && g->hw_first && g->dirty)
        draw_graphic(g);
}

void NGGraphicInvalidate(NGGraphic *g) {
    if (g)
        touch(g, DIRTY_RANGE);
}

u16 NGGraphicGetWidth(const NGGraphic *g) {
    return g ? g->display_width : 0;
}

u16 NGGraphicGetHeight(const NGGraphic *g) {
    return g ? g->display_height : 0;
}

s16 NGGraphicGetX(const NGGraphic *g) {
    return g ? g->screen_x : 0;
}

s16 NGGraphicGetY(const NGGraphic *g) {
    return g ? g->screen_y : 0;
}

u8 NGGraphicGetSpriteRange(const NGGraphic *g, u16 *first_sprite, u8 *count) {
    if (!g || !g->hw_first)
        return 0;
    if (first_sprite)
        *first_sprite = g->hw_first;
    if (count)
        *count = g->hw_cols;
    return 1;
}

u8 NGGraphicGetRasterXInfo(const NGGraphic *g, NGGraphicRasterXInfo *info) {
    if (!g || !info || !g->hw_first || (g->dirty & DIRTY_RANGE))
        return 0;
    info->count = 1;
    info->sprite[0] = (u16)(g->hw_first + g->head);
    info->x[0] = g->head_x;
    if (has_second_chain(g)) {
        info->count = 2;
        info->sprite[1] = g->hw_first;
        info->x[1] = g->second_x;
    }
    return 1;
}
