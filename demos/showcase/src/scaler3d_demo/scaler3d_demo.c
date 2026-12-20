/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file scaler3d_demo.c
 * @brief Phase 4D showcase: 60 FPS 3D Super-Scaler Canyon & C-ROM Flipbook Portal.
 *
 * Demonstrates three Phase 4 systems in a Space Harrier / After Burner flight:
 * 1. Division-free 3D Super-Scaler projection & back-to-front Z-sorting (NG3DScene)
 *    with interactive camera banking/roll shear across 28+ receding 3D objects.
 * 2. 360-degree H-mirror turntable drones (NG3DSelectYawFrame) rotating smoothly
 *    in 3D using half the C-ROM tiles via hardware SCB1 horizontal flip.
 * 3. 16-frame 64x64 C-ROM Flipbook dimensional vortex portal (NGFlipbook) streamed
 *    at 30-60 FPS with zero RAM decompression above a NeoCopper perspective floor.
 */

#include "scaler3d_demo.h"
#include "../demo_ids.h"
#include "../scenemenu.h"
#include <actor.h>
#include <camera.h>
#include <debug.h>
#include <engine.h>
#include <flipbook.h>
#include <graphic.h>
#include <ng_arena.h>
#include <ng_color.h>
#include <ng_copper.h>
#include <ng_fix.h>
#include <ng_hardware.h>
#include <ng_input.h>
#include <ng_interrupt.h>
#include <ng_math.h>
#include <ng_palette.h>
#include <scaler3d.h>
#include <scene.h>
#include <ui.h>
#include <progear_assets.h>

#define ACT_RESUME 0
#define ACT_BOOST  1
#define ACT_FIRE   2

#define HORIZON_Y      92
#define S3D_COPPER_CAP 48
#define NUM_GATES      8
#define GATE_SPACING_Z 32
#define NUM_DRONES     6
#define MAX_LASERS     6
#define LASER_SPAWN_DZ 20 /* NG_INV_Z_LUT[20] = 410; 256*256/410 = 160 */
#define LASER_SPEED    10
#define GROUND_BANDS   20

typedef struct LaserBolt {
    s16 wx;
    s16 wy;
    s32 wz;
    u8 active;
} LaserBolt;

typedef struct Scaler3DDemoState {
    NGMenuHandle menu;
    NGSceneMenu scene_menu;
    NGGraphic *portal_gfx;
    NGActorHandle ship_actor;
    NGFlipbook portal_fb;
    NGCopperList copper;
    NGCopperCmd copper_buf0[S3D_COPPER_CAP];
    NGCopperCmd copper_buf1[S3D_COPPER_CAP];
    NG3DCamera cam;
    NG3DScene scene3d;
    s32 drone_z[NUM_DRONES];
    LaserBolt lasers[MAX_LASERS];
    u8 menu_open;
    u8 switch_target;
    u8 boost;
    u8 manual_steer;
    u16 frame;
    s16 steer_x;
    s16 steer_y;
} Scaler3DDemoState;

static Scaler3DDemoState *state;

/* 8-band deep synthwave twilight sky gradient (lines 0..91) */
static const u16 SKY_COLORS[8] = {
    NG_RGB(2, 1, 6),   NG_RGB(4, 2, 10),  NG_RGB(7, 3, 15),   NG_RGB(11, 4, 19),
    NG_RGB(16, 5, 22), NG_RGB(22, 7, 23), NG_RGB(28, 10, 20), NG_RGB(31, 16, 24),
};

/* Exponentially spaced perspective ground bands (heights sum to 132 lines = 92..223) */
static const u8 GROUND_H[GROUND_BANDS] = {
    2, 2, 2, 3, 3, 3, 4, 4, 5, 5, 6, 7, 8, 9, 10, 11, 11, 12, 12, 13,
};

/* Precomputed perspective depth Z for each ground band (far -> near) */
static const u16 GROUND_Z[GROUND_BANDS] = {
    240, 210, 184, 162, 142, 124, 108, 94, 82, 71, 61, 52, 44, 37, 31, 26, 21, 17, 13, 10,
};

/* Alternating synthwave neon perspective floor stripes (dark/light shaded with depth) */
static const u16 FLOOR_A[4] = {
    NG_RGB(5, 4, 14),
    NG_RGB(7, 6, 18),
    NG_RGB(9, 8, 23),
    NG_RGB(11, 10, 28),
};
static const u16 FLOOR_B[4] = {
    NG_RGB(10, 3, 18),
    NG_RGB(15, 5, 23),
    NG_RGB(20, 7, 27),
    NG_RGB(25, 9, 30),
};

