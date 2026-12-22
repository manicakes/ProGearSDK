/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file ng_save.h
 * @brief High scores and other data that outlive the power switch.
 *
 * Put the data in variables marked NG_SAVE_DATA, and give them their first
 * values in NGSaveDefaults():
 *
 * @code
 * NG_SAVE_DATA static u32 high_scores[10];
 *
 * void NGSaveDefaults(void) {
 *     for (u8 i = 0; i < 10; i++)
 *         high_scores[i] = 1000 * (10 - i);
 * }
 *
 * // At the end of a game
 * enter_high_score(score);
 * NGSaveCommit();
 * @endcode
 *
 * When main() starts, the variables hold what was committed last, or the
 * defaults if there is nothing, or if it is damaged.
 *
 * - On MVS the system ROM keeps them in the cabinet's backup RAM. It copies them
 *   when the program gives control back: return from main(), or call NGArcadeEnd().
 * - An AES has only the player's memory card. Offer NGSaveToCard() and
 *   NGSaveFromCard() in a menu. They work on MVS cabinets with a card slot too.
 *
 * NEO_NGH in the Makefile is the number that both use to tell games apart.
 */

#ifndef NG_SAVE_H
#define NG_SAVE_H

#include <ng_types.h>
#include <ng_memcard.h>

/**
 * @defgroup save Save Data
 * @ingroup hal
 * @brief Variables kept in backup RAM and on memory cards.
 * @{
 */

/**
 * Marks a variable to be kept. An initializer has no effect, use NGSaveDefaults().
 * All of them together can be about 4000 bytes, but a memory card may have room
 * for only 1700 bytes, or less if it holds other games.
 */
#define NG_SAVE_DATA __attribute__((section(".save"), used))

/**
 * Written by the game: set the first values of the NG_SAVE_DATA variables.
 * They are all zero before. Runs before main(), with interrupts disabled.
 */
void NGSaveDefaults(void);

/**
 * Number of the data's layout. Define it in the game to discard the data of an
 * older version of the game: `const u16 ng_save_version = 2;`
 * Data of another size is always discarded.
 */
extern const u16 ng_save_version;

/**
 * Make the present values the ones to keep. Changes made after it and not
 * committed are lost, and with them all others: always commit before the end.
 */
void NGSaveCommit(void);

/** Go back to the defaults and commit them. */
void NGSaveReset(void);

/**
 * Commit, and save to the memory card.
 * @param slot  Which of the game's saves on the card (0-15)
 * @param title Text for the system ROM's card menu, 20 characters
 * @return NG_CARD_OK or what went wrong
 */
NGCardResult NGSaveToCard(u8 slot, const char *title);

/**
 * Load from the memory card and commit. If this fails, the variables have their
 * values from before.
 * @param slot Which of the game's saves on the card (0-15)
 * @return NG_CARD_OK or what went wrong. NG_CARD_NOT_FOUND also if the save belongs to
 *         another version of the game, NG_CARD_DAMAGED if its checksum is wrong
 */
NGCardResult NGSaveFromCard(u8 slot);

/** @} */ /* end of save group */

#endif /* NG_SAVE_H */
