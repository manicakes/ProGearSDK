/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file debug.h
 * @brief Development-time diagnostics: frame budget and sprite budget.
 *
 * The NeoGeo gives no feedback when you overrun. A frame that takes too long
 * simply drops; sprites past the hardware's per-scanline limit simply vanish,
 * highest-numbered first, which in practice means the UI. Both failures look
 * like "something is wrong with the graphics" long after the cause.
 *
 * This module measures both, cheaply enough to leave on during development:
 *
 *  - **Frame budget** is read from the LSPC raster counter, so it measures
 *    real elapsed scanlines rather than estimating from instruction counts.
 *    A frame is 264 scanlines; if the work between one VBlank and the next
 *    exceeds that, the frame is late.
 *
 *  - **VBlank** is where the engine uploads what changed. NGDebugVBlankLines() tells
 *    how far that got. Past NG_DEBUG_VBLANK_LINES it shows as torn sprites at the top.
 *
 *  - **Zones** divide the frame further: put NGProfileBegin() and NGProfileEnd()
 *    around a part of the game, and NGDebugDrawProfile() lists what each takes.
 *
 *  - **Sprite budget** is computed from the graphics the SDK is about to
 *    draw, using a difference array, so the cost is proportional to the
 *    number of graphics rather than to scanlines times sprites.
 *
 * Everything here is inert until NGDebugSetEnabled(1), and the HUD is drawn
 * only when you ask for it, so shipping code can leave the calls in place.
 */

#ifndef NG_DEBUG_H
#define NG_DEBUG_H

#include <ng_types.h>
#include <actor.h>

/**
 * @defgroup debug Debug
 * @ingroup sdk
 * @brief Frame-budget and sprite-budget diagnostics.
 * @{
 */

/** Scanlines in one NeoGeo frame, including blanking. */
#define NG_DEBUG_FRAME_LINES 264

/** Sprites the hardware can draw on a single scanline before dropping them. */
#define NG_DEBUG_SPRITES_PER_LINE 96

/** Scanlines from the start of VBlank to the first visible line. */
#define NG_DEBUG_VBLANK_LINES 40

/** Zones for NGProfileBegin() */
#define NG_PROFILE_ZONES 8

/** @name Control */
/** @{ */

/**
 * Enable or disable measurement.
 *
 * While disabled the per-frame hooks return immediately, so the cost of
 * leaving instrumentation in a release build is one test per frame.
 *
 * @param enabled 1 to measure, 0 to stop
 */
#ifdef NG_DEBUG_DISABLE

static inline void NGDebugSetEnabled(u8 enabled) {
    (void)enabled;
}
static inline u8 NGDebugIsEnabled(void) {
    return 0;
}
static inline u16 NGDebugFrameLines(void) {
    return 0;
}
static inline u16 NGDebugPeakFrameLines(void) {
    return 0;
}
static inline u8 NGDebugFrameOverran(void) {
    return 0;
}
static inline u16 NGDebugOverrunCount(void) {
    return 0;
}
static inline u16 NGDebugPeakSpritesPerLine(void) {
    return 0;
}
static inline u16 NGDebugPeakSpriteLine(void) {
    return 0;
}
static inline u8 NGDebugSpritesOverBudget(void) {
    return 0;
}
static inline void NGDebugDrawBoxes(NGActorHandle actor, u8 kinds) {
    (void)actor;
    (void)kinds;
}
static inline void NGDebugClearBoxes(void) {}
static inline void NGDebugSetBoxPalette(u8 kind, u8 palette) {
    (void)kind;
    (void)palette;
}
static inline void NGDebugResetPeaks(void) {}
static inline void NGDebugDrawHUD(u8 row) {
    (void)row;
}
static inline u16 NGDebugVBlankLines(void) {
    return 0;
}
static inline void NGProfileBegin(u8 zone, const char *name) {
    (void)zone;
    (void)name;
}
static inline void NGProfileEnd(u8 zone) {
    (void)zone;
}
static inline u16 NGProfileGetLines(u8 zone) {
    (void)zone;
    return 0;
}
static inline void NGDebugDrawProfile(u8 row) {
    (void)row;
}

#else /* !NG_DEBUG_DISABLE */

void NGDebugSetEnabled(u8 enabled);

/**
 * @return 1 if measurement is enabled.
 */
u8 NGDebugIsEnabled(void);
/** @} */

/** @name Frame Budget */
/** @{ */

/**
 * Scanlines consumed by the last completed frame.
 *
 * Measured from the top of the frame to the end of the game's update. Compare
 * against NG_DEBUG_FRAME_LINES: above that, the frame overran and the game is no
 * longer running at full rate. A frame that takes several VBlank periods reads
 * its full length, up to 999.
 *
 * @return Scanlines, or 0 if measurement is disabled
 */
u16 NGDebugFrameLines(void);

/**
 * Worst frame seen since the last NGDebugResetPeaks().
 *
 * The peak is what matters - a game that averages comfortably but spikes over
 * budget when six enemies attack at once still stutters at exactly the moment
 * the player cares about.
 *
 * @return Scanlines
 */
