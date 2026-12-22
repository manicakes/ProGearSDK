/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file graphic_tiles.c
 * @brief Tile uploads for graphics (see graphic_internal.h).
 */

#include "graphic_internal.h"

/* SCB1 entries are two words, tile number then attributes. The queue is only
 * word aligned, which is all the 68000 needs for a long. */
typedef u32 __attribute__((may_alias, aligned(2))) scb1_t;

/* ============================================================
 * Source rows
 *
 * Which source row each row of the graphic shows is the same for all columns,
 * so it is worked out once per upload.
 * ============================================================ */

static struct {
    u16 offset[MAX_ROWS]; /* entries from the first row */
    u8 lead;              /* blank rows before... */
    u8 count;             /* ...the rows in offset[]... */
    u8 trail;             /* ...and after them */
} rows;

/* v modulo size, for any v */
static u16 wrap(s16 v, u16 size) {
    if (v >= 0 && (u16)v < size)
        return (u16)v;
    s16 m = (s16)(v % (s16)size);
    return (u16)((m < 0) ? m + (s16)size : m);
}

/* Map one axis of a stretched 9-slice panel to its source */
static u16 slice_column(const NGGraphic *g, u16 col) {
    u16 src_w = g->src_tiles_w;
    u16 left = pixels_to_tiles(g->slice_left);
    u16 right = pixels_to_tiles(g->slice_right);
    if (left + right > src_w) {
        left = (u16)(src_w >> 1);
        right = (u16)(src_w - left);
    }
    u16 middle = (u16)(src_w - left - right);

    u16 src;
    if (col < left)
        src = col;
    else if (col + right >= g->num_cols)
        src = (u16)(src_w - (g->num_cols - col));
    else if (middle)
        src = (u16)(left + (u16)(col - left) % middle);
    else
        src = left;
    return (src < src_w) ? src : (u16)(src_w - 1);
}

static u16 slice_row(const NGGraphic *g, u16 row) {
    u16 src_h = g->src_tiles_h;
    u16 extra = (g->num_rows > src_h) ? (u16)(g->num_rows - src_h) : 0;
    u16 top = pixels_to_tiles(g->slice_top);
    u16 src;
    if (row <= top)
        src = row;
    else if (row <= top + extra)
        src = top; /* repeat the first row below the top border */
    else
        src = (u16)(row - extra);
    return (src < src_h) ? src : (u16)(src_h - 1);
}

static void prepare_rows(const NGGraphic *g) {
    u16 num_rows = g->num_rows;
    u16 src_h = g->src_tiles_h;
    s16 offset = (s16)(g->src_offset_y >> TILE_SHIFT);
    u8 flip = g->flip & NG_GRAPHIC_FLIP_V;

    /* Entries from one row to the next */
    u16 stride = (g->tilemap16 && !g->frame_scb1) ? g->src_tiles_w : 1;

    rows.lead = 0;
    rows.count = (u8)num_rows;
    rows.trail = 0;

    s16 src = flip ? (s16)(num_rows - 1 + offset) : offset;
    s16 step = flip ? -1 : 1;

    if (g->tile_mode == NG_GRAPHIC_TILE_CLIP) {
        u8 count = 0;
        for (u16 row = 0; row < num_rows; row++, src = (s16)(src + step)) {
            if (src >= 0 && src < (s16)src_h)
                rows.offset[count++] = (u16)((u16)src * stride);
            else if (count == 0)
                rows.lead++;
        }
        rows.count = count;
        rows.trail = (u8)(num_rows - rows.lead - count);
        return;
    }

    if (g->tile_mode == NG_GRAPHIC_TILE_9SLICE) {
        for (u16 row = 0; row < num_rows; row++) {
            u16 from = flip ? (u16)(num_rows - 1 - row) : row;
            rows.offset[row] = (u16)(slice_row(g, from) * stride);
        }
        return;
    }

    u16 at = wrap(src, src_h);
    u16 value = (u16)(at * stride);
    u16 last = (u16)((src_h - 1u) * stride);
    for (u16 row = 0; row < num_rows; row++) {
        rows.offset[row] = value;
        if (flip) {
            value = value ? (u16)(value - stride) : last;
        } else {
            value = (value == last) ? 0 : (u16)(value + stride);
        }
    }
}