static void draw_header(void) {
    NGTextPrint(NGFixLayoutAlign(NG_ALIGN_CENTER, NG_ALIGN_TOP), 0,
                "3D SUPER-SCALER + C-ROM FLIPBOOK");
    NGTextPrint(NGFixLayoutXY(2, 4), 0, "Z-SORT:32  1/Z LUT  BOOST:");
    NGTextPrint(NGFixLayoutXY(28, 4), 0, state->boost ? "HYPER!" : "CRUISE");
    NGTextPrint(NGFixLayoutOffset(NG_ALIGN_LEFT, NG_ALIGN_BOTTOM, 1, -1), 0,
                "DPAD:FLY  A:LASER  B:BOOST");
}

static void build_copper_horizon(void) {
    NGCopperBegin(&state->copper, 0, NG_COPPER_RESET_NONE);

    /* Sky gradient bands (lines 0..88) */
    NGCopperSetBackdrop(&state->copper, SKY_COLORS[0]);
    for (u8 i = 1; i < 8; i++) {
        NGCopperAdvanceLines(&state->copper, 12);
        NGCopperSetBackdrop(&state->copper, SKY_COLORS[i]);
    }

    /* Glowing cyan-white horizon razor seam (lines 84..91 -> 4 + 4 lines) */
    NGCopperAdvanceLines(&state->copper, 4);
    NGCopperSetBackdrop(&state->copper, state->boost ? NG_RGB(18, 31, 31) : NG_RGB(12, 26, 31));
    NGCopperAdvanceLines(&state->copper, 4);

    /* Perspective ground stripes scrolling toward camera in sync with cam.z */
    u16 z_phase = (u16)(state->cam.z & 0xFFFFu);
    for (u8 b = 0; b < GROUND_BANDS; b++) {
        u16 stripe = (u16)((GROUND_Z[b] + z_phase) >> 4);
        u8 shade = (u8)(b >> 2);
        if (shade > 3) {
            shade = 3;
        }
        NGColor col = (stripe & 1u) ? FLOOR_B[shade] : FLOOR_A[shade];
        NGCopperSetBackdrop(&state->copper, col);
        if (b + 1u < GROUND_BANDS) {
            NGCopperAdvanceLines(&state->copper, GROUND_H[b]);
        }
    }

    NGCopperCommit(&state->copper);
}

static void scaler3d_vblank_sky(void) {
    /* Lock top-of-frame sky backdrop in VBlank so bottom floor color never leaks into line 0 */
    NGPalSetBackdrop(SKY_COLORS[0]);
}

static void fire_twin_lasers(void) {
    /* Compute exact screen position of the player starfighter's left & right wing cannons
     * and invert NG3DProject at dz = LASER_SPAWN_DZ (20 -> inv=410 -> scale factor 160/256)
     * so laser bolts visibly launch straight out of the ship's wingtips! */
    s16 ship_x = (s16)(160 + (state->steer_x >> 1));
    s16 ship_y = (s16)(176 - ((state->steer_y - 30) >> 1));
    s16 gun_sy = (s16)(ship_y - 6);
    s16 ry = (s16)(-NGMuls16((s16)(gun_sy - HORIZON_Y), 160) >> 8);
    s16 wy = (s16)(state->cam.y + ry);

    u8 spawned = 0;
    for (u8 i = 0; i < MAX_LASERS && spawned < 2; i++) {
        if (!state->lasers[i].active) {
            s16 gun_sx = (s16)(ship_x + ((spawned == 0) ? -14 : 14));
            s16 rx = (s16)(NGMuls16((s16)(gun_sx - 160), 160) >> 8);
            state->lasers[i].active = 1;
            state->lasers[i].wx = (s16)(state->cam.x + rx);
            state->lasers[i].wy = wy;
            state->lasers[i].wz = state->cam.z + LASER_SPAWN_DZ;
            spawned++;
        }
    }
}

static void set_menu_open(u8 open) {
    state->menu_open = open;
    if (open) {
        NGEnginePause();
        NGPalSetBackdrop(SKY_COLORS[0]);
        NGFixClear(0, 0, 40, 28);
    } else {
        NGEngineResume();
        draw_header();
    }
}

