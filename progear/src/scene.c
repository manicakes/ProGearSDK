/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#include <scene.h>
#include <actor.h>
#include <parallax.h>
#include <tilemap.h>
#include <camera.h>
#include <graphic.h>
#include <ng_vramq.h>

#include "sdk_internal.h"

static u8 scene_initialized;
NGSceneGround _ng_ground;

void NGSceneInit(void) {
    NGGraphicSystemInit();
    _NGActorSystemInit();
    _NGParallaxSystemInit();
    _NGTilemapSystemInit();

    scene_initialized = 1;
}

void NGSceneUpdate(void) {
    if (!scene_initialized)
        return;

    NGCameraUpdate();
    _NGActorSystemUpdate();

    _NGParallaxSyncGraphics();
    _NGTilemapSyncGraphics();
    _NGActorSyncGraphics();
}

void NGSceneDraw(void) {
    if (!scene_initialized)
        return;

    NGGraphicSystemDraw();
    NGVramQFlush();
}

void NGSceneSetGround(s16 top, u8 z, u8 per_pixel) {
    _ng_ground.top = top;
    _ng_ground.z = z;
    _ng_ground.per_pixel = per_pixel;
    _NGActorGroundChanged();
}

u8 NGSceneGroundZ(s16 y) {
    return _NGGroundZ(y);
}

void NGSceneReset(void) {
    _ng_ground.per_pixel = 0;
    if (_ng_raster_clear)
        _ng_raster_clear();
    if (_ng_lit_clear)
        _ng_lit_clear();
    _NGActorDestroyAll();
    _NGParallaxDestroyAll();
    _NGTilemapDestroyAll();
    NGGraphicSystemReset();
}
