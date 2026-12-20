/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file copper_demo.c
 * @brief Phase 4A showcase: NeoCopper bare-metal 68000 ASM raster engine.
 *
 * Demonstrates:
 * - Smooth multi-band sunset sky gradient via OP_PAL (0 sprites)
 * - Mid-frame hardware Palette Bank 0/1 flip at the horizon (512 palettes)
 * - 60 FPS perspective-foreshortened curving 3D floor/road via 2-scanline
 *   sticky-chained SCB3 (Y texture mapping) + SCB4 (X curvature) writes
 * - Dynamic per-band depth fog palette shading in Palette Bank 1
 * - Mid-frame hardware Shadow tunnel curtain (OP_SHADOW, 1-cycle cost)
 * - Interactive steering, speed, shadow toggle, and 3 Copper presets
 */

#include "copper_demo.h"
#include "../demo_ids.h"
#include "../scenemenu.h"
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
#include <ng_sprite.h>
#include <parallax.h>
#include <scene.h>
#include <ui.h>
#include <progear_assets.h>

#define COPPER_BUF_CAP 384

#define HORIZON_LINE     104
#define SKY_BANDS        13 /* 13 * 8 = 104 scanlines */
#define SKY_BAND_LINES   8
#define FLOOR_BANDS      58 /* 58 * 2 = 116 scanlines (104..220) */
#define FLOOR_BAND_LINES 2
#define FLOOR_WIDTH      384
#define FLOOR_HEIGHT     128
#define FLOOR_ROWS       8
#define FLOOR_BASE_X     (-32)

#define ACT_RESUME        0
#define ACT_NEXT_MODE     1
#define ACT_TOGGLE_SHADOW 2

typedef enum {
    COPPER_MODE_ROAD = 0,
    COPPER_MODE_WATER,
    COPPER_MODE_TUNNEL,
    COPPER_MODE_COUNT
} CopperMode;

typedef struct CopperDemoState {
    NGMenuHandle menu;
    NGSceneMenu scene_menu;
    NGParallaxHandle clouds_far;
    NGParallaxHandle clouds_mid;
    NGGraphic *floor_strip;
    NGCopperList copper;
    NGCopperCmd *copper_buf0;
    NGCopperCmd *copper_buf1;
    u8 menu_open;
    u8 switch_target;
    CopperMode mode;
    u8 shadow_enabled;
    u16 frame;
    s16 steer;      /* -64..+64 curve intensity */
    s16 scroll_pos; /* 8.4 fixed-ish perspective Z scroll */
    s16 speed;      /* 2..14 scroll speed */
} CopperDemoState;

static CopperDemoState *state;

/* Precomputed perspective depth LUT: z[b] = 1024 / (b + 6) for b = 0..57.
 * Zero runtime divisions inside the per-frame Copper builder! */
static const u16 PERSP_Z[FLOOR_BANDS] = {
    171, 146, 128, 114, 102, 93, 85, 79, 73, 68, 64, 60, 57, 54, 51, 49, 47, 45, 43, 41,
    39,  38,  37,  35,  34,  33, 32, 31, 30, 29, 28, 28, 27, 26, 26, 25, 24, 24, 23, 23,
    22,  22,  21,  21,  20,  20, 20, 19, 19, 19, 18, 18, 18, 17, 17, 17, 16, 16,
};

/* Precomputed quadratic curve weight LUT: ((58 - b)^2) >> 3 for b = 0..57.
 * Lets road curvature use a single 16x16 hardware MULS.W instead of 32-bit math. */
static const s16 CURVE_SQ[FLOOR_BANDS] = {
    420, 406, 392, 378, 364, 351, 338, 325, 312, 300, 288, 276, 264, 253, 242,
    231, 220, 210, 200, 190, 180, 171, 162, 153, 144, 136, 128, 120, 112, 105,
    98,  91,  84,  78,  72,  66,  60,  55,  50,  45,  40,  36,  32,  28,  24,
    21,  18,  15,  12,  10,  8,   6,   4,   3,   2,   1,   0,   0,
};

