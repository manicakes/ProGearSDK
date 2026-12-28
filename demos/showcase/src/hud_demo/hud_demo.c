/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#include "hud_demo.h"
#include "../demo_ids.h"
#include "../scenemenu.h"
#include <progear.h>
#include <progear_assets.h>

#define HUD_ROW      4
#define GAUGE_WIDTH  15
#define MAX_HEALTH   100
#define ROUND_FRAMES (99 * 60)
#define COMBO_FRAMES 50
#define GROUND_Y     196
#define NEAR_X       130 /* Where the fighters stand */
#define FAR_X        190

/* Fix palettes from 1 on are free in the showcase */
#define PAL_POWER 1

typedef struct HudDemoState {
    NGMenuHandle menu;
    NGSceneMenu scene_menu;
    u8 menu_open;
    u8 switch_target;

    NGActorHandle player;
    NGActorHandle rival;
    NGGauge player_gauge;
    NGGauge rival_gauge;
    NGGauge power_gauge;
    NGCounter score;
    NGTextBox dialog;
    NGSpriteText *timer;
    NGSpriteText *combo;

    u32 points;
    u16 frames_left;
    u8 health;
    u8 power;
    u8 hits;
    u8 combo_frames;
    u8 punch_frames;
    u8 dialog_open;
} HudDemoState;

static HudDemoState *state;

#define ACT_RESUME 0
#define ACT_RESET  1

static const char *const story =
    "So you came after all. " NG_TEXT_PAL_1 "Twelve years" NG_TEXT_PAL_0
    " I waited for this fight, and now you stand there and read a text box?\f"
    "It wraps between words, waits for a button at the end of a page, and changes "
    "colors in the middle of a line.\nEnough. " NG_TEXT_PAL_1 "Show me what you have!";

static void draw_hud(void) {
    NGTextPrint(NGFixLayoutXY(NG_FIX_SAFE_LEFT, HUD_ROW - 1), 0, "PLAYER");
    NGTextPrint(NGFixLayoutXY(NG_FIX_SAFE_RIGHT - 4, HUD_ROW - 1), 0, "RIVAL");
    NGTextPrint(NGFixLayoutXY(NG_FIX_SAFE_LEFT, 26), 0, "POWER");
    NGTextPrint(NGFixLayoutXY(23, 26), 0, "SCORE");
    NGTextPrint(NGFixLayoutAlign(NG_ALIGN_CENTER, NG_ALIGN_BOTTOM), 0,
                "A PUNCH  B TALK  C NEW ROUND");
    NGGaugeRedraw(&state->player_gauge);
    NGGaugeRedraw(&state->rival_gauge);
    NGGaugeRedraw(&state->power_gauge);
    NGCounterRedraw(&state->score);
}

static void new_round(void) {
    state->health = MAX_HEALTH;
    state->power = 0;
    state->hits = 0;
    state->combo_frames = 0;
    state->punch_frames = 0;
    state->frames_left = ROUND_FRAMES;
    state->points = 0;
    NGGaugeSet(&state->rival_gauge, MAX_HEALTH);
    NGGaugeSet(&state->power_gauge, 0);
    NGCounterSet(&state->score, 0);
    NGSpriteTextSet(state->combo, "");
}

static NGActorHandle add_fighter(s16 x, u8 z, u8 flipped) {
    NGActorHandle a = NGActorCreate(&NGVisualAsset_fighter);
    NGActorSetAnchor(a, NG_ANCHOR_BOTTOM);
    NGActorAddToScene(a, FIX(x), FIX(GROUND_Y), z);
    NGActorSetHFlip(a, flipped);
    NGActorSetAnimByName(a, "idle");
    return a;
}

void HudDemoInit(void) {
    state = NG_ARENA_ALLOC(&ng_arena_state, HudDemoState);
    state->switch_target = 0;
    state->menu_open = 0;
    state->dialog_open = 0;

    NGPalSetBackdrop(NG_COLOR_BLACK);
    NGCameraSetPos(0, 0);
    if (NGRasterInit(&ng_arena_state, 80)) {
        NGRasterAddGradient(0, GROUND_Y - 24, NG_RGB(2, 1, 9), NG_RGB(29, 13, 10));
        NGRasterAddGradient(GROUND_Y - 24, 52, NG_RGB(9, 5, 6), NG_RGB(18, 11, 9));
    }

    state->player = add_fighter(NEAR_X, 11, 0);
    state->rival = add_fighter(FAR_X, 10, 1);

    NGGaugeInit(&state->player_gauge, NG_FIX_SAFE_LEFT, HUD_ROW, GAUGE_WIDTH, MAX_HEALTH, 0);
    NGGaugeSetMirrored(&state->player_gauge, 1);
    NGGaugeInit(&state->rival_gauge, NG_FIX_SAFE_RIGHT + 1 - GAUGE_WIDTH, HUD_ROW, GAUGE_WIDTH,
                MAX_HEALTH, 0);

    NGPalSetColor(PAL_POWER, NG_FIX_COLOR_TEXT, NG_RGB(31, 28, 8));
    NGPalSetColor(PAL_POWER, NG_FIX_COLOR_SHADOW, NG_COLOR_BLACK);
    NGGaugeSetColors(PAL_POWER, NG_RGB(8, 22, 31), NG_COLOR_WHITE, NG_RGB(6, 6, 9));
    NGGaugeInit(&state->power_gauge, 9, 26, 10, 8, PAL_POWER);

    NGCounterInit(&state->score, 29, 26, 8, 0);
    NGCounterSetZeros(&state->score, 1);
    NGTextBoxInit(&state->dialog, 4, 8, 32, 6, 0);
    NGTextBoxSetSound(&state->dialog, NGSFX_PROGEARSDK_UI_CLICK);

    state->timer =
        NGSpriteTextCreate(&ng_arena_state, &NGVisualAsset_big_font, 2, NG_GRAPHIC_LAYER_UI);
    state->combo =
        NGSpriteTextCreate(&ng_arena_state, &NGVisualAsset_big_font, 8, NG_GRAPHIC_LAYER_UI);
    NGSpriteTextPlace(state->timer, 160, 26, NG_GRAPHIC_SCALE_ONE);

    new_round();
    draw_hud();

    state->menu = NGMenuCreateDefault(&ng_arena_state, 10);
    NGSceneMenuInit(&state->scene_menu, state->menu, "HUD AND TEXT");
    NGSceneMenuAddAction(&state->scene_menu, ACT_RESUME, "Resume");
    NGSceneMenuAddAction(&state->scene_menu, ACT_RESET, "New Round");
    NGSceneMenuBuild(&state->scene_menu);
    NGMenuSetDefaultSounds(state->menu);
    NGEngineSetActiveMenu(state->menu);
}

