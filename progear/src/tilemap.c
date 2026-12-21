/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#include <tilemap.h>
#include <camera.h>
#include <graphic.h>
#include <ng_string.h>

#include "sdk_internal.h"

typedef struct {
    const NGTilemapAsset *asset;
    u16 *ram_tiles;    /* Optional RAM copy of tile_data for runtime mutation */
    u8 *ram_collision; /* Optional RAM copy of collision_data for runtime mutation */
    fixed world_x, world_y;
    u8 z;
    u8 visible;
    u8 in_scene;
    u8 active;
    u8 gen;
    u8 zone_base_pal;
    u8 zone_count;
    u8 zone_width_tiles;
    u8 zone_split_row;
    u16 zone_last_amb;
    u32 zone_lit_mask[2];
    NGColor zone_amb_pal[NG_PAL_SIZE];
    const NGDynLightMaterial *zone_prep_mat;
    NGDynLightPrepped zone_prep;

    NGGraphic *graphic;
} Tilemap;

static Tilemap tilemaps[NG_TILEMAP_MAX];

/* Floor division by 16 (NG_TILE_SIZE) for signed pixel coordinates */
static inline s16 px_to_tile(s16 px) {
    return (px >= 0) ? (s16)(px >> 4) : (s16) - ((-(s32)px + 15) >> 4);
}

static inline const u16 *tilemap_tiles(const Tilemap *tm) {
    return tm->ram_tiles ? tm->ram_tiles : tm->asset->tile_data;
}

static inline const u8 *tilemap_collision(const Tilemap *tm) {
    return tm->ram_collision ? tm->ram_collision : tm->asset->collision_data;
}

/* Resolve a generational handle to an active tilemap, or NULL if stale/invalid. */
static Tilemap *resolve_tilemap(NGTilemapHandle handle) {
    if (handle == NG_TILEMAP_INVALID)
        return NULL;
    u8 idx = NGHandleIndex(handle);
    if (idx >= NG_TILEMAP_MAX)
        return NULL;
    Tilemap *tm = &tilemaps[idx];
    if (!tm->active || tm->gen != NGHandleGen(handle))
        return NULL;
    return tm;
}

static inline void clamp_tile_bounds(const NGTilemapAsset *asset, s16 *left, s16 *right, s16 *top,
                                     s16 *bottom) {
    if (*left < 0)
        *left = 0;
    if (*right >= (s16)asset->width_tiles)
        *right = (s16)(asset->width_tiles - 1);
    if (*top < 0)
        *top = 0;
    if (*bottom >= (s16)asset->height_tiles)
        *bottom = (s16)(asset->height_tiles - 1);
}

void _NGTilemapSystemInit(void) {
    for (u8 i = 0; i < NG_TILEMAP_MAX; i++) {
        tilemaps[i].active = 0;
        tilemaps[i].in_scene = 0;
        tilemaps[i].graphic = NULL;
        tilemaps[i].ram_tiles = NULL;
        tilemaps[i].ram_collision = NULL;
        tilemaps[i].zone_base_pal = 0;
        tilemaps[i].zone_count = 0;
        tilemaps[i].zone_width_tiles = 0;
        tilemaps[i].zone_split_row = 0;
        tilemaps[i].zone_last_amb = 0xFFFFu;
        tilemaps[i].zone_lit_mask[0] = 0xFFFFFFFFu;
        tilemaps[i].zone_lit_mask[1] = 0xFFFFFFFFu;
        tilemaps[i].zone_prep_mat = NULL;
        if (tilemaps[i].gen == 0) {
            tilemaps[i].gen = 1;
        }
    }
}

void _NGTilemapDestroyAll(void) {
    for (u8 i = 0; i < NG_TILEMAP_MAX; i++) {
        if (tilemaps[i].active) {
            NGTilemapDestroy(NGHandleMake(i, tilemaps[i].gen));
        }
    }
}

static void sync_tilemap_graphic(Tilemap *tm) {
    if (!tm->graphic || !tm->asset || !tm->visible)
        return;

    fixed cam_x = NGCameraGetRenderX();
    fixed cam_y = NGCameraGetRenderY();
    u16 cam_scale = NGCameraGetScale();

    /* Calculate view bounds in world space */
    s16 view_left = FIX_INT(cam_x - tm->world_x);
    s16 view_top = FIX_INT(cam_y - tm->world_y);

    /* Floor-snap to tile boundaries for source offset */
    s16 tile_offset_x = (s16)(px_to_tile(view_left) * NG_TILE_SIZE);
    s16 tile_offset_y = (s16)(px_to_tile(view_top) * NG_TILE_SIZE);

    /* Calculate screen position (where first visible tile appears) */
    s16 sub_x = (s16)(tile_offset_x - view_left);
    s16 sub_y = (s16)(tile_offset_y - view_top);
    s16 screen_x =
        (cam_scale == NG_GRAPHIC_SCALE_ONE) ? sub_x : (s16)(NGMuls16(sub_x, (s16)cam_scale) >> 8);
    s16 screen_y =
        (cam_scale == NG_GRAPHIC_SCALE_ONE) ? sub_y : (s16)(NGMuls16(sub_y, (s16)cam_scale) >> 8);

    NGGraphicSetPosition(tm->graphic, screen_x, screen_y);
    NGGraphicSetSourceOffset(tm->graphic, tile_offset_x, tile_offset_y);
    NGGraphicSetScale(tm->graphic, cam_scale);
}

