/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#include <actor.h>
#include <camera.h>
#include <engine.h>
#include <graphic.h>
#include <ng_audio.h>
#include <ng_string.h>

#include "graphic_internal.h"
#include "sdk_internal.h"

/*
 * Depth-from-Y quantisation, in screen pixels. Actors whose anchor screen Y
 * falls in the same band share a z-order and keep a stable relative draw order,
 * avoiding single-pixel z-fighting jitter when standing shoulder to shoulder.
 */
#define NG_ACTOR_DEPTH_BAND 8

typedef struct {
    const NGVisualAsset *asset;
    fixed x, y;        /* Scene position */
    u8 z;              /* Z-index (render order) */
    u16 width, height; /* Display dimensions (0 = asset size) */
    u16 scale_x;       /* Per-actor horizontal scale (256 = 1.0x) */
    u16 scale_y;       /* Per-actor vertical scale (256 = 1.0x) */
    NGGraphicLayer layer;
    u8 palette;
    u8 visible;
    u8 h_flip, v_flip;
    u8 moved; /* Has to be placed again even if the camera stands still */
    u8 shown; /* In the scene and visible */
    u8 plain; /* At full scale, and its depth does not follow Y */
    u8 in_scene;
    u8 active;
    u8 gen;          /* Non-zero generational counter */
    u8 screen_space; /* If set, ignore camera (UI elements) */

    s16 anchor_x, anchor_y; /* Anchor offset from the frame's top-left, in pixels */
    u8 depth_from_y;        /* Derive z from anchor screen Y each frame */

    u8 anim_index;
    u8 anim_playing; /* 1 while automatic playback runs, 0 when paused/manual frame */
    u16 anim_frame;  /* Current step within anim (or absolute frame when manual) */
    u16 anim_accum;  /* 8.8 fixed-point frame accumulator */
    u16 anim_speed;  /* 8.8 speed multiplier (256 = 1.0x) */
    u16 anim_length; /* 8.8 duration of the current step */
    u8 animating;    /* The next step has to be waited for */
    u8 anim_done;    /* 1 once the last frame of a one-shot animation has been shown */
    u8 manual_frame; /* 1 if NGActorSetFrame set an absolute frame directly */
    NGActorFrameCallback frame_cb;
    void *frame_cb_data;

    NGGraphic *graphic;
} Actor;

static Actor actors[NG_ACTOR_MAX];
static u8 actor_high_water = 0;

static Actor *resolve_actor(NGActorHandle handle) {
    if (handle == NG_ACTOR_INVALID)
        return NULL;
    u8 idx = NGHandleIndex(handle);
    if (idx >= NG_ACTOR_MAX)
        return NULL;
    Actor *actor = &actors[idx];
    if (!actor->active || actor->gen != NGHandleGen(handle))
        return NULL;
    return actor;
}

void _NGActorSystemInit(void) {
    for (u8 i = 0; i < NG_ACTOR_MAX; i++) {
        actors[i].active = 0;
        actors[i].in_scene = 0;
        actors[i].graphic = NULL;
        if (actors[i].gen == 0) {
            actors[i].gen = 1;
        }
    }
    actor_high_water = 0;
}

void _NGActorDestroyAll(void) {
    for (u8 i = 0; i < actor_high_water; i++) {
        if (actors[i].active) {
            NGActorDestroy(NGHandleMake(i, actors[i].gen));
        }
    }
    actor_high_water = 0;
}

static inline u16 anim_frame_at(const NGAnimDef *anim, u16 step) {
    if (anim->frames) {
        return anim->frames[step];
    }
    return (u16)(anim->first_frame + step);
}

static inline u8 anim_duration_at(const NGAnimDef *anim, u16 step) {
    if (anim->durations) {
        u8 d = anim->durations[step];
        return d ? d : 1;
    }
    return anim->speed ? anim->speed : 1;
}

static inline u16 step_length(const NGAnimDef *anim, u16 step) {
    return (u16)((u16)anim_duration_at(anim, step) << 8);
}

