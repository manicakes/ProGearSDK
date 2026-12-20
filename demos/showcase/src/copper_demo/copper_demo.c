/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file copper_demo.c
 * @brief Phase 4A showcase: NeoCopper bare-metal 68000 ASM raster engine.
 *
 * Demonstrates three distinct 60 FPS hardware raster modes driven by
 * zero-drift LSPC2 RELOAD_ZERO NeoCopper timing:
 * 1. OUTRUN 3D ROAD: Sunset sky gradient (OP_PAL), drifting clouds, slatted
 *    retro sun, true perspective-tapered 3-lane OutRun highway (10px horizon
 *    widening linearly to 264px foreground via dual-phase SCB3 row remapping +
 *    quadratic curve & lateral lane steering SCB4 projection + infinite
 *    depth-shaded NeoCopper alternating grass stripes), arcade sports coupe
 *    clamped cleanly inside the road shoulders, and a bold 56-scanline hardware
 *    Shadow overpass sweeping across the road and car.
 * 2. WATER MIRROR: Sunset skyline and glowing sun reflected in a shimmering
 *    lake (SCB4 sine-wave ripples + gentle SCB3 shimmer + Bank 1 ocean tint).
 * 3. CYBER TUNNEL: Full-screen 3D converging hourglass hyperspace corridor
 *    (ceiling narrowing to a glowing central warp portal + floor expanding out
 *    to full width) with Bank 0 (electric cyan) -> Bank 1 (fiery gold/magenta)
 *    mid-frame palette flip and a playable delta starfighter piloting inside.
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
#include <ng_interrupt.h>
#include <ng_math.h>
#include <ng_palette.h>
#include <ng_sprite.h>
#include <parallax.h>
#include <scene.h>
#include <ui.h>
#include <progear_assets.h>

#define COPPER_BUF_CAP 384

#define HORIZON_PX        105 /* Exact screen Y where 13x8 zero-drift Copper sky ends */
#define SKY_BANDS         13  /* 13 * 8 = 104 scanlines (0..104) */
#define SKY_BAND_LINES    8
#define FLOOR_BANDS       60 /* 60 * 2 = 120 scanlines (105..223) */
#define FLOOR_BAND_LINES  2
#define TUNNEL_BANDS      56 /* 56 * 4 = 224 scanlines (full screen 0..223, locked 60 FPS) */
#define TUNNEL_BAND_LINES 4
#define TUNNEL_CENTER_B   26 /* Band 26 = screen y = 104 (vanishing portal) */

#define FLOOR_WIDTH  384
#define FLOOR_HEIGHT 512
#define ROAD_ROWS    16
#define TUNNEL_ROWS  32
#define FLOOR_BASE_X (-32)

/* Strict road bounds so the Ferrari stays 100% on asphalt (never leaves the road!) */
#define PLAYER_X_MAX_FP (64 << 4)
#define SHIP_X_MAX_FP   (60 << 4)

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
    NGActorHandle ship_actor;
    NGGraphic *floor_strip;
    NGCopperList copper;
    NGCopperCmd *copper_buf0;
    NGCopperCmd *copper_buf1;
    volatile u16 floor_first; /* Cached head hardware sprite index for VBlank park */
    u8 menu_open;
    u8 switch_target;
    CopperMode mode;
    u8 shadow_enabled;
    u16 frame;
    s16 road_curve;   /* -64..+64 autonomous highway bend at horizon */
    s16 player_x_fp;  /* 12.4 fixed-point car lateral offset on asphalt (-64..+64 px) */
    s16 steer_vel;    /* -12..+12 responsive steering lean */
    s16 sun_pan_fp;   /* 12.4 fixed-point sun horizontal parallax across turns */
    s16 tunnel_curve; /* -56..+56 Cyber Tunnel autonomous curve */
    s16 ship_x_fp;    /* 12.4 fixed-point starfighter lateral position in Cyber Tunnel */
    u16 scroll_accum; /* 15.1 fixed perspective Z scroll */
    u32 track_dist;   /* Distance along looping course */
    u8 speed;         /* 1..6 (default 3 = crisp arcade cruise) */
} CopperDemoState;

static CopperDemoState *state;

/* Precomputed perspective depth LUT: z[b] = 1200 / (b + 6) for b = 0..59.
 * Zero runtime divisions inside the per-frame Copper builder! */
