/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file graphic.c
 * @brief NGGraphic sprite-group manager (see graphic.h).
 *
 * Implements NGGraphic on the NeoGeo LSPC sprite hardware via ng_sprite.h.
 *
 * Key implementation details:
 * - Graphics are stored in a static array and sorted for rendering
 * - Sprite indices are allocated sequentially during draw
 * - Layer determines chained vs independent column mode
 * - Dirty tracking minimizes VRAM writes
 */

#include <graphic.h>
#include <visual.h>
#include <lighting.h>
#include <engine.h>
#include <ng_sprite.h>
#include <ng_palette.h>
#include <ng_hardware.h>
#include <ng_interrupt.h>
#include <ng_string.h>

/* ============================================================
 * Constants
 * ============================================================ */

#define TILE_SIZE         16
#define TILE_SHIFT        4 /* log2(TILE_SIZE) for fast division */
#define MAX_SPRITE_HEIGHT 32
#define HW_SPRITE_COUNT   381 /* total hardware sprites (indices 0-380) */

/* Priority-banded hardware sprite allocation (indices 1..380; 0 reserved).
 * Each layer owns a dedicated contiguous band so spawning, destroying, or
 * Y-sorting entities NEVER shifts background, world, foreground, or UI sprites
 * (prevents cascading SCB1 redraws and keeps raster targets pinned). */
#define GRAPHIC_LAYER_COUNT 5

#define BAND_BG_FIRST    1
#define BAND_BG_END      117 /* 116 sprites: parallax backdrops */
#define BAND_WORLD_FIRST 117
#define BAND_WORLD_END   181 /* 64 sprites: terrain/tilemaps */
#define BAND_ENT_FIRST   181
#define BAND_ENT_END     297 /* 116 sprites: Y-sorted entities */
#define BAND_BATCH_FIRST 297
#define BAND_BATCH_END   333 /* 36 sprites: NGSpriteBatch particles/bullets */
#define BAND_FG_FIRST    333
#define BAND_FG_END      359 /* 26 sprites: foreground overlays */
#define BAND_UI_FIRST    359
#define BAND_UI_END      381 /* 22 sprites: sprite UI panels/cursors */

static const u16 band_start[GRAPHIC_LAYER_COUNT] = {
    BAND_BG_FIRST, BAND_WORLD_FIRST, BAND_ENT_FIRST, BAND_FG_FIRST, BAND_UI_FIRST,
};
static const u16 band_end[GRAPHIC_LAYER_COUNT] = {
    BAND_BG_END, BAND_WORLD_END, BAND_ENT_END, BAND_FG_END, BAND_UI_END,
};

/* Dirty flags */
#define DIRTY_SOURCE 0x01
#define DIRTY_SIZE   0x04
#define DIRTY_SHRINK 0x08
#define DIRTY_ALL    0xFF

#define GRAPHIC_MAX_DIRTY_TILES 8

/* ============================================================
 * Internal Structure
 * ============================================================ */

struct NGGraphic {
    /* === User-visible state === */

    /* Transform */
    s16 screen_x;
    s16 screen_y;
    u16 display_width;
    u16 display_height;
    u16 scale_x; /* 256 = 1.0x */
    u16 scale_y; /* 256 = 1.0x */
    NGGraphicFlip flip;

    /* Layer and ordering */
    NGGraphicLayer layer;
    u8 z_order;
    u8 chain_mode; /* NGGraphicChainMode */
    u8 visible;
    u8 culled;         /* sprites hidden because the graphic is off-screen */
    u8 pause_behavior; /* NG_PAUSE_KEEP or NG_PAUSE_HIDE */
    u8 pause_hidden;   /* 1 while hidden by an engine pause */

    /* Source configuration */
    u32 base_tile;
    u16 src_width;         /* Source width in pixels */
    u16 src_height;        /* Source height in pixels */
    const u32 *scb1_map;   /* Pre-packed 32-bit SCB1 entries for all frames, or NULL */
    const u32 *frame_scb1; /* Current frame slice of scb1_map */
    const u16 *tilemap16;  /* Row-major 16-bit tilemap (terrain), or NULL */
    const u8 *tile_to_palette;
    u16 tile_to_palette_count;
    u8 palette;
    u8 zone_base_pal;    /* Spatial horizontal palette zone base (0 = disabled) */
    u8 zone_count;       /* Number of cycling palette zones */
    u8 zone_width_tiles; /* Width of each zone in 16px tiles */
    u8 zone_split_row;   /* Optional vertical split row (0 = single band) */
    u16 anim_frame;
    u16 tiles_per_frame;
    s16 src_offset_x; /* Viewport offset into source */
    s16 src_offset_y;

    /* Precomputed values for fast tile lookup (avoids division in inner loop) */
    u16 src_tiles_w;    /* Source width in tiles */
    u16 src_tiles_h;    /* Source height in tiles */
    u32 effective_base; /* base_tile + (anim_frame * tiles_per_frame) */

    /* Tile mode and 9-slice */
    NGGraphicTileMode tile_mode;
    u8 slice_top;
    u8 slice_bottom;
    u8 slice_left;
    u8 slice_right;

    /* === Backend-managed state (hidden from user) === */

    /* Hardware resources */
    u16 hw_sprite_first;
    u8 hw_sprite_count;
    u8 hw_allocated;

    /* Infinite scroll state (circular buffer) */
    u8 scroll_leftmost;   /* Index of leftmost column (0 to num_cols-1) */
    u8 scroll_topmost;    /* Index of topmost row (0 to num_rows-1) for Y cycling */
    u8 tiles_loaded;      /* Tiles written flag */
    s16 scroll_offset;    /* Sub-tile offset (4 fractional bits) */
    s16 scroll_last_px;   /* Last scroll position for delta calc (X tile column) */
    s16 scroll_last_row;  /* Last Y tile row for delta calc */
    u16 scroll_last_scb3; /* Cached SCB3 value for Y optimization */

    /* Computed values (derived from display size and scale) */
    u8 num_cols; /* Sprite columns needed */
    u8 num_rows; /* Tile rows per column */

    /* Dirty tracking */
    u8 dirty;
    u8 active; /* Slot in use? */
    u8 dirty_tile_count;
    u16 dirty_tiles_x[GRAPHIC_MAX_DIRTY_TILES];
    u16 dirty_tiles_y[GRAPHIC_MAX_DIRTY_TILES];

    /* Cache for change detection */
    struct {
        u32 last_base_tile;
        u16 last_anim_frame;
        u8 last_palette;
        u8 last_flip;
        s16 last_src_offset_x;
        s16 last_src_offset_y;
        s16 last_screen_x;
        s16 last_screen_y;
        u16 last_display_width;
        u16 last_display_height;
        u16 last_scale_x;
        u16 last_scale_y;
        u16 last_hw_sprite;
        u8 last_visible_cols; /* For infinite scroll: columns rendered at current scale */
        u8 last_pad_rows;     /* Rows the SCB1 pad-to-32 was last written for (0xFF = pad
                                 invalid, e.g. after sprite reallocation) */
    } cache;
};

/* ============================================================
 * Static State
 * ============================================================ */

static NGGraphic graphics[NG_GRAPHIC_MAX];
static u8 graphics_initialized;

/* Sorted list of active graphic indices for rendering */
static u8 render_order[NG_GRAPHIC_MAX];
static u8 render_count;
static u8 render_order_dirty;

/* Per-band high-water marks of the previous frame's sprite allocation. */
static u16 prev_band_end[GRAPHIC_LAYER_COUNT] = {
    BAND_BG_END, BAND_WORLD_END, BAND_ENT_END, BAND_FG_END, BAND_UI_END,
};

/* Fast immediate-mode sprite batch (particles / projectiles) */
typedef struct {
    s16 x;
    s16 y;
    u32 scb1;
    u8 palette;
    u8 shrink_h;
    u8 shrink_v;
} BatchSprite;

static BatchSprite batch_sprites[NG_SPRITE_BATCH_MAX];
static u8 batch_count;
static u8 prev_batch_count = NG_SPRITE_BATCH_MAX;
static u8 last_drawn_batch_count;

static inline u8 graphic_is_chained(const NGGraphic *g) {
    if (g->chain_mode == NG_GRAPHIC_CHAIN_ON)
        return 1;
    if (g->chain_mode == NG_GRAPHIC_CHAIN_OFF)
        return 0;
    return (g->layer == NG_GRAPHIC_LAYER_ENTITY) ? 1 : 0;
}

/* ============================================================
 * Internal Helpers
 * ============================================================ */

static u8 pixels_to_tiles(u16 pixels) {
    return (u8)((pixels + TILE_SIZE - 1) >> TILE_SHIFT);
}

/**
 * Force a full hardware redraw of a graphic.
 * Used whenever the sprite range may hold another graphic's data (allocation
 * change, re-show after hide), so the SCB1 pad rows must be rewritten too.
 */
static void force_full_redraw(NGGraphic *g) {
    g->dirty = DIRTY_ALL;
    g->cache.last_pad_rows = 0xFF;
}

/**
 * Wrap a signed tile coordinate into [0, size) with a single division.
 * Called once per flush (or column) so the per-tile loops can wrap
 * incrementally instead of dividing per tile (DIVS is ~140 cycles).
 */
static u8 wrap_tile_coord(s16 v, u8 size) {
    s16 m = (s16)(v % (s16)size);
    if (m < 0)
        m = (s16)(m + size);
    return (u8)m;
}

/**
 * Calculate hardware shrink value from scale.
 * NeoGeo shrink: 255 = full size, 0 = invisible
 * Our scale: 256 = 1.0x, so shrink = scale - 1 (clamped)
 */
/**
 * Is the graphic entirely outside the visible screen?
 *
 * Hardware sprite coordinates are 9-bit, so an off-screen sprite does not stay
 * off-screen: a graphic 200-500 pixels left of the camera has its X masked to
 * 0-511 and reappears on the right of the display. Its boxes and world
 * position are unaffected, so it looks solid but cannot be touched. Anything
 * fully outside the screen must have its sprites hidden rather than written.
 *
 * Infinite-scroll layers are exempt: they are screen-covering by construction
 * and position their columns individually.
 */
static u8 graphic_is_offscreen(const NGGraphic *g) {
    if (g->tile_mode == NG_GRAPHIC_TILE_INFINITE) {
        return 0;
    }

    s16 tile_w = (s16)((TILE_SIZE * g->scale_x) >> 8);
    if (tile_w < 1) {
        tile_w = 1;
    }
    s16 tile_h = (s16)((TILE_SIZE * g->scale_y) >> 8);
    if (tile_h < 1) {
        tile_h = 1;
    }
    s16 w = (s16)((s16)g->num_cols * tile_w);
    s16 h = (s16)((s16)g->num_rows * tile_h);

    if (g->screen_x >= (s16)SCREEN_WIDTH || (s16)(g->screen_x + w) <= 0) {
        return 1;
    }
    if (g->screen_y >= (s16)SCREEN_HEIGHT || (s16)(g->screen_y + h) <= 0) {
        return 1;
    }
    return 0;
}

static u8 scale_to_shrink(u16 scale) {
    if (scale >= 256)
        return 255;
    if (scale == 0)
        return 0;
    return (u8)(scale - 1);
}

/**
 * Calculate combined SCB2 shrink value from scale.
 * Returns (h_shrink_8bit << 8) | v_shrink_8bit for NGSpriteShrinkSet.
 * NGSpriteShrinkSet distributes the 8-bit h_shrink across sprite columns
 * for smooth scaling (see Scaling_sprite_groups on NeoGeo dev wiki).
 */
static u16 scale_to_shrink_val(u16 scale_x, u16 scale_y) {
    return (u16)(((u16)scale_to_shrink(scale_x) << 8) | scale_to_shrink(scale_y));
}

/**
 * Compare function for sorting graphics by layer and z_order.
 * Returns <0 if a should render before b, >0 if after, 0 if equal.
 *
 * Uses explicit comparisons rather than subtraction: layer/z_order are u8,
 * so a subtraction cast to s8 would wrap for differences > 127 and corrupt
 * the sort order.
 */
static s8 compare_graphics(NGGraphic *a, NGGraphic *b) {
    if (a->layer != b->layer) {
        return a->layer < b->layer ? -1 : 1;
    }
    if (a->z_order != b->z_order) {
        return a->z_order < b->z_order ? -1 : 1;
    }
    return 0;
}

/**
 * Insertion sort render_order by layer and z.
 */
static void sort_render_order(void) {
    for (u8 i = 1; i < render_count; i++) {
        u8 key = render_order[i];
        NGGraphic *key_g = &graphics[key];

        s8 j = (s8)(i - 1);
        while (j >= 0 && compare_graphics(&graphics[render_order[j]], key_g) > 0) {
            render_order[j + 1] = render_order[j];
            j--;
        }
        render_order[j + 1] = key;
    }
}