/* Call when anything that decides whether the actor is animated has changed */
static void update_animating(Actor *actor) {
    const NGVisualAsset *asset = actor->asset;
    actor->animating = 0;
    if (!actor->in_scene || !actor->anim_playing || actor->anim_speed == 0 || actor->anim_done ||
        !asset->anims || actor->anim_index >= asset->anim_count)
        return;
    const NGAnimDef *anim = &asset->anims[actor->anim_index];
    if (anim->frame_count == 0 || (anim->frame_count == 1 && anim->loop))
        return;
    actor->anim_length = step_length(anim, actor->anim_frame);
    actor->animating = 1;
}

/* Go on to the next step, or several at high speed. Each step is reported, so
 * that a hit frame is never skipped. */
static void advance_animation(Actor *actor, u8 index, u32 accum) {
    const NGAnimDef *anim = &actor->asset->anims[actor->anim_index];
    u8 gen = actor->gen;
    u8 anim_index = actor->anim_index;

    while (accum >= actor->anim_length) {
        if (actor->anim_frame + 1 < anim->frame_count) {
            actor->anim_frame++;
        } else if (anim->loop) {
            actor->anim_frame = 0;
        } else {
            actor->anim_done = 1;
            actor->anim_accum = 0;
            actor->animating = 0;
            return;
        }
        accum -= actor->anim_length;
        actor->anim_accum = (u16)accum;

        u16 step = actor->anim_frame;
        u16 abs_frame = anim_frame_at(anim, step);
        actor->anim_length = step_length(anim, step);
        NGGraphicSetFrame(actor->graphic, abs_frame);
        if (actor->frame_cb) {
            actor->frame_cb(NGHandleMake(index, gen), anim_index, step, abs_frame,
                            actor->frame_cb_data);
            /* The callback may have started another animation */
            if (actor->gen != gen || !actor->animating || actor->anim_index != anim_index ||
                actor->anim_frame != step)
                return;
        }
    }
    actor->anim_accum = (u16)accum;
}

void _NGActorSystemUpdate(void) {
    u8 paused = NGEngineIsPaused();

    Actor *actor = actors;
    u8 count = actor_high_water;
    for (u8 i = 0; i < count; i++, actor++) {
        if (!actor->animating || (paused && !actor->screen_space))
            continue;
        u32 accum = (u32)actor->anim_accum + actor->anim_speed;
        if (accum < actor->anim_length)
            actor->anim_accum = (u16)accum;
        else
            advance_animation(actor, i, accum);
    }
}

/* Call when what they depend on has changed */
static void update_state(Actor *actor) {
    actor->shown = (actor->in_scene && actor->visible) ? 1 : 0;
    actor->plain = (actor->scale_x == NG_GRAPHIC_SCALE_ONE &&
                    actor->scale_y == NG_GRAPHIC_SCALE_ONE && !actor->depth_from_y)
                       ? 1
                       : 0;
    actor->moved = 1;
}

static u16 combine_scale(u16 camera, u16 actor) {
    if (actor == NG_GRAPHIC_SCALE_ONE)
        return camera;
    if (camera == NG_GRAPHIC_SCALE_ONE)
        return actor;
    u16 scale = (u16)(NGMulu16(camera, actor) >> 8);
    return scale ? scale : 1;
}

static void sync_actor_graphic(Actor *actor, const NGCameraView *view) {
    actor->moved = 0;

    s16 screen_x = FIX_INT(actor->x);
    s16 screen_y = FIX_INT(actor->y);
    u16 scale_x = actor->scale_x;
    u16 scale_y = actor->scale_y;
    if (!actor->screen_space) {
        screen_x = (s16)(screen_x - view->x);
        screen_y = (s16)(screen_y - view->y);
        if (view->scale != NG_GRAPHIC_SCALE_ONE) {
            screen_x = _NGScalePixels(screen_x, view->scale);
            screen_y = _NGScalePixels(screen_y, view->scale);
            scale_x = combine_scale(view->scale, scale_x);
            scale_y = combine_scale(view->scale, scale_y);
        }
    }

    /* Depth goes by the anchor, so that tall and short actors that stand on the
     * same line sort as equals */
    if (actor->depth_from_y) {
        s16 depth = screen_y;
        if (depth < 0)
            depth = 0;
        else if (depth > 255)
            depth = 255;
        NGGraphicSetZOrder(actor->graphic, (u8)(depth & (u8) ~(NG_ACTOR_DEPTH_BAND - 1)));
    }

    screen_x = (s16)(screen_x - _NGScalePixels(actor->anchor_x, scale_x));
    screen_y = (s16)(screen_y - _NGScalePixels(actor->anchor_y, scale_y));
    _NGGraphicPlace(actor->graphic, screen_x, screen_y, scale_x, scale_y);
}