static const u16 PERSP_Z[FLOOR_BANDS] = {
    200, 171, 150, 133, 120, 109, 100, 92, 86, 80, 75, 71, 67, 63, 60, 57, 55, 52, 50, 48,
    46,  44,  43,  41,  40,  39,  38,  36, 35, 34, 33, 32, 32, 31, 30, 29, 29, 28, 27, 27,
    26,  26,  25,  24,  24,  24,  23,  23, 22, 22, 21, 21, 21, 20, 20, 20, 19, 19, 19, 18,
};

/* Precomputed quadratic curve weight: ((59 - b)^2 * 256) / (59 * 59) for b = 0..59.
 * 256 at vanishing horizon (b=0) -> 0 at foreground bottom (b=59). */
static const s16 CURVE_SQ[FLOOR_BANDS] = {
    256, 247, 239, 231, 222, 214, 207, 199, 191, 184, 177, 170, 163, 156, 149,
    142, 136, 130, 124, 118, 112, 106, 101, 95,  90,  85,  80,  75,  71,  66,
    62,  58,  54,  50,  46,  42,  39,  36,  32,  29,  27,  24,  21,  19,  17,
    14,  12,  11,  9,   7,   6,   5,   4,   3,   2,   1,   1,   0,   0,   0,
};

/* Precomputed linear perspective lateral shift weight: (b * 256) / 59 for b = 0..59.
 * 0 at vanishing horizon (b=0) -> 256 at foreground bottom (b=59). */
static const s16 PERSP_LIN[FLOOR_BANDS] = {
    0,   4,   9,   13,  17,  22,  26,  30,  35,  39,  43,  48,  52,  56,  61,
    65,  69,  74,  78,  82,  87,  91,  95,  100, 104, 108, 113, 117, 122, 126,
    130, 135, 139, 143, 148, 152, 156, 161, 165, 169, 174, 178, 182, 187, 191,
    195, 200, 204, 208, 213, 217, 221, 226, 230, 234, 239, 243, 247, 252, 256,
};

/* Looping 8-segment OutRun / Warp Tunnel course */
static const s16 COURSE_CURVES[8] = {0, 52, 64, 0, -60, -40, 52, -52};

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

/* Cyber Tunnel alternating neon side-wall depth stripes (top cyan/indigo, bottom amber/plum) */
static const NGColor TUN_TOP_A[6] = {
    NG_RGB(4, 11, 22), NG_RGB(3, 9, 20), NG_RGB(2, 8, 18),
    NG_RGB(2, 7, 16),  NG_RGB(1, 6, 14), NG_RGB(1, 5, 12),
};
static const NGColor TUN_TOP_B[6] = {
    NG_RGB(2, 5, 12), NG_RGB(1, 4, 10), NG_RGB(1, 3, 9),
    NG_RGB(1, 3, 8),  NG_RGB(0, 2, 7),  NG_RGB(0, 2, 6),
};
static const NGColor TUN_BOT_A[6] = {
    NG_RGB(18, 6, 14), NG_RGB(16, 5, 13), NG_RGB(14, 4, 11),
    NG_RGB(12, 4, 10), NG_RGB(11, 3, 9),  NG_RGB(10, 3, 8),
};
static const NGColor TUN_BOT_B[6] = {
    NG_RGB(9, 3, 9), NG_RGB(8, 2, 8), NG_RGB(7, 2, 7),
    NG_RGB(6, 2, 6), NG_RGB(5, 1, 5), NG_RGB(4, 1, 5),
};

/* Guaranteed VBlank sprite-park handler: runs inside _vblank BEFORE active display line 0.
 * Makes it hardware-impossible for the road or water strip to ever flash onto the upper sky! */
