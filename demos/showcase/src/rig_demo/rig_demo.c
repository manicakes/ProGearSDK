/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file rig_demo.c
 * @brief Phase 4C showcase: Articulated Skeletal FK/IK Boss & Verlet Tail Physics.
 *
 * Demonstrates Treasure / Alien Soldier-style multi-jointed NeoGeo boss tech:
 * 1. Hierarchical FK mecha-wings with phase-delayed organic flapping (NGRig).
 * 2. Real-time analytical 2-bone Inverse Kinematics arms tracking a movable
 *    target reticle with twin opposing elbow bends (NGRigSolveIK2).
 * 3. 10-node 12.4 fixed-point Verlet energy tail reacting to hover motion and
 *    lunge/whip-crack impulses (NGVerletChain).
 * 4. Hardware SCB2 squash-and-stretch breathing/recoil on the armored core
 *    plus a lightweight NeoCopper atmospheric hangar backdrop.
 */

#include "rig_demo.h"
#include "../demo_ids.h"
#include "../scenemenu.h"
#include <actor.h>
#include <camera.h>
#include <debug.h>
#include <engine.h>
#include <graphic.h>
#include <ng_arena.h>
#include <ng_color.h>
#include <ng_copper.h>
#include <ng_fix.h>
#include <ng_hardware.h>
#include <ng_input.h>
#include <ng_math.h>
#include <ng_palette.h>
#include <rig.h>
#include <scene.h>
#include <ui.h>
#include <progear_assets.h>

#define ACT_RESUME 0
#define ACT_LUNGE  1
#define ACT_MODE   2

/* Boss arm segment lengths (pixels) */
#define ARM_UPPER_LEN 36
#define ARM_LOWER_LEN 32

/* Rig part indices */
enum {
    /* Left 2-bone IK arm (5 parts) */
    PART_L_SHOULDER = 0,
    PART_L_UPPER,
    PART_L_ELBOW,
    PART_L_FORE,
    PART_L_CLAW,
    /* Right 2-bone IK arm (5 parts) */
    PART_R_SHOULDER,
    PART_R_UPPER,
    PART_R_ELBOW,
    PART_R_FORE,
    PART_R_CLAW,
    /* Left FK wing (4 parts) */
    PART_LW_0,
    PART_LW_1,
    PART_LW_2,
    PART_LW_3,
    /* Right FK wing (4 parts) */
    PART_RW_0,
    PART_RW_1,
    PART_RW_2,
    PART_RW_3
};

typedef enum { BOSS_TRACK = 0, BOSS_FURY, BOSS_GUARD, BOSS_MODE_COUNT } BossMode;

#define RIG_COPPER_CAP 24

typedef struct RigDemoState {
    NGMenuHandle menu;
    NGSceneMenu scene_menu;
    NGActorHandle core_actor;
    NGCopperList copper;
    NGCopperCmd copper_buf0[RIG_COPPER_CAP];
    NGCopperCmd copper_buf1[RIG_COPPER_CAP];
    NGRig rig;
    NGVerletChain tail;
    u8 menu_open;
    u8 switch_target;
    u8 manual_target;
    BossMode mode;
    u16 frame;
    u8 lunge_timer;
    s16 lunge_ox;
    s16 lunge_oy;
    s16 impact_x;
    s16 impact_y;
    u8 shock_timer;
    s16 boss_x;
    s16 boss_y;
    s16 target_x;
    s16 target_y;
} RigDemoState;

static RigDemoState *state;

/* 14-band dark crimson/indigo atmospheric hangar gradient for NeoCopper */
static const u16 BG_GRADIENT[14] = {
    NG_RGB(3, 1, 7),   NG_RGB(5, 2, 10),  NG_RGB(7, 3, 13),  NG_RGB(10, 4, 15), NG_RGB(13, 5, 16),
    NG_RGB(16, 6, 15), NG_RGB(19, 7, 13), NG_RGB(21, 8, 12), NG_RGB(18, 6, 13), NG_RGB(14, 5, 14),
    NG_RGB(10, 4, 13), NG_RGB(7, 3, 11),  NG_RGB(5, 2, 9),   NG_RGB(3, 1, 6),
};

