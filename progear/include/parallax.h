/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file parallax.h
 * @brief Multi-plane parallax layer system (background and foreground planes).
 *
 * NGParallax manages up to 16 scrolling planes with world-origin parallax
 * tracking, independent 2D auto-scroll, optional camera-shake scaling, and
 * placement in either the BACKGROUND or FOREGROUND priority bands.
 */

#ifndef NG_PARALLAX_H
#define NG_PARALLAX_H

#include <ng_types.h>
#include <ng_math.h>
#include <visual.h>

struct NGGraphic;

/**
 * @defgroup parallax Parallax System
 * @ingroup sdk
 * @brief Multi-layer background and foreground parallax planes.
 * @{
 */

/** @name Constants */
/** @{ */

#define NG_PARALLAX_MAX            16                /**< Maximum concurrent parallax layers */
#define NG_PARALLAX_WIDTH_INFINITE 0xFFFF            /**< Infinite horizontal tiling sentinel */
#define NG_PARALLAX_INVALID        NG_INVALID_HANDLE /**< Invalid parallax handle */
/** @} */

/** @name Types */
/** @{ */

/** Generational parallax handle */
typedef NGHandle NGParallaxHandle;

/** Render plane placement */
typedef enum {
    NG_PARALLAX_LAYER_BG = 0, /**< Behind world tilemaps and entities (default) */
    NG_PARALLAX_LAYER_FG = 1  /**< In front of entities, behind UI (e.g. rain, mist, beams) */
} NGParallaxLayer;
/** @} */

/** @name Lifecycle */
/** @{ */

/**
 * Create a parallax layer from a visual asset.
 * @param asset      Visual asset
 *
 * A layer at least as wide as the screen takes 21 hardware sprites, more while
 * the camera is zoomed out.
 *
 * @param width      Display width in pixels (0 = asset width, NG_PARALLAX_WIDTH_INFINITE = wrap)
 * @param height     Display height in pixels (0 = asset height, max 512)
 * @param parallax_x Horizontal parallax factor (FIX_ONE = 1:1 with camera, FIX(0.25) = distant)
 * @param parallax_y Vertical parallax factor
 * @return Handle or NG_PARALLAX_INVALID if no slots available
 */
NGParallaxHandle NGParallaxCreate(const NGVisualAsset *asset, u16 width, u16 height,
                                  fixed parallax_x, fixed parallax_y);

/**
 * Add parallax layer to the scene.
 * @param parallax Parallax handle
 * @param offset_x Base screen X offset at camera (0, 0)
 * @param offset_y Base screen Y offset at camera (0, 0)
 * @param z        Z-order within its priority band
 */
void NGParallaxAddToScene(NGParallaxHandle parallax, s16 offset_x, s16 offset_y, u8 z);

/** Remove parallax layer from scene (can re-add later). */
void NGParallaxRemoveFromScene(NGParallaxHandle parallax);

/** Destroy parallax layer and free resources. */
void NGParallaxDestroy(NGParallaxHandle parallax);
/** @} */

/** @name Configuration */
/** @{ */

/** Set base screen offset (measured cleanly from world origin, no anchor drift). */
void NGParallaxSetOffset(NGParallaxHandle parallax, s16 offset_x, s16 offset_y);

/**
 * Set how much of the picture is displayed, from its upper edge on.
 *
 * Cuts away what other layers hide, for example when mountains sink behind the
 * sea, so that it does not count for the 96 sprites that a line can have. Costs as
 * much as a new layer, so do it in steps of 16 pixels.
 */
void NGParallaxSetHeight(NGParallaxHandle parallax, u16 height);

/**
 * Show the layer only between two places on the screen (default 0 and SCREEN_WIDTH).
 *
 * For what stands behind something large that comes and goes: a wall behind a train
 * does not have to be there where the train is, and so it takes no sprites of these
 * lines. It works in columns of 16 pixels, so a little more than that may be shown.
 * Nothing is shown if left is not less than right. May be called in every frame.
 */
void NGParallaxSetWindow(NGParallaxHandle parallax, s16 left, s16 right);

/** Set Z-order within layer. */
void NGParallaxSetZ(NGParallaxHandle parallax, u8 z);

/** Place in BACKGROUND or FOREGROUND sprite priority band. */
void NGParallaxSetLayer(NGParallaxHandle parallax, NGParallaxLayer layer);

/** Set constant auto-scroll drift in pixels per frame (2D X and Y). */
void NGParallaxSetAutoScroll(NGParallaxHandle parallax, fixed vel_x, fixed vel_y);

/**
 * Set how strongly camera shake affects this layer (defaults to parallax_x).
 * Pass 0 for distant skies that stay calm during impacts, FIX_ONE for full shake.
 */
void NGParallaxSetShakeScale(NGParallaxHandle parallax, fixed shake_scale);

/**
 * Set how strongly the camera's zoom affects this layer (default FIX_ONE).
 *
 * A layer as high as the screen no longer fills it when it shrinks with the
 * camera. Pass 0 to keep a sky at full size, or a small factor to make it zoom
 * less than what is in front of it.
 */
void NGParallaxSetZoomScale(NGParallaxHandle parallax, fixed zoom_scale);

/** Set visibility (1 = visible, 0 = hidden). */
void NGParallaxSetVisible(NGParallaxHandle parallax, u8 visible);

/** Set palette index (0-255). */
void NGParallaxSetPalette(NGParallaxHandle parallax, u8 palette);

/** Get backing NGGraphic (for advanced raster effects). */
struct NGGraphic *NGParallaxGetGraphic(NGParallaxHandle parallax);
/** @} */

/** @} */ /* end of parallax group */

#endif /* NG_PARALLAX_H */