/* Source column shown by a column of the graphic, or -1 for none */
static s16 source_column(const NGGraphic *g, s16 col) {
    if (g->tile_mode == NG_GRAPHIC_TILE_INFINITE) {
        u16 src = wrap(col, g->src_tiles_w);
        return (s16)((g->flip & NG_GRAPHIC_FLIP_H) ? g->src_tiles_w - 1 - src : src);
    }
    if (g->flip & NG_GRAPHIC_FLIP_H)
        col = (s16)(g->num_cols - 1 - col);
    if (g->tile_mode == NG_GRAPHIC_TILE_9SLICE)
        return (s16)slice_column(g, (u16)col);
    col = (s16)(col + (g->src_offset_x >> TILE_SHIFT));
    if (g->tile_mode == NG_GRAPHIC_TILE_CLIP)
        return (col >= 0 && col < (s16)g->src_tiles_w) ? col : -1;
    return (s16)wrap(col, g->src_tiles_w);
}

/* ============================================================
 * Terrain entries
 * ============================================================ */

typedef struct {
    u16 base_lo;
    u16 base_hi; /* tile number bits 16-19, in place for SCB1 */
    const u8 *tile_to_palette;
    u16 palette_count;
    u8 palette;
    u8 zone_palette; /* takes the place of palette, 0 = no */
} MapDecoder;

static void init_decoder(MapDecoder *d, const NGGraphic *g) {
    d->base_lo = (u16)g->effective_base;
    d->base_hi = (u16)((g->effective_base >> 12) & 0xF0u);
    d->tile_to_palette = g->tile_to_palette;
    d->palette_count = g->tile_to_palette ? g->tile_to_palette_count : 0;
    d->palette = g->palette;
    d->zone_palette = 0;
}

static inline u32 decode(const MapDecoder *d, u16 entry) {
    /* Bits 15-12 of an entry as SCB1 attributes */
    static const u8 flags[16] = {
        0x00, 0x04, 0x08, 0x0C, 0x02, 0x06, 0x0A, 0x0E,
        0x01, 0x05, 0x09, 0x0D, 0x03, 0x07, 0x0B, 0x0F,
    };

    u16 tile = entry & NG_TILE_MASK;
    if (tile == NG_TILE_EMPTY)
        return 0;

    u8 palette = (tile < d->palette_count) ? d->tile_to_palette[tile] : d->palette;
    if (d->zone_palette && palette == d->palette)
        palette = d->zone_palette;

    u16 lo = (u16)(d->base_lo + tile);
    u16 attr = (u16)(((u16)palette << 8) | d->base_hi | flags[(u8)(entry >> 8) >> 4]);
    if (lo < tile)
        attr = (u16)(attr + 0x10); /* the tile number passed 64K */
    return ((u32)lo << 16) | attr;
}

/* Lighting zone of a map column, counted from the first palette */
static u8 zone_of(const NGGraphic *g, s16 col) {
    s16 width = (s16)g->zone_width_tiles;
    s16 zone = col;
    if (width > 1)
        zone = (s16)((col >= 0) ? col / width : -((width - 1 - col) / width));
    return (u8)wrap(zone, g->zone_count);
}

/* Palette of a zone above (0) or below (1) the split row */
static u8 zone_palette(const NGGraphic *g, u8 zone, u8 below) {
    return (u8)(g->zone_base_pal + zone + (below ? g->zone_count : 0));
}

static inline u8 below_split(const NGGraphic *g, s16 row) {
    return (g->zone_split_row && row >= (s16)g->zone_split_row) ? 1 : 0;
}