static const u16 BG_FLASH[14] = {
    NG_RGB(10, 4, 12),  NG_RGB(14, 5, 16),  NG_RGB(18, 7, 18),  NG_RGB(22, 9, 18),
    NG_RGB(26, 11, 16), NG_RGB(29, 13, 14), NG_RGB(31, 15, 12), NG_RGB(31, 16, 12),
    NG_RGB(27, 12, 14), NG_RGB(22, 9, 15),  NG_RGB(17, 7, 14),  NG_RGB(13, 5, 12),
    NG_RGB(9, 4, 10),   NG_RGB(6, 2, 8),
};

static const char *mode_label(BossMode m) {
    switch (m) {
        case BOSS_TRACK:
            return "IK TRACK";
        case BOSS_FURY:
            return "FURY    ";
        case BOSS_GUARD:
            return "GUARD   ";
        default:
            return "TRACK   ";
    }
}

static void draw_header(void) {
    NGTextPrint(NGFixLayoutAlign(NG_ALIGN_CENTER, NG_ALIGN_TOP), 0, "SKELETAL FK/IK + VERLET BOSS");
    NGTextPrint(NGFixLayoutXY(NG_FIX_SAFE_LEFT, 4), 0, "RIG:18  TAIL:10  MODE:");
    NGTextPrint(NGFixLayoutXY(25, 4), 0, mode_label(state->mode));
    NGTextPrint(NGFixLayoutOffset(NG_ALIGN_LEFT, NG_ALIGN_BOTTOM, 0, -1), 0,
                "DPAD:TARGET  A:LUNGE  B:MODE");
}

static void build_copper_bg(u8 flash) {
    const u16 *lut = flash ? BG_FLASH : BG_GRADIENT;
    NGCopperBegin(&state->copper, 0, NG_COPPER_RESET_NONE);
    NGCopperSetBackdrop(&state->copper, lut[0]);
    for (u8 i = 1; i < 14; i++) {
        NGCopperAdvanceLines(&state->copper, 16);
        NGCopperSetBackdrop(&state->copper, lut[i]);
    }
    NGCopperCommit(&state->copper);
}