/* Sunset sky gradient (13 bands from deep indigo zenith to warm amber horizon) */
static const NGColor SKY_GRADIENT[SKY_BANDS] = {
    NG_RGB(2, 1, 7),   NG_RGB(4, 2, 10),  NG_RGB(7, 3, 13),   NG_RGB(11, 4, 15), NG_RGB(15, 5, 16),
    NG_RGB(19, 6, 15), NG_RGB(23, 8, 13), NG_RGB(26, 10, 10), NG_RGB(28, 13, 8), NG_RGB(30, 16, 6),
    NG_RGB(31, 20, 6), NG_RGB(31, 24, 8), NG_RGB(31, 28, 14),
};

/* Cyber night sky gradient (for tunnel mode) */
static const NGColor TUNNEL_GRADIENT[SKY_BANDS] = {
    NG_RGB(1, 0, 5),    NG_RGB(2, 1, 8),    NG_RGB(3, 2, 11),   NG_RGB(4, 3, 14),
    NG_RGB(5, 5, 17),   NG_RGB(6, 7, 20),   NG_RGB(7, 9, 22),   NG_RGB(8, 12, 24),
    NG_RGB(10, 15, 26), NG_RGB(12, 18, 28), NG_RGB(14, 21, 29), NG_RGB(16, 24, 30),
    NG_RGB(20, 28, 31),
};

/* Bank 1 road palette depth ramp: 8 steps from distant horizon fog to crisp foreground */
static const NGColor ROAD_COL1[8] = {
    NG_RGB(14, 6, 16),  NG_RGB(17, 7, 20),  NG_RGB(21, 8, 24),  NG_RGB(25, 10, 27),
    NG_RGB(28, 12, 29), NG_RGB(30, 16, 30), NG_RGB(31, 20, 31), NG_RGB(31, 24, 31),
};
static const NGColor ROAD_COL2[8] = {
    NG_RGB(4, 2, 9),   NG_RGB(5, 3, 11),  NG_RGB(5, 5, 14),  NG_RGB(6, 7, 17),
    NG_RGB(6, 10, 20), NG_RGB(7, 13, 23), NG_RGB(8, 16, 26), NG_RGB(10, 20, 29),
};

/* Bank 1 water reflection palette ramp (shimmering deep cyan/blue) */
static const NGColor WATER_COL1[8] = {
    NG_RGB(18, 24, 28), NG_RGB(14, 22, 27), NG_RGB(10, 19, 26), NG_RGB(7, 16, 24),
    NG_RGB(5, 13, 22),  NG_RGB(4, 11, 20),  NG_RGB(3, 9, 17),   NG_RGB(2, 7, 14),
};
static const NGColor WATER_COL2[8] = {
    NG_RGB(10, 15, 21), NG_RGB(7, 12, 19), NG_RGB(5, 10, 17), NG_RGB(3, 8, 15),
    NG_RGB(2, 6, 13),   NG_RGB(1, 5, 11),  NG_RGB(1, 4, 9),   NG_RGB(0, 3, 7),
};

static const char *mode_name(CopperMode m) {
    switch (m) {
        case COPPER_MODE_ROAD:
            return "OUTRUN 3D ROAD";
        case COPPER_MODE_WATER:
            return "WATER MIRROR  ";
        case COPPER_MODE_TUNNEL:
            return "CYBER TUNNEL  ";
        default:
            return "NEOCOPPER     ";
    }
}

static void draw_header(void) {
    NGTextPrint(NGFixLayoutAlign(NG_ALIGN_CENTER, NG_ALIGN_TOP), 0, "NEOCOPPER ASM RASTER");
    NGTextPrint(NGFixLayoutXY(2, 4), 0, mode_name(state->mode));
    NGTextPrint(NGFixLayoutXY(20, 4), 0, state->shadow_enabled ? "SHADOW:ON " : "SHADOW:OFF");
    NGTextPrint(NGFixLayoutOffset(NG_ALIGN_LEFT, NG_ALIGN_BOTTOM, 1, -1), 0,
                "DPAD:STEER/SPD  A:SHADOW  B:MODE");
}