/* Load the rows of a terrain column that are in use into the ring of rows */
static void load_terrain_column(const NGGraphic *g, MapDecoder *d, u16 sprite, s16 col) {
    s16 row = g->row_first;
    u16 left = (u16)(g->row_end - row);
    u16 slot = (u16)(row - g->row_base) & (MAX_ROWS - 1);

    u16 stride = g->src_tiles_w;
    s16 map_rows = (s16)g->src_tiles_h;
    const u16 *src = g->tilemap16 + col;
    if (row > 0)
        src += NGMulu16((u16)row, stride);

    u8 upper = 0, lower = 0;
    if (g->zone_count) {
        u8 zone = zone_of(g, col);
        upper = zone_palette(g, zone, 0);
        lower = zone_palette(g, zone, 1);
    }

    while (left) {
        u16 count = (u16)(MAX_ROWS - slot);
        if (count > left)
            count = left;
        left = (u16)(left - count);

        scb1_t *out = (scb1_t *)NGVramQRun((u16)(NG_SCB1_BASE + (sprite << 6) + slot * 2), 1,
                                           (u16)(count * 2));
        slot = 0;
        for (; count; count--, row++) {
            if (row < 0 || row >= map_rows) {
                *out++ = 0;
                continue;
            }
            d->zone_palette = below_split(g, row) ? lower : upper;
            *out++ = decode(d, *src);
            src += stride;
        }
    }
}

void _NGGraphicLoadRow(const NGGraphic *g, s16 row, s16 first, s16 end) {
    u8 prev = NGBankOpen(g->tilemap16, g->bank);
    MapDecoder d;
    init_decoder(&d, g);

    const u16 *src = NULL;
    if (row >= 0 && row < (s16)g->src_tiles_h)
        src = g->tilemap16 + NGMulu16((u16)row, g->src_tiles_w) + first;

    u8 below = below_split(g, row);
    u8 zone = 0;
    u8 until_next = 0; /* columns left in the zone */
    if (g->zone_count) {
        zone = zone_of(g, first);
        until_next = (u8)(g->zone_width_tiles - wrap(first, g->zone_width_tiles));
        d.zone_palette = zone_palette(g, zone, below);
    }

    u16 tile_row = (u16)(row - g->row_base) & (MAX_ROWS - 1);
    u8 slot = ring_slot(g, first);
    u16 left = (u16)(end - first);
    while (left) {
        u16 count = (u16)(g->hw_cols - slot);
        if (count > left)
            count = left;
        left = (u16)(left - count);

        /* Tile numbers and attributes of neighbours are both 64 words apart */
        u16 attr[MAX_RING_COLS];
        u16 address = (u16)(NG_SCB1_BASE + ((g->hw_first + slot) << 6) + tile_row * 2);
        slot = 0;
        u16 *out = NGVramQRun(address, 64, count);
        for (u16 i = 0; i < count; i++) {
            u32 entry = src ? decode(&d, *src++) : 0;
            *out++ = (u16)(entry >> 16);
            attr[i] = (u16)entry;
            if (g->zone_count && --until_next == 0) {
                until_next = g->zone_width_tiles;
                zone++;
                if (zone == g->zone_count)
                    zone = 0;
                d.zone_palette = zone_palette(g, zone, below);
            }
        }
        out = NGVramQRun((u16)(address + 1), 64, count);
        for (u16 i = 0; i < count; i++)
            *out++ = attr[i];
    }
    NGBankClose(prev);
}

void _NGGraphicLoadTile(const NGGraphic *g, s16 col, s16 row) {
    MapDecoder d;
    init_decoder(&d, g);
    if (g->zone_count)
        d.zone_palette = zone_palette(g, zone_of(g, col), below_split(g, row));

    u16 tile_row = (u16)(row - g->row_base) & (MAX_ROWS - 1);
    u16 sprite = (u16)(g->hw_first + ring_slot(g, col));
    scb1_t *out = (scb1_t *)NGVramQRun((u16)(NG_SCB1_BASE + (sprite << 6) + tile_row * 2), 1, 2);
    u8 prev = NGBankOpen(g->tilemap16, g->bank);
    *out = decode(&d, g->tilemap16[NGMulu16((u16)row, g->src_tiles_w) + (u16)col]);
    NGBankClose(prev);
}

/* ============================================================
 * Columns
 * ============================================================ */

static inline scb1_t *put_blank(scb1_t *out, u16 count) {
    while (count--)
        *out++ = 0;
    return out;
}

