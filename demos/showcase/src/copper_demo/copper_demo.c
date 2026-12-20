/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file copper_demo.c
 * @brief Phase 4A showcase: NeoCopper bare-metal 68000 ASM raster engine.
 *
 * Demonstrates three distinct 60 FPS hardware raster modes:
 * 1. OUTRUN 3D ROAD: Sunset sky gradient (OP_PAL), drifting clouds, slatted
 *    retro sun, curving perspective 3D OutRun highway (grass, red/white curbs,
 *    dashed lane via 2-line SCB3/SCB4 writes), arcade sports coupe, and a bold
 *    56-scanline hardware Shadow overpass sweeping across the road and car.
 * 2. WATER MIRROR: Sunset skyline and glowing sun reflected in a shimmering
 *    lake (SCB4 sine-wave ripples + gentle SCB3 shimmer + Bank 1 ocean tint).
 * 3. CYBER TUNNEL: Converging symmetric ceiling + floor hyperspace wormhole
 *    with Bank 0 (warm neon) -> Bank 1 (electric cyan) mid-frame palette swap.
 */

#include "copper_demo.h"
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
    NGActorHandle sun_actor;
    NGActorHandle car_actor;
    NGGraphic *floor_strip;
    NGCopperList copper;
    NGCopperCmd *copper_buf0;
    NGCopperCmd *copper_buf1;
    u8 menu_open;
    u8 switch_target;
    CopperMode mode;
    u8 shadow_enabled;
    u16 frame;
    s16 steer;        /* -56..+56 curve intensity */
    u16 scroll_accum; /* 15.1 fixed perspective Z scroll for smooth cruise speed */
    u8 speed;         /* 1..6 (default 2 = comfortable readable arcade speed) */
} CopperDemoState;

static CopperDemoState *state;

/* Precomputed perspective depth LUT: z[b] = 896 / (b + 7) for b = 0..57.
 * Zero runtime divisions inside the per-frame Copper builder! */
static const u16 PERSP_Z[FLOOR_BANDS] = {
    128, 112, 100, 90, 81, 75, 69, 64, 60, 56, 53, 50, 47, 45, 43, 41, 39, 37, 36, 34,
    33,  32,  31,  30, 29, 28, 27, 26, 26, 25, 24, 24, 23, 22, 22, 21, 21, 20, 20, 19,
    19,  19,  18,  18, 18, 17, 17, 17, 16, 16, 16, 15, 15, 15, 15, 14, 14, 14,
};

/* Precomputed quadratic road curve weight: ((58 - b)^2) >> 3 for b = 0..57. */
static const s16 CURVE_SQ[FLOOR_BANDS] = {
    420, 406, 392, 378, 364, 351, 338, 325, 312, 300, 288, 276, 264, 253, 242,
    231, 220, 210, 200, 190, 180, 171, 162, 153, 144, 136, 128, 120, 112, 105,
    98,  91,  84,  78,  72,  66,  60,  55,  50,  45,  40,  36,  32,  28,  24,
    21,  18,  15,  12,  10,  8,   6,   4,   3,   2,   1,   0,   0,
};

/* Sunset sky gradient (13 bands from deep indigo zenith to warm amber horizon) */
static const NGColor SKY_GRADIENT[SKY_BANDS] = {
    NG_RGB(3, 2, 10),  NG_RGB(5, 3, 14),   NG_RGB(8, 4, 17),   NG_RGB(12, 5, 19), NG_RGB(16, 6, 19),
    NG_RGB(20, 8, 16), NG_RGB(24, 10, 13), NG_RGB(27, 13, 10), NG_RGB(29, 16, 8), NG_RGB(30, 19, 6),
    NG_RGB(31, 22, 7), NG_RGB(31, 25, 10), NG_RGB(31, 28, 15),
};

