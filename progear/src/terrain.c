/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#include <terrain.h>
#include <camera.h>
#include <graphic.h>
#include <ng_string.h>

#include "sdk_internal.h"

typedef struct {
    const NGTerrainAsset *asset;
    u16 *ram_tiles;    /* Optional RAM copy of tile_data for runtime mutation */
    u8 *ram_collision; /* Optional RAM copy of collision_data for runtime mutation */
    fixed world_x, world_y;
    u8 z;
    u8 visible;
    u8 in_scene;
    u8 active;

    NGGraphic *graphic;
} Terrain;

static Terrain terrains[NG_TERRAIN_MAX];

/* Floor division by 16 (NG_TILE_SIZE) for signed pixel coordinates */
static inline s16 px_to_tile(s16 px) {
    return (px >= 0) ? (s16)(px >> 4) : (s16) - ((-(s32)px + 15) >> 4);
}

static inline const u16 *terrain_tiles(const Terrain *tm) {
    return tm->ram_tiles ? tm->ram_tiles : tm->asset->tile_data;
}

static inline const u8 *terrain_collision(const Terrain *tm) {
    return tm->ram_collision ? tm->ram_collision : tm->asset->collision_data;
}

/* Resolve a handle to an active terrain, or NULL if out of range or inactive. */
static Terrain *resolve_terrain(NGTerrainHandle handle) {
    if (handle < 0 || handle >= NG_TERRAIN_MAX)
        return NULL;
    Terrain *tm = &terrains[handle];
    return tm->active ? tm : NULL;
}

