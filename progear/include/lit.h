/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file lit.h
 * @brief Keeps palettes in the light of dynamic lights, in the time that a frame has left.
 *
 * dynlight.h works out what lights do to one palette, and that takes 10 to 40 of a frame's
 * 264 lines, or twice as much with specular light. A scene has more things than there is time for, so something has to decide
 * which of them get new colors now and which ones can wait. This module does: tell it what
 * is lit, and move your lights and actors. NGEngineFrameEnd() does the rest.
 *
 * @code
 * static NGDynLightWorld street;
 *
 * NGDynLightWorldInit(&street, 6, 6, 10);
 * NGDynLightSetPoint(&street, 0, 400, 80, 60, 31, 24, 12, 240); // A lamp
 *
 * NGLitHandle light = NGLitCreate(&street, &hero_material, palette);
 * NGLitFollow(light, hero, 0, -50);        // Lit at the middle of the body
 * NGLitSetPriority(light, NG_LIT_HIGH);    // Twice as often as the others
 *
 * // When a blow lands: white for 3 frames, then the light of the street again
 * NGLitFlash(light, white, 3);
 * @endcode
 *
 * How it uses its time:
 * - Light comes last in a frame, when the engine knows how much time is left until the VBlank,
 *   and how much of the VBlank itself the sprites need.
 * - Things take turns, the ones with a high priority more often.
 * - Nothing is lit again while neither it nor the lights that reach it have changed, nor while
 *   its actor is hidden or far outside the picture.
 * - A game that never has any time left still gives a little now and then, so that no light
 *   ever stands still. See NGLitSetBudget().
 * - What can not wait does not: something new, NGLitRefresh() and NGLitFlash().
 *
 * NGSceneReset() removes everything from here.
 */

#ifndef NG_LIT_H
#define NG_LIT_H

#include <ng_types.h>
#include <ng_color.h>
#include <actor.h>
#include <dynlight.h>
#include <parallax.h>
#include <tilemap.h>

/**
 * @defgroup lit Lit Things
 * @ingroup sdk
 * @brief Decides which palettes follow the dynamic lights in which frame.
 * @{
 */

/** @name Limits */
/** @{ */
#define NG_LIT_MAX       32 /**< Things */
#define NG_LIT_MATERIALS 24 /**< Different materials that they are made of */
#define NG_LIT_SURFACES  3  /**< Floors and pictures */
/** @} */

/** Something that is lit */
typedef NGHandle NGLitHandle;
#define NG_LIT_INVALID NG_INVALID_HANDLE

/** How often it is the turn of something */
typedef enum {
    NG_LIT_HIGH,   /**< Each time around */
    NG_LIT_NORMAL, /**< Every other time */
    NG_LIT_LOW     /**< Every fourth time */
} NGLitPriority;

/** @name Things */
/** @{ */

/**
 * Light a palette, as soon as it has a place: NGLitFollow() or NGLitSetPos().
 *
 * Several things can be made of the same material. They can also share a palette, as
 * long as only one of them is in the picture at a time.
 *
 * @param world    The lights around it, which have to stay where they are in RAM
 * @param material What it is made of
 * @param palette  Hardware palette that gets the colors
 * @return Handle, or NG_LIT_INVALID if there are too many things or materials
 */
NGLitHandle NGLitCreate(const NGDynLightWorld *world, const NGDynLightMaterial *material,
                        u8 palette);

/** Leave the palette as it is from now on. */
void NGLitDestroy(NGLitHandle lit);

/**
 * Follow an actor: its place, its flips and whether it is in the picture.
 *
 * When the actor is destroyed, the light waits until it follows another one.
 *
 * @param lit   Handle
 * @param actor Actor
 * @param dx    Where the light meets it, from its position, for an actor that is not flipped
 * @param dy    The same, down
 */
void NGLitFollow(NGLitHandle lit, NGActorHandle actor, s16 dx, s16 dy);

/** Give it a place in the scene instead, which counts as in the picture. */
void NGLitSetPos(NGLitHandle lit, s16 x, s16 y);

/** Mirror it, if it has a place of its own. */
void NGLitSetFlip(NGLitHandle lit, u8 flip_h, u8 flip_v);

/** What it is made of. The new colors come at once. */
void NGLitSetMaterial(NGLitHandle lit, const NGDynLightMaterial *material);

/**
 * Colors that shine by themselves, such as headlights and embers.
 * @param lit    Handle
 * @param colors So many at the end of the material keep the colors that it gives them
 */
void NGLitSetGlow(NGLitHandle lit, u8 colors);

/** See NGLitPriority. The standard is NG_LIT_NORMAL. */
void NGLitSetPriority(NGLitHandle lit, NGLitPriority priority);

