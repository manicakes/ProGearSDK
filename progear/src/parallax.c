/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#include <parallax.h>
#include <camera.h>
#include <engine.h>
#include <graphic.h>

#include "graphic_internal.h"
#include "sdk_internal.h"

typedef struct {
    const NGVisualAsset *asset;
    u16 width, height;
    fixed parallax_x;
    fixed parallax_y;
    fixed shake_scale;
    fixed zoom_scale;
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
    u8 moved; /* Has to be placed again even if the camera stands still */

    /* What layer_scale() makes of the camera's scale, now and later */
    u16 camera_scale, camera_plan; /* 0 = has to be computed */
    u16 scale, plan_scale;

    /* Cameras seldom move up and down: where they were, and the distance that it makes */
    fixed camera_y;
    s16 camera_shake_y;
    s16 off_y;
    s16 off_x; /* Pixel of the picture at the left edge of the screen */

    NGGraphic *graphic;
} Parallax;

static Parallax parallax_layers[NG_PARALLAX_MAX];
static u8 parallax_high_water = 0;

static inline fixed fast_scale_fix(fixed v, fixed factor) {
    if (v == 0 || factor == 0)
        return 0;
    if (factor == FIX_ONE)
        return v;
    if ((u32)factor < (u32)FIX_ONE) { /* as for most backgrounds, with half of the work */
        u16 part = (u16)factor;
        u32 product = NGMulu16((u16)(v >> 16), part) + (NGMulu16((u16)v, part) >> 16);
        if (v < 0)
            product -= (u32)part << 16;
        return (fixed)product;
    }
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

/* Scale of a layer that follows the camera's zoom by a factor */
static u16 layer_scale(const Parallax *p, u16 cam_scale) {
    if (cam_scale == NG_GRAPHIC_SCALE_ONE || p->zoom_scale == FIX_ONE)
        return cam_scale;
    return (u16)(NG_GRAPHIC_SCALE_ONE -
                 FIX_INT(FIX_MUL(FIX(NG_GRAPHIC_SCALE_ONE - cam_scale), p->zoom_scale)));
}

/* Where the layer is relative to the screen, in its own pixels */
static s16 layer_distance(fixed camera, fixed factor, fixed scroll, s16 shake, fixed shake_scale) {
    fixed distance = fast_scale_fix(camera, factor) + scroll;
    if (shake)
        distance += FIX_MUL(FIX(shake), shake_scale);
    return FIX_INT(distance);
}

static void sync_parallax_graphic(Parallax *p, const NGCameraView *view, fixed cam_x, fixed cam_y) {
    if (!p->graphic || !p->asset || !p->visible)
        return;
    if (p->moved || p->camera_y != cam_y || p->camera_shake_y != view->shake_y) {
        p->camera_y = cam_y;
        p->camera_shake_y = view->shake_y;
        p->off_y =
            (s16)(layer_distance(cam_y, p->parallax_y, p->scroll_y, view->shake_y, p->shake_scale) -
                  p->offset_y);
    }
    p->moved = 0;

    s16 off_x =
        (s16)(layer_distance(cam_x, p->parallax_x, p->scroll_x, view->shake_x, p->shake_scale) -
              p->offset_x);
    p->off_x = off_x;

    if (p->camera_scale != view->scale || p->camera_plan != view->plan_scale) {
        p->camera_scale = view->scale;
        p->camera_plan = view->plan_scale;
        p->scale = layer_scale(p, view->scale);
        p->plan_scale = layer_scale(p, view->plan_scale);
        NGGraphicSetScale(p->graphic, p->scale);
        _NGGraphicPlanScale(p->graphic, p->plan_scale);
    }
    u16 scale = p->scale;
    s16 screen_x = 0;
    if (p->width == NG_PARALLAX_WIDTH_INFINITE)
        NGGraphicSetSourceOffset(p->graphic, off_x, 0);
    else
        screen_x = _NGScalePixels((s16)-off_x, scale);

    graphic_move(p->graphic, screen_x, _NGScalePixels((s16)-p->off_y, scale));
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
    if (slot >= NG_PARALLAX_MAX) {
        NG_LOG("no parallax layer: all %d are in use", NG_PARALLAX_MAX);
        return NG_PARALLAX_INVALID;
    }

    Parallax *p = &parallax_layers[slot];

    u8 infinite_width = (width == NG_PARALLAX_WIDTH_INFINITE);
    u16 disp_w = (infinite_width || width == 0) ? asset->width_pixels : width;
    u16 disp_h = height ? height : asset->height_pixels;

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
    p->height = disp_h;
    p->parallax_x = parallax_x;
    p->parallax_y = parallax_y;
    p->shake_scale = parallax_x;
    p->zoom_scale = FIX_ONE;
    p->camera_scale = 0;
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
    p->moved = 1;

    if (p->graphic) {
        NGGraphicSetLayer(p->graphic, (p->plane == NG_PARALLAX_LAYER_FG)
                                          ? NG_GRAPHIC_LAYER_FOREGROUND
                                          : NG_GRAPHIC_LAYER_BACKGROUND);
        NGGraphicSetZOrder(p->graphic, z);
        NGGraphicSetVisible(p->graphic, p->visible);
        NGCameraView view;
        _NGCameraGetView(&view);
        sync_parallax_graphic(p, &view, NGCameraGetX(), NGCameraGetY());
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
    p->moved = 1;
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
    p->moved = 1;
}

void NGParallaxSetZoomScale(NGParallaxHandle handle, fixed zoom_scale) {
    Parallax *p = resolve_parallax(handle);
    if (!p)
        return;
    p->zoom_scale = zoom_scale;
    p->camera_scale = 0;
    p->moved = 1;
}

void NGParallaxSetVisible(NGParallaxHandle handle, u8 visible) {
    Parallax *p = resolve_parallax(handle);
    if (!p)
        return;
    p->visible = visible ? 1 : 0;
    p->moved = 1;

    if (p->in_scene && p->graphic) {
        NGGraphicSetVisible(p->graphic, p->visible);
    }
}

void NGParallaxSetHeight(NGParallaxHandle handle, u16 height) {
    Parallax *p = resolve_parallax(handle);
    if (!p || p->height == height)
        return;
    p->height = height;
    NGGraphicSetSize(p->graphic, p->graphic->display_width, height);
}

void NGParallaxSetWindow(NGParallaxHandle handle, s16 left, s16 right) {
    Parallax *p = resolve_parallax(handle);
    if (p)
        _NGGraphicSetWindow(p->graphic, left, right);
}

void NGParallaxSetPalette(NGParallaxHandle handle, u8 palette) {
    Parallax *p = resolve_parallax(handle);
    if (!p)
        return;
    if (p->palette != palette) {
        p->palette = palette;
        NGGraphicSetPalette(p->graphic, palette);
    }
}

struct NGGraphic *NGParallaxGetGraphic(NGParallaxHandle handle) {
    Parallax *p = resolve_parallax(handle);
    return p ? p->graphic : NULL;
}

/* The picture repeats, so the way it went does too. Returns whether it moved by a pixel */
static inline u8 drift_by(fixed *scroll, fixed velocity, u16 size) {
    fixed period = (fixed)((u32)size << 16);
    fixed now = *scroll + velocity;
    if (now >= period)
        now -= period;
    else if (now <= -period)
        now += period;
    u8 moved = FIX_INT(now) != FIX_INT(*scroll);
    *scroll = now;
    return moved;
}

void _NGParallaxSyncGraphics(void) {
    if (parallax_high_water == 0)
        return;

    static fixed last_x, last_y;
    static NGCameraView last_view;
    fixed cam_x = NGCameraGetX();
    fixed cam_y = NGCameraGetY();
    NGCameraView view;
    _NGCameraGetView(&view);
    u8 camera_moved = cam_x != last_x || cam_y != last_y || !_NGCameraViewEqual(&view, &last_view);
    last_x = cam_x;
    last_y = cam_y;
    last_view = view;

    u8 drift = !NGEngineIsPaused();

    Parallax *p = parallax_layers;
    for (u8 i = parallax_high_water; i > 0; i--, p++) {
        if (!p->in_scene)
            continue;
        if (drift) {
            if (p->scroll_vel_x && drift_by(&p->scroll_x, p->scroll_vel_x, p->asset->width_pixels))
                p->moved = 1;
            if (p->scroll_vel_y && drift_by(&p->scroll_y, p->scroll_vel_y, p->asset->height_pixels))
                p->moved = 1;
        }
        if (p->visible && (camera_moved || p->moved))
            sync_parallax_graphic(p, &view, cam_x, cam_y);
    }
}

u8 _NGParallaxGetView(NGParallaxHandle handle, NGLayerView *out) {
    const Parallax *p = resolve_parallax(handle);
    if (!p || !p->in_scene || !p->visible || p->graphic->window_left >= p->graphic->window_right)
        return 0;
    u16 width = SCREEN_WIDTH;
    if (p->scale != NG_GRAPHIC_SCALE_ONE) {
        u16 rest;
        NG_DIVU16((u32)SCREEN_WIDTH << 8, p->scale, width, rest);
        (void)rest;
        width++;
    }
    out->asset = p->asset;
    out->world_x = p->offset_x;
    out->world_y = p->offset_y;
    out->left = p->off_x;
    out->right = (s16)(p->off_x + (s16)width - 1);
    out->endless = p->width == NG_PARALLAX_WIDTH_INFINITE;
    return 1;
}
