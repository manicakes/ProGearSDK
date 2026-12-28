/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file ng_arcade.h
 * @brief Coins, start buttons, attract mode and soft DIPs, shared with the system ROM.
 *
 * On an arcade cabinet (MVS) the system ROM counts coins, checks credits when a
 * start button is pressed, and switches between the games of a cabinet. It starts
 * main() for the attract mode, and again for the title screen when a coin falls.
 * A game takes part like this:
 *
 * @code
 * int main(void) {
 *     NGEngineInit();
 *     NGArcadeSetCoinSound(NGSFX_COIN);
 *     NGArcadeSetMode(NG_ARCADE_DEMO);
 *     NGArcadeAcceptStart(NG_ARCADE_P1 | NG_ARCADE_P2);
 *
 *     u8 players;
 *     while (!(players = NGArcadeGetStarted())) {
 *         NGEngineFrameStart();
 *         if (NGArcadeIsTitle())
 *             draw_title();        // A coin is in: "PRESS START"
 *         else
 *             draw_demo();
 *         NGCreditsUpdate(&credits);  // "CREDIT 01", see hud.h
 *         NGEngineFrameEnd();
 *     }
 *     play(players);               // Until the game is over
 *     return 0;                    // Back to the system ROM, which saves NG_SAVE_DATA
 * }
 * @endcode
 *
 * On a home console (AES) the same program works: there are no coins, main() is
 * started for the attract mode only, and a start button is always accepted.
 *
 * A program that uses none of this keeps the console to itself, on both systems:
 * it is in NG_ARCADE_GAME mode and accepts no start through the system ROM, so
 * coins stay in the machine as credits. It can read the start button with ng_input.h.
 */

#ifndef NG_ARCADE_H
#define NG_ARCADE_H

#include <ng_types.h>

/**
 * @defgroup arcade Arcade Features
 * @ingroup hal
 * @brief Credits, start buttons, attract mode, soft DIPs.
 * @{
 */

/** @name Attract Mode and Game */
/** @{ */

/** What the program is doing, for the system ROM */
typedef enum {
    NG_ARCADE_DEMO = 1, /**< Attract mode or title: a coin starts main() again for the title */
    NG_ARCADE_GAME = 2, /**< Somebody plays: nothing interrupts the program */
} NGArcadeMode;

/**
 * Tell the system ROM what the program is doing.
 * NG_ARCADE_GAME when main() starts, and as soon as a start is accepted.
 */
void NGArcadeSetMode(NGArcadeMode mode);

/** @return 1 if a coin was inserted and the title screen should show, 0 for the attract mode */
u8 NGArcadeIsTitle(void);

/**
 * The system ROM starts the game by itself if nobody presses start on the title for a while,
 * unless the operator has turned that off. The title has to show the time that is left.
 * @return Seconds, or 0 if there is no such time. The first second of the title counts as none
 */
u8 NGArcadeGetStartTimer(void);

/**
 * Does the operator want to hear the attract mode? The system ROM's menu has a setting for all
 * games of a cabinet. Coins and the title always have sound.
 * @return 1 if sound is on, and always on AES
 */
u8 NGArcadeDemoSound(void);

/**
 * End the game and go back to the system ROM, like returning from main().
 *
 * Music and sounds stop. On MVS the system ROM keeps NG_SAVE_DATA (see
 * ng_save.h), and may show the next game of the cabinet. Then it starts main()
 * again, with all variables as they were at the first start.
 */
void NGArcadeEnd(void) __attribute__((noreturn));
/** @} */

/** @name Start Buttons and Credits */
/** @{ */

#define NG_ARCADE_P1 0x01 /**< Player 1, in a set of players */
#define NG_ARCADE_P2 0x02 /**< Player 2 */
#define NG_ARCADE_P3 0x04 /**< Player 3, on the few cabinets with four players */
#define NG_ARCADE_P4 0x08 /**< Player 4 */

/**
 * For NGArcadeAcceptStart(), together with players: only one of them can start, and pays for one.
 * Then nobody else can. This is for games for one player: some system ROMs take the start button of
 * player 2 for a game of two, and would take two credits.
 */