static void build_boss_rig(void) {
    u32 joint_tile = NGVisualAsset_boss_joint.tilemap[0];
    u8 joint_pal = NGVisualAsset_boss_joint.palette;
    u32 claw_tile = NGVisualAsset_boss_claw.tilemap[0];
    u8 claw_pal = NGVisualAsset_boss_claw.palette;
    u32 tail_tile = NGVisualAsset_boss_tail.tilemap[0];
    u8 tail_pal = NGVisualAsset_boss_tail.palette;

    NGRigInit(&state->rig);

    /* Left 2-bone IK arm: shoulder -> upper_mid -> elbow -> fore_mid -> claw */
    s8 ls = NGRigAddPart(&state->rig, NG_RIG_NO_PARENT, 0, joint_tile, joint_pal);
    NGRigSetPartOffset(&state->rig, (u8)ls, -24, -4);
    NGRigSetPartScale(&state->rig, (u8)ls, 15, 255);

    s8 lu = NGRigAddPart(&state->rig, ls, ARM_UPPER_LEN / 2, joint_tile, joint_pal);
    NGRigSetPartScale(&state->rig, (u8)lu, 12, 207);

    s8 le = NGRigAddPart(&state->rig, lu, ARM_UPPER_LEN / 2, joint_tile, joint_pal);
    NGRigSetPartScale(&state->rig, (u8)le, 14, 239);

    s8 lf = NGRigAddPart(&state->rig, le, ARM_LOWER_LEN / 2, joint_tile, joint_pal);
    NGRigSetPartScale(&state->rig, (u8)lf, 11, 191);

    s8 lc = NGRigAddPart(&state->rig, lf, ARM_LOWER_LEN / 2, claw_tile, claw_pal);
    NGRigSetPartScale(&state->rig, (u8)lc, 15, 255);

    /* Right 2-bone IK arm */
    s8 rs = NGRigAddPart(&state->rig, NG_RIG_NO_PARENT, 0, joint_tile, joint_pal);
    NGRigSetPartOffset(&state->rig, (u8)rs, 24, -4);
    NGRigSetPartScale(&state->rig, (u8)rs, 15, 255);

    s8 ru = NGRigAddPart(&state->rig, rs, ARM_UPPER_LEN / 2, joint_tile, joint_pal);
    NGRigSetPartScale(&state->rig, (u8)ru, 12, 207);

    s8 re = NGRigAddPart(&state->rig, ru, ARM_UPPER_LEN / 2, joint_tile, joint_pal);
    NGRigSetPartScale(&state->rig, (u8)re, 14, 239);

    s8 rf = NGRigAddPart(&state->rig, re, ARM_LOWER_LEN / 2, joint_tile, joint_pal);
    NGRigSetPartScale(&state->rig, (u8)rf, 11, 191);

    s8 rc = NGRigAddPart(&state->rig, rf, ARM_LOWER_LEN / 2, claw_tile, claw_pal);
    NGRigSetPartScale(&state->rig, (u8)rc, 15, 255);

    /* Left FK articulated mecha-wing (4 hierarchical segments) */
    s8 lw0 = NGRigAddPart(&state->rig, NG_RIG_NO_PARENT, 16, joint_tile, joint_pal);
    NGRigSetPartOffset(&state->rig, (u8)lw0, -18, -16);
    NGRigSetPartScale(&state->rig, (u8)lw0, 13, 223);

    s8 lw1 = NGRigAddPart(&state->rig, lw0, 17, joint_tile, joint_pal);
    NGRigSetPartScale(&state->rig, (u8)lw1, 12, 207);

    s8 lw2 = NGRigAddPart(&state->rig, lw1, 17, tail_tile, tail_pal);
    NGRigSetPartScale(&state->rig, (u8)lw2, 11, 191);

    s8 lw3 = NGRigAddPart(&state->rig, lw2, 16, claw_tile, claw_pal);
    NGRigSetPartScale(&state->rig, (u8)lw3, 10, 175);

    /* Right FK articulated mecha-wing (4 hierarchical segments) */
    s8 rw0 = NGRigAddPart(&state->rig, NG_RIG_NO_PARENT, 16, joint_tile, joint_pal);
    NGRigSetPartOffset(&state->rig, (u8)rw0, 18, -16);
    NGRigSetPartScale(&state->rig, (u8)rw0, 13, 223);

    s8 rw1 = NGRigAddPart(&state->rig, rw0, 17, joint_tile, joint_pal);
    NGRigSetPartScale(&state->rig, (u8)rw1, 12, 207);

    s8 rw2 = NGRigAddPart(&state->rig, rw1, 17, tail_tile, tail_pal);
    NGRigSetPartScale(&state->rig, (u8)rw2, 11, 191);

    s8 rw3 = NGRigAddPart(&state->rig, rw2, 16, claw_tile, claw_pal);
    NGRigSetPartScale(&state->rig, (u8)rw3, 10, 175);
}

static void trigger_lunge(void) {
    state->lunge_timer = 56;
    state->impact_x = state->target_x;
    state->impact_y = state->target_y;
    /* Wind-up pull impulse on Verlet tail */
    NGVerletImpulse(&state->tail, 0, -28);
}

static void set_menu_open(u8 open) {
    state->menu_open = open;
    if (open) {
        NGEnginePause();
        NGPalSetBackdrop(BG_GRADIENT[0]);
        NGFixClear(0, 0, 40, 28);
    } else {
        NGEngineResume();
        draw_header();
    }
}