NGActorHandle NGActorCreateSized(const NGVisualAsset *asset, u16 width, u16 height) {
    if (!asset)
        return NG_ACTOR_INVALID;

    u8 slot = NG_ACTOR_MAX;
    for (u8 i = 0; i < NG_ACTOR_MAX; i++) {
        if (!actors[i].active) {
            slot = i;
            break;
        }
    }
    if (slot >= NG_ACTOR_MAX)
        return NG_ACTOR_INVALID;

    Actor *actor = &actors[slot];

    u16 disp_w = width ? width : asset->width_pixels;
    u16 disp_h = height ? height : asset->height_pixels;

    NGGraphicConfig cfg = {.width = disp_w,
                           .height = disp_h,
                           .tile_mode = NG_GRAPHIC_TILE_REPEAT,
                           .layer = NG_GRAPHIC_LAYER_ENTITY,
                           .z_order = 0};
    actor->graphic = NGGraphicCreate(&cfg);
    if (!actor->graphic) {
        return NG_ACTOR_INVALID;
    }

    NGGraphicSetSource(actor->graphic, asset, asset->palette);
    NGGraphicSetVisible(actor->graphic, 0);

    actor->asset = asset;
    actor->x = 0;
    actor->y = 0;
    actor->z = 0;
    actor->width = width;
    actor->height = height;
    actor->scale_x = NG_GRAPHIC_SCALE_ONE;
    actor->scale_y = NG_GRAPHIC_SCALE_ONE;
    actor->layer = NG_GRAPHIC_LAYER_ENTITY;
    actor->palette = asset->palette;
    actor->visible = 1;
    actor->h_flip = 0;
    actor->v_flip = 0;
    actor->anchor_x = 0;
    actor->anchor_y = 0;
    actor->depth_from_y = 0;
    actor->in_scene = 0;
    actor->active = 1;
    if (actor->gen == 0) {
        actor->gen = 1;
    }
    actor->screen_space = 0;
    actor->anim_index = 0;
    actor->anim_playing = 1;
    actor->anim_frame = 0;
    actor->anim_accum = 0;
    actor->anim_speed = 256;
    actor->anim_done = 0;
    actor->animating = 0;
    actor->manual_frame = 0;
    if (asset->anims && asset->anim_count && asset->anims[0].frame_count)
        NGGraphicSetFrame(actor->graphic, anim_frame_at(&asset->anims[0], 0));
    actor->frame_cb = NULL;
    actor->frame_cb_data = NULL;

    if (slot + 1 > actor_high_water) {
        actor_high_water = (u8)(slot + 1);
    }

    return NGHandleMake(slot, actor->gen);
}

NGActorHandle NGActorCreate(const NGVisualAsset *asset) {
    return NGActorCreateSized(asset, 0, 0);
}

u8 NGActorIsValid(NGActorHandle handle) {
    return resolve_actor(handle) ? 1 : 0;
}

void NGActorAddToScene(NGActorHandle handle, fixed x, fixed y, u8 z) {
    Actor *actor = resolve_actor(handle);
    if (!actor)
        return;

    actor->x = x;
    actor->y = y;
    actor->z = z;
    actor->in_scene = 1;
    update_animating(actor);
    update_state(actor);

    if (actor->graphic) {
        NGGraphicSetZOrder(actor->graphic, z);
        NGGraphicSetLayer(actor->graphic, actor->screen_space ? NG_GRAPHIC_LAYER_UI : actor->layer);
        NGGraphicSetVisible(actor->graphic, actor->visible);
        NGCameraView view;
        _NGCameraGetView(&view);
        sync_actor_graphic(actor, &view);
    }
}

