/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file ng_bank.h
 * @brief NeoGeo P-ROM bankswitching support (ROMs larger than 1 MB).
 *
 * NeoGeo 68000 cartridges map the first 1 MB of P-ROM permanently at
 * 0x000000-0x0FFFFF and map switchable 1 MB banks into 0x200000-0x2FFFFF.
 * Writing a bank index to 0x2FFFF0 selects which 1 MB P2 bank appears in the
 * banked window (bank 0 = 2nd MB of P-ROM, bank 1 = 3rd MB, etc.).
 *
 * Rules for safe bankswitching:
 * - Code calling NGBankSelect() / NGBankPush() / NGBankPop() MUST live in
 *   fixed ROM (0x000000-0x0FFFFF), never inside the banked window.
 * - Use NGBankPush() / NGBankPop() around nested banked accesses or from
 *   interrupt handlers so the previous bank is always restored.
 *
 * The maps of sprites and levels fill most of the program ROM of a big game.
 * With `map_banks: [0, 1, 2]` in the game section of assets.yaml, the asset tool
 * puts them into these banks, and the engine finds them there by itself.
 */

#ifndef NG_BANK_H
#define NG_BANK_H

#include <ng_types.h>

/**
 * @defgroup bank P-ROM Bankswitching
 * @ingroup hal
 * @brief Switchable 1 MB P-ROM bank access at 0x200000-0x2FFFFF.
 * @{
 */

/** Hardware bank-select register (write bank index 0..N to switch 0x200000 window) */
#define NG_REG_BANKSELECT (*(vu16 *)0x2FFFF0)

/** Start address of the 1 MB switchable P-ROM window */
#define NG_BANK_WINDOW_ADDR 0x200000u

/** Size of each switchable P-ROM bank (1 MB) */
#define NG_BANK_SIZE 0x100000u

/** Place read-only data in a bank (0-7) */
#define NG_BANKED_DATA(bank) __attribute__((section(".bank" #bank ".rodata")))

/** Place code in a bank (0-7) */
#define NG_BANKED_CODE(bank) __attribute__((section(".bank" #bank ".text")))

/**
 * Select a 1 MB P-ROM bank for the 0x200000-0x2FFFFF window.
 * IRQ-safe: masks interrupts across the register write and shadow update,
 * and skips the hardware write if the requested bank is already active.
 *
 * @param bank Bank index (0 = first banked MB, 1 = second banked MB, etc.)
 */
void NGBankSelect(u8 bank);

/**
 * Unconditionally write the P-ROM bank register and update the shadow.
 * Use during startup initialization to synchronize hardware and software state.
 *
 * @param bank Bank index (0..N)
 */
void NGBankSelectForce(u8 bank);

/**
 * Get the currently active P-ROM bank index.
 *
 * @return Active bank index (0 initially)
 */
u8 NGBankGetCurrent(void);

/**
 * Switch to a new P-ROM bank and return the previous bank index.
 * Pair with NGBankPop() for safe nested banked reads/calls.
 *
 * @param bank Bank index to activate
 * @return Previously active bank index
 */
u8 NGBankPush(u8 bank);

/**
 * Restore a previously saved P-ROM bank index returned by NGBankPush().
 *
 * @param prev_bank Bank index returned by NGBankPush()
 */
void NGBankPop(u8 prev_bank);

/** No bank was switched, see NGBankOpen() */
#define NG_BANK_NONE 0xFF

/**
 * Make data readable, wherever it is. Costs next to nothing for data in the
 * fixed first megabyte.
 *
 * @code
 * u8 prev = NGBankOpen(level->map, level->bank);
 * ... read level->map ...
 * NGBankClose(prev);
 * @endcode
 *
 * @param data Address of the data
 * @param bank Its bank, if it is in one
 * @return What to give to NGBankClose()
 */
static inline u8 NGBankOpen(const void *data, u8 bank) {
    u32 window = (u32)(__UINTPTR_TYPE__)data - NG_BANK_WINDOW_ADDR;
    return (window < NG_BANK_SIZE) ? NGBankPush(bank) : NG_BANK_NONE;
}

/** Go back to the bank from before NGBankOpen() */
static inline void NGBankClose(u8 prev) {
    if (prev != NG_BANK_NONE)
        NGBankPop(prev);
}

/** @} */ /* end of bank group */

#endif /* NG_BANK_H */