static void copper_vblank_park(void) {
    if (!state || state->menu_open || state->floor_first == 0) {
        return;
    }
    u16 spr = state->floor_first;
    if (state->mode == COPPER_MODE_TUNNEL) {
        NGSpriteYSet(spr, 0, TUNNEL_ROWS);
        NGSpriteXSet(spr, FLOOR_BASE_X);
    } else {
        NGSpriteYSet(spr, 240, 0); /* height=0: completely invisible in sky! */
        NGSpriteXSet(spr, (s16)(FLOOR_BASE_X + state->road_curve));
    }
}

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
    copy_pal_to_bank1(NGVisualAsset_ship_3d.palette);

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
        NGActorSetPos(state->sun_actor, FIX(160), FIX(78));
        NGActorSetVisible(state->car_actor, 1);
        NGActorSetVisible(state->ship_actor, 0);
    } else if (state->mode == COPPER_MODE_WATER) {
        NGGraphicSetSource(state->floor_strip, &NGVisualAsset_copper_water,
                           NGVisualAsset_copper_water.palette);
        NGGraphicSetPosition(state->floor_strip, FLOOR_BASE_X, HORIZON_PX);
        NGParallaxSetVisible(state->clouds_far, 1);
        NGParallaxSetVisible(state->clouds_mid, 1);
        NGActorSetVisible(state->sun_actor, 1);
        NGActorSetPos(state->sun_actor, FIX(160), FIX(80));
        NGActorSetVisible(state->car_actor, 0);
        NGActorSetVisible(state->ship_actor, 0);
    } else {
        NGGraphicSetSource(state->floor_strip, &NGVisualAsset_copper_tunnel,
                           NGVisualAsset_copper_tunnel.palette);
        NGGraphicSetPosition(state->floor_strip, FLOOR_BASE_X, 0);
        NGParallaxSetVisible(state->clouds_far, 0);
        NGParallaxSetVisible(state->clouds_mid, 0);
        NGActorSetVisible(state->sun_actor, 0);
        NGActorSetVisible(state->car_actor, 0);
        NGActorSetVisible(state->ship_actor, 1);
    }
}