void Scaler3DDemoInit(void) {
    state = NG_ARENA_ALLOC(&ng_arena_state, Scaler3DDemoState);
    state->switch_target = 0;
    state->menu_open = 0;
    state->boost = 0;
    state->manual_steer = 0;
    state->frame = 0;
    state->steer_x = 0;
    state->steer_y = 30;

    for (u8 i = 0; i < MAX_LASERS; i++) {
        state->lasers[i].active = 0;
    }
    for (u8 d = 0; d < NUM_DRONES; d++) {
        state->drone_z[d] = 36 + (s32)d * 36;
    }

    NGCameraSetPos(0, 0);
    NGCameraSetZoom(NG_CAM_ZOOM_100);
    NGPalSetBackdrop(SKY_COLORS[0]);

    /* 3D Super-Scaler camera (steady level horizon matching the Copper floor) */
    NG3DCameraInit(&state->cam, HORIZON_Y);
    state->cam.y = 30;
    state->cam.focal = 256;
    state->cam.roll = 0;

    /* Player delta starfighter cruising in the foreground */
    state->ship_actor = NGActorCreate(&NGVisualAsset_ship_3d);
    NGActorSetAnchor(state->ship_actor, NG_ANCHOR_CENTER);
    NGActorAddToScene(state->ship_actor, FIX(160), FIX(176), 30);

    /* 16-frame 64x64 C-ROM Flipbook dimensional vortex portal at the canyon horizon */
    NGGraphicConfig pcfg = {
        .width = 64,
        .height = 64,
        .tile_mode = NG_GRAPHIC_TILE_CLIP,
        .layer = NG_GRAPHIC_LAYER_BACKGROUND,
        .z_order = 10,
        .chain_mode = NG_GRAPHIC_CHAIN_ON,
    };
    state->portal_gfx = NGGraphicCreate(&pcfg);
    NGGraphicSetSource(state->portal_gfx, &NGVisualAsset_portal_flipbook,
                       NGVisualAsset_portal_flipbook.palette);
    NGGraphicSetPosition(state->portal_gfx, 128, 30);
    NGGraphicSetVisible(state->portal_gfx, 1);

    /* Stream 16-frame portal at 30 FPS (128 = 0.5 frames/tick; 256 = 60 FPS on boost) */
    NGFlipbookInit(&state->portal_fb, state->portal_gfx, &NGVisualAsset_portal_flipbook, 128,
                   NG_FLIPBOOK_LOOP);

    NGCopperListInit(&state->copper, state->copper_buf0, state->copper_buf1, S3D_COPPER_CAP);
    build_copper_horizon();
    NGInterruptSetVBlankHandler(scaler3d_vblank_sky);

    state->menu = NGMenuCreateDefault(&ng_arena_state, 10);
    NGSceneMenuInit(&state->scene_menu, state->menu, "SUPER-SCALER 3D");
    NGSceneMenuAddAction(&state->scene_menu, ACT_RESUME, "Resume");
    NGSceneMenuAddAction(&state->scene_menu, ACT_BOOST, "Toggle Boost");
    NGSceneMenuAddAction(&state->scene_menu, ACT_FIRE, "Fire Lasers");
    NGSceneMenuBuild(&state->scene_menu);
    NGMenuSetDefaultSounds(state->menu);
    NGEngineSetActiveMenu(state->menu);

    draw_header();
    NGDebugSetEnabled(1);
    NGDebugResetPeaks();
}

