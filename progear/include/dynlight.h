/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file dynlight.h
 * @brief 60 FPS palette-space 3D normal-mapped dynamic lighting.
 *
 * Assets compiled with `mode: normal_lit` (diffuse PNG + normal-map PNG) in
 * progear_assets.py cluster pixels in 6D (albedo + surface normal) space into
 * up to 15 palette buckets. At runtime, NGDynLight evaluates Blinn-Phong
 * diffuse + specular shading for up to 8 dynamic 3D point/directional lights
 * across those 15 buckets (~2 scanlines per lit material on 68000) and commits
 * the lit palette atomically via NGPalQueueSet() during VBlank.
 *
 * Result: real-time dynamic torches, fireballs, muzzle flashes, and rim
 * lighting sweeping across pixel-art bevels and spheres at 60 FPS with zero
 * extra sprites.
 */

#ifndef NG_DYNLIGHT_H
#define NG_DYNLIGHT_H

#include <ng_types.h>
#include <ng_math.h>
#include <ng_color.h>
#include <ng_palette.h>

/**
 * @defgroup dynlight Dynamic Normal-Mapped Lighting
 * @ingroup sdk
 * @brief Palette-space 3D Blinn-Phong relighting for normal-mapped assets.
 * @{
 */

/** Maximum simultaneous dynamic lights per world. One that does not reach a thing costs it next to
 * nothing, so the lamps of a whole street can stay where they are */
#define NG_DYNLIGHT_MAX 8

/** Maximum active normal-mapped palette buckets per material (indices 1..15) */
#define NG_DYNLIGHT_BUCKETS 15

/**
 * Single normal-mapped palette bucket generated offline by progear_assets.py.
 */
typedef struct {
    u8 r, g, b;    /**< Base surface albedo in NeoGeo RGB5 (0..31) */
    s8 nx, ny, nz; /**< Unit surface normal in screen space (-127..+127; +Z toward viewer) */
} NGDynLightBucket;

/**
 * Normal-mapped material descriptor emitted by progear_assets.py (`mode: normal_lit`).
 */
typedef struct {
    u8 palette;                                    /**< Target hardware palette index (16..255) */
    u8 bucket_count;                               /**< Active buckets (1..15) */
    u8 specular;                                   /**< Blinn-Phong specular strength (0..31) */
    u8 _pad;                                       /**< Alignment padding */
    NGDynLightBucket buckets[NG_DYNLIGHT_BUCKETS]; /**< Buckets for palette indices 1..15 */
} NGDynLightMaterial;

/**
 * Dynamic 3D light source (point light when radius > 0, directional when radius == 0).
 */
typedef struct {
    s16 x, y, z; /**< Position in pixels (or direction vector when radius == 0) */
    u8 r, g, b;  /**< Light tint/intensity in RGB5 (0..31) */
    u8 active;   /**< 1 = enabled, 0 = disabled */
    u16 radius;  /**< Falloff radius in pixels (0 = infinite directional light) */
    u16 version; /**< Of the world, when this last changed */
} NGDynLight;

/**
 * Patches of light in a row that move together: what falls through the windows of a train that
 * passes, or into its cars from the lamps of a tunnel, or one patch before an open door.
 */
typedef struct {
    s16 x;           /**< Where one of the patches begins, on the line y = 0 */
    u16 every;       /**< Pixels from one patch to the next, or 0 if there is only this one */
    u16 width;       /**< Of a patch, with its edges. 0 = no light */
    u8 edge;         /**< Pixels from dark to bright on both sides */
    s8 lean;         /**< Pixels to the right for every 16 pixels down */
    s16 top, bottom; /**< The light reaches y from top to bottom - 1 */
    u8 r, g, b;      /**< Color, 0..31 */
    s8 from_x, from_y, from_z; /**< Where it comes from, as for a light with radius 0. Only
                                    matters for things with normals */
} NGDynLightBeams;

/**
 * Lighting rig containing ambient light and up to NG_DYNLIGHT_MAX dynamic lights.
 */
