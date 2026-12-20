/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file dynlight_demo.c
 * @brief Phase 4B showcase: High-Color backdrop, 60 FPS normal-mapped 3D
 *        palette-space lighting (NGDynLight), and 0-CPU hardware auto-anim.
 *
 * Demonstrates three Phase 4 graphics capabilities simultaneously at 60 FPS:
 * 1. Offline multi-palette High-Color tile compiler (12 clustered palettes =
 *    ~180 simultaneous on-screen colors at zero CPU cost via NG_PAL_PER_TILE).
 * 2. 60 FPS 3D Blinn-Phong normal-mapped dynamic point lighting across a
 *    sculpted 96x96 relief shield and 64x64 metallic sphere (zero extra sprites).
 * 3. LSPC hardware 4-frame auto-animated plasma crystals (0 CPU, 0 VRAM writes).
 */

#include "dynlight_demo.h"
#include "../demo_ids.h"
#include "../scenemenu.h"
#include <actor.h>
#include <camera.h>
#include <debug.h>
#include <dynlight.h>
#include <engine.h>
#include <graphic.h>
#include <ng_arena.h>
#include <ng_color.h>
#include <ng_fix.h>
#include <ng_hardware.h>
#include <ng_input.h>
#include <ng_interrupt.h>
#include <ng_math.h>
#include <ng_palette.h>
#include <scene.h>
#include <ui.h>
#include <progear_assets.h>

#define EMBLEM_X 106
#define EMBLEM_Y 114
#define ORB_X    226
#define ORB_Y    114

#define ACT_RESUME     0
#define ACT_LIGHT_RIG  1
#define ACT_ANIM_SPEED 2

typedef enum { RIG_GOLD_CYAN = 0, RIG_FIRE_STORM, RIG_STUDIO_WHITE, RIG_COUNT } LightRigPreset;

typedef struct DynLightDemoState {
    NGMenuHandle menu;
    NGSceneMenu scene_menu;
    NGGraphic *vista;
    NGActorHandle emblem;
    NGActorHandle orb;
    NGActorHandle crystal_l;
    NGActorHandle crystal_r;
    NGDynLightWorld lights;
    u8 menu_open;
    u8 switch_target;
    u8 manual_light;
    LightRigPreset rig;
    u8 auto_speed_idx;
    u16 frame;
    s16 light0_x;
    s16 light0_y;
    s16 light1_x;
    s16 light1_y;
} DynLightDemoState;

static DynLightDemoState *state;

static const u8 AUTO_SPEEDS[3] = {4, 10, 22};

static const char *rig_label(LightRigPreset r) {
    switch (r) {
        case RIG_GOLD_CYAN:
            return "GOLD+CYAN ";
        case RIG_FIRE_STORM:
            return "FIRE+VIO  ";
        case RIG_STUDIO_WHITE:
            return "STUDIO WHT";
        default:
            return "DUAL      ";
    }
}

static void draw_header(void) {
    NGTextPrint(NGFixLayoutAlign(NG_ALIGN_CENTER, NG_ALIGN_TOP), 0, "HIGHCOLOR + 3D NORMAL LIGHT");
    NGTextPrint(NGFixLayoutXY(2, 4), 0, "180-COL BG  RIG:");
    NGTextPrint(NGFixLayoutXY(18, 4), 0, rig_label(state->rig));
    NGTextPrint(NGFixLayoutOffset(NG_ALIGN_LEFT, NG_ALIGN_BOTTOM, 1, -1), 0,
                "DPAD:MOVE LIGHT  A:RIG  B:AUTOSPD");
}

static void apply_light_rig(void) {
    switch (state->rig) {
        case RIG_GOLD_CYAN:
            NGDynLightSetAmbient(&state->lights, 4, 4, 7);
            NGDynLightSetPoint(&state->lights, 0, state->light0_x, state->light0_y, 58, 31, 22, 8,
                               220);
            NGDynLightSetPoint(&state->lights, 1, state->light1_x, state->light1_y, 54, 6, 26, 31,
                               200);
            break;
        case RIG_FIRE_STORM:
            NGDynLightSetAmbient(&state->lights, 5, 2, 4);
            NGDynLightSetPoint(&state->lights, 0, state->light0_x, state->light0_y, 52, 31, 10, 3,
                               230);
            NGDynLightSetPoint(&state->lights, 1, state->light1_x, state->light1_y, 56, 24, 6, 31,
                               210);
            break;
        case RIG_STUDIO_WHITE:
        default:
            NGDynLightSetAmbient(&state->lights, 5, 5, 6);
            NGDynLightSetPoint(&state->lights, 0, state->light0_x, state->light0_y, 64, 31, 31, 30,
                               250);
            NGDynLightSetPoint(&state->lights, 1, state->light1_x, state->light1_y, 64, 18, 22, 31,
                               220);
            break;
    }
}

