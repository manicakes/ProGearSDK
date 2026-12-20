/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file ng_memcard.c
 * @brief NeoGeo memory card implementation
 *
 * Memory card access notes (AES/MVS cartridge systems):
 * - Mapped at 0x800000-0xBFFFFF; 8-bit JEIDA cards use lower data lines (D0-D7)
 *   while /CE is gated by /UDS, so accesses MUST be 16-bit word operations
 *   (reading/writing the low byte of each word at ((vu16 *)0x800000)[offset]).
 * - Card presence & write-protect are in REG_STATUS_B (0x380000):
 *     bits 5-4 = 00 when card is inserted (CD1 & CD2 active-low)
 *     bit 6    = 1 when card is write-protected
 * - Writes require unlocking via BOTH REG_CRDUNLOCK1 (0x3A0005) and
 *   REG_CRDUNLOCK2 (0x3A0017), then locking via REG_CRDLOCK2/REG_CRDLOCK1.
 */

#include <ng_memcard.h>
#include <ng_hardware.h>

/* Word-addressed memory card window (low byte of each 16-bit word) */
#define MEMCARD_WORDS ((vu16 *)NG_MEMCARD_BASE)

/* REG_STATUS_B (0x380000) memory card status bits */
#define STATUS_B_CARD_DETECT_MASK 0x30 /* Bits 5-4: 00 = card inserted */
#define STATUS_B_CARD_WRITE_PROT  0x40 /* Bit 6: 1 = write-protected */

/* Card signature for formatted cards */
#define CARD_SIGNATURE_OFFSET 0x0000
#define CARD_SIGNATURE        "NEO-GEO"
#define CARD_SIGNATURE_LEN    7

static inline void memcard_unlock_writes(void) {
    NG_REG_CRDUNLOCK1 = 0;
    NG_REG_CRDUNLOCK2 = 0;
}

static inline void memcard_lock_writes(void) {
    NG_REG_CRDLOCK2 = 0;
    NG_REG_CRDLOCK1 = 0;
}

/* ============================================================================
 * Card Detection
 * ========================================================================== */

u8 NGMemcardIsPresent(void) {
    /* Both CD1 and CD2 (bits 4 & 5) are 0 when a card is properly inserted */
    return (NG_REG_STATUS_B & STATUS_B_CARD_DETECT_MASK) == 0 ? 1 : 0;
}

u8 NGMemcardIsWriteProtected(void) {
    if (!NGMemcardIsPresent())
        return 1; /* No card = treat as protected */
    /* Bit 6 = 1 when write-protected */
    return (NG_REG_STATUS_B & STATUS_B_CARD_WRITE_PROT) ? 1 : 0;
}

/* ============================================================================
 * Card Access
 * ========================================================================== */

u8 NGMemcardReadByte(u16 offset) {
    if (!NGMemcardIsPresent())
        return 0xFF;

    /* 16-bit word read asserts /UDS and reads D0-D7 */
    return (u8)(MEMCARD_WORDS[offset] & 0xFF);
}

u8 NGMemcardWriteByte(u16 offset, u8 value) {
    if (!NGMemcardIsPresent())
        return 0;
    if (NGMemcardIsWriteProtected())
        return 0;

    memcard_unlock_writes();
    MEMCARD_WORDS[offset] = (u16)value;
    memcard_lock_writes();
    return 1;
}

u16 NGMemcardRead(u16 offset, void *buffer, u16 length) {
    u8 *dst = (u8 *)buffer;
    u16 i;

    if (!NGMemcardIsPresent())
        return 0;

    for (i = 0; i < length; i++) {
        dst[i] = (u8)(MEMCARD_WORDS[(u16)(offset + i)] & 0xFF);
    }

    return length;
}

u16 NGMemcardWrite(u16 offset, const void *buffer, u16 length) {
    const u8 *src = (const u8 *)buffer;
    u16 i;

    if (!NGMemcardIsPresent())
        return 0;
    if (NGMemcardIsWriteProtected())
        return 0;

    memcard_unlock_writes();
    for (i = 0; i < length; i++) {
        MEMCARD_WORDS[(u16)(offset + i)] = (u16)src[i];
    }
    memcard_lock_writes();

    return length;
}

/* ============================================================================
 * Card Format / Initialization
 * ========================================================================== */

u8 NGMemcardIsFormatted(void) {
    u8 sig[CARD_SIGNATURE_LEN];
    u16 i;

    if (!NGMemcardIsPresent())
        return 0;

    /* Read signature */
    NGMemcardRead(CARD_SIGNATURE_OFFSET, sig, CARD_SIGNATURE_LEN);

    /* Compare with expected signature */
    for (i = 0; i < CARD_SIGNATURE_LEN; i++) {
        if (sig[i] != (u8)CARD_SIGNATURE[i])
            return 0;
    }

    return 1;
}

u8 NGMemcardFormat(void) {
    u16 i;

    if (!NGMemcardIsPresent())
        return 0;
    if (NGMemcardIsWriteProtected())
        return 0;

    /* Write signature */
    for (i = 0; i < CARD_SIGNATURE_LEN; i++) {
        if (!NGMemcardWriteByte((u16)(CARD_SIGNATURE_OFFSET + i), (u8)CARD_SIGNATURE[i]))
            return 0;
    }

    /* Clear rest of card header (first 256 bytes) */
    for (i = CARD_SIGNATURE_LEN; i < 256; i++) {
        NGMemcardWriteByte(i, 0x00);
    }

    return 1;
}

u16 NGMemcardGetSize(void) {
    if (!NGMemcardIsPresent())
        return 0;

    /* Standard NeoGeo memory cards are 2KB (usable)
     * Some third-party cards may be larger */
    return 0x800; /* 2KB default */
}