static void init_bank1_palettes(void) {
    /* Load independent Bank 1 palettes (active below the horizon via OP_PALBANK).
     * Keep Fix Palette 0 crisp white/black so bottom HUD text reads cleanly in Bank 1. */
    static const NGColor road_pal[NG_PAL_SIZE] = {
        NG_COLOR_BLACK, NG_RGB(28, 12, 29), NG_RGB(6, 10, 20), NG_COLOR_WHITE,
        NG_COLOR_BLACK, NG_COLOR_BLACK,     NG_COLOR_BLACK,    NG_COLOR_BLACK,
        NG_COLOR_BLACK, NG_COLOR_BLACK,     NG_COLOR_BLACK,    NG_COLOR_BLACK,
        NG_COLOR_BLACK, NG_COLOR_BLACK,     NG_COLOR_BLACK,    NG_COLOR_BLACK,
    };

    NGWaitVBlank();
    NGPalSetBank(1);
    NGPalInitDefault();
    NGPalSet(NGPAL_CHECKERBOARD, road_pal);
    NGPalSetBank(0);
}

static void build_copper_list(u16 floor_first) {
    NGCopperList *c = &state->copper;
    NGCopperBegin(c, 0, NG_COPPER_RESET_PALBANK | NG_COPPER_RESET_SHADOW);

    /* Keep the sticky-chained floor strip hidden during the sky portion (height = 0)
     * so its upward-shifted SCB3 Y mapping never leaks above the horizon. */
    if (state->mode != COPPER_MODE_TUNNEL) {
        NGCopperSetSpriteY(c, floor_first, HORIZON_LINE, 0);
    }

    const NGColor *sky = (state->mode == COPPER_MODE_TUNNEL) ? TUNNEL_GRADIENT : SKY_GRADIENT;

    /* --- Top half: sky gradient (Bank 0, 0 sprites) --- */
    if (state->mode == COPPER_MODE_TUNNEL) {
        /* Full-screen undulating warp corridor (72 x 3-scanline bands = 216 lines) */
        u8 bands = 72;
        u8 sh_y0 = (u8)((state->frame * 2) % 180);
        u8 sh_y1 = (u8)(sh_y0 + 36);
        u8 shadow_on = 0;

        for (u8 b = 0; b < bands; b++) {
            u8 y = (u8)(b * 3);
            if (b == 36) {
                NGCopperSetPalBank(c, 1);
            }
            if ((b & 7) == 0) {
                u8 ci = (u8)((b >> 3) % SKY_BANDS);
                NGCopperSetBackdrop(c, sky[ci]);
            }
            angle_t a = (angle_t)(state->frame * 4 + b * 9);
            s16 wave = (s16)((NGSin(a) * (12 + (state->steer >> 2))) >> FIX_SHIFT);
            s16 y_tex = (s16)(y - ((s16)(b + (state->scroll_pos >> 2)) & 31));
            NGCopperSetSpriteX(c, floor_first, (s16)(FLOOR_BASE_X + wave));
            NGCopperSetSpriteY(c, floor_first, y_tex, FLOOR_ROWS);

            if (state->shadow_enabled) {
                u8 want = (y >= sh_y0 && y < sh_y1) ? 1 : 0;
                if (want != shadow_on) {
                    NGCopperSetShadow(c, want);
                    shadow_on = want;
                }
            }
            NGCopperAdvanceLines(c, 3);
        }
        NGCopperCommit(c);
        return;
    }

    for (u8 i = 0; i < SKY_BANDS; i++) {
        NGCopperSetBackdrop(c, sky[i]);
        NGCopperAdvanceLines(c, SKY_BAND_LINES);
    }

    /* --- Horizon split (line 104): 1-cycle hardware Palette Bank 1 flip! --- */
    NGCopperSetPalBank(c, 1);
    NGCopperSetBackdrop(c,
                        (state->mode == COPPER_MODE_WATER) ? NG_RGB(2, 10, 18) : NG_RGB(4, 1, 9));

    const NGColor *c1_ramp = (state->mode == COPPER_MODE_WATER) ? WATER_COL1 : ROAD_COL1;
    const NGColor *c2_ramp = (state->mode == COPPER_MODE_WATER) ? WATER_COL2 : ROAD_COL2;

    /* Volumetric hardware shadow band sweeps down the perspective floor */
    u8 sh_start = (u8)((state->frame >> 1) % 46);
    u8 sh_end = (u8)(sh_start + 12);
    u8 shadow_on = 0;

    for (u8 b = 0; b < FLOOR_BANDS; b++) {
        u8 y = (u8)(HORIZON_LINE + b * FLOOR_BAND_LINES);
        u16 z = PERSP_Z[b];
        u16 rz = (u16)(z + (u16)state->scroll_pos);

        /* Perspective-foreshortened texture Y mapping on sticky-chained head SCB3 */
        s16 y_tex = (s16)(y - (s16)(rz & 31u));

        /* Smooth road curvature (Road mode) or sinusoidal water ripples (Water mode) */
        s16 x_off;
        if (state->mode == COPPER_MODE_WATER) {
            angle_t a = (angle_t)(state->frame * 5 + b * 9);
            s16 amp = (s16)(2 + (b >> 3));
            x_off = (s16)((NGSin(a) * amp) >> FIX_SHIFT);
        } else {
            x_off = (s16)(NGMuls16(state->steer, CURVE_SQ[b]) >> 8);
        }

        NGCopperSetSpriteX(c, floor_first, (s16)(FLOOR_BASE_X + x_off));
        NGCopperSetSpriteY(c, floor_first, y_tex, FLOOR_ROWS);

        /* Depth-graded palette ramp every 8 bands (zero extra palettes) */
        if ((b & 7) == 0) {
            u8 depth_idx = (u8)(b >> 3);
            if (depth_idx > 7)
                depth_idx = 7;
            NGCopperSetPalColor(c, NGPAL_CHECKERBOARD, 1, c1_ramp[depth_idx]);
            NGCopperSetPalColor(c, NGPAL_CHECKERBOARD, 2, c2_ramp[depth_idx]);
        }

        if (state->shadow_enabled) {
            u8 want = (b >= sh_start && b < sh_end) ? 1 : 0;
            if (want != shadow_on) {
                NGCopperSetShadow(c, want);
                shadow_on = want;
            }
        }

        NGCopperAdvanceLines(c, FLOOR_BAND_LINES);
    }

    NGCopperCommit(c);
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

void CopperDemoInit(void) {
    state = NG_ARENA_ALLOC(&ng_arena_state, CopperDemoState);
    state->switch_target = 0;
    state->menu_open = 0;
    state->mode = COPPER_MODE_ROAD;
    state->shadow_enabled = 1;
    state->frame = 0;
    state->steer = 24;
    state->scroll_pos = 0;
    state->speed = 6;

    state->copper_buf0 = NG_ARENA_ALLOC_ARRAY(&ng_arena_state, NGCopperCmd, COPPER_BUF_CAP);
    state->copper_buf1 = NG_ARENA_ALLOC_ARRAY(&ng_arena_state, NGCopperCmd, COPPER_BUF_CAP);
    NGCopperListInit(&state->copper, state->copper_buf0, state->copper_buf1, COPPER_BUF_CAP);

    NGCameraSetPos(0, 0);
    NGCameraSetZoom(NG_CAM_ZOOM_100);
    NGPalSetBackdrop(SKY_GRADIENT[0]);

    init_bank1_palettes();

    /* Sky cloud layers in Palette Bank 0 */
    state->clouds_far =
        NGParallaxCreate(&NGVisualAsset_cloud_far, NG_PARALLAX_WIDTH_INFINITE, 0, FIX(0.2), 0);
    NGParallaxSetAutoScroll(state->clouds_far, FIX(0.15), 0);
    NGParallaxAddToScene(state->clouds_far, 0, 12, 0);

    state->clouds_mid =
        NGParallaxCreate(&NGVisualAsset_cloud_mid, NG_PARALLAX_WIDTH_INFINITE, 0, FIX(0.5), 0);
    NGParallaxSetAutoScroll(state->clouds_mid, FIX(0.35), 0);
    NGParallaxAddToScene(state->clouds_mid, 0, 46, 1);

    /* Sticky-chained perspective floor strip (1-write SCB3/SCB4 per band in NeoCopper) */
    NGGraphicConfig floor_cfg = {
        .width = FLOOR_WIDTH,
        .height = FLOOR_HEIGHT,
        .tile_mode = NG_GRAPHIC_TILE_REPEAT,
        .layer = NG_GRAPHIC_LAYER_WORLD,
        .z_order = 10,
        .chain_mode = NG_GRAPHIC_CHAIN_ON,
    };
    state->floor_strip = NGGraphicCreate(&floor_cfg);
    NGGraphicSetSource(state->floor_strip, &NGVisualAsset_checkerboard, NGPAL_CHECKERBOARD);
    NGGraphicSetPosition(state->floor_strip, FLOOR_BASE_X, HORIZON_LINE);
    NGGraphicSetVisible(state->floor_strip, 1);
    NGGraphicSetPauseBehavior(state->floor_strip, NG_PAUSE_HIDE);

    state->menu = NGMenuCreateFix(&ng_arena_state, 10);
    NGMenuSetUseHardwareShadow(state->menu, 1);
    NGSceneMenuInit(&state->scene_menu, state->menu, "NEOCOPPER");
    NGSceneMenuAddAction(&state->scene_menu, ACT_RESUME, "Resume");
    NGSceneMenuAddAction(&state->scene_menu, ACT_NEXT_MODE, "Next Effect");
    NGSceneMenuAddAction(&state->scene_menu, ACT_TOGGLE_SHADOW, "Toggle Shadow");
    NGSceneMenuBuild(&state->scene_menu);
    NGMenuSetDefaultSounds(state->menu);
    NGEngineSetActiveMenu(state->menu);

    draw_header();

    NGDebugSetEnabled(1);
    NGDebugResetPeaks();
}

u8 CopperDemoUpdate(void) {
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
                case ACT_NEXT_MODE:
                    state->mode = (CopperMode)((state->mode + 1) % COPPER_MODE_COUNT);
                    break;
                case ACT_TOGGLE_SHADOW:
                    state->shadow_enabled ^= 1;
                    break;
            }
        }
        return state->switch_target;
    }

    state->frame++;

    /* Interactive steering, speed, shadow curtain, and mode cycling */
    s8 dx = NGInputGetX(NG_PLAYER_1);
    if (dx != 0) {
        state->steer = (s16)(state->steer + dx * 2);
        if (state->steer < -64)
            state->steer = -64;
        if (state->steer > 64)
            state->steer = 64;
    } else if (state->mode == COPPER_MODE_ROAD) {
        /* Gentle automatic S-curve sway when player is not steering */
        angle_t sway = (angle_t)(state->frame >> 1);
        state->steer = (s16)((NGSin(sway) * 44) >> FIX_SHIFT);
    }

    s8 dy = NGInputGetY(NG_PLAYER_1);
    if (dy < 0 && state->speed < 14) {
        state->speed++;
    } else if (dy > 0 && state->speed > 1) {
        state->speed--;
    }

    if (NGInputPressed(NG_PLAYER_1, NG_BTN_A)) {
        state->shadow_enabled ^= 1;
        draw_header();
    }
    if (NGInputPressed(NG_PLAYER_1, NG_BTN_B)) {
        state->mode = (CopperMode)((state->mode + 1) % COPPER_MODE_COUNT);
        NGParallaxSetVisible(state->clouds_far, state->mode != COPPER_MODE_TUNNEL);
        NGParallaxSetVisible(state->clouds_mid, state->mode != COPPER_MODE_TUNNEL);
        draw_header();
    }

    /* Advance perspective scroll and parallax clouds in response to steering */
    state->scroll_pos = (s16)(state->scroll_pos + state->speed);
    NGCameraMove(FIX((s32)state->steer) >> 5, 0);

    /* Wait until floor_strip has its hardware sprite allocated (frame 1+) before
     * committing the NeoCopper command list so initial SCB1 upload never races. */
    u16 floor_first = 0;
    u8 floor_count = 0;
    if (NGGraphicGetSpriteRange(state->floor_strip, &floor_first, &floor_count) &&
        floor_count > 0) {
        build_copper_list(floor_first);
    }

    NGDebugDrawHUD(26);
    return state->switch_target;
}

void CopperDemoCleanup(void) {
    NGEngineResume();
    NGCopperDisable();
    NGPalSetBank(0);
    NGPalSetShadow(0);

    NGGraphicDestroy(state->floor_strip);
    NGParallaxRemoveFromScene(state->clouds_mid);
    NGParallaxDestroy(state->clouds_mid);
    NGParallaxRemoveFromScene(state->clouds_far);
    NGParallaxDestroy(state->clouds_far);
    NGMenuDestroy(state->menu);
    NGFixClearAll();
}
