/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file ng_input.h
 * @brief NeoGeo input handling with ring buffer and fighting-game motion detection.
 *
 * Provides button state polling with edge detection, hold-duration tracking,
 * a 16-frame circular input history buffer for jump/attack buffering, and
 * directional motion recognition (QCF, QCB, DP, HCF, HCB, double-tap dashes).
 *
 * @section inputusage Usage
 * 1. Call NGInputInit() once at startup
 * 2. Call NGInputUpdate() once per frame (after vblank)
 * 3. Use NGInputPressed() / NGInputPressedAny() for edge-triggered actions
 * 4. Use NGInputHeld() / NGInputHeldAny() for continuous input
 * 5. Use NGInputBufferedPress() + NGInputConsumeBuffer() for forgiving action windows
 * 6. Use NGInputCheckMotion() for fighting-game special moves and dashes
 */

#ifndef NG_INPUT_H
#define NG_INPUT_H

#include <ng_types.h>

/**
 * @defgroup input Input Handling
 * @ingroup hal
 * @brief Controller input with edge detection, buffering, and motion recognition.
 * @{
 */

/** @name Button Masks */
/** @{ */

#define NG_BTN_UP     0x0001 /**< D-pad up */
#define NG_BTN_DOWN   0x0002 /**< D-pad down */
#define NG_BTN_LEFT   0x0004 /**< D-pad left */
#define NG_BTN_RIGHT  0x0008 /**< D-pad right */
#define NG_BTN_A      0x0010 /**< A button */
#define NG_BTN_B      0x0020 /**< B button */
#define NG_BTN_C      0x0040 /**< C button */
#define NG_BTN_D      0x0080 /**< D button */
#define NG_BTN_START  0x0100 /**< Start button */
#define NG_BTN_SELECT 0x0200 /**< Select button */

#define NG_BTN_DIR  (NG_BTN_UP | NG_BTN_DOWN | NG_BTN_LEFT | NG_BTN_RIGHT) /**< All directions */
#define NG_BTN_FACE (NG_BTN_A | NG_BTN_B | NG_BTN_C | NG_BTN_D)            /**< All face buttons */
#define NG_BTN_ALL  0x03FF                                                 /**< All buttons */
/** @} */

/** @name System Button Masks */
/** @{ */

#define NG_SYS_COIN1   0x0001 /**< Player 1 coin slot */
#define NG_SYS_COIN2   0x0002 /**< Player 2 coin slot */
#define NG_SYS_SERVICE 0x0004 /**< Service button */
#define NG_SYS_TEST    0x0008 /**< Test button */
#define NG_SYS_ALL     0x000F /**< All system inputs */
/** @} */

/** @name Player Identifiers */
/** @{ */

#define NG_PLAYER_1 0 /**< Player 1 */
#define NG_PLAYER_2 1 /**< Player 2 */
/** @} */

/** @name Input History & Motions */
/** @{ */

/** Number of frames stored in the per-player input ring buffer (power of 2) */
#define NG_INPUT_HISTORY_LEN 16

/** Standard fighting-game directional motions */
typedef enum {
    NG_MOTION_QCF = 0,   /**< Quarter-circle forward: D, DF, F (Hadouken) */
    NG_MOTION_QCB,       /**< Quarter-circle back: D, DB, B (Tatsumaki) */
    NG_MOTION_DP,        /**< Dragon punch: F, D, DF (Shoryuken) */
    NG_MOTION_HCF,       /**< Half-circle forward: B, D, F */
    NG_MOTION_HCB,       /**< Half-circle back: F, D, B */
    NG_MOTION_DASH_FWD,  /**< Double-tap forward: F, neutral, F (triggers on 2nd tap) */
    NG_MOTION_DASH_BACK, /**< Double-tap back: B, neutral, B (triggers on 2nd tap) */
    NG_MOTION_COUNT      /**< Number of built-in motions */
} NGInputMotion;
/** @} */

/** @name System Functions */
/** @{ */

/**
 * Initialize input system and read initial hardware controller state.
 * Call once at startup.
 */
void NGInputInit(void);

/**
 * Reset all software input state, hold timers, and history ring buffers
 * without reading hardware registers.
 */
void NGInputReset(void);

/**
 * Update input state from hardware controller registers.
 * Call once per frame after vblank.
 */
void NGInputUpdate(void);

/**
 * Feed a synthetic frame of button input for one player.
 * Updates edge detection, hold timers, and the 16-frame ring buffer without
 * touching hardware registers. Useful for attract-mode demos, replays, and
 * deterministic testing.
 *
 * @param player Player index (NG_PLAYER_1 or NG_PLAYER_2)
 * @param raw    Button bitmask (combination of NG_BTN_*)
 */
void NGInputInject(u8 player, u16 raw);
/** @} */

/** @name State Queries */
/** @{ */

/**
 * Check if ALL specified buttons are currently held.
 * @param player Player index (NG_PLAYER_1 or NG_PLAYER_2)
 * @param buttons Button mask to check
 * @return Non-zero if ALL specified buttons are held
 */
u8 NGInputHeld(u8 player, u16 buttons);

/**
 * Check if ANY of the specified buttons is currently held.
 * @param player Player index (NG_PLAYER_1 or NG_PLAYER_2)
 * @param buttons Button mask to check
 * @return Non-zero if ANY specified button is held
 */
u8 NGInputHeldAny(u8 player, u16 buttons);

