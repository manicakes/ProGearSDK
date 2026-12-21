/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#include "scroll_demo.h"
#include "../demo_ids.h"
#include "../scenemenu.h"
#include <ng_hardware.h>
#include <ng_fix.h>
#include <scene.h>
#include <parallax.h>
#include <ng_input.h>
#include <camera.h>
#include <ng_palette.h>
#include <ng_color.h>
#include <ng_arena.h>
#include <ui.h>
#include <engine.h>
#include <progear_assets.h>

#define SCROLL_SPEED  2
#define BOB_AMPLITUDE 10

typedef struct ScrollDemoState {
    NGParallaxHandle back;
    NGParallaxHandle middle;
    NGParallaxHandle front;
    NGMenuHandle menu;
    NGSceneMenu scene_menu;
    s16 scroll_x;
    s8 scroll_dir;
    u8 bob_phase;
    u8 menu_open;
    u8 switch_target;
} ScrollDemoState;

static ScrollDemoState *state;

#define ACT_RESUME       0
#define ACT_TOGGLE_ZOOM  1
#define ACT_RESET_CAMERA 2
// Index 3 is separator
#define MENU_BALL_DEMO    4
#define MENU_BLANK_SCENE  5
#define MENU_TILEMAP_DEMO 6

void ScrollDemoInit(void) {
    state = NG_ARENA_ALLOC(&ng_arena_state, ScrollDemoState);
    state->switch_target = 0;
    state->menu_open = 0;
    state->scroll_x = 0;
    state->scroll_dir = 1;
    state->bob_phase = 0;

    NGPalSetBackdrop(NG_RGB8(8, 6, 22));

    state->back = NGParallaxCreate(&NGVisualAsset_back_layer, NG_PARALLAX_WIDTH_INFINITE, 0,
                                   FIX(0.25), FIX(0.25));
    NGParallaxAddToScene(state->back, 0, -12, 0);

    state->middle = NGParallaxCreate(&NGVisualAsset_middle_layer, NG_PARALLAX_WIDTH_INFINITE, 0,
                                     FIX(0.5), FIX(0.5));
    s16 middle_y = (s16)(NG_SCENE_VIEWPORT_H - NGVisualAsset_middle_layer.height_pixels);
    NGParallaxAddToScene(state->middle, 0, middle_y, 1);

    state->front = NGParallaxCreate(&NGVisualAsset_front_layer, NG_PARALLAX_WIDTH_INFINITE, 0,
                                    FIX_ONE, FIX_ONE);
    s16 front_y = (s16)(NG_SCENE_VIEWPORT_H - NGVisualAsset_front_layer.height_pixels + 10);
    NGParallaxAddToScene(state->front, 0, front_y, 2);

    // Menu uses palette fade, no sprite limit issues
    state->menu = NGMenuCreateDefault(&ng_arena_state, 10);
    NGSceneMenuInit(&state->scene_menu, state->menu, "SCROLL DEMO");
    NGSceneMenuAddAction(&state->scene_menu, ACT_RESUME, "Resume");
    NGSceneMenuAddAction(&state->scene_menu, ACT_TOGGLE_ZOOM, "Toggle Zoom");
    NGSceneMenuAddAction(&state->scene_menu, ACT_RESET_CAMERA, "Reset Camera");
    NGSceneMenuBuild(&state->scene_menu);
    NGMenuSetDefaultSounds(state->menu);
    NGEngineSetActiveMenu(state->menu);

    NGTextPrint(NGFixLayoutAlign(NG_ALIGN_CENTER, NG_ALIGN_TOP), 0, "PRESS START FOR MENU");
}

u8 ScrollDemoUpdate(void) {
    if (NGInputPressed(NG_PLAYER_1, NG_BTN_START)) {
        if (state->menu_open) {
            NGMenuHide(state->menu);
            state->menu_open = 0;
        } else {
            NGSceneMenuReset(&state->scene_menu);
            NGMenuShow(state->menu);
            state->menu_open = 1;
        }
    }

    NGMenuUpdate(state->menu);

    if (state->menu_open) {
        NGSceneMenuEvent ev = NGSceneMenuUpdate(&state->scene_menu);

        if (ev.kind == NG_SCENE_MENU_SWITCH) {
            NGMenuHide(state->menu);
            state->menu_open = 0;
            state->switch_target = ev.scene;
        } else if (ev.kind == NG_SCENE_MENU_CLOSED) {
            NGMenuHide(state->menu);
            state->menu_open = 0;
        } else if (ev.kind == NG_SCENE_MENU_ACTION) {
            switch (ev.action) {
                case ACT_RESUME:
                    NGMenuHide(state->menu);
                    state->menu_open = 0;
                    break;
                case ACT_TOGGLE_ZOOM: {
                    u8 target = NGCameraGetTargetZoom();
                    NGCameraSetTargetZoom(target == NG_CAM_ZOOM_100 ? NG_CAM_ZOOM_75
                                                                    : NG_CAM_ZOOM_100);
                } break;
                case ACT_RESET_CAMERA:
                    NGPalSetBackdrop(NG_COLOR_BLACK);
                    NGCameraSetPos(0, 0);
                    NGCameraSetZoom(NG_CAM_ZOOM_100);
                    state->scroll_x = 0;
                    state->scroll_dir = 1;
                    state->bob_phase = 0;
                    break;
            }
        }
    } else {
        state->scroll_x = (s16)(state->scroll_x + state->scroll_dir * SCROLL_SPEED);

        if (state->scroll_x >= SCREEN_WIDTH) {
            state->scroll_x = SCREEN_WIDTH;
            state->scroll_dir = -1;
        } else if (state->scroll_x <= 0) {
            state->scroll_x = 0;
            state->scroll_dir = 1;
        }

        // Triangle wave: bob_phase 0->255 maps to -BOB_AMPLITUDE to +BOB_AMPLITUDE
        state->bob_phase += 2;
        s8 bob_y;
        if (state->bob_phase < 128) {
            bob_y = (s8)(-BOB_AMPLITUDE + ((state->bob_phase * BOB_AMPLITUDE * 2) >> 7));
        } else {
            bob_y = (s8)(BOB_AMPLITUDE - (((state->bob_phase - 128) * BOB_AMPLITUDE * 2) >> 7));
        }

        NGCameraSetPos(FIX(state->scroll_x), FIX(bob_y));
    }

    return state->switch_target;
}

void ScrollDemoCleanup(void) {
    NGFixClear(0, 3, 40, 1);

    NGParallaxRemoveFromScene(state->front);
    NGParallaxDestroy(state->front);

    NGParallaxRemoveFromScene(state->middle);
    NGParallaxDestroy(state->middle);

    NGParallaxRemoveFromScene(state->back);
    NGParallaxDestroy(state->back);

    NGMenuDestroy(state->menu);

    NGPalSetBackdrop(NG_COLOR_BLACK);
    NGCameraSetPos(0, 0);
    NGCameraSetZoom(NG_CAM_ZOOM_100);
}