typedef struct {
    u8 amb_r, amb_g, amb_b;             /**< Ambient light color in RGB5 (0..31) */
    u8 _pad;                            /**< Alignment padding */
    u16 version;                        /**< Another number after each change by a setter. For
                                             changes without one see NGDynLightWorldChanged() */
    u16 amb_version;                    /**< Version when the ambient light last changed */
    NGDynLight lights[NG_DYNLIGHT_MAX]; /**< Dynamic light slots */
    NGDynLightBeams beams;              /**< See NGDynLightSetBeams() */
    u16 beams_version;                  /**< Another number after each change of the beams */
    u16 beams_look;                     /**< The same, but not if they only move */
    u16 beams_part;                     /**< Internal: of the brightness, for each pixel */
} NGDynLightWorld;

/**
 * Initialize a dynamic lighting world with ambient light and all lights disabled.
 *
 * @param world Target world struct
 * @param amb_r Ambient red (0..31)
 * @param amb_g Ambient green (0..31)
 * @param amb_b Ambient blue (0..31)
 */
void NGDynLightWorldInit(NGDynLightWorld *world, u8 amb_r, u8 amb_g, u8 amb_b);

/**
 * Call this after writing to a world directly. lit.h gives something new light only after a
 * light that reaches it has changed, and the setters keep track of that by themselves.
 */
void NGDynLightWorldChanged(NGDynLightWorld *world);

/**
 * Set ambient illumination color (0..31 per channel).
 */
void NGDynLightSetAmbient(NGDynLightWorld *world, u8 r, u8 g, u8 b);

/** @cond INTERNAL */
u16 _NGDynLightChanged(NGDynLightWorld *world);
/* The colors of a place in a picture (visual.h) in light of a level */
/* What NGDynLightLevelRow() is made of: the light without beams, the step of the beams from 0 to
 * 4 at each point, the light that these steps add, and the sum of two lights */
void _NGDynLightPlainRow(const NGDynLightWorld *world, s16 x, s16 y, s16 step, u8 count,
                         u16 *levels);
void _NGDynLightBeamRow(const NGDynLightWorld *world, s16 x, s16 y, s16 step, u8 count, u8 *steps);
typedef struct {
    u8 at, step;
} _NGBeamChange;
/* The places of a row that have another step than in `steps`, a ring of `size` of which `first`
 * belongs to the first place. Returns how many */
u8 _NGDynLightBeamChanges(const NGDynLightWorld *world, s16 x, s16 y, s16 step, u8 count,
                          const u8 *steps, u8 first, u8 size, _NGBeamChange *out);
void _NGDynLightBeamLevels(const NGDynLightWorld *world, u16 levels[5]);
u16 _NGDynLightAddLevels(u16 a, u16 b);
void _NGDynLightShadePlace(const u8 *colors, u16 level, NGColor out_pal[NG_PAL_SIZE]);
/** @endcond */

/**
 * Configure a dynamic 3D point light in slot index (0..NG_DYNLIGHT_MAX-1).
 *
 * @param world  Lighting world
 * @param index  Light slot (0..NG_DYNLIGHT_MAX-1)
 * @param x      Light X position in pixels
 * @param y      Light Y position in pixels
 * @param z      Light elevation above sprite plane in pixels (e.g. 40..96)
 * @param r      Light red intensity (0..31)
 * @param g      Light green intensity (0..31)
 * @param b      Light blue intensity (0..31)
 * @param radius Falloff radius in pixels (0 = infinite directional light)
 */
static inline void NGDynLightSetPoint(NGDynLightWorld *world, u8 index, s16 x, s16 y, s16 z, u8 r,
                                      u8 g, u8 b, u16 radius) {
    if (!world || index >= NG_DYNLIGHT_MAX)
        return;
    /* Games set most lights in every frame, and few of them have changed */
    NGDynLight *l = &world->lights[index];
    r = (u8)NG_MIN(r, 31);
    g = (u8)NG_MIN(g, 31);
    b = (u8)NG_MIN(b, 31);
    if (l->active && l->x == x && l->y == y && l->z == z && l->r == r && l->g == g && l->b == b &&
        l->radius == radius)
        return;
    l->x = x;
    l->y = y;
    l->z = z;
    l->r = r;
    l->g = g;
    l->b = b;
    l->radius = radius;
    l->active = 1;
    l->version = _NGDynLightChanged(world);
}

