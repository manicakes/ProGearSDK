/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file ng_bios.h
 * @brief NeoGeo system ROM (BIOS) calls
 *
 * Most games need only ng_arcade.h, ng_save.h and ng_memcard.h, which use this.
 *
 * The system ROM is at 0xC00000. The top of work RAM from 0x10F300 on is its own.
 */

#ifndef NG_BIOS_H
#define NG_BIOS_H

#include <ng_types.h>

/**
 * @defgroup bios BIOS Calls
 * @ingroup hal
 * @brief NeoGeo BIOS system function wrappers.
 * @{
 */

/** @name System ROM Entry Points */
/** @{ */

#define NG_BIOS_SYSTEM_RETURN 0xC00444 /**< Give control back (jump) */
#define NG_BIOS_SYSTEM_IO     0xC0044A /**< Read coins, start buttons and controllers */
#define NG_BIOS_CREDIT_CHECK  0xC00450 /**< Are there enough credits? */
#define NG_BIOS_CREDIT_DOWN   0xC00456 /**< Take credits */
#define NG_BIOS_READ_CALENDAR 0xC0045C /**< Read the clock (MVS) */
#define NG_BIOS_CARD          0xC00468 /**< Memory card operation */
#define NG_BIOS_CARD_ERROR    0xC0046E /**< Tell the player about a card error */
#define NG_BIOS_HOW_TO_PLAY   0xC00474 /**< Show how to play (MVS) */
#define NG_BIOS_FIX_CLEAR     0xC004C2 /**< Clear fix layer */
#define NG_BIOS_LSP_1ST       0xC004C8 /**< Clear sprites */
#define NG_BIOS_MESS_OUT      0xC004CE /**< Run a list of text commands */
/** @} */

/**
 * Call a system ROM routine. All registers are saved, which the routines do not
 * do. Parameters are in the system ROM's work RAM.
 * @param address NG_BIOS_* entry point
 */
void ng_bios_call(u32 address);

/** The game's number: NEO_NGH from the Makefile, read as hexadecimal digits */
#define NG_GAME_NGH ng_header_ngh
extern const u16 ng_header_ngh;

/**
 * Give control back to the system ROM at once. Does not return.
 * Games end with NGArcadeEnd(), which stops the sound first.
 */
void NGBiosSystemReturn(void) __attribute__((noreturn));

/** Start the console again as if it was switched on. Does not return. */
void NGBiosSoftReset(void) __attribute__((noreturn));

/**
 * Do what the system ROM wants done once per frame: read coins and start buttons.
 *
 * The VBlank interrupt handler does this by itself. The engine takes it out of
 * there and calls this after its VRAM uploads, because these need the VBlank.
 */
void NGBiosSystemIO(void);

/** Set to 1 by a program that calls NGBiosSystemIO() after each NGWaitVBlank() */
extern volatile u8 ng_system_io_late;

/**
 * Take a credit from player 1 without a start button, for example to buy an extra
 * life. Starting and continuing a game takes credits by itself, see ng_arcade.h.
 * @return 1 if there was one
 */
u8 NGBiosUseCredit(void);

/** @return 1 in the developer mode of a development system */
u8 NGBiosIsDev(void);

/** Clear the fix layer like the system ROM does, with its opaque border columns. */
void NGBiosFixClear(void);

/** @} */ /* end of bios group */

#endif /* NG_BIOS_H */