/**
 * Rebuild render order from active graphics.
 */
static void rebuild_render_order(void) {
    render_count = 0;
    for (u8 i = 0; i < NG_GRAPHIC_MAX; i++) {
        if (graphics[i].active) {
            render_order[render_count++] = i;
        }
    }
    sort_render_order();
    render_order_dirty = 0;
}

/* ============================================================
 * Tile Writing (NeoGeo-specific)
 * ============================================================ */

/**
 * Get tile and attributes for column-major source (actors, backdrops).
 * Uses precomputed src_tiles_w/h and effective_base to avoid division/multiply in inner loop.
 */
static void get_tile_column_major(NGGraphic *g, u8 col, u8 row, u16 *out_tile, u16 *out_attr) {
    u16 src_tiles_w = g->src_tiles_w;
    u16 src_tiles_h = g->src_tiles_h;

    /* Apply source offset (in tiles) with proper negative handling */
    s16 offset_col = g->src_offset_x >> TILE_SHIFT;
    s16 offset_row = g->src_offset_y >> TILE_SHIFT;

    /* Handle tiling/repeat with proper modulo for negative values */
    s16 temp_col = (s16)(((s16)col + offset_col) % (s16)src_tiles_w);
    s16 temp_row = (s16)(((s16)row + offset_row) % (s16)src_tiles_h);
    if (temp_col < 0)
        temp_col += (s16)src_tiles_w;
    if (temp_row < 0)
        temp_row += (s16)src_tiles_h;
    u16 src_col = (u16)temp_col;
    u16 src_row = (u16)temp_row;

    /* Apply flip to source coordinates */
    if (g->flip & NG_GRAPHIC_FLIP_H) {
        src_col = (u16)(src_tiles_w - 1 - src_col);
    }
    if (g->flip & NG_GRAPHIC_FLIP_V) {
        src_row = (u16)(src_tiles_h - 1 - src_row);
    }

    /* Column-major: tile = effective_base + col * height + row (20-bit) */
    u32 tile20 = g->effective_base + (u32)src_col * src_tiles_h + src_row;

    /* Build attributes: palette + upper 4 tile bits + native flip bits */
    u8 hw_h_flip = (g->flip & NG_GRAPHIC_FLIP_H) ? 1 : 0;
    u8 hw_v_flip = (g->flip & NG_GRAPHIC_FLIP_V) ? 1 : 0;

    u8 pal = (g->tile_to_palette && (tile20 & 0xFFF) < g->tile_to_palette_count)
                 ? g->tile_to_palette[tile20 & 0xFFF]
                 : g->palette;
    u16 attr =
        (u16)(((u16)pal << 8) | (((tile20 >> 16) & 0x0Fu) << 4) | (hw_v_flip << 1) | hw_h_flip);

    *out_tile = (u16)tile20;
    *out_attr = attr;
}

/**
 * Compute hardware palette index for a tilemap lighting zone (including
 * optional two-band vertical split at g->zone_split_row), or 0 if disabled.
 */
static u8 tilemap_zone_pal(const NGGraphic *g, s16 src_col, s16 src_row) {
    if (g->zone_count == 0 || g->zone_width_tiles == 0) {
        return 0;
    }
    s16 w = (s16)g->zone_width_tiles;
    s16 gz = (src_col >= 0) ? (s16)(src_col / w) : (s16) - (((-src_col) + w - 1) / w);
    u8 z = wrap_tile_coord(gz, g->zone_count);
    u8 pal = (u8)(g->zone_base_pal + z);
    if (g->zone_split_row > 0 && src_row >= (s16)g->zone_split_row) {
        pal = (u8)(pal + g->zone_count);
    }
    return pal;
}

/**
 * Decode a 16-bit terrain tilemap entry into NeoGeo SCB1 (tile_lo, attr).
 * If zone_pal != 0 and the resolved tile palette equals default_pal, zone_pal
 * is substituted so spatially localized dynamic lighting can relight terrain
 * without overriding explicitly-assigned emissive tile palettes.
 */
static inline void decode_tilemap16_entry(u16 entry, u32 base_tile, const u8 *tile_to_palette,
                                          u16 pal_count, u8 default_pal, u8 zone_pal, u8 flip_xor,
                                          u16 *out_tile, u16 *out_attr) {
    u16 tile_offset = entry & NG_TILE_MASK;
    if (tile_offset == NG_TILE_EMPTY) {
        *out_tile = 0;
        *out_attr = 0;
        return;
    }

    u32 tile20 = base_tile + tile_offset;
    u8 pal =
        (tile_to_palette && tile_offset < pal_count) ? tile_to_palette[tile_offset] : default_pal;
    if (zone_pal && pal == default_pal) {
        pal = zone_pal;
    }
    u16 attr = (u16)(((u16)pal << 8) | (((tile20 >> 16) & 0x0Fu) << 4));
    if (entry & NG_TILE_HFLIP)
        attr |= 0x01;
    if (entry & NG_TILE_VFLIP)
        attr |= 0x02;
    if (entry & NG_TILE_AUTOANIM_4)
        attr |= 0x04;
    if (entry & NG_TILE_AUTOANIM_8)
        attr |= 0x08;
    attr ^= flip_xor;

    *out_tile = (u16)tile20;
    *out_attr = attr;
}

/**
 * Get tile and attributes for row-major tilemap (visual assets, terrain, UI).
 * Uses precomputed src_tiles_w/h and frame_scb1/effective_base.
 */
static void get_tile_row_major(NGGraphic *g, u8 col, u8 row, u16 *out_tile, u16 *out_attr) {
    if (!g->frame_scb1 && !g->tilemap16) {
        get_tile_column_major(g, col, row, out_tile, out_attr);
        return;
    }

    u16 src_tiles_w = g->src_tiles_w;
    u16 src_tiles_h = g->src_tiles_h;

    /* Mirror the graphic by reading its columns/rows in reverse and toggling
     * each tile's hardware flip bit. */
    if (g->flip & NG_GRAPHIC_FLIP_H) {
        col = (u8)(g->num_cols - 1 - col);
    }
    if (g->flip & NG_GRAPHIC_FLIP_V) {
        row = (u8)(g->num_rows - 1 - row);
    }

    /* Apply source offset (in tiles) with proper negative handling */
    s16 offset_col = g->src_offset_x >> TILE_SHIFT;
    s16 offset_row = g->src_offset_y >> TILE_SHIFT;

    /* Map to source coordinates */
    s16 temp_col = (s16)col + offset_col;
    s16 temp_row = (s16)row + offset_row;

    /* Clip mode: check bounds */
    if (g->tile_mode == NG_GRAPHIC_TILE_CLIP) {
        if (temp_col < 0 || temp_col >= (s16)src_tiles_w || temp_row < 0 ||
            temp_row >= (s16)src_tiles_h) {
            *out_tile = 0;
            *out_attr = 0;
            return;
        }
    } else {
        /* Repeat mode with proper modulo for negative values */
        temp_col = temp_col % (s16)src_tiles_w;
        temp_row = temp_row % (s16)src_tiles_h;
        if (temp_col < 0)
            temp_col += (s16)src_tiles_w;
        if (temp_row < 0)
            temp_row += (s16)src_tiles_h;
    }

    /* Row-major: index = row * width + col */
    u32 idx = (u32)(u16)temp_row * src_tiles_w + (u16)temp_col;

    u8 flip_xor = (u8)(((g->flip & NG_GRAPHIC_FLIP_H) ? 0x01 : 0) |
                       ((g->flip & NG_GRAPHIC_FLIP_V) ? 0x02 : 0));

    if (g->frame_scb1) {
        u32 entry = g->frame_scb1[idx];
        u16 tile_lo = NG_SCB1_TILE_LO(entry);
        u16 attr_word = (u16)entry;
        if (tile_lo == 0 && (attr_word & 0x00F0u) == 0) {
            *out_tile = 0;
            *out_attr = 0;
            return;
        }
        u16 pal_bits = (g->palette == NG_PAL_PER_TILE) ? (u16)(attr_word & 0xFF00u)
                                                       : (u16)((u16)g->palette << 8);
        *out_tile = tile_lo;
        *out_attr = (u16)(pal_bits | ((attr_word & 0x00FFu) ^ flip_xor));
        return;
    }

    decode_tilemap16_entry(g->tilemap16[idx], g->effective_base, g->tile_to_palette,
                           g->tile_to_palette_count, g->palette,
                           tilemap_zone_pal(g, temp_col, temp_row), flip_xor, out_tile, out_attr);
}

/* At most 2 blank guard rows after num_rows are ever sampled by hardware even
 * when shrunk vertically to 33% scale (saves up to 56 VRAM writes/column vs
 * clearing all the way to row 32). */
static inline u8 scb1_pad_words(u8 rows_written) {
    if (rows_written >= 32)
        return 0;
    u8 rem = (u8)(32 - rows_written);
    if (rem > 2)
        rem = 2;
    return (u8)(rem * 2);
}

/**
 * Fast path for visual assets with pre-packed 32-bit SCB1 tilemaps.
 * Handles H/V flip and repeating with zero divisions or modulos.
 */
static void flush_tiles_tilemap_fast(NGGraphic *g) {
    NG_VRAM_DECLARE_BASE();

    u16 first_sprite = g->hw_sprite_first;
    u16 src_tiles_w = g->src_tiles_w;
    u16 src_tiles_h = g->src_tiles_h;
    u8 num_cols = g->num_cols;
    u8 num_rows = g->num_rows;
    const u32 *frame_map = g->frame_scb1;
    u16 base_attr = (u16)((u16)g->palette << 8);
    u8 flip_h = (g->flip & NG_GRAPHIC_FLIP_H) != 0;
    u8 flip_v = (g->flip & NG_GRAPHIC_FLIP_V) != 0;
    u16 flip_xor = (u16)((flip_h ? 0x01u : 0u) | (flip_v ? 0x02u : 0u));
    u8 need_pad = (g->cache.last_pad_rows != num_rows);
    u8 pad_w = need_pad ? scb1_pad_words(num_rows) : 0;

    /* Common 1:1 sprite case (actors, UI): pure pointer stepping, zero branches */
    if (num_cols == src_tiles_w && num_rows == src_tiles_h) {
        s16 row_step = flip_v ? -(s16)src_tiles_w : (s16)src_tiles_w;
        u16 row_start = flip_v ? (u16)((src_tiles_h - 1u) * src_tiles_w) : 0;
        s16 col_step = flip_h ? -1 : 1;
        u16 src_col = flip_h ? (u16)(src_tiles_w - 1u) : 0;

        for (u8 col = 0; col < num_cols; col++) {
            NG_VRAM_SETUP_FAST(NG_SCB1_BASE + ((first_sprite + col) * 64), 1);

            const u32 *p = frame_map + row_start + src_col;
            if (flip_xor == 0) {
                for (u8 row = 0; row < num_rows; row++) {
                    u32 entry = *p;
                    p += row_step;
                    NG_VRAM_WRITE_FAST((u16)(entry >> 16));
                    NG_VRAM_WRITE_FAST((u16)(base_attr | (u16)entry));
                }
            } else {
                for (u8 row = 0; row < num_rows; row++) {
                    u32 entry = *p;
                    p += row_step;
                    NG_VRAM_WRITE_FAST((u16)(entry >> 16));
                    NG_VRAM_WRITE_FAST((u16)(base_attr | ((u16)entry ^ flip_xor)));
                }
            }

            if (pad_w) {
                NG_VRAM_CLEAR_FAST(pad_w);
            }
            src_col = (u16)((s16)src_col + col_step);
        }

        g->cache.last_pad_rows = num_rows;
        return;
    }

    /* Repeating tilemap case (tiled backdrops / resized actors): incremental wrap */
    u16 src_col = 0;
    if (flip_h) {
        u16 rem = (u16)(num_cols - 1u);
        while (rem >= src_tiles_w)
            rem = (u16)(rem - src_tiles_w);
        src_col = rem;
    }
    u16 start_row = 0;
    if (flip_v) {
        u16 rem = (u16)(num_rows - 1u);
        while (rem >= src_tiles_h)
            rem = (u16)(rem - src_tiles_h);
        start_row = rem;
    }

    for (u8 col = 0; col < num_cols; col++) {
        NG_VRAM_SETUP_FAST(NG_SCB1_BASE + ((first_sprite + col) * 64), 1);

        u16 src_row = start_row;
        u16 idx = (u16)(src_row * src_tiles_w + src_col);
        for (u8 row = 0; row < num_rows; row++) {
            u32 entry = frame_map[idx];
            NG_VRAM_WRITE_FAST((u16)(entry >> 16));
            NG_VRAM_WRITE_FAST((u16)(base_attr | ((u16)entry ^ flip_xor)));

            if (flip_v) {
                if (src_row == 0) {
                    src_row = (u16)(src_tiles_h - 1u);
                    idx = (u16)(src_row * src_tiles_w + src_col);
                } else {
                    src_row--;
                    idx = (u16)(idx - src_tiles_w);
                }
            } else {
                src_row++;
                if (src_row == src_tiles_h) {
                    src_row = 0;
                    idx = src_col;
                } else {
                    idx = (u16)(idx + src_tiles_w);
                }
            }
        }

        if (pad_w) {
            NG_VRAM_CLEAR_FAST(pad_w);
        }

        if (flip_h) {
            src_col = (src_col == 0) ? (u16)(src_tiles_w - 1u) : (u16)(src_col - 1u);
        } else {
            src_col++;
            if (src_col == src_tiles_w)
                src_col = 0;
        }
    }

    g->cache.last_pad_rows = num_rows;
}