/**
 * Enable or disable a light slot without losing its parameters.
 */
void NGDynLightSetEnabled(NGDynLightWorld *world, u8 index, u8 enabled);

/** A light that has a place in a level, for NGDynLightSetLamps() */
typedef struct {
    s16 x, y, z;
    u8 r, g, b;
    s16 radius;
} NGDynLamp;

/**
 * Let the closest lamps of a level shine. A level can have any number of them, sorted by x, and a
 * world only has NG_DYNLIGHT_MAX lights. Call this in every frame. Of lamps that did not change,
 * nothing is lit again.
 *
 * @code
 * static const NGDynLamp lamps[] = {{120, 90, 40, 28, 30, 26, 200}, {360, ...}, {600, ...}, ...};
 * static u8 bright[5] = {16, 16, 16, 16, 16};
 *
 * bright[2] = NGRandRange(0, 16);          // This one is broken
 * NGDynLightSetLamps(&station, 0, 3, lamps, bright, 5, middle_of_the_picture);
 * @endcode
 *
 * @param world  Target world
 * @param first  The first light for this
 * @param slots  So many lights. All that reach into the picture have to find room, or one sees
 *               how they come and go
 * @param lamps  The lamps, from left to right
 * @param bright How bright each one is, from 0 to 16. NULL: all shine
 * @param count  How many lamps
 * @param x      The closest ones to here
 */
void NGDynLightSetLamps(NGDynLightWorld *world, u8 first, u8 slots, const NGDynLamp *lamps,
                        const u8 *bright, u8 count, s16 x);

/**
 * Add patches of light that move, on top of the other lights.
 *
 * They have four steps from dark to bright, so that a palette changes only while an edge
 * passes it, and not in every frame.
 *
 * @code
 * // Lamps of a tunnel shine through windows, one patch every 128 pixels
 * static const NGDynLightBeams lamps = {.every = 128, .width = 56, .edge = 15, .lean = 4,
 *                                       .bottom = 512, .r = 28, .g = 18, .b = 8,
 *                                       .from_x = -40, .from_y = -60, .from_z = 80};
 * NGDynLightSetBeams(&car, &lamps);
 *
 * // Every frame
 * NGDynLightMoveBeams(&car, x -= 8);
 * @endcode
 *
 * @param world Target world
 * @param beams What they look like, copied. NULL for no beams
 */
void NGDynLightSetBeams(NGDynLightWorld *world, const NGDynLightBeams *beams);

/** Move all beams of a world, so that one of them begins at x. */
void NGDynLightMoveBeams(NGDynLightWorld *world, s16 x);

/** How much of the beams falls on a place: 0, 16, 32, 48 or 64 for all of it. */
u8 NGDynLightBeamAt(const NGDynLightWorld *world, s16 x, s16 y);

/**
 * Evaluate Blinn-Phong normal-mapped shading for a material at world/screen
 * center (obj_x, obj_y), writing the resulting 16 NeoGeo colors into out_pal.
 * Pure integer math — host-testable and hardware-independent.
 *
 * @param world   Active lighting rig
 * @param mat     Normal-mapped material descriptor
 * @param obj_x   Lit object center X in pixels
 * @param obj_y   Lit object center Y in pixels
 * @param out_pal Output 16-color NeoGeo palette (entry 0 set to 0x8000 reference)
 */
void NGDynLightComputePalette(const NGDynLightWorld *world, const NGDynLightMaterial *mat,
                              s16 obj_x, s16 obj_y, NGColor out_pal[NG_PAL_SIZE]);

/**
 * Evaluate Blinn-Phong normal-mapped shading with optional H/V sprite mirroring,
 * writing the resulting 16 NeoGeo colors into out_pal.
 * Mirroring negates the light vector's X and/or Y component relative to the
 * object center, matching hardware H/V-flipped sprites without modifying the
 * const ROM material.
 *
 * @param world   Active lighting rig
 * @param mat     Normal-mapped material descriptor
 * @param obj_x   Lit object center X in pixels
 * @param obj_y   Lit object center Y in pixels
 * @param flip_h  Non-zero if the sprite is horizontally flipped
 * @param flip_v  Non-zero if the sprite is vertically flipped
 * @param out_pal Output 16-color NeoGeo palette (entry 0 set to 0x8000 reference)
 */
