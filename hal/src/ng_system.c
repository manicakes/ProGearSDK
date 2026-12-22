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
#include <ng_bios.h>
#include <ng_hardware.h>

/* ============================================================================
 * System Detection
 * ========================================================================== */

u8 NGSystemIsMVS(void) {
    return NG_BIOS_MVS_FLAG ? 1 : 0;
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
    /* DIP switches are active-low. A home console has none and reads anything */
    return (NG_BIOS_MVS_FLAG && !(NG_REG_DIPSW & bit)) ? 1 : 0;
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

/* Mechanical counters need tens of milliseconds to move */
#define PULSE_FRAMES 3

static void pulse_counter(volatile u8 *set_reg, volatile u8 *reset_reg) {
    *set_reg = 0;
    for (u8 i = 0; i < PULSE_FRAMES; i++)
        NGWaitVBlank();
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

/* What the system ROM's READ_CALENDAR leaves in its work RAM, in BCD */
#define BIOS_CALENDAR ((const vu8 *)0x10FDD2)

static u8 from_bcd(u8 bcd) {
    return (u8)(bcd - 6 * (bcd >> 4));
}

u8 NGRtcIsAvailable(void) {
    return NGSystemIsMVS();
}

u8 NGRtcRead(NGRtcTime *time) {
    if (!time || !NGRtcIsAvailable())
        return 0;
    ng_bios_call(NG_BIOS_READ_CALENDAR);
    time->year = from_bcd(BIOS_CALENDAR[0]);
    time->month = from_bcd(BIOS_CALENDAR[1]);
    time->day = from_bcd(BIOS_CALENDAR[2]);
    time->weekday = from_bcd(BIOS_CALENDAR[3]);
    time->hour = from_bcd(BIOS_CALENDAR[4]);
    time->minute = from_bcd(BIOS_CALENDAR[5]);
    time->second = from_bcd(BIOS_CALENDAR[6]);
    return 1;
}
