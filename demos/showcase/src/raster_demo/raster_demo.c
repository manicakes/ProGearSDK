/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file raster_demo.c
 * @brief Raster effects showcase
 *
 * Demonstrates effects that change from line to line:
 * - Gradient sky (backdrop colors)
 * - Water (shadow and a wave below a line that moves up and down)
 * - Scanlines (dark and light bands)
 * - Heat wave (sprites shifted sideways)
 * - Rain (a falling texture that leans)
 */

#include "raster_demo.h"
#include "../demo_ids.h"
#include "../scenemenu.h"
#include <ng_hardware.h>
#include <ng_fix.h>
#include <ng_input.h>
#include <ng_arena.h>
#include <ng_palette.h>
#include <ng_color.h>
#include <ng_math.h>
#include <graphic.h>
#include <raster.h>
#include <engine.h>
#include <ui.h>
#include <progear_assets.h>

/* Effect modes */
typedef enum {
    EFFECT_GRADIENT_SKY,
    EFFECT_WATER_REFLECT,
    EFFECT_SCANLINE_DARK,
    EFFECT_HEAT_WAVE,
    EFFECT_RAIN,
    EFFECT_COUNT
} RasterEffect;

typedef struct RasterDemoState {
    NGMenuHandle menu;
    NGSceneMenu scene_menu;
    u8 menu_open;
    u8 switch_target;
    RasterEffect current_effect;
    u16 frame_counter;
    u8 effect_enabled;
    NGGraphic *strip; /* Full-screen checkerboard */
    NGGraphic *rain;  /* Transparent streaks over it */
    NGRasterHandle water_shadow;
    NGRasterHandle water_wave;
    NGRasterHandle bands;
} RasterDemoState;

static RasterDemoState *state;

#define ACT_RESUME    0
#define ACT_TOGGLE_FX 1
#define ACT_NEXT_FX   2

/* The strip is wider than the screen, so that its edges stay out of sight when
 * the effects shift it */
#define STRIP_WIDTH 384
#define STRIP_X     -32

/* The rain has all the positions that sprites can have, so it can lean by any
 * amount. Its texture repeats every 32 pixels sideways and 64 down. */
#define RAIN_WIDTH  512
#define RAIN_HEIGHT 288
#define RAIN_LEAN   56 /* From the top to the bottom of the screen */
#define RAIN_FALL   8  /* Pixels per frame */
#define RAIN_DRIFT  2  /* RAIN_FALL * RAIN_LEAN / 224: along the streaks */

#define WATER_LINE 100

#define BANDS_2 NG_COLOR_GRAY, NG_COLOR_GRAY_DARK
#define BANDS_8 BANDS_2, BANDS_2, BANDS_2, BANDS_2
static const NGColor bands[] = {BANDS_8, BANDS_8, BANDS_8, BANDS_8,
                                BANDS_8, BANDS_8, BANDS_8, BANDS_8};

static void enable_raster_effect(void) {
    switch (state->current_effect) {
        case EFFECT_GRADIENT_SKY:
            NGRasterAddGradient(0, 128, NG_RGB(1, 1, 8), NG_RGB(12, 8, 20));
            NGRasterAddGradient(128, 96, NG_RGB(12, 8, 20), NG_RGB(31, 20, 8));
            break;
        case EFFECT_WATER_REFLECT:
            NGGraphicSetSource(state->strip, &NGVisualAsset_checkerboard, NGPAL_CHECKERBOARD);
            NGGraphicSetVisible(state->strip, 1);
            state->water_shadow = NGRasterAddShadow(WATER_LINE, SCREEN_HEIGHT);
            state->water_wave =
                NGRasterAddWave(state->strip, WATER_LINE, SCREEN_HEIGHT, 2, 3, 24, 3);
            break;
        case EFFECT_SCANLINE_DARK:
            state->bands = NGRasterAddBackdrop(0, 4, bands, sizeof(bands) / sizeof(bands[0]));
            break;
        case EFFECT_HEAT_WAVE:
            NGGraphicSetSource(state->strip, &NGVisualAsset_checkerboard, NGPAL_CHECKERBOARD);
            NGGraphicSetVisible(state->strip, 1);
            NGRasterAddWave(state->strip, 0, SCREEN_HEIGHT, 2, 5, 112, 10);
            break;
        case EFFECT_RAIN: {
            NGGraphicSetSource(state->strip, &NGVisualAsset_checkerboard, NGPAL_CHECKERBOARD_RAIN);
            NGGraphicSetVisible(state->strip, 1);
            NGGraphicSetVisible(state->rain, 1);
            NGRasterHandle lean = NGRasterAddLean(state->rain, 0, SCREEN_HEIGHT, 4);
            NGRasterSetLean(lean, 0, FIX(RAIN_LEAN));
            break;
        }
        default:
            break;
    }
    state->effect_enabled = 1;
}