NGTilemapHandle NGTilemapCreate(const NGTilemapAsset *asset) {
    if (!asset)
        return NG_TILEMAP_INVALID;

    u8 slot = NG_TILEMAP_MAX;
    for (u8 i = 0; i < NG_TILEMAP_MAX; i++) {
        if (!tilemaps[i].active) {
            slot = i;
            break;
        }
    }
    if (slot >= NG_TILEMAP_MAX)
        return NG_TILEMAP_INVALID;

    Tilemap *tm = &tilemaps[slot];

    u16 disp_w = (u16)(NG_TILEMAP_MAX_COLS * NG_TILE_SIZE);
    u16 disp_h = (u16)(NG_TILEMAP_MAX_ROWS * NG_TILE_SIZE);

    NGGraphicConfig cfg = {.width = disp_w,
                           .height = disp_h,
                           .tile_mode = NG_GRAPHIC_TILE_CLIP,
                           .layer = NG_GRAPHIC_LAYER_WORLD,
                           .z_order = 0};
    tm->graphic = NGGraphicCreate(&cfg);
    if (!tm->graphic) {
        return NG_TILEMAP_INVALID;
    }

    NGGraphicSetSourceTilemap(tm->graphic, asset->base_tile, asset->tile_data, asset->width_tiles,
                              asset->height_tiles, asset->tile_to_palette,
                              asset->tile_to_palette_count, asset->default_palette);
    NGGraphicSetVisible(tm->graphic, 0);

    tm->asset = asset;
    tm->ram_tiles = NULL;
    tm->ram_collision = NULL;
    tm->world_x = 0;
    tm->world_y = 0;
    tm->z = 0;
    tm->visible = 1;
    tm->in_scene = 0;
    tm->active = 1;
    tm->zone_base_pal = 0;
    tm->zone_count = 0;
    tm->zone_width_tiles = 0;
    tm->zone_split_row = 0;
    tm->zone_last_amb = 0xFFFFu;
    tm->zone_lit_mask[0] = 0xFFFFFFFFu;
    tm->zone_lit_mask[1] = 0xFFFFFFFFu;
    tm->zone_prep_mat = NULL;
    if (tm->gen == 0) {
        tm->gen = 1;
    }

    return NGHandleMake(slot, tm->gen);
}

void NGTilemapAddToScene(NGTilemapHandle handle, fixed world_x, fixed world_y, u8 z) {
    Tilemap *tm = resolve_tilemap(handle);
    if (!tm)
        return;

    tm->world_x = world_x;
    tm->world_y = world_y;
    tm->z = z;
    tm->in_scene = 1;

    if (tm->graphic) {
        NGGraphicSetZOrder(tm->graphic, z);
        NGGraphicSetVisible(tm->graphic, tm->visible);
        sync_tilemap_graphic(tm);
    }
}

void NGTilemapRemoveFromScene(NGTilemapHandle handle) {
    Tilemap *tm = resolve_tilemap(handle);
    if (!tm)
        return;

    tm->in_scene = 0;

    if (tm->graphic) {
        NGGraphicSetVisible(tm->graphic, 0);
    }
}

void NGTilemapDestroy(NGTilemapHandle handle) {
    Tilemap *tm = resolve_tilemap(handle);
    if (!tm)
        return;

    if (tm->graphic) {
        NGGraphicDestroy(tm->graphic);
        tm->graphic = NULL;
    }

    tm->in_scene = 0;
    tm->ram_tiles = NULL;
    tm->ram_collision = NULL;
    tm->zone_base_pal = 0;
    tm->zone_count = 0;
    tm->zone_width_tiles = 0;
    tm->zone_split_row = 0;
    tm->zone_last_amb = 0xFFFFu;
    tm->zone_lit_mask[0] = 0xFFFFFFFFu;
    tm->zone_lit_mask[1] = 0xFFFFFFFFu;
    tm->zone_prep_mat = NULL;
    tm->active = 0;
    tm->gen = NGHandleNextGen(tm->gen);
}

void NGTilemapSetPos(NGTilemapHandle handle, fixed world_x, fixed world_y) {
    Tilemap *tm = resolve_tilemap(handle);
    if (!tm)
        return;

    tm->world_x = world_x;
    tm->world_y = world_y;
}

void NGTilemapSetZ(NGTilemapHandle handle, u8 z) {
    Tilemap *tm = resolve_tilemap(handle);
    if (!tm)
        return;
    if (tm->z != z) {
        tm->z = z;
        if (tm->graphic) {
            NGGraphicSetZOrder(tm->graphic, z);
        }
    }
}

void NGTilemapSetVisible(NGTilemapHandle handle, u8 visible) {
    Tilemap *tm = resolve_tilemap(handle);
    if (!tm)
        return;
    tm->visible = visible ? 1 : 0;

    if (tm->in_scene && tm->graphic) {
        NGGraphicSetVisible(tm->graphic, tm->visible);
    }
}

void NGTilemapGetDimensions(NGTilemapHandle handle, u16 *width_out, u16 *height_out) {
    Tilemap *tm = resolve_tilemap(handle);
    if (!tm || !tm->asset) {
        if (width_out)
            *width_out = 0;
        if (height_out)
            *height_out = 0;
        return;
    }
    if (width_out)
        *width_out = (u16)(tm->asset->width_tiles * NG_TILE_SIZE);
    if (height_out)
        *height_out = (u16)(tm->asset->height_tiles * NG_TILE_SIZE);
}

u8 NGTilemapGetCollision(NGTilemapHandle handle, fixed world_x, fixed world_y) {
    Tilemap *tm = resolve_tilemap(handle);
    if (!tm || !tm->asset)
        return 0;
    const u8 *coll_data = tilemap_collision(tm);
    if (!coll_data)
        return 0;

    s16 tile_x = px_to_tile(FIX_INT(world_x - tm->world_x));
    s16 tile_y = px_to_tile(FIX_INT(world_y - tm->world_y));

    if (tile_x < 0 || tile_x >= (s16)tm->asset->width_tiles || tile_y < 0 ||
        tile_y >= (s16)tm->asset->height_tiles) {
        return 0;
    }

    u32 idx = (u32)(u16)tile_y * tm->asset->width_tiles + (u16)tile_x;
    return coll_data[idx];
}

u16 NGTilemapGetTileAt(NGTilemapHandle handle, u16 tile_x, u16 tile_y) {
    Tilemap *tm = resolve_tilemap(handle);
    if (!tm || !tm->asset)
        return NG_TILE_EMPTY;

    if (tile_x >= tm->asset->width_tiles || tile_y >= tm->asset->height_tiles) {
        return NG_TILE_EMPTY;
    }

    const u16 *tiles = tilemap_tiles(tm);
    u32 idx = (u32)tile_y * tm->asset->width_tiles + tile_x;
    return tiles[idx];
}