static void set_menu_open(u8 open) {
    state->menu_open = open;
    if (open) {
        NGEnginePause();
        NGFixClear(0, 0, 40, 28);
    } else {
        NGEngineResume();
        draw_header();
    }
}

void DynLightDemoInit(void) {
    state = NG_ARENA_ALLOC(&ng_arena_state, DynLightDemoState);
    state->switch_target = 0;
    state->menu_open = 0;
    state->manual_light = 0;
    state->rig = RIG_GOLD_CYAN;
    state->auto_speed_idx = 0;
    state->frame = 0;
    state->light0_x = 160;
    state->light0_y = 84;
    state->light1_x = 160;
    state->light1_y = 148;

    NGCameraSetPos(0, 0);
    NGCameraSetZoom(NG_CAM_ZOOM_100);
    NGPalSetBackdrop(NG_COLOR_BLACK);

    /* Configure LSPC hardware auto-animation speed (0 CPU / 0 VRAM writes per frame!) */
    NGAutoAnimSetDisable(0);
    NGAutoAnimSetSpeed(AUTO_SPEEDS[state->auto_speed_idx]);

    /* 180-color High-Color backdrop: 12 clustered palettes via NG_PAL_PER_TILE */
    NGGraphicConfig vista_cfg = {
        .width = 320,
        .height = 224,
        .tile_mode = NG_GRAPHIC_TILE_CLIP,
        .layer = NG_GRAPHIC_LAYER_BACKGROUND,
        .z_order = 0,
        .chain_mode = NG_GRAPHIC_CHAIN_ON,
    };
    state->vista = NGGraphicCreate(&vista_cfg);
    NGGraphicSetSource(state->vista, &NGVisualAsset_highcolor_vista, NG_PAL_PER_TILE);
    NGGraphicSetPosition(state->vista, 0, 0);
    NGGraphicSetVisible(state->vista, 1);

    /* 3D normal-mapped sculpted temple emblem (left) and metallic sphere (right) */
    state->emblem = NGActorCreate(&NGVisualAsset_emblem_lit);
    NGActorSetAnchor(state->emblem, NG_ANCHOR_CENTER);
    NGActorAddToScene(state->emblem, FIX(EMBLEM_X), FIX(EMBLEM_Y), 20);

    state->orb = NGActorCreate(&NGVisualAsset_orb_lit);
    NGActorSetAnchor(state->orb, NG_ANCHOR_CENTER);
    NGActorAddToScene(state->orb, FIX(ORB_X), FIX(ORB_Y), 20);

    /* Hardware 4-frame auto-animated plasma crystals flanking the display */
    state->crystal_l = NGActorCreate(&NGVisualAsset_crystal_auto4);
    NGActorSetAnchor(state->crystal_l, NG_ANCHOR_CENTER);
    NGActorAddToScene(state->crystal_l, FIX(26), FIX(128), 30);

    state->crystal_r = NGActorCreate(&NGVisualAsset_crystal_auto4);
    NGActorSetAnchor(state->crystal_r, NG_ANCHOR_CENTER);
    NGActorAddToScene(state->crystal_r, FIX(294), FIX(128), 30);

    NGDynLightWorldInit(&state->lights, 4, 4, 7);
    apply_light_rig();
    NGDynLightApply(&state->lights, &NGDynLightMat_emblem_lit, EMBLEM_X, EMBLEM_Y);
    NGDynLightApply(&state->lights, &NGDynLightMat_orb_lit, ORB_X, ORB_Y);

    state->menu = NGMenuCreateFix(&ng_arena_state, 10);
    NGMenuSetUseHardwareShadow(state->menu, 1);
    NGSceneMenuInit(&state->scene_menu, state->menu, "DYN LIGHTING");
    NGSceneMenuAddAction(&state->scene_menu, ACT_RESUME, "Resume");
    NGSceneMenuAddAction(&state->scene_menu, ACT_LIGHT_RIG, "Next Light Rig");
    NGSceneMenuAddAction(&state->scene_menu, ACT_ANIM_SPEED, "Cycle AutoAnim");
    NGSceneMenuBuild(&state->scene_menu);
    NGMenuSetDefaultSounds(state->menu);
    NGEngineSetActiveMenu(state->menu);

    draw_header();
    NGDebugSetEnabled(1);
    NGDebugResetPeaks();
}

