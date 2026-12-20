/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#include <parallax.h>
#include <camera.h>
#include <engine.h>
#include <graphic.h>

#include "sdk_internal.h"

#define TILE_SIZE                16
#define MAX_COLUMNS_PER_PARALLAX 36

typedef struct {
    const NGVisualAsset *asset;
    u16 width, height;
    fixed parallax_x;
    fixed parallax_y;
    fixed shake_scale;
    fixed scroll_vel_x;
    fixed scroll_vel_y;
    fixed scroll_x;
    fixed scroll_y;
    s16 offset_x;
    s16 offset_y;
    NGParallaxLayer plane;
    u8 z;
    u8 palette;
    u8 visible;
    u8 in_scene;
    u8 active;
    u8 gen;

    NGGraphic *graphic;
} Parallax;

static Parallax parallax_layers[NG_PARALLAX_MAX];
static u8 parallax_high_water = 0;

static inline fixed fast_scale_fix(fixed v, fixed factor) {
    if (v == 0 || factor == 0)
        return 0;
    if (factor == FIX_ONE)
        return v;
    return FIX_MUL(v, factor);
}

static Parallax *resolve_parallax(NGParallaxHandle handle) {
    if (handle == NG_PARALLAX_INVALID)
        return NULL;
    u8 idx = NGHandleIndex(handle);
    if (idx >= NG_PARALLAX_MAX)
        return NULL;
    Parallax *p = &parallax_layers[idx];
    if (!p->active || p->gen != NGHandleGen(handle))
        return NULL;
    return p;
}

void _NGParallaxSystemInit(void) {
    for (u8 i = 0; i < NG_PARALLAX_MAX; i++) {
        parallax_layers[i].active = 0;
        parallax_layers[i].in_scene = 0;
        parallax_layers[i].graphic = NULL;
        if (parallax_layers[i].gen == 0) {
            parallax_layers[i].gen = 1;
        }
    }
    parallax_high_water = 0;
}

void _NGParallaxDestroyAll(void) {
    for (u8 i = 0; i < parallax_high_water; i++) {
        if (parallax_layers[i].active) {
            NGParallaxDestroy(NGHandleMake(i, parallax_layers[i].gen));
        }
    }
    parallax_high_water = 0;
}

static void sync_parallax_graphic_ex(Parallax *p, fixed cam_x, fixed cam_y, fixed shake_x,
                                     fixed shake_y, u16 cam_scale) {
    if (!p->graphic || !p->asset || !p->visible)
        return;

    fixed eff_shake_x = fast_scale_fix(shake_x, p->shake_scale);
    fixed eff_shake_y = fast_scale_fix(shake_y, p->shake_scale);

    fixed off_x = fast_scale_fix(cam_x, p->parallax_x) + p->scroll_x + eff_shake_x;
    fixed off_y = fast_scale_fix(cam_y, p->parallax_y) + p->scroll_y + eff_shake_y;

    u8 infinite_width = (p->width == NG_PARALLAX_WIDTH_INFINITE);
    s16 screen_x;
    s16 screen_y = (s16)(p->offset_y - FIX_INT(off_y));

    if (infinite_width) {
        screen_x = 0;
        NGGraphicSetSourceOffset(p->graphic, (s16)(FIX_INT(off_x) - p->offset_x), 0);
    } else {
        screen_x = (s16)(p->offset_x - FIX_INT(off_x));
        NGGraphicSetSourceOffset(p->graphic, 0, 0);
    }

    NGGraphicSetPosition(p->graphic, screen_x, screen_y);
    NGGraphicSetScale(p->graphic, cam_scale);
}

static void sync_parallax_graphic(Parallax *p) {
    fixed cam_x = NGCameraGetX();
    fixed cam_y = NGCameraGetY();
    sync_parallax_graphic_ex(p, cam_x, cam_y, NGCameraGetRenderX() - cam_x,
                             NGCameraGetRenderY() - cam_y, NGCameraGetScale());
}