u8 NGTilemapTestAABB(NGTilemapHandle handle, fixed x, fixed y, fixed half_w, fixed half_h,
                     u8 *flags_out) {
    Tilemap *tm = resolve_tilemap(handle);
    if (!tm || !tm->asset) {
        if (flags_out)
            *flags_out = 0;
        return 0;
    }
    const u8 *coll_data = tilemap_collision(tm);
    if (!coll_data) {
        if (flags_out)
            *flags_out = 0;
        return 0;
    }

    s16 left_tile = px_to_tile(FIX_INT(x - half_w - tm->world_x));
    s16 right_tile = px_to_tile(FIX_INT(x + half_w - tm->world_x));
    s16 top_tile = px_to_tile(FIX_INT(y - half_h - tm->world_y));
    s16 bottom_tile = px_to_tile(FIX_INT(y + half_h - tm->world_y));
    clamp_tile_bounds(tm->asset, &left_tile, &right_tile, &top_tile, &bottom_tile);

    u8 result = 0;
    for (s16 ty = top_tile; ty <= bottom_tile; ty++) {
        u32 row_base = (u32)(u16)ty * tm->asset->width_tiles;
        for (s16 tx = left_tile; tx <= right_tile; tx++) {
            result |= coll_data[row_base + (u16)tx];
        }
    }

    if (flags_out)
        *flags_out = result;
    return (result & NG_TILE_SOLID) ? 1 : 0;
}

u8 NGTilemapResolveAABB(NGTilemapHandle handle, fixed *x, fixed *y, fixed half_w, fixed half_h,
                        fixed *vel_x, fixed *vel_y) {
    Tilemap *tm = resolve_tilemap(handle);
    if (!tm || !tm->asset)
        return NG_COLL_NONE;
    const u8 *coll_data = tilemap_collision(tm);
    if (!coll_data)
        return NG_COLL_NONE;

    u16 map_w = tm->asset->width_tiles;
    u16 map_h = tm->asset->height_tiles;
    s16 world_x_px = FIX_INT(tm->world_x);
    s16 world_y_px = FIX_INT(tm->world_y);

    u8 result = NG_COLL_NONE;
    fixed new_x = *x;
    fixed new_y = *y + *vel_y;

    /* Vertical resolution first: swept directional check */
    if (*vel_y != 0) {
        s16 left_tile = px_to_tile(FIX_INT(*x - half_w) - world_x_px);
        s16 right_tile = px_to_tile(FIX_INT(*x + half_w) - world_x_px);
        s16 top_tile = px_to_tile(FIX_INT(((*vel_y > 0) ? *y : new_y) - half_h) - world_y_px);
        s16 bottom_tile = px_to_tile(FIX_INT(((*vel_y > 0) ? new_y : *y) + half_h) - world_y_px);
        clamp_tile_bounds(tm->asset, &left_tile, &right_tile, &top_tile, &bottom_tile);

        u8 hit = 0;
        s16 hit_ty = 0;

        if (*vel_y > 0) {
            s16 old_bottom_px = (s16)(FIX_INT(*y + half_h) - world_y_px);
            for (s16 ty = top_tile; ty <= bottom_tile && !hit; ty++) {
                u32 row_base = (u32)(u16)ty * map_w;
                for (s16 tx = left_tile; tx <= right_tile && !hit; tx++) {
                    u8 coll = coll_data[row_base + (u16)tx];
                    if (coll & NG_TILE_SOLID) {
                        hit = 1;
                        hit_ty = ty;
                    } else if (coll & NG_TILE_PLATFORM) {
                        if (old_bottom_px <= (s16)(ty * NG_TILE_SIZE)) {
                            hit = 1;
                            hit_ty = ty;
                        }
                    }
                }
            }
            if (hit) {
                result |= NG_COLL_BOTTOM;
                s16 tile_top = (s16)(hit_ty * NG_TILE_SIZE + world_y_px);
                new_y = FIX(tile_top) - half_h - 1;
                *vel_y = 0;
            }
        } else {
            for (s16 ty = bottom_tile; ty >= top_tile && !hit; ty--) {
                u32 row_base = (u32)(u16)ty * map_w;
                for (s16 tx = left_tile; tx <= right_tile && !hit; tx++) {
                    if (coll_data[row_base + (u16)tx] & NG_TILE_SOLID) {
                        hit = 1;
                        hit_ty = ty;
                    }
                }
            }
            if (hit) {
                result |= NG_COLL_TOP;
                s16 tile_bottom = (s16)((hit_ty + 1) * NG_TILE_SIZE + world_y_px);
                new_y = FIX(tile_bottom) + half_h + 1;
                *vel_y = 0;
            }
        }
    }

    /* Horizontal resolution using resolved Y position */
    if (*vel_x != 0) {
        new_x = *x + *vel_x;

        s16 left_tile = px_to_tile(FIX_INT(((*vel_x > 0) ? *x : new_x) - half_w) - world_x_px);
        s16 right_tile = px_to_tile(FIX_INT(((*vel_x > 0) ? new_x : *x) + half_w) - world_x_px);
        s16 top_tile = px_to_tile(FIX_INT(new_y - half_h + FIX(2)) - world_y_px);
        s16 bottom_tile = px_to_tile(FIX_INT(new_y + half_h - FIX(2)) - world_y_px);
        clamp_tile_bounds(tm->asset, &left_tile, &right_tile, &top_tile, &bottom_tile);

        u8 hit = 0;
        s16 hit_tx = 0;

        if (*vel_x > 0) {
            for (s16 tx = left_tile; tx <= right_tile && !hit; tx++) {
                for (s16 ty = top_tile; ty <= bottom_tile && !hit; ty++) {
                    u32 idx = (u32)(u16)ty * map_w + (u16)tx;
                    if (coll_data[idx] & NG_TILE_SOLID) {
                        hit = 1;
                        hit_tx = tx;
                    }
                }
            }
            if (hit) {
                result |= NG_COLL_RIGHT;
                s16 tile_left = (s16)(hit_tx * NG_TILE_SIZE + world_x_px);
                new_x = FIX(tile_left) - half_w - 1;
                *vel_x = 0;
            }
        } else {
            for (s16 tx = right_tile; tx >= left_tile && !hit; tx--) {
                for (s16 ty = top_tile; ty <= bottom_tile && !hit; ty++) {
                    u32 idx = (u32)(u16)ty * map_w + (u16)tx;
                    if (coll_data[idx] & NG_TILE_SOLID) {
                        hit = 1;
                        hit_tx = tx;
                    }
                }
            }
            if (hit) {
                result |= NG_COLL_LEFT;
                s16 tile_right = (s16)((hit_tx + 1) * NG_TILE_SIZE + world_x_px);
                new_x = FIX(tile_right) + half_w + 1;
                *vel_x = 0;
            }
        }
    }

    /* 45-degree slope resolution */
    if (*vel_y >= 0) {
        s16 foot_x = (s16)(FIX_INT(new_x) - world_x_px);
        s16 foot_y = (s16)(FIX_INT(new_y + half_h) - world_y_px);
        s16 tx = px_to_tile(foot_x);
        s16 ty = px_to_tile(foot_y);

        if (tx >= 0 && tx < (s16)map_w) {
            for (s16 check_ty = ty; check_ty >= (s16)(ty - 1); check_ty--) {
                if (check_ty < 0 || check_ty >= (s16)map_h)
                    continue;
                u8 coll = coll_data[(u32)(u16)check_ty * map_w + (u16)tx];
                if (!(coll & (NG_TILE_SLOPE_L | NG_TILE_SLOPE_R)))
                    continue;

                s16 lx = (s16)(foot_x - tx * NG_TILE_SIZE);
                if (lx < 0)
                    lx = 0;
                if (lx >= NG_TILE_SIZE)
                    lx = NG_TILE_SIZE - 1;

                s16 local_surface_y =
                    (coll & NG_TILE_SLOPE_L) ? (s16)((NG_TILE_SIZE - 1) - lx) : lx;
                s16 surface_y = (s16)(check_ty * NG_TILE_SIZE + local_surface_y);

                s16 tile_bottom = (s16)((check_ty + 1) * NG_TILE_SIZE);
                if (foot_y >= surface_y && foot_y <= tile_bottom) {
                    new_y = FIX(surface_y + world_y_px) - half_h - 1;
                    *vel_y = 0;
                    result |= NG_COLL_BOTTOM;
                    break;
                }
            }
        }
    }

    *x = new_x;
    *y = new_y;
    return result;
}

