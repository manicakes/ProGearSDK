/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#include <camera.h>
#include <actor.h>

// Zoom index 0-128 maps to zoom 8-16 (50%-100%). Eliminates fixed-point math.
#define ZOOM_INDEX_MAX 128

static struct {
    fixed x;
    fixed y;
    struct {
        u8 index;
        u8 target;
        u8 step;
    } zoom;
    struct {
        u8 intensity;
        u8 duration;
        u8 timer;
        s8 offset_x;
        s8 offset_y;
        u16 rand_state;
    } shake;
    struct {
        NGActorHandle actor;
        u16 deadzone_w;
        u16 deadzone_h;
        fixed follow_speed;
        u16 bounds_w;
        u16 bounds_h;
        s16 offset_x;
        s16 offset_y;
    } track;
} camera = {
    .shake.rand_state = 0x1234,
    .track.actor = NG_ACTOR_INVALID,
    .track.deadzone_w = 64,
    .track.deadzone_h = 32,
    .track.follow_speed = FIX(0.15),
};

static inline u8 zoom_to_index(u8 zoom) {
    if (zoom < 8)
        zoom = 8;
    if (zoom > 16)
        zoom = 16;
    return (u8)((zoom - 8) << 4);
}

static inline u8 index_to_zoom(u8 index) {
    return 8 + (index >> 4);
}

// Forward declarations
fixed NGCameraGetRenderX(void);
fixed NGCameraGetRenderY(void);

void NGCameraInit(void) {
    camera.x = 0;
    camera.y = 0;
    camera.zoom.index = ZOOM_INDEX_MAX;
    camera.zoom.target = ZOOM_INDEX_MAX;
    camera.zoom.step = 16;
}

void NGCameraSetPos(fixed x, fixed y) {
    camera.x = x;
    camera.y = y;
}

void NGCameraMove(fixed dx, fixed dy) {
    camera.x += dx;
    camera.y += dy;
}

fixed NGCameraGetX(void) {
    return camera.x;
}

fixed NGCameraGetY(void) {
    return camera.y;
}

void NGCameraSetZoom(u8 zoom) {
    if (zoom > NG_CAM_ZOOM_100)
        zoom = NG_CAM_ZOOM_100;
    if (zoom < NG_CAM_ZOOM_75)
        zoom = NG_CAM_ZOOM_75;
    u8 idx = zoom_to_index(zoom);
    camera.zoom.index = idx;
    camera.zoom.target = idx;
}

void NGCameraSetTargetZoom(u8 zoom) {
    if (zoom > NG_CAM_ZOOM_100)
        zoom = NG_CAM_ZOOM_100;
    if (zoom < NG_CAM_ZOOM_75)
        zoom = NG_CAM_ZOOM_75;
    camera.zoom.target = zoom_to_index(zoom);
}

void NGCameraSetZoomSpeed(fixed speed) {
    u8 step = (u8)(speed >> 14);
    if (step < 1)
        step = 1;
    if (step > 32)
        step = 32;
    camera.zoom.step = step;
}

u8 NGCameraGetZoom(void) {
    return index_to_zoom(camera.zoom.index);
}

u8 NGCameraIsZooming(void) {
    return camera.zoom.index != camera.zoom.target ? 1 : 0;
}

u8 NGCameraGetTargetZoom(void) {
    return index_to_zoom(camera.zoom.target);
}

static void update_shake(void);
static void update_tracking(void);

void NGCameraUpdate(void) {
    if (camera.zoom.index != camera.zoom.target) {
        if (camera.zoom.index < camera.zoom.target) {
            camera.zoom.index += camera.zoom.step;
            if (camera.zoom.index > camera.zoom.target) {
                camera.zoom.index = camera.zoom.target;
            }
        } else {
            if (camera.zoom.index >= camera.zoom.step) {
                camera.zoom.index -= camera.zoom.step;
            } else {
                camera.zoom.index = 0;
            }
            if (camera.zoom.index < camera.zoom.target) {
                camera.zoom.index = camera.zoom.target;
            }
        }
    }

    update_tracking();
    update_shake();
}

