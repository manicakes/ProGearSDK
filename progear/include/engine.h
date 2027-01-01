/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file engine.h
 * @brief Application lifecycle and main loop management.
 *
 * The NGEngine module provides convenience functions for managing
 * the game's main loop and initialization. It consolidates the
 * various subsystem init calls and frame timing.
 */

#ifndef NG_ENGINE_H
#define NG_ENGINE_H

#include <ng_types.h>
#include <ui.h>

/**
 * @defgroup engine Engine
 * @ingroup sdk
 * @brief Application lifecycle, initialization, and main loop.
 * @{
 */

/** @name Initialization */
/** @{ */

/**
 * Initialize all engine subsystems.
 * Calls: NGArenaSystemInit, NGPalInitDefault, NGPalInitAssets,
 *        NGFixClearAll, NGSceneInit, NGCameraInit, NGInputInit, NGAudioInit
 * Also sets backdrop color to black.
 *
 * NGPalInitAssets() is called automatically - if the game includes
 * progear_assets.h, its palettes will be loaded; otherwise a weak
 * no-op default is used.
 */
void NGEngineInit(void);

/** The most that NGEngineLimits can ask for */
#define NG_ENGINE_LIMIT 128

/**
 * How many objects the engine has room for. The tables take RAM that is otherwise left to
 * ng_arena_state. Hidden actors count too, like those that wait in a pool.
 */
typedef struct {
    u8 actors;       /**< NG_ACTOR_MAX by default. About 115 bytes each */
    u8 graphics;     /**< NG_GRAPHIC_MAX by default. One for each actor, parallax layer, tile map,
                      sprite text and menu. About 150 bytes each */
    u8 frames_ahead; /**< 1 = work out each frame while the one before still waits for its VBlank.
                          See below. Takes 6660 bytes */
    u8 no_lighting;  /**< 1 = the game uses nothing from lighting.h, which leaves it 3 KB more.
                          dynlight.h and lit.h work, and menus do not dim what is behind them */
} NGEngineLimits;

/**
 * @name Working one frame ahead
 *
 * Without it, everything that happens between two VBlanks has to fit between them. One frame
 * that takes too long, because somebody appears or the camera zooms, is seen as a jerk, even if
 * those around it need half of the time.
 *
 * With NGEngineLimits::frames_ahead, a finished frame waits for its VBlank, whose interrupt
 * uploads it, while the game goes on with the next one. A frame has almost twice as long then,
 * and only the average has to fit. A game needs no other changes, except that:
 * - what a controller does is seen one frame later (17 ms)
 * - code of its own that writes to VRAM without the SDK has to disable interrupts meanwhile, as
 *   it must with raster effects, and what it writes appears one frame before the sprites
 * - what NGVramQTiles() points at has to stay as it is until it is on the screen
 */

/**
 * Like NGEngineInit(), for games that need more or fewer objects.
 * @param limits Limits, up to NG_ENGINE_LIMIT each. A 0 stands for the default
 */
void NGEngineInitWith(const NGEngineLimits *limits);
/** @} */

/** @name Main Loop */
/** @{ */

/**
 * Call at the start of each frame (top of main loop).
 * Waits for VBlank, then uploads what the previous frame queued (palettes and
 * sprites) and draws the active menu (if set). Then resets the frame arena and
 * polls input.
 */
void NGEngineFrameStart(void);

/**
 * Call at the end of each frame (bottom of main loop).
 * Advances lighting and the scene (camera, animation) and queues the changes for
 * the next NGEngineFrameStart(), so they are visible on the following frame.
 */
void NGEngineFrameEnd(void);

/**
 * Set how many VBlanks each frame lasts: 1 for 60 fps (default), 2 for 30 fps.
 *
 * A game that cannot always finish in one VBlank period runs more evenly at a
 * steady 30 fps than when it drops from 60 now and then. A frame that is late
 * for its VBlank waits for the next one and is counted by NGGetLagCount().
 * @param vblanks VBlanks per frame (0 is treated as 1)
 */
void NGEngineSetFrameInterval(u8 vblanks);

/** @return VBlanks per frame */
u8 NGEngineGetFrameInterval(void);

/**
 * How much time does this frame still have? For work that may as well be done one frame later, such
 * as things that roll about in the background. Do not put it off for more than a few frames.
 * @return Lines until the frame has to be finished. A line is 768 cycles. A picture has 264 lines,
 *         and with NGEngineLimits::frames_ahead there can be 528 at the start of a frame
 */
u16 NGEngineLinesLeft(void);
/** @} */

/** @name Pause */
/** @{ */

/**
 * Pause world simulation.
 *
 * Intended for pause menus and cutscenes. While paused the engine:
 *  - stops your own command lists (ng_copper.h) and handlers installed with
 *    NGInterruptSetTimerHandler(). The effects of raster.h stay on screen, but
 *    stand still;
 *  - stops advancing actor animation for world actors and backdrop auto-scroll
 *    drift;
 *  - hides graphics marked NG_PAUSE_HIDE (see NGGraphicSetPauseBehavior),
 *    freeing their sprite budget.
 *
 * Screen-space actors, menu springs, and lighting fades keep running, so a menu
 * can still slide in and dim the scene behind it.
 *
 * Nested calls are not counted: pausing while already paused does nothing.
 */
void NGEnginePause(void);

/**
 * Resume world simulation after NGEnginePause().
 * Re-enables the raster timer only if it was enabled when the pause began, and
 * restores graphics that the pause hid.
 */
void NGEngineResume(void);

/**
 * @return 1 if the engine is paused, 0 otherwise.
 */
u8 NGEngineIsPaused(void);
/** @} */

/** @name Active Menu */
/** @{ */

/**
 * Set the currently active menu for automatic drawing.
 * The engine calls NGMenuDraw() on this menu in NGEngineFrameStart(), during VBlank.
 * @param menu Menu handle, or NULL to disable menu drawing
 */
void NGEngineSetActiveMenu(NGMenuHandle menu);

/**
 * Get the currently active menu.
 * @return Current menu handle, or NULL if none set
 */
NGMenuHandle NGEngineGetActiveMenu(void);
/** @} */

/** @} */ /* end of engine group */

#endif /* NG_ENGINE_H */