NGParallaxHandle NGParallaxCreate(const NGVisualAsset *asset, u16 width, u16 height,
                                  fixed parallax_x, fixed parallax_y) {
    if (!asset)
        return NG_PARALLAX_INVALID;

    u8 slot = NG_PARALLAX_MAX;
    for (u8 i = 0; i < NG_PARALLAX_MAX; i++) {
        if (!parallax_layers[i].active) {
            slot = i;
            break;
        }
    }
    if (slot >= NG_PARALLAX_MAX)
        return NG_PARALLAX_INVALID;

    Parallax *p = &parallax_layers[slot];

    u16 disp_w = width;
    u16 disp_h = height;
    u8 infinite_width = (width == NG_PARALLAX_WIDTH_INFINITE);

    if (infinite_width) {
        u16 asset_cols = (u16)((asset->width_pixels + TILE_SIZE - 1) / TILE_SIZE);
        u16 total_cols;
        if (asset_cols >= MAX_COLUMNS_PER_PARALLAX) {
            total_cols = MAX_COLUMNS_PER_PARALLAX;
        } else {
            total_cols = asset_cols;
            while (total_cols + asset_cols <= MAX_COLUMNS_PER_PARALLAX) {
                total_cols = (u16)(total_cols + asset_cols);
            }
        }
        disp_w = (u16)(total_cols * TILE_SIZE);
    } else if (disp_w == 0) {
        disp_w = asset->width_pixels;
    }

    if (disp_h == 0) {
        disp_h = asset->height_pixels;
    }

    NGGraphicTileMode tile_mode =
        infinite_width ? NG_GRAPHIC_TILE_INFINITE : NG_GRAPHIC_TILE_REPEAT;
    NGGraphicConfig cfg = {.width = disp_w,
                           .height = disp_h,
                           .tile_mode = tile_mode,
                           .layer = NG_GRAPHIC_LAYER_BACKGROUND,
                           .z_order = 0};
    p->graphic = NGGraphicCreate(&cfg);
    if (!p->graphic) {
        return NG_PARALLAX_INVALID;
    }

    NGGraphicSetSource(p->graphic, asset, asset->palette);
    NGGraphicSetVisible(p->graphic, 0);

    p->asset = asset;
    p->width = width;
    p->height = height;
    p->parallax_x = parallax_x;
    p->parallax_y = parallax_y;
    p->shake_scale = parallax_x;
    p->scroll_vel_x = 0;
    p->scroll_vel_y = 0;
    p->scroll_x = 0;
    p->scroll_y = 0;
    p->offset_x = 0;
    p->offset_y = 0;
    p->plane = NG_PARALLAX_LAYER_BG;
    p->z = 0;
    p->palette = asset->palette;
    p->visible = 1;
    p->in_scene = 0;
    p->active = 1;
    if (p->gen == 0) {
        p->gen = 1;
    }

    if (slot + 1 > parallax_high_water) {
        parallax_high_water = (u8)(slot + 1);
    }

    return NGHandleMake(slot, p->gen);
}

void NGParallaxAddToScene(NGParallaxHandle handle, s16 offset_x, s16 offset_y, u8 z) {
    Parallax *p = resolve_parallax(handle);
    if (!p)
        return;

    p->offset_x = offset_x;
    p->offset_y = offset_y;
    p->z = z;
    p->in_scene = 1;

    if (p->graphic) {
        NGGraphicSetLayer(p->graphic, (p->plane == NG_PARALLAX_LAYER_FG)
                                          ? NG_GRAPHIC_LAYER_FOREGROUND
                                          : NG_GRAPHIC_LAYER_BACKGROUND);
        NGGraphicSetZOrder(p->graphic, z);
        NGGraphicSetVisible(p->graphic, p->visible);
        sync_parallax_graphic(p);
    }
}

void NGParallaxRemoveFromScene(NGParallaxHandle handle) {
    Parallax *p = resolve_parallax(handle);
    if (!p)
        return;

    p->in_scene = 0;

    if (p->graphic) {
        NGGraphicSetVisible(p->graphic, 0);
    }
}

void NGParallaxDestroy(NGParallaxHandle handle) {
    Parallax *p = resolve_parallax(handle);
    if (!p)
        return;

    if (p->graphic) {
        NGGraphicDestroy(p->graphic);
        p->graphic = NULL;
    }

    p->in_scene = 0;
    p->active = 0;
    p->gen = NGHandleNextGen(p->gen);

    while (parallax_high_water > 0 && !parallax_layers[parallax_high_water - 1].active) {
        parallax_high_water--;
    }
}