/**
 * Write tiles for column-major sources (no tilemap): raw procedural graphics.
 */
static void flush_tiles_column_major(NGGraphic *g) {
    NG_VRAM_DECLARE_BASE();

    u16 first_sprite = g->hw_sprite_first;
    u8 src_tiles_w = (u8)g->src_tiles_w;
    u8 src_tiles_h = (u8)g->src_tiles_h;
    u8 num_rows = g->num_rows;
    const u8 *tile_to_palette = g->tile_to_palette;
    u16 pal_count = g->tile_to_palette_count;

    u8 flip_h = (g->flip & NG_GRAPHIC_FLIP_H) != 0;
    u8 flip_v = (g->flip & NG_GRAPHIC_FLIP_V) != 0;

    /* Native C-ROM orientation: h_flip=0 is normal, h_flip=1 is horizontally mirrored */
    u16 base_attr = (u16)(((u16)g->palette << 8) | (flip_v ? 0x02 : 0) | (flip_h ? 0x01 : 0));

    u8 start_col = wrap_tile_coord((s16)(g->src_offset_x >> TILE_SHIFT), src_tiles_w);
    u8 start_row = wrap_tile_coord((s16)(g->src_offset_y >> TILE_SHIFT), src_tiles_h);
    u8 need_pad = (g->cache.last_pad_rows != num_rows);

    u8 src_col = start_col;
    for (u8 col = 0; col < g->num_cols; col++) {
        u8 eff_col = flip_h ? (u8)(src_tiles_w - 1 - src_col) : src_col;

        /* Column-major: tile = effective_base + col * height + row */
        u32 col_base = g->effective_base + (u32)((u16)eff_col * src_tiles_h);

        NG_VRAM_SETUP_FAST(NG_SCB1_BASE + ((first_sprite + col) * 64), 1);

        u8 src_row = start_row;
        for (u8 row = 0; row < num_rows; row++) {
            u8 eff_row = flip_v ? (u8)(src_tiles_h - 1 - src_row) : src_row;
            u32 tile20 = col_base + eff_row;

            u16 attr = (u16)(base_attr | (((tile20 >> 16) & 0x0Fu) << 4));
            if (tile_to_palette && (tile20 & 0xFFF) < pal_count) {
                attr = (u16)(((u16)tile_to_palette[tile20 & 0xFFF] << 8) | (u8)attr);
            }

            NG_VRAM_WRITE_FAST((u16)tile20);
            NG_VRAM_WRITE_FAST(attr);

            src_row++;
            if (src_row == src_tiles_h)
                src_row = 0;
        }

        if (need_pad) {
            u8 pad_w = scb1_pad_words(num_rows);
            if (pad_w)
                NG_VRAM_CLEAR_FAST(pad_w);
        }

        src_col++;
        if (src_col == src_tiles_w)
            src_col = 0;
    }

    g->cache.last_pad_rows = num_rows;
}

/**
 * Write tiles for standard/repeat mode.
 * Uses fast path when possible, falls back to generic path otherwise.
 */
static void flush_tiles_standard(NGGraphic *g) {
    /* Fast path: pre-packed SCB1 visual assets without tile offsets (supports H/V flip) */
    if (g->frame_scb1 && g->src_offset_x == 0 && g->src_offset_y == 0) {
        flush_tiles_tilemap_fast(g);
        return;
    }

    /* Column-major sources (no tilemap) have their own divide-free loop */
    if (!g->frame_scb1 && !g->tilemap16) {
        flush_tiles_column_major(g);
        return;
    }

    /* Generic path: row-major tilemaps with flip, offset, or per-tile palettes */
    NG_VRAM_DECLARE_BASE();
    u16 first_sprite = g->hw_sprite_first;
    u8 need_pad = (g->cache.last_pad_rows != g->num_rows);

    for (u8 col = 0; col < g->num_cols; col++) {
        /* Set VRAM address for this sprite column */
        NG_VRAM_SETUP_FAST(NG_SCB1_BASE + ((first_sprite + col) * 64), 1);

        for (u8 row = 0; row < g->num_rows; row++) {
            u16 tile, attr;
            get_tile_row_major(g, col, row, &tile, &attr);

            /* Write tile and attr (auto-increment handles addressing) */
            NG_VRAM_WRITE_FAST(tile);
            NG_VRAM_WRITE_FAST(attr);
        }

        /* Pad up to 2 blank guard rows */
        if (need_pad) {
            u8 pad_w = scb1_pad_words(g->num_rows);
            if (pad_w)
                NG_VRAM_CLEAR_FAST(pad_w);
        }
    }

    g->cache.last_pad_rows = g->num_rows;
}

/**
 * Write tiles for 9-slice mode.
 * Optimized to use direct VRAM writes instead of function calls.
 */
static void flush_tiles_9slice(NGGraphic *g) {
    NG_VRAM_DECLARE_BASE();

    u16 first_sprite = g->hw_sprite_first;
    u8 src_tiles_w = (u8)g->src_tiles_w;
    u8 src_tiles_h = (u8)g->src_tiles_h;

    /* Convert pixel borders to tile borders */
    u8 top_rows = pixels_to_tiles(g->slice_top);
    u8 bottom_rows = pixels_to_tiles(g->slice_bottom);
    u8 left_cols = pixels_to_tiles(g->slice_left);
    u8 right_cols = pixels_to_tiles(g->slice_right);

    if (left_cols + right_cols > src_tiles_w) {
        left_cols = (u8)(src_tiles_w >> 1);
        right_cols = (u8)(src_tiles_w - left_cols);
    }
    u8 middle_cols = (u8)(src_tiles_w - left_cols - right_cols);

    /* Calculate vertical stretching */
    u8 extra_rows = 0;
    if (g->num_rows > src_tiles_h) {
        extra_rows = (u8)(g->num_rows - src_tiles_h);
    }

    u8 stretch_row = top_rows;
    u8 middle_end = (u8)(src_tiles_h - bottom_rows);
    u8 final_rows = 32;

    for (u8 col = 0; col < g->num_cols; col++) {
        /* Map output column to source column with horizontal 9-slice stretching */
        u8 src_col;
        if (col < left_cols) {
            src_col = col;
        } else if (col >= (u8)(g->num_cols - right_cols)) {
            src_col = (u8)(src_tiles_w - (g->num_cols - col));
        } else if (middle_cols > 0) {
            src_col = (u8)(left_cols + ((col - left_cols) % middle_cols));
        } else {
            src_col = left_cols;
        }
        if (src_col >= src_tiles_w) {
            src_col = (u8)(src_tiles_w - 1);
        }

        /* Set VRAM address for this sprite column (SCB1 base + sprite * 64) */
        NG_VRAM_SETUP_FAST(NG_SCB1_BASE + ((first_sprite + col) * 64), 1);

        u8 rows_written = 0;

        /* Top rows */
        for (u8 r = 0; r < top_rows && r < src_tiles_h; r++) {
            u16 tile, attr;
            get_tile_row_major(g, src_col, r, &tile, &attr);
            NG_VRAM_WRITE_FAST(tile);
            NG_VRAM_WRITE_FAST(attr);
            rows_written++;
        }

        /* Middle rows with stretching */
        for (u8 r = top_rows; r < middle_end; r++) {
            u16 tile, attr;
            get_tile_row_major(g, src_col, r, &tile, &attr);
            NG_VRAM_WRITE_FAST(tile);
            NG_VRAM_WRITE_FAST(attr);
            rows_written++;

            /* Repeat stretch row - reuse tile/attr already fetched above */
            if (r == stretch_row) {
                for (u8 e = 0; e < extra_rows; e++) {
                    NG_VRAM_WRITE_FAST(tile);
                    NG_VRAM_WRITE_FAST(attr);
                    rows_written++;
                }
            }
        }

        /* Bottom rows */
        for (u8 r = middle_end; r < src_tiles_h; r++) {
            u16 tile, attr;
            get_tile_row_major(g, src_col, r, &tile, &attr);
            NG_VRAM_WRITE_FAST(tile);
            NG_VRAM_WRITE_FAST(attr);
            rows_written++;
        }

        /* Pad up to 2 blank guard rows (skipped while pad is already clean) */
        if (g->cache.last_pad_rows != rows_written) {
            u8 pad_w = scb1_pad_words(rows_written);
            if (pad_w)
                NG_VRAM_CLEAR_FAST(pad_w);
        }
        final_rows = rows_written;
    }

    g->cache.last_pad_rows = final_rows;
}

/* ============================================================
 * Infinite Scroll (Circular Buffer)
 * ============================================================ */

#define SCROLL_FRAC_BITS 4
#define SCROLL_FIX(x)    ((s16)((x) << SCROLL_FRAC_BITS))
#define SCROLL_INT(x)    ((s16)((x) >> SCROLL_FRAC_BITS))

/**
 * Update X positions for infinite scroll using circular buffer.
 * Only writes SCB4 for visible_cols sprites - saves bandwidth at higher zoom.
 *
 * @param g            The graphic
 * @param pixel_diff   Pixels scrolled since last update
 * @param tile_width   Current tile width based on scale
 * @param visible_cols Number of columns to actually render (may be less than num_cols)
 */
static void update_scroll_positions_limited(NGGraphic *g, s16 pixel_diff, s16 tile_width,
                                            u8 visible_cols) {
    s16 tile_width_fixed = SCROLL_FIX(tile_width);

    /* Update scroll offset by pixel delta */
    g->scroll_offset = (s16)(g->scroll_offset - SCROLL_FIX(pixel_diff));

    /* Wrap the leftmost pointer when crossing tile boundaries.
     *
     * These walk one tile per iteration, so the cost is proportional to how
     * far the layer moved. That is fine while scrolling (a pixel or two a
     * frame) but not when the camera jumps: a parallax layer can shift
     * hundreds of pixels in one frame, and with several layers the loops can
     * run long enough to miss the watchdog and reset the machine. The offset
     * only matters modulo the tile width, so fold large jumps arithmetically
     * and let the loops handle the remainder. */
    if (tile_width_fixed > 0) {
        if (g->scroll_offset <= 0) {
            s16 tiles = (s16)((-g->scroll_offset) / tile_width_fixed + 1);
            g->scroll_offset = (s16)(g->scroll_offset + tiles * tile_width_fixed);
            if (visible_cols > 0) {
                g->scroll_leftmost = (u8)((g->scroll_leftmost + tiles) % visible_cols);
            }
        } else if (g->scroll_offset > tile_width_fixed * 2) {
            s16 tiles = (s16)((g->scroll_offset - tile_width_fixed * 2) / tile_width_fixed + 1);
            g->scroll_offset = (s16)(g->scroll_offset - tiles * tile_width_fixed);
            if (visible_cols > 0) {
                s16 back = (s16)(tiles % (s16)visible_cols);
                g->scroll_leftmost =
                    (u8)((g->scroll_leftmost + (s16)visible_cols - back) % visible_cols);
            }
        }
    }

    /* Calculate X positions mathematically from scroll state */
    s16 base_left_x = (s16)(SCROLL_INT(g->scroll_offset) - 2 * tile_width);

    NGSpriteXBegin(g->hw_sprite_first);

    /* Advance X incrementally by tile_width instead of multiplying per column */
    u8 screen_col = (u8)(visible_cols - g->scroll_leftmost);
    if (screen_col == visible_cols)
        screen_col = 0;
    s16 x = (s16)(base_left_x + (s16)((s16)screen_col * tile_width));
    for (u8 i = 0; i < visible_cols; i++) {
        NGSpriteXWriteNext(x);
        screen_col++;
        if (screen_col == visible_cols) {
            screen_col = 0;
            x = base_left_x;
        } else {
            x = (s16)(x + tile_width);
        }
    }
}

/**
 * Calculate number of visible columns needed at current scale.
 * Always renders complete copies of the asset (no partial repetitions).
 * This ensures seamless tiling without cut-off text/graphics.
 */
