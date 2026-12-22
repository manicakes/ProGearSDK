/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file raster.h
 * @brief Raster effects: things that change from line to line.
 *
 * Skies with color gradients, water and heat that wobble, floors that lean into
 * perspective, and bands of shadow. Each effect covers a range of lines. Several
 * can run at the same time, also on the same lines: the engine merges them into
 * one command list (see ng_copper.h) in every NGEngineFrameEnd() in which
 * something has changed.
 *
 * ```c
 * NGRasterInit(&ng_arena_persistent, 300);
 *
 * // Evening sky down to line 120, and water below that
 * NGRasterAddGradient(0, 120, NG_RGB(4, 2, 12), NG_RGB(31, 18, 8));
 * NGRasterAddWave(NGParallaxGetGraphic(sea), 120, 104, 2, 3, 40, 4);
 * NGRasterAddShadow(120, 104);
 * ```
 *
 * ## What it costs
 *
 * Each step of an effect takes about 330 cycles in the interrupt while the picture
 * is drawn. When its values change, as those of a wave do in every frame, writing them
 * takes 150 more, and 230 when lines or effects come and go. That is 12% of the CPU for
 * a wave over 100 lines in steps of 2, and 10% for a gradient over the whole screen,
 * which has 56 steps.
 *
 * The first two writes of a line are done before it begins. Each further one shows
 * about 40 pixels later, so do not put many effects on the same lines. A layer
 * that scrolls endlessly can take two writes.
 *
 * While the game is paused, the effects stay on screen but do not move.
 *
 * Effects belong to a scene. NGSceneReset() and screen changes remove them. Do not
 * use lists of your own (NGCopperCommit()) at the same time.
 */

#ifndef NG_RASTER_H
#define NG_RASTER_H

#include <ng_types.h>
#include <ng_math.h>
#include <ng_arena.h>
#include <ng_color.h>
#include <graphic.h>

/**
 * @defgroup raster Raster Effects
 * @ingroup sdk
 * @brief Effects that change from line to line.
 * @{
 */

/** Most effects at a time */
#define NG_RASTER_MAX 8

/** Generational handle to an effect */
typedef NGHandle NGRasterHandle;

/** What the functions that add an effect return when there is no room */
#define NG_RASTER_INVALID NG_INVALID_HANDLE

/** @name Setup */
/** @{ */

/**
 * Give the effects memory for their command lists. Call this once per scene.
 *
 * @param arena    Where to take it from: 16 bytes per command
 * @param commands Most commands for one picture: one per step of each effect, or two
 *                 for layers that scroll endlessly. When they run out, the effects
 *                 end further up
 * @return 1, or 0 if the arena is full
 */
u8 NGRasterInit(NGArena *arena, u16 commands);

/** Remove all effects. */
void NGRasterClear(void);
/** @} */

/** @name Colors */
/** @{ */

/**
 * Blend the backdrop from one color to another.
 *
 * Below the range, the backdrop has the color that it had when you called this.
 *
 * @param first  First line on screen. It may be above the screen
 * @param lines  Height
 * @param top    Color of the first line
 * @param bottom Color of the last line
 */
NGRasterHandle NGRasterAddGradient(s16 first, u16 lines, NGColor top, NGColor bottom);

/**
 * Change the backdrop every few lines.
 *
 * @param first  First line on screen
 * @param step   Lines for each color
 * @param colors Colors from top to bottom. The array has to stay in place
 * @param count  How many
 */
NGRasterHandle NGRasterAddBackdrop(s16 first, u8 step, const NGColor *colors, u8 count);

/**
 * Change one color of a palette every few lines: more colors for a large picture,
 * for example, or water that gets darker further down.
 *
 * Lighting does not reach these colors by itself: call NGRasterSetLit(), or leave the
 * palette out with NGLightingExcludePalette() if you use both.
 *
 * @param palette Palette
 * @param index   Color in it (1-15)
 * @param first   First line on screen
 * @param step    Lines for each color
 * @param colors  Colors from top to bottom. The array has to stay in place
 * @param count   How many
 */
NGRasterHandle NGRasterAddColors(u8 palette, u8 index, s16 first, u8 step, const NGColor *colors,
                                 u8 count);

/** Darken a range of lines: water, the shadow of a cloud, a panel behind text. */
NGRasterHandle NGRasterAddShadow(s16 first, u16 lines);

