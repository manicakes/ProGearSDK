/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file screen.h
 * @brief Game screen / mode switching with automatic resource cleanup.
 *
 * An NGScreen is a self-contained screen or mode of the game (title screen,
 * stage, bonus round, game-over). Exactly one screen runs at a time. Each
 * screen provides an init/update/cleanup triple; the update function returns
 * the id of the next screen to switch to, or NG_SCREEN_ID_NONE to keep running.
 *
 * By default (NGScreenSetAutoCleanup(1)), transitioning between screens runs
 * the outgoing screen's cleanup callback and then automatically resets the
 * scene, lighting, fix layer, queued palettes, camera, active menu, pause
 * state, raster lists, the built-in physics world and ng_arena_state so screens
 * never leak sprites or stale state. Interrupt handlers go back to what they
 * were when NGScreenStart() was called: a handler the game set before that stays,
 * and one that a screen set ends with it. Sound plays on: stop it in the cleanup
 * callback if it should end.
 */

#ifndef NG_SCREEN_H
#define NG_SCREEN_H

#include <ng_types.h>

/**
 * @defgroup screen Screen System
 * @ingroup sdk
 * @brief Switching between self-contained game screens and modes.
 * @{
 */

/** @name Constants */
/** @{ */

/** No screen / stay on the current screen (returned by an update function). */
#define NG_SCREEN_ID_NONE 0

/** Maximum number of distinct screens that can be registered. */
#define NG_SCREEN_MAX 16
/** @} */

/** @name Callback Types */
/** @{ */

/** Called once when a screen becomes active. */
typedef void (*NGScreenInitFn)(void);

/**
 * Called once per frame while a screen is active.
 * @return NG_SCREEN_ID_NONE to keep running, or the id of the next screen.
 */
typedef u8 (*NGScreenUpdateFn)(void);

/** Called once when leaving a screen, before the next screen's init runs (may be NULL). */
typedef void (*NGScreenCleanupFn)(void);
/** @} */

/** @name Registration */
/** @{ */

/**
 * Register a screen.
 * @param id      Screen id (1..NG_SCREEN_MAX-1; 0 is reserved for NG_SCREEN_ID_NONE)
 * @param name    Display name, or NULL
 * @param init    Init function (required)
 * @param update  Update function, or NULL for a screen that never changes
 * @param cleanup Cleanup function, or NULL if none needed
 */
void NGScreenRegister(u8 id, const char *name, NGScreenInitFn init, NGScreenUpdateFn update,
                      NGScreenCleanupFn cleanup);
/** @} */

/** @name Enumeration */
/** @{ */

/** Display name of a registered screen, or NULL if unregistered. */
const char *NGScreenGetName(u8 id);

/** Number of registered screens. */
u8 NGScreenCount(void);

/** Screen id at registration index (0..NGScreenCount()-1). */
u8 NGScreenIdAt(u8 index);
/** @} */

/** @name Lifecycle */
/** @{ */

/**
 * Enable or disable automatic scene/fix/lighting/camera cleanup on screen changes.
 * Enabled by default (1).
 * @param enabled 1 to auto-clean on transitions, 0 for manual cleanup
 */
void NGScreenSetAutoCleanup(u8 enabled);

/**
 * Start the given screen. Call once at startup after registering screens.
 * @param id Screen id to start
 */
void NGScreenStart(u8 id);

/**
 * Advance the current screen by one frame and handle transitions.
 */
void NGScreenUpdate(void);

/**
 * Get the id of the currently running screen.
 * @return Current screen id, or NG_SCREEN_ID_NONE if not started
 */
u8 NGScreenGetCurrent(void);
/** @} */

/** @} */ /* end of screen group */

#endif /* NG_SCREEN_H */
