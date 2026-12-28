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
#include <ng_system.h>

/* Shared with crt0.s */
volatile u8 ng_start_accept = 0; /* Players who may start */
volatile u8 ng_started = 0;      /* Players who did */
volatile u8 ng_coins = 0;        /* All since the start. It runs over */
volatile u8 ng_coin_due = 0;     /* Its sound, see NGArcadeUpdate() */

/* ng_save.c */
extern u8 ng_save_ended;
void ng_save_end(u8 with_credits);

/* ng_audio.c */
void ng_sfx_play_always(u8 sfx_index);

/* Settings block of a game without soft DIPs. neo_cart.py puts the game's name in. */
__attribute__((weak)) const char ng_soft_dips[32] __attribute__((nonstring)) =
    "@GAME TITLE HERE"
    "\xFF\xFF\xFF\xFF\xFF\xFF"
    "\0\0\0\0\0\0\0\0\0";

/* System ROM work RAM */
#define BIOS_USER_REQUEST (*(vu8 *)0x10FDAE) /* 2 = attract mode, 3 = title */
#define BIOS_USER_MODE    (*(vu8 *)0x10FDAF)
#define BIOS_PLAYER_MOD   ((vu8 *)0x10FDB6)  /* One byte per player */
#define BIOS_START_TIMER  (*(vu8 *)0x10FDDA) /* Seconds in BCD, on the title */
#define BIOS_GAME_DIP     ((const vu8 *)0x10FD84)
#define BACKUP_CREDITS    ((const vu8 *)0xD00034) /* BCD, two players */
#define BACKUP_DEMO_SOUND (*(vu8 *)0xD00046)      /* 0 = with sound */

static u8 from_bcd(u8 bcd) {
    return (u8)(bcd - 6 * (bcd >> 4));
}

void NGArcadeSetMode(NGArcadeMode mode) {
    BIOS_USER_MODE = (u8)mode;
}

u8 NGArcadeIsTitle(void) {
    return (BIOS_USER_REQUEST == 3) ? 1 : 0;
}

u8 NGArcadeGetStartTimer(void) {
    static u8 first, is_known, is_running;
    if (!NG_BIOS_MVS_FLAG || !NGArcadeIsTitle() || BIOS_USER_MODE != NG_ARCADE_DEMO)
        return 0;
    u8 now = BIOS_START_TIMER;
    if (!is_known) {
        first = now;
        is_known = 1;
    }
    is_running |= now != first; /* If the operator does not want this, it stands still */
    return is_running ? from_bcd(now) : 0;
}

u8 NGArcadeDemoSound(void) {
    return (!NG_BIOS_MVS_FLAG || !BACKUP_DEMO_SOUND) ? 1 : 0;
}

void NGArcadeEnd(void) {
    /* Nobody plays any more. Somebody who does could not start */
    for (u8 i = 0; i < 4; i++) {
        if (BIOS_PLAYER_MOD[i] != NG_PLAYER_NONE)
            BIOS_PLAYER_MOD[i] = NG_PLAYER_GAME_OVER;
    }
    ng_save_end(NG_BIOS_MVS_FLAG && (BACKUP_CREDITS[0] || BACKUP_CREDITS[1]));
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

u8 NGArcadeCanStart(void) {
    if (!NG_BIOS_MVS_FLAG || NGDipFreePlay())
        return NG_ARCADE_P1 | NG_ARCADE_P2;
    u8 players = BACKUP_CREDITS[0] ? NG_ARCADE_P1 : 0;
    if (BACKUP_CREDITS[1])
        players |= NG_ARCADE_P2;
    return players;
}

u8 NGArcadeGetCoins(void) {
    static u8 told;
    u8 now = ng_coins;
    u8 coins = (u8)(now - told);
    told = now;
    return coins;
}

/* === The sound of a coin ===
 *
 * A coin in the attract mode starts the program again, and the sound driver with it: a sound that
 * began before would be cut off, and variables are lost. So the title begins with that sound,
 * unless it follows a game that ended with credits left. */

/* A system ROM may report the coin that led to the title only when that is there */
#define SAME_COIN_FRAMES 30

static u8 coin_sound, has_coin_sound;
static u32 title_coin_frame;

void NGArcadeSetCoinSound(u8 sfx_index) {
    coin_sound = sfx_index;
    if (!has_coin_sound && NG_BIOS_MVS_FLAG && NGArcadeIsTitle() && !ng_save_ended) {
        ng_sfx_play_always(coin_sound);
        while (ng_audio_pending) /* Now, not when the title is loaded */
            NGAudioUpdate();
        title_coin_frame = NGGetFrameCount() + SAME_COIN_FRAMES;
    }
    has_coin_sound = 1;
}

void NGArcadeUpdate(void) {
    if (!ng_coin_due)
        return;
    ng_coin_due = 0;
    if (has_coin_sound && NGGetFrameCount() >= title_coin_frame)
        ng_sfx_play_always(coin_sound);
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