/**
 * Show a range of lines with the colors of palette bank 1. Fill that before with
 * NGPalSetBank(1) and the NGPal functions, as long as nothing is on screen.
 */
NGRasterHandle NGRasterAddPalBank(s16 first, u16 lines);

/**
 * Let lighting reach the colors of an effect: they get darker, tinted and flash
 * like the palettes. The effect needs more CPU time in the frames of a fade.
 *
 * Pre-baked presets have no influence, because they know the colors of palettes only.
 *
 * @param effect Effect that changes the backdrop or a color, with at most 64 colors
 * @param lit    1 = with lighting, 0 = the colors as they are (default)
 * @return 1, or 0 if the effect has no colors or too many
 */
u8 NGRasterSetLit(NGRasterHandle effect, u8 lit);
/** @} */

/** @name Line Scrolling */
/** @{ */

/**
 * Let a graphic wobble sideways: water, heat, dreams.
 *
 * @param graphic   Graphic of a layer, tilemap or actor
 * @param first     First line on screen
 * @param lines     Height
 * @param step      Lines that move together. 1 is smoothest, 2 or 4 cost less
 * @param amplitude Largest shift to either side in pixels. For a layer that scrolls
 *                  endlessly not more than 16, or its end shows
 * @param length    Height of a wave in lines
 * @param speed     Lines that the waves move up per frame, times 4. Negative = down
 */
NGRasterHandle NGRasterAddWave(NGGraphic *graphic, s16 first, u16 lines, u8 step, u8 amplitude,
                               u8 length, s8 speed);

/**
 * Lean a graphic: each line is shifted a bit further than the one above.
 *
 * This makes the floor of a fighting game: draw it 512 pixels wide so that its left
 * and right edges fit together, and give it a graphic of that width. It has all
 * positions on screen then. It takes 32 sprites, which not every layer has by
 * default (see NGGraphicSetBands()). In each frame, call NGRasterSetLean() with how far the
 * camera has moved, times the depth of the first and the last line.
 *
 * @param graphic Graphic to lean
 * @param first   First line on screen
 * @param lines   Height
 * @param step    Lines that move together
 */
NGRasterHandle NGRasterAddLean(NGGraphic *graphic, s16 first, u16 lines, u8 step);

/** Set by how many pixels the first and the last line of a lean are shifted. */
void NGRasterSetLean(NGRasterHandle effect, fixed top, fixed bottom);

/**
 * Shift a graphic by your own table.
 *
 * A graphic that is exactly 512 pixels wide is a loop, as with the other effects that
 * move lines: it fills the screen whatever the offsets are. So a sea or a road can scroll
 * without an end, each line at the speed of its distance.
 *
 * @param graphic Graphic to shift
 * @param first   First line on screen
 * @param step    Lines for each entry
 * @param offsets Pixels to shift to the right. The array has to stay in place. Call
 *                NGRasterChanged() after changing it
 * @param count   How many
 */
NGRasterHandle NGRasterAddShift(NGGraphic *graphic, s16 first, u8 step, const s16 *offsets,
                                u8 count);
/** @} */

/** @name Anything Else */
/** @{ */

/**
 * Write your own values to any address in VRAM, for example SCB3 for a road that
 * bends upwards.
 *
 * @param address VRAM address
 * @param first   First line on screen
 * @param step    Lines for each entry
 * @param values  Words to write. The array has to stay in place
 * @param count   How many
 * @param rest    Value on the lines above and below
 */
NGRasterHandle NGRasterAddVram(u16 address, s16 first, u8 step, const u16 *values, u8 count,
                               u16 rest);
/** @} */

/** @name Changing Effects */
/** @{ */

/**
 * Move an effect, for example with the level of the water.
 *
 * @param effect Effect
 * @param first  First line on screen, which may be above or below the screen
 * @param lines  Height. For effects with a table at most what it covers
 */
void NGRasterSetLines(NGRasterHandle effect, s16 first, u16 lines);

/** Tell that the table of an effect has new contents. */
void NGRasterChanged(NGRasterHandle effect);

/** Remove an effect. Do this before you destroy its graphic. */
void NGRasterRemove(NGRasterHandle effect);

/** @return 1 if the commands ran out in the last frame: give NGRasterInit() more */
u8 NGRasterIsFull(void);
/** @} */

/** @} */ /* end of raster group */

#endif /* NG_RASTER_H */
