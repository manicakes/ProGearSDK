/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file ng_memcard.c
 * @brief NeoGeo memory card implementation, on the system ROM's CARD routine
 */

#include <ng_memcard.h>
#include <ng_bios.h>
#include <ng_hardware.h>

/* REG_STATUS_B (0x380000) memory card status bits */
#define STATUS_B_CARD_DETECT_MASK 0x30 /* Bits 5-4: 00 = card inserted */
#define STATUS_B_CARD_WRITE_PROT  0x40 /* Bit 6: 1 = write-protected */

/* Parameters of the CARD routine */
#define BIOS_CARD_COMMAND (*(vu8 *)0x10FDC4)
#define BIOS_CARD_ANSWER  (*(vu8 *)0x10FDC6)
#define BIOS_CARD_START   (*(volatile u32 *)0x10FDC8)
#define BIOS_CARD_SIZE    (*(vu16 *)0x10FDCC)
#define BIOS_CARD_FCB     (*(vu16 *)0x10FDCE) /* The game's NGH number */
#define BIOS_CARD_SUB     (*(vu16 *)0x10FDD0)

enum { CARD_FORMAT = 0, CARD_SEARCH = 1, CARD_LOAD = 2, CARD_SAVE = 3, CARD_DELETE = 4 };

static NGCardResult card(u8 command, u8 slot, u32 data, u16 size) {
    if (slot >= NG_CARD_SLOTS)
        return NG_CARD_NOT_FOUND;
    NGWatchdogKick();
    BIOS_CARD_COMMAND = command;
    BIOS_CARD_FCB = NG_GAME_NGH;
    BIOS_CARD_SUB = slot;
    BIOS_CARD_START = data;
    BIOS_CARD_SIZE = size;
    ng_bios_call(NG_BIOS_CARD);
    NGWatchdogKick();
    return (NGCardResult)BIOS_CARD_ANSWER;
}

u8 NGMemcardIsPresent(void) {
    return (NG_REG_STATUS_B & STATUS_B_CARD_DETECT_MASK) == 0 ? 1 : 0;
}

u8 NGMemcardIsWriteProtected(void) {
    return (!NGMemcardIsPresent() || (NG_REG_STATUS_B & STATUS_B_CARD_WRITE_PROT)) ? 1 : 0;
}

NGCardResult NGMemcardFind(u16 *slots) {
    NGCardResult result = card(CARD_SEARCH, 0, 0, 0);
    if (slots)
        *slots = (result == NG_CARD_OK) ? BIOS_CARD_SUB : 0;
    return result;
}

NGCardResult NGMemcardLoad(u8 slot, void *data, u16 size) {
    return card(CARD_LOAD, slot, (u32)data, size);
}

NGCardResult NGMemcardSave(u8 slot, const void *data, u16 size) {
    return card(CARD_SAVE, slot, (u32)data, size);
}

NGCardResult NGMemcardDelete(u8 slot) {
    return card(CARD_DELETE, slot, 0, 0);
}

u8 NGMemcardIsFormatted(void) {
    NGCardResult result = NGMemcardFind(0);
    return (result == NG_CARD_OK || result == NG_CARD_NOT_FOUND) ? 1 : 0;
}

NGCardResult NGMemcardFormat(void) {
    return card(CARD_FORMAT, 0, 0, 0);
}