static void punch(void) {
    state->punch_frames = 10;
    NGActorSetAnimByName(state->player, "punch");
    if (!state->health)
        return;
    NGSfxPlay(NGSFX_KICK);

    state->hits = state->combo_frames ? (u8)(state->hits + 1) : 1;
    state->combo_frames = COMBO_FRAMES;
    u8 damage = 7;
    state->health = (state->health > damage) ? (u8)(state->health - damage) : 0;
    state->points += NGMulu16(state->hits, 350);
    if (state->power < 8)
        state->power++;

    NGGaugeSet(&state->rival_gauge, state->health);
    NGGaugeSet(&state->power_gauge, state->power);
    NGCounterSet(&state->score, state->points);
    if (state->hits > 1) {
        char text[9];
        NGTextFormat(text, sizeof(text), "%d HITS", state->hits);
        NGSpriteTextSet(state->combo, text);
    }
}

static void update_fight(void) {
    if (NGInputPressed(NG_PLAYER_1, NG_BTN_A))
        punch();
    if (NGInputPressed(NG_PLAYER_1, NG_BTN_C))
        new_round();

    if (state->punch_frames && --state->punch_frames == 0)
        NGActorSetAnimByName(state->player, "idle");

    /* The number of hits grows out of a point and shrinks away again */
    if (state->combo_frames) {
        u8 age = (u8)(COMBO_FRAMES - state->combo_frames);
        u16 scale = NG_GRAPHIC_SCALE_ONE;
        state->combo_frames--;
        if (age < 8)
            scale = (u16)(64 + age * 24);
        else if (state->combo_frames < 8)
            scale = (u16)(32 + state->combo_frames * 28);
        NGSpriteTextPlace(state->combo, 80, 78, scale);
        if (!state->combo_frames)
            NGSpriteTextSet(state->combo, "");
    }

    if (state->frames_left)
        state->frames_left--;
}

static void update_dialog(void) {
    if (NGInputPressed(NG_PLAYER_1, NG_BTN_B)) {
        if (state->dialog_open)
            state->dialog_open = NGTextBoxNext(&state->dialog);
        else
            NGTextBoxOpen(&state->dialog, story);
        state->dialog_open = (state->dialog.state != NG_TEXT_CLOSED);
    }
    NGTextBoxUpdate(&state->dialog);
}

static void close_menu(void) {
    NGMenuHide(state->menu);
    state->menu_open = 0;
    draw_hud();
}

u8 HudDemoUpdate(void) {
    if (!state->menu_open) {
        update_dialog();
        if (!state->dialog_open)
            update_fight();
        char seconds[3];
        NGTextFormat(seconds, sizeof(seconds), "%02d", state->frames_left / 60);
        NGSpriteTextSet(state->timer, seconds);
        NGGaugeUpdate(&state->player_gauge);
        NGGaugeUpdate(&state->rival_gauge);
        NGGaugeUpdate(&state->power_gauge);
        NGCounterUpdate(&state->score);
    }

    if (NGInputPressed(NG_PLAYER_1, NG_BTN_START)) {
        if (state->menu_open) {
            close_menu();
        } else {
            NGTextBoxClose(&state->dialog);
            state->dialog_open = 0;
            NGFixClearAll();
            NGSceneMenuReset(&state->scene_menu);
            NGMenuShow(state->menu);
            state->menu_open = 1;
        }
    }

    NGMenuUpdate(state->menu);

    if (state->menu_open) {
        NGSceneMenuEvent ev = NGSceneMenuUpdate(&state->scene_menu);
        if (ev.kind == NG_SCENE_MENU_SWITCH) {
            close_menu();
            state->switch_target = ev.scene;
        } else if (ev.kind == NG_SCENE_MENU_CLOSED) {
            close_menu();
        } else if (ev.kind == NG_SCENE_MENU_ACTION) {
            if (ev.action == ACT_RESET)
                new_round();
            close_menu();
        }
    }

    return state->switch_target;
}

void HudDemoCleanup(void) {
    NGRasterClear();
    NGSpriteTextDestroy(state->timer);
    NGSpriteTextDestroy(state->combo);
    NGActorDestroy(state->player);
    NGActorDestroy(state->rival);
    NGMenuDestroy(state->menu);
    NGFixClearAll();
    NGPalSetBackdrop(NG_COLOR_BLACK);
}