void NGParallaxSetOffset(NGParallaxHandle handle, s16 offset_x, s16 offset_y) {
    Parallax *p = resolve_parallax(handle);
    if (!p)
        return;

    p->offset_x = offset_x;
    p->offset_y = offset_y;
}

void NGParallaxSetZ(NGParallaxHandle handle, u8 z) {
    Parallax *p = resolve_parallax(handle);
    if (!p)
        return;
    if (p->z != z) {
        p->z = z;
        if (p->graphic) {
            NGGraphicSetZOrder(p->graphic, z);
        }
    }
}

void NGParallaxSetLayer(NGParallaxHandle handle, NGParallaxLayer layer) {
    Parallax *p = resolve_parallax(handle);
    if (!p)
        return;
    if (p->plane != layer) {
        p->plane = layer;
        if (p->graphic) {
            NGGraphicSetLayer(p->graphic, (layer == NG_PARALLAX_LAYER_FG)
                                              ? NG_GRAPHIC_LAYER_FOREGROUND
                                              : NG_GRAPHIC_LAYER_BACKGROUND);
        }
    }
}

void NGParallaxSetAutoScroll(NGParallaxHandle handle, fixed vel_x, fixed vel_y) {
    Parallax *p = resolve_parallax(handle);
    if (!p)
        return;
    p->scroll_vel_x = vel_x;
    p->scroll_vel_y = vel_y;
}

void NGParallaxSetShakeScale(NGParallaxHandle handle, fixed shake_scale) {
    Parallax *p = resolve_parallax(handle);
    if (!p)
        return;
    p->shake_scale = shake_scale;
}

void NGParallaxSetVisible(NGParallaxHandle handle, u8 visible) {
    Parallax *p = resolve_parallax(handle);
    if (!p)
        return;
    p->visible = visible ? 1 : 0;

    if (p->in_scene && p->graphic) {
        NGGraphicSetVisible(p->graphic, p->visible);
    }
}

void NGParallaxSetPalette(NGParallaxHandle handle, u8 palette) {
    Parallax *p = resolve_parallax(handle);
    if (!p)
        return;
    if (p->palette != palette) {
        p->palette = palette;
        if (p->graphic && p->asset) {
            NGGraphicSetSource(p->graphic, p->asset, palette);
        }
    }
}

struct NGGraphic *NGParallaxGetGraphic(NGParallaxHandle handle) {
    Parallax *p = resolve_parallax(handle);
    return p ? p->graphic : NULL;
}

void _NGParallaxSyncGraphics(void) {
    if (parallax_high_water == 0)
        return;

    u8 drift = !NGEngineIsPaused();
    fixed cam_x = NGCameraGetX();
    fixed cam_y = NGCameraGetY();
    fixed shake_x = NGCameraGetRenderX() - cam_x;
    fixed shake_y = NGCameraGetRenderY() - cam_y;
    u16 cam_scale = NGCameraGetScale();

    for (u8 i = 0; i < parallax_high_water; i++) {
        Parallax *p = &parallax_layers[i];
        if (p->active && p->in_scene) {
            if (drift && (p->scroll_vel_x | p->scroll_vel_y)) {
                p->scroll_x += p->scroll_vel_x;
                p->scroll_y += p->scroll_vel_y;
                if (p->asset) {
                    fixed period_x = FIX(p->asset->width_pixels);
                    if (period_x > 0) {
                        if (p->scroll_x >= period_x)
                            p->scroll_x -= period_x;
                        else if (p->scroll_x <= -period_x)
                            p->scroll_x += period_x;
                    }
                    fixed period_y = FIX(p->asset->height_pixels);
                    if (period_y > 0) {
                        if (p->scroll_y >= period_y)
                            p->scroll_y -= period_y;
                        else if (p->scroll_y <= -period_y)
                            p->scroll_y += period_y;
                    }
                }
            }
            sync_parallax_graphic_ex(p, cam_x, cam_y, shake_x, shake_y, cam_scale);
        }
    }
}

void _NGParallaxCollectPalettes(u8 *palette_mask) {
    for (u8 i = 0; i < parallax_high_water; i++) {
        Parallax *p = &parallax_layers[i];
        if (p->active && p->in_scene && p->visible) {
            _NGPaletteMaskSet(palette_mask, p->palette);
        }
    }
}