static u8 calc_visible_cols(u8 max_cols, u8 src_tiles_w, s16 tile_width) {
    /* Columns needed to fill screen = ceil(screen_width / tile_width) + 2 buffer */
    u8 screen_cols = (u8)(((SCREEN_WIDTH + tile_width - 1) / tile_width) + 2);
    /* Round up to multiple of asset width for complete repetitions */
    u8 repetitions = (u8)((screen_cols + src_tiles_w - 1) / src_tiles_w);
    u8 needed = repetitions * src_tiles_w;
    return (needed > max_cols) ? max_cols : needed;
}

/**
 * Flush infinite scroll graphic - optimized for scrolling backdrops.
 * Tiles are written once, scrolling only updates X positions.
 * Only renders columns needed at current zoom level to save sprites.
 */
static void flush_infinite_scroll(NGGraphic *g) {
    u8 first_draw = (g->hw_sprite_first != g->cache.last_hw_sprite);

    /* Fast path: static infinite layer with no scroll, Y, scale, or source change */
    if (g->tiles_loaded && !first_draw && g->dirty == 0 && g->scale_x == g->cache.last_scale_x &&
        g->scale_y == g->cache.last_scale_y && g->screen_y == g->cache.last_screen_y &&
        g->src_offset_x == g->scroll_last_px) {
        return;
    }

    /* Detect sprite reallocation - need to reload tiles. A forced full
     * invalidation (re-show, NGGraphicInvalidate) also means the sprite range
     * may hold another graphic's tiles, even at the same first index. */
    if (g->tiles_loaded && (first_draw || g->dirty == DIRTY_ALL)) {
        g->tiles_loaded = 0;
    }

    s16 tile_width = (s16)((TILE_SIZE * g->scale_x) >> 8);
    if (tile_width < 1)
        tile_width = 1;

    /* Calculate how many columns are actually visible at current scale */
    u8 visible_cols = calc_visible_cols(g->num_cols, (u8)g->src_tiles_w, tile_width);

    /* First draw or tiles invalidated - write tiles once */
    if (!g->tiles_loaded) {
        /* SCB1: Write tile data for all columns (needed for zoom out) */
        flush_tiles_standard(g);

        /* SCB2: Shrink values for visible columns only */
        NGSpriteShrinkSet(g->hw_sprite_first, visible_cols,
                          scale_to_shrink_val(g->scale_x, g->scale_y));

        /* SCB3: Set Y/height for visible columns, hide extras */
        u8 shrink_y = scale_to_shrink(g->scale_y);
        u8 hw_height = NGSpriteAdjustedHeight(g->num_rows, shrink_y);
        NGSpriteYSetUniform(g->hw_sprite_first, visible_cols, g->screen_y, hw_height);
        if (visible_cols < g->num_cols) {
            NGSpriteHideRange(g->hw_sprite_first + visible_cols, g->num_cols - visible_cols);
        }

        /* SCB4: Initial X positions - start one tile left for buffer */
        NGSpriteXSetSpaced(g->hw_sprite_first, visible_cols, -tile_width, tile_width);

        /* Initialize scroll state */
        g->scroll_leftmost = 0;
        g->scroll_offset = SCROLL_FIX(tile_width); /* Start mid-range */
        g->scroll_last_px = g->src_offset_x;
        g->scroll_last_scb3 = 0xFFFF;
        g->tiles_loaded = 1;
        g->cache.last_visible_cols = visible_cols;

        g->cache.last_scale_x = g->scale_x;
        g->cache.last_scale_y = g->scale_y;
        g->cache.last_hw_sprite = g->hw_sprite_first;
    }

    /* Handle scale changes without resetting scroll phase */
    if (g->scale_x != g->cache.last_scale_x || g->scale_y != g->cache.last_scale_y) {
        tile_width = (s16)((TILE_SIZE * g->scale_x) >> 8);
        if (tile_width < 1)
            tile_width = 1;
        visible_cols = calc_visible_cols(g->num_cols, (u8)g->src_tiles_w, tile_width);

        /* SCB2: Update shrink for visible columns */
        NGSpriteShrinkSet(g->hw_sprite_first, visible_cols,
                          scale_to_shrink_val(g->scale_x, g->scale_y));

        /* SCB3: Update Y/height for visible columns, hide/show as needed */
        u8 shrink_y = scale_to_shrink(g->scale_y);
        u8 hw_height = NGSpriteAdjustedHeight(g->num_rows, shrink_y);
        NGSpriteYSetUniform(g->hw_sprite_first, visible_cols, g->screen_y, hw_height);
        if (visible_cols < g->num_cols) {
            NGSpriteHideRange(g->hw_sprite_first + visible_cols, g->num_cols - visible_cols);
        }

        /* SCB4: Preserve scroll phase across scale transitions (avoiding 32-bit div) */
        u16 period_px = (u16)((u16)visible_cols * (u16)tile_width);
        u16 phase = 0;
        if (period_px > 0) {
            s32 scaled_px = ((s32)g->src_offset_x * (s32)g->scale_x) >> 8;
            u32 abs_px = (scaled_px < 0) ? (u32)(-scaled_px) : (u32)scaled_px;
            u16 q, rem;
            if (abs_px < 0x10000u) {
                NG_DIVU16(abs_px, period_px, q, rem);
                (void)q;
            } else {
                rem = (u16)(abs_px % period_px);
            }
            phase = (scaled_px < 0 && rem > 0) ? (u16)(period_px - rem) : rem;
        }
        u16 left_q, rem_px;
        NG_DIVU16((u32)phase, (u16)tile_width, left_q, rem_px);
        u8 left_idx = (u8)left_q;
        while (left_idx >= visible_cols) {
            left_idx = (u8)(left_idx - visible_cols);
        }

        g->scroll_leftmost = left_idx;
        g->scroll_offset = (s16)(SCROLL_FIX(tile_width) - SCROLL_FIX((s16)rem_px));
        g->scroll_last_px = g->src_offset_x;
        update_scroll_positions_limited(g, 0, tile_width, visible_cols);

        g->scroll_last_scb3 = NGSpriteSCB3(g->screen_y, hw_height);
        g->cache.last_visible_cols = visible_cols;
        g->cache.last_scale_x = g->scale_x;
        g->cache.last_scale_y = g->scale_y;
    }

    /* SCB3: Y position - only write if changed */
    u8 shrink_y = scale_to_shrink(g->scale_y);
    u8 hw_height = NGSpriteAdjustedHeight(g->num_rows, shrink_y);
    u16 scb3_val = NGSpriteSCB3(g->screen_y, hw_height);

    if (scb3_val != g->scroll_last_scb3) {
        NGSpriteYSetUniform(g->hw_sprite_first, visible_cols, g->screen_y, hw_height);
        g->scroll_last_scb3 = scb3_val;
    }
    g->cache.last_screen_y = g->screen_y;

    /* Handle scrolling - only updates X positions, no tile rewrites! */
    s16 scroll_px = g->src_offset_x;
    s16 pixel_diff = (s16)(scroll_px - g->scroll_last_px);

    if (pixel_diff != 0) {
        update_scroll_positions_limited(g, pixel_diff, tile_width, visible_cols);
        g->scroll_last_px = scroll_px;
    }

    g->dirty = 0;
}

/* ============================================================
 * Tilemap Scroll (Cycling Buffer for Terrain)
 * ============================================================ */

/**
 * Load tile data for a single sprite column from tilemap8.
 * Writes tiles in Y cycling order to support efficient vertical scrolling.
 * Used by cycling buffer to update only changed columns.
 *
 * @param pad Write the SCB1 pad-to-32 rows too. Only needed when the sprite
 *            column may hold stale data (full reload); cycling updates reuse
 *            the pad written by the initial load.
 */
static void load_tilemap16_column(NGGraphic *g, u16 sprite_idx, s16 src_col, u8 pad) {
    u16 src_tiles_w = g->src_tiles_w;
    u16 src_tiles_h = g->src_tiles_h;
    u8 num_rows = g->num_rows;

    /* Off-map column (clip mode): clear it in one stream */
    if (src_col < 0 || src_col >= (s16)src_tiles_w) {
        NG_VRAM_DECLARE_BASE();
        NG_VRAM_SETUP_FAST(NG_SCB1_BASE + (sprite_idx * 64), 1);
        NG_VRAM_CLEAR_FAST(pad ? (u16)((num_rows * 2) + scb1_pad_words(num_rows))
                               : (u16)(num_rows * 2));
        return;
    }

    u32 effective_base = g->effective_base;
    const u16 *tilemap16 = g->tilemap16;
    const u8 *tile_to_palette = g->tile_to_palette;
    u16 pal_count = g->tile_to_palette_count;
    u8 default_pal = g->palette;
    u8 zone_pal_upper = tilemap_zone_pal(g, src_col, 0);
    u8 zone_pal_lower = (g->zone_split_row > 0 && zone_pal_upper > 0)
                            ? (u8)(zone_pal_upper + g->zone_count)
                            : zone_pal_upper;
    u8 split_row = g->zone_split_row;
    s16 src_row_offset = g->src_offset_y >> TILE_SHIFT;
    u8 topmost = g->scroll_topmost;

    NG_VRAM_DECLARE_BASE();
    NG_VRAM_SETUP_FAST(NG_SCB1_BASE + (sprite_idx * 64), 1);

    /* Write tiles in Y cycling order: slot scroll_topmost contains display row 0. */
    u8 display_row = (u8)(num_rows - topmost);
    if (display_row == num_rows)
        display_row = 0;

    u32 base_idx = (u32)((s32)src_row_offset * (s32)src_tiles_w + (s32)src_col);
    u32 idx = base_idx + (u32)display_row * src_tiles_w;

    for (u8 slot = 0; slot < num_rows; slot++) {
        s16 src_row = (s16)display_row + src_row_offset;

        if (src_row < 0 || src_row >= (s16)src_tiles_h) {
            /* Fast unrolled clear for contiguous trailing empty rows when topmost == 0 */
            if (topmost == 0 && src_row >= (s16)src_tiles_h) {
                NG_VRAM_CLEAR_FAST((u16)((num_rows - slot) * 2));
                break;
            }
            NG_VRAM_WRITE_FAST(0);
            NG_VRAM_WRITE_FAST(0);
        } else {
            u16 tile, attr;
            u8 zone_pal =
                (split_row > 0 && src_row >= (s16)split_row) ? zone_pal_lower : zone_pal_upper;
            decode_tilemap16_entry(tilemap16[idx], effective_base, tile_to_palette, pal_count,
                                   default_pal, zone_pal, 0, &tile, &attr);
            NG_VRAM_WRITE_FAST(tile);
            NG_VRAM_WRITE_FAST(attr);
        }

        display_row++;
        if (display_row == num_rows) {
            display_row = 0;
            idx = base_idx;
        } else {
            idx += src_tiles_w;
        }
    }

    if (pad) {
        u8 pad_w = scb1_pad_words(num_rows);
        if (pad_w) {
            NG_VRAM_CLEAR_FAST(pad_w);
        }
    }
}

static void update_tilemap16_row(NGGraphic *g, s16 src_row, u8 slot, u8 vis_cols) {
    NG_VRAM_DECLARE_BASE();

    u16 src_tiles_w = g->src_tiles_w;
    u32 effective_base = g->effective_base;
    const u16 *tilemap16 = g->tilemap16;
    const u8 *tile_to_palette = g->tile_to_palette;
    u16 pal_count = g->tile_to_palette_count;
    u8 default_pal = g->palette;

    s16 cur_tile_col = g->src_offset_x >> TILE_SHIFT;

    /* The row bounds check and row base index are invariant across columns */
    u8 row_in_bounds = (src_row >= 0 && src_row < (s16)g->src_tiles_h);
    u32 row_base = row_in_bounds ? ((u32)(u16)src_row * src_tiles_w) : 0;

    /* Sprite offset cycles by one per column (mod vis_cols) */
    u8 sprite_offset = g->scroll_leftmost;

    /* Incremental zone tracker avoids division across columns */
    u8 has_zones = (g->zone_count > 0 && g->zone_width_tiles > 0);
    u8 row_band_off = (has_zones && g->zone_split_row > 0 && src_row >= (s16)g->zone_split_row)
                          ? g->zone_count
                          : 0;
    u8 zone_idx = 0;
    u8 zone_sub = 0;
    if (has_zones) {
        s16 w = (s16)g->zone_width_tiles;
        s16 gz =
            (cur_tile_col >= 0) ? (s16)(cur_tile_col / w) : (s16) - (((-cur_tile_col) + w - 1) / w);
        zone_idx = wrap_tile_coord(gz, g->zone_count);
        zone_sub = (u8)(cur_tile_col - gz * w);
    }

    for (u8 col = 0; col < vis_cols; col++) {
        u16 sprite_idx = g->hw_sprite_first + sprite_offset;
        s16 src_col = cur_tile_col + col;
        u8 zone_pal = has_zones ? (u8)(g->zone_base_pal + row_band_off + zone_idx) : 0;

        NG_VRAM_SETUP_FAST(NG_SCB1_BASE + (sprite_idx * 64) + (slot * 2), 1);

        if (!row_in_bounds || src_col < 0 || src_col >= (s16)src_tiles_w) {
            NG_VRAM_WRITE_FAST(0);
            NG_VRAM_WRITE_FAST(0);
        } else {
            u16 tile, attr;
            decode_tilemap16_entry(tilemap16[row_base + (u16)src_col], effective_base,
                                   tile_to_palette, pal_count, default_pal, zone_pal, 0, &tile,
                                   &attr);
            NG_VRAM_WRITE_FAST(tile);
            NG_VRAM_WRITE_FAST(attr);
        }

        sprite_offset++;
        if (sprite_offset == vis_cols)
            sprite_offset = 0;

        if (has_zones) {
            zone_sub++;
            if (zone_sub == g->zone_width_tiles) {
                zone_sub = 0;
                zone_idx++;
                if (zone_idx == g->zone_count)
                    zone_idx = 0;
            }
        }
    }
}

