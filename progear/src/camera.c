/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#include <camera.h>
#include <actor.h>
#include <engine.h>

static struct {
    fixed x;
    fixed y;
    struct {
        u16 scale;  /* 128..256 (256 = 100%) */
        u16 target; /* 128..256 */
        u8 step;    /* Scale units per frame */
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
        NGActorHandle actor_b;
        u16 margin_x;
        u16 margin_y;
        u16 min_auto_scale;
        u16 deadzone_w;
        u16 deadzone_h;
        fixed follow_speed;
        u16 bounds_w;
        u16 bounds_h;
        s16 offset_x;
        s16 offset_y;
        fixed look_cur_x;
        fixed look_cur_y;
        fixed look_target_x;
        fixed look_target_y;
        fixed look_speed;
    } track;
} camera = {
    .zoom.scale = NG_CAM_SCALE_100,
    .zoom.target = NG_CAM_SCALE_100,
    .zoom.step = 2,
    .shake.rand_state = 0x1234,
    .track.actor = NG_ACTOR_INVALID,
    .track.actor_b = NG_ACTOR_INVALID,
    .track.min_auto_scale = NG_CAM_SCALE_50,
    .track.deadzone_w = 64,
    .track.deadzone_h = 32,
    .track.follow_speed = FIX(0.15),
    .track.look_speed = FIX(0.10),
};

static inline u16 clamp_scale(u16 s) {
    if (s < NG_CAM_SCALE_50)
        return NG_CAM_SCALE_50;
    if (s > NG_CAM_SCALE_100)
        return NG_CAM_SCALE_100;
    return s;
}

fixed NGCameraGetRenderX(void);
fixed NGCameraGetRenderY(void);

