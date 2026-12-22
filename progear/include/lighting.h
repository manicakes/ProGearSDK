/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file lighting.h
 * @brief Global lighting and visual effects system.
 *
 * The lighting system provides stackable visual effects through palette
 * manipulation. Effects are composited using a priority-based layer stack,
 * with all palette updates batched into a single VRAM write per frame.
 *
 * ## Layer System
 *
 * Effects are organized into layers with priorities. Lower priority layers
 * are applied first, higher priority layers on top:
 *
 * - **Ambient** (priority ~50): Persistent world state (day/night, weather)
 * - **Overlay** (priority ~100): UI effects (menu dimming)
 * - **Transient** (priority ~200): Momentary effects (flashes, pulses)
 *
 * ## Composition Rules
 *
 * - **Tints**: Additive (clamped to valid range)
 * - **Brightness**: Multiplicative
 * - **Saturation**: Multiplicative
 *
 * ## Example
 *
 * ```c
 * // Apply night mode (persists until removed)
 * NGLightingLayerHandle night = NGLightingPush(NG_LIGHTING_PRIORITY_AMBIENT);
 * NGLightingSetTint(night, -10, -10, 20);    // Blue tint
 * NGLightingSetBrightness(night, FIX(0.7));  // Dim
 *
 * // Flash effect (auto-expires)
 * NGLightingFlash(80, 80, 60, 6);  // Warm white flash, 6 frames
 *
 * // Menu dimming (remove when menu closes)
 * NGLightingLayerHandle menu_dim = NGLightingPush(NG_LIGHTING_PRIORITY_OVERLAY);
 * NGLightingSetBrightness(menu_dim, FIX(0.5));
 * // ... later ...
 * NGLightingPop(menu_dim);  // Reverts to night mode only
 * ```
 *
 * Lighting only changes what is shown. The colors that you set with the NGPal
 * functions stay as they are, and you can go on changing them while effects
 * run: the changes are lit as well, and so are the palettes of actors that
 * appear later. It covers every palette that something in the scene uses, up to
 * NG_LIGHTING_MAX_PALETTES: actors, levels, parallax layers, and what is drawn with
 * the sprite batch, such as particles, rigs and 3D objects. The UI layer is left
 * out, and so is what you name to NGLightingExcludePalette(), for example the
 * palette of an explosion that should shine at night.
 */

#ifndef NG_LIGHTING_H
#define NG_LIGHTING_H

#include <ng_types.h>
#include <ng_math.h>
#include <ng_color.h>

/**
 * @defgroup lighting Lighting System
 * @ingroup sdk
 * @brief Palette-based lighting effects and transitions.
 * @{
 */

/** @name Constants */
/** @{ */

/** Maximum number of concurrent lighting layers */
#define NG_LIGHTING_MAX_LAYERS 8

/** Most palettes that lighting looks after at a time (128 at most, 38 bytes each) */
#ifndef NG_LIGHTING_MAX_PALETTES
#define NG_LIGHTING_MAX_PALETTES 64
#endif

/** Invalid layer handle (returned on error) */
#define NG_LIGHTING_INVALID NG_INVALID_HANDLE
/** @} */

/** @name Priority Levels */
/** @{ */

/** Ambient effects: day/night, weather, global mood (applied first) */
#define NG_LIGHTING_PRIORITY_AMBIENT 50

/** Overlay effects: menu dimming, pause effects */
#define NG_LIGHTING_PRIORITY_OVERLAY 100

/** Transient effects: flashes, pulses (applied last) */
#define NG_LIGHTING_PRIORITY_TRANSIENT 200
/** @} */

/** @name Presets */
/** @{ */

/** Pre-defined lighting presets */
typedef enum {
    NG_LIGHTING_PRESET_DAY,        /**< Normal daylight (no modification) */
    NG_LIGHTING_PRESET_NIGHT,      /**< Nighttime: blue tint, dimmed */
    NG_LIGHTING_PRESET_SUNSET,     /**< Sunset: warm orange tint */
    NG_LIGHTING_PRESET_DAWN,       /**< Dawn: cool pink/purple tint */
    NG_LIGHTING_PRESET_SANDSTORM,  /**< Sandstorm: tan/brown tint, desaturated */
    NG_LIGHTING_PRESET_FOG,        /**< Fog: gray tint, desaturated */
    NG_LIGHTING_PRESET_UNDERWATER, /**< Underwater: blue-green tint */
    NG_LIGHTING_PRESET_SEPIA,      /**< Sepia: warm brown, desaturated */
    NG_LIGHTING_PRESET_MENU_DIM,   /**< Menu dimming: darkened */
} NGLightingPreset;
/** @} */

