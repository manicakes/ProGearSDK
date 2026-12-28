/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file beatsync_demo.c
 * @brief Phase 4E showcase: Z80 Beat-Sync Telemetry & Live YM2610 FM Low-Pass Filter.
 *
 * Demonstrates real-time 68k <-> Z80 musical synchronization & synth filtering:
 * 1. Plays the sequenced FM + SSG + ADPCM-A drum soundtrack (downtown.yaml)
 *    and polls NGAudioPollBeat() every frame via instant ping-pong NMI query.
 * 2. Drives 4 hardware-scaled sprite equalizer towers (FM, DRUM, SSG, LPF),
 *    an 8-beat step-sequencer orb bar, a beat-pulsing crystal core, and a
 *    NeoCopper beat-reactive color backdrop.
 * 3. Sweeps NGAudioSetFMFilter(0..63) live to attenuate FM modulator operators
 *    for an authentic hardware analog low-pass / underwater filter effect.
 */

#include "beatsync_demo.h"
#include "../demo_ids.h"
#include "../scenemenu.h"
#include <actor.h>
#include <camera.h>
#include <debug.h>
#include <engine.h>
#include <graphic.h>
#include <ng_arena.h>
#include <ng_audio.h>
#include <ng_color.h>
#include <ng_copper.h>
#include <ng_fix.h>
#include <ng_hardware.h>
#include <ng_input.h>
#include <ng_math.h>
#include <ng_palette.h>
#include <scene.h>
#include <ui.h>
#include <progear_assets.h>

#define ACT_RESUME     0
#define ACT_UNDERWATER 1
#define ACT_PAUSE_SONG 2

#define BS_COPPER_CAP 24
#define MAX_BLOCKS    5

typedef struct BeatSyncDemoState {
    NGMenuHandle menu;
    NGSceneMenu scene_menu;
    NGActorHandle center_orb;
    NGCopperList copper;
    NGCopperCmd copper_buf0[BS_COPPER_CAP];
    NGCopperCmd copper_buf1[BS_COPPER_CAP];
    u8 menu_open;
    u8 switch_target;
    u8 music_paused_user;
    u8 fm_filter;
    u8 cur_beat;
    u8 fm_level;   /* 0..100 decaying energy */
    u8 drum_level; /* 0..100 decaying energy */
    u8 ssg_level;  /* 0..100 decaying energy */
    u8 pulse_glow; /* 0..16 beat/bar backdrop pulse */
    u16 frame;
    u16 total_fm_hits;
    u16 total_drum_hits;
    u16 total_ssg_hits;
    u8 last_hud_beat;
    u8 last_hud_filter;
    u8 last_hud_paused;
} BeatSyncDemoState;

static BeatSyncDemoState *state;

/* Warm electric synth-club gradient (filter = 0, bright) */
static const u8 BG_BRIGHT_R[12] = {3, 5, 8, 12, 16, 20, 22, 18, 13, 9, 5, 3};
static const u8 BG_BRIGHT_G[12] = {1, 2, 3, 4, 6, 8, 10, 8, 5, 3, 2, 1};
static const u8 BG_BRIGHT_B[12] = {8, 11, 15, 19, 22, 24, 21, 18, 15, 12, 9, 6};

/* Deep submerged underwater teal/indigo gradient (filter = 48+, muffled) */
static const u8 BG_MUFFLE_R[12] = {1, 1, 2, 2, 3, 4, 5, 4, 3, 2, 1, 1};
static const u8 BG_MUFFLE_G[12] = {3, 5, 8, 11, 14, 17, 19, 16, 12, 8, 5, 3};
static const u8 BG_MUFFLE_B[12] = {7, 10, 14, 18, 22, 25, 27, 23, 19, 14, 10, 7};

static void draw_static_labels(void) {
    NGTextPrint(NGFixLayoutAlign(NG_ALIGN_CENTER, NG_ALIGN_TOP), 0,
                "YM2610 BEAT-SYNC + LIVE FM FILTER");
    NGTextPrint(NGFixLayoutXY(6, 22), 0, "FM");
    NGTextPrint(NGFixLayoutXY(12, 22), 0, "DRUM");
    NGTextPrint(NGFixLayoutXY(24, 22), 0, "SSG");
    NGTextPrint(NGFixLayoutXY(31, 22), 0, "LPF");
    NGTextPrint(NGFixLayoutOffset(NG_ALIGN_LEFT, NG_ALIGN_BOTTOM, 0, -1), 0,
                "UP/DN:LPF  A:UNDERWATER  B:PAUSE");
}