/**
 * Check if ALL specified buttons were just pressed this frame.
 * @param player Player index
 * @param buttons Button mask to check
 * @return Non-zero if ALL specified buttons were just pressed
 */
u8 NGInputPressed(u8 player, u16 buttons);

/**
 * Check if ANY of the specified buttons was just pressed this frame.
 * @param player Player index
 * @param buttons Button mask to check
 * @return Non-zero if ANY specified button was just pressed
 */
u8 NGInputPressedAny(u8 player, u16 buttons);

/**
 * Check if ALL specified buttons were just released this frame.
 * @param player Player index
 * @param buttons Button mask to check
 * @return Non-zero if ALL specified buttons were just released
 */
u8 NGInputReleased(u8 player, u16 buttons);

/**
 * Check if ANY of the specified buttons was just released this frame.
 * @param player Player index
 * @param buttons Button mask to check
 * @return Non-zero if ANY specified button was just released
 */
u8 NGInputReleasedAny(u8 player, u16 buttons);

/**
 * Get raw button state as bitmask.
 * @param player Player index
 * @return Button bitmask
 */
u16 NGInputGetRaw(u8 player);
/** @} */

/** @name Input Buffering & Motion Detection */
/** @{ */

/**
 * Check if button(s) were newly pressed within the last window_frames frames.
 * Ideal for jump buffering and attack cancel windows.
 *
 * @param player        Player index
 * @param button        Button mask to check (all bits in mask pressed on same frame)
 * @param window_frames Lookback window in frames (1 = current frame only, max NG_INPUT_HISTORY_LEN)
 * @return 1 if pressed within the window, 0 otherwise
 */
u8 NGInputBufferedPress(u8 player, u16 button, u8 window_frames);

/**
 * Clear pending buffered press bits for the given button(s) from history.
 * Call after consuming a buffered jump or attack so it cannot fire twice.
 *
 * @param player Player index
 * @param button Button mask to clear from buffered press history
 */
void NGInputConsumeBuffer(u8 player, u16 button);

/**
 * Check if the player completed a directional fighting-game motion within
 * the last window_frames frames.
 *
 * This stays 1 while the motion is within the window, so that the button of a
 * special move may come a few frames later. Call NGInputConsumeMotion() when the
 * move starts, or one motion starts it again and again. Dashes are 1 only in the
 * frame of the second tap.
 *
 * @code
 * if (NGInputPressed(player, NG_BTN_A) && NGInputCheckMotion(player, NG_MOTION_QCF, right, 12)) {
 *     NGInputConsumeMotion(player);
 *     start_fireball();
 * }
 * @endcode
 *
 * @param player        Player index
 * @param motion        Motion to test (NG_MOTION_*)
 * @param facing_right  Non-zero if character faces right, 0 if facing left (mirrors L/R)
 * @param window_frames Lookback window in frames (clamped to NG_INPUT_HISTORY_LEN)
 * @return 1 if motion was completed within the window, 0 otherwise
 */
u8 NGInputCheckMotion(u8 player, NGInputMotion motion, u8 facing_right, u8 window_frames);

/**
 * Forget the directions entered so far, so that they start no other move.
 * Buffered button presses stay.
 *
 * @param player Player index
 */
void NGInputConsumeMotion(u8 player);

/**
 * Read a historical raw button state from the ring buffer.
 *
 * @param player     Player index
 * @param frames_ago Frames back (0 = current frame, up to NG_INPUT_HISTORY_LEN - 1)
 * @return Raw button bitmask from that frame, or 0 if out of recorded range
 */
u16 NGInputGetHistory(u8 player, u8 frames_ago);

/**
 * Clear a player's input history ring buffer.
 * Useful after triggering a special move so the motion cannot re-trigger.
 *
 * @param player Player index
 */
void NGInputClearHistory(u8 player);
/** @} */

/** @name Direction Helpers */
/** @{ */

/**
 * Get horizontal direction.
 * @param player Player index
 * @return -1 (left), 0 (neutral), or +1 (right)
 */
s8 NGInputGetX(u8 player);

/**
 * Get vertical direction.
 * @param player Player index
 * @return -1 (up), 0 (neutral), or +1 (down)
 */
s8 NGInputGetY(u8 player);
/** @} */

/** @name Charge/Hold Duration */
/** @{ */

/**
 * Get frames a button has been held.
 * @param player Player index
 * @param button Single button mask
 * @return Frame count, or 0 if not held
 */
u16 NGInputHeldFrames(u8 player, u16 button);

/**
 * Get how long button was held before release.
 * Only valid on the frame the button was released.
 * @param player Player index
 * @param button Single button mask
 * @return Frame count held, or 0 if not just released
 */
u16 NGInputReleasedFrames(u8 player, u16 button);
/** @} */

/** @name System Input Queries */
/** @{ */

/**
 * Check if system buttons are held.
 * @param buttons System button mask
 * @return Non-zero if held
 */
u8 NGSystemHeld(u16 buttons);

/**
 * Check if system buttons were just pressed.
 * Use for coin insertion detection.
 * @param buttons System button mask
 * @return Non-zero if just pressed
 */
u8 NGSystemPressed(u16 buttons);

/**
 * Check if system buttons were just released.
 * @param buttons System button mask
 * @return Non-zero if just released
 */
u8 NGSystemReleased(u16 buttons);

/**
 * Get raw system input state.
 * @return System input bitmask
 */
u16 NGSystemGetRaw(void);
/** @} */

/** @} */ /* end of input group */

#endif /* NG_INPUT_H */