/** @name Blend Modes */
/** @{ */

/** How a layer's effects are applied */
typedef enum {
    /** Normal blending: tint additive, brightness multiplicative */
    NG_LIGHTING_BLEND_NORMAL,
    /** Additive: brightness adds instead of multiplies, so that a flash is as
     *  strong at night as in daylight. Saturation has no effect. */
    NG_LIGHTING_BLEND_ADDITIVE,
} NGLightingBlendMode;

/** Generational handle to a lighting layer */
typedef NGHandle NGLightingLayerHandle;
/** @} */

/** @name Initialization */
/** @{ */

/**
 * Initialize the lighting system.
 * Called automatically by NGEngineInit().
 */
void NGLightingInit(void);

/**
 * Reset the lighting system, removing all layers.
 * Restores all palettes to their original state.
 */
void NGLightingReset(void);
/** @} */

/** @name Palette Exclusions */
/** @{ */

/**
 * Exempt a palette from all lighting transforms.
 *
 * Use this for palettes that should ignore day/night, flashes, and dimming.
 * They show exactly the colors that the game sets.
 *
 * @param palette Palette index (0-255)
 */
void NGLightingExcludePalette(u8 palette);

/**
 * Return a palette to lighting control (undo NGLightingExcludePalette).
 *
 * @param palette Palette index (0-255)
 */
void NGLightingIncludePalette(u8 palette);

/**
 * Report whether a palette is currently exempt from lighting.
 *
 * @param palette Palette index (0-255)
 * @return 1 if excluded, 0 otherwise
 */
u8 NGLightingIsPaletteExcluded(u8 palette);

/**
 * Show other colors for a palette until the active preset ends.
 *
 * Generated code calls this for each palette of a pre-baked preset. Layers go
 * on top. The array is not copied.
 *
 * @param palette Palette index (0-255)
 * @param colors  16 colors that stay in place
 */
void NGLightingApplyPalette(u8 palette, const u16 *colors);
/** @} */

/** @name Layer Management */
/** @{ */

/**
 * Push a new lighting layer onto the stack.
 *
 * The layer starts with neutral settings (no tint, 1.0 brightness/saturation).
 * Configure it using NGLightingSet* functions after creation.
 *
 * @param priority Layer priority (lower = applied first). Use
 *                 NG_LIGHTING_PRIORITY_* constants as guidelines.
 * @return Layer handle, or NG_LIGHTING_INVALID if no slots available
 *
 * @note Layers with the same priority are applied in creation order.
 */
NGLightingLayerHandle NGLightingPush(u8 priority);

/**
 * Remove a lighting layer from the stack.
 *
 * The visual effect reverts to whatever layers remain active.
 *
 * @param handle Layer handle from NGLightingPush()
 */
void NGLightingPop(NGLightingLayerHandle handle);

/**
 * Check if a layer handle is still valid and active.
 *
 * @param handle Layer handle to check
 * @return 1 if active, 0 if inactive or invalid
 */
u8 NGLightingLayerActive(NGLightingLayerHandle handle);

/**
 * Get the number of currently active layers.
 *
 * @return Count of active layers (0 to NG_LIGHTING_MAX_LAYERS)
 */
u8 NGLightingGetLayerCount(void);
/** @} */

/** @name Layer Configuration */
/** @{ */

/**
 * Set color tint for a layer.
 *
 * Tint values are added to each color channel. Positive values shift toward
 * that color, negative values shift away.
 *
 * @param handle Layer handle
 * @param r Red shift (-31 to +31)
 * @param g Green shift (-31 to +31)
 * @param b Blue shift (-31 to +31)
 *
 * @note Values are clamped to the valid range. Ends a running tint fade.
 */