void NGActorRemoveFromScene(NGActorHandle handle) {
    Actor *actor = resolve_actor(handle);
    if (!actor)
        return;

    actor->in_scene = 0;
    actor->shown = 0;
    actor->animating = 0;

    if (actor->graphic) {
        NGGraphicSetVisible(actor->graphic, 0);
    }
}

void NGActorDestroy(NGActorHandle handle) {
    Actor *actor = resolve_actor(handle);
    if (!actor)
        return;

    if (actor->graphic) {
        NGGraphicDestroy(actor->graphic);
        actor->graphic = NULL;
    }

    actor->in_scene = 0;
    actor->shown = 0;
    actor->animating = 0;
    actor->active = 0;
    actor->gen = NGHandleNextGen(actor->gen);

    while (actor_high_water > 0 && !actors[actor_high_water - 1].active) {
        actor_high_water--;
    }
}

static u16 actor_display_w(const Actor *actor) {
    return actor->width ? actor->width : actor->asset->width_pixels;
}

static u16 actor_display_h(const Actor *actor) {
    return actor->height ? actor->height : actor->asset->height_pixels;
}

static s16 anchor_axis(u16 size, u8 cell) {
    if (cell == 0)
        return 0;
    if (cell == 1)
        return (s16)(size >> 1);
    return (s16)size;
}

static void resolve_anchor(const Actor *actor, NGAnchor anchor, s16 *out_x, s16 *out_y) {
    static const u8 col[9] = {0, 1, 2, 0, 1, 2, 0, 1, 2};
    static const u8 row[9] = {0, 0, 0, 1, 1, 1, 2, 2, 2};

    u8 i = (u8)anchor;
    if (i > NG_ANCHOR_BOTTOM_RIGHT)
        i = NG_ANCHOR_TOP_LEFT;

    *out_x = anchor_axis(actor_display_w(actor), col[i]);
    *out_y = anchor_axis(actor_display_h(actor), row[i]);
}

void NGActorSetDepthFromY(NGActorHandle handle, u8 enabled) {
    Actor *actor = resolve_actor(handle);
    if (!actor)
        return;
    actor->depth_from_y = enabled ? 1 : 0;
    update_state(actor);
}

void NGActorSetAnchor(NGActorHandle handle, NGAnchor anchor) {
    Actor *actor = resolve_actor(handle);
    if (!actor || !actor->asset)
        return;
    resolve_anchor(actor, anchor, &actor->anchor_x, &actor->anchor_y);
    actor->moved = 1;
}

void NGActorSetAnchorPixels(NGActorHandle handle, s16 x, s16 y) {
    Actor *actor = resolve_actor(handle);
    if (!actor)
        return;
    actor->anchor_x = x;
    actor->anchor_y = y;
    actor->moved = 1;
}

NGPoint NGActorGetAnchorPixels(NGActorHandle handle) {
    NGPoint pt = {0, 0};
    Actor *actor = resolve_actor(handle);
    if (actor) {
        pt.x = actor->anchor_x;
        pt.y = actor->anchor_y;
    }
    return pt;
}

const NGVisualAsset *_NGActorGetAsset(NGActorHandle handle) {
    Actor *actor = resolve_actor(handle);
    return actor ? actor->asset : 0;
}

u16 _NGActorGetAnimFrame(NGActorHandle handle) {
    Actor *actor = resolve_actor(handle);
    return actor ? actor->anim_frame : 0;
}

u16 _NGActorGetAbsoluteFrame(NGActorHandle handle) {
    Actor *actor = resolve_actor(handle);
    if (!actor || !actor->asset)
        return 0;
    if (actor->manual_frame || !actor->asset->anims ||
        actor->anim_index >= actor->asset->anim_count)
        return actor->anim_frame;
    return anim_frame_at(&actor->asset->anims[actor->anim_index], actor->anim_frame);
}

u8 _NGActorGetHFlip(NGActorHandle handle) {
    Actor *actor = resolve_actor(handle);
    return actor ? actor->h_flip : 0;
}

u8 _NGActorGetVFlip(NGActorHandle handle) {
    Actor *actor = resolve_actor(handle);
    return actor ? actor->v_flip : 0;
}

