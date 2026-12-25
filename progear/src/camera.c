/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#include <camera.h>
#include <actor.h>
#include <engine.h>
#include <ng_interrupt.h>
#include <ng_rand.h>

#include "sdk_internal.h"

#define DEFAULT_DEADZONE_W   64
#define DEFAULT_DEADZONE_H   32
#define DEFAULT_FOLLOW_SPEED FIX(0.15)
#define DEFAULT_LOOK_SPEED   FIX(0.10)

static struct {
    fixed x;
    fixed y;
    struct {
        u16 scale;  /* 128..256 (256 = 100%) */
        u16 target; /* 128..256 */
        u16 plan;   /* 128..256. Layers have enough sprites for this one as well */
        u8 step;    /* Scale units per frame */
        u16 due;    /* Where scale would be if every step were shown */
        u8 waited;  /* Frames since the last step that was shown */
        u8 pace;    /* As many frames for each, if nothing else tells how much time there is */
        u32 lag;    /* Frames that were late before the last step */
    } zoom;
    struct {
        u8 intensity;
        u8 duration;
        u8 timer;
        s8 offset_x; /* With the sway */
        s8 offset_y;
        s8 sway_x;
        s8 sway_y;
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
    .zoom.plan = NG_CAM_SCALE_100,
    .zoom.step = 2,
    .zoom.due = NG_CAM_SCALE_100,
    .track.actor = NG_ACTOR_INVALID,
    .track.actor_b = NG_ACTOR_INVALID,
    .track.min_auto_scale = NG_CAM_SCALE_50,
    .track.deadzone_w = DEFAULT_DEADZONE_W,
    .track.deadzone_h = DEFAULT_DEADZONE_H,
    .track.follow_speed = DEFAULT_FOLLOW_SPEED,
    .track.look_speed = DEFAULT_LOOK_SPEED,
};

static inline u16 clamp_scale(u16 s) {
    if (s < NG_CAM_SCALE_50)
        return NG_CAM_SCALE_50;
    if (s > NG_CAM_SCALE_100)
        return NG_CAM_SCALE_100;
    return s;
}

void NGCameraInit(void) {
    camera.x = 0;
    camera.y = 0;
    NGCameraSetScale(NG_CAM_SCALE_100);
    camera.zoom.plan = NG_CAM_SCALE_100;
    camera.zoom.step = 2;
    camera.shake.timer = 0;
    camera.shake.offset_x = 0;
    camera.shake.offset_y = 0;
    camera.shake.sway_x = 0;
    camera.shake.sway_y = 0;
    camera.track.actor = NG_ACTOR_INVALID;
    camera.track.actor_b = NG_ACTOR_INVALID;
    camera.track.min_auto_scale = NG_CAM_SCALE_50;
    camera.track.margin_x = 0;
    camera.track.margin_y = 0;
    camera.track.deadzone_w = DEFAULT_DEADZONE_W;
    camera.track.deadzone_h = DEFAULT_DEADZONE_H;
    camera.track.follow_speed = DEFAULT_FOLLOW_SPEED;
    camera.track.look_speed = DEFAULT_LOOK_SPEED;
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
    camera.zoom.due = s;
    camera.zoom.waited = 0;
}

void NGCameraSetTargetScale(u16 scale) {
    camera.zoom.target = clamp_scale(scale);
}

void NGCameraPlanScale(u16 scale) {
    camera.zoom.plan = clamp_scale(scale);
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

/* Smooth look-ahead */
static fixed approach(fixed current, fixed target) {
    fixed left = target - current;
    if (left > -FIX(0.1) && left < FIX(0.1))
        return target;
    return current + FIX_MUL(left, camera.track.look_speed);
}

/* A step gives everything in the scene another size, which can take longer than all the rest of a
 * frame. When the time is short, one step is shown for a few frames, and the next is as much
 * larger. The zoom takes no longer for that, and nobody sees the difference. */
#define STEP_LINES   470 /* There is time for one when this many are left */
#define LONGEST_STEP 5   /* Frames */
#define LATE_PACE    3   /* Frames for each step if a frame with one comes too late */

static u8 has_time_for_step(void) {
    u8 waited = ++camera.zoom.waited;
    if (waited >= LONGEST_STEP)
        return 1;
    u16 left = _NGEngineLinesToDeadline(_NGEngineLine());
    if (left != 0xFFFF)
        return left >= STEP_LINES;
    if (waited == 1)
        camera.zoom.pace = (ng_lag_count != camera.zoom.lag) ? LATE_PACE : 1;
    return waited >= camera.zoom.pace;
}

void _NGCameraZoom(void) {
    u16 due = camera.zoom.due, target = camera.zoom.target;
    if ((camera.zoom.scale == due && due == target) || NGEngineIsPaused())
        return;
    if (due < target)
        due = (u16)NG_MIN(due + camera.zoom.step, target);
    else if (due > target)
        due = (u16)NG_MAX(due - camera.zoom.step, target);
    camera.zoom.due = due;
    if (camera.zoom.scale == due || !has_time_for_step())
        return;

    s16 old_w = (s16)NGCameraGetVisibleWidth(), old_h = (s16)NGCameraGetVisibleHeight();
    camera.zoom.scale = due;
    camera.zoom.waited = 0;
    camera.zoom.lag = ng_lag_count;
    /* What is tracked stays in the middle */
    if (NGActorIsValid(camera.track.actor)) {
        camera.x += (fixed)(old_w - (s16)NGCameraGetVisibleWidth()) << (FIX_SHIFT - 1);
        camera.y += (fixed)(old_h - (s16)NGCameraGetVisibleHeight()) << (FIX_SHIFT - 1);
    }
}

void NGCameraUpdate(void) {
    /* Freeze camera motion and shake while paused */
    if (NGEngineIsPaused())
        return;

    camera.track.look_cur_x = approach(camera.track.look_cur_x, camera.track.look_target_x);
    camera.track.look_cur_y = approach(camera.track.look_cur_y, camera.track.look_target_y);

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

/* Keep a view of the given size between 0 and limit (0 = unlimited) */
static fixed clamp_axis(fixed position, u16 visible, u16 limit) {
    if (limit == 0)
        return position;
    u16 last = (limit > visible) ? (u16)(limit - visible) : 0;
    if (position > 0 && (u16)FIX_INT(position) >= last)
        position = (last < 0x8000u) ? FIX((s16)last) : position;
    return (position < 0) ? 0 : position;
}

void NGCameraClampToBounds(u16 world_width, u16 world_height) {
    camera.x = clamp_axis(camera.x, NGCameraGetVisibleWidth(), world_width);
    camera.y = clamp_axis(camera.y, NGCameraGetVisibleHeight(), world_height);
}

void NGCameraWorldToScreen(fixed world_x, fixed world_y, s16 *screen_x, s16 *screen_y) {
    NGCameraView view;
    _NGCameraGetView(&view);
    *screen_x = _NGScalePixels((s16)(FIX_INT(world_x) - view.x), view.scale);
    *screen_y = _NGScalePixels((s16)(FIX_INT(world_y) - view.y), view.scale);
}

void _NGCameraGetView(NGCameraView *view) {
    s16 x = FIX_INT(camera.x);
    s16 y = FIX_INT(camera.y);
    view->x = x;
    view->y = y;
    if (camera.shake.offset_x | camera.shake.offset_y) {
        /* Shaking must not show what is beyond the edge of the world */
        view->x = FIX_INT(clamp_axis(camera.x + FIX(camera.shake.offset_x),
                                     NGCameraGetVisibleWidth(), camera.track.bounds_w));
        view->y = FIX_INT(clamp_axis(camera.y + FIX(camera.shake.offset_y),
                                     NGCameraGetVisibleHeight(), camera.track.bounds_h));
    }
    view->shake_x = (s16)(view->x - x);
    view->shake_y = (s16)(view->y - y);
    view->scale = camera.zoom.scale;
    u16 plan = (u16)NG_MIN(camera.zoom.scale, camera.zoom.target);
    view->plan_scale = (u16)NG_MIN(plan, camera.zoom.plan);
}

void NGCameraScreenToWorld(s16 screen_x, s16 screen_y, fixed *world_x, fixed *world_y) {
    NGCameraView view;
    _NGCameraGetView(&view);
    if (view.scale == NG_CAM_SCALE_100) {
        *world_x = FIX((s16)(screen_x + view.x));
        *world_y = FIX((s16)(screen_y + view.y));
        return;
    }

    /* inv_scale in 8.8 fixed point: (65536 / scale) via single 16-bit DIVU.W */
    u16 inv, r;
    NG_DIVU16(65536u, camera.zoom.scale, inv, r);
    (void)r;
    s16 unscaled_x = (s16)(NGMuls16(screen_x, (s16)inv) >> 8);
    s16 unscaled_y = (s16)(NGMuls16(screen_y, (s16)inv) >> 8);

    *world_x = FIX((s16)(unscaled_x + view.x));
    *world_y = FIX((s16)(unscaled_y + view.y));
}

void NGCameraShake(u8 intensity, u8 duration) {
    camera.shake.intensity = (intensity > 127) ? 127 : intensity;
    camera.shake.duration = duration;
    camera.shake.timer = duration;
}

u8 NGCameraIsShaking(void) {
    return camera.shake.timer > 0 ? 1 : 0;
}

void NGCameraShakeStop(void) {
    camera.shake.timer = 0;
    camera.shake.offset_x = camera.shake.sway_x;
    camera.shake.offset_y = camera.shake.sway_y;
}

void NGCameraSetSway(s8 x, s8 y) {
    camera.shake.offset_x = (s8)(camera.shake.offset_x + x - camera.shake.sway_x);
    camera.shake.offset_y = (s8)(camera.shake.offset_y + y - camera.shake.sway_y);
    camera.shake.sway_x = x;
    camera.shake.sway_y = y;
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

        s16 bound = (s16)current_intensity;
        camera.shake.offset_x = (s8)(NGRandRange((s16)-bound, bound) + camera.shake.sway_x);
        camera.shake.offset_y = (s8)(NGRandRange((s16)-bound, bound) + camera.shake.sway_y);
    } else {
        camera.shake.offset_x = camera.shake.sway_x;
        camera.shake.offset_y = camera.shake.sway_y;
    }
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