u8 NGTilemapEnableMutable(NGTilemapHandle handle, NGArena *arena) {
    Tilemap *tm = resolve_tilemap(handle);
    if (!tm || !tm->asset || !arena)
        return 0;

    if (tm->ram_tiles && tm->ram_collision)
        return 1;

    u32 count = (u32)tm->asset->width_tiles * (u32)tm->asset->height_tiles;
    if (count == 0)
        return 0;

    NGArenaMark mark = NGArenaSave(arena);
    u16 *tiles_copy = NG_ARENA_ALLOC_ARRAY(arena, u16, count);
    u8 *coll_copy = NG_ARENA_ALLOC_ARRAY(arena, u8, count);
    if (!tiles_copy || !coll_copy) {
        NGArenaRestore(arena, mark);
        return 0;
    }

    if (tm->asset->tile_data) {
        memcpy(tiles_copy, tm->asset->tile_data, count * sizeof(u16));
    } else {
        memset(tiles_copy, 0, count * sizeof(u16));
    }

    if (tm->asset->collision_data) {
        memcpy(coll_copy, tm->asset->collision_data, count);
    } else {
        memset(coll_copy, 0, count);
    }

    tm->ram_tiles = tiles_copy;
    tm->ram_collision = coll_copy;

    if (tm->graphic) {
        NGGraphicSetSourceTilemap(tm->graphic, tm->asset->base_tile, tm->ram_tiles,
                                  tm->asset->width_tiles, tm->asset->height_tiles,
                                  tm->asset->tile_to_palette, tm->asset->tile_to_palette_count,
                                  tm->asset->default_palette);
    }
    return 1;
}

void NGTilemapSetTile(NGTilemapHandle handle, u16 tile_x, u16 tile_y, u16 tile_entry) {
    Tilemap *tm = resolve_tilemap(handle);
    if (!tm || !tm->asset || !tm->ram_tiles)
        return;

    if (tile_x >= tm->asset->width_tiles || tile_y >= tm->asset->height_tiles)
        return;

    u32 idx = (u32)tile_y * tm->asset->width_tiles + tile_x;
    if (tm->ram_tiles[idx] == tile_entry)
        return;

    tm->ram_tiles[idx] = tile_entry;
    if (tm->graphic) {
        NGGraphicDirtyTile(tm->graphic, tile_x, tile_y);
    }
}

void NGTilemapSetCollision(NGTilemapHandle handle, u16 tile_x, u16 tile_y, u8 collision) {
    Tilemap *tm = resolve_tilemap(handle);
    if (!tm || !tm->asset || !tm->ram_collision)
        return;

    if (tile_x >= tm->asset->width_tiles || tile_y >= tm->asset->height_tiles)
        return;

    u32 idx = (u32)tile_y * tm->asset->width_tiles + tile_x;
    tm->ram_collision[idx] = collision;
}

