/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file ng_memcard.h
 * @brief NeoGeo memory card saves
 *
 * A card holds the saves of many games in one file system, so everything goes
 * through the system ROM's card routine. For a game's own data use ng_save.h,
 * which is built on this.
 *
 * Every save is a block of memory that begins with its title: 20 characters,
 * filled up with spaces, for the system ROM's card menu. A 2 KB card has room for
 * 27 blocks of 64 bytes, for all games together.
 *
 * These calls take several frames. Use them in menus, not during the game.
 */

#ifndef NG_MEMCARD_H
#define NG_MEMCARD_H

#include <ng_types.h>

/**
 * @defgroup memcard Memory Card
 * @ingroup hal
 * @brief Portable save data via memory card.
 * @{
 */

/* Memory card constants */
#define NG_MEMCARD_BASE    0x800000 /**< Memory card base address */
#define NG_CARD_TITLE_LEN  20       /**< Length of the title at the start of a save */
#define NG_CARD_BLOCK_SIZE 64       /**< Saves take whole blocks of this size (bytes) */
#define NG_CARD_SLOTS      16       /**< Saves that one game can have */

/** Results of the system ROM's card routine */
typedef enum {
    NG_CARD_OK = 0x00,
    NG_CARD_MISSING = 0x80,     /**< No card inserted */
    NG_CARD_UNFORMATTED = 0x81, /**< Needs NGMemcardFormat() */
    NG_CARD_NOT_FOUND = 0x82,   /**< No such save */
    NG_CARD_DAMAGED = 0x83,     /**< The card's tables are damaged */
    NG_CARD_FULL = 0x84,        /**< No room for the save */
    NG_CARD_PROTECTED = 0x85,   /**< Write protected */
} NGCardResult;

/** @return 1 if a memory card is inserted */
u8 NGMemcardIsPresent(void);

/** @return 1 if the card is write-protected, or missing */
u8 NGMemcardIsWriteProtected(void);

/**
 * Find this game's saves.
 * @param slots Receives a set of 16 bits: bit n is 1 if save n exists. May be NULL
 */
NGCardResult NGMemcardFind(u16 *slots);

/**
 * Load a save.
 * @param slot Save (0-15)
 * @param data Where to put it, an even address
 * @param size Bytes to load
 */
NGCardResult NGMemcardLoad(u8 slot, void *data, u16 size);

/**
 * Write a save. Replaces the one in this slot.
 * @param slot Save (0-15)
 * @param data Data that begins with the title, at an even address
 * @param size Bytes to save
 */
NGCardResult NGMemcardSave(u8 slot, const void *data, u16 size);

/** Delete a save (0-15). */
NGCardResult NGMemcardDelete(u8 slot);

/** @return 1 if the card has the system ROM's format */
u8 NGMemcardIsFormatted(void);

/**
 * Format the card.
 * WARNING: This erases the saves of all games! Ask the player before.
 */
NGCardResult NGMemcardFormat(void);

/** @} */ /* end of memcard group */

#endif /* NG_MEMCARD_H */