/** Stop lighting it, or go on. */
void NGLitSetActive(NGLitHandle lit, u8 active);

/** Light it in this frame, whatever else there is to do. For a jump to another place. */
void NGLitRefresh(NGLitHandle lit);

/**
 * Show other colors for a moment, such as white after a hit. The light comes back by itself.
 * @param lit    Handle
 * @param colors 16 colors
 * @param frames How long
 */
void NGLitFlash(NGLitHandle lit, const NGColor colors[NG_PAL_SIZE], u8 frames);
/** @} */

/** @name Floors and Pictures */
/** @{ */

/**
 * Light a tilemap as a flat floor, one zone after the other.
 *
 * Give it its zones first, with NGTilemapSetZonePalettes() and maybe
 * NGTilemapSetZoneSplit(). Zones that come into the picture are lit at once, the others
 * follow within some frames. So lights that flicker look better if the floor has lights of
 * its own, which do not.
 *
 * NGLitDestroy(), NGLitSetActive() and NGLitRefresh() work for floors and pictures, too.
 *
 * @param world   The lights
 * @param tilemap Tilemap with zones
 * @param colors  The palette of its tiles
 * @param upper_y Y in the scene at which the light meets the rows above the split
 * @param lower_y The same for the rows below it
 * @return Handle, or NG_LIT_INVALID if there are too many
 */
NGLitHandle NGLitCreateFloor(const NGDynLightWorld *world, NGTilemapHandle tilemap,
                             const NGColor colors[NG_PAL_SIZE], s16 upper_y, s16 lower_y);

/**
 * Light a parallax layer whose picture has `mode: lit` in assets.yaml: a wall, the inside of a
 * train, a floor that is more than one texture.
 *
 * Every column of 16 pixels is lit for itself, in each band of the picture. So a lamp makes a
 * circle on a wall, and a shadow moves over it. New columns are lit at once, the others follow
 * within some frames, and none of them costs anything while its light stays the same.
 *
 * Lights of its world count from where the layer is while the camera is at 0. For a layer that
 * scrolls like the scene these are places in the scene. A wall behind it, which scrolls more
 * slowly, needs a world of its own.
 *
 * The picture is black until its first light. Call this after NGParallaxAddToScene().
 *
 * @param world The lights
 * @param layer Its asset has `mode: lit`
 * @return Handle, or NG_LIT_INVALID if there are too many
 */
NGLitHandle NGLitCreatePicture(const NGDynLightWorld *world, NGParallaxHandle layer);

/** The most light that a floor or picture takes, 0..31, in the same color. Less than 31 keeps
 * its texture visible. */
void NGLitSetBrightest(NGLitHandle surface, u8 level);
/** @} */

/** @name Time */
/** @{ */

/**
 * How much of each frame light may take, in lines. A frame has 264 of them.
 * @param least A game without any time left gives this much on average, and is late now and
 *              then because of it (standard: 16)
 * @param most  Even an empty frame does not give more (standard: 160)
 */
void NGLitSetBudget(u8 least, u8 most);

/**
 * Light everything that the camera shows now, however long it takes. Usually that is a frame or
 * two.
 *
 * Without it a new scene gets its light bit by bit in its first 20 frames. Call this at the end
 * of its init function, when the camera, the actors and the lights are in their places and
 * nothing is on the screen yet.
 */
void NGLitLightAll(void);

/**
 * Work out the colors of everything in another light, out of sight and in the time that frames
 * have left, so that NGLitSwitch() can show all of them at once. For lamps that go out, lightning,
 * or an explosion. Lights that just change spread over some frames, and that looks like a fade.
 *
 * @code
 * static NGDynLightWorld dark;
 * NGDynLightWorldInit(&dark, 4, 4, 8);
 * NGLitPrepare(&hall, &dark);          // About a second before it happens
 *
 * // In every frame, once it is time
 * if (is_time && NGLitSwitch())
 *     is_time = 0;                     // Now hall has the lights of dark
 * @endcode
 *
 * Both have to stay where they are until the switch. What moves in `next` meanwhile counts from the
 * switch on. The colors wait in the second palette bank, so this does not go together with
 * NGPalSetBank(), nor with raster.h.
 *
 * @param world The lights that shine now
 * @param next  Those that will
 */
void NGLitPrepare(NGDynLightWorld *world, const NGDynLightWorld *next);

/**
 * Switch to the light that NGLitPrepare() has worked out: the world gets a copy of the other one,
 * and the next picture shows everything in it.
 *
 * @return 0 if not everything in the picture is prepared yet. Then nothing happens, so ask again
 *         in the next frame
 */
u8 NGLitSwitch(void);

/** Lines that light took in the last frame. */
u16 NGLitGetLines(void);
/** @} */

/** @} */ /* end of lit group */

#endif /* NG_LIT_H */
