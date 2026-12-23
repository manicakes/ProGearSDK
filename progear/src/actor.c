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
#include <physics.h>

#include "graphic_internal.h"
#include "sdk_internal.h"

/*
 * Depth-from-Y quantisation, in screen pixels. Actors whose anchor screen Y
 * falls in the same band share a z-order and keep a stable relative draw order,
 * avoiding single-pixel z-fighting jitter when standing shoulder to shoulder.
 */
#define NG_ACTOR_DEPTH_BAND 8

/* Pixels between the picture and something that is far from it. Scaling rounds */
#define FAR_MARGIN 8

/* An actor at full scale and on the ground can be placed quickly */
enum { PLAIN_NOT, PLAIN, PLAIN_CHILD, PLAIN_DEPTH };

#define NO_DEPTH (-0x7FFF)

enum { FOLLOWS_NOTHING, FOLLOWS_BODY, FOLLOWS_ACTOR };

/* What an attached actor adds to its parent. The fields with the same names in
 * Actor hold the sum. */
typedef struct {
    u16 scale_x, scale_y;
    s16 anchor_x, anchor_y;
    u8 h_flip, v_flip;
} ActorOwn;

typedef struct {
    const NGVisualAsset *asset;
    fixed x, y;        /* Scene position */
    fixed elevation;   /* The picture is this far above it */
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
    u8 far;   /* Beside the picture, and so was its graphic when it was placed last */
    u8 plain; /* PLAIN_... */
    u8 in_scene;
    u8 active;
    u8 index;        /* In actors[] */
    u8 listed;       /* In busy[] */
    u8 gen;          /* Non-zero generational counter */
    u8 screen_space; /* If set, ignore camera (UI elements) */

    s16 anchor_x, anchor_y; /* Anchor offset from the frame's top-left, in pixels */
    s16 zoomed_x, zoomed_y; /* The same at the camera's scale when it was placed last ... */
    u16 zoomed;             /* ... which was this one, or 0 */
    u8 depth_from_y;        /* Derive z from the Y of the anchor */
    s8 depth_bias;          /* Added to that */
    s16 depth_y;            /* The Y on the ground that z is for, or NO_DEPTH */

    u8 anim_index;
    u8 anim_playing; /* 1 while automatic playback runs, 0 when paused/manual frame */
    u16 anim_frame;  /* Current step within anim (or absolute frame when manual) */
    u16 anim_accum;  /* 8.8 fixed-point frame accumulator */
    u16 anim_speed;  /* 8.8 speed multiplier (256 = 1.0x) */
    u16 anim_length; /* 8.8 duration of the current step */
    u8 animating;    /* The next step has to be waited for */
    u8 anim_done;    /* 1 once the last frame of a one-shot animation has been shown */
    u8 manual_frame; /* 1 if NGActorSetFrame set an absolute frame directly */
    u8 follows;      /* FOLLOWS_... */
    u8 parent;       /* Index of the actor that this one follows */
    u8 is_shadow;    /* Follows on the ground, with a z of its own */
    u8 body_serial;  /* See NGBody */
    s8 link_z;       /* Offsets from what this actor follows */
    s16 link_x, link_y;
    u8 look;            /* Changes with everything that children take over, except place and z */
    u8 parent_look;     /* The parent's for which the following are right */
    fixed off_x, off_y; /* From the parent's position */
    const NGBody *body;
    ActorOwn own;

    NGActorFrameCallback frame_cb;
    void *frame_cb_data;

    NGGraphic *graphic;
} Actor;

static Actor *actors;
static u8 actor_limit;
static u8 actor_high_water = 0;

/* Actors that are shown or animated. The others cost nothing, so a game can have large
 * pools. They leave this list in the next update. */
static Actor **busy;
static u8 busy_count;

static void make_busy(Actor *actor) {
    if (actor->listed)
        return;
    actor->listed = 1;
    busy[busy_count++] = actor;
}

/* Actors that follow others, parents before their children, and actors that
 * follow bodies */
static u8 children[NG_ENGINE_LIMIT];
static u8 child_count = 0;
static u8 on_bodies[NG_ENGINE_LIMIT];
static u8 on_body_count = 0;

static Actor *resolve_actor(NGActorHandle handle) {
    if (handle == NG_ACTOR_INVALID)
        return NULL;
    u8 idx = NGHandleIndex(handle);
    if (idx >= actor_limit)
        return NULL;
    Actor *actor = &actors[idx];
    if (!actor->active || actor->gen != NGHandleGen(handle))
        return NULL;
    return actor;
}

