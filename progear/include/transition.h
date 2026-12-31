/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file transition.h
 * @brief Covers the screen with a color, tile by tile, and shows it again.
 *
 * A wipe says which part of the screen goes first, and the tiles how each part goes: with
 * more and more dots, diamonds that grow, or holes with a glowing edge. Any wipe works with any
 * tiles, any color and any speed.
 *
 * ```c
 * static const NGTransition out = {.wipe = &NGWipe_circle_in, .frames = 40};
 * static const NGTransition in = {.wipe = &NGWipe_circle_out, .frames = 40};
 *
 * NGCameraWorldToScreen(hero_x, hero_y, &x, &y);
 * NGTransitionSetFocus(x, y);          // The circle closes around the hero
 * NGTransitionCover(&out);
 * ...
 * if (NGTransitionIsCovered()) {       // Every frame. Nobody sees what happens now
 *     load_next_room();
 *     NGTransitionReveal(&in);
 * }
 * ```
 *
 * It goes on by itself in NGEngineFrameEnd(). All of it is on the fix layer, so it needs no
 * sprites. What the game has there is covered and shown together with the picture, and can be
 * drawn at any time: until the end of the transition it goes to a hidden copy of the layer.
 * Changes of the screen (screen.h) do not remove the cover.
 *
 * A frame of it takes 25 to 65 lines. A cover begins 4 frames after the call, because the copy
 * is made first.
 *
 * What the game draws where the picture is open already appears within two frames, every other
 * column first. For a large box that is a flicker, so open it after NGTransitionIsRunning().
 */

#ifndef NG_TRANSITION_H
#define NG_TRANSITION_H

#include <ng_types.h>
#include <ng_color.h>

/**
 * @defgroup transition Transitions
 * @ingroup sdk
 * @brief Covering the screen in style, and showing it again.
 * @{
 */

/** @name Wipes: what goes first */
/** @{ */

/**
 * The order in which tiles change, for NGTransitionCover() and NGTransitionReveal() alike.
 *
 * A tile's place in it is map[x * step_x + y * step_y], from 0 to 127. For a wipe around the
 * focus, x and y count from there and can be negative.
 */
typedef struct {
    const u8 *map;
    s8 step_x;
    s8 step_y;
    u8 around;   /**< Around NGTransitionSetFocus() */
    u8 reversed; /**< The highest place first */
    u8 last;     /**< Highest place on the screen. 0 = look at its corners and the focus */
} NGWipe;

extern const NGWipe NGWipe_everywhere;  /**< All at once */
extern const NGWipe NGWipe_right;       /**< From left to right */
extern const NGWipe NGWipe_left;        /**< From right to left */
extern const NGWipe NGWipe_down;        /**< From top to bottom */
extern const NGWipe NGWipe_up;          /**< From bottom to top */
extern const NGWipe NGWipe_diagonal;    /**< From the top left corner on */
extern const NGWipe NGWipe_blinds;      /**< From left to right in each of 5 parts */
extern const NGWipe NGWipe_curtain_in;  /**< From both sides to the focus */
extern const NGWipe NGWipe_curtain_out; /**< From the focus to both sides */
extern const NGWipe NGWipe_box_in;      /**< A box closes around the focus */
extern const NGWipe NGWipe_box_out;     /**< A box opens at the focus */
extern const NGWipe NGWipe_circle_in;   /**< A circle closes around the focus */
extern const NGWipe NGWipe_circle_out;  /**< A circle opens at the focus */
extern const NGWipe NGWipe_clock;       /**< Clockwise around the focus */
extern const NGWipe NGWipe_patches;     /**< Some places first, which spread until they meet */
extern const NGWipe NGWipe_scattered;   /**< Tiles in no order */
/** @} */

/** @name Tiles: how each part goes */
/** @{ */

/** The engine's own art, see progear/assets/assets.yaml */
#define NG_WIPE_TILES 0x464

/**
 * Tiles from clear to covered. They are in the S-ROM one step after the other, each with all of
 * its tiles from left to right, top to bottom. The colors are 8 for the cover, 9 to 11 for the
 * glow at its edge. Own ones come from fix_tiles in assets.yaml, with `indexed: true`.
 */
typedef struct {
    u16 tile;  /**< First tile. It is clear */
    u8 size;   /**< The pattern repeats every 1, 2 or 4 tiles */
    u8 steps;  /**< Steps after the first */
    u8 joined; /**< For a size of 2: the four tiles are one shape and change together */
} NGWipeTiles;

extern const NGWipeTiles NGWipeTiles_dots;     /**< More and more dots, like a fade */
extern const NGWipeTiles NGWipeTiles_diamonds; /**< A diamond grows in every 16x16 pixels */
extern const NGWipeTiles NGWipeTiles_burn;     /**< Holes with a glowing edge grow and meet */
/** @} */

/** @name Transitions */
/** @{ */

/** What is left out is 0, and that is a plain black one */
typedef struct {
    const NGWipe *wipe;       /**< NULL = everywhere at once */
    const NGWipeTiles *tiles; /**< NULL = dots */
    u8 frames;                /**< Until all is covered or shown. 0 = at once */
    u8 tile_frames;           /**< Of these, what a single tile takes: few for a hard edge, as many
                                   as `frames` for the whole screen at once. 0 = a third */
    NGColor color;            /**< Of the cover */
    NGColor edge;             /**< Glow of NGWipeTiles_burn, in its middle: orange for a fire */
    u8 palette;               /**< The fix palette (0-15) whose colors 8 to 11 are set to these */
} NGTransition;

/**
 * Where a wipe closes or opens. It counts from the next transition on, and stays there.
 * Without it, that is the middle of the screen.
 * @param x On the screen (0-319), see NGCameraWorldToScreen()
 * @param y On the screen (0-223)
 */
void NGTransitionSetFocus(s16 x, s16 y);

/** Cover the screen. It stays covered until NGTransitionReveal(). */
void NGTransitionCover(const NGTransition *t);

/** Show the screen again. If it is not covered, it is at once, for the start of a game. */
void NGTransitionReveal(const NGTransition *t);

/** @return 1 while a transition is on its way */
u8 NGTransitionIsRunning(void);

/** @return 1 if the screen is covered: the time to change everything under it */
u8 NGTransitionIsCovered(void);
/** @} */

/** @} */ /* end of transition group */

#endif /* NG_TRANSITION_H */