void RigDemoInit(void) {
    state = NG_ARENA_ALLOC(&ng_arena_state, RigDemoState);
    state->switch_target = 0;
    state->menu_open = 0;
    state->manual_target = 0;
    state->mode = BOSS_TRACK;
    state->frame = 0;
    state->lunge_timer = 0;
    state->lunge_ox = 0;
    state->lunge_oy = 0;
    state->impact_x = 160;
    state->impact_y = 156;
    state->shock_timer = 0;
    state->boss_x = 160;
    state->boss_y = 96;
    state->target_x = 160;
    state->target_y = 156;

    NGCameraSetPos(0, 0);
    NGCameraSetZoom(NG_CAM_ZOOM_100);
    NGPalSetBackdrop(BG_GRADIENT[0]);

    /* Armored Mecha-Dragon torso core with SCB2 squash-and-stretch breathing */
    state->core_actor = NGActorCreate(&NGVisualAsset_boss_core);
    NGActorSetAnchor(state->core_actor, NG_ANCHOR_CENTER);
    NGActorAddToScene(state->core_actor, FIX(state->boss_x), FIX(state->boss_y), 10);
    NGActorSetScale(state->core_actor, 236, 236);

    build_boss_rig();

    /* 10-node Verlet dragon energy tail pinned under the boss core */
    NGVerletInit(&state->tail, 10, state->boss_x, (s16)(state->boss_y + 22), 11, 5);
    state->tail.iterations = 2;
    state->tail.damping = 15;

    NGCopperListInit(&state->copper, state->copper_buf0, state->copper_buf1, RIG_COPPER_CAP);
    build_copper_bg(0);

    state->menu = NGMenuCreateDefault(&ng_arena_state, 10);
    NGSceneMenuInit(&state->scene_menu, state->menu, "SKELETAL BOSS");
    NGSceneMenuAddAction(&state->scene_menu, ACT_RESUME, "Resume");
    NGSceneMenuAddAction(&state->scene_menu, ACT_LUNGE, "Trigger Lunge");
    NGSceneMenuAddAction(&state->scene_menu, ACT_MODE, "Cycle AI Mode");
    NGSceneMenuBuild(&state->scene_menu);
    NGMenuSetDefaultSounds(state->menu);
    NGEngineSetActiveMenu(state->menu);

    draw_header();
    NGDebugSetEnabled(1);
    NGDebugResetPeaks();
}