void NGDynLightComputePaletteFlipped(const NGDynLightWorld *world, const NGDynLightMaterial *mat,
                                     s16 obj_x, s16 obj_y, u8 flip_h, u8 flip_v,
                                     NGColor out_pal[NG_PAL_SIZE]);

/**
 * Evaluate ambient-only shading for a material (zero point-light work).
 * Used as a fast path when a material or tilemap zone is outside all active
 * light radii.
 *
 * @param world   Active lighting rig (reads amb_r, amb_g, amb_b)
 * @param mat     Normal-mapped material descriptor
 * @param out_pal Output 16-color NeoGeo palette (entry 0 set to 0x8000 reference)
 */
void NGDynLightComputeAmbient(const NGDynLightWorld *world, const NGDynLightMaterial *mat,
                              NGColor out_pal[NG_PAL_SIZE]);

/**
 * Pre-quantized material bucket cache for fast multi-zone / multi-column batch
 * evaluation of one NGDynLightMaterial within a frame.
 */
typedef struct {
    u16 nx_i, ny_i, nz_i; /**< Pre-quantized normal LUT indices (0..32) */
    u8 r2, g2, b2, _pad;  /**< Pre-doubled masked albedo ((c & 31) << 1) */
} NGDynLightPrepBucket;

typedef struct {
    u8 bucket_count;
    u8 specular;
    u16 _pad;
    NGDynLightPrepBucket buckets[NG_DYNLIGHT_BUCKETS];
} NGDynLightPrepped;

/**
 * Pre-quantize a material's surface normals once before evaluating many spatial
 * zones or columns in a batch (eliminates redundant per-column normal decoding).
 */
void NGDynLightPrepMaterial(const NGDynLightMaterial *mat, NGDynLightPrepped *out);

/**
 * Evaluate Blinn-Phong shading at (obj_x, obj_y) using a pre-quantized material
 * prepared by NGDynLightPrepMaterial(). Bit-exact to NGDynLightComputePalette().
 */
void NGDynLightComputePrepped(const NGDynLightWorld *world, const NGDynLightPrepped *prep,
                              s16 obj_x, s16 obj_y, NGColor out_pal[NG_PAL_SIZE]);

/**
 * Evaluate Blinn-Phong shading with H/V flip awareness using a pre-quantized
 * material prepared by NGDynLightPrepMaterial(). Bit-exact to
 * NGDynLightComputePaletteFlipped().
 */
void NGDynLightComputePreppedFlipped(const NGDynLightWorld *world, const NGDynLightPrepped *prep,
                                     s16 obj_x, s16 obj_y, u8 flip_h, u8 flip_v,
                                     NGColor out_pal[NG_PAL_SIZE]);

/**
 * Evaluate lighting for a pre-quantized material with H/V flip awareness and
 * queue directly into an explicit hardware palette slot (zero stack copy).
 */
void NGDynLightApplyPreppedFlipped(const NGDynLightWorld *world, const NGDynLightPrepped *prep,
                                   s16 obj_x, s16 obj_y, u8 palette, u8 flip_h, u8 flip_v);

/** @name Flat Surfaces
 * A floor or a wall without relief has the same normal everywhere, so all of its colors
 * get the same light. That takes about a tenth of the time of a normal-mapped palette.
 * NGLitCreateFloor() does it for a whole tilemap. */
/** @{ */

/** Red, green and blue of a light, each 0..31 */
#define NG_DYNLIGHT_LEVEL(r, g, b) ((u16)(((r) << 10) | ((g) << 5) | (b)))

/**
 * The light on a flat surface at a point.
 *
 * What is left of a light is (1 - d^2 / radius^2)^2, with the distance d in the picture:
 * neither the z of the light nor the direction that it comes from matters here. A light
 * reaches at least 33 and at most 720 pixels.
 *
 * Where lights add up to more than 31, all three colors get less, so amber stays amber.
 *
 * @return The light, see NG_DYNLIGHT_LEVEL()
 */