static void draw_status_line(void) {
    char buf[40];
    u8 b1 = (u8)(state->cur_beat + 1u);
    u8 f = state->fm_filter;
    u8 f_tens = 0;
    while (f >= 10) {
        f = (u8)(f - 10);
        f_tens++;
    }

    /* Format: "BEAT:1/8  FM LPF:00/63  BRIGHT    " */
    const char *tag =
        state->music_paused_user
            ? "PAUSED    "
            : ((state->fm_filter >= 32) ? "UNDERWATER"
                                        : ((state->fm_filter >= 12) ? "WARM LPF  " : "BRIGHT FM "));

    buf[0] = 'B';
    buf[1] = 'E';
    buf[2] = 'A';
    buf[3] = 'T';
    buf[4] = ':';
    buf[5] = (char)('0' + b1);
    buf[6] = '/';
    buf[7] = '8';
    buf[8] = ' ';
    buf[9] = ' ';
    buf[10] = 'F';
    buf[11] = 'M';
    buf[12] = ' ';
    buf[13] = 'L';
    buf[14] = 'P';
    buf[15] = 'F';
    buf[16] = ':';
    buf[17] = (char)('0' + f_tens);
    buf[18] = (char)('0' + f);
    buf[19] = '/';
    buf[20] = '6';
    buf[21] = '3';
    buf[22] = ' ';
    buf[23] = ' ';
    for (u8 i = 0; i < 10; i++) {
        buf[24 + i] = tag[i];
    }
    buf[34] = '\0';

    NGTextPrint(NGFixLayoutXY(NG_FIX_SAFE_LEFT, 4), 0, buf);
    state->last_hud_beat = state->cur_beat;
    state->last_hud_filter = state->fm_filter;
    state->last_hud_paused = state->music_paused_user;
}

static void build_copper_backdrop(void) {
    /* Blend smoothly between bright synth palette and underwater muffled palette */
    u16 mix = (u16)(state->fm_filter << 2); /* 0..252 */
    u16 inv = (u16)(256u - mix);
    u8 boost = (u8)(state->pulse_glow >> 1);

    NGCopperBegin(&state->copper, 0, NG_COPPER_RESET_NONE);
    for (u8 i = 0; i < 12; i++) {
        u16 r = (u16)((NGMulu16(BG_BRIGHT_R[i], inv) + NGMulu16(BG_MUFFLE_R[i], mix)) >> 8) + boost;
        u16 g = (u16)((NGMulu16(BG_BRIGHT_G[i], inv) + NGMulu16(BG_MUFFLE_G[i], mix)) >> 8) +
                (u16)(boost >> 1);
        u16 b = (u16)((NGMulu16(BG_BRIGHT_B[i], inv) + NGMulu16(BG_MUFFLE_B[i], mix)) >> 8) + boost;
        if (r > 31)
            r = 31;
        if (g > 31)
            g = 31;
        if (b > 31)
            b = 31;

        NGCopperSetBackdrop(&state->copper, NG_RGB((u8)r, (u8)g, (u8)b));
        if (i + 1u < 12) {
            NGCopperAdvanceLines(&state->copper, 18);
        }
    }
    NGCopperCommit(&state->copper);
}

static void push_meter_column(s16 center_x, s16 base_y, u8 level_100, u32 tile, u8 pal,
                              u32 peak_tile, u8 peak_pal) {
    /* Draw up to MAX_BLOCKS stacked 16x16 blocks scaling with level_100 (0..100) */
    for (u8 b = 0; b < MAX_BLOCKS; b++) {
        u8 thresh = (u8)(b * 20u + 4u);
        if (level_100 < thresh) {
            break;
        }
        u8 rem = (u8)(level_100 - thresh);
        u8 sh = (rem >= 16) ? 15u : (u8)(7u + (rem >> 1));
        u8 sv = (rem >= 16) ? 240u : (u8)(120u + (rem << 3));
        u8 is_top = (b == MAX_BLOCKS - 1u) ? 1u : 0u;
        s16 half_w = (s16)((sh + 1u) >> 1);
        s16 sy = (s16)(base_y - (s16)(b * 16) - 16);
        NGSpriteBatchPushScaled((s16)(center_x - half_w), sy, is_top ? peak_tile : tile,
                                is_top ? peak_pal : pal, sh, sv);
    }
}

static void set_menu_open(u8 open) {
    state->menu_open = open;
    if (open) {
        NGEnginePause();
        NGPalSetBackdrop(NG_RGB(3, 1, 8));
        NGFixClear(0, 0, 40, 28);
    } else {
        NGEngineResume();
        draw_static_labels();
        draw_status_line();
    }
}