/* Tiles of a column of a packed map */
static scb1_t *put_packed(scb1_t *out, const NGGraphic *g, u16 col) {
    const u32 *src = g->frame_scb1 + NGMulu16(col, g->src_tiles_h);
    const u16 *offset = rows.offset;
    u32 keep = 0xFFFF00FFu;
    u32 change = ((u32)g->palette << 8) | g->flip;
    if (g->palette == NG_PAL_PER_TILE)
        keep = 0xFFFFFFFFu;

    for (u16 n = rows.count; n; n--)
        *out++ = (src[*offset++] & keep) ^ change;
    return out;
}

/* Tiles of a column of a graphic without a map: numbered down each column */
static scb1_t *put_raw(scb1_t *out, const NGGraphic *g, u16 col) {
    u32 first = g->effective_base + NGMulu16(col, g->src_tiles_h);
    u16 attr = (u16)(((u16)g->palette << 8) | g->flip);
    for (u16 i = 0; i < rows.count; i++) {
        u32 tile = first + rows.offset[i];
        *out++ = (tile << 16) | attr | ((tile >> 12) & 0xF0u);
    }
    return out;
}

/* Tiles of a column of a terrain map used as an ordinary graphic */
static scb1_t *put_terrain(scb1_t *out, const NGGraphic *g, MapDecoder *d, u16 col) {
    const u16 *src = g->tilemap16 + col;
    u8 upper = 0, lower = 0;
    u16 split = 0xFFFF; /* the offset of the first row below the split */
    if (g->zone_count) {
        u8 zone = zone_of(g, (s16)col);
        upper = zone_palette(g, zone, 0);
        lower = zone_palette(g, zone, 1);
        if (g->zone_split_row)
            split = (u16)NGMulu16(g->zone_split_row, g->src_tiles_w);
    }
    for (u16 i = 0; i < rows.count; i++) {
        u16 offset = rows.offset[i];
        d->zone_palette = (offset >= split) ? lower : upper;
        u32 entry = decode(d, src[offset]);
        *out++ = entry ? (entry ^ g->flip) : 0;
    }
    return out;
}

static inline void prepare_block(NGVramQTileBlock *block, const NGGraphic *g) {
    s16 rows_in_map = (s16)g->src_tiles_h;
    block->rows = g->num_rows;
    block->bank = g->bank;
    block->keep = 0xFFFF;
    block->change = g->flip;
    if (g->palette != NG_PAL_PER_TILE && g->palette != g->map_palette) {
        block->keep = 0x00FF;
        block->change = (u16)(((u16)g->palette << 8) | g->flip);
    }
    block->stride = (g->flip & NG_GRAPHIC_FLIP_H) ? (s16)-rows_in_map : rows_in_map;
}

void _NGGraphicLoadFrame(const NGGraphic *g) {
    NGVramQTileBlock block;
    prepare_block(&block, g);
    block.addr = (u16)(NG_SCB1_BASE + (g->hw_first << 6));
    block.columns = g->hw_cols;
    block.tiles = g->frame_scb1;
    if (g->flip & NG_GRAPHIC_FLIP_H)
        block.tiles += g->tiles_per_frame - g->src_tiles_h;
    _NGVramQPutTiles(&block, changes_entries(g), g->frame_cost);
}

void _NGGraphicLoadShape(const NGGraphic *g) {
    const NGFrameShape *shape = g->shape;
    u8 columns = shape->columns;
    u8 height = shape->rows;
    u8 mirrored = g->flip & NG_GRAPHIC_FLIP_H;
    NGVramQTileBlock block;
    prepare_block(&block, g);
    block.addr = (u16)(NG_SCB1_BASE + (g->hw_first << 6));
    block.tiles = shape->tiles;
    if (mirrored)
        block.tiles += NGMulu16((u16)(columns - 1), height);

    if (!(g->flip & NG_GRAPHIC_FLIP_V)) {
        u8 changed = changes_entries(g);
        block.stride = mirrored ? (s16)-height : (s16)height;
        block.columns = columns;
        block.rows = height;
        _NGVramQPutTiles(&block, changed, NGVramQTilesCost(columns, height, changed));
        return;
    }

    /* Upside down */
    u8 prev = NGBankOpen(shape->tiles, g->bank);
    u32 keep = 0xFFFF0000u | block.keep;
    const u32 *src = block.tiles;
    for (; columns; columns--) {
        scb1_t *out = (scb1_t *)NGVramQRun(block.addr, 1, (u16)(height * 2));
        src += height;
        for (u8 row = height; row; row--)
            *out++ = (*--src & keep) ^ block.change;
        src += mirrored ? -(s16)height : (s16)height;
        block.addr = (u16)(block.addr + 64);
    }
    NGBankClose(prev);
}