u16 NGDebugPeakFrameLines(void);

/**
 * Did the last frame miss its VBlank?
 *
 * With a frame interval of 2 (see NGEngineSetFrameInterval()) a frame has two
 * VBlank periods to finish in, and only missing the second one counts.
 *
 * @return 1 if the last frame ran past its VBlank
 */
u8 NGDebugFrameOverran(void);

/**
 * Number of late frames since the last NGDebugResetPeaks().
 *
 * @return Overrun count
 */
u16 NGDebugOverrunCount(void);
/** @} */

/** @name Zones */
/** @{ */

/**
 * Start to measure a part of the frame.
 *
 * Several stretches of a frame can share a zone, and zones can contain others.
 *
 * ```c
 * NGProfileBegin(0, "ENEMIES");
 * update_enemies();
 * NGProfileEnd(0);
 * ```
 *
 * @param zone 0 to NG_PROFILE_ZONES - 1
 * @param name For NGDebugDrawProfile(), up to 8 letters
 */
void NGProfileBegin(u8 zone, const char *name);

/** Stop to measure. */
void NGProfileEnd(u8 zone);

/** @return Scanlines that a zone took in the last complete frame */
u16 NGProfileGetLines(u8 zone);

/** @return Scanlines of VBlank that had passed when the last upload was done */
u16 NGDebugVBlankLines(void);
/** @} */

/** @name Sprite Budget */
/** @{ */

/**
 * Greatest number of sprites on any single scanline in the last frame.
 *
 * Above NG_DEBUG_SPRITES_PER_LINE the hardware drops the excess, starting
 * with the highest-numbered sprites - which is where the UI pool lives, so
 * the visible symptom is usually a menu or HUD with holes in it rather than
 * anything near the actual cause.
 *
 * @return Peak sprite count on one scanline
 */
u16 NGDebugPeakSpritesPerLine(void);

/**
 * Scanline where the sprite peak occurred, useful for working out which
 * layers are stacking up.
 *
 * @return Screen Y of the busiest scanline
 */
u16 NGDebugPeakSpriteLine(void);

/**
 * @return 1 if the last frame exceeded the per-scanline sprite limit.
 */
u8 NGDebugSpritesOverBudget(void);
/** @} */

/** @name Box Overlay */
/** @{ */

/**
 * Draw the outline of an actor's collision boxes for the current frame.
 *
 * Combat cannot be tuned by reading YAML - "does this punch actually reach?"
 * and "why did that parry whiff?" are questions about geometry you have to
 * see. This draws each matching box as an outline on the fix layer.
 *
 * Deliberately drawn on the fix layer rather than with sprites: an overlay
 * that consumed sprites would distort the sprite budget this same module
 * exists to measure, and could itself push a busy scene over the
 * per-scanline limit. The cost is granularity - the fix layer is an 8x8 grid,
 * so outlines snap outward to the nearest cell. Good enough to see reach and
 * timing; not a substitute for the exact numbers, which come from the asset.
 *
 * Call NGDebugClearBoxes() once before drawing the frame's boxes.
 *
 * @param actor Actor whose boxes to draw
 * @param kinds One or more NGBoxKind values, OR-ed together
 */
void NGDebugDrawBoxes(NGActorHandle actor, u8 kinds);

/**
 * Erase the outlines drawn by the previous NGDebugDrawBoxes() calls.
 *
 * Only the cells actually written are cleared, so surrounding text and HUD
 * output are left intact.
 */
void NGDebugClearBoxes(void);

/**
 * Set the fix-layer palette used for one box kind.
 *
 * Defaults to palette 0 for every kind, which is the text palette and so is
 * always legible without depending on any particular asset. Give each kind
 * its own colour when you have palettes to spare - telling a hitbox from a
 * hurtbox at a glance is most of the value.
 *
 * @param kind One NGBoxKind value
 * @param palette Fix-layer palette index (0-15)
 */
void NGDebugSetBoxPalette(u8 kind, u8 palette);
/** @} */

/** @name Reporting */
/** @{ */

/**
 * Clear the recorded peaks.
 *
 * Call when entering a new scene, or after a deliberate spike, so one bad
 * frame during loading does not mask the rest of the session.
 */
void NGDebugResetPeaks(void);

/**
 * Draw a one-line summary on the fix layer.
 *
 * Shows frame scanlines (current and peak) and peak sprites per scanline,
 * with a marker when either is over budget. Uses the fix layer, so it costs
 * no sprites and cannot itself perturb the sprite budget it is reporting.
 *
 * @param row Fix-layer row to draw on (0-31)
 */
void NGDebugDrawHUD(u8 row);

/**
 * List where the time of a frame goes, on the fix layer.
 *
 * One row for the upload in VBlank, the game, the engine, and each zone in use: the
 * average over 16 frames in scanlines, and the longest frame of those. Call this once per
 * frame: the first call writes the whole list, each further one the next line of it.
 *
 * @param row First fix-layer row
 */
void NGDebugDrawProfile(u8 row);

#endif /* NG_DEBUG_DISABLE */
/** @} */

/** @} */ /* end of debug group */

#endif /* NG_DEBUG_H */