void BeatSyncDemoInit(void) {
    state = NG_ARENA_ALLOC(&ng_arena_state, BeatSyncDemoState);
    state->switch_target = 0;
    state->menu_open = 0;
    state->music_paused_user = 0;
    state->fm_filter = 0;
    state->cur_beat = 0;
    state->fm_level = 40;
    state->drum_level = 40;
    state->ssg_level = 30;
    state->pulse_glow = 0;
    state->frame = 0;
    state->total_fm_hits = 0;
    state->total_drum_hits = 0;
    state->total_ssg_hits = 0;
    state->last_hud_beat = 0xFF;
    state->last_hud_filter = 0xFF;
    state->last_hud_paused = 0xFF;

    NGCameraSetPos(0, 0);
    NGCameraSetZoom(NG_CAM_ZOOM_100);
    NGPalSetBackdrop(NG_RGB(3, 1, 8));

    /* Hardware auto-animated crystal pulsing in the center on every beat/drum */
    NGAutoAnimSetDisable(0);
    NGAutoAnimSetSpeed(6);
    state->center_orb = NGActorCreate(&NGVisualAsset_crystal_auto4);
    NGActorSetAnchor(state->center_orb, NG_ANCHOR_CENTER);
    NGActorAddToScene(state->center_orb, FIX(160), FIX(112), 20);
    NGActorSetScale(state->center_orb, 200, 200);

    NGCopperListInit(&state->copper, state->copper_buf0, state->copper_buf1, BS_COPPER_CAP);
    build_copper_backdrop();

    /* Start downtown.yaml sequenced FM + SSG + ADPCM-A drums track with bright FM */
    NGAudioSetFMFilter(0);
    NGSongPlay(0);

    state->menu = NGMenuCreateDefault(&ng_arena_state, 10);
    NGSceneMenuInit(&state->scene_menu, state->menu, "BEAT VISUALIZER");
    NGSceneMenuAddAction(&state->scene_menu, ACT_RESUME, "Resume");
    NGSceneMenuAddAction(&state->scene_menu, ACT_UNDERWATER, "Toggle Underwater");
    NGSceneMenuAddAction(&state->scene_menu, ACT_PAUSE_SONG, "Pause/Resume Song");
    NGSceneMenuBuild(&state->scene_menu);
    NGMenuSetDefaultSounds(state->menu);
    NGEngineSetActiveMenu(state->menu);

    draw_static_labels();
    draw_status_line();
    NGDebugSetEnabled(1);
    NGDebugResetPeaks();
}