/**
 * Let VBlank copy the columns from the map.
 *
 * That works when every column shows consecutive rows of the map, which is so
 * for everything but panels, vertical flips and vertical repeats.
 * @return 0 if it does not
 */
static u8 load_from_rom(const NGGraphic *g, s16 first, s16 end) {
    s16 src_h = (s16)g->src_tiles_h;
    s16 row = 0;
    if (g->flip & NG_GRAPHIC_FLIP_V)
        return 0;
    if (g->tile_mode == NG_GRAPHIC_TILE_9SLICE) {
        if (g->num_rows != g->src_tiles_h)
            return 0;
    } else {
        row = (s16)(g->src_offset_y >> TILE_SHIFT);
        if (row < 0 || row + g->num_rows > src_h)
            return 0;
    }

    NGVramQTileBlock block;
    prepare_block(&block, g);
    s16 step = (g->flip & NG_GRAPHIC_FLIP_H) ? -1 : 1;
    const u32 *map = g->frame_scb1 + row;

    /* Neighbours in the map that go to consecutive sprites are one block */
    for (s16 col = first; col < end;) {
        u16 sprite = (u16)(g->hw_first + (g->ring ? ring_slot(g, col) : (u8)col));
        s16 src = source_column(g, col);
        block.addr = (u16)(NG_SCB1_BASE + (sprite << 6));
        col++;
        if (src < 0) {
            NGVramQFill(block.addr, 1, 0, (u16)(g->num_rows * 2));
            continue;
        }

        s16 left = (step > 0) ? (s16)(g->src_tiles_w - 1 - src) : src;
        if (left > end - col)
            left = (s16)(end - col);
        s16 to_wrap = (s16)(g->hw_first + g->hw_cols - 1 - sprite);
        if (left > to_wrap)
            left = to_wrap;
        if (g->tile_mode == NG_GRAPHIC_TILE_9SLICE && g->num_cols != g->src_tiles_w)
            left = 0;

        block.tiles = map + NGMulu16((u16)src, g->src_tiles_h);
        block.columns = (u8)(left + 1);
        NGVramQTiles(&block);
        col = (s16)(col + left);
    }
    return 1;
}

/* Put the tiles together here */
static void load_columns(const NGGraphic *g, s16 first, s16 end) {
    MapDecoder d;
    init_decoder(&d, g);

    if (g->terrain) {
        for (s16 col = first; col < end; col++)
            load_terrain_column(g, &d, (u16)(g->hw_first + ring_slot(g, col)), col);
        return;
    }

    prepare_rows(g);
    for (s16 col = first; col < end; col++) {
        u16 sprite = (u16)(g->hw_first + (g->ring ? ring_slot(g, col) : (u8)col));
        scb1_t *out =
            (scb1_t *)NGVramQRun((u16)(NG_SCB1_BASE + (sprite << 6)), 1, (u16)(g->num_rows * 2));
        s16 src = source_column(g, col);
        if (src < 0) {
            put_blank(out, g->num_rows);
            continue;
        }
        if (rows.lead)
            out = put_blank(out, rows.lead);
        if (g->frame_scb1)
            out = put_packed(out, g, (u16)src);
        else if (g->tilemap16)
            out = put_terrain(out, g, &d, (u16)src);
        else
            out = put_raw(out, g, (u16)src);
        if (rows.trail)
            put_blank(out, rows.trail);
    }
}

void _NGGraphicLoadColumns(const NGGraphic *g, s16 first, s16 end) {
    if (g->whole) {
        _NGGraphicLoadFrame(g);
    } else if (!g->frame_scb1 || !load_from_rom(g, first, end)) {
        const void *map = g->frame_scb1 ? (const void *)g->frame_scb1 : (const void *)g->tilemap16;
        u8 prev = NGBankOpen(map, g->bank);
        load_columns(g, first, end);
        NGBankClose(prev);
    }
}
