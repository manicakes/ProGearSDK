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
 *    retro sun, true perspective-tapered 3-lane OutRun highway (10px horizon
 *    widening linearly to 264px foreground via dual-phase SCB3 row remapping +
 *    quadratic curve & lateral steering SCB4 projection + infinite depth-shaded
 *    NeoCopper alternating grass stripes), arcade sports coupe with responsive
 *    lane steering and curve centrifugal drift, and a bold 56-scanline hardware
 *    Shadow overpass sweeping across the road and car.
 * 2. WATER MIRROR: Sunset skyline and glowing sun reflected in a shimmering
 *    lake (SCB4 sine-wave ripples + gentle SCB3 shimmer + Bank 1 ocean tint).
 * 3. CYBER TUNNEL: Converging symmetric ceiling + floor hyperspace wormhole
 *    with Bank 0 (cool cyan) -> Bank 1 (warm gold) mid-frame palette swap.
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

#define HORIZON_PX       111 /* Exact screen Y where 13x8 Copper sky hands off to ground */
#define SKY_BANDS        13  /* 13 * 8 = 104 Copper lines -> fires ground split at screen y=111 */
#define SKY_BAND_LINES   8
#define FLOOR_BANDS      56 /* 56 * 2 = 112 scanlines (111..222); line 223 resets before VBlank */
#define FLOOR_BAND_LINES 2
#define FLOOR_WIDTH      384
#define FLOOR_HEIGHT     256
#define FLOOR_ROWS       16
#define FLOOR_BASE_X     (-32)

#define PLAYER_X_MAX_FP (120 << 4) /* +/-120px lateral travel (lanes -> curbs -> grass) */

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
    s16 road_curve;   /* -56..+56 autonomous highway bend at horizon */
    s16 player_x_fp;  /* 12.4 fixed-point car lateral offset on road (-120..+120 px) */
    s16 steer_vel;    /* -16..+16 responsive steering lean */
    s16 sun_pan_fp;   /* 12.4 fixed-point sun horizontal parallax across turns */
    s16 tunnel_steer; /* -56..+56 interactive Cyber Tunnel curve steering */
    u16 scroll_accum; /* 15.1 fixed perspective Z scroll */
    u32 track_dist;   /* Distance along looping OutRun course */
    u8 speed;         /* 1..6 (default 3 = crisp arcade cruise) */
} CopperDemoState;

static CopperDemoState *state;

/* Precomputed perspective depth LUT: z[b] = 1200 / (b + 6) for b = 0..55.
 * Zero runtime divisions inside the per-frame Copper builder! */
static const u16 PERSP_Z[FLOOR_BANDS] = {
    200, 171, 150, 133, 120, 109, 100, 92, 86, 80, 75, 71, 67, 63, 60, 57, 55, 52, 50,
    48,  46,  44,  43,  41,  40,  39,  38, 36, 35, 34, 33, 32, 32, 31, 30, 29, 29, 28,
    27,  27,  26,  26,  25,  24,  24,  24, 23, 23, 22, 22, 21, 21, 21, 20, 20, 20,
};

/* Precomputed quadratic road curve weight: ((55 - b)^2 * 256) / (55 * 55) for b = 0..55.
 * 256 at horizon (b=0) -> 0 right beneath the foreground car (b=55). */
static const s16 CURVE_SQ[FLOOR_BANDS] = {
    256, 247, 238, 229, 220, 212, 203, 195, 187, 179, 171, 164, 156, 149, 142, 135, 129, 122, 116,
    110, 104, 98,  92,  87,  81,  76,  71,  66,  62,  57,  53,  49,  45,  41,  37,  34,  30,  27,
    24,  21,  19,  16,  14,  12,  10,  8,   7,   5,   4,   3,   2,   1,   1,   0,   0,   0,
};

/* Precomputed linear perspective lateral shift weight: (b * 256) / 55 for b = 0..55.
 * 0 at vanishing horizon (b=0) -> 256 at foreground bottom (b=55). */
static const s16 PERSP_LIN[FLOOR_BANDS] = {
    0,   5,   9,   14,  19,  23,  28,  33,  37,  42,  47,  51,  56,  61,  65,  70,  74,  79,  84,
    88,  93,  98,  102, 107, 112, 116, 121, 126, 130, 135, 140, 144, 149, 154, 158, 163, 168, 172,
    177, 182, 186, 191, 195, 200, 205, 209, 214, 219, 223, 228, 233, 237, 242, 247, 251, 256,
};