static u8 calc_tilemap_visible_cols(const NGGraphic *g, s16 tile_width) {
    u8 max_cols = g->num_cols;
    u8 min_cover = (u8)(((SCREEN_WIDTH + tile_width - 1) / tile_width) + 1);
    /* For zoned-lighting tilemaps, pin vis_cols to zone_count whenever it covers
     * the viewport so smooth camera zoom never triggers full SCB1 column reloads
     * or wraps lighting zone palettes across visible columns. */
    if (g->zone_count > 0 && min_cover <= g->zone_count) {
        return (g->zone_count > max_cols) ? max_cols : g->zone_count;
    }
    u8 needed = (u8)(min_cover + 1);
    return (needed > max_cols) ? max_cols : needed;
}

/**
 * Flush tilemap with cycling buffer - optimized for infinite 8-way scrolling terrain.
 * Uses hardware vertical wrap (SCB3 height=33) with a 32-row Y cycling buffer and
 * dynamic visible column culling (22 cols at 100% zoom, up to 42 at 50% zoom):
 * - X scroll: only updates the column(s) that enter view
 * - Y scroll: only updates the row(s) that enter view (unlimited map height)
 * - Runtime mutations: flushes individual dirty tiles in 2 VRAM words each
 */
static void flush_tilemap_scroll(NGGraphic *g) {
    u8 first_draw = (g->hw_sprite_first != g->cache.last_hw_sprite);

    /* Detect sprite reallocation - need to reload all tiles. A forced full
     * invalidation (re-show, NGGraphicInvalidate) also means the sprite range
     * may hold another graphic's tiles, even at the same first index. */
    if (g->tiles_loaded && (first_draw || g->dirty == DIRTY_ALL)) {
        g->tiles_loaded = 0;
    }

    s16 tile_width = (s16)((TILE_SIZE * g->scale_x) >> 8);
    if (tile_width < 1)
        tile_width = 1;

    u8 vis_cols = calc_tilemap_visible_cols(g, tile_width);

    /* Current tile offsets */
    s16 cur_tile_col = g->src_offset_x >> TILE_SHIFT;
    s16 cur_tile_row = g->src_offset_y >> TILE_SHIFT;

    /* Set when the SCB4 X positions must be rewritten this frame */
    u8 need_x = 0;

    /* First draw or tiles invalidated - write all visible columns and initialize state */
    if (!g->tiles_loaded) {
        g->scroll_topmost = 0;
        g->scroll_leftmost = 0;

        u8 need_pad = (g->cache.last_pad_rows != g->num_rows);
        for (u8 col = 0; col < vis_cols; col++) {
            s16 src_col = cur_tile_col + col;
            load_tilemap16_column(g, g->hw_sprite_first + col, src_col, need_pad);
        }
        g->cache.last_pad_rows = g->num_rows;

        if (vis_cols < g->num_cols) {
            NGSpriteHideRange(g->hw_sprite_first + vis_cols, (u16)(g->num_cols - vis_cols));
        }

        /* SCB2: Shrink values for visible columns */
        NGSpriteShrinkSet(g->hw_sprite_first, vis_cols,
                          scale_to_shrink_val(g->scale_x, g->scale_y));

        /* Initialize cycling state */
        g->scroll_last_px = cur_tile_col;
        g->scroll_last_row = cur_tile_row;
        g->scroll_last_scb3 = 0xFFFF;
        g->tiles_loaded = 1;
        g->dirty_tile_count = 0;
        need_x = 1;

        g->cache.last_visible_cols = vis_cols;
        g->cache.last_scale_x = g->scale_x;
        g->cache.last_scale_y = g->scale_y;
        g->cache.last_src_offset_x = g->src_offset_x;
        g->cache.last_src_offset_y = g->src_offset_y;
        g->cache.last_hw_sprite = g->hw_sprite_first;
    }

    /* Handle scale changes: update SCB2 shrink and adjust visible column count. */
    if (g->scale_x != g->cache.last_scale_x || g->scale_y != g->cache.last_scale_y) {
        if (vis_cols != g->cache.last_visible_cols) {
            g->scroll_topmost = 0;
            g->scroll_leftmost = 0;
            for (u8 col = 0; col < vis_cols; col++) {
                load_tilemap16_column(g, g->hw_sprite_first + col, (s16)(cur_tile_col + col), 0);
            }
            if (vis_cols < g->num_cols) {
                NGSpriteHideRange(g->hw_sprite_first + vis_cols, (u16)(g->num_cols - vis_cols));
            }
            g->scroll_last_px = cur_tile_col;
            g->scroll_last_row = cur_tile_row;
            g->dirty_tile_count = 0;
            g->cache.last_visible_cols = vis_cols;
        }

        NGSpriteShrinkSet(g->hw_sprite_first, vis_cols,
                          scale_to_shrink_val(g->scale_x, g->scale_y));

        g->scroll_last_scb3 = 0xFFFF;
        need_x = 1;
        g->cache.last_scale_x = g->scale_x;
        g->cache.last_scale_y = g->scale_y;
    }

    /* A jump larger than the cycling buffer cannot be expressed as a shift of
     * that buffer; reload from the new position instead. */
    {
        s16 row_jump = cur_tile_row - g->scroll_last_row;
        s16 col_jump = cur_tile_col - g->scroll_last_px;
        if (row_jump >= (s16)g->num_rows || row_jump <= -(s16)g->num_rows ||
            col_jump >= (s16)vis_cols || col_jump <= -(s16)vis_cols) {
            g->scroll_topmost = 0;
            g->scroll_leftmost = 0;
            for (u8 col = 0; col < vis_cols; col++) {
                load_tilemap16_column(g, g->hw_sprite_first + col, (s16)(cur_tile_col + col), 0);
            }
            g->scroll_last_px = cur_tile_col;
            g->scroll_last_row = cur_tile_row;
            g->scroll_last_scb3 = 0xFFFF;
            g->dirty_tile_count = 0;
            need_x = 1;
            g->cache.last_src_offset_x = g->src_offset_x;
            g->cache.last_src_offset_y = g->src_offset_y;
        }
    }

    /* Handle vertical scrolling with Y cycling buffer */
    s16 last_tile_row = g->scroll_last_row;
    s16 row_delta = cur_tile_row - last_tile_row;

    if (row_delta != 0) {
        u8 num_rows = g->num_rows;

        if (row_delta > 0) {
            for (s16 i = 0; i < row_delta && i < (s16)num_rows; i++) {
                s16 src_row = (s16)(last_tile_row + (s16)num_rows + i);
                u8 slot = g->scroll_topmost;

                update_tilemap16_row(g, src_row, slot, vis_cols);

                g->scroll_topmost++;
                if (g->scroll_topmost == num_rows)
                    g->scroll_topmost = 0;
            }
        } else {
            for (s16 i = 0; i > row_delta && i > -(s16)num_rows; i--) {
                if (g->scroll_topmost == 0) {
                    g->scroll_topmost = num_rows;
                }
                g->scroll_topmost--;

                s16 src_row = (s16)(last_tile_row + i - 1);
                update_tilemap16_row(g, src_row, g->scroll_topmost, vis_cols);
            }
        }
        g->scroll_last_row = cur_tile_row;
        g->cache.last_src_offset_y = g->src_offset_y;
    }

    /* Handle horizontal scrolling with X cycling buffer */
    s16 last_tile_col = g->scroll_last_px;
    s16 col_delta = cur_tile_col - last_tile_col;

    if (col_delta != 0) {
        if (col_delta > 0) {
            for (s16 i = 0; i < col_delta && i < (s16)vis_cols; i++) {
                u8 sprite_offset = g->scroll_leftmost;
                u16 spr = g->hw_sprite_first + sprite_offset;
                s16 new_col = (s16)(last_tile_col + (s16)vis_cols + i);

                load_tilemap16_column(g, spr, new_col, 0);

                g->scroll_leftmost++;
                if (g->scroll_leftmost == vis_cols) {
                    g->scroll_leftmost = 0;
                }
            }
        } else {
            for (s16 i = 0; i > col_delta && i > -(s16)vis_cols; i--) {
                if (g->scroll_leftmost == 0) {
                    g->scroll_leftmost = vis_cols;
                }
                g->scroll_leftmost--;

                u8 sprite_offset = g->scroll_leftmost;
                u16 spr = g->hw_sprite_first + sprite_offset;
                s16 new_col = (s16)(last_tile_col + i - 1);

                load_tilemap16_column(g, spr, new_col, 0);
            }
        }
        g->scroll_last_px = cur_tile_col;
        need_x = 1;
    }

    /* Flush individual mutated tiles directly into their cycling SCB1 slots */
    if (g->dirty_tile_count > 0) {
        NG_VRAM_DECLARE_BASE();
        u16 src_tiles_w = g->src_tiles_w;
        u16 src_tiles_h = g->src_tiles_h;
        u8 num_rows = g->num_rows;

        for (u8 d = 0; d < g->dirty_tile_count; d++) {
            s16 tx = (s16)g->dirty_tiles_x[d];
            s16 ty = (s16)g->dirty_tiles_y[d];
            s16 rel_col = (s16)(tx - cur_tile_col);
            s16 rel_row = (s16)(ty - cur_tile_row);

            if (rel_col < 0 || rel_col >= (s16)vis_cols || rel_row < 0 ||
                rel_row >= (s16)num_rows) {
                continue;
            }

            u8 spr_off = (u8)((g->scroll_leftmost + (u8)rel_col) % vis_cols);
            u8 slot = (u8)((g->scroll_topmost + (u8)rel_row) % num_rows);
            u16 spr = (u16)(g->hw_sprite_first + spr_off);

            NG_VRAM_SETUP_FAST(NG_SCB1_BASE + (spr * 64) + (slot * 2), 1);

            if (tx < 0 || tx >= (s16)src_tiles_w || ty < 0 || ty >= (s16)src_tiles_h) {
                NG_VRAM_WRITE_FAST(0);
                NG_VRAM_WRITE_FAST(0);
            } else {
                u16 tile, attr;
                u32 idx = (u32)(u16)ty * src_tiles_w + (u16)tx;
                decode_tilemap16_entry(g->tilemap16[idx], g->effective_base, g->tile_to_palette,
                                       g->tile_to_palette_count, g->palette,
                                       tilemap_zone_pal(g, tx, ty), 0, &tile, &attr);
                NG_VRAM_WRITE_FAST(tile);
                NG_VRAM_WRITE_FAST(attr);
            }
        }
        g->dirty_tile_count = 0;
    }

    /* SCB3: Y position adjusted for Y cycling buffer and sub-tile scrolling.
     * For 32-row tilemaps, use hardware wrap mode (SCB3 height = 33) so all 32
     * SCB1 tile slots loop seamlessly across the 512px boundary for infinite
     * vertical scrolling. When zoomed out (scale < 256), the hardware wrap
     * period is 2*scale (< 512), so recenter the ring before dy crosses 512. */
    s16 sub_tile_y = (s16)(((g->src_offset_y & (TILE_SIZE - 1)) * g->scale_y) >> 8);
    s16 ring_offset_y = (s16)(((s32)g->scroll_topmost * (s32)g->scale_y) >> 4);
    s16 adjusted_screen_y = (s16)(g->screen_y - ring_offset_y - sub_tile_y);

    if (g->num_rows == NG_SPRITE_MAX_HEIGHT && g->scale_y < 256 &&
        adjusted_screen_y < -(512 - SCREEN_HEIGHT)) {
        g->scroll_topmost = 0;
        g->scroll_leftmost = 0;
        for (u8 col = 0; col < vis_cols; col++) {
            load_tilemap16_column(g, g->hw_sprite_first + col, (s16)(cur_tile_col + col), 0);
        }
        g->scroll_last_px = cur_tile_col;
        g->scroll_last_row = cur_tile_row;
        g->scroll_last_scb3 = 0xFFFF;
        need_x = 1;
        adjusted_screen_y = (s16)(g->screen_y - sub_tile_y);
    }

    u8 hw_height = (g->num_rows == NG_SPRITE_MAX_HEIGHT)
                       ? NG_SPRITE_HEIGHT_WRAP
                       : NGSpriteAdjustedHeight(g->num_rows, scale_to_shrink(g->scale_y));
    u16 scb3_val = NGSpriteSCB3(adjusted_screen_y, hw_height);

    if (scb3_val != g->scroll_last_scb3) {
        NGSpriteYSetUniform(g->hw_sprite_first, vis_cols, adjusted_screen_y, hw_height);
        g->scroll_last_scb3 = scb3_val;
    }

    /* SCB4: X positions - account for cycling offset across vis_cols. */
    if (need_x || g->screen_x != g->cache.last_screen_x) {
        NGSpriteXBegin(g->hw_sprite_first);

        u8 screen_col = (u8)(vis_cols - g->scroll_leftmost);
        if (screen_col == vis_cols)
            screen_col = 0;
        s16 x = (s16)(g->screen_x + (s16)((s16)screen_col * tile_width));
        for (u8 spr_idx = 0; spr_idx < vis_cols; spr_idx++) {
            NGSpriteXWriteNext(x);
            screen_col++;
            if (screen_col == vis_cols) {
                screen_col = 0;
                x = g->screen_x;
            } else {
                x = (s16)(x + tile_width);
            }
        }
        g->cache.last_screen_x = g->screen_x;
    }

    g->cache.last_src_offset_x = g->src_offset_x;
    g->dirty = 0;
}

