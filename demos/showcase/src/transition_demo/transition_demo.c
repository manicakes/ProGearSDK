/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#include "transition_demo.h"
#include "../demo_ids.h"
#include "../scenemenu.h"
#include <progear.h>
#include <progear_assets.h>

#define FEET_Y 214
#define ROW    NG_FIX_SAFE_TOP

typedef struct {
    const char *name;
    const NGWipe *cover;
    const NGWipe *reveal;
    u8 frames;
    u8 tile_frames;
} WipeChoice;

static const WipeChoice wipes[] = {
    {"CIRCLE", &NGWipe_circle_in, &NGWipe_circle_out, 50, 16},
    {"BOX", &NGWipe_box_in, &NGWipe_box_out, 50, 16},
    {"RIGHT", &NGWipe_right, &NGWipe_right, 40, 14},
    {"LEFT", &NGWipe_left, &NGWipe_left, 40, 14},
    {"DOWN", &NGWipe_down, &NGWipe_down, 40, 14},
    {"UP", &NGWipe_up, &NGWipe_up, 40, 14},
    {"DIAGONAL", &NGWipe_diagonal, &NGWipe_diagonal, 45, 14},
    {"CURTAIN", &NGWipe_curtain_in, &NGWipe_curtain_out, 45, 14},
    {"BLINDS", &NGWipe_blinds, &NGWipe_blinds, 40, 14},
    {"CLOCK", &NGWipe_clock, &NGWipe_clock, 60, 12},
    {"PATCHES", &NGWipe_patches, &NGWipe_patches, 60, 20},
    {"SCATTERED", &NGWipe_scattered, &NGWipe_scattered, 45, 14},
    {"EVERYWHERE", &NGWipe_everywhere, &NGWipe_everywhere, 32, 32},
};
#define WIPES (sizeof(wipes) / sizeof(wipes[0]))

static const struct {
    const char *name;
    const NGWipeTiles *tiles;
} looks[] = {
    {"DOTS", &NGWipeTiles_dots},
    {"DIAMONDS", &NGWipeTiles_diamonds},
    {"BURN", &NGWipeTiles_burn},
};
#define LOOKS (sizeof(looks) / sizeof(looks[0]))

static const struct {
    const char *name;
    NGColor color;
    NGColor edge;
} colors[] = {
    {"BLACK", NG_RGB(0, 0, 0), NG_RGB(31, 13, 2)},
    {"WHITE", NG_RGB(31, 31, 31), NG_RGB(8, 18, 31)},
    {"RED", NG_RGB(24, 2, 4), NG_RGB(31, 20, 4)},
    {"BLUE", NG_RGB(3, 5, 16), NG_RGB(4, 20, 31)},
};
#define COLORS (sizeof(colors) / sizeof(colors[0]))

typedef struct TransitionDemoState {
    NGMenuHandle menu;
    NGSceneMenu scene_menu;
    NGActorHandle hero;
    NGGraphic *ruins;
    NGParallaxHandle sky;
    NGParallaxHandle bridge;
    NGTransition transition;
    u8 wipe;
    u8 look;
    u8 color;
    u8 in_city;
    u8 menu_open;
    u8 switch_target;
} TransitionDemoState;

static TransitionDemoState *state;

#define ACT_RESUME 0

static void draw_choice(void) {
    NGFixClear(NG_FIX_SAFE_LEFT, ROW, NG_FIX_SAFE_WIDTH, 3);
    NGTextPrintf(NGFixLayoutXY(NG_FIX_SAFE_LEFT, ROW), 0, "WIPE  %s", wipes[state->wipe].name);
    NGTextPrintf(NGFixLayoutXY(NG_FIX_SAFE_LEFT, ROW + 1), 0, "TILES %s", looks[state->look].name);
    NGTextPrintf(NGFixLayoutXY(NG_FIX_SAFE_LEFT, ROW + 2), 0, "COLOR %s",
                 colors[state->color].name);
    NGTextPrint(NGFixLayoutAlign(NG_ALIGN_RIGHT, NG_ALIGN_TOP), 0,
                state->in_city ? "THE CITY" : "THE RUINS");
    NGTextPrint(NGFixLayoutAlign(NG_ALIGN_CENTER, NG_ALIGN_BOTTOM), 0,
                "STICK CHOOSE  B COLOR  A GO");
}

static void show_place(void) {
    NGGraphicSetVisible(state->ruins, !state->in_city);
    NGParallaxSetVisible(state->sky, state->in_city);
    NGParallaxSetVisible(state->bridge, state->in_city);
    NGActorSetPos(state->hero, FIX(state->in_city ? 220 : 100), FIX(FEET_Y));
    NGActorSetHFlip(state->hero, state->in_city);
}