void NGTilemapSetZonePalettes(NGTilemapHandle handle, u8 base_pal, u8 zone_count,
                              u8 zone_width_tiles) {
    Tilemap *tm = resolve_tilemap(handle);
    if (!tm)
        return;

    if (zone_count == 0 || zone_width_tiles == 0 || zone_count > NG_TILEMAP_MAX_ZONES ||
        (u16)base_pal + (u16)zone_count > 256u) {
        tm->zone_base_pal = 0;
        tm->zone_count = 0;
        tm->zone_width_tiles = 0;
        tm->zone_split_row = 0;
    } else {
        tm->zone_base_pal = base_pal;
        tm->zone_count = zone_count;
        tm->zone_width_tiles = zone_width_tiles;
        if (tm->zone_split_row > 0 && (u16)base_pal + (u16)zone_count * 2u > 256u) {
            tm->zone_split_row = 0;
        }
    }
    tm->zone_last_amb = 0xFFFFu;
    tm->zone_lit_mask[0] = 0xFFFFFFFFu;
    tm->zone_lit_mask[1] = 0xFFFFFFFFu;
    tm->zone_prep_mat = NULL;

    if (tm->graphic) {
        NGGraphicSetZonePalettes(tm->graphic, tm->zone_base_pal, tm->zone_count,
                                 tm->zone_width_tiles);
        NGGraphicSetZoneSplitRow(tm->graphic, tm->zone_split_row);
    }
}

void NGTilemapSetZoneSplit(NGTilemapHandle handle, u8 split_row) {
    Tilemap *tm = resolve_tilemap(handle);
    if (!tm)
        return;

    if (split_row > 0 &&
        (tm->zone_count == 0 || (u16)tm->zone_base_pal + (u16)tm->zone_count * 2u > 256u)) {
        tm->zone_split_row = 0;
    } else {
        tm->zone_split_row = split_row;
    }
    tm->zone_last_amb = 0xFFFFu;
    tm->zone_lit_mask[0] = 0xFFFFFFFFu;
    tm->zone_lit_mask[1] = 0xFFFFFFFFu;
    tm->zone_prep_mat = NULL;

    if (tm->graphic) {
        NGGraphicSetZoneSplitRow(tm->graphic, tm->zone_split_row);
    }
}

typedef struct {
    s16 x;
    u16 max_dx; /* 0xFFFF = infinite directional light */
} BandLight;

/* Precompute each active light's horizontal reach at ref_y once per band using
 * exact 3D spherical rejection (avoids per-column squaring in the inner loop). */
static u8 prepare_band_lights(const NGDynLightWorld *world, s16 wy,
                              BandLight out[NG_DYNLIGHT_MAX]) {
    u8 count = 0;
    for (u8 li = 0; li < NG_DYNLIGHT_MAX; li++) {
        const NGDynLight *l = &world->lights[li];
        if (!l->active)
            continue;
        if (l->radius == 0) {
            out[count].x = 0;
            out[count].max_dx = 0xFFFFu;
            count++;
            continue;
        }
        u16 eff_rad = (u16)(l->radius - (l->radius >> 3));
        s16 dy = (s16)(l->y - wy);
        if (dy < 0)
            dy = (s16)-dy;
        if ((u16)dy >= eff_rad)
            continue;
        s16 vz = (l->z < 0) ? (s16)-l->z : l->z;
        if ((u16)vz >= eff_rad)
            continue;
        u32 yz2 = NGMulu16((u16)dy, (u16)dy) + NGMulu16((u16)vz, (u16)vz);
        u32 r2 = NGMulu16(eff_rad, eff_rad);
        if (yz2 >= r2)
            continue;
        /* Compute horizontal reach at ref_y to 1px precision so max_dx never over-pads. */
        u32 rem = r2 - yz2;
        u16 dx = eff_rad;
        while (dx > 4u && NGMulu16(dx, dx) > rem) {
            dx = (u16)(dx - 4u);
        }
        if (dx + 2u <= eff_rad && NGMulu16((u16)(dx + 2u), (u16)(dx + 2u)) <= rem) {
            dx = (u16)(dx + 2u);
        }
        if (dx < eff_rad) {
            dx = (u16)(dx + 1u);
        }
        out[count].x = l->x;
        out[count].max_dx = dx;
        count++;
    }
    return count;
}

static inline u8 band_point_lit(const BandLight *bl, u8 count, s16 wx) {
    for (u8 i = 0; i < count; i++) {
        if (bl[i].max_dx == 0xFFFFu)
            return 1;
        s16 dx = (s16)(bl[i].x - wx);
        if (dx < 0)
            dx = (s16)-dx;
        if ((u16)dx < bl[i].max_dx)
            return 1;
    }
    return 0;
}

static inline u8 band_light_near_mid(const BandLight *bl, u8 count, s16 mid_x) {
    for (u8 i = 0; i < count; i++) {
        if (bl[i].max_dx == 0xFFFFu)
            continue;
        s16 dx = (s16)(bl[i].x - mid_x);
        if (dx < 0)
            dx = (s16)-dx;
        if (dx <= 16 && (u16)dx < bl[i].max_dx)
            return 1;
    }
    return 0;
}

static inline void blend_pal50_inline(NGColor *dst, const NGColor *pal_a, const NGColor *pal_b) {
#if defined(__m68k__) && !defined(__CPPCHECK__)
    *dst++ = 0x8000u;
    const NGColor *pa = &pal_a[1];
    const NGColor *pb = &pal_b[1];
    u16 cnt = NG_DYNLIGHT_BUCKETS - 1u;
    u16 m777 = 0x0777u;
    u16 m111 = 0x0111u;
    u16 m7000 = 0x7000u;
    u16 da, db, shared, tmp;
    __asm__ volatile("1:\n\t"
                     "move.w (%[pa])+, %[da]\n\t"
                     "move.w (%[pb])+, %[db]\n\t"
                     "move.w %[da], %[shared]\n\t"
                     "and.w %[db], %[shared]\n\t"
                     "move.w %[shared], %[tmp]\n\t"
                     "and.w %[m111], %[tmp]\n\t"
                     "and.w %[m7000], %[shared]\n\t"
                     "lsr.w #1, %[da]\n\t"
                     "and.w %[m777], %[da]\n\t"
                     "lsr.w #1, %[db]\n\t"
                     "and.w %[m777], %[db]\n\t"
                     "add.w %[db], %[da]\n\t"
                     "add.w %[tmp], %[da]\n\t"
                     "or.w %[shared], %[da]\n\t"
                     "move.w %[da], (%[dst])+\n\t"
                     "dbra %[cnt], 1b\n\t"
                     : [pa] "+a"(pa), [pb] "+a"(pb), [dst] "+a"(dst), [cnt] "+d"(cnt),
                       [da] "=&d"(da), [db] "=&d"(db), [shared] "=&d"(shared), [tmp] "=&d"(tmp)
                     : [m777] "d"(m777), [m111] "d"(m111), [m7000] "d"(m7000)
                     : "memory", "cc");
#else
    NGDynLightBlendPal50(dst, pal_a, pal_b);
#endif
}