/**
 * Flush a single graphic to hardware.
 */
static void flush_graphic(NGGraphic *g) {
    if (!g->hw_allocated || !g->visible) {
        return;
    }

    /* Infinite scroll mode has its own optimized path */
    if (g->tile_mode == NG_GRAPHIC_TILE_INFINITE) {
        flush_infinite_scroll(g);
        return;
    }

    /* 16-bit tilemap with CLIP mode uses cycling buffer for efficient scrolling */
    if (g->tilemap16 && g->tile_mode == NG_GRAPHIC_TILE_CLIP) {
        flush_tilemap_scroll(g);
        return;
    }

    u8 first_draw = (g->hw_sprite_first != g->cache.last_hw_sprite);

    /* Fast path: nothing dirty and position/scale unchanged */
    if (!first_draw && g->dirty == 0 && g->screen_x == g->cache.last_screen_x &&
        g->screen_y == g->cache.last_screen_y && g->scale_x == g->cache.last_scale_x &&
        g->scale_y == g->cache.last_scale_y) {
        return;
    }

    /* Fast path: first draw updates everything, skip change detection */
    if (first_draw) {
        /* SCB1: Write tile data */
        if (g->tile_mode == NG_GRAPHIC_TILE_9SLICE) {
            flush_tiles_9slice(g);
        } else {
            flush_tiles_standard(g);
        }
        g->cache.last_base_tile = g->base_tile;
        g->cache.last_anim_frame = g->anim_frame;
        g->cache.last_palette = g->palette;
        g->cache.last_flip = (u8)g->flip;
        g->cache.last_src_offset_x = g->src_offset_x;
        g->cache.last_src_offset_y = g->src_offset_y;

        /* SCB2: Shrink values */
        NGSpriteShrinkSet(g->hw_sprite_first, g->num_cols,
                          scale_to_shrink_val(g->scale_x, g->scale_y));
        g->cache.last_scale_x = g->scale_x;
        g->cache.last_scale_y = g->scale_y;

        /* SCB3: Y Position */
        u8 shrink_y = scale_to_shrink(g->scale_y);
        u8 hw_height = NGSpriteAdjustedHeight(g->num_rows, shrink_y);
        u8 use_chain = graphic_is_chained(g);
        if (use_chain) {
            NGSpriteYSetChain(g->hw_sprite_first, g->num_cols, g->screen_y, hw_height);
        } else {
            NGSpriteYSetUniform(g->hw_sprite_first, g->num_cols, g->screen_y, hw_height);
        }
        g->cache.last_screen_y = g->screen_y;

        /* SCB4: X Position */
        if (use_chain) {
            NGSpriteXSet(g->hw_sprite_first, g->screen_x);
        } else {
            s16 tile_width = (s16)((TILE_SIZE * g->scale_x) >> 8);
            if (tile_width < 1)
                tile_width = 1;
            NGSpriteXSetSpaced(g->hw_sprite_first, g->num_cols, g->screen_x, tile_width);
        }
        g->cache.last_screen_x = g->screen_x;

        g->cache.last_display_width = g->display_width;
        g->cache.last_display_height = g->display_height;
        g->cache.last_hw_sprite = g->hw_sprite_first;
        g->dirty = 0;
        return;
    }

    /* Incremental update: check what changed */
    /* Compare tile offsets, not pixel offsets, to avoid rewriting tiles for sub-tile movement */
    s16 cur_tile_off_x = g->src_offset_x >> TILE_SHIFT;
    s16 cur_tile_off_y = g->src_offset_y >> TILE_SHIFT;
    s16 last_tile_off_x = g->cache.last_src_offset_x >> TILE_SHIFT;
    s16 last_tile_off_y = g->cache.last_src_offset_y >> TILE_SHIFT;

    u8 source_changed = (g->dirty & DIRTY_SOURCE) || g->base_tile != g->cache.last_base_tile ||
                        g->anim_frame != g->cache.last_anim_frame ||
                        g->palette != g->cache.last_palette || (u8)g->flip != g->cache.last_flip ||
                        cur_tile_off_x != last_tile_off_x || cur_tile_off_y != last_tile_off_y;

    u8 size_changed = (g->dirty & DIRTY_SIZE) || g->display_width != g->cache.last_display_width ||
                      g->display_height != g->cache.last_display_height;

    u8 scale_changed = (g->dirty & DIRTY_SHRINK) || g->scale_x != g->cache.last_scale_x ||
                       g->scale_y != g->cache.last_scale_y;

    /* Track X and Y changes separately to minimize VRAM writes */
    u8 x_changed = g->screen_x != g->cache.last_screen_x;
    u8 y_changed = g->screen_y != g->cache.last_screen_y;

    /* SCB1: Write tile data */
    if (source_changed || size_changed) {
        if (g->tile_mode == NG_GRAPHIC_TILE_9SLICE) {
            flush_tiles_9slice(g);
        } else {
            flush_tiles_standard(g);
        }

        g->cache.last_base_tile = g->base_tile;
        g->cache.last_anim_frame = g->anim_frame;
        g->cache.last_palette = g->palette;
        g->cache.last_flip = (u8)g->flip;
        g->cache.last_src_offset_x = g->src_offset_x;
        g->cache.last_src_offset_y = g->src_offset_y;
    }

    /* SCB2: Shrink values */
    if (scale_changed) {
        NGSpriteShrinkSet(g->hw_sprite_first, g->num_cols,
                          scale_to_shrink_val(g->scale_x, g->scale_y));
        g->cache.last_scale_x = g->scale_x;
        g->cache.last_scale_y = g->scale_y;
    }

    /* SCB3: Y Position - only write if Y changed */
    if (y_changed || scale_changed || size_changed) {
        u8 shrink_y = scale_to_shrink(g->scale_y);
        u8 hw_height = NGSpriteAdjustedHeight(g->num_rows, shrink_y);

        /* Determine column mode (chained vs independent) */
        u8 use_chain = graphic_is_chained(g);

        if (use_chain) {
            NGSpriteYSetChain(g->hw_sprite_first, g->num_cols, g->screen_y, hw_height);
        } else {
            NGSpriteYSetUniform(g->hw_sprite_first, g->num_cols, g->screen_y, hw_height);
        }

        g->cache.last_screen_y = g->screen_y;
    }

    /* SCB4: X Position - only write if X changed */
    if (x_changed || scale_changed || size_changed) {
        u8 use_chain = graphic_is_chained(g);

        if (use_chain) {
            NGSpriteXSet(g->hw_sprite_first, g->screen_x);
        } else {
            s16 tile_width = (s16)((TILE_SIZE * g->scale_x) >> 8);
            if (tile_width < 1)
                tile_width = 1;
            NGSpriteXSetSpaced(g->hw_sprite_first, g->num_cols, g->screen_x, tile_width);
        }

        g->cache.last_screen_x = g->screen_x;
    }

    g->cache.last_display_width = g->display_width;
    g->cache.last_display_height = g->display_height;
    g->cache.last_hw_sprite = g->hw_sprite_first;
    g->dirty = 0;
}

/* ============================================================
 * Lifecycle
 * ============================================================ */

NGGraphic *NGGraphicCreate(const NGGraphicConfig *config) {
    if (!config || config->width == 0 || config->height == 0) {
        return NULL;
    }

    /* Find free slot */
    NGGraphic *g = NULL;
    for (u8 i = 0; i < NG_GRAPHIC_MAX; i++) {
        if (!graphics[i].active) {
            g = &graphics[i];
            break;
        }
    }

    if (!g) {
        return NULL; /* No free slots */
    }

    /* Initialize to defaults */
    g->screen_x = 0;
    g->screen_y = 0;
    g->display_width = config->width;
    g->display_height = config->height;
    g->scale_x = NG_GRAPHIC_SCALE_ONE;
    g->scale_y = NG_GRAPHIC_SCALE_ONE;
    g->flip = NG_GRAPHIC_FLIP_NONE;

    g->layer = config->layer;
    g->z_order = config->z_order;
    g->chain_mode = (u8)config->chain_mode;
    g->visible = 1;

    g->base_tile = 0;
    g->src_width = config->width;
    g->src_height = config->height;
    g->scb1_map = NULL;
    g->frame_scb1 = NULL;
    g->tilemap16 = NULL;
    g->tile_to_palette = NULL;
    g->tile_to_palette_count = 0;
    g->palette = 0;
    g->zone_base_pal = 0;
    g->zone_count = 0;
    g->zone_width_tiles = 0;
    g->zone_split_row = 0;
    g->anim_frame = 0;
    g->tiles_per_frame = 0;
    g->src_offset_x = 0;
    g->src_offset_y = 0;

    /* Precomputed values (will be set properly by NGGraphicSetSource) */
    g->src_tiles_w = pixels_to_tiles(config->width);
    g->src_tiles_h = pixels_to_tiles(config->height);
    g->effective_base = 0;

    g->tile_mode = config->tile_mode;
    g->slice_top = 16;
    g->slice_bottom = 16;
    g->slice_left = 16;
    g->slice_right = 16;

    g->hw_sprite_first = 0;
    g->hw_sprite_count = 0;
    g->hw_allocated = 0;

    /* Infinite scroll state */
    g->scroll_leftmost = 0;
    g->scroll_topmost = 0;
    g->tiles_loaded = 0;
    g->scroll_offset = 0;
    g->scroll_last_px = 0;
    g->scroll_last_row = 0;
    g->scroll_last_scb3 = 0xFFFF;

    /* Calculate sprite requirements */
    g->num_cols = pixels_to_tiles(config->width);
    g->num_rows = pixels_to_tiles(config->height);
    if (g->num_rows > MAX_SPRITE_HEIGHT) {
        g->num_rows = MAX_SPRITE_HEIGHT;
    }

    g->dirty = DIRTY_ALL;
    g->active = 1;
    g->pause_behavior = NG_PAUSE_KEEP;
    g->pause_hidden = 0;
    g->culled = 0;

    /* Invalidate cache */
    g->cache.last_base_tile = 0xFFFFFFFFu;
    g->cache.last_anim_frame = 0xFFFF;
    g->cache.last_palette = 0xFF;
    g->cache.last_flip = 0xFF;
    g->cache.last_src_offset_x = 0x7FFF;
    g->cache.last_src_offset_y = 0x7FFF;
    g->cache.last_screen_x = 0x7FFF;
    g->cache.last_screen_y = 0x7FFF;
    g->cache.last_display_width = 0xFFFF;
    g->cache.last_display_height = 0xFFFF;
    g->cache.last_scale_x = 0xFFFF;
    g->cache.last_scale_y = 0xFFFF;
    g->cache.last_hw_sprite = 0xFFFF;
    g->cache.last_pad_rows = 0xFF;

    render_order_dirty = 1;

    return g;
}

