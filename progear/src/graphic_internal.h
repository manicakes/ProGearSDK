/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file graphic_internal.h
 * @brief State shared by the parts of the graphics system (internal).
 *
 * - graphic.c: public API, sprite assignment, positions
 * - graphic_tiles.c: tile uploads
 * - graphic_slots.c: which hardware sprites each graphic gets
 * - sprite_batch.c: particles and projectiles
 *
 * Setters only record what changed and put the graphic on a list. Once per
 * frame NGGraphicSystemDraw() walks that list and queues the VRAM writes, so a
 * graphic that does not change costs nothing.
 *
 * All columns of a graphic are chained sprites, so moving it takes one X and
 * one Y write. Graphics wider than the screen use a ring: only the columns on
 * screen have sprites, and a column that leaves on one side is loaded with the
 * tiles that enter on the other. The ring is two chains, one from its leftmost
 * column to the last sprite and one from the first sprite.
 */

#ifndef GRAPHIC_INTERNAL_H
#define GRAPHIC_INTERNAL_H

#include <graphic.h>
#include <visual.h>
#include <ng_bank.h>
#include <ng_hardware.h>
#include <ng_math.h>
#include <ng_sprite.h>
#include <ng_vramq.h>

#define TILE_SHIFT 4
#define TILE_SIZE  (1 << TILE_SHIFT)
#define MAX_ROWS   NG_SPRITE_MAX_HEIGHT

/** Graphics up to this many columns have a sprite for each. A chain of 512
 *  pixels is the longest that does not run into itself. */
#define MAX_FIXED_COLS 32

/** Most sprites a ring uses: enough for the screen at 43% scale */
#define MAX_RING_COLS 49

/** @name What has to be uploaded */
/** @{ */
#define DIRTY_X      0x01 /**< Position of the columns */
#define DIRTY_Y      0x02 /**< Vertical position */
#define DIRTY_SHRINK 0x04 /**< Scale */
#define DIRTY_FRAME  0x08 /**< Tiles, but the old ones may stay for a frame */
#define DIRTY_TILES  0x10 /**< Tiles */
#define DIRTY_WANTED 0x20 /**< Whether it needs sprites, and how many */
#define DIRTY_RANGE  0x40 /**< Has new sprites: everything */
/** @} */

#define NO_BAND 0xFF

/** For can_simple */
#define SIMPLE_AT_FULL 1
#define SIMPLE_SCALED  2

/** Graphics up to this many columns can not reach both ends of the 512 pixels
 *  that X counts while a part of them is on screen */
#define MAX_SIMPLE_COLS 12

/** Graphics up to this many rows can not reach both ends of the 512 lines that Y
 *  counts, and those with all 32 rows are the same at both */
#define MAX_SIMPLE_ROWS 18

struct NGGraphic {
    /* Bookkeeping */
    u8 index;
    u8 active;
    u8 queued; /**< On the list of changed graphics */
    u8 dirty;  /**< DIRTY_* */
    u8 band;   /**< Band whose order this is in, or NO_BAND */
    u8 wanted; /**< Sprites it needs now (0 = hidden or off screen) */

    /* Requested by the game */
    u8 flicker; /**< May be left out in turn with others, see graphic_lines.c */
    u8 visible;
    u8 pause_behavior;
    u8 pause_hidden; /**< Hidden by an engine pause */
    u8 layer;
    u8 z_order;
    u8 flip;
    u8 tile_mode;
    u8 palette;
    u8 map_palette; /**< Palette that is in the entries of scb1_map */
    s16 screen_x;
    s16 screen_y;
    u16 display_width;
    u16 display_height;
    u16 scale_x; /**< 256 = 1.0x */
    u16 scale_y;
    s16 src_offset_x;
    s16 src_offset_y;
    u8 slice_top, slice_bottom, slice_left, slice_right;

    /* Source: one of scb1_map, tilemap16, or raw tiles from base_tile */
    u32 base_tile;
    const u32 *scb1_map;   /**< Packed SCB1 entries of all frames, column by column */
    const u32 *frame_scb1; /**< Those of the current frame */
    const u16 *tilemap16;  /**< Terrain map, row-major */
    const u8 *tile_to_palette;
    u16 tile_to_palette_count;
    u32 effective_base;         /**< First tile of the current frame */
    u8 bank;                    /**< P-ROM bank of the maps, if they are in one */
    const NGFrameShape *shapes; /**< Trimmed frames, or NULL */
    const NGFrameShape *shape;  /**< The current one */
    u8 shape_columns;           /**< Columns of the widest one */
    u8 shape_rows;              /**< Rows of the tallest one */
    u16 anim_frame;
    u16 tiles_per_frame;
    u16 src_tiles_w;
    u16 src_tiles_h;
    u8 zone_base_pal; /**< Palettes by map column, for lighting (count 0 = off) */
    u8 zone_count;
    u8 zone_width_tiles;
    u8 zone_split_row;

    /* Derived from the request */
    u16 num_cols;
    u8 num_rows;
    u8 spare;       /**< Lines of the last row that are below the graphic */
    u8 can_simple;  /**< SIMPLE_...: at which scales it is */
    u8 simple;      /**< Moves with one X and one Y write: one chain, fixed height field */
    u8 whole;       /**< Shows whole frames of a packed map, which are one block in ROM */
    u8 quick_shape; /**< Trimmed frames that next_shape() can show */
    u16 frame_cost; /**< Queue words for all its tiles */
    u16 full_w;     /**< Size in pixels at full scale, of whole frames if they are trimmed */
    u16 full_h;
    u8 ring;        /**< Columns share sprites as they scroll */
    u8 terrain;     /**< So do rows, in all 32 rows of the sprites */
    u16 plan_scale; /**< Have enough columns for this scale as well */