u16 NGDynLightLevelAt(const NGDynLightWorld *world, s16 x, s16 y);

/** Most points in a row */
#define NG_DYNLIGHT_ROW_MAX 32

/**
 * The same for points in a row, each of which takes a fraction of the time.
 *
 * @param world  The lights
 * @param x      The first point
 * @param y      All of them
 * @param step   Pixels from one point to the next, 1..256
 * @param count  Points, up to NG_DYNLIGHT_ROW_MAX
 * @param levels Receives the light at each point
 */
void NGDynLightLevelRow(const NGDynLightWorld *world, s16 x, s16 y, s16 step, u8 count,
                        u16 *levels);

/** Make a material without relief from the colors of any palette. */
void NGDynLightPrepPalette(const NGColor colors[NG_PAL_SIZE], NGDynLightPrepped *out);

/**
 * The colors of a material in an even light. Its normals do not matter.
 *
 * @param prep    From NGDynLightPrepPalette() or NGDynLightPrepMaterial()
 * @param level   The light, see NG_DYNLIGHT_LEVEL()
 * @param out_pal Output 16-color palette (entry 0 set to 0x8000 reference)
 */
void NGDynLightComputeLevel(const NGDynLightPrepped *prep, u16 level, NGColor out_pal[NG_PAL_SIZE]);
/** @} */

/**
 * Fast exact 5-bit NeoGeo RGB5 50/50 blend of two 16-color palettes.
 * Used to synthesize smooth intermediate 16px column lighting palettes between
 * adjacent 3D-evaluated key columns at ~2 scanlines per palette on 68000.
 *
 * @param out_pal Output 16-color palette (entry 0 set to 0x8000 reference)
 * @param pal_a   First source palette
 * @param pal_b   Second source palette
 */
void NGDynLightBlendPal50(NGColor out_pal[NG_PAL_SIZE], const NGColor pal_a[NG_PAL_SIZE],
                          const NGColor pal_b[NG_PAL_SIZE]);

/**
 * Evaluate lighting for a normal-mapped material and queue its palette for
 * atomic VBlank commit via NGPalQueueSet().
 *
 * @param world Active lighting rig
 * @param mat   Normal-mapped material descriptor
 * @param obj_x Lit object center X in pixels
 * @param obj_y Lit object center Y in pixels
 */
void NGDynLightApply(const NGDynLightWorld *world, const NGDynLightMaterial *mat, s16 obj_x,
                     s16 obj_y);

/**
 * Evaluate lighting for a normal-mapped material and queue the result into an
 * explicit hardware palette index (for instanced actors or tilemap lighting zones
 * sharing one const ROM NGDynLightMaterial).
 *
 * @param world   Active lighting rig
 * @param mat     Normal-mapped material descriptor
 * @param obj_x   Lit object center X in pixels
 * @param obj_y   Lit object center Y in pixels
 * @param palette Target hardware palette index (16..255)
 */
void NGDynLightApplyToPalette(const NGDynLightWorld *world, const NGDynLightMaterial *mat,
                              s16 obj_x, s16 obj_y, u8 palette);

/**
 * Evaluate lighting for a normal-mapped material with H/V flip awareness and
 * queue the result into an explicit hardware palette index.
 *
 * @param world   Active lighting rig
 * @param mat     Normal-mapped material descriptor
 * @param obj_x   Lit object center X in pixels
 * @param obj_y   Lit object center Y in pixels
 * @param palette Target hardware palette index (16..255)
 * @param flip_h  Non-zero if the sprite is horizontally flipped
 * @param flip_v  Non-zero if the sprite is vertically flipped
 */
void NGDynLightApplyFlipped(const NGDynLightWorld *world, const NGDynLightMaterial *mat, s16 obj_x,
                            s16 obj_y, u8 palette, u8 flip_h, u8 flip_v);

/** @} */ /* end of dynlight group */

#endif /* NG_DYNLIGHT_H */