u8 BeatSyncDemoUpdate(void) {
    if (NGInputPressed(NG_PLAYER_1, NG_BTN_START)) {
        if (state->menu_open) {
            NGMenuHide(state->menu);
            set_menu_open(0);
        } else {
            set_menu_open(1);
            NGSceneMenuReset(&state->scene_menu);
            NGMenuShow(state->menu);
        }
    }

    NGMenuUpdate(state->menu);

    if (state->menu_open) {
        NGSceneMenuEvent ev = NGSceneMenuUpdate(&state->scene_menu);
        if (ev.kind == NG_SCENE_MENU_SWITCH) {
            NGMenuHide(state->menu);
            set_menu_open(0);
            state->switch_target = ev.scene;
        } else if (ev.kind == NG_SCENE_MENU_CLOSED) {
            NGMenuHide(state->menu);
            set_menu_open(0);
        } else if (ev.kind == NG_SCENE_MENU_ACTION) {
            switch (ev.action) {
                case ACT_RESUME:
                    NGMenuHide(state->menu);
                    set_menu_open(0);
                    break;
                case ACT_UNDERWATER:
                    state->fm_filter = (state->fm_filter >= 24) ? 0u : 44u;
                    NGAudioSetFMFilter(state->fm_filter);
                    NGMenuHide(state->menu);
                    set_menu_open(0);
                    break;
                case ACT_PAUSE_SONG:
                    state->music_paused_user = !state->music_paused_user;
                    if (state->music_paused_user)
                        NGMusicPause();
                    else
                        NGMusicResume();
                    NGMenuHide(state->menu);
                    set_menu_open(0);
                    break;
            }
        }
        return state->switch_target;
    }

    state->frame++;

    /* Live FM Modulator Low-Pass Filter control via Up/Down or A toggle */
    u8 new_filter = state->fm_filter;
    if (NGInputHeld(NG_PLAYER_1, NG_BTN_UP) && new_filter < 63) {
        new_filter++;
    } else if (NGInputHeld(NG_PLAYER_1, NG_BTN_DOWN) && new_filter > 0) {
        new_filter--;
    }
    if (NGInputPressed(NG_PLAYER_1, NG_BTN_A)) {
        new_filter = (state->fm_filter >= 24) ? 0u : 44u;
    }
    if (new_filter != state->fm_filter) {
        state->fm_filter = new_filter;
        NGAudioSetFMFilter(state->fm_filter);
    }

    if (NGInputPressed(NG_PLAYER_1, NG_BTN_B)) {
        state->music_paused_user = !state->music_paused_user;
        if (state->music_paused_user) {
            NGMusicPause();
        } else {
            NGMusicResume();
        }
    }

    /* Poll real-time Z80 beat + channel triggers every frame */
    NGAudioBeat beat;
    if (NGAudioPollBeat(&beat)) {
        state->cur_beat = beat.beat;
        if (beat.fm_hit) {
            state->fm_level = 100;
            state->total_fm_hits++;
        }
        if (beat.drum_hit) {
            state->drum_level = 100;
            state->total_drum_hits++;
            if (state->pulse_glow < 10) {
                state->pulse_glow = 10;
            }
        }
        if (beat.ssg_hit) {
            state->ssg_level = 100;
            state->total_ssg_hits++;
        }
        if (beat.bar_edge) {
            state->pulse_glow = 16;
        } else if (beat.beat_edge && state->pulse_glow < 12) {
            state->pulse_glow = 12;
        }
    }

    /* Smooth visual energy decay */
    if (state->fm_level > 3)
        state->fm_level = (u8)(state->fm_level - 3);
    else
        state->fm_level = 0;

    if (state->drum_level > 4)
        state->drum_level = (u8)(state->drum_level - 4);
    else
        state->drum_level = 0;

    if (state->ssg_level > 3)
        state->ssg_level = (u8)(state->ssg_level - 3);
    else
        state->ssg_level = 0;

    if (state->pulse_glow > 0) {
        state->pulse_glow--;
    }

    /* Beat-synced squash-and-stretch on center plasma crystal */
    u16 sc_base = (u16)(176u + ((u16)state->pulse_glow * 5u));
    u16 sc_x = sc_base;
    u16 sc_y = (u16)(176u + ((u16)(state->drum_level >> 1)));
    if (sc_x > 255)
        sc_x = 255;
    if (sc_y > 255)
        sc_y = 255;
    NGActorSetScale(state->center_orb, sc_x, sc_y);

    /* Update NeoCopper beat-reactive & filter-tinted backdrop */
    build_copper_backdrop();

    /* Draw 4 equalizer towers (FM, DRUM, SSG, LIVE LPF) via NGSpriteBatchPushScaled */
    u32 pillar_tile = NGVisualAsset_pillar_3d.tilemap[0];
    u8 pillar_pal = NGVisualAsset_pillar_3d.palette;
    u32 claw_tile = NGVisualAsset_boss_claw.tilemap[0];
    u8 claw_pal = NGVisualAsset_boss_claw.palette;
    u32 tail_tile = NGVisualAsset_boss_tail.tilemap[0];
    u8 tail_pal = NGVisualAsset_boss_tail.palette;
    u32 joint_tile = NGVisualAsset_boss_joint.tilemap[0];
    u8 joint_pal = NGVisualAsset_boss_joint.palette;

    u8 lpf_level = (u8)((NGMulu16(state->fm_filter, 100u)) >> 6);
    push_meter_column(56, 152, state->fm_level, pillar_tile, pillar_pal, claw_tile, claw_pal);
    push_meter_column(112, 152, state->drum_level, claw_tile, claw_pal, claw_tile, claw_pal);
    push_meter_column(208, 152, state->ssg_level, tail_tile, tail_pal, claw_tile, claw_pal);
    push_meter_column(264, 152, lpf_level, joint_tile, joint_pal, tail_tile, tail_pal);

    /* Draw 8-beat step sequencer orb row across y = 186 */
    for (u8 b = 0; b < 8; b++) {
        u8 active = (b == state->cur_beat) ? 1u : 0u;
        u8 downbeat = ((b & 3u) == 0u) ? 1u : 0u;
        u8 sh = active ? 15u : (downbeat ? 11u : 9u);
        u8 sv = (u8)((((u16)sh + 1u) << 4) - 1u);
        s16 cx = (s16)(62 + (s16)(b * 28));
        s16 cy = 186;
        u32 orb_t = active ? claw_tile : (downbeat ? joint_tile : tail_tile);
        u8 orb_p = active ? claw_pal : (downbeat ? joint_pal : tail_pal);
        NGSpriteBatchPushScaled((s16)(cx - ((sh + 1) >> 1)), (s16)(cy - ((sv + 1) >> 5)), orb_t,
                                orb_p, sh, sv);
    }

    if (state->cur_beat != state->last_hud_beat || state->fm_filter != state->last_hud_filter ||
        state->music_paused_user != state->last_hud_paused) {
        draw_status_line();
    }

    NGDebugDrawHUD(26);
    return state->switch_target;
}

void BeatSyncDemoCleanup(void) {
    NGCopperDisable();
    NGEngineResume();
    NGAutoAnimSetSpeed(0);

    /* Restore bright FM filter & stop song cleanly on exit */
    NGAudioSetFMFilter(0);
    NGSongStop();

    NGActorRemoveFromScene(state->center_orb);
    NGActorDestroy(state->center_orb);
    NGMenuDestroy(state->menu);
    NGFixClearAll();
}