static inline u8 wrap_zone_slot(s16 zone_idx, u8 zone_count) {
    s16 rem = (s16)(zone_idx % (s16)zone_count);
    if (rem < 0)
        rem = (s16)(rem + (s16)zone_count);
    return (u8)rem;
}

static inline u8 next_zone_slot(u8 slot, u8 zc) {
    slot++;
    return (slot == zc) ? 0u : slot;
}

static inline void emit_zone_slot(s16 col, s16 first_col, s16 last_vis, u8 slot, u8 base_pal,
                                  u8 is_lit, const NGColor *pal, const NGColor *amb_pal,
                                  u32 prev_mask, u32 *next_mask) {
    if (col < first_col || col > last_vis)
        return;
    u32 bit = 1UL << slot;
    if (is_lit) {
        NGPalQueueSet((u8)(base_pal + slot), pal);
        *next_mask |= bit;
    } else if (prev_mask & bit) {
        NGPalQueueSet((u8)(base_pal + slot), amb_pal);
    }
}

static inline void emit_blend_slot(s16 col, s16 first_col, s16 last_vis, u8 slot, u8 base_pal,
                                   const NGColor *pal_a, const NGColor *pal_b, u32 *next_mask) {
    if (col < first_col || col > last_vis)
        return;
    u8 target = (u8)(base_pal + slot);
    NGColor *qdst = NGPalQueueAlloc(target);
    if (qdst) {
        blend_pal50_inline(qdst, pal_a, pal_b);
    } else {
        NGColor tmp[NG_PAL_SIZE];
        blend_pal50_inline(tmp, pal_a, pal_b);
        NGPalQueueSet(target, tmp);
    }
    *next_mask |= (1UL << slot);
}