/* Looping 8-segment OutRun highway course (straight -> sweeping curves -> S-chicane) */
static const s16 COURSE_CURVES[8] = {0, 56, 68, 0, -64, -44, 56, -56};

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

/* Depth-shaded infinite NeoCopper alternating grass stripes (horizon -> foreground) */
static const NGColor GRASS_LIGHT[6] = {
    NG_RGB(13, 23, 8), NG_RGB(11, 22, 8), NG_RGB(9, 21, 7),
    NG_RGB(7, 20, 7),  NG_RGB(6, 19, 6),  NG_RGB(5, 18, 6),
};
static const NGColor GRASS_DARK[6] = {
    NG_RGB(8, 17, 6), NG_RGB(6, 16, 6), NG_RGB(5, 15, 5),
    NG_RGB(4, 14, 5), NG_RGB(3, 13, 4), NG_RGB(3, 12, 4),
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
     * For Cyber Tunnel, Bank 0 keeps cool cyan while Bank 1 flips to fiery gold/magenta! */
    NGColor tun_warm[NG_PAL_SIZE];
    NGColor tun_cool[NG_PAL_SIZE];

    NGWaitVBlank();
    NGPalSetBank(0);
    NGPalBackup(NGVisualAsset_copper_tunnel.palette, tun_cool);

    tun_warm[0] = tun_cool[0];
    for (u8 i = 1; i < NG_PAL_SIZE; i++) {
        u8 r = NGColorGetRed(tun_cool[i]);
        u8 g = NGColorGetGreen(tun_cool[i]);
        u8 b = NGColorGetBlue(tun_cool[i]);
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
        NGGraphicSetPosition(state->floor_strip, FLOOR_BASE_X, HORIZON_PX);
        NGParallaxSetVisible(state->clouds_far, 1);
        NGParallaxSetVisible(state->clouds_mid, 1);
        NGActorSetVisible(state->sun_actor, 1);
        NGActorSetPos(state->sun_actor, FIX(160), FIX(85));
        NGActorSetVisible(state->car_actor, 1);
    } else if (state->mode == COPPER_MODE_WATER) {
        NGGraphicSetSource(state->floor_strip, &NGVisualAsset_copper_water,
                           NGVisualAsset_copper_water.palette);
        NGGraphicSetPosition(state->floor_strip, FLOOR_BASE_X, HORIZON_PX);
        NGParallaxSetVisible(state->clouds_far, 1);
        NGParallaxSetVisible(state->clouds_mid, 1);
        NGActorSetVisible(state->sun_actor, 1);
        NGActorSetPos(state->sun_actor, FIX(160), FIX(86));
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
            u8 dist = (b < 36) ? (u8)(36 - b) : (u8)(b - 36);
            if (dist >= FLOOR_BANDS) {
                dist = FLOOR_BANDS - 1;
            }
            u16 z = PERSP_Z[dist];
            u16 rz = (u16)(z + scroll_z);

            s16 curve_x = (s16)(NGMuls16(state->tunnel_steer, CURVE_SQ[dist]) >> 8);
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

    /* Bold 56-scanline highway overpass / cloud shadow sweeping down the lower half */
    u8 sh_start = (u8)((state->frame >> 1) % 34);
    u8 sh_end = (u8)(sh_start + 28);
    u8 shadow_on = 0;

    if (state->mode == COPPER_MODE_WATER) {
        NGCopperSetBackdrop(c, NG_RGB(2, 6, 16));
        for (u8 b = 0; b < FLOOR_BANDS; b++) {
            u8 y = (u8)(HORIZON_PX + b * FLOOR_BAND_LINES);
            u16 src_row = (u16)((u16)b * 60u) >> 6;
            angle_t wave_a = (angle_t)(state->frame * 4 + b * 11);
            s16 amp = (s16)(2 + (b >> 3));
            s16 x_off = (s16)(NGMuls16(amp, (s16)(NGSin(wave_a) >> 8)) >> 8);
            s16 shimmer =
                (src_row >= 2)
                    ? (s16)(NGMuls16(2, (s16)(NGCos((angle_t)(state->frame * 3 + b * 7)) >> 8)) >>
                            8)
                    : 0;
            s16 y_tex = (s16)(y - (s16)src_row + shimmer);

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
        /* Hide floor sprite (height=0) in bottom overscan so next frame's sky is 100% clean */
        NGCopperSetSpriteY(c, floor_first, 240, 0);
        NGCopperCommit(c);
        return;
    }

    /* --- Mode 0: True Perspective-Tapered OutRun 3D Highway ---
     * copper_road.png (384x256) packs two full 120-line perspective road trapezoids
     * (10px wide at horizon widening linearly to 264px at bottom, transparent sides):
     *   Phase 0 (rows   0..119): red curbs + dashed lane dividers -> SCB3 Y = HORIZON_PX (111)
     *   Phase 1 (rows 128..247): white curbs + divider gaps       -> SCB3 Y = HORIZON_PX - 128
     * Changing SCB3 only on stripe-phase transitions + depth-shaded alternating NeoCopper
     * grass backdrop delivers pixel-perfect OutRun perspective scaling with infinite grass! */
    s16 player_x = (s16)(state->player_x_fp >> 4);
    u8 last_phase = 0xFF;
    NGColor last_grass = 0xFFFF;

    for (u8 b = 0; b < FLOOR_BANDS; b++) {
        u16 rz = (u16)(PERSP_Z[b] + scroll_z);
        u8 phase = (u8)((rz >> 4) & 1u);
        u8 depth = (b < 48) ? (u8)(b >> 3) : 5u;

        NGColor grass = phase ? GRASS_DARK[depth] : GRASS_LIGHT[depth];
        if (grass != last_grass) {
            NGCopperSetBackdrop(c, grass);
            last_grass = grass;
        }

        /* OutRun perspective X projection:
         *   - Quadratic road curve bends strongly near horizon (CURVE_SQ)
         *   - Steering laterally slides the road opposite player_x near foreground (PERSP_LIN) */
        s16 x_curve = (s16)(NGMuls16(state->road_curve, CURVE_SQ[b]) >> 8);
        s16 x_player = (s16)(-(NGMuls16(player_x, PERSP_LIN[b]) >> 8));
        s16 x_off = (s16)(x_curve + x_player);

        NGCopperSetSpriteX(c, floor_first, (s16)(FLOOR_BASE_X + x_off));

        if (phase != last_phase) {
            s16 y_spr = phase ? (s16)(HORIZON_PX - 128) : (s16)HORIZON_PX;
            NGCopperSetSpriteY(c, floor_first, y_spr, FLOOR_ROWS);
            last_phase = phase;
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

    /* Park floor sprite invisible (height=0) and preload horizon SCB4 X at line 223
     * (before VBlank) so the next frame's sky AND exact horizon scanline 111 are spotless! */
    NGCopperSetSpriteX(c, floor_first, (s16)(FLOOR_BASE_X + state->road_curve));
    NGCopperSetSpriteY(c, floor_first, 240, 0);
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
    state->road_curve = 0;
    state->player_x_fp = 0;
    state->steer_vel = 0;
    state->sun_pan_fp = 0;
    state->tunnel_steer = 16;
    state->scroll_accum = 0;
    state->track_dist = 0;
    state->speed = 3; /* Crisp, readable arcade highway cruise speed */

    state->copper_buf0 = NG_ARENA_ALLOC_ARRAY(&ng_arena_state, NGCopperCmd, COPPER_BUF_CAP);
    state->copper_buf1 = NG_ARENA_ALLOC_ARRAY(&ng_arena_state, NGCopperCmd, COPPER_BUF_CAP);
    NGCopperListInit(&state->copper, state->copper_buf0, state->copper_buf1, COPPER_BUF_CAP);

    NGCameraSetPos(0, 0);
    NGCameraSetZoom(NG_CAM_ZOOM_100);
    NGPalSetBackdrop(SKY_GRADIENT[0]);

    init_bank1_palettes();

    /* Sky cloud layers in Palette Bank 0 (kept strictly above HORIZON_PX = 111!) */
    state->clouds_far =
        NGParallaxCreate(&NGVisualAsset_cloud_far, NG_PARALLAX_WIDTH_INFINITE, 0, FIX(0.2), 0);
    NGParallaxSetAutoScroll(state->clouds_far, FIX(0.12), 0);
    NGParallaxAddToScene(state->clouds_far, 0, 6, 0);

    state->clouds_mid =
        NGParallaxCreate(&NGVisualAsset_cloud_mid, NG_PARALLAX_WIDTH_INFINITE, 0, FIX(0.5), 0);
    NGParallaxSetAutoScroll(state->clouds_mid, FIX(0.25), 0);
    NGParallaxAddToScene(state->clouds_mid, 0, -18, 1);

    /* Slatted retro setting sun kissing right above the horizon (y=85 -> bottom=109 < 111) */
    state->sun_actor = NGActorCreate(&NGVisualAsset_copper_sun);
    NGActorSetAnchor(state->sun_actor, NG_ANCHOR_CENTER);
    NGActorAddToScene(state->sun_actor, FIX(160), FIX(85), 2);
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

    /* Speed control (Up = accelerate, Down = brake) */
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

    s8 dx = NGInputGetX(NG_PLAYER_1);

    /* Advance perspective scroll and course distance */
    state->scroll_accum = (u16)(state->scroll_accum + state->speed);
    state->track_dist += state->speed;

    if (state->mode == COPPER_MODE_ROAD) {
        /* Smooth autonomous OutRun highway curvature along the 8-segment course */
        s16 target_curve = COURSE_CURVES[(state->track_dist >> 8) & 7u];
        if ((state->frame & 1u) == 0) {
            if (state->road_curve < target_curve) {
                state->road_curve++;
            } else if (state->road_curve > target_curve) {
                state->road_curve--;
            }
        }

        /* Responsive arcade steering: Left/Right moves the car smoothly across lanes,
         * staying in the chosen lane on release (zero snap-back!). */
        if (dx != 0) {
            s16 steer_step = (s16)((2 + (state->speed >> 1)) << 4);
            state->player_x_fp = (s16)(state->player_x_fp + NGMuls16(dx, steer_step));
            s16 target_vel = (s16)(dx * 16);
            if (state->steer_vel < target_vel) {
                state->steer_vel = (s16)(state->steer_vel + 2);
            } else if (state->steer_vel > target_vel) {
                state->steer_vel = (s16)(state->steer_vel - 2);
            }
        } else {
            if (state->steer_vel > 0) {
                state->steer_vel--;
            } else if (state->steer_vel < 0) {
                state->steer_vel++;
            }
        }

        /* Authentic OutRun centrifugal drift on corners (pushes gently toward outside) */
        s16 centrifugal = (s16)(NGMuls16(state->road_curve, state->speed) >> 5);
        state->player_x_fp = (s16)(state->player_x_fp - centrifugal);

        if (state->player_x_fp < -PLAYER_X_MAX_FP) {
            state->player_x_fp = -PLAYER_X_MAX_FP;
        } else if (state->player_x_fp > PLAYER_X_MAX_FP) {
            state->player_x_fp = PLAYER_X_MAX_FP;
        }

        /* Rotate sky clouds & setting sun smoothly opposite to road curve */
        s16 sky_turn = (s16)(NGMuls16(state->road_curve, state->speed) >> 6);
        NGCameraMove(FIX((s32)sky_turn) >> 2, 0);
        state->sun_pan_fp = (s16)(state->sun_pan_fp - (sky_turn << 1));
        if (state->sun_pan_fp < -(72 << 4)) {
            state->sun_pan_fp = -(72 << 4);
        } else if (state->sun_pan_fp > (72 << 4)) {
            state->sun_pan_fp = (72 << 4);
        }

        /* Position sports coupe with smooth steering lean + curb/grass rumble */
        s16 player_x = (s16)(state->player_x_fp >> 4);
        s16 car_x = (s16)(160 + (player_x >> 2) + (state->steer_vel >> 1));
        u8 off_road = (player_x < -98 || player_x > 98) ? 1u : 0u;
        s16 bounce =
            off_road ? (s16)((state->frame & 2u) ? -2 : 1) : (s16)((state->frame >> 3) & 1u);
        NGActorSetPos(state->car_actor, FIX(car_x), FIX((s16)(172 + bounce)));
        NGActorSetPos(state->sun_actor, FIX((s16)(160 + (state->sun_pan_fp >> 4))), FIX(85));
    } else if (state->mode == COPPER_MODE_TUNNEL) {
        if (dx != 0) {
            state->tunnel_steer = (s16)(state->tunnel_steer + dx * 2);
            if (state->tunnel_steer < -56) {
                state->tunnel_steer = -56;
            } else if (state->tunnel_steer > 56) {
                state->tunnel_steer = 56;
            }
        }
    } else if (dx != 0) {
        NGCameraMove(FIX((s32)dx), 0);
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
