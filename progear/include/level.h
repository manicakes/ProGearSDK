/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file level.h
 * @brief Levels with colors of their own.
 *
 * All sprites of a game share 240 palettes, and one background with hundreds of
 * colors can take half of them. But only one level is on the screen at a time, so
 * each can have them for itself. List what belongs to a level in assets.yaml:
 *
 * ```yaml
 * levels:
 *   street: [houses, train, taxi]
 *   docks: [harbor, crane, taxi]     # Something can be in several levels
 * ```
 *
 * and load its colors before you create the first thing of it:
 *
 * ```c
 * static void docks_init(void) {
 *     NGLevelLoad(NGLEVEL_DOCKS);
 *     harbor = NGParallaxCreate(&NGVisualAsset_harbor, ...);
 * ```
 *
 * That is all. The asset tool shares out the numbers of the palettes, and tells
 * which level has too many. What is in no list, like the player, belongs to the
 * whole game: its colors are always there. A title screen can be a level, too.
 *
 * A debug build (ng_log.h) says so when something appears whose level is not loaded.
 */

#ifndef NG_LEVEL_H
#define NG_LEVEL_H

#include <ng_types.h>
#include <ng_color.h>

/**
 * @defgroup level Levels
 * @ingroup sdk
 * @brief Palettes that levels share.
 * @{
 */

/**
 * Load the colors of a level.
 *
 * Call it when nothing of the level before is on the screen any more: in the init function
 * of a screen (screen.h), or after NGSceneReset(). It writes the palettes in VBlank, so it can
 * take a frame. It does not touch the colors of the whole game, nor palettes from
 * NGPalAlloc(). Loading the same level again undoes what the game did to its colors.
 *
 * The first level is loaded from the start.
 *
 * @param level NGLEVEL_ and the name in assets.yaml. They count from 0 in the order of that
 *              file, up to NGLEVEL_COUNT - 1, so a game can also go through them by number
 */
void NGLevelLoad(u8 level);

/** @return The level that was loaded last */
u8 NGLevelGetCurrent(void);

/** @cond INTERNAL
 * What progear_assets.py generates */

/** Ends the list of levels that an asset belongs to */
#define NG_LEVEL_END 0xFF

typedef struct {
    u8 palette;
    const NGColor *colors;
} NGLevelPalette;

typedef struct {
    const char *name;
    const NGLevelPalette *palettes;
    u16 palette_count;
} NGLevel;

/** Load the palettes of the whole game and of the first level */
void _NGLevelInit(const NGLevelPalette *palettes, u16 palette_count, const NGLevel *levels,
                  u8 level_count);
/** @endcond */

/** @} */ /* end of level group */

#endif /* NG_LEVEL_H */