static void apply_zone_band(Tilemap *tm, const NGDynLightWorld *world,
                            const NGDynLightPrepped *prep, const NGColor amb_pal[NG_PAL_SIZE],
                            u8 band, s16 ref_y, s16 tm_wx, s16 first_col, u8 force_amb,
                            u8 start_col, u8 col_count) {
    u8 zc = tm->zone_count;
    u8 full_view = force_amb || col_count == 0 || (start_col == 0 && col_count >= zc);
    if (!full_view && start_col >= zc)
        return;

    u8 eff_start = full_view ? 0u : start_col;
    u8 eff_count = full_view ? zc : col_count;
    if ((u16)eff_start + eff_count > zc) {
        eff_count = (u8)(zc - eff_start);
    }

    u8 base_pal = (u8)(tm->zone_base_pal + (band ? zc : 0u));
    u32 prev_mask = force_amb ? 0xFFFFFFFFu : tm->zone_lit_mask[band];
    u32 next_mask = 0;

    /* Compute active slice slot bitmask so partial-viewport updates preserve
     * dirty-tracking bits outside the slice without touching their palettes. */
    u32 slice_mask = 0;
    s16 slice_first = (s16)(first_col + (s16)eff_start);
    s16 slice_last = (s16)(slice_first + (s16)eff_count - 1);
    u8 z_start = eff_start;
    u8 z_end = (u8)(eff_start + eff_count);
    if (full_view) {
        slice_mask = (zc >= 32) ? 0xFFFFFFFFu : ((1UL << zc) - 1UL);
    } else if (tm->zone_width_tiles == 1 && zc >= 4) {
        u8 s = wrap_zone_slot(slice_first, zc);
        for (s16 c = slice_first; c <= slice_last; c++) {
            slice_mask |= (1UL << s);
            s = next_zone_slot(s, zc);
        }
    } else {
        s16 w = (s16)tm->zone_width_tiles;
        s16 first_zone =
            (first_col >= 0) ? (s16)(first_col / w) : (s16) - (((-first_col) + w - 1) / w);
        u8 s = wrap_zone_slot((s16)(first_zone + (s16)z_start), zc);
        for (u8 i = z_start; i < z_end; i++) {
            slice_mask |= (1UL << s);
            s = next_zone_slot(s, zc);
        }
    }

    BandLight bl[NG_DYNLIGHT_MAX];
    u8 bl_count = prepare_band_lights(world, ref_y, bl);

    /* Fast band-level Y early-out: if no active light can reach ref_y, clear
     * only previously lit slots within the active slice back to ambient. */
    if (bl_count == 0) {
        u32 to_clear = prev_mask & slice_mask;
        if (to_clear != 0) {
            u32 bit = 1UL;
            for (u8 s = 0; s < zc; s++, bit <<= 1) {
                if (to_clear & bit) {
                    NGPalQueueSet((u8)(base_pal + s), amb_pal);
                }
            }
        }
        tm->zone_lit_mask[band] &= ~slice_mask;
        return;
    }

    if (tm->zone_width_tiles == 1 && zc >= 4) {
        /* 16px per-column smooth adaptive lighting:
         * Base 3D Blinn-Phong keys sit on 4-tile (64px) world boundaries;
         * any 64px span whose center sits within 16px of a light refines its
         * 32px midpoint in 3D (guaranteeing <= 3 keys per bullet with zero
         * brightness ripple), while intermediate 16px columns write directly
         * into VBlank staging slots via inline SWAR RGB5 midpoint blending. */
        s16 first_key = (s16)(slice_first & ~3);
        s16 last_key = (s16)((slice_last + 3) & ~3);

        NGColor key_buf[2][NG_PAL_SIZE];
        NGColor mid_buf[NG_PAL_SIZE];
        u8 prev_buf = 0;
        u8 mid_budget = (bl_count <= 2) ? 1u : 0u;

        u8 slot = wrap_zone_slot(first_key, zc);
        s16 kx = (s16)(tm_wx + first_key * NG_TILE_SIZE + (NG_TILE_SIZE >> 1));
        u8 prev_lit = band_point_lit(bl, bl_count, kx);
        const NGColor *prev_pal = amb_pal;
        if (prev_lit) {
            NGColor *dst = (first_key >= slice_first && first_key <= slice_last)
                               ? NGPalQueueAlloc((u8)(base_pal + slot))
                               : NULL;
            if (dst) {
                NGDynLightComputePrepped(world, prep, kx, ref_y, dst);
                prev_pal = dst;
                next_mask |= (1UL << slot);
            } else {
                NGDynLightComputePrepped(world, prep, kx, ref_y, key_buf[prev_buf]);
                prev_pal = key_buf[prev_buf];
                emit_zone_slot(first_key, slice_first, slice_last, slot, base_pal, 1, prev_pal,
                               amb_pal, prev_mask, &next_mask);
            }
        } else {
            emit_zone_slot(first_key, slice_first, slice_last, slot, base_pal, 0, amb_pal, amb_pal,
                           prev_mask, &next_mask);
        }

        for (s16 kc = (s16)(first_key + 4); kc <= last_key; kc = (s16)(kc + 4)) {
            u8 s1 = next_zone_slot(slot, zc);
            u8 s2 = next_zone_slot(s1, zc);
            u8 s3 = next_zone_slot(s2, zc);
            u8 s4 = next_zone_slot(s3, zc);

            u8 curr_buf = (u8)(prev_buf ^ 1u);
            s16 mid_x = (s16)(kx + (NG_TILE_SIZE * 2));
            kx = (s16)(kx + (NG_TILE_SIZE * 4));

            u8 curr_lit = band_point_lit(bl, bl_count, kx);
            const NGColor *curr_pal = amb_pal;
            if (curr_lit) {
                NGColor *dst = (kc >= slice_first && kc <= slice_last)
                                   ? NGPalQueueAlloc((u8)(base_pal + s4))
                                   : NULL;
                if (dst) {
                    NGDynLightComputePrepped(world, prep, kx, ref_y, dst);
                    curr_pal = dst;
                    next_mask |= (1UL << s4);
                } else {
                    NGDynLightComputePrepped(world, prep, kx, ref_y, key_buf[curr_buf]);
                    curr_pal = key_buf[curr_buf];
                    emit_zone_slot(kc, slice_first, slice_last, s4, base_pal, 1, curr_pal, amb_pal,
                                   prev_mask, &next_mask);
                }
            } else {
                emit_zone_slot(kc, slice_first, slice_last, s4, base_pal, 0, amb_pal, amb_pal,
                               prev_mask, &next_mask);
            }

            /* Refine the 32px midpoint (kc - 2) in 3D when a light sits near the span center
             * (bounded to at most 1 refinement per band so rapid-fire multi-light bursts stay 60 FPS). */
            u8 refine_mid = 0;
            if (mid_budget > 0 && band_light_near_mid(bl, bl_count, mid_x)) {
                refine_mid = 1;
                mid_budget--;
            }
            u8 span_lit = (u8)(prev_lit | curr_lit | refine_mid);

            if (span_lit) {
                s16 mc = (s16)(kc - 2);
                NGColor *mdst = (mc >= slice_first && mc <= slice_last)
                                    ? NGPalQueueAlloc((u8)(base_pal + s2))
                                    : NULL;
                NGColor *mtgt = mdst ? mdst : mid_buf;
                if (refine_mid) {
                    NGDynLightComputePrepped(world, prep, mid_x, ref_y, mtgt);
                } else {
                    blend_pal50_inline(mtgt, prev_pal, curr_pal);
                }
                if (mdst) {
                    next_mask |= (1UL << s2);
                } else {
                    emit_zone_slot(mc, slice_first, slice_last, s2, base_pal, 1, mtgt, amb_pal,
                                   prev_mask, &next_mask);
                }

                /* Emit kc - 3 (1/4) and kc - 1 (3/4); on outer ambient tails skip the
                 * invisible 25%-of-tail outermost quarter column for crisper falloff. */
                if (prev_lit || refine_mid) {
                    emit_blend_slot((s16)(kc - 3), slice_first, slice_last, s1, base_pal, prev_pal,
                                    mtgt, &next_mask);
                } else {
                    emit_zone_slot((s16)(kc - 3), slice_first, slice_last, s1, base_pal, 0, amb_pal,
                                   amb_pal, prev_mask, &next_mask);
                }
                if (curr_lit || refine_mid) {
                    emit_blend_slot((s16)(kc - 1), slice_first, slice_last, s3, base_pal, mtgt,
                                    curr_pal, &next_mask);
                } else {
                    emit_zone_slot((s16)(kc - 1), slice_first, slice_last, s3, base_pal, 0, amb_pal,
                                   amb_pal, prev_mask, &next_mask);
                }
            } else if (prev_mask != 0) {
                emit_zone_slot((s16)(kc - 3), slice_first, slice_last, s1, base_pal, 0, amb_pal,
                               amb_pal, prev_mask, &next_mask);
                emit_zone_slot((s16)(kc - 2), slice_first, slice_last, s2, base_pal, 0, amb_pal,
                               amb_pal, prev_mask, &next_mask);
                emit_zone_slot((s16)(kc - 1), slice_first, slice_last, s3, base_pal, 0, amb_pal,
                               amb_pal, prev_mask, &next_mask);
            }

            slot = s4;
            prev_buf = curr_buf;
            prev_lit = curr_lit;
            prev_pal = curr_pal;
        }
    } else {
        s16 w = (s16)tm->zone_width_tiles;
        s16 first_zone =
            (first_col >= 0) ? (s16)(first_col / w) : (s16) - (((-first_col) + w - 1) / w);
        s16 zone_px = (s16)(w * NG_TILE_SIZE);
        s16 half_zone_px = (s16)(zone_px >> 1);
        u8 slot = wrap_zone_slot((s16)(first_zone + (s16)z_start), zc);
        s16 zone_wx = (s16)(tm_wx + (first_zone + (s16)z_start) * zone_px + half_zone_px);
        NGColor tmp_pal[NG_PAL_SIZE];

        for (u8 i = z_start; i < z_end; i++) {
            u32 bit = 1UL << slot;
            u8 target_pal = (u8)(base_pal + slot);

            if (band_point_lit(bl, bl_count, zone_wx)) {
                NGColor *qdst = NGPalQueueAlloc(target_pal);
                if (qdst) {
                    NGDynLightComputePrepped(world, prep, zone_wx, ref_y, qdst);
                } else {
                    NGDynLightComputePrepped(world, prep, zone_wx, ref_y, tmp_pal);
                    NGPalQueueSet(target_pal, tmp_pal);
                }
                next_mask |= bit;
            } else if (prev_mask & bit) {
                NGPalQueueSet(target_pal, amb_pal);
            }

            zone_wx = (s16)(zone_wx + zone_px);
            slot = next_zone_slot(slot, zc);
        }
    }

    if (full_view) {
        tm->zone_lit_mask[band] = next_mask;
    } else {
        tm->zone_lit_mask[band] =
            (tm->zone_lit_mask[band] & ~slice_mask) | (next_mask & slice_mask);
    }
}

