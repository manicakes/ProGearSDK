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

/**
 * Give actors with NGActorSetDepthFromY() a range of Z that fits the ground of the scene.
 *
 * Without this, their Z is their Y on the screen. That fits a view from above. In a street
 * that is seen from the front, people walk only on a band of some lines, and other things need
 * a place in front of everybody and behind them. With this
 *
 *     Z = z + (Y - top) * per_pixel
 *
 * where Y is that of the scene, so it does not depend on the camera. Above the top it is z.
 * NGSceneReset() goes back to the Y on the screen.
 *
 * @param top       Y in the scene where the ground begins
 * @param z         Z there
 * @param per_pixel Z for each pixel closer to the viewer. More than 1 leaves room between two
 *                  actors, for effects and NGActorSetDepthBias()
 */
void NGSceneSetGround(s16 top, u8 z, u8 per_pixel);

/** The Z of an actor on the ground at this Y, for things that do not move. */
u8 NGSceneGroundZ(s16 y);

/** @} */ /* end of scene group */

#endif /* NG_SCENE_H */