u8 _NGActorGetBoxSnap(NGActorHandle handle, u8 kinds, NGActorBoxSnap *out) {
    Actor *actor = resolve_actor(handle);
    if (!actor || !actor->asset)
        return 0;

    const NGVisualAsset *asset = actor->asset;
    if (!asset->boxes || !asset->frame_boxes)
        return 0;

    u16 frame;
    if (actor->manual_frame || !asset->anims || actor->anim_index >= asset->anim_count) {
        frame = actor->anim_frame;
    } else {
        frame = anim_frame_at(&asset->anims[actor->anim_index], actor->anim_frame);
    }
    if (frame >= asset->frame_count)
        return 0;

    const NGFrameBoxes *fb = &asset->frame_boxes[frame];
    if (!(fb->kinds & kinds))
        return 0;

    out->asset = asset;
    out->fb = fb;
    out->origin_x = (s16)(FIX_INT(actor->x) - actor->anchor_x);
    out->origin_y = (s16)(FIX_INT(actor->y) - actor->anchor_y);
    out->width_px = (s16)asset->width_pixels;
    out->height_px = (s16)asset->height_pixels;
    out->h_flip = actor->h_flip;
    out->v_flip = actor->v_flip;
    return 1;
}

void NGActorSetPos(NGActorHandle handle, fixed x, fixed y) {
    Actor *actor = resolve_actor(handle);
    if (!actor)
        return;
    if (actor->x != x || actor->y != y) {
        actor->x = x;
        actor->y = y;
        actor->moved = 1;
    }
}

void NGActorSetPosAnchored(NGActorHandle handle, fixed x, fixed y, NGAnchor anchor) {
    Actor *actor = resolve_actor(handle);
    if (!actor || !actor->asset)
        return;

    s16 ax, ay;
    resolve_anchor(actor, anchor, &ax, &ay);
    actor->x = x + FIX(actor->anchor_x - ax);
    actor->y = y + FIX(actor->anchor_y - ay);
    actor->moved = 1;
}

void NGActorMove(NGActorHandle handle, fixed dx, fixed dy) {
    Actor *actor = resolve_actor(handle);
    if (!actor)
        return;
    actor->x += dx;
    actor->y += dy;
    actor->moved = 1;
}

void NGActorSetZ(NGActorHandle handle, u8 z) {
    Actor *actor = resolve_actor(handle);
    if (!actor)
        return;
    if (actor->z != z) {
        actor->z = z;
        if (actor->graphic) {
            NGGraphicSetZOrder(actor->graphic, z);
        }
    }
}

void NGActorSetScale(NGActorHandle handle, u16 scale_x, u16 scale_y) {
    Actor *actor = resolve_actor(handle);
    if (!actor)
        return;
    if (scale_x > NG_GRAPHIC_SCALE_ONE)
        scale_x = NG_GRAPHIC_SCALE_ONE;
    if (scale_y > NG_GRAPHIC_SCALE_ONE)
        scale_y = NG_GRAPHIC_SCALE_ONE;
    actor->scale_x = scale_x ? scale_x : 1;
    actor->scale_y = scale_y ? scale_y : 1;
    update_state(actor);
}

void NGActorSetLayer(NGActorHandle handle, NGGraphicLayer layer) {
    Actor *actor = resolve_actor(handle);
    if (!actor)
        return;
    if (actor->layer != layer) {
        actor->layer = layer;
        if (actor->graphic && !actor->screen_space) {
            NGGraphicSetLayer(actor->graphic, layer);
        }
    }
}

NGVec2 NGActorGetPos(NGActorHandle handle) {
    NGVec2 pos = {0, 0};
    Actor *actor = resolve_actor(handle);
    if (actor) {
        pos.x = actor->x;
        pos.y = actor->y;
    }
    return pos;
}

fixed NGActorGetX(NGActorHandle handle) {
    Actor *actor = resolve_actor(handle);
    return actor ? actor->x : 0;
}

fixed NGActorGetY(NGActorHandle handle) {
    Actor *actor = resolve_actor(handle);
    return actor ? actor->y : 0;
}

u8 NGActorGetZ(NGActorHandle handle) {
    Actor *actor = resolve_actor(handle);
    return actor ? actor->z : 0;
}