void NGGraphicDestroy(NGGraphic *g) {
    if (!g || !g->active) {
        return;
    }

    /* Hide sprites if allocated */
    if (g->hw_allocated && g->hw_sprite_count > 0) {
        NGSpriteHideRange(g->hw_sprite_first, g->hw_sprite_count);
    }

    g->active = 0;
    g->hw_allocated = 0;
    render_order_dirty = 1;
}

/* ============================================================
 * Source Configuration
 * ============================================================ */

void NGGraphicSetSource(NGGraphic *g, const NGVisualAsset *asset, u8 palette) {
    if (!g || !asset)
        return;

    g->base_tile = asset->base_tile;
    g->src_width = asset->width_pixels;
    g->src_height = asset->height_pixels;
    g->scb1_map = asset->tilemap;
    g->tilemap16 = NULL;
    g->tile_to_palette = NULL;
    g->tile_to_palette_count = 0;
    g->palette = palette;
    g->zone_base_pal = 0;
    g->zone_count = 0;
    g->zone_width_tiles = 0;
    g->zone_split_row = 0;
    g->tiles_per_frame = asset->tiles_per_frame;
    g->anim_frame = 0;

    /* Precompute tile dimensions and current frame slice */
    g->src_tiles_w = asset->width_tiles;
    g->src_tiles_h = asset->height_tiles;
    g->frame_scb1 = asset->tilemap;
    g->effective_base = asset->base_tile;

    g->dirty |= DIRTY_SOURCE;

    /* Queue palette load only when no lighting effect is active (or palette is
     * exempt), so spawning graphics mid-scene never blows away lighting or
     * writes to Palette RAM during active display. */
    if (asset->palette_data && palette == asset->palette) {
        if ((!NGLightingIsActive() && NGLightingGetActivePreset() == 0xFF) ||
            NGLightingIsPaletteExcluded(palette)) {
            NGPalQueueSet(palette, asset->palette_data);
        }
    }
}

void NGGraphicSetSourceRaw(NGGraphic *g, u32 base_tile, u16 src_width, u16 src_height, u8 palette) {
    if (!g)
        return;

    g->base_tile = base_tile;
    g->src_width = src_width;
    g->src_height = src_height;
    g->scb1_map = NULL;
    g->frame_scb1 = NULL;
    g->tilemap16 = NULL;
    g->tile_to_palette = NULL;
    g->tile_to_palette_count = 0;
    g->palette = palette;
    g->zone_base_pal = 0;
    g->zone_count = 0;
    g->zone_width_tiles = 0;
    g->zone_split_row = 0;
    g->anim_frame = 0;

    /* Precompute tile dimensions and effective base */
    g->src_tiles_w = pixels_to_tiles(src_width);
    g->src_tiles_h = pixels_to_tiles(src_height);
    g->tiles_per_frame = (u16)(g->src_tiles_w * g->src_tiles_h);
    g->effective_base = base_tile;

    g->dirty |= DIRTY_SOURCE;
}

void NGGraphicSetSourceTilemap(NGGraphic *g, u32 base_tile, const u16 *tilemap, u16 map_width,
                               u16 map_height, const u8 *tile_to_palette, u16 tile_to_palette_count,
                               u8 palette) {
    if (!g)
        return;

    g->base_tile = base_tile;
    g->scb1_map = NULL;
    g->frame_scb1 = NULL;
    g->tilemap16 = tilemap;
    g->src_width = (u16)(map_width << TILE_SHIFT);
    g->src_height = (u16)(map_height << TILE_SHIFT);
    g->tile_to_palette = tile_to_palette;
    g->tile_to_palette_count = tile_to_palette_count ? tile_to_palette_count : 256;
    g->palette = palette;
    g->tiles_per_frame = 0;
    g->anim_frame = 0;

    /* Precompute tile dimensions */
    g->src_tiles_w = map_width;
    g->src_tiles_h = map_height;
    g->effective_base = base_tile; /* No animation for tilemaps */

    g->dirty |= DIRTY_SOURCE;
}

void NGGraphicSetZonePalettes(NGGraphic *g, u8 base_pal, u8 zone_count, u8 zone_width_tiles) {
    if (!g)
        return;

    if (zone_count == 0 || zone_width_tiles == 0 || (u16)base_pal + (u16)zone_count > 256u) {
        g->zone_base_pal = 0;
        g->zone_count = 0;
        g->zone_width_tiles = 0;
        g->zone_split_row = 0;
    } else {
        g->zone_base_pal = base_pal;
        g->zone_count = zone_count;
        g->zone_width_tiles = zone_width_tiles;
        if (g->zone_split_row > 0 && (u16)base_pal + (u16)zone_count * 2u > 256u) {
            g->zone_split_row = 0;
        }
    }
    g->tiles_loaded = 0;
    g->dirty |= DIRTY_SOURCE;
}

void NGGraphicSetZoneSplitRow(NGGraphic *g, u8 split_row) {
    if (!g)
        return;

    if (split_row > 0 &&
        (g->zone_count == 0 || (u16)g->zone_base_pal + (u16)g->zone_count * 2u > 256u)) {
        g->zone_split_row = 0;
    } else {
        g->zone_split_row = split_row;
    }
    g->tiles_loaded = 0;
    g->dirty |= DIRTY_SOURCE;
}

void NGGraphicSetSourceOffset(NGGraphic *g, s16 x, s16 y) {
    if (!g)
        return;

    if (g->src_offset_x != x || g->src_offset_y != y) {
        /* Only mark source dirty if tile offset changed (not just pixel offset) */
        /* This avoids rewriting all tiles when scrolling sub-tile amounts */
        s16 old_tile_x = g->src_offset_x >> TILE_SHIFT;
        s16 old_tile_y = g->src_offset_y >> TILE_SHIFT;
        s16 new_tile_x = x >> TILE_SHIFT;
        s16 new_tile_y = y >> TILE_SHIFT;

        g->src_offset_x = x;
        g->src_offset_y = y;

        if (old_tile_x != new_tile_x || old_tile_y != new_tile_y) {
            g->dirty |= DIRTY_SOURCE;
        }
    }
}

void NGGraphicSetFrame(NGGraphic *g, u16 frame) {
    if (!g)
        return;

    if (g->anim_frame != frame) {
        g->anim_frame = frame;
        if (g->scb1_map) {
            g->frame_scb1 = g->scb1_map + (u32)frame * g->tiles_per_frame;
        } else {
            g->effective_base = g->base_tile + (u32)frame * g->tiles_per_frame;
        }
        g->dirty |= DIRTY_SOURCE;
    }
}

void NGGraphicInvalidateSource(NGGraphic *g) {
    if (!g)
        return;
    g->dirty |= DIRTY_SOURCE;
    g->tiles_loaded = 0; /* Force tile reload for infinite scroll */
}

/* ============================================================
 * Transform
 * ============================================================ */

void NGGraphicSetPosition(NGGraphic *g, s16 x, s16 y) {
    if (!g)
        return;

    /* Position changes detected via cache comparison in flush_graphic */
    g->screen_x = x;
    g->screen_y = y;
}

void NGGraphicSetSize(NGGraphic *g, u16 width, u16 height) {
    if (!g)
        return;

    if (g->display_width != width || g->display_height != height) {
        g->display_width = width;
        g->display_height = height;

        /* Recalculate sprite requirements */
        g->num_cols = pixels_to_tiles(width);
        g->num_rows = pixels_to_tiles(height);
        if (g->num_rows > MAX_SPRITE_HEIGHT) {
            g->num_rows = MAX_SPRITE_HEIGHT;
        }

        g->dirty |= DIRTY_SIZE;
    }
}

void NGGraphicSetScale(NGGraphic *g, u16 scale) {
    NGGraphicSetScaleXY(g, scale, scale);
}

void NGGraphicSetScaleXY(NGGraphic *g, u16 scale_x, u16 scale_y) {
    if (!g)
        return;

    if (g->scale_x != scale_x || g->scale_y != scale_y) {
        g->scale_x = scale_x;
        g->scale_y = scale_y;
        g->dirty |= DIRTY_SHRINK;
    }
}

void NGGraphicSetFlip(NGGraphic *g, NGGraphicFlip flip) {
    if (!g)
        return;

    if (g->flip != flip) {
        g->flip = flip;
        g->dirty |= DIRTY_SOURCE;
    }
}

void NGGraphicSetZOrder(NGGraphic *g, u8 z) {
    if (!g)
        return;

    if (g->z_order != z) {
        g->z_order = z;
        render_order_dirty = 1;
    }
}

void NGGraphicSetLayer(NGGraphic *g, NGGraphicLayer layer) {
    if (!g)
        return;

    if (g->layer != layer) {
        g->layer = layer;
        render_order_dirty = 1;
    }
}

void NGGraphicSetChainMode(NGGraphic *g, NGGraphicChainMode chain_mode) {
    if (!g)
        return;
    if (g->chain_mode != (u8)chain_mode) {
        g->chain_mode = (u8)chain_mode;
        force_full_redraw(g);
    }
}

/* ============================================================
 * 9-Slice
 * ============================================================ */

void NGGraphicSet9SliceBorders(NGGraphic *g, u8 top, u8 bottom, u8 left, u8 right) {
    if (!g)
        return;

    g->slice_top = top;
    g->slice_bottom = bottom;
    g->slice_left = left;
    g->slice_right = right;
    g->dirty |= DIRTY_SOURCE;
}

/* ============================================================
 * Visibility
 * ============================================================ */

void NGGraphicSetVisible(NGGraphic *g, u8 visible) {
    if (!g)
        return;

    u8 was_visible = g->visible;
    g->visible = visible ? 1 : 0;

    /* Hide sprites when becoming invisible */
    if (was_visible && !g->visible && g->hw_allocated) {
        NGSpriteHideRange(g->hw_sprite_first, g->hw_sprite_count);
    }

    if (!was_visible && g->visible) {
        /* While hidden the sprites may have been reused by another graphic */
        force_full_redraw(g);
    }

    /* An explicit visibility change supersedes a pause-driven hide, so resuming
     * does not undo what the game asked for while paused. */
    g->pause_hidden = 0;
}

u8 NGGraphicIsVisible(const NGGraphic *g) {
    return g ? g->visible : 0;
}

void NGGraphicSetPauseBehavior(NGGraphic *g, u8 behavior) {
    if (!g)
        return;
    g->pause_behavior = (behavior == NG_PAUSE_HIDE) ? NG_PAUSE_HIDE : NG_PAUSE_KEEP;
}

/**
 * Hide or restore graphics marked NG_PAUSE_HIDE. Called by NGEnginePause() and
 * NGEngineResume(); only graphics this actually hid are restored.
 */
void _NGGraphicApplyPause(u8 paused) {
    for (u8 i = 0; i < NG_GRAPHIC_MAX; i++) {
        NGGraphic *g = &graphics[i];
        if (!g->active || g->pause_behavior != NG_PAUSE_HIDE)
            continue;

        if (paused) {
            if (g->visible) {
                NGGraphicSetVisible(g, 0);
                g->pause_hidden = 1;
            }
        } else if (g->pause_hidden) {
            NGGraphicSetVisible(g, 1);
        }
    }
}

/**
 * Peak number of sprites on any one scanline, for NGDebug.
 *
 * Each visible graphic contributes hw_sprite_count sprites across the
 * scanlines it covers. Accumulating that with a difference array costs one
 * pass over the graphics plus one over the scanlines, rather than marking
 * every scanline of every graphic.
 */