void _NGActorSystemReserve(u8 count) {
    actors = NGArenaSystemReserve(NGMulu16(count, sizeof(Actor)));
    busy = NGArenaSystemReserve((u32)count * sizeof(busy[0]));
    actor_limit = busy ? count : 0;
    _NGHitSystemReserve(actor_limit);
}

void _NGActorSystemInit(void) {
    for (u8 i = 0; i < actor_limit; i++) {
        actors[i].index = i;
        actors[i].listed = 0;
        actors[i].active = 0;
        actors[i].in_scene = 0;
        actors[i].graphic = NULL;
        actors[i].follows = FOLLOWS_NOTHING;
        if (actors[i].gen == 0) {
            actors[i].gen = 1;
        }
    }
    actor_high_water = 0;
    busy_count = 0;
    child_count = 0;
    on_body_count = 0;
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
    /* Nobody sees where a hidden loop is */
    if (anim->frame_count == 0 ||
        (anim->loop && (anim->frame_count == 1 || (!actor->visible && !actor->frame_cb))))
        return;
    actor->anim_length = step_length(anim, actor->anim_frame);
    actor->animating = 1;
    make_busy(actor);
}

/* Go on to the next step, or several at high speed. Each step is reported, so
 * that a hit frame is never skipped. */
static void advance_animation(Actor *actor, u32 accum) {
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
            actor->frame_cb(NGHandleMake(actor->index, gen), anim_index, step, abs_frame,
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

    Actor **kept = busy;
    Actor **end = busy + busy_count;
    for (Actor **next = busy; next != end; next++) {
        Actor *actor = *next;
        if (!actor->animating) {
            if (!actor->shown) {
                actor->listed = 0;
                continue;
            }
        } else if (!paused || actor->screen_space) {
            u32 accum = (u32)actor->anim_accum + actor->anim_speed;
            if (accum < actor->anim_length) {
                actor->anim_accum = (u16)accum;
            } else {
                advance_animation(actor, accum);
                end = busy + busy_count; /* A frame callback may have added some */
            }
        }
        *kept++ = actor;
    }
    busy_count = (u8)(kept - busy);
}

/* Call when the scale, elevation, depth_from_y or follows has changed */
static void update_plain(Actor *actor) {
    actor->plain = PLAIN_NOT;
    if (actor->scale_x == NG_GRAPHIC_SCALE_ONE && actor->scale_y == NG_GRAPHIC_SCALE_ONE &&
        !actor->elevation)
        actor->plain = (actor->follows == FOLLOWS_ACTOR) ? PLAIN_CHILD
                       : actor->depth_from_y             ? PLAIN_DEPTH
                                                         : PLAIN;
    actor->moved = 1;
}

static void set_elevation(Actor *actor, fixed elevation) {
    u8 was_up = actor->elevation != 0;
    actor->elevation = elevation;
    actor->moved = 1;
    if (was_up != (elevation != 0))
        update_plain(actor);
}

/* Call when what they depend on has changed */
static void update_state(Actor *actor) {
    actor->look++;
    actor->shown = (actor->in_scene && actor->visible) ? 1 : 0;
    if (actor->shown)
        make_busy(actor);
    update_plain(actor);
}

/* An actor at full scale, seen by a camera without zoom */
static inline void sync_plain(Actor *actor, const NGCameraView *view) {
    actor->moved = 0;
    s16 x = (s16)(FIX_INT(actor->x) - actor->anchor_x);
    s16 y = (s16)(FIX_INT(actor->y) - actor->anchor_y);
    if (!actor->screen_space) {
        x = (s16)(x - view->x);
        y = (s16)(y - view->y);
    }
    NGGraphic *g = actor->graphic;
    graphic_move(g, x, y);
    if ((g->scale_x & g->scale_y) != NG_GRAPHIC_SCALE_ONE) /* the camera was zoomed */
        NGGraphicSetScale(g, NG_GRAPHIC_SCALE_ONE);
}

/* The same with a camera that is zoomed */
static inline __attribute__((always_inline)) void
sync_plain_zoomed(Actor *actor, const NGCameraView *view, u8 is_75) {
    actor->moved = 0;
    u16 scale = is_75 ? NG_CAM_SCALE_75 : view->scale;
    s16 x = FIX_INT(actor->x);
    s16 y = FIX_INT(actor->y);
    if (actor->screen_space) {
        scale = NG_GRAPHIC_SCALE_ONE;
        x = (s16)(x - actor->anchor_x);
        y = (s16)(y - actor->anchor_y);
    } else if (is_75) {
        x = (s16)(_NGScalePixels75((s16)(x - view->x)) - _NGScalePixels75(actor->anchor_x));
        y = (s16)(_NGScalePixels75((s16)(y - view->y)) - _NGScalePixels75(actor->anchor_y));
    } else {
        if (actor->zoomed != scale) {
            actor->zoomed = scale;
            actor->zoomed_x = _NGScalePixels(actor->anchor_x, scale);
            actor->zoomed_y = _NGScalePixels(actor->anchor_y, scale);
        }
        x = (s16)(_NGScalePixels((s16)(x - view->x), scale) - actor->zoomed_x);
        y = (s16)(_NGScalePixels((s16)(y - view->y), scale) - actor->zoomed_y);
    }
    NGGraphic *g = actor->graphic;
    graphic_move(g, x, y);
    if (g->scale_x != scale || g->scale_y != scale)
        NGGraphicSetScale(g, scale);
}

static u16 combine_scale(u16 camera, u16 actor) {
    if (actor == NG_GRAPHIC_SCALE_ONE)
        return camera;
    if (camera == NG_GRAPHIC_SCALE_ONE)
        return actor;
    u16 scale = (u16)(NGMulu16(camera, actor) >> 8);
    return scale ? scale : 1;
}

static inline s16 to_u8_range(s16 z) {
    return z < 0 ? 0 : z > 255 ? 255 : z;
}

/* Depth goes by the anchor, so that tall and short actors that stand on the same line sort
 * as equals */
static void update_depth(Actor *actor, const NGCameraView *view) {
    s16 y = FIX_INT(actor->y);
    s16 depth;
    if (_ng_ground.per_pixel) {
        /* It does not depend on the camera, and people walk to the side most of the time */
        if (y == actor->depth_y)
            return;
        actor->depth_y = y;
        depth = _NGGroundZ(y);
    } else {
        if (!actor->screen_space)
            y = _NGScalePixels((s16)(y - view->y), view->scale);
        depth = (s16)(to_u8_range(y) & ~(NG_ACTOR_DEPTH_BAND - 1));
    }
    u8 z = (u8)to_u8_range((s16)(depth + actor->depth_bias));
    if (z != actor->z) {
        actor->z = z;
        NGGraphicSetZOrder(actor->graphic, z);
    }
}

static void sync_plain_zoomed_any(Actor *actor, const NGCameraView *view) {
    if (view->scale == NG_CAM_SCALE_75)
        sync_plain_zoomed(actor, view, 1);
    else
        sync_plain_zoomed(actor, view, 0);
}

static void sync_actor_graphic(Actor *actor, const NGCameraView *view) {
    actor->moved = 0;
    if (actor->depth_from_y)
        update_depth(actor, view);

    s16 screen_x = FIX_INT(actor->x);
    s16 screen_y = FIX_INT(actor->y - actor->elevation);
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

    screen_x = (s16)(screen_x - _NGScalePixels(actor->anchor_x, scale_x));
    screen_y = (s16)(screen_y - _NGScalePixels(actor->anchor_y, scale_y));
    NGGraphic *g = actor->graphic;
    graphic_move(g, screen_x, screen_y);
    if (g->scale_x != scale_x || g->scale_y != scale_y)
        NGGraphicSetScaleXY(g, scale_x, scale_y);
}

static u16 actor_display_w(const Actor *actor) {
    return actor->width ? actor->width : actor->asset->width_pixels;
}

static u16 actor_display_h(const Actor *actor) {
    return actor->height ? actor->height : actor->asset->height_pixels;
}

static void update_flip(const Actor *actor) {
    NGGraphicSetFlip(actor->graphic,
                     (NGGraphicFlip)((actor->h_flip ? NG_GRAPHIC_FLIP_H : NG_GRAPHIC_FLIP_NONE) |
                                     (actor->v_flip ? NG_GRAPHIC_FLIP_V : NG_GRAPHIC_FLIP_NONE)));
}

static void remove_index(u8 *list, u8 *count, u8 index) {
    u8 kept = 0;
    for (u8 i = 0; i < *count; i++) {
        if (list[i] != index)
            list[kept++] = list[i];
    }
    *count = kept;
}

/* Add an actor to the list, or move it, with everything attached to it behind it */
static void add_child(u8 index) {
    u8 family[NG_ENGINE_LIMIT];
    u8 size = 0;
    u8 kept = 0;
    family[size++] = index;
    for (u8 i = 0; i < child_count; i++) {
        u8 child = children[i];
        const Actor *a = &actors[child];
        while (a->parent != index && actors[a->parent].follows == FOLLOWS_ACTOR)
            a = &actors[a->parent];
        if (a->parent == index)
            family[size++] = child;
        else if (child != index)
            children[kept++] = child;
    }
    for (u8 i = 0; i < size; i++)
        children[kept++] = family[i];
    child_count = kept;
}

static void remove_from_lists(const Actor *actor) {
    u8 index = actor->index;
    if (actor->follows == FOLLOWS_ACTOR)
        remove_index(children, &child_count, index);
    else if (actor->follows == FOLLOWS_BODY)
        remove_index(on_bodies, &on_body_count, index);
}

/* What an actor got from its parent becomes its own */
static void stop_following(Actor *actor) {
    remove_from_lists(actor);
    if (actor->follows == FOLLOWS_ACTOR) {
        actor->own.scale_x = actor->scale_x;
        actor->own.scale_y = actor->scale_y;
        actor->own.anchor_x = actor->anchor_x;
        actor->own.anchor_y = actor->anchor_y;
        actor->own.h_flip = actor->h_flip;
        actor->own.v_flip = actor->v_flip;
        if (actor->in_scene)
            actor->visible = actor->shown;
    }
    actor->follows = FOLLOWS_NOTHING;
    actor->is_shadow = 0;
    update_state(actor);
}

static inline void move_to(Actor *actor, fixed x, fixed y) {
    if (actor->x != x || actor->y != y) {
        actor->x = x;
        actor->y = y;
        actor->moved = 1;
    }
}

static void follow_body(Actor *actor) {
    const NGBody *body = actor->body;
    if (!body->active || body->serial != actor->body_serial) {
        stop_following(actor);
        return;
    }
    move_to(actor, body->pos.x + FIX(actor->link_x), body->pos.y + FIX(actor->link_y));
}

/* Offset from the parent's position to a point that is link pixels from its anchor */
static s16 link_offset(s16 link, s16 own_anchor, s16 anchor, u16 size, u8 flipped, u16 scale) {
    s16 point = (s16)(own_anchor + link);
    if (flipped)
        point = (s16)((s16)size - point);
    return _NGScalePixels((s16)(point - anchor), scale);
}

/* Is a child in the scene, can one see it, and in which layer? */
static void follow_state(Actor *actor, const Actor *parent) {
    if (actor->in_scene != parent->in_scene) {
        actor->in_scene = parent->in_scene;
        update_animating(actor);
    }
    u8 shown = parent->shown & actor->visible;
    if (shown != actor->shown) {
        actor->shown = shown;
        if (shown)
            make_busy(actor);
        NGGraphicSetVisible(actor->graphic, shown);
    }
    actor->screen_space = parent->screen_space;
    const NGGraphic *pg = parent->graphic;
    if (actor->graphic->layer != pg->layer) {
        actor->layer = parent->layer;
        NGGraphicSetLayer(actor->graphic, (NGGraphicLayer)pg->layer);
    }
}

/* Work out all of that and the look of a child, and its offset from the parent's position */
static void follow_look(Actor *actor, const Actor *parent) {
    const ActorOwn *own = &actor->own;
    actor->parent_look = parent->look;
    actor->look++;
    follow_state(actor, parent);

    /* The ground is always below */
    u8 upside_down = parent->v_flip && !actor->is_shadow;
    actor->h_flip = parent->h_flip ^ own->h_flip;
    actor->v_flip = upside_down ^ own->v_flip;
    update_flip(actor);

    /* The anchor of a mirrored child is on its other side */
    actor->anchor_x = own->anchor_x;
    actor->anchor_y = own->anchor_y;
    if (parent->h_flip)
        actor->anchor_x = (s16)((s16)actor_display_w(actor) - own->anchor_x);
    if (upside_down)
        actor->anchor_y = (s16)((s16)actor_display_h(actor) - own->anchor_y);
    actor->zoomed = 0;
    actor->scale_x = combine_scale(parent->scale_x, own->scale_x);
    actor->scale_y = combine_scale(parent->scale_y, own->scale_y);
    update_plain(actor);

    actor->off_x = FIX(link_offset(actor->link_x, parent->own.anchor_x, parent->anchor_x,
                                   actor_display_w(parent), parent->h_flip, parent->scale_x));
    actor->off_y = FIX(link_offset(actor->link_y, parent->own.anchor_y,
                                   actor->is_shadow ? parent->own.anchor_y : parent->anchor_y,
                                   actor_display_h(parent), upside_down, parent->scale_y));
}

/* Make sure that the look is worked out again */
static inline void look_changed(Actor *actor) {
    actor->look++;
    if (actor->follows == FOLLOWS_ACTOR)
        actor->parent_look = (u8)(actors[actor->parent].look - 1);
}

static inline void follow_parent(Actor *actor) {
    const Actor *parent = &actors[actor->parent];
    if (actor->parent_look != parent->look)
        follow_look(actor, parent);
    move_to(actor, parent->x + actor->off_x, parent->y + actor->off_y);
    if (actor->elevation != parent->elevation && !actor->is_shadow)
        set_elevation(actor, parent->elevation);
}

/* Bring an actor up to date with what it follows, before it is asked for its
 * place: the parent may have moved since the last frame was drawn. */
static void catch_up(Actor *actor) {
    if (actor->follows == FOLLOWS_BODY) {
        follow_body(actor);
    } else if (actor->follows == FOLLOWS_ACTOR) {
        catch_up(&actors[actor->parent]);
        follow_parent(actor);
    }
}

static Actor *resolve_in_place(NGActorHandle handle) {
    Actor *actor = resolve_actor(handle);
    if (actor && actor->follows)
        catch_up(actor);
    return actor;
}

static inline void follow_depth(Actor *actor) {
    if (actor->is_shadow)
        return;
    s16 z = (s16)(actors[actor->parent].graphic->z_order + actor->link_z);
    if (z != actor->graphic->z_order) {
        actor->z = (u8)to_u8_range(z);
        NGGraphicSetZOrder(actor->graphic, actor->z);
    }
}

NGActorHandle NGActorCreateSized(const NGVisualAsset *asset, u16 width, u16 height) {
    if (!asset)
        return NG_ACTOR_INVALID;

    u8 slot = actor_limit;
    for (u8 i = 0; i < actor_limit; i++) {
        if (!actors[i].active) {
            slot = i;
            break;
        }
    }
    if (slot >= actor_limit) {
        NG_LOG("no actor for %s: all %d are in use, see NGEngineInitWith()", asset->name,
               actor_limit);
        return NG_ACTOR_INVALID;
    }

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
    actor->elevation = 0;
    actor->z = 0;
    actor->width = width;
    actor->height = height;
    actor->scale_x = NG_GRAPHIC_SCALE_ONE;
    actor->scale_y = NG_GRAPHIC_SCALE_ONE;
    actor->own = (ActorOwn){.scale_x = NG_GRAPHIC_SCALE_ONE, .scale_y = NG_GRAPHIC_SCALE_ONE};
    actor->layer = NG_GRAPHIC_LAYER_ENTITY;
    actor->palette = asset->palette;
    actor->visible = 1;
    actor->h_flip = 0;
    actor->v_flip = 0;
    actor->anchor_x = 0;
    actor->anchor_y = 0;
    actor->zoomed = 0;
    actor->depth_from_y = 0;
    actor->depth_bias = 0;
    actor->depth_y = NO_DEPTH;
    actor->is_shadow = 0;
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
    actor->follows = FOLLOWS_NOTHING;
    actor->look = 0;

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
    if (!actor || actor->follows == FOLLOWS_ACTOR)
        return;

    actor->x = x;
    actor->y = y;
    actor->z = z;
    actor->depth_y = NO_DEPTH;
    actor->in_scene = 1;
    actor->far = 0;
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
    if (!actor || actor->follows == FOLLOWS_ACTOR)
        return;

    actor->in_scene = 0;
    actor->shown = 0;
    actor->animating = 0;
    actor->look++;

    if (actor->graphic) {
        NGGraphicSetVisible(actor->graphic, 0);
    }
}

void NGActorDestroy(NGActorHandle handle) {
    Actor *actor = resolve_actor(handle);
    if (!actor)
        return;

    u8 index = NGHandleIndex(handle);
    for (u8 i = child_count; i > 0; i--) {
        /* The list gets shorter by the child and everything attached to that */
        if (i <= child_count && actors[children[i - 1]].parent == index)
            NGActorDestroy(NGHandleMake(children[i - 1], actors[children[i - 1]].gen));
    }
    if (actor->follows)
        stop_following(actor);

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
    if (!actor || actor->follows == FOLLOWS_ACTOR)
        return;
    actor->depth_from_y = enabled ? 1 : 0;
    actor->depth_y = NO_DEPTH;
    update_state(actor);
}

void NGActorSetDepthBias(NGActorHandle handle, s8 bias) {
    Actor *actor = resolve_actor(handle);
    if (!actor || actor->depth_bias == bias)
        return;
    actor->depth_bias = bias;
    actor->depth_y = NO_DEPTH;
    actor->moved = 1;
}

void _NGActorGroundChanged(void) {
    for (u8 i = 0; i < actor_high_water; i++) {
        actors[i].depth_y = NO_DEPTH;
        actors[i].moved = 1;
    }
}

void NGActorSetAnchor(NGActorHandle handle, NGAnchor anchor) {
    Actor *actor = resolve_actor(handle);
    if (!actor || !actor->asset)
        return;
    s16 x, y;
    resolve_anchor(actor, anchor, &x, &y);
    NGActorSetAnchorPixels(handle, x, y);
}

void NGActorSetAnchorPixels(NGActorHandle handle, s16 x, s16 y) {
    Actor *actor = resolve_actor(handle);
    if (!actor || (actor->own.anchor_x == x && actor->own.anchor_y == y))
        return;
    actor->own.anchor_x = x;
    actor->own.anchor_y = y;
    look_changed(actor);
    if (actor->follows == FOLLOWS_ACTOR)
        return;
    actor->anchor_x = x;
    actor->anchor_y = y;
    actor->zoomed = 0;
    actor->moved = 1;
}

NGPoint NGActorGetAnchorPixels(NGActorHandle handle) {
    NGPoint pt = {0, 0};
    Actor *actor = resolve_actor(handle);
    if (actor) {
        pt.x = actor->own.anchor_x;
        pt.y = actor->own.anchor_y;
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
    Actor *actor = resolve_in_place(handle);
    return actor ? actor->h_flip : 0;
}

u8 _NGActorGetVFlip(NGActorHandle handle) {
    Actor *actor = resolve_in_place(handle);
    return actor ? actor->v_flip : 0;
}

u8 _NGActorGetBoxSnap(NGActorHandle handle, u8 kinds, NGActorBoxSnap *out) {
    Actor *actor = resolve_in_place(handle);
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
    out->origin_x = (s16)(FIX_INT(actor->x) - _NGScalePixels(actor->anchor_x, actor->scale_x));
    out->origin_y = (s16)(FIX_INT(actor->y - actor->elevation) -
                          _NGScalePixels(actor->anchor_y, actor->scale_y));
    out->scale_x = actor->scale_x;
    out->scale_y = actor->scale_y;
    out->width_px = (s16)asset->width_pixels;
    out->height_px = (s16)asset->height_pixels;
    out->h_flip = actor->h_flip;
    out->v_flip = actor->v_flip;
    return 1;
}

u8 _NGActorGetStand(NGActorHandle handle, NGActorStand *out) {
    const Actor *actor = resolve_in_place(handle);
    if (!actor)
        return 0;
    out->x = FIX_INT(actor->x);
    out->elevation = FIX_INT(actor->elevation);
    out->h_flip = actor->h_flip;
    while (actor->follows == FOLLOWS_ACTOR)
        actor = &actors[actor->parent];
    out->lane = FIX_INT(actor->y);
    return 1;
}

u8 _NGActorGetPlace(NGActorHandle handle, s16 dx, s16 dy, const NGSceneArea *area,
                    NGActorPlace *out) {
    const Actor *actor = resolve_in_place(handle);
    if (!actor)
        return 0;
    s16 x = FIX_INT(actor->x), y = FIX_INT(actor->y - actor->elevation);
    u8 flip_h = actor->h_flip, flip_v = actor->v_flip;
    out->x = flip_h ? (s16)(x - dx) : (s16)(x + dx);
    out->y = flip_v ? (s16)(y - dy) : (s16)(y + dy);
    out->flip_h = flip_h;
    out->flip_v = flip_v;
    u8 seen = actor->shown;
    if (seen && !actor->screen_space &&
        (x < area->left || x > area->right || y < area->top || y > area->bottom)) {
        /* The picture is somewhere around this point */
        s16 w = (s16)actor_display_w(actor), h = (s16)actor_display_h(actor);
        seen = (s16)(x + w) > area->left && (s16)(x - w) < area->right &&
               (s16)(y + h) > area->top && (s16)(y - h) < area->bottom;
    }
    out->seen = seen;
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

void NGActorSetElevation(NGActorHandle handle, fixed elevation) {
    Actor *actor = resolve_actor(handle);
    if (actor && actor->elevation != elevation && actor->follows != FOLLOWS_ACTOR)
        set_elevation(actor, elevation);
}

fixed NGActorGetElevation(NGActorHandle handle) {
    const Actor *actor = resolve_in_place(handle);
    return actor ? actor->elevation : 0;
}

u8 NGActorFall(NGActorHandle handle, fixed *speed, fixed gravity) {
    Actor *actor = resolve_actor(handle);
    if (!actor || !speed || actor->follows == FOLLOWS_ACTOR)
        return 1;
    fixed elevation = actor->elevation + *speed;
    *speed -= gravity;
    u8 landed = elevation <= 0 && *speed <= 0;
    if (landed)
        elevation = 0;
    if (elevation != actor->elevation)
        set_elevation(actor, elevation);
    return landed;
}

void NGActorSetZ(NGActorHandle handle, u8 z) {
    Actor *actor = resolve_actor(handle);
    if (!actor)
        return;
    if (actor->z != z) {
        actor->z = z;
        actor->depth_y = NO_DEPTH;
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
    scale_x = scale_x ? scale_x : 1;
    scale_y = scale_y ? scale_y : 1;
    if (actor->own.scale_x == scale_x && actor->own.scale_y == scale_y)
        return;
    actor->own.scale_x = scale_x;
    actor->own.scale_y = scale_y;
    look_changed(actor);
    if (actor->follows == FOLLOWS_ACTOR)
        return;
    actor->scale_x = actor->own.scale_x;
    actor->scale_y = actor->own.scale_y;
    update_state(actor);
}

void NGActorSetLayer(NGActorHandle handle, NGGraphicLayer layer) {
    Actor *actor = resolve_actor(handle);
    if (!actor)
        return;
    if (actor->layer != layer) {
        actor->layer = layer;
        look_changed(actor);
        if (actor->graphic && !actor->screen_space) {
            NGGraphicSetLayer(actor->graphic, layer);
        }
    }
}

NGVec2 NGActorGetPos(NGActorHandle handle) {
    NGVec2 pos = {0, 0};
    Actor *actor = resolve_in_place(handle);
    if (actor) {
        pos.x = actor->x;
        pos.y = actor->y;
    }
    return pos;
}

fixed NGActorGetX(NGActorHandle handle) {
    Actor *actor = resolve_in_place(handle);
    return actor ? actor->x : 0;
}

fixed NGActorGetY(NGActorHandle handle) {
    Actor *actor = resolve_in_place(handle);
    return actor ? actor->y : 0;
}

u8 NGActorGetZ(NGActorHandle handle) {
    Actor *actor = resolve_actor(handle);
    return actor ? actor->z : 0;
}

u8 NGActorAttach(NGActorHandle child, NGActorHandle parent, s16 dx, s16 dy, s8 dz) {
    Actor *actor = resolve_actor(child);
    Actor *to = resolve_actor(parent);
    if (!actor || !to)
        return 0;

    /* Attached again to the same parent, it only gets other offsets */
    u8 parent_index = NGHandleIndex(parent);
    if (actor->follows != FOLLOWS_ACTOR || actor->parent != parent_index) {
        for (const Actor *a = to;; a = &actors[a->parent]) {
            if (a == actor)
                return 0;
            if (a->follows != FOLLOWS_ACTOR)
                break;
        }
        remove_from_lists(actor);
        actor->follows = FOLLOWS_ACTOR;
        actor->parent = parent_index;
        actor->depth_from_y = 0;
        update_state(actor);
        add_child(NGHandleIndex(child));
    }
    actor->link_x = dx;
    actor->link_y = dy;
    actor->link_z = dz;
    actor->is_shadow = 0;
    look_changed(actor);
    return 1;
}

u8 NGActorAttachShadow(NGActorHandle shadow, NGActorHandle actor, s16 dx, s16 dy, u8 z) {
    if (!NGActorAttach(shadow, actor, dx, dy, 0))
        return 0;
    Actor *s = resolve_actor(shadow);
    s->is_shadow = 1;
    if (s->elevation)
        set_elevation(s, 0);
    s->z = z;
    NGGraphicSetZOrder(s->graphic, z);
    return 1;
}

u8 NGActorAttachBody(NGActorHandle handle, const NGBody *body, s16 dx, s16 dy) {
    Actor *actor = resolve_actor(handle);
    if (!actor || !body || !body->active)
        return 0;
    if (actor->follows == FOLLOWS_ACTOR)
        stop_following(actor);
    if (actor->follows == FOLLOWS_NOTHING)
        on_bodies[on_body_count++] = NGHandleIndex(handle);
    actor->follows = FOLLOWS_BODY;
    actor->body = body;
    actor->body_serial = body->serial;
    actor->link_x = dx;
    actor->link_y = dy;
    return 1;
}

void NGActorDetach(NGActorHandle handle) {
    Actor *actor = resolve_in_place(handle);
    if (actor && actor->follows)
        stop_following(actor);
}

NGActorHandle NGActorGetParent(NGActorHandle handle) {
    const Actor *actor = resolve_actor(handle);
    if (!actor || actor->follows != FOLLOWS_ACTOR)
        return NG_ACTOR_INVALID;
    return NGHandleMake(actor->parent, actors[actor->parent].gen);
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
    update_animating(actor);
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
    visible = visible ? 1 : 0;
    if (actor->visible == visible)
        return;
    actor->visible = visible;
    update_animating(actor);
    if (actor->follows == FOLLOWS_ACTOR) {
        look_changed(actor);
        return;
    }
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

void NGActorSetHFlip(NGActorHandle handle, u8 flip) {
    Actor *actor = resolve_actor(handle);
    flip = flip ? 1 : 0;
    if (!actor || actor->own.h_flip == flip)
        return;
    actor->own.h_flip = flip;
    look_changed(actor);
    if (actor->follows == FOLLOWS_ACTOR)
        return;
    actor->h_flip = actor->own.h_flip;
    update_flip(actor);
}

void NGActorSetVFlip(NGActorHandle handle, u8 flip) {
    Actor *actor = resolve_actor(handle);
    flip = flip ? 1 : 0;
    if (!actor || actor->own.v_flip == flip)
        return;
    actor->own.v_flip = flip;
    look_changed(actor);
    if (actor->follows == FOLLOWS_ACTOR)
        return;
    actor->v_flip = actor->own.v_flip;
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
        look_changed(actor);
        if (actor->graphic) {
            NGGraphicSetLayer(actor->graphic, new_val ? NG_GRAPHIC_LAYER_UI : actor->layer);
        }
    }
}

void NGActorSetFlicker(NGActorHandle handle, u8 enabled) {
    Actor *actor = resolve_actor(handle);
    if (actor)
        NGGraphicSetFlicker(actor->graphic, enabled);
}

/* Whether no part of it is in the picture, whatever its frame and its scale are, which is 1.0 at
 * most. In a long street this is true for most actors, and it takes a tenth of the time that it
 * takes to place them. */
static inline u8 is_far(const Actor *actor, const NGCameraView *view, s16 visible_width) {
    s16 left = (s16)(FIX_INT(actor->x) - view->x - FAR_MARGIN),
        right = (s16)(left + 2 * FAR_MARGIN);
    s16 anchor = actor->anchor_x, beyond = (s16)(actor_display_w(actor) - anchor);
    if (anchor > 0)
        left = (s16)(left - anchor);
    if (beyond > 0)
        right = (s16)(right + beyond);
    return (left >= visible_width || right <= 0) ? 1 : 0;
}

/* One without sprites that stays beside the picture has nothing to do there */
static inline u8 stays_away(Actor *actor, const NGCameraView *view, s16 visible_width) {
    if (actor->graphic->hw_first || actor->screen_space)
        return 0;
    u8 far = is_far(actor, view, visible_width);
    if (far && actor->far) {
        actor->moved = 0;
        return 1;
    }
    actor->far = far;
    return 0;
}

void _NGActorSyncGraphics(void) {
    static NGCameraView last_view;
    static s16 visible_width;
    NGCameraView view;
    _NGCameraGetView(&view);
    u8 camera_moved = !_NGCameraViewEqual(&view, &last_view);
    if (view.scale != last_view.scale)
        visible_width = (s16)NGCameraGetVisibleWidth();
    last_view = view;

    for (u8 i = on_body_count; i > 0; i--)
        follow_body(&actors[on_bodies[i - 1]]);

    Actor *actor;
    Actor **next = busy;
    u8 full_scale = (view.scale == NG_GRAPHIC_SCALE_ONE) ? 1 : 0;
    for (u8 i = busy_count; i > 0; i--) {
        actor = *next++;
        if (!actor->moved && (!camera_moved || actor->screen_space))
            continue;
        if (!actor->shown || actor->follows == FOLLOWS_ACTOR ||
            stays_away(actor, &view, visible_width))
            continue;
        if (actor->plain != PLAIN) { /* Few actors in most frames */
            if (actor->plain != PLAIN_DEPTH) {
                sync_actor_graphic(actor, &view);
                continue;
            }
            update_depth(actor, &view);
        }
        if (full_scale)
            sync_plain(actor, &view);
        else if (view.scale == NG_CAM_SCALE_75)
            sync_plain_zoomed(actor, &view, 1);
        else
            sync_plain_zoomed(actor, &view, 0);
    }

    for (u8 i = 0; i < child_count; i++) {
        actor = &actors[children[i]];
        follow_parent(actor);
        follow_depth(actor);
        if (!actor->shown || (!actor->moved && (!camera_moved || actor->screen_space)) ||
            stays_away(actor, &view, visible_width))
            continue;
        if (!actor->plain)
            sync_actor_graphic(actor, &view);
        else if (full_scale)
            sync_plain(actor, &view);
        else
            sync_plain_zoomed_any(actor, &view);
    }
}

void NGActorPlaySfx(NGActorHandle handle, u8 sfx_index) {
    Actor *actor = resolve_in_place(handle);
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