u8 DynLightDemoUpdate(void) {
    if (NGInputPressed(NG_PLAYER_1, NG_BTN_START)) {
        if (state->menu_open) {
            NGMenuHide(state->menu);
            set_menu_open(0);
        } else {
            NGSceneMenuReset(&state->scene_menu);
            NGMenuShow(state->menu);
            set_menu_open(1);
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
                case ACT_LIGHT_RIG:
                    state->rig = (LightRigPreset)(state->rig + 1);
                    if (state->rig >= RIG_COUNT) {
                        state->rig = RIG_GOLD_CYAN;
                    }
                    break;
                case ACT_ANIM_SPEED:
                    state->auto_speed_idx++;
                    if (state->auto_speed_idx >= 3) {
                        state->auto_speed_idx = 0;
                    }
                    NGAutoAnimSetSpeed(AUTO_SPEEDS[state->auto_speed_idx]);
                    break;
            }
        }
        return state->switch_target;
    }

    state->frame++;

    /* Move primary point light with D-pad, or auto-orbit smoothly in figure-8 */
    s8 dx = NGInputGetX(NG_PLAYER_1);
    s8 dy = NGInputGetY(NG_PLAYER_1);
    if (dx != 0 || dy != 0) {
        state->manual_light = 1;
        state->light0_x = (s16)(state->light0_x + dx * 3);
        state->light0_y = (s16)(state->light0_y + dy * 3);
        if (state->light0_x < 16)
            state->light0_x = 16;
        else if (state->light0_x > 304)
            state->light0_x = 304;
        if (state->light0_y < 32)
            state->light0_y = 32;
        else if (state->light0_y > 196)
            state->light0_y = 196;
    } else if (!state->manual_light) {
        angle_t a0 = (angle_t)(state->frame * 2);
        angle_t a0_y = (angle_t)(state->frame * 4);
        state->light0_x = (s16)(164 + ((NGCos(a0) * 108) >> FIX_SHIFT));
        state->light0_y = (s16)(112 + ((NGSin(a0_y) * 58) >> FIX_SHIFT));
    }

    /* Secondary counter-orbiting fill light */
    angle_t a1 = (angle_t)(128 - state->frame);
    state->light1_x = (s16)(164 + ((NGCos(a1) * 116) >> FIX_SHIFT));
    state->light1_y = (s16)(114 + ((NGSin(a1) * 66) >> FIX_SHIFT));

    if (NGInputPressed(NG_PLAYER_1, NG_BTN_A)) {
        state->rig = (LightRigPreset)(state->rig + 1);
        if (state->rig >= RIG_COUNT) {
            state->rig = RIG_GOLD_CYAN;
        }
        draw_header();
    }
    if (NGInputPressed(NG_PLAYER_1, NG_BTN_B)) {
        state->auto_speed_idx++;
        if (state->auto_speed_idx >= 3) {
            state->auto_speed_idx = 0;
        }
        NGAutoAnimSetSpeed(AUTO_SPEEDS[state->auto_speed_idx]);
    }

    /* Recompute both 3D normal-mapped palettes at 60 FPS (queued atomically for VBlank!) */
    apply_light_rig();
    NGDynLightApply(&state->lights, &NGDynLightMat_emblem_lit, EMBLEM_X, EMBLEM_Y);
    NGDynLightApply(&state->lights, &NGDynLightMat_orb_lit, ORB_X, ORB_Y);

    /* Render glowing point-light markers via zero-overhead NGSpriteBatch */
    u32 glow_tile = NGVisualAsset_bullet.tilemap[0];
    u8 p0 = (state->rig == RIG_FIRE_STORM)
                ? NGPAL_BALL_RED
                : ((state->rig == RIG_STUDIO_WHITE) ? NGPAL_BALL_WHITE : NGPAL_BALL_YELLOW);
    u8 p1 = (state->rig == RIG_FIRE_STORM) ? NGPAL_BALL_MAGENTA : NGPAL_BALL_CYAN;
    NGSpriteBatchPushScaled((s16)(state->light0_x - 8), (s16)(state->light0_y - 8), glow_tile, p0,
                            14, 224);
    NGSpriteBatchPushScaled((s16)(state->light1_x - 6), (s16)(state->light1_y - 6), glow_tile, p1,
                            10, 168);

    NGDebugDrawHUD(26);
    return state->switch_target;
}

void DynLightDemoCleanup(void) {
    NGEngineResume();
    NGAutoAnimSetSpeed(0);

    NGActorRemoveFromScene(state->crystal_r);
    NGActorDestroy(state->crystal_r);
    NGActorRemoveFromScene(state->crystal_l);
    NGActorDestroy(state->crystal_l);
    NGActorRemoveFromScene(state->orb);
    NGActorDestroy(state->orb);
    NGActorRemoveFromScene(state->emblem);
    NGActorDestroy(state->emblem);
    NGGraphicDestroy(state->vista);
    NGMenuDestroy(state->menu);
    NGFixClearAll();
}