static void disable_raster_effect(void) {
    NGRasterClear();
    state->effect_enabled = 0;
    NGGraphicSetVisible(state->strip, 0);
    NGGraphicSetVisible(state->rain, 0);
}

static void animate_effect(void) {
    u16 frame = state->frame_counter;
    switch (state->current_effect) {
        case EFFECT_WATER_REFLECT: {
            s16 line = (s16)(WATER_LINE + ((NGSin((angle_t)frame) * 12) >> FIX_SHIFT));
            NGRasterSetLines(state->water_shadow, line, SCREEN_HEIGHT);
            NGRasterSetLines(state->water_wave, line, SCREEN_HEIGHT);
            break;
        }
        case EFFECT_SCANLINE_DARK:
            NGRasterSetLines(state->bands, (s16) - ((frame >> 3) & 7), 4 * 64);
            break;
        case EFFECT_RAIN:
            NGGraphicSetPosition(state->rain, (s16)((frame * RAIN_DRIFT) & 31),
                                 (s16)(((frame * RAIN_FALL) & 63) - 64));
            break;
        default:
            break;
    }
}

static const char *get_effect_name(RasterEffect effect) {
    switch (effect) {
        case EFFECT_GRADIENT_SKY:
            return "Gradient Sky   ";
        case EFFECT_WATER_REFLECT:
            return "Water Reflect  ";
        case EFFECT_SCANLINE_DARK:
            return "Scanline Dark  ";
        case EFFECT_HEAT_WAVE:
            return "Heat Wave      ";
        case EFFECT_RAIN:
            return "Rain           ";
        default:
            return "Unknown        ";
    }
}

static void draw_info(void) {
    NGTextPrint(NGFixLayoutAlign(NG_ALIGN_CENTER, NG_ALIGN_TOP), 0, "RASTER EFFECTS DEMO");

    NGTextPrint(NGFixLayoutXY(NG_FIX_SAFE_LEFT, 4), 0, "LINE BY LINE");
    NGTextPrint(NGFixLayoutXY(NG_FIX_SAFE_LEFT, 5), 0, "------------");
    NGTextPrint(NGFixLayoutXY(NG_FIX_SAFE_LEFT, 7), 0, "Effect:");
    NGTextPrint(NGFixLayoutXY(NG_FIX_SAFE_LEFT, 8), 0, "Status:");
    NGTextPrint(NGFixLayoutXY(NG_FIX_SAFE_LEFT, 10), 0, "Timer interrupts change");
    NGTextPrint(NGFixLayoutXY(NG_FIX_SAFE_LEFT, 11), 0, "colors and positions while");
    NGTextPrint(NGFixLayoutXY(NG_FIX_SAFE_LEFT, 12), 0, "the picture is drawn.");

    NGTextPrint(NGFixLayoutXY(NG_FIX_SAFE_LEFT, 14), 0, "Press A to toggle effect");
    NGTextPrint(NGFixLayoutXY(NG_FIX_SAFE_LEFT, 15), 0, "Press B for next effect");
}

static void update_info(void) {
    NGTextPrint(NGFixLayoutXY(12, 7), 0, get_effect_name(state->current_effect));
    NGTextPrint(NGFixLayoutXY(12, 8), 0, state->effect_enabled ? "ENABLED " : "DISABLED");
}

static void clear_fix_content(void) {
    NGFixClear(0, 0, 40, 28);
}

static void restore_fix_content(void) {
    draw_info();
    update_info();
}