/* Precomputed visible viewport sizes for zoom levels 8..16 (eliminates runtime div) */
static const u16 visible_w_lut[9] = {
    (SCREEN_WIDTH * 16) / 8,  (SCREEN_WIDTH * 16) / 9,  (SCREEN_WIDTH * 16) / 10,
    (SCREEN_WIDTH * 16) / 11, (SCREEN_WIDTH * 16) / 12, (SCREEN_WIDTH * 16) / 13,
    (SCREEN_WIDTH * 16) / 14, (SCREEN_WIDTH * 16) / 15, (SCREEN_WIDTH * 16) / 16,
};
static const u16 visible_h_lut[9] = {
    (SCREEN_HEIGHT * 16) / 8,  (SCREEN_HEIGHT * 16) / 9,  (SCREEN_HEIGHT * 16) / 10,
    (SCREEN_HEIGHT * 16) / 11, (SCREEN_HEIGHT * 16) / 12, (SCREEN_HEIGHT * 16) / 13,
    (SCREEN_HEIGHT * 16) / 14, (SCREEN_HEIGHT * 16) / 15, (SCREEN_HEIGHT * 16) / 16,
};

/* Reciprocals (16 << 12) / zoom for divide-free ScreenToWorld (zoom 8..16) */
static const u16 inv_zoom_lut[9] = {
    (16 * 4096) / 8,  (16 * 4096) / 9,  (16 * 4096) / 10, (16 * 4096) / 11, (16 * 4096) / 12,
    (16 * 4096) / 13, (16 * 4096) / 14, (16 * 4096) / 15, (16 * 4096) / 16,
};

u16 NGCameraGetVisibleWidth(void) {
    u8 zoom = index_to_zoom(camera.zoom.index);
    return visible_w_lut[zoom - 8];
}

u16 NGCameraGetVisibleHeight(void) {
    u8 zoom = index_to_zoom(camera.zoom.index);
    return visible_h_lut[zoom - 8];
}

void NGCameraClampToBounds(u16 world_width, u16 world_height) {
    u16 vis_w = NGCameraGetVisibleWidth();
    u16 vis_h = NGCameraGetVisibleHeight();

    if (world_height > 512) {
        world_height = 512;
    }

    if (camera.x < 0) {
        camera.x = 0;
    }

    s32 max_x = (s32)world_width - (s32)vis_w;
    if (max_x < 0)
        max_x = 0;

    if (camera.x > FIX(max_x)) {
        camera.x = FIX(max_x);
    }

    if (camera.y < 0) {
        camera.y = 0;
    }

    s32 max_y = (s32)world_height - (s32)vis_h;
    if (max_y < 0)
        max_y = 0;

    if (camera.y > FIX(max_y)) {
        camera.y = FIX(max_y);
    }
}

void NGCameraWorldToScreen(fixed world_x, fixed world_y, s16 *screen_x, s16 *screen_y) {
    s16 rel_x = FIX_INT(world_x - NGCameraGetRenderX());
    s16 rel_y = FIX_INT(world_y - NGCameraGetRenderY());

    /* Fast path: 100% zoom needs zero multiplies */
    if (camera.zoom.index == ZOOM_INDEX_MAX) {
        *screen_x = rel_x;
        *screen_y = rel_y;
        return;
    }

    s16 zoom = (s16)index_to_zoom(camera.zoom.index);
    *screen_x = (s16)(NGMuls16(rel_x, zoom) >> 4);
    *screen_y = (s16)(NGMuls16(rel_y, zoom) >> 4);
}

void NGCameraScreenToWorld(s16 screen_x, s16 screen_y, fixed *world_x, fixed *world_y) {
    if (camera.zoom.index == ZOOM_INDEX_MAX) {
        *world_x = FIX(screen_x) + camera.x;
        *world_y = FIX(screen_y) + camera.y;
        return;
    }

    u8 zoom = index_to_zoom(camera.zoom.index);
    s16 inv = (s16)inv_zoom_lut[zoom - 8];
    s16 unscaled_x = (s16)(NGMuls16(screen_x, inv) >> 12);
    s16 unscaled_y = (s16)(NGMuls16(screen_y, inv) >> 12);

    *world_x = FIX(unscaled_x) + camera.x;
    *world_y = FIX(unscaled_y) + camera.y;
}

/* Fast 16-bit xorshift PRNG (zero 32-bit multiply/mod) */
static u8 shake_random_u8(void) {
    u16 x = camera.shake.rand_state;
    x ^= (u16)(x << 7);
    x ^= (u16)(x >> 9);
    x ^= (u16)(x << 8);
    camera.shake.rand_state = x;
    return (u8)(x >> 8);
}

