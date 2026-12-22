/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file ng_arcade.c
 * @brief Arcade features implementation
 *
 * The system ROM calls PLAYER_START and COIN_SOUND (crt0.s) from inside its
 * SYSTEM_IO routine. They only take notes here for the program to pick up.
 */

#include <ng_arcade.h>
#include <ng_audio.h>
#include <ng_bios.h>
#include <ng_hardware.h>
#include <ng_interrupt.h>

/* Shared with crt0.s */
volatile u8 ng_start_accept = 0; /* Players who may start */
volatile u8 ng_started = 0;      /* Players who did */
volatile u8 ng_coins = 0;

/* Settings block of a game without soft DIPs. neo_cart.py puts the game's name in. */
__attribute__((weak)) const char ng_soft_dips[32] __attribute__((nonstring)) =
    "@GAME TITLE HERE"
    "\xFF\xFF\xFF\xFF\xFF\xFF"
    "\0\0\0\0\0\0\0\0\0";

/* System ROM work RAM */
#define BIOS_USER_REQUEST (*(vu8 *)0x10FDAE) /* 2 = attract mode, 3 = title */
#define BIOS_USER_MODE    (*(vu8 *)0x10FDAF)
#define BIOS_PLAYER_MOD   ((vu8 *)0x10FDB6) /* One byte per player */
#define BIOS_GAME_DIP     ((const vu8 *)0x10FD84)
#define BACKUP_CREDITS    ((const vu8 *)0xD00034) /* BCD, two players */

static u8 from_bcd(u8 bcd) {
    return (u8)(bcd - 6 * (bcd >> 4));
}

void NGArcadeSetMode(NGArcadeMode mode) {
    BIOS_USER_MODE = (u8)mode;
}

u8 NGArcadeIsTitle(void) {
    return (BIOS_USER_REQUEST == 3) ? 1 : 0;
}

void NGArcadeEnd(void) {
    NGSongStop();
    NGMusicStop();
    NGSfxStopAll();
    NGWaitVBlank(); /* The commands are sent while this waits */
    NGWaitVBlank();
    NGBiosSystemReturn();
}

void NGArcadeAcceptStart(u8 players) {
    ng_start_accept = players;
}

u8 NGArcadeGetStarted(void) {
    u16 sr = NGInterruptDisable();
    u8 players = ng_started;
    ng_started = 0;
    NGInterruptRestore(sr);

    for (u8 i = 0; i < 4; i++) {
        if (players & (1u << i))
            BIOS_PLAYER_MOD[i] = NG_PLAYER_PLAYING;
    }
    return players;
}

void NGArcadeSetPlayer(u8 player, NGPlayerState state) {
    if (player < 4)
        BIOS_PLAYER_MOD[player] = (u8)state;
}

u8 NGArcadeGetCredits(u8 player) {
    if (player > 1 || !NG_BIOS_MVS_FLAG)
        return 0;
    return from_bcd(BACKUP_CREDITS[player]);
}

u8 NGArcadeGetCoins(void) {
    u16 sr = NGInterruptDisable();
    u8 coins = ng_coins;
    ng_coins = 0;
    NGInterruptRestore(sr);
    return coins;
}

/* The system ROM keeps two times (minutes and seconds in BCD), two counts and
 * ten choices, in the order of the settings block in the cartridge header. */
u16 NGSoftDipGet(u8 dip) {
    if (dip < NG_SOFT_DIP_COUNT_FIRST) {
        const vu8 *time = &BIOS_GAME_DIP[dip * 2];
        return (u16)(from_bcd(time[0]) * 60u + from_bcd(time[1]));
    }
    return (dip < NG_SOFT_DIP_MAX) ? BIOS_GAME_DIP[dip + 2] : 0;
}