void RasterDemoInit(void) {
    state = NG_ARENA_ALLOC(&ng_arena_state, RasterDemoState);
    state->switch_target = 0;
    state->menu_open = 0;
    state->current_effect = EFFECT_GRADIENT_SKY;
    state->frame_counter = 0;
    state->effect_enabled = 0;

    NGPalSetBackdrop(NG_COLOR_BLACK);
    NGRasterInit(&ng_arena_state, 260);

    NGGraphicConfig strip_cfg = {
        .width = STRIP_WIDTH,
        .height = SCREEN_HEIGHT,
        .tile_mode = NG_GRAPHIC_TILE_REPEAT,
        .layer = NG_GRAPHIC_LAYER_BACKGROUND,
        .z_order = 0,
    };
    state->strip = NGGraphicCreate(&strip_cfg);
    NGGraphicSetSource(state->strip, &NGVisualAsset_checkerboard,
                       NGVisualAsset_checkerboard.palette);
    NGGraphicSetPosition(state->strip, STRIP_X, 0);
    NGGraphicSetVisible(state->strip, 0);

    NGGraphicConfig rain_cfg = {
        .width = RAIN_WIDTH,
        .height = RAIN_HEIGHT,
        .tile_mode = NG_GRAPHIC_TILE_REPEAT,
        .layer = NG_GRAPHIC_LAYER_ENTITY, /* It needs 32 sprites */
        .z_order = 0,
    };
    state->rain = NGGraphicCreate(&rain_cfg);
    NGGraphicSetSource(state->rain, &NGVisualAsset_rain_streaks, NGPAL_RAIN_STREAKS);
    NGGraphicSetVisible(state->rain, 0);

    draw_info();

    state->menu = NGMenuCreateDefault(&ng_arena_state, 10);
    NGSceneMenuInit(&state->scene_menu, state->menu, "RASTER DEMO");
    NGSceneMenuAddAction(&state->scene_menu, ACT_RESUME, "Resume");
    NGSceneMenuAddAction(&state->scene_menu, ACT_TOGGLE_FX, "Toggle Effect");
    NGSceneMenuAddAction(&state->scene_menu, ACT_NEXT_FX, "Next Effect");
    NGSceneMenuBuild(&state->scene_menu);
    NGMenuSetDefaultSounds(state->menu);
    NGEngineSetActiveMenu(state->menu);
}

u8 RasterDemoUpdate(void) {
    state->frame_counter++;

    if (state->effect_enabled)
        animate_effect();

    /* Update info display only when menu is closed */
    if (!state->menu_open) {
        update_info();
    }

    /* Direct button input */
    if (NGInputPressed(NG_PLAYER_1, NG_BTN_A)) {
        if (state->effect_enabled) {
            disable_raster_effect();
        } else {
            enable_raster_effect();
        }
    }

    if (NGInputPressed(NG_PLAYER_1, NG_BTN_B)) {
        u8 was_enabled = state->effect_enabled;
        if (was_enabled) {
            disable_raster_effect();
        }
        state->current_effect = (RasterEffect)((state->current_effect + 1) % EFFECT_COUNT);
        if (was_enabled) {
            enable_raster_effect();
        }
    }

    /* Menu handling */
    if (NGInputPressed(NG_PLAYER_1, NG_BTN_START)) {
        if (state->menu_open) {
            NGMenuHide(state->menu);
            state->menu_open = 0;
            restore_fix_content();
        } else {
            clear_fix_content();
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
            restore_fix_content();
            state->switch_target = ev.scene;
        } else if (ev.kind == NG_SCENE_MENU_CLOSED) {
            NGMenuHide(state->menu);
            state->menu_open = 0;
            restore_fix_content();
        } else if (ev.kind == NG_SCENE_MENU_ACTION) {
            switch (ev.action) {
                case ACT_RESUME:
                    NGMenuHide(state->menu);
                    state->menu_open = 0;
                    restore_fix_content();
                    break;
                case ACT_TOGGLE_FX:
                    if (state->effect_enabled) {
                        disable_raster_effect();
                    } else {
                        enable_raster_effect();
                    }
                    break;
                case ACT_NEXT_FX: {
                    u8 was_enabled = state->effect_enabled;
                    if (was_enabled) {
                        disable_raster_effect();
                    }
                    state->current_effect =
                        (RasterEffect)((state->current_effect + 1) % EFFECT_COUNT);
                    if (was_enabled) {
                        enable_raster_effect();
                    }
                } break;
            }
        }
    }

    return state->switch_target;
}

void RasterDemoCleanup(void) {
    /* Disable raster effects */
    disable_raster_effect();

    NGGraphicDestroy(state->rain);
    NGGraphicDestroy(state->strip);

    /* Clear fix layer */
    NGFixClear(0, 0, 40, 28);

    NGMenuDestroy(state->menu);

    NGPalSetBackdrop(NG_COLOR_BLACK);
}