void NGCameraShake(u8 intensity, u8 duration) {
    camera.shake.intensity = intensity;
    camera.shake.duration = duration;
    camera.shake.timer = duration;
}

u8 NGCameraIsShaking(void) {
    return camera.shake.timer > 0 ? 1 : 0;
}

void NGCameraShakeStop(void) {
    camera.shake.timer = 0;
    camera.shake.offset_x = 0;
    camera.shake.offset_y = 0;
}

static void update_shake(void) {
    if (camera.shake.timer > 0) {
        camera.shake.timer--;

        u16 current_intensity = 0;
        if (camera.shake.duration > 0) {
            u16 q, r;
            NG_DIVU16((u32)((u16)camera.shake.intensity * (u16)camera.shake.timer),
                      (u16)camera.shake.duration, q, r);
            (void)r;
            current_intensity = q;
        }
        if (current_intensity < 1 && camera.shake.timer > 0)
            current_intensity = 1;

        u16 span = (u16)(current_intensity * 2 + 1);
        u16 rx = (u16)(((u16)shake_random_u8() * span) >> 8);
        u16 ry = (u16)(((u16)shake_random_u8() * span) >> 8);
        camera.shake.offset_x = (s8)((s16)rx - (s16)current_intensity);
        camera.shake.offset_y = (s8)((s16)ry - (s16)current_intensity);
    } else {
        camera.shake.offset_x = 0;
        camera.shake.offset_y = 0;
    }
}

fixed NGCameraGetRenderX(void) {
    return camera.x + FIX(camera.shake.offset_x);
}

fixed NGCameraGetRenderY(void) {
    return camera.y + FIX(camera.shake.offset_y);
}

static void update_tracking(void) {
    if (camera.track.actor == NG_ACTOR_INVALID)
        return;

    fixed actor_x = NGActorGetX(camera.track.actor);
    fixed actor_y = NGActorGetY(camera.track.actor);

    u16 vis_w = NGCameraGetVisibleWidth();
    u16 vis_h = NGCameraGetVisibleHeight();

    fixed cam_center_x = camera.x + FIX(vis_w / 2);
    fixed cam_center_y = camera.y + FIX(vis_h / 2);

    fixed dist_x = actor_x + FIX(camera.track.offset_x) - cam_center_x;
    fixed dist_y = actor_y + FIX(camera.track.offset_y) - cam_center_y;

    fixed deadzone_half_w = FIX(camera.track.deadzone_w / 2);
    fixed deadzone_half_h = FIX(camera.track.deadzone_h / 2);

    fixed move_x = 0;
    fixed move_y = 0;

    if (dist_x > deadzone_half_w) {
        move_x = dist_x - deadzone_half_w;
    } else if (dist_x < -deadzone_half_w) {
        move_x = dist_x + deadzone_half_w;
    }

    if (dist_y > deadzone_half_h) {
        move_y = dist_y - deadzone_half_h;
    } else if (dist_y < -deadzone_half_h) {
        move_y = dist_y + deadzone_half_h;
    }

    camera.x += FIX_MUL(move_x, camera.track.follow_speed);
    camera.y += FIX_MUL(move_y, camera.track.follow_speed);

    if (camera.track.bounds_w > 0 || camera.track.bounds_h > 0) {
        NGCameraClampToBounds(camera.track.bounds_w, camera.track.bounds_h);
    }
}

void NGCameraTrackActor(NGActorHandle actor) {
    camera.track.actor = actor;
}

void NGCameraStopTracking(void) {
    camera.track.actor = NG_ACTOR_INVALID;
}

void NGCameraSetDeadzone(u16 width, u16 height) {
    camera.track.deadzone_w = width;
    camera.track.deadzone_h = height;
}

void NGCameraSetFollowSpeed(fixed speed) {
    camera.track.follow_speed = speed;
}

void NGCameraSetBounds(u16 world_width, u16 world_height) {
    camera.track.bounds_w = world_width;
    camera.track.bounds_h = world_height;
}

void NGCameraSetTrackOffset(s16 offset_x, s16 offset_y) {
    camera.track.offset_x = offset_x;
    camera.track.offset_y = offset_y;
}