/* Warm sunset water sky gradient (for Water Mirror mode) */
static const NGColor WATER_SKY[SKY_BANDS] = {
    NG_RGB(2, 2, 9),   NG_RGB(4, 3, 13),   NG_RGB(7, 4, 16),   NG_RGB(11, 6, 19), NG_RGB(15, 7, 20),
    NG_RGB(19, 9, 18), NG_RGB(23, 11, 15), NG_RGB(27, 14, 11), NG_RGB(30, 17, 8), NG_RGB(31, 20, 7),
    NG_RGB(31, 23, 8), NG_RGB(31, 26, 11), NG_RGB(31, 29, 16),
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

static void copy_pal_to_bank1(u8 pal_idx) {
    NGColor buf[NG_PAL_SIZE];
    NGPalSetBank(0);
    NGPalBackup(pal_idx, buf);
    NGPalSetBank(1);
    NGPalRestore(pal_idx, buf);
    NGPalSetBank(0);
}

static void init_bank1_palettes(void) {
    /* Populate Bank 1 so sprites below the horizon render cleanly after OP_PALBANK(1).
     * For Cyber Tunnel, Bank 0 gets warm amber/magenta neon while Bank 1 keeps cool cyan! */
    NGColor tun_warm[NG_PAL_SIZE];
    NGColor tun_cool[NG_PAL_SIZE];

    NGWaitVBlank();
    NGPalSetBank(0);
    NGPalBackup(NGVisualAsset_copper_tunnel.palette, tun_cool);

    /* Create a warm amber/magenta variant of the tunnel palette for Bank 1 */
    tun_warm[0] = tun_cool[0];
    for (u8 i = 1; i < NG_PAL_SIZE; i++) {
        u8 r = NGColorGetRed(tun_cool[i]);
        u8 g = NGColorGetGreen(tun_cool[i]);
        u8 b = NGColorGetBlue(tun_cool[i]);
        /* Swap R and B channels to shift cyan rings -> fiery gold/magenta */
        tun_warm[i] = NG_RGB(b, g, r);
    }

    NGPalSetBank(1);
    NGPalInitDefault();
    NGPalSetBank(0);

    copy_pal_to_bank1(NGVisualAsset_copper_road.palette);
    copy_pal_to_bank1(NGVisualAsset_copper_car.palette);
    copy_pal_to_bank1(NGVisualAsset_copper_water.palette);
    copy_pal_to_bank1(NGVisualAsset_copper_sun.palette);
    copy_pal_to_bank1(NGVisualAsset_cloud_mid.palette);

    NGPalSetBank(1);
    NGPalRestore(NGVisualAsset_copper_tunnel.palette, tun_warm);
    NGPalSetBank(0);
}

static void apply_mode_visuals(void) {
    if (state->mode == COPPER_MODE_ROAD) {
        NGGraphicSetSource(state->floor_strip, &NGVisualAsset_copper_road,
                           NGVisualAsset_copper_road.palette);
        NGGraphicSetPosition(state->floor_strip, FLOOR_BASE_X, HORIZON_LINE);
        NGParallaxSetVisible(state->clouds_far, 1);
        NGParallaxSetVisible(state->clouds_mid, 1);
        NGActorSetVisible(state->sun_actor, 1);
        NGActorSetPos(state->sun_actor, FIX(160), FIX(80));
        NGActorSetVisible(state->car_actor, 1);
    } else if (state->mode == COPPER_MODE_WATER) {
        NGGraphicSetSource(state->floor_strip, &NGVisualAsset_copper_water,
                           NGVisualAsset_copper_water.palette);
        NGGraphicSetPosition(state->floor_strip, FLOOR_BASE_X, HORIZON_LINE);
        NGParallaxSetVisible(state->clouds_far, 1);
        NGParallaxSetVisible(state->clouds_mid, 1);
        NGActorSetVisible(state->sun_actor, 1);
        NGActorSetPos(state->sun_actor, FIX(160), FIX(82));
        NGActorSetVisible(state->car_actor, 0);
    } else {
        NGGraphicSetSource(state->floor_strip, &NGVisualAsset_copper_tunnel,
                           NGVisualAsset_copper_tunnel.palette);
        NGGraphicSetPosition(state->floor_strip, FLOOR_BASE_X, 0);
        NGParallaxSetVisible(state->clouds_far, 0);
        NGParallaxSetVisible(state->clouds_mid, 0);
        NGActorSetVisible(state->sun_actor, 0);
        NGActorSetVisible(state->car_actor, 0);
    }
}

static void build_copper_list(u16 floor_first) {
    NGCopperList *c = &state->copper;
    u16 scroll_z = (u16)(state->scroll_accum >> 1);

    /* --- Mode 2: Full-screen symmetric 3D converging hyperspace tunnel --- */
    if (state->mode == COPPER_MODE_TUNNEL) {
        NGCopperBegin(c, 0, NG_COPPER_RESET_PALBANK | NG_COPPER_RESET_SHADOW);
        /* 72 x 3-scanline bands = 216 lines. Center vanishing horizon at band 36 (y=108). */
        u8 bands = 72;
        u8 sh_y0 = (u8)((state->frame * 2) % 160);
        u8 sh_y1 = (u8)(sh_y0 + 52);
        u8 shadow_on = 0;

        for (u8 b = 0; b < bands; b++) {
            u8 y = (u8)(b * 3);
            if (b == 36) {
                /* Mid-frame hardware Palette Bank 1 flip: cool cyan ceiling -> warm gold floor */
                NGCopperSetPalBank(c, 1);
            }
            /* Distance from center vanishing horizon (0 at center -> 36 at top/bottom edges) */
            u8 dist = (b < 36) ? (u8)(36 - b) : (u8)(b - 36);
            if (dist >= FLOOR_BANDS) {
                dist = FLOOR_BANDS - 1;
            }
            u16 z = PERSP_Z[dist];
            u16 rz = (u16)(z + scroll_z);

            /* Curving tunnel centerline (curves most strongly near distant vanishing center) */
            s16 curve_x = (s16)(NGMuls16(state->steer, CURVE_SQ[dist]) >> 9);
            angle_t wave_a = (angle_t)(state->frame * 3 + dist * 6);
            s16 sway = (s16)(NGMuls16(10, (s16)(NGSin(wave_a) >> 8)) >> 8);
            s16 y_tex = (s16)(y - (s16)(rz & 31u));

            NGCopperSetSpriteX(c, floor_first, (s16)(FLOOR_BASE_X + curve_x + sway));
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

    /* --- Modes 0 & 1: Sky gradient (OP_PAL ONLY — zero VRAM writes in lines 0..103!) --- */
    NGCopperBegin(c, 0, NG_COPPER_RESET_PALBANK | NG_COPPER_RESET_SHADOW);
    const NGColor *sky = (state->mode == COPPER_MODE_WATER) ? WATER_SKY : SKY_GRADIENT;

    for (u8 i = 0; i < SKY_BANDS; i++) {
        NGCopperSetBackdrop(c, sky[i]);
        NGCopperAdvanceLines(c, SKY_BAND_LINES);
    }

    /* --- Horizon split (line 104): hardware Palette Bank 1 flip --- */
    NGCopperSetPalBank(c, 1);
    NGCopperSetBackdrop(c,
                        (state->mode == COPPER_MODE_WATER) ? NG_RGB(2, 6, 16) : NG_RGB(6, 26, 10));

    /* Bold 56-scanline highway overpass / cloud shadow sweeping down the lower half */
    u8 sh_start = (u8)((state->frame >> 1) % 34);
    u8 sh_end = (u8)(sh_start + 28); /* 28 * 2 = 56 scanlines tall (unmistakable!) */
    u8 shadow_on = 0;

    for (u8 b = 0; b < FLOOR_BANDS; b++) {
        u8 y = (u8)(HORIZON_LINE + b * FLOOR_BAND_LINES);
        s16 x_off;
        s16 y_tex;

        if (state->mode == COPPER_MODE_WATER) {
            /* Reflected lake: gentle horizontal sine ripples growing toward foreground,
             * mapping the 64px reflected skyline/sun-pillar smoothly from horizon to bottom */
            u16 src_row = (u16)((u16)b * 62u) >> 6; /* 0..56 across 64px water texture */
            angle_t wave_a = (angle_t)(state->frame * 4 + b * 11);
            s16 amp = (s16)(2 + (b >> 3));
            x_off = (s16)(NGMuls16(amp, (s16)(NGSin(wave_a) >> 8)) >> 8);
            s16 shimmer =
                (s16)(NGMuls16(2, (s16)(NGCos((angle_t)(state->frame * 3 + b * 7)) >> 8)) >> 8);
            y_tex = (s16)(y - (s16)src_row + shimmer);
        } else {
            /* Classic OutRun 3D highway: perspective-foreshortened Z stripes + quadratic curve */
            u16 rz = (u16)(PERSP_Z[b] + scroll_z);
            y_tex = (s16)(y - (s16)(rz & 31u));
            x_off = (s16)(NGMuls16(state->steer, CURVE_SQ[b]) >> 9);
            if (x_off < -32)
                x_off = -32;
            else if (x_off > 32)
                x_off = 32;
        }

        NGCopperSetSpriteX(c, floor_first, (s16)(FLOOR_BASE_X + x_off));
        NGCopperSetSpriteY(c, floor_first, y_tex, FLOOR_ROWS);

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
        /* Pause NeoCopper BEFORE showing 9-slice menu so Bank 0 & timer are clean! */
        NGEnginePause();
        NGPalSetBackdrop(SKY_GRADIENT[0]);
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
    state->steer = 20;
    state->scroll_accum = 0;
    state->speed = 2; /* Comfortable, smooth arcade cruise speed */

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
    NGParallaxAddToScene(state->clouds_far, 0, 10, 0);

    state->clouds_mid =
        NGParallaxCreate(&NGVisualAsset_cloud_mid, NG_PARALLAX_WIDTH_INFINITE, 0, FIX(0.5), 0);
    NGParallaxSetAutoScroll(state->clouds_mid, FIX(0.35), 0);
    NGParallaxAddToScene(state->clouds_mid, 0, 44, 1);

    /* Slatted retro setting sun hovering right above the horizon */
    state->sun_actor = NGActorCreate(&NGVisualAsset_copper_sun);
    NGActorSetAnchor(state->sun_actor, NG_ANCHOR_CENTER);
    NGActorAddToScene(state->sun_actor, FIX(160), FIX(80), 2);
    NGActorSetScreenSpace(state->sun_actor, 1);

    /* Red arcade OutRun sports coupe cruising down the 3D highway */
    state->car_actor = NGActorCreate(&NGVisualAsset_copper_car);
    NGActorSetAnchor(state->car_actor, NG_ANCHOR_CENTER);
    NGActorAddToScene(state->car_actor, FIX(160), FIX(172), 25);
    NGActorSetScreenSpace(state->car_actor, 1);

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
    NGGraphicSetVisible(state->floor_strip, 1);
    NGGraphicSetPauseBehavior(state->floor_strip, NG_PAUSE_HIDE);
    apply_mode_visuals();

    /* Unified SDK 9-slice sprite pause menu */
    state->menu = NGMenuCreateDefault(&ng_arena_state, 10);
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
                case ACT_NEXT_MODE:
                    state->mode = (CopperMode)(state->mode + 1);
                    if (state->mode >= COPPER_MODE_COUNT) {
                        state->mode = COPPER_MODE_ROAD;
                    }
                    apply_mode_visuals();
                    NGMenuHide(state->menu);
                    set_menu_open(0);
                    break;
                case ACT_TOGGLE_SHADOW:
                    state->shadow_enabled ^= 1;
                    NGMenuHide(state->menu);
                    set_menu_open(0);
                    break;
            }
        }
        return state->switch_target;
    }

    state->frame++;

    /* Interactive steering, speed, shadow overpass toggle, and mode cycling */
    s8 dx = NGInputGetX(NG_PLAYER_1);
    if (dx != 0) {
        state->steer = (s16)(state->steer + dx * 2);
        if (state->steer < -56)
            state->steer = -56;
        if (state->steer > 56)
            state->steer = 56;
    } else if (state->mode != COPPER_MODE_WATER) {
        /* Gentle automatic S-curve sway when player is not steering */
        angle_t sway = (angle_t)(state->frame >> 1);
        state->steer = (s16)(NGMuls16(40, (s16)(NGSin(sway) >> 8)) >> 8);
    }

    s8 dy = NGInputGetY(NG_PLAYER_1);
    if (dy < 0 && state->speed < 6 && (state->frame & 3u) == 0) {
        state->speed++;
    } else if (dy > 0 && state->speed > 1 && (state->frame & 3u) == 0) {
        state->speed--;
    }

    if (NGInputPressed(NG_PLAYER_1, NG_BTN_A)) {
        state->shadow_enabled ^= 1;
        draw_header();
    }
    if (NGInputPressed(NG_PLAYER_1, NG_BTN_B)) {
        state->mode = (CopperMode)(state->mode + 1);
        if (state->mode >= COPPER_MODE_COUNT) {
            state->mode = COPPER_MODE_ROAD;
        }
        apply_mode_visuals();
        draw_header();
    }

    /* Advance perspective scroll and parallax clouds smoothly */
    state->scroll_accum = (u16)(state->scroll_accum + state->speed);
    if (state->mode == COPPER_MODE_ROAD) {
        NGCameraMove(FIX((s32)state->steer) >> 6, 0);
        /* Shift the sports coupe subtly with steering + gentle road suspension bounce */
        s16 car_x = (s16)(160 + (state->steer >> 2));
        s16 car_y = (s16)(172 + ((state->frame >> 3) & 1));
        NGActorSetPos(state->car_actor, FIX(car_x), FIX(car_y));
        NGActorSetPos(state->sun_actor, FIX((s16)(160 + (state->steer >> 3))), FIX(80));
    }

    /* Commit double-buffered NeoCopper command list once floor sprites are allocated */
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

    NGActorRemoveFromScene(state->car_actor);
    NGActorDestroy(state->car_actor);
    NGActorRemoveFromScene(state->sun_actor);
    NGActorDestroy(state->sun_actor);
    NGGraphicDestroy(state->floor_strip);
    NGParallaxRemoveFromScene(state->clouds_mid);
    NGParallaxDestroy(state->clouds_mid);
    NGParallaxRemoveFromScene(state->clouds_far);
    NGParallaxDestroy(state->clouds_far);
    NGMenuDestroy(state->menu);
    NGFixClearAll();
}