void NGLightingSetTint(NGLightingLayerHandle handle, s8 r, s8 g, s8 b);

/**
 * Set brightness multiplier for a layer. Ends a running brightness fade.
 *
 * @param handle Layer handle
 * @param brightness Brightness scale (FIX(0.0)=black, FIX(1.0)=normal,
 *                   FIX(2.0)=overbright)
 */
void NGLightingSetBrightness(NGLightingLayerHandle handle, fixed brightness);

/**
 * Set saturation multiplier for a layer.
 *
 * @param handle Layer handle
 * @param saturation Saturation scale (FIX(0.0)=grayscale, FIX(1.0)=normal)
 */
void NGLightingSetSaturation(NGLightingLayerHandle handle, fixed saturation);

/**
 * Set automatic expiration for a layer.
 *
 * @param handle Layer handle
 * @param frames Duration in frames (0 = permanent, never expires)
 */
void NGLightingSetDuration(NGLightingLayerHandle handle, u16 frames);

/**
 * Set blend mode for a layer.
 *
 * @param handle Layer handle
 * @param mode Blend mode (NG_LIGHTING_BLEND_NORMAL or NG_LIGHTING_BLEND_ADDITIVE)
 */
void NGLightingSetBlendMode(NGLightingLayerHandle handle, NGLightingBlendMode mode);
/** @} */

/** @name Convenience Functions */
/** @{ */

/**
 * Create a flash effect.
 *
 * Creates a high-priority additive layer that auto-expires. Perfect for
 * explosions, lightning strikes, damage feedback, etc.
 *
 * @param r Red tint (-31 to +31, typically positive for flashes)
 * @param g Green tint (-31 to +31)
 * @param b Blue tint (-31 to +31)
 * @param duration Flash duration in frames
 * @return Layer handle (can be ignored for fire-and-forget usage)
 */
NGLightingLayerHandle NGLightingFlash(s8 r, s8 g, s8 b, u16 duration);

/**
 * Apply a preset lighting configuration.
 *
 * Creates a layer at AMBIENT priority with the preset's settings.
 *
 * @param preset Preset to apply
 * @return Layer handle for later removal
 */
NGLightingLayerHandle NGLightingApplyPreset(NGLightingPreset preset);

/**
 * Animate a layer's brightness over time.
 *
 * The layer will smoothly transition from its current brightness to
 * the target over the specified duration.
 *
 * @param handle Layer handle
 * @param target Target brightness (fixed-point)
 * @param frames Animation duration in frames
 */
void NGLightingFadeBrightness(NGLightingLayerHandle handle, fixed target, u16 frames);

/**
 * Animate a layer's tint over time.
 *
 * @param handle Layer handle
 * @param r Target red tint
 * @param g Target green tint
 * @param b Target blue tint
 * @param frames Animation duration in frames
 */
void NGLightingFadeTint(NGLightingLayerHandle handle, s8 r, s8 g, s8 b, u16 frames);
/** @} */

/** @name Update */
/** @{ */

/**
 * Update the lighting system.
 *
 * Called automatically by NGEngineFrameEnd(). Handles:
 * - Ticking layer durations and removing expired layers
 * - Processing fade animations, of pre-baked presets too
 * - Queueing the palettes that look different now
 *
 * A fade updates 16 palettes per frame, so its cost is limited: with more, they
 * take turns.
 */
void NGLightingUpdate(void);

/**
 * Adjust colors that are in no palette as the layers adjust the palettes: for a raster
 * effect of your own, for example. Pre-baked presets have no influence.
 *
 * @param out    Where they go, may be the same array
 * @param colors The colors
 * @param count  How many
 */
void NGLightingAdjustColors(NGColor *out, const NGColor *colors, u16 count);

/**
 * Write all palettes again. Only needed after something else has written to
 * palette RAM (through NGPalGetPtr(), for example).
 */
void NGLightingInvalidate(void);
/** @} */

/** @name State Queries */
/** @{ */

/**
 * Check if any lighting effects are currently active.
 *
 * @return 1 if at least one layer is active, 0 otherwise
 */
u8 NGLightingIsActive(void);

/**
 * Check if lighting is currently animating (fading).
 *
 * @return 1 if any layer has an active fade animation, 0 otherwise
 */