void NGCameraInit(void) {
    camera.x = 0;
    camera.y = 0;
    camera.zoom.scale = NG_CAM_SCALE_100;
    camera.zoom.target = NG_CAM_SCALE_100;
    camera.zoom.step = 2;
    camera.shake.timer = 0;
    camera.shake.offset_x = 0;
    camera.shake.offset_y = 0;
    camera.track.actor = NG_ACTOR_INVALID;
    camera.track.actor_b = NG_ACTOR_INVALID;
    camera.track.min_auto_scale = NG_CAM_SCALE_50;
    camera.track.bounds_w = 0;
    camera.track.bounds_h = 0;
    camera.track.offset_x = 0;
    camera.track.offset_y = 0;
    camera.track.look_cur_x = 0;
    camera.track.look_cur_y = 0;
    camera.track.look_target_x = 0;
    camera.track.look_target_y = 0;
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

void NGCameraSetScale(u16 scale) {
    u16 s = clamp_scale(scale);
    camera.zoom.scale = s;
    camera.zoom.target = s;
}

void NGCameraSetTargetScale(u16 scale) {
    camera.zoom.target = clamp_scale(scale);
}

u16 NGCameraGetScale(void) {
    return camera.zoom.scale;
}

u16 NGCameraGetTargetScale(void) {
    return camera.zoom.target;
}

void NGCameraSetZoom(u8 zoom) {
    NGCameraSetScale((u16)((u16)zoom << 4));
}

void NGCameraSetTargetZoom(u8 zoom) {
    NGCameraSetTargetScale((u16)((u16)zoom << 4));
}

void NGCameraSetZoomSpeed(fixed speed) {
    u8 step = (u8)(speed >> 12);
    if (step < 1)
        step = 1;
    if (step > 32)
        step = 32;
    camera.zoom.step = step;
}

u8 NGCameraGetZoom(void) {
    return (u8)((camera.zoom.scale + 8u) >> 4);
}

u8 NGCameraIsZooming(void) {
    return (camera.zoom.scale != camera.zoom.target) ? 1 : 0;
}

u8 NGCameraGetTargetZoom(void) {
    return (u8)((camera.zoom.target + 8u) >> 4);
}

static void update_shake(void);
static void update_tracking(void);

void NGCameraUpdate(void) {
    /* Freeze camera motion, zoom, and shake while paused */
    if (NGEngineIsPaused())
        return;

    if (camera.zoom.scale != camera.zoom.target) {
        if (camera.zoom.scale < camera.zoom.target) {
            u16 next = (u16)(camera.zoom.scale + camera.zoom.step);
            camera.zoom.scale = (next > camera.zoom.target) ? camera.zoom.target : next;
        } else {
            u16 next = (camera.zoom.scale > camera.zoom.step)
                           ? (u16)(camera.zoom.scale - camera.zoom.step)
                           : NG_CAM_SCALE_50;
            camera.zoom.scale = (next < camera.zoom.target) ? camera.zoom.target : next;
        }
    }

    /* Smooth look-ahead interpolation */
    if (camera.track.look_cur_x != camera.track.look_target_x) {
        camera.track.look_cur_x +=
            FIX_MUL(camera.track.look_target_x - camera.track.look_cur_x, camera.track.look_speed);
    }
    if (camera.track.look_cur_y != camera.track.look_target_y) {
        camera.track.look_cur_y +=
            FIX_MUL(camera.track.look_target_y - camera.track.look_cur_y, camera.track.look_speed);
    }

    update_tracking();
    update_shake();
}

u16 NGCameraGetVisibleWidth(void) {
    if (camera.zoom.scale == NG_CAM_SCALE_100)
        return SCREEN_WIDTH;
    u16 q, r;
    NG_DIVU16((u32)SCREEN_WIDTH << 8, camera.zoom.scale, q, r);
    (void)r;
    return q;
}

u16 NGCameraGetVisibleHeight(void) {
    if (camera.zoom.scale == NG_CAM_SCALE_100)
        return SCREEN_HEIGHT;
    u16 q, r;
    NG_DIVU16((u32)SCREEN_HEIGHT << 8, camera.zoom.scale, q, r);
    (void)r;
    return q;
}

void NGCameraClampToBounds(u16 world_width, u16 world_height) {
    u16 vis_w = NGCameraGetVisibleWidth();
    u16 vis_h = NGCameraGetVisibleHeight();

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

    if (camera.zoom.scale == NG_CAM_SCALE_100) {
        *screen_x = rel_x;
        *screen_y = rel_y;
        return;
    }

    s16 s = (s16)camera.zoom.scale;
    *screen_x = (s16)(NGMuls16(rel_x, s) >> 8);
    *screen_y = (s16)(NGMuls16(rel_y, s) >> 8);
}

void NGCameraScreenToWorld(s16 screen_x, s16 screen_y, fixed *world_x, fixed *world_y) {
    if (camera.zoom.scale == NG_CAM_SCALE_100) {
        *world_x = FIX(screen_x) + camera.x;
        *world_y = FIX(screen_y) + camera.y;
        return;
    }

    /* inv_scale in 8.8 fixed point: (65536 / scale) via single 16-bit DIVU.W */
    u16 inv, r;
    NG_DIVU16(65536u, camera.zoom.scale, inv, r);
    (void)r;
    s16 unscaled_x = (s16)(NGMuls16(screen_x, (s16)inv) >> 8);
    s16 unscaled_y = (s16)(NGMuls16(screen_y, (s16)inv) >> 8);

    *world_x = FIX(unscaled_x) + camera.x;
    *world_y = FIX(unscaled_y) + camera.y;
}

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
    if (!NGActorIsValid(camera.track.actor))
        return;

    fixed target_x, target_y;

    if (NGActorIsValid(camera.track.actor_b)) {
        /* Two-actor tracking with automatic fighting-game zoom */
        fixed ax = NGActorGetX(camera.track.actor);
        fixed ay = NGActorGetY(camera.track.actor);
        fixed bx = NGActorGetX(camera.track.actor_b);
        fixed by = NGActorGetY(camera.track.actor_b);

        target_x = (ax + bx) >> 1;
        target_y = (ay + by) >> 1;

        s16 span_x = (s16)(FIX_INT(ax) - FIX_INT(bx));
        if (span_x < 0)
            span_x = (s16)-span_x;
        s16 span_y = (s16)(FIX_INT(ay) - FIX_INT(by));
        if (span_y < 0)
            span_y = (s16)-span_y;

        u16 need_w = (u16)((u16)span_x + (camera.track.margin_x << 1));
        u16 need_h = (u16)((u16)span_y + (camera.track.margin_y << 1));

        u16 desired = NG_CAM_SCALE_100;
        if (need_w > SCREEN_WIDTH) {
            u16 sx, r;
            NG_DIVU16((u32)SCREEN_WIDTH << 8, need_w, sx, r);
            (void)r;
            if (sx < desired)
                desired = sx;
        }
        if (need_h > SCREEN_HEIGHT) {
            u16 sy, r;
            NG_DIVU16((u32)SCREEN_HEIGHT << 8, need_h, sy, r);
            (void)r;
            if (sy < desired)
                desired = sy;
        }
        if (desired < camera.track.min_auto_scale)
            desired = camera.track.min_auto_scale;
        camera.zoom.target = clamp_scale(desired);
    } else {
        target_x = NGActorGetX(camera.track.actor);
        target_y = NGActorGetY(camera.track.actor);
    }

    u16 vis_w = NGCameraGetVisibleWidth();
    u16 vis_h = NGCameraGetVisibleHeight();

    fixed cam_center_x = camera.x + FIX(vis_w / 2);
    fixed cam_center_y = camera.y + FIX(vis_h / 2);

    fixed dist_x = target_x + FIX(camera.track.offset_x) + camera.track.look_cur_x - cam_center_x;
    fixed dist_y = target_y + FIX(camera.track.offset_y) + camera.track.look_cur_y - cam_center_y;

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
    camera.track.actor_b = NG_ACTOR_INVALID;
}

void NGCameraTrackActors(NGActorHandle actor_a, NGActorHandle actor_b, u16 margin_x, u16 margin_y) {
    camera.track.actor = actor_a;
    camera.track.actor_b = actor_b;
    camera.track.margin_x = margin_x;
    camera.track.margin_y = margin_y;
}

void NGCameraSetMinAutoScale(u16 min_scale) {
    camera.track.min_auto_scale = clamp_scale(min_scale);
}

void NGCameraStopTracking(void) {
    camera.track.actor = NG_ACTOR_INVALID;
    camera.track.actor_b = NG_ACTOR_INVALID;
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

void NGCameraSetLookAhead(s16 offset_x, s16 offset_y, fixed speed) {
    camera.track.look_target_x = FIX(offset_x);
    camera.track.look_target_y = FIX(offset_y);
    if (speed > 0) {
        camera.track.look_speed = speed;
    }
}