static void leave(void) {
    const WipeChoice *w = &wipes[state->wipe];
    state->transition = (NGTransition){
        .wipe = w->cover,
        .tiles = looks[state->look].tiles,
        .frames = w->frames,
        .tile_frames = w->tile_frames,
        .color = colors[state->color].color,
        .edge = colors[state->color].edge,
    };
    s16 x, y;
    NGCameraWorldToScreen(NGActorGetX(state->hero), NGActorGetY(state->hero) - FIX(60), &x, &y);
    NGTransitionSetFocus(x, y);
    NGTransitionCover(&state->transition);
}

/* Nobody sees this */
static void arrive(void) {
    state->in_city = !state->in_city;
    show_place();
    draw_choice();
    s16 x, y;
    NGCameraWorldToScreen(NGActorGetX(state->hero), NGActorGetY(state->hero) - FIX(60), &x, &y);
    NGTransitionSetFocus(x, y);
    state->transition.wipe = wipes[state->wipe].reveal;
    NGTransitionReveal(&state->transition);
}

void TransitionDemoInit(void) {
    state = NG_ARENA_ALLOC(&ng_arena_state, TransitionDemoState);
    state->switch_target = 0;
    state->menu_open = 0;
    state->wipe = 0;
    state->look = 0;
    state->color = 0;
    state->in_city = 0;

    NGPalSetBackdrop(NG_RGB8(8, 6, 22));
    NGCameraSetPos(0, 0);

    const NGGraphicConfig config = {
        .width = 320, .height = 224, .layer = NG_GRAPHIC_LAYER_BACKGROUND};
    state->ruins = NGGraphicCreate(&config);
    NGGraphicSetSource(state->ruins, &NGVisualAsset_highcolor_vista, NG_PAL_PER_TILE);
    NGGraphicSetPosition(state->ruins, 0, 0);

    state->sky =
        NGParallaxCreate(&NGVisualAsset_back_layer, NG_PARALLAX_WIDTH_INFINITE, 0, FIX(0.25), 0);
    NGParallaxAddToScene(state->sky, 0, 0, 0);
    state->bridge =
        NGParallaxCreate(&NGVisualAsset_front_layer, NG_PARALLAX_WIDTH_INFINITE, 0, FIX_ONE, 0);
    NGParallaxAddToScene(state->bridge, 0, 134, 2);

    state->hero = NGActorCreate(&NGVisualAsset_fighter);
    NGActorSetAnchor(state->hero, NG_ANCHOR_BOTTOM);
    NGActorAddToScene(state->hero, 0, 0, 10);
    NGActorSetAnimByName(state->hero, "walk");
    show_place();
    draw_choice();

    state->menu = NGMenuCreateDefault(&ng_arena_state, 10);
    NGSceneMenuInit(&state->scene_menu, state->menu, "TRANSITIONS");
    NGSceneMenuAddAction(&state->scene_menu, ACT_RESUME, "Resume");
    NGSceneMenuBuild(&state->scene_menu);
    NGMenuSetDefaultSounds(state->menu);
    NGEngineSetActiveMenu(state->menu);
}

static u8 turn(u8 value, u8 count, u8 forward) {
    if (forward)
        return (u8)(value + 1 < count ? value + 1 : 0);
    return (u8)(value ? value - 1 : count - 1);
}

static void choose(void) {
    u8 wipe = state->wipe, look = state->look, color = state->color;
    if (NGInputPressed(NG_PLAYER_1, NG_BTN_RIGHT))
        state->wipe = turn(wipe, WIPES, 1);
    if (NGInputPressed(NG_PLAYER_1, NG_BTN_LEFT))
        state->wipe = turn(wipe, WIPES, 0);
    if (NGInputPressed(NG_PLAYER_1, NG_BTN_DOWN))
        state->look = turn(look, LOOKS, 1);
    if (NGInputPressed(NG_PLAYER_1, NG_BTN_UP))
        state->look = turn(look, LOOKS, 0);
    if (NGInputPressed(NG_PLAYER_1, NG_BTN_B))
        state->color = turn(color, COLORS, 1);
    if (wipe != state->wipe || look != state->look || color != state->color)
        draw_choice();
}

static void close_menu(void) {
    NGMenuHide(state->menu);
    state->menu_open = 0;
    draw_choice();
}

u8 TransitionDemoUpdate(void) {
    if (NGTransitionIsCovered())
        arrive();
    if (NGTransitionIsRunning())
        return 0;

    if (!state->menu_open) {
        choose();
        if (NGInputPressed(NG_PLAYER_1, NG_BTN_A))
            leave();
    }

    if (NGInputPressed(NG_PLAYER_1, NG_BTN_START)) {
        if (state->menu_open) {
            close_menu();
        } else {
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
        } else if (ev.kind != NG_SCENE_MENU_NONE) {
            close_menu();
        }
    }
    return state->switch_target;
}

void TransitionDemoCleanup(void) {
    NGActorDestroy(state->hero);
    NGGraphicDestroy(state->ruins);
    NGParallaxDestroy(state->sky);
    NGParallaxDestroy(state->bridge);
    NGMenuDestroy(state->menu);
    NGFixClearAll();
    NGPalSetBackdrop(NG_COLOR_BLACK);
}