struct NGGraphic *NGActorGetGraphic(NGActorHandle handle) {
    Actor *actor = resolve_actor(handle);
    return actor ? actor->graphic : NULL;
}

void NGActorSetAnim(NGActorHandle handle, u8 anim_index) {
    Actor *actor = resolve_actor(handle);
    if (!actor || !actor->asset)
        return;
    if (anim_index >= actor->asset->anim_count)
        return;

    if (actor->anim_index != anim_index || actor->manual_frame) {
        actor->anim_index = anim_index;
        actor->anim_frame = 0;
        actor->anim_accum = 0;
        actor->anim_done = 0;
        actor->manual_frame = 0;
        actor->anim_playing = 1;

        if (actor->graphic && actor->asset->anims) {
            const NGAnimDef *anim = &actor->asset->anims[anim_index];
            NGGraphicSetFrame(actor->graphic, anim_frame_at(anim, 0));
        }
    } else {
        actor->anim_playing = 1;
    }
    update_animating(actor);
}

u8 NGActorSetAnimByName(NGActorHandle handle, const char *name) {
    Actor *actor = resolve_actor(handle);
    if (!actor || !actor->asset || !actor->asset->anims)
        return 0;

    for (u8 i = 0; i < actor->asset->anim_count; i++) {
        if (ng_str_equal(actor->asset->anims[i].name, name)) {
            NGActorSetAnim(handle, i);
            return 1;
        }
    }
    return 0;
}

void NGActorAnimRestart(NGActorHandle handle) {
    Actor *actor = resolve_actor(handle);
    if (!actor || !actor->asset || !actor->asset->anims)
        return;
    if (actor->anim_index >= actor->asset->anim_count)
        return;

    actor->anim_frame = 0;
    actor->anim_accum = 0;
    actor->anim_done = 0;
    actor->manual_frame = 0;
    actor->anim_playing = 1;
    update_animating(actor);

    if (actor->graphic) {
        const NGAnimDef *anim = &actor->asset->anims[actor->anim_index];
        NGGraphicSetFrame(actor->graphic, anim_frame_at(anim, 0));
    }
}

void NGActorAnimPlay(NGActorHandle handle) {
    Actor *actor = resolve_actor(handle);
    if (!actor)
        return;
    if (actor->manual_frame) {
        NGActorAnimRestart(handle);
        return;
    }
    actor->anim_playing = 1;
    update_animating(actor);
}

void NGActorAnimPause(NGActorHandle handle) {
    Actor *actor = resolve_actor(handle);
    if (!actor)
        return;
    actor->anim_playing = 0;
    actor->animating = 0;
}

void NGActorSetAnimSpeed(NGActorHandle handle, u16 speed_scale) {
    Actor *actor = resolve_actor(handle);
    if (!actor)
        return;
    actor->anim_speed = speed_scale;
    update_animating(actor);
}

void NGActorSetFrameCallback(NGActorHandle handle, NGActorFrameCallback cb, void *user_data) {
    Actor *actor = resolve_actor(handle);
    if (!actor)
        return;
    actor->frame_cb = cb;
    actor->frame_cb_data = user_data;
}

void NGActorSetFrame(NGActorHandle handle, u16 frame) {
    Actor *actor = resolve_actor(handle);
    if (!actor || !actor->asset)
        return;
    if (frame >= actor->asset->frame_count)
        return;

    actor->anim_playing = 0;
    actor->animating = 0;
    actor->manual_frame = 1;
    actor->anim_accum = 0;
    actor->anim_frame = frame;
    NGGraphicSetFrame(actor->graphic, frame);
}

u8 NGActorAnimDone(NGActorHandle handle) {
    Actor *actor = resolve_actor(handle);
    if (!actor || !actor->asset || !actor->asset->anims)
        return 1;
    if (actor->anim_index >= actor->asset->anim_count)
        return 1;

    const NGAnimDef *anim = &actor->asset->anims[actor->anim_index];
    if (anim->loop)
        return 0;
    return actor->anim_done;
}

void NGActorSetVisible(NGActorHandle handle, u8 visible) {
    Actor *actor = resolve_actor(handle);
    if (!actor)
        return;
    actor->visible = visible ? 1 : 0;
    update_state(actor); /* and place it: that was not kept up to date */

    if (actor->in_scene && actor->graphic) {
        NGGraphicSetVisible(actor->graphic, actor->visible);
    }
}