    /* What the hardware sprites hold */
    u16 hw_first; /**< First sprite, 0 = has none */
    u8 hw_cols;
    u8 pad_rows;   /**< Blank rows below the graphic */
    u8 cut_rows;   /**< Rows at its top that are blank, see cut_top() */
    u8 blank_from; /**< These rows of all its sprites are blank, for trimmed frames */
    u8 blank_to;
    u8 line_effect; /**< A raster effect moves its lines */
    u8 windowed;    /**< Only columns between these two places on the screen are shown */
    s16 window_left;
    s16 window_right;
    u16 scb3;     /**< Y and height of the chains */
    u8 left_out;  /**< Its sprites have no height, to make room on a line */
    u8 head;      /**< Sprite of the leftmost visible column */
    u8 shown;     /**< Visible columns */
    s16 head_x;   /**< X of the leftmost visible column */
    s16 second_x; /**< X of the second chain, if the ring wraps */
    s16 offset_x; /**< From screen_x to the first column, for trimmed frames */
    s16 offset_y;
    s16 box_w; /**< Size of what they show in pixels, not for terrain and rings. See fits() */
    s16 box_h;
    u8 parted; /**< Only some columns are shown: the others would come back on the other side */
    const NGFrameShape *hw_shape; /**< The trimmed frame that the sprites show */

    /* Ring only: map columns and rows loaded into the sprites */
    s16 col_first, col_end;
    s16 row_first, row_end;
    s16 anchor_col; /**< A map column... */
    u8 anchor_slot; /**< ...and the sprite that holds it */
    s16 row_base;   /**< A map row that is in tile row 0 */
};

/** @name All graphics */
/** @{ */
extern NGGraphic *_ng_graphics;
extern u8 _ng_graphic_limit;
extern u8 _ng_graphic_flickers; /**< How many of those with flicker have sprites */
/** @} */

/** Show only what is between two places on the screen. Not for terrain and trimmed frames. */
void _NGGraphicSetWindow(NGGraphic *g, s16 left, s16 right);

static inline s16 scale_px(s16 px, u16 scale) {
    return (scale == NG_GRAPHIC_SCALE_ONE) ? px : (s16)(NGMuls16(px, (s16)scale) >> 8);
}

static inline u16 pixels_to_tiles(u16 pixels) {
    return (u16)((pixels + TILE_SIZE - 1) >> TILE_SHIFT);
}

/** Do the map's entries have to be changed on the way to VRAM? */
static inline u8 changes_entries(const NGGraphic *g) {
    return (g->flip || (g->palette != NG_PAL_PER_TILE && g->palette != g->map_palette)) ? 1 : 0;
}

/** @name Changed graphics */
/** @{ */
extern NGGraphic **_ng_changed_end; /**< Where the next one goes */

static inline void touch(NGGraphic *g, u8 what) {
    g->dirty |= what;
    if (!g->queued) {
        g->queued = 1;
        *_ng_changed_end++ = g;
    }
}

static inline void graphic_move(NGGraphic *g, s16 x, s16 y) {
    u8 what = 0;
    if (g->screen_x != x) {
        g->screen_x = x;
        what = DIRTY_X;
    }
    if (g->screen_y != y) {
        g->screen_y = y;
        what |= DIRTY_Y;
    }
    if (what)
        touch(g, what);
}
/** @} */

/** The second chain of a ring starts at its first sprite */
static inline u8 has_second_chain(const NGGraphic *g) {
    return ((u16)g->head + g->shown > g->hw_cols) ? 1 : 0;
}

/** Sprite offset holding map column col, which is less than hw_cols away from
 *  the anchor. */
static inline u8 ring_slot(const NGGraphic *g, s16 col) {
    s16 slot = (s16)(g->anchor_slot + col - g->anchor_col);
    if (slot < 0)
        slot = (s16)(slot + g->hw_cols);
    else if (slot >= (s16)g->hw_cols)
        slot = (s16)(slot - g->hw_cols);
    return (u8)slot;
}

/* graphic_tiles.c */

/** Queue a frame of a graphic that has g->whole set. */
void _NGGraphicLoadFrame(const NGGraphic *g);

/** Queue the current trimmed frame of a graphic that has them. */
void _NGGraphicLoadShape(const NGGraphic *g);

/** Queue the tiles of columns [first, end) for the sprites that hold them. */
void _NGGraphicLoadColumns(const NGGraphic *g, s16 first, s16 end);

/** Queue one row of terrain for columns [first, end). */
void _NGGraphicLoadRow(const NGGraphic *g, s16 row, s16 first, s16 end);

/** Queue one tile of terrain that is loaded. */
void _NGGraphicLoadTile(const NGGraphic *g, s16 col, s16 row);

/* graphic_lines.c */

/** Hide some of the graphics that may flicker while a line has too many sprites. */
void _NGGraphicShareLines(void);

/* sprite_batch.c */

void _NGSpriteBatchSetBand(u16 first, u16 count);
void _NGSpriteBatchReset(void);
void _NGSpriteBatchDraw(void);

/** Mark the palettes of the batch in a bitmask. */
void _NGSpriteBatchCollectPalettes(u8 *mask);

/** Count batch sprites into a difference array of strips that are 1 << shift lines
 *  high: added at the first strip, taken off after the last. */
void _NGSpriteBatchAddLoad(s16 *delta, u8 shift);

#endif /* GRAPHIC_INTERNAL_H */
