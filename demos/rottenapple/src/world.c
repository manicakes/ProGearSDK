/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* What all places have in common, see place.h */

#include "world.h"
#include "place.h"

static const Place *const places[] = {
    [PLACE_STREET] = &place_street,
    [PLACE_PLATFORM] = &place_platform,
    [PLACE_RIDE] = &place_ride,
};
static const Place *place;
static u8 place_now;

/* === Camera === */

static fixed look_x, camera_x;
static s16 left_limit, right_limit;
View view;
s16 walk_top;

/* So that it glides on when a fight is over and the way is free */
#define CAMERA_SPEED FIX(4)

static void update_camera(void) {
    s16 width = (s16)NGCameraGetVisibleWidth(), height = (s16)NGCameraGetVisibleHeight();
    fixed step = (look_x - camera_x) >> 3;
    step = NG_MIN(step, CAMERA_SPEED);
    camera_x += NG_MAX(step, -CAMERA_SPEED);
    s16 free_left = (s16)(FIX_INT(camera_x) - (width >> 1));
    s16 left = free_left;
    if (left > right_limit - width)
        left = (s16)(right_limit - width);
    if (left < left_limit)
        left = left_limit;
    if (left > place->length - width)
        left = (s16)(place->length - width);
    if (left != free_left) /* It goes on from where it stands at the limit */
        camera_x = FIX(left + (width >> 1));
    view.left = left;
    view.right = (s16)(left + width);
    view.top = (s16)(VIEW_BOTTOM - height);
    NGCameraSetPos((fixed)left << 16, (fixed)view.top << 16);
}

void WorldLookAt(s16 x, u8 at_once) {
    look_x = FIX(x);
    if (at_once)
        camera_x = look_x;
}

void WorldSetLimits(s16 left, s16 right) {
    left_limit = left;
    right_limit = right;
}

void WorldSetZoom(u16 scale, u8 speed) {
    if (!place->zooms)
        return;
    NGCameraSetZoomSpeed((fixed)speed << 12);
    NGCameraSetTargetScale(scale);
}

s16 WorldLeft(void) {
    return view.left;
}

s16 WorldRight(void) {
    return view.right;
}

NGPan WorldPan(fixed x) {
    s16 from_middle = (s16)(FIX_INT(x) - ((view.left + view.right) >> 1));
    if (from_middle < -90)
        return NG_PAN_LEFT;
    return from_middle > 90 ? NG_PAN_RIGHT : NG_PAN_CENTER;
}

/* What is out of the picture for long does not have to follow the camera */
u8 WorldIsNear(s16 x) {
    return x > view.left - 100 && x < view.right + 100;
}

/* === Light === */

NGDynLightWorld world_light;

#define LIGHT_FLASH (NG_DYNLIGHT_MAX - 1)

static u8 flash_frames, flash_r, flash_g, flash_b;
static s16 flash_x, flash_y;

void WorldFlash(fixed x, fixed y, u8 r, u8 g, u8 b) {
    flash_x = FIX_INT(x);
    flash_y = FIX_INT(y);
    flash_r = r;
    flash_g = g;
    flash_b = b;
    flash_frames = 8;
}

static void update_flash(void) {
    if (!flash_frames || !--flash_frames) {
        NGDynLightSetEnabled(&world_light, LIGHT_FLASH, 0);
        return;
    }
    /* In three steps. To light a whole floor takes about two frames */
    u8 fades = flash_frames > 5 ? 0 : flash_frames > 2 ? 1 : 2;
    NGDynLightSetPoint(&world_light, LIGHT_FLASH, flash_x, flash_y, 50, flash_r >> fades,
                       flash_g >> fades, flash_b >> fades, 230);
}

/* === All of it === */

void WorldEnter(u8 new_place) {
    place_now = new_place;
    place = places[new_place];
    NGLevelLoad(place->level);
    NGCameraSetScale(NG_CAM_SCALE_100);
    NGCameraSetTargetScale(NG_CAM_SCALE_100);
    /* All layers have the sprites for the widest view from the beginning. To load all of them
     * again in the middle of a fight takes more than one VBlank */
    NGCameraPlanScale(place->zooms ? ZOOM_FAR : NG_CAM_SCALE_100);
    NGCameraSetBounds((u16)place->length, 0);
    NGCameraSetSway(0, 0);
    WorldSetLimits(0, place->length);
    walk_top = place->walk_top ? place->walk_top : WALK_TOP;
    WorldLookAt(160, 1);
    update_camera();
    flash_frames = 0;
    place->init();
    place->update();
    NGLitLightAll();
}

u8 WorldSong(void) {
    return place->song;
}

u8 WorldPlace(void) {
    return place_now;
}

void WorldShake(u8 pixels, u8 frames) {
    NGCameraShake(pixels, frames);
    if (place->shaken)
        place->shaken(pixels);
}

u8 WorldIsRumbling(void) {
    return place->is_rumbling && place->is_rumbling();
}

void WorldUpdate(void) {
    update_camera();
    place->update();
    update_flash();
}
