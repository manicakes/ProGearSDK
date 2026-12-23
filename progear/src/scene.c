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

void NGSceneReset(void) {
    if (_ng_raster_clear)
        _ng_raster_clear();
    if (_ng_lit_clear)
        _ng_lit_clear();
    _NGActorDestroyAll();
    _NGParallaxDestroyAll();
    _NGTilemapDestroyAll();
    NGGraphicSystemReset();
}
