/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file ng_system.c
 * @brief NeoGeo system features implementation
 */

#include <ng_system.h>
#include <ng_hardware.h>

/* ============================================================================
 * System Detection
 * ========================================================================== */

u8 NGSystemIsMVS(void) {
    return NG_BIOS_MVS_FLAG;
}

u8 NGSystemGetCountry(void) {
    return NG_BIOS_COUNTRY;
}

/* ============================================================================
 * DIP Switches
 * ========================================================================== */

u8 NGDipReadRaw(void) {
    return NG_REG_DIPSW;
}

u8 NGDipIsSet(NGDipBit bit) {
    /* DIP switches are active-low, invert for convenience */
    return (NG_REG_DIPSW & bit) ? 0 : 1;
}

u8 NGDipTestMode(void) {
    return NGDipIsSet(NG_DIP_SETTING_MODE);
}

u8 NGDipFreePlay(void) {
    return NGDipIsSet(NG_DIP_FREE_PLAY);
}

/* ============================================================================
 * Coin Counters and Lockouts (MVS only, NEO-I0 registers)
 * ========================================================================== */

/* Internal: pulse a coin counter via NEO-I0 SET/RESET register pair */
static void pulse_counter(volatile u8 *set_reg, volatile u8 *reset_reg) {
    u8 i;

    *set_reg = 0;

    /* Brief delay (~50us) for mechanical counter */
    for (i = 0; i < 50; i++) {
        __asm__ volatile("nop");
    }

    *reset_reg = 0;
}

void NGCoinCounterP1(void) {
    if (!NGSystemIsMVS())
        return;
    pulse_counter(&NG_REG_SETCC1, &NG_REG_RESETCC1);
}

void NGCoinCounterP2(void) {
    if (!NGSystemIsMVS())
        return;
    pulse_counter(&NG_REG_SETCC2, &NG_REG_RESETCC2);
}

void NGCoinLockoutP1(u8 locked) {
    if (!NGSystemIsMVS())
        return;
    if (locked) {
        NG_REG_SETCL1 = 0;
    } else {
        NG_REG_RESETCL1 = 0;
    }
}

void NGCoinLockoutP2(u8 locked) {
    if (!NGSystemIsMVS())
        return;
    if (locked) {
        NG_REG_SETCL2 = 0;
    } else {
        NG_REG_RESETCL2 = 0;
    }
}

/* ============================================================================
 * Real-Time Clock (MVS only, uPD4990A)
 * ========================================================================== */

u8 NGRtcIsAvailable(void) {
    /* RTC disabled - hardware access causes issues in some emulators */
    return 0;
}

u8 NGRtcRead(NGRtcTime *time) {
    /* RTC disabled - hardware access causes issues in some emulators */
    (void)time;
    return 0;
}