static void build_copper_list(u16 floor_first) {
    NGCopperList *c = &state->copper;
    u16 scroll_z = (u16)(state->scroll_accum >> 1);

    /* --- Mode 2: Full-Screen 3D Perspective Hourglass Hyperspace Cyber Tunnel ---
     * copper_tunnel.png (384x512) packs two 224-line converging hourglass corridors
     * (20px central warp portal expanding linearly to 316px foreground on both ceiling
     * and floor): Phase 0 at rows 0..223 (y_spr=0), Phase 1 at rows 256..479 (y_spr=-256).
     * Mid-screen Bank 1 flip splits cool cyan ceiling from fiery gold/magenta floor! */
    if (state->mode == COPPER_MODE_TUNNEL) {
        NGCopperBegin(c, 0, NG_COPPER_RESET_PALBANK | NG_COPPER_RESET_SHADOW);
        s16 ship_x = (s16)(state->ship_x_fp >> 4);
        u8 sh_b0 = (u8)((state->frame >> 2) % 36);
        u8 sh_b1 = (u8)(sh_b0 + 13);
        u8 shadow_on = 0;
        u8 last_phase = 0xFF;
        NGColor last_wall = 0xFFFF;

        for (u8 b = 0; b < TUNNEL_BANDS; b++) {
            if (b == TUNNEL_CENTER_B) {
                /* Mid-frame hardware Palette Bank 1 flip: cool cyan ceiling -> fiery gold floor */
                NGCopperSetPalBank(c, 1);
            }

            u8 dist = (b < TUNNEL_CENTER_B) ? (u8)((TUNNEL_CENTER_B - b) << 1)
                                            : (u8)((b - TUNNEL_CENTER_B) << 1);
            if (dist >= FLOOR_BANDS) {
                dist = FLOOR_BANDS - 1;
            }
            u16 rz = (u16)(PERSP_Z[dist] + scroll_z);
            u8 phase = (u8)((rz >> 4) & 1u);
            u8 depth = (dist < 48) ? (u8)(dist >> 3) : 5u;

            NGColor wall = (b < TUNNEL_CENTER_B) ? (phase ? TUN_TOP_B[depth] : TUN_TOP_A[depth])
                                                 : (phase ? TUN_BOT_B[depth] : TUN_BOT_A[depth]);
            if (wall != last_wall) {
                NGCopperSetBackdrop(c, wall);
                last_wall = wall;
            }

            s16 x_curve = (s16)(NGMuls16(state->tunnel_curve, CURVE_SQ[dist]) >> 8);
            s16 x_ship = (s16)(-(NGMuls16(ship_x, PERSP_LIN[dist]) >> 8));
            NGCopperSetSpriteX(c, floor_first, (s16)(FLOOR_BASE_X + x_curve + x_ship));

            if (phase != last_phase) {
                s16 y_spr = phase ? (s16)(-256) : (s16)0;
                NGCopperSetSpriteY(c, floor_first, y_spr, TUNNEL_ROWS);
                last_phase = phase;
            }

            if (state->shadow_enabled) {
                u8 want = (b >= sh_b0 && b < sh_b1) ? 1 : 0;
                if (want != shadow_on) {
                    NGCopperSetShadow(c, want);
                    shadow_on = want;
                }
            }
            if (b + 1u < TUNNEL_BANDS) {
                NGCopperAdvanceLines(c, TUNNEL_BAND_LINES);
            }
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

    /* --- Horizon split (exact line 104 via RELOAD_ZERO): Palette Bank 1 flip --- */
    NGCopperSetPalBank(c, 1);

    /* Bold 56-scanline highway overpass / cloud shadow sweeping down the lower half */
    u8 sh_start = (u8)((state->frame >> 1) % 34);
    u8 sh_end = (u8)(sh_start + 28);
    u8 shadow_on = 0;

    if (state->mode == COPPER_MODE_WATER) {
        NGCopperSetBackdrop(c, NG_RGB(2, 6, 16));
        for (u8 b = 0; b < FLOOR_BANDS; b++) {
            u8 y = (u8)(HORIZON_PX + b * FLOOR_BAND_LINES);
            u16 src_row = (u16)((u16)b * 58u) >> 6;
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
            NGCopperSetSpriteY(c, floor_first, y_tex, ROAD_ROWS);

            if (state->shadow_enabled) {
                u8 want = (b >= sh_start && b < sh_end) ? 1 : 0;
                if (want != shadow_on) {
                    NGCopperSetShadow(c, want);
                    shadow_on = want;
                }
            }
            if (b + 1u < FLOOR_BANDS) {
                NGCopperAdvanceLines(c, FLOOR_BAND_LINES);
            }
        }
        NGCopperCommit(c);
        return;
    }

    /* --- Mode 0: True Perspective-Tapered OutRun 3D Highway ---
     * copper_road.png (384x256) packs two full 120-line perspective road trapezoids
     * (10px wide at horizon widening linearly to 264px at bottom, transparent sides):
     *   Phase 0 (rows   0..119): red curbs + dashed lane dividers -> SCB3 Y = HORIZON_PX (104)
     *   Phase 1 (rows 128..247): white curbs + divider gaps       -> SCB3 Y = HORIZON_PX - 128
     * VBlank parks the sprite invisible (height=0) before line 0, and RELOAD_ZERO locks
     * every band to the exact hardware scanline with zero drift or flicker! */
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

        s16 x_curve = (s16)(NGMuls16(state->road_curve, CURVE_SQ[b]) >> 8);
        s16 x_player = (s16)(-(NGMuls16(player_x, PERSP_LIN[b]) >> 8));
        s16 x_off = (s16)(x_curve + x_player);

        NGCopperSetSpriteX(c, floor_first, (s16)(FLOOR_BASE_X + x_off));

        if (phase != last_phase) {
            s16 y_spr = phase ? (s16)(HORIZON_PX - 128) : (s16)HORIZON_PX;
            NGCopperSetSpriteY(c, floor_first, y_spr, ROAD_ROWS);
            last_phase = phase;
        }

        if (state->shadow_enabled) {
            u8 want = (b >= sh_start && b < sh_end) ? 1 : 0;
            if (want != shadow_on) {
                NGCopperSetShadow(c, want);
                shadow_on = want;
            }
        }

        if (b + 1u < FLOOR_BANDS) {
            NGCopperAdvanceLines(c, FLOOR_BAND_LINES);
        }
    }

    NGCopperCommit(c);
}

static void set_menu_open(u8 open) {
    state->menu_open = open;
    if (open) {
        /* Pause NeoCopper BEFORE showing 9-slice menu so Bank 0 & timer are clean! */
        NGEnginePause();
        NGActorSetVisible(state->sun_actor, 0);
        NGActorSetVisible(state->car_actor, 0);
        NGActorSetVisible(state->ship_actor, 0);
        NGPalSetBackdrop(SKY_GRADIENT[0]);
        NGFixClear(0, 0, 40, 28);
    } else {
        NGEngineResume();
        NGActorSetVisible(
            state->sun_actor,
            (state->mode == COPPER_MODE_ROAD || state->mode == COPPER_MODE_WATER) ? 1 : 0);
        NGActorSetVisible(state->car_actor, (state->mode == COPPER_MODE_ROAD) ? 1 : 0);
        NGActorSetVisible(state->ship_actor, (state->mode == COPPER_MODE_TUNNEL) ? 1 : 0);
        draw_header();
    }
}

void CopperDemoInit(void) {
    state = NG_ARENA_ALLOC(&ng_arena_state, CopperDemoState);
    state->switch_target = 0;
    state->menu_open = 0;
    state->mode = COPPER_MODE_ROAD;
    state->shadow_enabled = 1;
    state->floor_first = 0;
    state->frame = 0;
    state->road_curve = 0;
    state->player_x_fp = 0;
    state->steer_vel = 0;
    state->sun_pan_fp = 0;
    state->tunnel_curve = 0;
    state->ship_x_fp = 0;
    state->scroll_accum = 0;
    state->track_dist = 0;
    state->speed = 3;

    state->copper_buf0 = NG_ARENA_ALLOC_ARRAY(&ng_arena_state, NGCopperCmd, COPPER_BUF_CAP);
    state->copper_buf1 = NG_ARENA_ALLOC_ARRAY(&ng_arena_state, NGCopperCmd, COPPER_BUF_CAP);
    NGCopperListInit(&state->copper, state->copper_buf0, state->copper_buf1, COPPER_BUF_CAP);

    NGCameraSetPos(0, 0);
    NGCameraSetZoom(NG_CAM_ZOOM_100);
    NGPalSetBackdrop(SKY_GRADIENT[0]);

    init_bank1_palettes();

    /* Sky cloud layers in Palette Bank 0 (strictly above HORIZON_PX = 104!) */
    state->clouds_far =
        NGParallaxCreate(&NGVisualAsset_cloud_far, NG_PARALLAX_WIDTH_INFINITE, 0, FIX(0.2), 0);
    NGParallaxSetAutoScroll(state->clouds_far, FIX(0.12), 0);
    NGParallaxAddToScene(state->clouds_far, 0, 2, 0);

    state->clouds_mid =
        NGParallaxCreate(&NGVisualAsset_cloud_mid, NG_PARALLAX_WIDTH_INFINITE, 0, FIX(0.5), 0);
    NGParallaxSetAutoScroll(state->clouds_mid, FIX(0.25), 0);
    NGParallaxAddToScene(state->clouds_mid, 0, -24, 1);

    /* Slatted retro setting sun kissing right above the horizon (y=78 -> bottom=102 < 104) */
    state->sun_actor = NGActorCreate(&NGVisualAsset_copper_sun);
    NGActorSetAnchor(state->sun_actor, NG_ANCHOR_CENTER);
    NGActorAddToScene(state->sun_actor, FIX(160), FIX(78), 2);
    NGActorSetScreenSpace(state->sun_actor, 1);

    /* Red arcade OutRun sports coupe cruising down the 3D highway */
    state->car_actor = NGActorCreate(&NGVisualAsset_copper_car);
    NGActorSetAnchor(state->car_actor, NG_ANCHOR_CENTER);
    NGActorAddToScene(state->car_actor, FIX(160), FIX(172), 25);
    NGActorSetScreenSpace(state->car_actor, 1);

    /* Delta starfighter flying down the 3D Cyber Tunnel warp corridor */
    state->ship_actor = NGActorCreate(&NGVisualAsset_ship_3d);
    NGActorSetAnchor(state->ship_actor, NG_ANCHOR_CENTER);
    NGActorAddToScene(state->ship_actor, FIX(160), FIX(166), 25);
    NGActorSetScreenSpace(state->ship_actor, 1);

    /* Sticky-chained perspective strip (1-write SCB3/SCB4 per band in NeoCopper) */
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

    /* Install VBlank sprite-park handler so floor_strip can never appear in upper sky */
    NGInterruptSetVBlankHandler(copper_vblank_park);

    draw_header();

    NGDebugSetEnabled(1);
    NGDebugResetPeaks();
}

u8 CopperDemoUpdate(void) {
    /* Draw debug HUD early during sky lines (0..25) where NeoCopper does zero VRAM writes */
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

        /* Responsive arcade steering clamped strictly inside the road shoulders */
        if (dx != 0) {
            s16 steer_step = (s16)((2 + (state->speed >> 1)) << 4);
            state->player_x_fp = (s16)(state->player_x_fp + NGMuls16(dx, steer_step));
        }

        /* Gentle OutRun centrifugal drift on corners (counter-steerable into apex) */
        s16 centrifugal = (s16)(NGMuls16(state->road_curve, state->speed) >> 6);
        state->player_x_fp = (s16)(state->player_x_fp - centrifugal);

        u8 at_edge = 0;
        if (state->player_x_fp <= -PLAYER_X_MAX_FP) {
            state->player_x_fp = -PLAYER_X_MAX_FP;
            at_edge = 1;
        } else if (state->player_x_fp >= PLAYER_X_MAX_FP) {
            state->player_x_fp = PLAYER_X_MAX_FP;
            at_edge = 1;
        }

        /* Smooth visual steering lean (eases to 0 when released or against road curb) */
        s16 target_vel = (!at_edge && dx != 0) ? (s16)(dx * 12) : (s16)0;
        if (state->steer_vel < target_vel) {
            state->steer_vel = (s16)(state->steer_vel + 2);
            if (state->steer_vel > target_vel) {
                state->steer_vel = target_vel;
            }
        } else if (state->steer_vel > target_vel) {
            state->steer_vel = (s16)(state->steer_vel - 2);
            if (state->steer_vel < target_vel) {
                state->steer_vel = target_vel;
            }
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

        /* Position sports coupe smoothly on the asphalt */
        s16 player_x = (s16)(state->player_x_fp >> 4);
        s16 car_x = (s16)(160 + (player_x >> 2) + (state->steer_vel >> 1));
        s16 bounce = (s16)((state->frame >> 3) & 1u);
        NGActorSetPos(state->car_actor, FIX(car_x), FIX((s16)(172 + bounce)));
        NGActorSetPos(state->sun_actor, FIX((s16)(160 + (state->sun_pan_fp >> 4))), FIX(78));
    } else if (state->mode == COPPER_MODE_TUNNEL) {
        /* Autonomous curving hyperspace trench + playable starfighter steering */
        s16 target_curve = COURSE_CURVES[(state->track_dist >> 8) & 7u];
        if ((state->frame & 1u) == 0) {
            if (state->tunnel_curve < target_curve) {
                state->tunnel_curve++;
            } else if (state->tunnel_curve > target_curve) {
                state->tunnel_curve--;
            }
        }
        if (dx != 0) {
            state->ship_x_fp = (s16)(state->ship_x_fp + NGMuls16(dx, (s16)(3 << 4)));
            if (state->ship_x_fp < -SHIP_X_MAX_FP) {
                state->ship_x_fp = -SHIP_X_MAX_FP;
            } else if (state->ship_x_fp > SHIP_X_MAX_FP) {
                state->ship_x_fp = SHIP_X_MAX_FP;
            }
        }
        s16 ship_x = (s16)(state->ship_x_fp >> 4);
        s16 bob = (s16)(NGMuls16(4, (s16)(NGSin((angle_t)(state->frame * 5)) >> 8)) >> 8);
        NGActorSetPos(state->ship_actor, FIX((s16)(160 + (ship_x >> 1))), FIX((s16)(164 + bob)));
    } else if (dx != 0) {
        NGCameraMove(FIX((s32)dx), 0);
    }

    /* Commit double-buffered NeoCopper command list once floor sprites are allocated */
    u16 floor_first = 0;
    u8 floor_count = 0;
    if (NGGraphicGetSpriteRange(state->floor_strip, &floor_first, &floor_count) &&
        floor_count > 0) {
        state->floor_first = floor_first;
        build_copper_list(floor_first);
    }

    return state->switch_target;
}

void CopperDemoCleanup(void) {
    NGInterruptSetVBlankHandler(0);
    NGEngineResume();
    NGCopperDisable();
    NGPalSetBank(0);
    NGPalSetShadow(0);

    NGActorRemoveFromScene(state->ship_actor);
    NGActorDestroy(state->ship_actor);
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