#define NG_ARCADE_ONE 0x80

/**
 * Choose the players who may start now. A start costs the player a credit, unless
 * the cabinet is on free play or the system is an AES.
 * @param players Set of NG_ARCADE_P1..P4, 0 = nobody (also when main() starts). NG_ARCADE_ONE lets
 *                only one of them start
 */
void NGArcadeAcceptStart(u8 players);

/**
 * Get the players who have the credits to start, to ask for a coin or for the start button.
 *
 * Most cabinets count the credits of both coin slots together, and all of them are player 1's here.
 * Where each player has a slot, as in the USA, player 2 can have credits while player 1 has none.
 * @return Set of NG_ARCADE_P1 and P2. Both of them on free play and on AES
 */
u8 NGArcadeCanStart(void);

/**
 * Get the players who have started since the last call. Their credits are paid.
 * They count as NG_PLAYER_PLAYING from now on.
 * @return Set of NG_ARCADE_P1..P4
 */
u8 NGArcadeGetStarted(void);

/** State of a player, for the system ROM. Only a player who does not play can start. */
typedef enum {
    NG_PLAYER_NONE = 0,      /**< Has not played yet */
    NG_PLAYER_PLAYING = 1,   /**< Plays */
    NG_PLAYER_CONTINUE = 2,  /**< Sees the countdown: start continues the game */
    NG_PLAYER_GAME_OVER = 3, /**< Has lost */
} NGPlayerState;

/**
 * Set a player's state.
 * @param player Player index (0-3)
 * @param state  New state
 */
void NGArcadeSetPlayer(u8 player, NGPlayerState state);

/**
 * Get the credits of a player.
 * @param player Player index (0-1)
 * @return Credits (0-99). Always 0 on AES
 */
u8 NGArcadeGetCredits(u8 player);

/**
 * Get the number of coins inserted since the last call. The system ROM has already
 * counted them. A coin that led to the title is not among them.
 */
u8 NGArcadeGetCoins(void);

/**
 * Set the sound of a coin. The engine plays it from now on, before all other sounds.
 *
 * Call this once, after NGEngineInit(). If a coin has just started the program again for the
 * title, it is heard right away: the sound driver was started again too, so nothing that began
 * before that could still be heard.
 * @param sfx_index NGSFX_* from the generated asset header
 */
void NGArcadeSetCoinSound(u8 sfx_index);

/** Play the sound for new coins. Call this once per frame without the engine, which does it. */
void NGArcadeUpdate(void);

/** A coin has fallen whose sound NGArcadeUpdate() has to play */
extern volatile u8 ng_coin_due;
/** @} */

/** @name Soft DIPs
 *
 *  Settings that the operator changes in the cabinet's menu. Define them in
 *  assets.yaml:
 *
 *  @code{.yaml}
 *  game:
 *    title: "MY GAME"          # 16 characters
 *    soft_dips:
 *      - { name: "TIME LIMIT", time: "1:30" }        # Up to 2 times,
 *      - { name: "LIVES", count: 3 }                 # a number from 1 to 99,
 *      - { name: "CONTINUES", times: 5 }             # and one from 0 to 100 = no limit
 *      - { name: "DIFFICULTY", choices: ["EASY", "NORMAL", "HARD"], default: 1 }
 *  @endcode
 *
 *  This generates NG_SOFT_DIP_TIME_LIMIT and so on. A home console has no menu
 *  and always uses the defaults.
 */
/** @{ */

/**
 * Get a soft DIP's value.
 * @param dip NG_SOFT_DIP_* from the generated asset header
 * @return Seconds for a time, the number for a count, or the index of the choice
 */
u16 NGSoftDipGet(u8 dip);

/** Soft DIP numbers, in the order in which the system ROM keeps them */
#define NG_SOFT_DIP_TIME_FIRST   0 /**< Two times */
#define NG_SOFT_DIP_COUNT_FIRST  2 /**< A count and a number of times */
#define NG_SOFT_DIP_CHOICE_FIRST 4 /**< Ten choices */
#define NG_SOFT_DIP_MAX          14
/** @} */

/** @} */ /* end of arcade group */

#endif /* NG_ARCADE_H */