void NGActorSetPalette(NGActorHandle handle, u8 palette) {
    Actor *actor = resolve_actor(handle);
    if (!actor)
        return;
    if (actor->palette != palette) {
        actor->palette = palette;
        NGGraphicSetPalette(actor->graphic, palette);
    }
}

static void update_flip(const Actor *actor) {
    NGGraphicSetFlip(actor->graphic,
                     (NGGraphicFlip)((actor->h_flip ? NG_GRAPHIC_FLIP_H : NG_GRAPHIC_FLIP_NONE) |
                                     (actor->v_flip ? NG_GRAPHIC_FLIP_V : NG_GRAPHIC_FLIP_NONE)));
}

void NGActorSetHFlip(NGActorHandle handle, u8 flip) {
    Actor *actor = resolve_actor(handle);
    if (!actor)
        return;
    actor->h_flip = flip ? 1 : 0;
    update_flip(actor);
}

void NGActorSetVFlip(NGActorHandle handle, u8 flip) {
    Actor *actor = resolve_actor(handle);
    if (!actor)
        return;
    actor->v_flip = flip ? 1 : 0;
    update_flip(actor);
}

void NGActorSetScreenSpace(NGActorHandle handle, u8 enabled) {
    Actor *actor = resolve_actor(handle);
    if (!actor)
        return;
    u8 new_val = enabled ? 1 : 0;
    if (actor->screen_space != new_val) {
        actor->screen_space = new_val;
        actor->moved = 1;
        if (actor->graphic) {
            NGGraphicSetLayer(actor->graphic, new_val ? NG_GRAPHIC_LAYER_UI : actor->layer);
        }
    }
}

void _NGActorSyncGraphics(void) {
    static NGCameraView last_view;
    NGCameraView view;
    _NGCameraGetView(&view);
    u8 camera_moved = !_NGCameraViewEqual(&view, &last_view);
    last_view = view;

    Actor *actor = actors;
    u8 full_scale = (view.scale == NG_GRAPHIC_SCALE_ONE) ? 1 : 0;
    for (u8 i = actor_high_water; i > 0; i--, actor++) {
        if (!actor->moved && (!camera_moved || actor->screen_space))
            continue;
        if (!actor->shown)
            continue;
        if (!full_scale || !actor->plain) {
            sync_actor_graphic(actor, &view);
            continue;
        }
        /* Most actors in most frames */
        actor->moved = 0;
        s16 x = (s16)(FIX_INT(actor->x) - actor->anchor_x);
        s16 y = (s16)(FIX_INT(actor->y) - actor->anchor_y);
        if (!actor->screen_space) {
            x = (s16)(x - view.x);
            y = (s16)(y - view.y);
        }
        NGGraphic *g = actor->graphic;
        graphic_move(g, x, y);
        if ((g->scale_x & g->scale_y) != NG_GRAPHIC_SCALE_ONE) /* the camera was zoomed */
            NGGraphicSetScale(g, NG_GRAPHIC_SCALE_ONE);
    }
}

void _NGActorCollectPalettes(u8 *palette_mask) {
    for (u8 i = 0; i < actor_high_water; i++) {
        Actor *actor = &actors[i];
        if (actor->active && actor->in_scene && actor->visible) {
            _NGPaletteMaskSet(palette_mask, actor->palette);
        }
    }
}

void NGActorPlaySfx(NGActorHandle handle, u8 sfx_index) {
    Actor *actor = resolve_actor(handle);
    if (!actor)
        return;

    s16 screen_x, screen_y;
    if (actor->screen_space) {
        screen_x = FIX_INT(actor->x);
    } else {
        NGCameraWorldToScreen(actor->x, actor->y, &screen_x, &screen_y);
    }

    NGPan pan;
    if (screen_x < 107) {
        pan = NG_PAN_LEFT;
    } else if (screen_x > 213) {
        pan = NG_PAN_RIGHT;
    } else {
        pan = NG_PAN_CENTER;
    }

    NGSfxPlayPan(sfx_index, pan);
}
