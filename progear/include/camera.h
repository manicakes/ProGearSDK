/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file camera.h
 * @brief Camera system with smooth 256-step zoom, multi-target tracking, and look-ahead.
 */

#ifndef NG_CAMERA_H
#define NG_CAMERA_H

#include <ng_types.h>
#include <ng_math.h>
#include <ng_hardware.h>
#include <graphic.h>
#include <actor.h>

/**
 * @defgroup camera Camera System
 * @ingroup sdk
 * @brief Viewport, smooth zoom, shake, look-ahead, and multi-actor tracking.
 * @{
 */

/** @name Viewport & Scale Constants */
/** @{ */

#define NG_CAM_VIEWPORT_WIDTH  SCREEN_WIDTH  /**< Screen width in pixels */
#define NG_CAM_VIEWPORT_HEIGHT SCREEN_HEIGHT /**< Screen height in pixels */

#define NG_CAM_SCALE_100 256 /**< 100% scale (full size) */
#define NG_CAM_SCALE_75  192 /**< 75% scale */
#define NG_CAM_SCALE_50  128 /**< 50% scale (half size) */

#define NG_CAM_ZOOM_100 16 /**< 100% zoom (legacy coarse scale = 256) */
#define NG_CAM_ZOOM_87  14 /**< 87.5% */
#define NG_CAM_ZOOM_75  12 /**< 75% */
#define NG_CAM_ZOOM_62  10 /**< 62.5% */
#define NG_CAM_ZOOM_50  8  /**< 50% */
/** @} */

/** @name Core Functions */
/** @{ */

/** Reset everything, including tracking options, to the defaults. */
void NGCameraInit(void);
void NGCameraSetPos(fixed x, fixed y);
void NGCameraMove(fixed dx, fixed dy);
fixed NGCameraGetX(void);
fixed NGCameraGetY(void);

/** Set smooth scale directly (128..256; 256 = 100%). */
void NGCameraSetScale(u16 scale);

/**
 * Zoom to this scale (128..256), at the speed of NGCameraSetZoomSpeed().
 *
 * The scale changes at the beginning of a frame, so what a game works out from
 * NGCameraGetVisibleWidth() is right for the picture that it makes. Drawing everything at
 * another size takes time. When there is little of it, the camera takes larger steps in fewer
 * frames, and arrives as soon.
 */
void NGCameraSetTargetScale(u16 scale);

/**
 * Keep sprites ready for a view down to this scale (128..256, 256 = none extra).
 *
 * A smaller scale shows more of the scene, so tilemaps and layers that are wider than the
 * screen need more sprites. Writing all of them together with everything else that a new
 * scale changes can be more than one VBlank uploads, and then a layer is missing for a
 * frame. NGCameraSetTargetScale() has them ready before it begins. A game that steps through
 * the scales itself, with NGCameraSetScale(), calls this before the first step, or once at
 * the beginning. The additional sprites do not count on any line until they show something.
 */
void NGCameraPlanScale(u16 scale);

/** Get current smooth camera scale (128..256). */
u16 NGCameraGetScale(void);

/** Get target smooth camera scale (128..256). */
u16 NGCameraGetTargetScale(void);

/** Convenience coarse zoom setters (NG_CAM_ZOOM_50..NG_CAM_ZOOM_100). */
void NGCameraSetZoom(u8 zoom);
void NGCameraSetTargetZoom(u8 zoom);
/** Speed of a zoom to a target per frame, with FIX(1) for 16 of the 256 steps (up to FIX(2)). */
void NGCameraSetZoomSpeed(fixed speed);
u8 NGCameraGetZoom(void);
u8 NGCameraIsZooming(void);
u8 NGCameraGetTargetZoom(void);

/** Update camera (respects NGEngineIsPaused). */
void NGCameraUpdate(void);
/** @} */

/** @name Effects */
/** @{ */

void NGCameraShake(u8 intensity, u8 duration);
u8 NGCameraIsShaking(void);
void NGCameraShakeStop(void);

/**
 * Push the picture aside by some pixels, until the next call. This is for motion with a rhythm:
 * a train on its rails, a ship, a walk. It adds to a shake, the position of the camera stays as
 * it is, and nothing beyond the edge of the world comes into the picture.
 *
 * @code
 * // A ship that rolls. The angle grows by 1 in each frame
 * NGCameraSetSway(0, (s8)(NGSin(angle) >> 15)); // -2 to 2
 * @endcode
 *
 * @param x Pixels to the right that the camera looks (0 for none)
 * @param y Pixels down
 */
void NGCameraSetSway(s8 x, s8 y);
/** @} */

/** @name Utilities */
/** @{ */

u16 NGCameraGetVisibleWidth(void);
u16 NGCameraGetVisibleHeight(void);

/** Move the camera into the world if it is outside (0 = no limit on that axis). */
void NGCameraClampToBounds(u16 world_width, u16 world_height);

/** Convert between scene and screen positions, as the scene is drawn (including shake). */
void NGCameraWorldToScreen(fixed world_x, fixed world_y, s16 *screen_x, s16 *screen_y);
void NGCameraScreenToWorld(s16 screen_x, s16 screen_y, fixed *world_x, fixed *world_y);
/** @} */

/** @name Actor Tracking & Auto-Zoom */
/** @{ */

/** Track a single actor with deadzone and smooth follow. */
void NGCameraTrackActor(NGActorHandle actor);

/**
 * Track two actors simultaneously, centering on their midpoint and smoothly
 * auto-zooming out (like Samurai Shodown / Art of Fighting) to keep both on screen.
 * @param actor_a  First actor
 * @param actor_b  Second actor
 * @param margin_x Horizontal screen margin in pixels on each side
 * @param margin_y Vertical screen margin in pixels on top/bottom
 */
void NGCameraTrackActors(NGActorHandle actor_a, NGActorHandle actor_b, u16 margin_x, u16 margin_y);

/** Set minimum auto-zoom scale for multi-target tracking (default 128 = 50%). */
void NGCameraSetMinAutoScale(u16 min_scale);

/** Stop tracking actors. */
void NGCameraStopTracking(void);

void NGCameraSetDeadzone(u16 width, u16 height);
void NGCameraSetFollowSpeed(fixed speed);

/** Keep the view inside the world while tracking and shaking (0 = no limit on that axis). */
void NGCameraSetBounds(u16 world_width, u16 world_height);

void NGCameraSetTrackOffset(s16 offset_x, s16 offset_y);

/**
 * Set smooth look-ahead target offset (e.g. +48px when facing right, -48px left).
 * Interpolates smoothly toward (offset_x, offset_y) each frame.
 * @param offset_x Target look-ahead X in pixels
 * @param offset_y Target look-ahead Y in pixels
 * @param speed    Fixed-point lerp speed per frame (e.g. FIX(0.08))
 */
void NGCameraSetLookAhead(s16 offset_x, s16 offset_y, fixed speed);
/** @} */

/** @name Internal Utilities */
/** @{ */

static inline u16 NGCameraZoomToScale(u8 zoom) {
    return (u16)((u16)zoom << 4);
}
/** @} */

/** @} */ /* end of camera group */

#endif /* NG_CAMERA_H */