static u8 refresh_cached_ambient(Tilemap *tm, const NGDynLightWorld *world,
                                 const NGDynLightMaterial *mat) {
    u16 amb_key = (u16)(((u16)(world->amb_r & 31u) << 10) | ((u16)(world->amb_g & 31u) << 5) |
                        (u16)(world->amb_b & 31u));
    if (amb_key != tm->zone_last_amb || tm->zone_prep_mat != mat) {
        tm->zone_last_amb = amb_key;
        NGDynLightComputeAmbient(world, mat, tm->zone_amb_pal);
        if (tm->zone_prep_mat != mat) {
            NGDynLightPrepMaterial(mat, &tm->zone_prep);
            tm->zone_prep_mat = mat;
        }
        return 1;
    }
    return 0;
}

void NGTilemapApplyDynLight(NGTilemapHandle handle, const NGDynLightWorld *world,
                            const NGDynLightMaterial *mat, s16 ref_y) {
    Tilemap *tm = resolve_tilemap(handle);
    if (!tm || !world || !mat || tm->zone_count == 0 || tm->zone_width_tiles == 0)
        return;

    s16 tm_wx = FIX_INT(tm->world_x);
    s16 view_left = FIX_INT(NGCameraGetRenderX() - tm->world_x);
    s16 first_col = px_to_tile(view_left);
    u8 force_amb = refresh_cached_ambient(tm, world, mat);

    apply_zone_band(tm, world, &tm->zone_prep, tm->zone_amb_pal, 0, ref_y, tm_wx, first_col,
                    force_amb, 0, 0);
}

void NGTilemapApplyDynLight2DSlice(NGTilemapHandle handle, const NGDynLightWorld *world,
                                   const NGDynLightMaterial *mat, s16 upper_y, s16 lower_y,
                                   u8 start_col, u8 col_count) {
    Tilemap *tm = resolve_tilemap(handle);
    if (!tm || !world || !mat || tm->zone_count == 0 || tm->zone_width_tiles == 0)
        return;

    s16 tm_wx = FIX_INT(tm->world_x);
    s16 view_left = FIX_INT(NGCameraGetRenderX() - tm->world_x);
    s16 first_col = px_to_tile(view_left);
    u8 force_amb = refresh_cached_ambient(tm, world, mat);

    apply_zone_band(tm, world, &tm->zone_prep, tm->zone_amb_pal, 0, upper_y, tm_wx, first_col,
                    force_amb, start_col, col_count);
    if (tm->zone_split_row > 0) {
        apply_zone_band(tm, world, &tm->zone_prep, tm->zone_amb_pal, 1, lower_y, tm_wx, first_col,
                        force_amb, start_col, col_count);
    }
}

void NGTilemapApplyDynLight2D(NGTilemapHandle handle, const NGDynLightWorld *world,
                              const NGDynLightMaterial *mat, s16 upper_y, s16 lower_y) {
    NGTilemapApplyDynLight2DSlice(handle, world, mat, upper_y, lower_y, 0, 0);
}

void _NGTilemapSyncGraphics(void) {
    for (u8 i = 0; i < NG_TILEMAP_MAX; i++) {
        Tilemap *tm = &tilemaps[i];
        if (tm->active && tm->in_scene) {
            sync_tilemap_graphic(tm);
        }
    }
}

void _NGTilemapCollectPalettes(u8 *palette_mask) {
    for (u8 i = 0; i < NG_TILEMAP_MAX; i++) {
        Tilemap *tm = &tilemaps[i];
        if (!tm->active || !tm->in_scene || !tm->asset)
            continue;

        _NGPaletteMaskSet(palette_mask, tm->asset->default_palette);

        if (tm->zone_count > 0) {
            u8 total_z = tm->zone_split_row ? (u8)(tm->zone_count * 2u) : tm->zone_count;
            for (u8 z = 0; z < total_z; z++) {
                _NGPaletteMaskSet(palette_mask, (u8)(tm->zone_base_pal + z));
            }
        }

        if (tm->asset->tile_to_palette) {
            u16 pal_count =
                tm->asset->tile_to_palette_count ? tm->asset->tile_to_palette_count : 256;
            for (u16 t = 0; t < pal_count; t++) {
                u8 pal = tm->asset->tile_to_palette[t];
                if (pal > 0) {
                    _NGPaletteMaskSet(palette_mask, pal);
                }
            }
        }
    }
}