u8 NGLightingIsAnimating(void);
/** @} */

/** @name Pre-baked Preset Setup */
/** @{ */

/**
 * Metadata for a pre-baked lighting preset (generated by progear_assets.py).
 */
typedef struct NGLightingPresetInfo {
    const char *name; /**< Preset name */
    u8 fade_steps;    /**< Number of pre-baked fade steps */
    u8 palette_count; /**< Number of palettes affected by this preset */
} NGLightingPresetInfo;

/**
 * Function pointer type for applying pre-baked palette step.
 */
typedef void (*NGLightingApplyStepFn)(u8 preset_id, u8 step);

/**
 * Function pointer type for getting preset info.
 */
typedef const NGLightingPresetInfo *(*NGLightingGetInfoFn)(u8 preset_id);

/**
 * Register pre-baked preset functions.
 *
 * Called automatically by NGLightingInit() via NGLightingInitPresets().
 * Games with lighting_presets in assets.yaml provide a strong NGLightingInitPresets()
 * that overrides the SDK's weak default.
 */
void NGLightingRegisterPrebaked(NGLightingApplyStepFn apply_fn, NGLightingGetInfoFn info_fn);

/**
 * Initialize pre-baked lighting presets.
 *
 * Called automatically by NGLightingInit(). Games with lighting_presets
 * defined in assets.yaml provide a strong symbol that overrides this weak default.
 */
void NGLightingInitPresets(void);
/** @} */

/** @name Pre-baked Presets
 *
 *  Pre-baked presets are defined in assets.yaml under lighting_presets.
 *  The asset compiler generates interpolated palette variants at build time,
 *  so runtime only needs to copy data - no math required.
 *
 *  Design constraint: presets fade from/to baseline palettes only.
 *  To transition between presets (e.g., night → sunset):
 *  1. Pop the current preset (fades back to baseline)
 *  2. Push the new preset (fades from baseline)
 *
 *  Usage:
 *  ```c
 *  // Push night preset with 2-second fade
 *  NGLightingLayerHandle night = NGLightingPushPreset(NG_LIGHTING_PREBAKED_NIGHT, 120);
 *
 *  // NGLightingUpdate() advances the fade
 *
 *  // Later: pop with fade-out
 *  NGLightingPopPreset(night, 60);
 *
 *  // Instant apply (no fade) - pass 0 for frames
 *  NGLightingLayerHandle dim = NGLightingPushPreset(NG_LIGHTING_PREBAKED_MENU_DIM, 0);
 *  ```
 */
/** @{ */

/**
 * Push a pre-baked lighting preset with optional fade-in animation.
 *
 * Backs up current palette state and applies the preset. If fade_frames > 0,
 * the transition animates through pre-computed interpolation steps.
 *
 * @param preset_id Preset index (NG_LIGHTING_PREBAKED_*)
 * @param fade_frames Fade duration (0 = instant apply)
 * @return Layer handle for later pop, or NG_LIGHTING_INVALID on error
 */
NGLightingLayerHandle NGLightingPushPreset(u8 preset_id, u16 fade_frames);

/**
 * Pop a pre-baked preset with optional fade-out animation.
 *
 * Fades back to the baseline palettes that were saved when the preset was pushed.
 * If fade_frames > 0, animates through steps in reverse.
 *
 * @param handle Layer handle from NGLightingPushPreset()
 * @param fade_frames Fade duration (0 = instant restore)
 */
void NGLightingPopPreset(NGLightingLayerHandle handle, u16 fade_frames);

/**
 * Same as NGLightingIsPrebakedFading(). NGLightingUpdate() advances the fade.
 *
 * @return 1 if fade is still active, 0 if complete or not running
 */
u8 NGLightingUpdatePrebakedFade(void);

/**
 * Check if a pre-baked fade animation is currently running.
 *
 * @return 1 if fading, 0 otherwise
 */
u8 NGLightingIsPrebakedFading(void);

/**
 * Get the currently active pre-baked preset.
 *
 * @return Preset ID, or 0xFF if no preset is active
 */
u8 NGLightingGetActivePreset(void);
/** @} */

/** @} */ /* end of lighting group */

#endif /* NG_LIGHTING_H */