u8 RigDemoUpdate(void) {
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
                case ACT_LUNGE:
                    NGMenuHide(state->menu);
                    set_menu_open(0);
                    trigger_lunge();
                    break;
                case ACT_MODE:
                    state->mode = (BossMode)(state->mode + 1);
                    if (state->mode >= BOSS_MODE_COUNT) {
                        state->mode = BOSS_TRACK;
                    }
                    break;
            }
        }
        return state->switch_target;
    }

    state->frame++;

    if (NGInputPressed(NG_PLAYER_1, NG_BTN_A)) {
        trigger_lunge();
    }
    if (NGInputPressed(NG_PLAYER_1, NG_BTN_B)) {
        state->mode = (BossMode)(state->mode + 1);
        if (state->mode >= BOSS_MODE_COUNT) {
            state->mode = BOSS_TRACK;
        }
        draw_header();
    }

    /* Update movable target reticle (D-pad overrides auto-orbit) */
    s8 dx = NGInputGetX(NG_PLAYER_1);
    s8 dy = NGInputGetY(NG_PLAYER_1);
    if (dx != 0 || dy != 0) {
        state->manual_target = 1;
        state->target_x = (s16)(state->target_x + dx * 3);
        state->target_y = (s16)(state->target_y + dy * 3);
        if (state->target_x < 24)
            state->target_x = 24;
        else if (state->target_x > 296)
            state->target_x = 296;
        if (state->target_y < 48)
            state->target_y = 48;
        else if (state->target_y > 196)
            state->target_y = 196;
    } else if (!state->manual_target) {
        angle_t ta = (angle_t)(state->frame * 2);
        angle_t tb = (angle_t)(state->frame * 3);
        state->target_x = (s16)(160 + (s16)(NGMuls16(92, (s16)(NGCos(ta) >> 8)) >> 8));
        state->target_y = (s16)(148 + (s16)(NGMuls16(36, (s16)(NGSin(tb) >> 8)) >> 8));
    }

    /* Boss hover figure-8 + recoil lunge offset */
    u8 speed_shift = (state->mode == BOSS_FURY) ? 1 : 0;
    angle_t ha = (angle_t)((state->frame << speed_shift) * 2);
    angle_t hb = (angle_t)(ha * 2);
    s16 hover_x = (s16)(160 + (s16)(NGMuls16(34, (s16)(NGSin(ha) >> 8)) >> 8));
    s16 hover_y = (s16)(96 + (s16)(NGMuls16(10, (s16)(NGSin(hb) >> 8)) >> 8));

    u16 scale_x = 234;
    u16 scale_y = 234;

    if (state->lunge_timer > 0) {
        state->lunge_timer--;
        if (state->lunge_timer >= 42) {
            /* Phase 1: Wind-up telegraph — rear up high & squash torso wide */
            s16 goal_oy = -24;
            state->lunge_ox = (s16)(state->lunge_ox - (state->lunge_ox >> 2));
            state->lunge_oy = (s16)(state->lunge_oy + ((goal_oy - state->lunge_oy) >> 2));
            scale_x = 254;
            scale_y = 186;
            build_copper_bg(0);
        } else if (state->lunge_timer >= 18) {
            /* Phase 2: Violent dive slam toward target reticle! */
            if (state->lunge_timer == 41) {
                state->impact_x = state->target_x;
                state->impact_y = state->target_y;
                state->shock_timer = 22;
                s16 whip_dir = (state->impact_x >= hover_x) ? -1 : 1;
                NGVerletImpulse(&state->tail, (s16)(whip_dir * 60), -36);
            }
            s16 goal_ox = (s16)((state->impact_x - hover_x) >> 1);
            s16 goal_oy = (s16)(state->impact_y - hover_y - 34);
            if (goal_oy < 20)
                goal_oy = 20;
            else if (goal_oy > 58)
                goal_oy = 58;
            state->lunge_ox = (s16)(state->lunge_ox + ((goal_ox - state->lunge_ox) >> 1));
            state->lunge_oy = (s16)(state->lunge_oy + ((goal_oy - state->lunge_oy) >> 1));
            scale_x = 194;
            scale_y = 255;
            build_copper_bg(state->lunge_timer >= 34);
        } else {
            /* Phase 3: Elastic recoil back to hover */
            state->lunge_ox = (s16)(state->lunge_ox - (state->lunge_ox >> 2));
            state->lunge_oy = (s16)(state->lunge_oy - (state->lunge_oy >> 2));
            scale_x = 244;
            scale_y = 222;
            if (state->lunge_timer == 0) {
                state->lunge_ox = 0;
                state->lunge_oy = 0;
                build_copper_bg(0);
            }
        }
    } else {
        /* Smooth organic breathing squash-and-stretch via SCB2 hardware shrink */
        s16 breath = (s16)(NGMuls16(14, (s16)(NGSin((angle_t)(state->frame * 4)) >> 8)) >> 8);
        scale_x = (u16)(234 + breath);
        scale_y = (u16)(234 - breath);
        if (state->frame == 1) {
            build_copper_bg(0);
        }
    }

    state->boss_x = (s16)(hover_x + state->lunge_ox);
    state->boss_y = (s16)(hover_y + state->lunge_oy);

    NGActorSetPos(state->core_actor, FIX(state->boss_x), FIX(state->boss_y));
    NGActorSetScale(state->core_actor, scale_x, scale_y);

    /* Compute per-arm IK goals based on lunge phase or boss AI mode */
    s16 l_goal_x, l_goal_y, r_goal_x, r_goal_y;
    if (state->lunge_timer >= 42) {
        /* Wind-up: flare both IK arms wide open in menacing charge pose */
        l_goal_x = (s16)(state->boss_x - 76);
        l_goal_y = (s16)(state->boss_y + 6);
        r_goal_x = (s16)(state->boss_x + 76);
        r_goal_y = (s16)(state->boss_y + 6);
    } else if (state->lunge_timer >= 18) {
        /* Dive slam: snap BOTH glowing claws sharply together onto impact target! */
        l_goal_x = (s16)(state->impact_x - 10);
        l_goal_y = state->impact_y;
        r_goal_x = (s16)(state->impact_x + 10);
        r_goal_y = state->impact_y;
    } else if (state->mode == BOSS_GUARD) {
        s16 bob = (s16)(NGMuls16(14, (s16)(NGSin((angle_t)(state->frame * 5)) >> 8)) >> 8);
        l_goal_x = (s16)(state->boss_x - 36);
        l_goal_y = (s16)(state->boss_y + 28 + bob);
        r_goal_x = (s16)(state->boss_x + 36);
        r_goal_y = (s16)(state->boss_y + 28 - bob);
    } else if (state->mode == BOSS_FURY) {
        /* Alternating aggressive claw jabs toward target */
        s16 jab = (s16)(NGMuls16(26, (s16)(NGSin((angle_t)(state->frame * 8)) >> 8)) >> 8);
        l_goal_x = (s16)(state->target_x - 16);
        l_goal_y = (s16)(state->target_y + jab);
        r_goal_x = (s16)(state->target_x + 16);
        r_goal_y = (s16)(state->target_y - jab);
    } else {
        /* Twin IK claws converge smoothly around the player target reticle */
        l_goal_x = (s16)(state->target_x - 18);
        l_goal_y = state->target_y;
        r_goal_x = (s16)(state->target_x + 18);
        r_goal_y = state->target_y;
    }

    /* Solve 2-bone analytical IK for both arms (opposite elbow bend directions!) */
    angle_t la1 = 0, la2 = 0, ra1 = 0, ra2 = 0;
    NGRigSolveIK2((s16)(state->boss_x - 24), (s16)(state->boss_y - 4), l_goal_x, l_goal_y,
                  ARM_UPPER_LEN, ARM_LOWER_LEN, 1, &la1, &la2);
    NGRigSolveIK2((s16)(state->boss_x + 24), (s16)(state->boss_y - 4), r_goal_x, r_goal_y,
                  ARM_UPPER_LEN, ARM_LOWER_LEN, -1, &ra1, &ra2);

    /* Apply IK world angles to arm segments */
    NGRigSetPartAngle(&state->rig, PART_L_UPPER, la1, 0);
    NGRigSetPartAngle(&state->rig, PART_L_ELBOW, la1, 0);
    NGRigSetPartAngle(&state->rig, PART_L_FORE, la2, 0);
    NGRigSetPartAngle(&state->rig, PART_L_CLAW, la2, 0);

    NGRigSetPartAngle(&state->rig, PART_R_UPPER, ra1, 0);
    NGRigSetPartAngle(&state->rig, PART_R_ELBOW, ra1, 0);
    NGRigSetPartAngle(&state->rig, PART_R_FORE, ra2, 0);
    NGRigSetPartAngle(&state->rig, PART_R_CLAW, ra2, 0);

    /* Hierarchical FK dragon wings with traveling phase-delayed wave */
    u8 wf = (u8)((state->mode == BOSS_FURY) ? 6 : 3);
    s16 w0 = (s16)(NGMuls16(18, (s16)(NGSin((angle_t)(state->frame * wf)) >> 8)) >> 8);
    s16 w1 = (s16)(NGMuls16(14, (s16)(NGSin((angle_t)(state->frame * wf - 32)) >> 8)) >> 8);
    s16 w2 = (s16)(NGMuls16(12, (s16)(NGSin((angle_t)(state->frame * wf - 64)) >> 8)) >> 8);
    s16 w3 = (s16)(NGMuls16(10, (s16)(NGSin((angle_t)(state->frame * wf - 96)) >> 8)) >> 8);

    /* Left wing sweeps outward-left (angle ~148) */
    NGRigSetPartAngle(&state->rig, PART_LW_0, (angle_t)(148 + w0), 0);
    NGRigSetPartAngle(&state->rig, PART_LW_1, (angle_t)(w1 - 12), 1);
    NGRigSetPartAngle(&state->rig, PART_LW_2, (angle_t)(w2 - 14), 1);
    NGRigSetPartAngle(&state->rig, PART_LW_3, (angle_t)(w3 - 10), 1);

    /* Right wing sweeps outward-right (angle ~236 = -20 deg) */
    NGRigSetPartAngle(&state->rig, PART_RW_0, (angle_t)(236 - w0), 0);
    NGRigSetPartAngle(&state->rig, PART_RW_1, (angle_t)(12 - w1), 1);
    NGRigSetPartAngle(&state->rig, PART_RW_2, (angle_t)(14 - w2), 1);
    NGRigSetPartAngle(&state->rig, PART_RW_3, (angle_t)(10 - w3), 1);

    /* Solve hierarchical FK world transforms for all 18 rig parts */
    NGRigUpdate(&state->rig, state->boss_x, state->boss_y);

    /* Advance 10-node Verlet dragon tail pinned beneath the boss core */
    NGVerletPinHead(&state->tail, state->boss_x, (s16)(state->boss_y + 22));
    state->tail.wind_x = (s16)(NGMuls16(3, (s16)(NGCos((angle_t)(state->frame * 3)) >> 8)) >> 8);
    NGVerletUpdate(&state->tail);

    /* Render Verlet energy tail, 18-part articulated rig, and glowing target reticle */
    NGVerletDrawBatch(&state->tail, 0, 0, NGVisualAsset_boss_tail.tilemap[0],
                      NGVisualAsset_boss_tail.palette, NGVisualAsset_boss_claw.tilemap[0],
                      NGVisualAsset_boss_claw.palette, 14, 7);
    NGRigDrawBatch(&state->rig, 0, 0);

    /* Expanding 6-orb plasma shockwave ring on lunge impact */
    if (state->shock_timer > 0) {
        state->shock_timer--;
        s16 rad = (s16)((22 - state->shock_timer) * 3);
        u8 sh = (state->shock_timer > 10) ? 13u : (u8)(4u + state->shock_timer);
        u8 sv = (u8)((((u16)sh + 1u) << 4) - 1u);
        u32 sp_tile = NGVisualAsset_boss_tail.tilemap[0];
        u8 sp_pal = NGVisualAsset_boss_tail.palette;
        for (u8 k = 0; k < 6; k++) {
            angle_t a = (angle_t)(k * 43 + state->shock_timer * 4);
            s16 sx = (s16)(state->impact_x + (s16)(NGMuls16(rad, (s16)(NGCos(a) >> 8)) >> 8));
            s16 sy = (s16)(state->impact_y + (s16)(NGMuls16(rad, (s16)(NGSin(a) >> 8)) >> 8));
            NGSpriteBatchPushScaled((s16)(sx - ((sh + 1) >> 1)), (s16)(sy - ((sv + 1) >> 5)),
                                    sp_tile, sp_pal, sh, sv);
        }
    }

    /* Pulsing target reticle via NGSpriteBatch */
    u8 ret_sh = (u8)(10 + ((state->frame >> 3) & 3));
    u8 ret_sv = (u8)((((u16)ret_sh + 1u) << 4) - 1u);
    NGSpriteBatchPushScaled((s16)(state->target_x - ((ret_sh + 1) >> 1)),
                            (s16)(state->target_y - ((ret_sv + 1) >> 5)),
                            NGVisualAsset_bullet.tilemap[0], NGPAL_BALL_CYAN, ret_sh, ret_sv);

    NGDebugDrawHUD(26);
    return state->switch_target;
}

void RigDemoCleanup(void) {
    NGCopperDisable();
    NGEngineResume();

    NGActorRemoveFromScene(state->core_actor);
    NGActorDestroy(state->core_actor);
    NGMenuDestroy(state->menu);
    NGFixClearAll();
}
