/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file scene.h
 * @brief Scene coordination for actors, parallax planes, and tilemaps.
 *
 * The NGScene coordinates camera updates, animation stepping, and sprite
 * hardware flushing across all active NGActor, NGParallax, and NGTilemap
 * instances. Multiple tilemaps and up to 16 parallax planes can coexist
 * freely in the same scene at independent Z-orders.
 */

#ifndef NG_SCENE_H
#define NG_SCENE_H

#include <ng_types.h>
#include <ng_math.h>
#include <collision.h>
#include <tilemap.h>

/**
 * @defgroup scene Scene System
 * @ingroup sdk
 * @brief World/stage coordination for actors, parallax planes, and tilemaps.
 * @{
 */

#define NG_SCENE_VIEWPORT_W 320 /**< Viewport width (NeoGeo resolution) */
#define NG_SCENE_VIEWPORT_H 224 /**< Viewport height (NeoGeo resolution) */

/**
 * Initialize the scene and its backing subsystems (graphics, actors, parallax, tilemaps).
 */
void NGSceneInit(void);

/**
 * Update camera, actor animations, and sync all scene objects to graphics.
 * Called from NGEngineFrameEnd().
 */
void NGSceneUpdate(void);

/**
 * Draw the scene now: queue what changed and upload it.
 *
 * The engine does this in two steps, so this is only for programs that run the
 * scene without NGEngineFrameStart() and NGEngineFrameEnd(). Call it in VBlank.
 */
void NGSceneDraw(void);

/**
 * Reset the scene to an empty state.
 * Destroys all active actors, parallax layers, and tilemaps, and hides hardware sprites.
 */
void NGSceneReset(void);

/** @} */ /* end of scene group */

#endif /* NG_SCENE_H */