void _NGGraphicPeakSpriteLoad(u16 *out_peak, u16 *out_line) {
    /* Pad to an even number of u32s so we can clear & scan 2 scanlines per step */
    u32 delta_u32[(SCREEN_HEIGHT + 2) / 2];
    s16 *delta = (s16 *)delta_u32;
    u32 *zp = delta_u32;
    for (u16 i = (SCREEN_HEIGHT + 2) / 2; i > 0; i--) {
        *zp++ = 0;
    }

    for (u8 i = 0; i < render_count; i++) {
        NGGraphic *g = &graphics[render_order[i]];
        if (!g->active || !g->visible || g->culled || !g->hw_allocated)
            continue;

        u8 is_tilemap_scroll = (g->tilemap16 && g->tile_mode == NG_GRAPHIC_TILE_CLIP);
        u8 active_sprites = g->hw_sprite_count;
        if ((g->tile_mode == NG_GRAPHIC_TILE_INFINITE || is_tilemap_scroll) &&
            g->cache.last_visible_cols > 0) {
            active_sprites = g->cache.last_visible_cols;
        }

        s16 y0, y1;
        if (is_tilemap_scroll && g->num_rows == NG_SPRITE_MAX_HEIGHT) {
            y0 = 0;
            y1 = SCREEN_HEIGHT;
        } else {
            s16 tile_h = (s16)((TILE_SIZE * g->scale_y) >> 8);
            if (tile_h < 1)
                tile_h = 1;

            y0 = g->screen_y;
            y1 = (s16)(y0 + (s16)g->num_rows * tile_h);
            if (y1 <= 0 || y0 >= (s16)SCREEN_HEIGHT)
                continue;
            if (y0 < 0)
                y0 = 0;
            if (y1 > (s16)SCREEN_HEIGHT)
                y1 = (s16)SCREEN_HEIGHT;
        }

        delta[y0] = (s16)(delta[y0] + active_sprites);
        delta[y1] = (s16)(delta[y1] - active_sprites);
    }

    /* Include fast batch sprites in peak scanline load */
    for (u8 i = 0; i < last_drawn_batch_count; i++) {
        s16 y0 = batch_sprites[i].y;
        s16 h = (s16)(((16u * ((u16)batch_sprites[i].shrink_v + 1u)) + 255u) >> 8);
        if (h < 1)
            h = 1;
        s16 y1 = (s16)(y0 + h);
        if (y1 <= 0 || y0 >= (s16)SCREEN_HEIGHT)
            continue;
        if (y0 < 0)
            y0 = 0;
        if (y1 > (s16)SCREEN_HEIGHT)
            y1 = (s16)SCREEN_HEIGHT;
        delta[y0] = (s16)(delta[y0] + 1);
        delta[y1] = (s16)(delta[y1] - 1);
    }

    /* Scan two scanlines at a time via u32; empty pairs skip in 1 check */
    s16 peak = 0;
    u16 peak_line = 0;
    s16 run = 0;
    const u32 *dp32 = delta_u32;
    for (u16 y = 0; y < SCREEN_HEIGHT; y = (u16)(y + 2u)) {
        if (*dp32++ == 0)
            continue;
        s16 d0 = delta[y];
        if (d0 != 0) {
            run = (s16)(run + d0);
            if (run > peak) {
                peak = run;
                peak_line = y;
            }
        }
        s16 d1 = delta[y + 1u];
        if (d1 != 0) {
            run = (s16)(run + d1);
            if (run > peak) {
                peak = run;
                peak_line = (u16)(y + 1u);
            }
        }
    }

    *out_peak = (u16)peak;
    *out_line = peak_line;
}

/* ============================================================
 * Rendering
 * ============================================================ */

void NGGraphicCommit(NGGraphic *g) {
    if (!g || !g->active || !g->visible) {
        return;
    }

    if (!g->hw_allocated) {
        return; /* Can't commit without sprite allocation */
    }

    flush_graphic(g);
}

void NGGraphicInvalidate(NGGraphic *g) {
    if (!g)
        return;
    g->dirty_tile_count = 0;
    force_full_redraw(g);
}

void NGGraphicDirtyTile(NGGraphic *g, u16 tile_x, u16 tile_y) {
    if (!g)
        return;
    if (!g->tiles_loaded || g->dirty == DIRTY_ALL)
        return;

    /* Coalesce duplicates */
    for (u8 i = 0; i < g->dirty_tile_count; i++) {
        if (g->dirty_tiles_x[i] == tile_x && g->dirty_tiles_y[i] == tile_y) {
            return;
        }
    }

    if (g->dirty_tile_count < GRAPHIC_MAX_DIRTY_TILES) {
        g->dirty_tiles_x[g->dirty_tile_count] = tile_x;
        g->dirty_tiles_y[g->dirty_tile_count] = tile_y;
        g->dirty_tile_count++;
    } else {
        /* Queue overflow: reload visible viewport cleanly on next flush */
        g->dirty_tile_count = 0;
        force_full_redraw(g);
    }
}

/* ============================================================
 * Queries
 * ============================================================ */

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
    if (!g || !g->hw_allocated || g->hw_sprite_count == 0) {
        return 0;
    }
    if (first_sprite) {
        *first_sprite = g->hw_sprite_first;
    }
    if (count) {
        *count = g->hw_sprite_count;
    }
    return 1;
}

u8 NGGraphicGetRasterXInfo(const NGGraphic *g, NGGraphicRasterXInfo *info) {
    if (!g || !info || !g->hw_allocated || g->hw_sprite_count == 0) {
        return 0;
    }
    info->first_sprite = g->hw_sprite_first;

    if (graphic_is_chained(g)) {
        /* Chained columns: hardware positions followers after the head (1 write/line) */
        info->count = 1;
        info->base_x = g->screen_x;
        info->spacing = 0;
        return 1;
    }

    s16 tile_width = (s16)((TILE_SIZE * g->scale_x) >> 8);
    if (tile_width < 1) {
        tile_width = 1;
    }
    if (g->tile_mode == NG_GRAPHIC_TILE_INFINITE) {
        /* Circular buffer layout (see update_scroll_positions_limited) */
        info->count = g->cache.last_visible_cols;
        info->base_x = (s16)(SCROLL_INT(g->scroll_offset) - 2 * tile_width);
    } else {
        info->count = g->num_cols;
        info->base_x = g->screen_x;
    }
    info->spacing = tile_width;
    return 1;
}

/* ============================================================
 * Fast Sprite Batch (Particles & Projectiles)
 * ============================================================ */

void NGSpriteBatchClear(void) {
    batch_count = 0;
}

u8 NGSpriteBatchPushScaled(s16 screen_x, s16 screen_y, u32 scb1_entry, u8 palette, u8 shrink_h,
                           u8 shrink_v) {
    if (batch_count >= NG_SPRITE_BATCH_MAX)
        return 0;
    if (screen_x <= -TILE_SIZE || screen_x >= (s16)SCREEN_WIDTH || screen_y <= -TILE_SIZE ||
        screen_y >= (s16)SCREEN_HEIGHT) {
        return 0;
    }

    BatchSprite *b = &batch_sprites[batch_count++];
    b->x = screen_x;
    b->y = screen_y;
    b->scb1 = scb1_entry;
    b->palette = palette;
    b->shrink_h = (u8)(shrink_h & 0x0Fu);
    b->shrink_v = shrink_v;
    return 1;
}

u8 NGSpriteBatchPush(s16 screen_x, s16 screen_y, u32 scb1_entry, u8 palette) {
    return NGSpriteBatchPushScaled(screen_x, screen_y, scb1_entry, palette, 0x0Fu, 0xFFu);
}

u8 NGSpriteBatchCount(void) {
    return batch_count;
}

static void flush_sprite_batch(void) {
    u8 count = batch_count;

    if (count > 0) {
        NG_VRAM_DECLARE_BASE();

        /* SCB1: Write tile + attr + 1 blank guard row per active batch sprite */
        for (u8 i = 0; i < count; i++) {
            const BatchSprite *b = &batch_sprites[i];
            u16 spr = (u16)(BAND_BATCH_FIRST + i);
            NG_VRAM_SETUP_FAST(NG_SCB1_BASE + (spr * 64), 1);
            NG_VRAM_WRITE_FAST((u16)(b->scb1 >> 16));
            NG_VRAM_WRITE_FAST((u16)(((u16)b->palette << 8) | (u8)b->scb1));
            NG_VRAM_WRITE_FAST(0);
            NG_VRAM_WRITE_FAST(0);
        }

        /* SCB2: Shrink values in one contiguous burst */
        NG_VRAM_SETUP_FAST(NG_SCB2_BASE + BAND_BATCH_FIRST, 1);
        for (u8 i = 0; i < count; i++) {
            const BatchSprite *b = &batch_sprites[i];
            NG_VRAM_WRITE_FAST((u16)(((u16)b->shrink_h << 8) | b->shrink_v));
        }

        /* SCB3: Y positions (height=1 tile) in one contiguous burst */
        NG_VRAM_SETUP_FAST(NG_SCB3_BASE + BAND_BATCH_FIRST, 1);
        for (u8 i = 0; i < count; i++) {
            NG_VRAM_WRITE_FAST(NGSpriteSCB3(batch_sprites[i].y, 1));
        }

        /* SCB4: X positions in one contiguous burst */
        NG_VRAM_SETUP_FAST(NG_SCB4_BASE + BAND_BATCH_FIRST, 1);
        for (u8 i = 0; i < count; i++) {
            NG_VRAM_WRITE_FAST(NGSpriteSCB4(batch_sprites[i].x));
        }
    }

    if (count < prev_batch_count) {
        NGSpriteHideRange((u16)(BAND_BATCH_FIRST + count), (u16)(prev_batch_count - count));
    }
    prev_batch_count = count;
    last_drawn_batch_count = count;

    /* Auto-clear for immediate-mode per-frame pushing (preserve while paused) */
    if (!NGEngineIsPaused()) {
        batch_count = 0;
    }
}

/* ============================================================
 * System Functions
 * ============================================================ */

void NGGraphicSystemInit(void) {
    for (u8 i = 0; i < NG_GRAPHIC_MAX; i++) {
        graphics[i].active = 0;
        graphics[i].hw_allocated = 0;
    }
    render_count = 0;
    render_order_dirty = 1;

    /* Hardware sprite state is unknown at boot: make the first draw pass
     * sweep every priority band in full. */
    for (u8 b = 0; b < GRAPHIC_LAYER_COUNT; b++) {
        prev_band_end[b] = band_end[b];
    }
    batch_count = 0;
    prev_batch_count = NG_SPRITE_BATCH_MAX;
    last_drawn_batch_count = 0;

    graphics_initialized = 1;
}

void NGGraphicSystemDraw(void) {
    if (!graphics_initialized) {
        return;
    }

    /* Rebuild render order if needed */
    if (render_order_dirty) {
        rebuild_render_order();
    }

    /* Keep raster timer handlers from interleaving with the SCB write
     * sequences below - VRAMADDR is shared and write-only, so an interrupt
     * moving it mid-sequence would corrupt the remaining writes. */
    u16 sr = NGInterruptDisable();

    /* Per-layer priority-banded sprite allocation: each layer allocates inside
     * its own contiguous sprite range so changes in one layer never shuffle
     * another layer's sprite indices. */
    u16 band_idx[GRAPHIC_LAYER_COUNT];
    for (u8 b = 0; b < GRAPHIC_LAYER_COUNT; b++) {
        band_idx[b] = band_start[b];
    }

    for (u8 i = 0; i < render_count; i++) {
        NGGraphic *g = &graphics[render_order[i]];

        u8 band = (u8)g->layer;
        if (band >= GRAPHIC_LAYER_COUNT) {
            band = NG_GRAPHIC_LAYER_ENTITY;
        }

        u8 needed = g->num_cols;
        if ((u16)(band_idx[band] + needed) > band_end[band]) {
            continue; /* Band full */
        }

        u16 sprite_idx = band_idx[band];
        band_idx[band] = (u16)(band_idx[band] + needed);

        /* Allocate sprites */
        u8 sprite_moved = (g->hw_sprite_first != sprite_idx);
        u8 count_changed = (g->hw_sprite_count != needed);
        u8 reallocated = (sprite_moved || count_changed || !g->hw_allocated);

        if (reallocated) {
            g->hw_sprite_first = sprite_idx;
            g->hw_sprite_count = needed;
            g->hw_allocated = 1;
            force_full_redraw(g);
        }

        if (!g->visible) {
            if (reallocated) {
                NGSpriteHideRange(g->hw_sprite_first, g->hw_sprite_count);
            }
            continue;
        }

        if (graphic_is_offscreen(g)) {
            if (!g->culled || reallocated) {
                NGSpriteHideRange(g->hw_sprite_first, g->hw_sprite_count);
                g->culled = 1;
            }
            continue;
        }
        if (g->culled) {
            g->culled = 0;
            force_full_redraw(g);
        }

        /* Flush to hardware */
        flush_graphic(g);
    }

    /* Hide only sprites freed since the previous frame in each band */
    for (u8 b = 0; b < GRAPHIC_LAYER_COUNT; b++) {
        if (band_idx[b] < prev_band_end[b]) {
            NGSpriteHideRange(band_idx[b], (u16)(prev_band_end[b] - band_idx[b]));
        }
        prev_band_end[b] = band_idx[b];
    }

    /* Flush fast immediate-mode particle/bullet batch */
    flush_sprite_batch();

    NGInterruptRestore(sr);
}

void NGGraphicSystemReset(void) {
    /* Hide all sprites */
    NGSpriteHideRange(0, HW_SPRITE_COUNT);

    /* Everything is hidden now, so nothing is left over to sweep next frame */
    for (u8 b = 0; b < GRAPHIC_LAYER_COUNT; b++) {
        prev_band_end[b] = band_start[b];
    }
    batch_count = 0;
    prev_batch_count = 0;
    last_drawn_batch_count = 0;

    /* Reset all graphics */
    for (u8 i = 0; i < NG_GRAPHIC_MAX; i++) {
        graphics[i].active = 0;
        graphics[i].hw_allocated = 0;
    }

    render_count = 0;
    render_order_dirty = 1;
}