/** Clamp tile coordinate range to terrain asset bounds. */
static inline void clamp_tile_bounds(const NGTerrainAsset *asset, s16 *left, s16 *right, s16 *top,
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

void _NGTerrainSystemInit(void) {
    for (u8 i = 0; i < NG_TERRAIN_MAX; i++) {
        terrains[i].active = 0;
        terrains[i].in_scene = 0;
        terrains[i].graphic = NULL;
        terrains[i].ram_tiles = NULL;
        terrains[i].ram_collision = NULL;
    }
}

/**
 * Sync terrain graphic with camera state.
 * Updates position and source offset based on camera viewport.
 */
static void sync_terrain_graphic(Terrain *tm) {
    if (!tm->graphic || !tm->asset || !tm->visible)
        return;

    fixed cam_x = NGCameraGetRenderX();
    fixed cam_y = NGCameraGetRenderY();
    u8 zoom = NGCameraGetZoom();

    /* Calculate view bounds in world space */
    s16 view_left = FIX_INT(cam_x - tm->world_x);
    s16 view_top = FIX_INT(cam_y - tm->world_y);

    /* Floor-snap to tile boundaries for source offset (handles negative offsets) */
    s16 tile_offset_x = (s16)(px_to_tile(view_left) * NG_TILE_SIZE);
    s16 tile_offset_y = (s16)(px_to_tile(view_top) * NG_TILE_SIZE);

    /* Calculate screen position (where first visible tile appears) */
    s16 sub_x = (s16)(tile_offset_x - view_left);
    s16 sub_y = (s16)(tile_offset_y - view_top);
    s16 screen_x = (zoom == 16) ? sub_x : (s16)(NGMuls16(sub_x, (s16)zoom) >> 4);
    s16 screen_y = (zoom == 16) ? sub_y : (s16)(NGMuls16(sub_y, (s16)zoom) >> 4);

    NGGraphicSetPosition(tm->graphic, screen_x, screen_y);
    NGGraphicSetSourceOffset(tm->graphic, tile_offset_x, tile_offset_y);

    /* Apply camera zoom as scale */
    NGGraphicSetScale(tm->graphic, NGCameraZoomToScale(zoom));
}

NGTerrainHandle NGTerrainCreate(const NGTerrainAsset *asset) {
    if (!asset)
        return NG_TERRAIN_INVALID;

    NGTerrainHandle handle = NG_TERRAIN_INVALID;
    for (u8 i = 0; i < NG_TERRAIN_MAX; i++) {
        if (!terrains[i].active) {
            handle = i;
            break;
        }
    }
    if (handle == NG_TERRAIN_INVALID)
        return NG_TERRAIN_INVALID;

    Terrain *tm = &terrains[handle];

    /* Display dimensions cover down to 50% zoom; flush_tilemap_scroll hides
     * unused columns dynamically so only 22 sprites are active at 100% zoom. */
    u16 disp_w = (u16)(NG_TERRAIN_MAX_COLS * NG_TILE_SIZE);
    u16 disp_h = (u16)(NG_TERRAIN_MAX_ROWS * NG_TILE_SIZE);

    /* Create graphic with clip mode (don't tile outside terrain bounds) */
    NGGraphicConfig cfg = {.width = disp_w,
                           .height = disp_h,
                           .tile_mode = NG_GRAPHIC_TILE_CLIP,
                           .layer = NG_GRAPHIC_LAYER_WORLD,
                           .z_order = 0};
    tm->graphic = NGGraphicCreate(&cfg);
    if (!tm->graphic) {
        return NG_TERRAIN_INVALID;
    }

    /* Configure graphic source from 16-bit terrain asset */
    NGGraphicSetSourceTilemap(tm->graphic, asset->base_tile, asset->tile_data, asset->width_tiles,
                              asset->height_tiles, asset->tile_to_palette,
                              asset->tile_to_palette_count, asset->default_palette);

    /* Initially hidden */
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

    return handle;
}

void NGTerrainAddToScene(NGTerrainHandle handle, fixed world_x, fixed world_y, u8 z) {
    Terrain *tm = resolve_terrain(handle);
    if (!tm)
        return;

    tm->world_x = world_x;
    tm->world_y = world_y;
    tm->z = z;
    tm->in_scene = 1;

    /* Update graphic z-order and make visible */
    if (tm->graphic) {
        NGGraphicSetZOrder(tm->graphic, z);
        NGGraphicSetVisible(tm->graphic, tm->visible);
        sync_terrain_graphic(tm);
    }
}

void NGTerrainRemoveFromScene(NGTerrainHandle handle) {
    Terrain *tm = resolve_terrain(handle);
    if (!tm)
        return;

    tm->in_scene = 0;

    /* Hide graphic */
    if (tm->graphic) {
        NGGraphicSetVisible(tm->graphic, 0);
    }
}

void NGTerrainDestroy(NGTerrainHandle handle) {
    if (handle < 0 || handle >= NG_TERRAIN_MAX)
        return;

    Terrain *tm = &terrains[handle];

    /* Destroy graphic */
    if (tm->graphic) {
        NGGraphicDestroy(tm->graphic);
        tm->graphic = NULL;
    }

    NGTerrainRemoveFromScene(handle);
    tm->ram_tiles = NULL;
    tm->ram_collision = NULL;
    tm->active = 0;
}

void NGTerrainSetPos(NGTerrainHandle handle, fixed world_x, fixed world_y) {
    Terrain *tm = resolve_terrain(handle);
    if (!tm)
        return;

    tm->world_x = world_x;
    tm->world_y = world_y;
}

void NGTerrainSetZ(NGTerrainHandle handle, u8 z) {
    Terrain *tm = resolve_terrain(handle);
    if (!tm)
        return;
    if (tm->z != z) {
        tm->z = z;
        if (tm->graphic) {
            NGGraphicSetZOrder(tm->graphic, z);
        }
    }
}

void NGTerrainSetVisible(NGTerrainHandle handle, u8 visible) {
    Terrain *tm = resolve_terrain(handle);
    if (!tm)
        return;
    tm->visible = visible ? 1 : 0;

    /* Update graphic visibility if in scene */
    if (tm->in_scene && tm->graphic) {
        NGGraphicSetVisible(tm->graphic, tm->visible);
    }
}

void NGTerrainGetDimensions(NGTerrainHandle handle, u16 *width_out, u16 *height_out) {
    Terrain *tm = resolve_terrain(handle);
    if (!tm || !tm->asset) {
        if (width_out)
            *width_out = 0;
        if (height_out)
            *height_out = 0;
        return;
    }
    if (width_out)
        *width_out = tm->asset->width_tiles * NG_TILE_SIZE;
    if (height_out)
        *height_out = tm->asset->height_tiles * NG_TILE_SIZE;
}

u8 NGTerrainGetCollision(NGTerrainHandle handle, fixed world_x, fixed world_y) {
    Terrain *tm = resolve_terrain(handle);
    if (!tm || !tm->asset)
        return 0;
    const u8 *coll_data = terrain_collision(tm);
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

u16 NGTerrainGetTileAt(NGTerrainHandle handle, u16 tile_x, u16 tile_y) {
    Terrain *tm = resolve_terrain(handle);
    if (!tm || !tm->asset)
        return 0;

    if (tile_x >= tm->asset->width_tiles || tile_y >= tm->asset->height_tiles) {
        return 0;
    }

    const u16 *tiles = terrain_tiles(tm);
    u32 idx = (u32)tile_y * tm->asset->width_tiles + tile_x;
    return tiles[idx];
}

u8 NGTerrainTestAABB(NGTerrainHandle handle, fixed x, fixed y, fixed half_w, fixed half_h,
                     u8 *flags_out) {
    Terrain *tm = resolve_terrain(handle);
    if (!tm || !tm->asset) {
        if (flags_out)
            *flags_out = 0;
        return 0;
    }
    const u8 *coll_data = terrain_collision(tm);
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

u8 NGTerrainResolveAABB(NGTerrainHandle handle, fixed *x, fixed *y, fixed half_w, fixed half_h,
                        fixed *vel_x, fixed *vel_y) {
    Terrain *tm = resolve_terrain(handle);
    if (!tm || !tm->asset)
        return NG_COLL_NONE;
    const u8 *coll_data = terrain_collision(tm);
    if (!coll_data)
        return NG_COLL_NONE;

    u16 map_w = tm->asset->width_tiles;
    u16 map_h = tm->asset->height_tiles;
    s16 world_x_px = FIX_INT(tm->world_x);
    s16 world_y_px = FIX_INT(tm->world_y);

    u8 result = NG_COLL_NONE;
    fixed new_x = *x;
    fixed new_y = *y + *vel_y;

    /* Vertical resolution first: directional sweep snaps to the exact hit tile
     * (prevents fast-falling entities from tunneling through thin platforms). */
    if (*vel_y != 0) {
        s16 left_tile = px_to_tile(FIX_INT(*x - half_w) - world_x_px);
        s16 right_tile = px_to_tile(FIX_INT(*x + half_w) - world_x_px);
        /* Sweep full vertical travel range [*y, new_y] to prevent tunneling at high speed */
        s16 top_tile = px_to_tile(FIX_INT(((*vel_y > 0) ? *y : new_y) - half_h) - world_y_px);
        s16 bottom_tile = px_to_tile(FIX_INT(((*vel_y > 0) ? new_y : *y) + half_h) - world_y_px);
        clamp_tile_bounds(tm->asset, &left_tile, &right_tile, &top_tile, &bottom_tile);

        u8 hit = 0;
        s16 hit_ty = 0;

        if (*vel_y > 0) {
            /* Falling: sweep top-to-bottom to stop at the highest obstructing tile */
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
            /* Rising: sweep bottom-to-top to stop at the lowest ceiling tile */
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

    /* Horizontal resolution uses resolved Y position */
    if (*vel_x != 0) {
        new_x = *x + *vel_x;

        /* Sweep full horizontal travel range [*x, new_x] with 2px vertical skin */
        s16 left_tile = px_to_tile(FIX_INT(((*vel_x > 0) ? *x : new_x) - half_w) - world_x_px);
        s16 right_tile = px_to_tile(FIX_INT(((*vel_x > 0) ? new_x : *x) + half_w) - world_x_px);
        s16 top_tile = px_to_tile(FIX_INT(new_y - half_h + FIX(2)) - world_y_px);
        s16 bottom_tile = px_to_tile(FIX_INT(new_y + half_h - FIX(2)) - world_y_px);
        clamp_tile_bounds(tm->asset, &left_tile, &right_tile, &top_tile, &bottom_tile);

        u8 hit = 0;
        s16 hit_tx = 0;

        if (*vel_x > 0) {
            /* Moving right: sweep left-to-right to stop at the leftmost wall */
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
            /* Moving left: sweep right-to-left to stop at the rightmost wall */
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

    /* 45-degree slope resolution (NG_TILE_SLOPE_L: '/' rising left->right,
     * NG_TILE_SLOPE_R: '\' rising right->left). Sampled at bottom-center foot. */
    if (*vel_y >= 0) {
        s16 foot_x = (s16)(FIX_INT(new_x) - world_x_px);
        s16 foot_y = (s16)(FIX_INT(new_y + half_h) - world_y_px);
        s16 tx = px_to_tile(foot_x);
        s16 ty = px_to_tile(foot_y);

        if (tx >= 0 && tx < (s16)map_w) {
            /* Check current foot tile, and the tile directly above if climbing a slope */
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

                /* Snap if foot is at or below the slope line (and not way below it) */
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

u8 NGTerrainEnableMutable(NGTerrainHandle handle, NGArena *arena) {
    Terrain *tm = resolve_terrain(handle);
    if (!tm || !tm->asset || !arena)
        return 0;

    if (tm->ram_tiles && tm->ram_collision)
        return 1; /* Already mutable */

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

void NGTerrainSetTile(NGTerrainHandle handle, u16 tile_x, u16 tile_y, u16 tile_entry) {
    Terrain *tm = resolve_terrain(handle);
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

void NGTerrainSetCollision(NGTerrainHandle handle, u16 tile_x, u16 tile_y, u8 collision) {
    Terrain *tm = resolve_terrain(handle);
    if (!tm || !tm->asset || !tm->ram_collision)
        return;

    if (tile_x >= tm->asset->width_tiles || tile_y >= tm->asset->height_tiles)
        return;

    u32 idx = (u32)tile_y * tm->asset->width_tiles + tile_x;
    tm->ram_collision[idx] = collision;
}

/**
 * Sync all in-scene terrains to their graphics.
 * Called by scene before graphic system draw.
 */
void _NGTerrainSyncGraphics(void) {
    for (u8 i = 0; i < NG_TERRAIN_MAX; i++) {
        Terrain *tm = &terrains[i];
        if (tm->active && tm->in_scene) {
            sync_terrain_graphic(tm);
        }
    }
}

/* Internal: collect palettes from all terrains in scene into bitmask */
void _NGTerrainCollectPalettes(u8 *palette_mask) {
    for (u8 i = 0; i < NG_TERRAIN_MAX; i++) {
        Terrain *tm = &terrains[i];
        if (!tm->active || !tm->in_scene || !tm->asset)
            continue;

        /* Add default palette */
        _NGPaletteMaskSet(palette_mask, tm->asset->default_palette);

        /* Add all palettes from tile_to_palette lookup */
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