u8 Scaler3DDemoUpdate(void) {
    /* Update debug HUD early during sky lines so it never crowds late-frame VBlank */
    if (!state->menu_open) {
        NGDebugDrawHUD(26);
    }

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
                case ACT_BOOST:
                    state->boost = !state->boost;
                    NGFlipbookSetSpeed(&state->portal_fb, state->boost ? 256 : 128);
                    break;
                case ACT_FIRE:
                    NGMenuHide(state->menu);
                    set_menu_open(0);
                    fire_twin_lasers();
                    break;
            }
        }
        return state->switch_target;
    }

    state->frame++;

    if (NGInputPressed(NG_PLAYER_1, NG_BTN_A)) {
        fire_twin_lasers();
    }
    if (NGInputPressed(NG_PLAYER_1, NG_BTN_B)) {
        state->boost = !state->boost;
        NGFlipbookSetSpeed(&state->portal_fb, state->boost ? 256 : 128);
        draw_header();
    }

    /* Flight steering (steady horizon so grounded pillars never bob against floor stripes) */
    s8 dx = NGInputGetX(NG_PLAYER_1);
    s8 dy = NGInputGetY(NG_PLAYER_1);
    if (dx != 0 || dy != 0) {
        state->manual_steer = 1;
        state->steer_x = (s16)(state->steer_x + dx * 2);
        state->steer_y = (s16)(state->steer_y - dy * 2);
        if (state->steer_x < -46)
            state->steer_x = -46;
        else if (state->steer_x > 46)
            state->steer_x = 46;
        if (state->steer_y < 18)
            state->steer_y = 18;
        else if (state->steer_y > 54)
            state->steer_y = 54;
    } else if (!state->manual_steer) {
        /* Gentle horizontal canyon weave at constant altitude */
        angle_t a = (angle_t)(state->frame);
        state->steer_x = (s16)(NGMuls16(28, (s16)(NGSin(a) >> 8)) >> 8);
        state->steer_y = 30;
    }

    /* Advance forward along endless 3D canyon */
    s32 speed_z = state->boost ? 4 : 2;
    state->cam.z += speed_z;
    state->cam.x = state->steer_x;
    state->cam.y = state->steer_y;
    state->cam.roll = 0;

    /* Move player delta starfighter smoothly in foreground matching flight steering */
    s16 ship_x = (s16)(160 + (state->steer_x >> 1));
    s16 ship_y = (s16)(176 - ((state->steer_y - 30) >> 1));
    NGActorSetPos(state->ship_actor, FIX(ship_x), FIX(ship_y));

    /* Stream 16-frame 64x64 C-ROM Flipbook portal at horizon (parallax-shifted) */
    NGFlipbookUpdate(&state->portal_fb);
    s16 portal_x = (s16)(128 - (state->steer_x >> 2));
    s16 portal_y = (s16)(26 + ((state->steer_y - 30) >> 2));
    NGGraphicSetPosition(state->portal_gfx, portal_x, portal_y);

    /* Update NeoCopper rushing perspective floor bands */
    build_copper_horizon();

    /* Collect all 3D sprites for Z-sorted Super-Scaler projection */
    NG3DSceneBegin(&state->scene3d, &state->cam);

    /* 1. Twin rows of 8 ground-locked cyber-canyon pylons pushed far-to-near (pre-sorted!)
     * so NG3DSceneFlush runs in O(N) best-case time on 68000! */
    u32 pillar_tile = NGVisualAsset_pillar_3d.tilemap[0];
    u8 pillar_pal = NGVisualAsset_pillar_3d.palette;
    s32 first_gate_z = (state->cam.z & ~(s32)(GATE_SPACING_Z - 1)) + GATE_SPACING_Z;
    for (s8 g = NUM_GATES - 1; g >= 0; g--) {
        s32 gz = first_gate_z + ((s32)g << 5);
        NG3DScenePushGrounded(&state->scene3d, -82, -18, gz, pillar_tile, pillar_pal, 340);
        NG3DScenePushGrounded(&state->scene3d, 82, -18, gz, pillar_tile, pillar_pal, 340);
    }

    /* 2. Six 360-degree spinning turntable recon drones gliding down steady flight lanes */
    u8 drone_pal = NGVisualAsset_drone_360.palette;
    for (u8 d = 0; d < NUM_DRONES; d++) {
        state->drone_z[d] -= 1; /* Drones cruise toward viewer */
        if (state->drone_z[d] < state->cam.z + 12) {
            state->drone_z[d] += 224;
        }
        s32 dz = state->drone_z[d];
        angle_t drift = (angle_t)(state->frame + d * 43);
        s16 wx = (s16)(NGMuls16(40, (s16)(NGSin(drift) >> 8)) >> 8);
        s16 wy = (s16)(14 + (s16)((d & 1u) ? 14 : 0));

        /* Full 360-deg rotation from 5 frames via NG3DSelectYawFrame + H-flip */
        angle_t yaw = (angle_t)(state->frame * 3 + d * 40);
        u8 frame_idx = 0, hflip = 0;
        NG3DSelectYawFrame(yaw, 5, &frame_idx, &hflip);
        u32 tile = NGVisualAsset_drone_360.tilemap[frame_idx];
        if (hflip) {
            tile ^= 0x0001u; /* Hardware SCB1 bit 0 horizontal mirror */
        }
        NG3DScenePush(&state->scene3d, wx, wy, dz, tile, drone_pal, 320);
    }

    /* 3. Player receding 3D laser bolts (render first so spawn frame visibly exits wingtips!) */
    u32 laser_tile = NGVisualAsset_bullet.tilemap[0];
    u8 laser_pal = state->boost ? NGPAL_BALL_CYAN : NGPAL_BALL_YELLOW;
    for (u8 i = 0; i < MAX_LASERS; i++) {
        if (!state->lasers[i].active) {
            continue;
        }
        if (state->lasers[i].wz - state->cam.z > NG_3D_Z_MAX) {
            state->lasers[i].active = 0;
            continue;
        }
        NG3DScenePush(&state->scene3d, state->lasers[i].wx, state->lasers[i].wy,
                      state->lasers[i].wz, laser_tile, laser_pal, 260);
        state->lasers[i].wz += LASER_SPEED;
    }

    /* Back-to-front Z-sort and submit to hardware sprite batch */
    NG3DSceneFlush(&state->scene3d);

    return state->switch_target;
}

void Scaler3DDemoCleanup(void) {
    NGInterruptSetVBlankHandler(0);
    NGCopperDisable();
    NGEngineResume();

    NGActorRemoveFromScene(state->ship_actor);
    NGActorDestroy(state->ship_actor);
    NGGraphicDestroy(state->portal_gfx);
    NGMenuDestroy(state->menu);
    NGFixClearAll();
}
