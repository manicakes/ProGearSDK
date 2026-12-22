/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * Host-compiled unit tests for dynamic RAM arenas and terrain collision/mutability.
 */

#include "../progear/src/sdk_internal.h"
#include <stdio.h>
#include <stdlib.h>

#ifndef __CPPCHECK__
#define __CPPCHECK__
#endif

#include <ng_types.h>
#include <ng_math.h>
#include <ng_arena.h>
#include <tilemap.h>
#include <physics.h>
#include <graphic.h>
#include <camera.h>

/* ---- Lightweight stubs for hardware-facing graphic & camera calls ---- */
static int g_dirty_tile_calls = 0;
static u16 g_last_dirty_x = 0;
static u16 g_last_dirty_y = 0;
static int g_dummy_graphic = 1;
static fixed g_cam_x = 0;
static u8 g_zone_base_pal = 0;
static u8 g_zone_count = 0;
static u8 g_zone_width = 0;
static u8 g_zone_split_row = 0;
static int g_dynlight_calls = 0;
static int g_ambient_calls = 0;
static int g_blend_calls = 0;
static int g_pal_queue_calls = 0;
static u8 g_pal_queue_ids[64];
static s16 g_dynlight_x[32];
static s16 g_dynlight_y[32];

u8 NGBankPush(u8 bank) {
    (void)bank;
    return 0;
}
void NGBankPop(u8 prev_bank) {
    (void)prev_bank;
}
NGGraphic *NGGraphicCreate(const NGGraphicConfig *config) {
    (void)config;
    return (NGGraphic *)&g_dummy_graphic;
}
void NGGraphicDestroy(NGGraphic *g) {
    (void)g;
}
void NGGraphicSetSourceTilemap(NGGraphic *g, u32 base_tile, const u16 *tile_data, u16 map_width,
                               u16 map_height, const u8 *tile_to_palette, u16 tile_to_palette_count,
                               u8 default_palette) {
    (void)g;
    (void)base_tile;
    (void)tile_data;
    (void)map_width;
    (void)map_height;
    (void)tile_to_palette;
    (void)tile_to_palette_count;
    (void)default_palette;
}
void NGGraphicSetZonePalettes(NGGraphic *g, u8 base_pal, u8 zone_count, u8 zone_width_tiles) {
    (void)g;
    g_zone_base_pal = base_pal;
    g_zone_count = zone_count;
    g_zone_width = zone_width_tiles;
}
void NGGraphicSetZoneSplitRow(NGGraphic *g, u8 split_row) {
    (void)g;
    g_zone_split_row = split_row;
}
void NGGraphicSetVisible(NGGraphic *g, u8 visible) {
    (void)g;
    (void)visible;
}
void NGGraphicSetZOrder(NGGraphic *g, u8 z) {
    (void)g;
    (void)z;
}
void NGGraphicSetPosition(NGGraphic *g, s16 x, s16 y) {
    (void)g;
    (void)x;
    (void)y;
}
void NGGraphicSetSourceOffset(NGGraphic *g, s16 ox, s16 oy) {
    (void)g;
    (void)ox;
    (void)oy;
}
void NGGraphicSetScale(NGGraphic *g, u16 scale) {
    (void)g;
    (void)scale;
}
void _NGGraphicPlanScale(NGGraphic *g, u16 scale) {
    (void)g;
    (void)scale;
}
void _NGCameraGetView(NGCameraView *view) {
    *view = (NGCameraView){.x = FIX_INT(g_cam_x), .scale = 256, .plan_scale = 256};
}
void NGGraphicDirtyTile(NGGraphic *g, u16 tile_x, u16 tile_y) {
    (void)g;
    g_dirty_tile_calls++;
    g_last_dirty_x = tile_x;
    g_last_dirty_y = tile_y;
}
void NGDynLightPrepMaterial(const NGDynLightMaterial *mat, NGDynLightPrepped *out) {
    (void)mat;
    if (out) {
        out->bucket_count = 1;
        out->specular = 0;
    }
}
void NGDynLightComputePrepped(const NGDynLightWorld *world, const NGDynLightPrepped *prep,
                              s16 obj_x, s16 obj_y, NGColor out_pal[NG_PAL_SIZE]) {
    (void)world;
    (void)prep;
    for (int i = 0; i < NG_PAL_SIZE; i++) {
        out_pal[i] = (NGColor)(0x1000u + (u16)i);
    }
    if (g_dynlight_calls < 32) {
        g_dynlight_x[g_dynlight_calls] = obj_x;
        g_dynlight_y[g_dynlight_calls] = obj_y;
    }
    g_dynlight_calls++;
}
void NGDynLightBlendPal50(NGColor out_pal[NG_PAL_SIZE], const NGColor pal_a[NG_PAL_SIZE],
                          const NGColor pal_b[NG_PAL_SIZE]) {
    (void)pal_a;
    (void)pal_b;
    for (int i = 0; i < NG_PAL_SIZE; i++) {
        out_pal[i] = 0x2000u;
    }
    g_blend_calls++;
}
void NGDynLightComputeAmbient(const NGDynLightWorld *world, const NGDynLightMaterial *mat,
                              NGColor out_pal[NG_PAL_SIZE]) {
    (void)world;
    (void)mat;
    for (int i = 0; i < NG_PAL_SIZE; i++) {
        out_pal[i] = 0;
    }
    g_ambient_calls++;
}
static NGColor g_pal_alloc_buf[64][NG_PAL_SIZE];
NGColor *NGPalQueueAlloc(u8 palette) {
    int idx = g_pal_queue_calls;
    if (idx < 64) {
        g_pal_queue_ids[idx] = palette;
    }
    g_pal_queue_calls++;
    return g_pal_alloc_buf[idx & 63];
}
void NGPalQueueSet(u8 palette, const NGColor colors[NG_PAL_SIZE]) {
    (void)colors;
    if (g_pal_queue_calls < 64) {
        g_pal_queue_ids[g_pal_queue_calls] = palette;
    }
    g_pal_queue_calls++;
}
u16 NGCameraGetScale(void) {
    return 256;
}
void _NGTilemapSystemInit(void);

static int g_failures = 0;

#define ASSERT_EQ(actual, expected, msg)                                                           \
    do {                                                                                           \
        long _a = (long)(actual);                                                                  \
        long _e = (long)(expected);                                                                \
        if (_a != _e) {                                                                            \
            fprintf(stderr, "FAIL [%s:%d]: %s (got %ld, expected %ld)\n", __FILE__, __LINE__, msg, \
                    _a, _e);                                                                       \
            g_failures++;                                                                          \
        }                                                                                          \
    } while (0)

static void test_dynamic_arenas(void) {
    static u8 pool[4096];
    NGArenaSystemInitPool(pool, sizeof(pool), 512, 256);

    ASSERT_EQ(NGArenaSystemTotalFree(), 4096, "total free matches pool size");
    ASSERT_EQ(NGArenaRemaining(&ng_arena_persistent), 512, "persistent size == 512");
    ASSERT_EQ(NGArenaRemaining(&ng_arena_frame), 256, "frame size == 256");
    ASSERT_EQ(NGArenaRemaining(&ng_arena_state), 4096 - 512 - 256,
              "state arena gets all remaining RAM");

    /* Verify 4-byte alignment and save/restore */
    NGArenaMark m = NGArenaSave(&ng_arena_state);
    void *p1 = NGArenaAlloc(&ng_arena_state, 3);
    void *p2 = NGArenaAlloc(&ng_arena_state, 5);
    ASSERT_EQ(p1 != NULL, 1, "first alloc succeeds");
    ASSERT_EQ(((unsigned long)p2 & 3UL), 0, "second alloc is 4-byte aligned");
    ASSERT_EQ((unsigned long)((u8 *)p2 - (u8 *)p1), 4, "3-byte alloc pads next to +4");

    /* OOM returns NULL without corrupting arena */
    u32 used_before = NGArenaUsed(&ng_arena_state);
    void *oom = NGArenaAlloc(&ng_arena_state, 100000);
    ASSERT_EQ(oom == NULL, 1, "oversized alloc returns NULL");
    ASSERT_EQ(NGArenaUsed(&ng_arena_state), used_before, "OOM leaves arena intact");

    NGArenaRestore(&ng_arena_state, m);
    ASSERT_EQ(NGArenaUsed(&ng_arena_state), 0, "restore rewinds arena");

    /* Clamp when requested persistent + frame exceed pool */
    NGArenaSystemInitPool(pool, 1000, 800, 500);
    ASSERT_EQ(NGArenaRemaining(&ng_arena_persistent), 800, "persistent takes 800");
    ASSERT_EQ(NGArenaRemaining(&ng_arena_frame), 200, "frame clamped to remaining 200");
    ASSERT_EQ(NGArenaRemaining(&ng_arena_state), 0, "state cleanly 0 without underflow");
}

static void test_terrain_collision_and_slopes(void) {
    _NGTilemapSystemInit();

    /* 8x8 tile map (128x128 px):
     * Row 2: one-way platform across cols 1..3 (y = 32..47)
     * Row 5: solid wall at col 4, and solid floor across row 6 (y = 96..111)
     * Row 5, col 2: NG_TILE_SLOPE_L ('/' rising left->right)
     * Row 5, col 3: NG_TILE_SLOPE_R ('\' rising right->left) */
    static u16 tiles[64];
    static u8 coll[64];
    for (int i = 0; i < 64; i++) {
        tiles[i] = (u16)i;
        coll[i] = 0;
    }
    coll[2 * 8 + 1] = NG_TILE_PLATFORM;
    coll[2 * 8 + 2] = NG_TILE_PLATFORM;
    coll[2 * 8 + 3] = NG_TILE_PLATFORM;

    coll[4 * 8 + 4] = NG_TILE_SOLID;
    coll[5 * 8 + 2] = NG_TILE_SLOPE_L;
    coll[5 * 8 + 3] = NG_TILE_SLOPE_R;
    coll[5 * 8 + 4] = NG_TILE_SOLID;

    for (int c = 0; c < 8; c++) {
        coll[6 * 8 + c] = NG_TILE_SOLID;
    }

    static const NGTilemapAsset asset = {
        .name = "test_map",
        .width_tiles = 8,
        .height_tiles = 8,
        .base_tile = 256,
        .tile_data = tiles,
        .collision_data = coll,
        .tile_to_palette = NULL,
        .tile_to_palette_count = 0,
        .default_palette = 16,
    };

    NGTilemapHandle tm = NGTilemapCreate(&asset);
    ASSERT_EQ(tm != NG_TILEMAP_INVALID, 1, "tilemap created");

    /* 1) Fast fall through thin 1-tile platform must snap to hit_ty (row 2 = y 32), NOT bottom_tile
     * Entity half_h=8 starts at y=20 (bottom=28 < 32), falls vy=+30 (new_y=50, bottom=58 -> row 3)
     */
    fixed x = FIX(32);
    fixed y = FIX(20);
    fixed vx = 0;
    fixed vy = FIX(30);
    u8 hit = NGTilemapResolveAABB(tm, &x, &y, FIX(6), FIX(8), &vx, &vy);
    ASSERT_EQ(hit, NG_COLL_BOTTOM, "fast fall lands on platform");
    ASSERT_EQ(FIX_INT(y + FIX(8)), 31, "snapped to platform top (y=32 minus 1px)");
    ASSERT_EQ(vy, 0, "vy zeroed on landing");

    /* 2) Jumping UP through one-way platform does NOT collide */
    x = FIX(32);
    y = FIX(52);
    vx = 0;
    vy = FIX(-20);
    hit = NGTilemapResolveAABB(tm, &x, &y, FIX(6), FIX(8), &vx, &vy);
    ASSERT_EQ(hit, NG_COLL_NONE, "rising passes through one-way platform");
    ASSERT_EQ(FIX_INT(y), 32, "moved freely upward");

    /* 3) Fast horizontal move into wall at col 4, row 4 (x=64, y=64..79) snaps to col 4 left edge
     */
    x = FIX(50);
    y = FIX(72);
    vx = FIX(40);
    vy = 0;
    hit = NGTilemapResolveAABB(tm, &x, &y, FIX(6), FIX(6), &vx, &vy);
    ASSERT_EQ(hit, NG_COLL_RIGHT, "fast move right hits wall at col 4");
    ASSERT_EQ(FIX_INT(x + FIX(6)), 63, "snapped to col 4 left edge (64 - 1)");
    ASSERT_EQ(vx, 0, "vx zeroed on wall hit");

    /* 4) Slope L ('/' at col 2, row 5: x=32..47, y=80..95)
     * At foot x=40 -> lx = 8 -> local_surface_y = 15 - 8 = 7 -> surface_y = 80 + 7 = 87 */
    x = FIX(40);
    y = FIX(82); /* foot at 82 + 8 = 90 >= 87 */
    vx = 0;
    vy = FIX(2);
    hit = NGTilemapResolveAABB(tm, &x, &y, FIX(6), FIX(8), &vx, &vy);
    ASSERT_EQ(hit, NG_COLL_BOTTOM, "landed on SLOPE_L");
    ASSERT_EQ(FIX_INT(y + FIX(8)), 86, "snapped to SLOPE_L surface (87 - 1)");

    /* 5) Slope R ('\' at col 3, row 5: x=48..63, y=80..95)
     * At foot x=54 -> lx = 6 -> local_surface_y = 6 -> surface_y = 80 + 6 = 86 */
    x = FIX(54);
    y = FIX(80); /* foot at 80 + 8 = 88 >= 86 */
    vx = 0;
    vy = FIX(2);
    hit = NGTilemapResolveAABB(tm, &x, &y, FIX(6), FIX(8), &vx, &vy);
    ASSERT_EQ(hit, NG_COLL_BOTTOM, "landed on SLOPE_R");
    ASSERT_EQ(FIX_INT(y + FIX(8)), 85, "snapped to SLOPE_R surface (86 - 1)");

    /* 6) Runtime mutability: enable RAM copy, mutate tile & collision, verify dirty callback */
    static u8 arena_buf[1024];
    NGArena arena;
    NGArenaInit(&arena, arena_buf, sizeof(arena_buf));

    ASSERT_EQ(NGTilemapEnableMutable(tm, &arena), 1, "mutable enabled");
    g_dirty_tile_calls = 0;
    NGTilemapSetTile(tm, 3, 4, 0x0123);
    ASSERT_EQ(NGTilemapGetTileAt(tm, 3, 4), 0x0123, "mutated tile reads back");
    ASSERT_EQ(tiles[4 * 8 + 3], 4 * 8 + 3, "original ROM tile array untouched");
    ASSERT_EQ(g_dirty_tile_calls, 1, "dirty tile callback fired");
    ASSERT_EQ(g_last_dirty_x, 3, "dirty tile X matches");
    ASSERT_EQ(g_last_dirty_y, 4, "dirty tile Y matches");

    NGTilemapSetCollision(tm, 1, 1, NG_TILE_SOLID);
    ASSERT_EQ(NGTilemapGetCollision(tm, FIX(20), FIX(20)), NG_TILE_SOLID,
              "mutated collision reads back");
    ASSERT_EQ(coll[1 * 8 + 1], 0, "original ROM collision untouched");

    /* 7) Physics world tilemap collision integration (bounce off solid floor at row 6 = y 96) */
    NGPhysWorld world;
    NGPhysWorldInit(&world);
    NGPhysWorldSetGravity(&world, 0, FIX(1));
    NGPhysWorldSetTilemap(&world, tm);

    NGBodyHandle body = NGPhysBodyCreateAABB(&world, FIX(20), FIX(84), FIX(4), FIX(8));
    NGPhysBodySetVel(body, 0, FIX(6));
    NGPhysBodySetRestitution(body, FIX(0.5));
    NGPhysWorldUpdate(&world, NULL, NULL);

    NGVec2 bpos = NGPhysBodyGetPos(body);
    NGVec2 bvel = NGPhysBodyGetVel(body);
    ASSERT_EQ(FIX_INT(bpos.y + FIX(8)), 95, "physics body landed on tilemap floor");
    ASSERT_EQ(bvel.y < 0, 1, "physics body bounced upward with restitution");

    /* 8) Spatial lighting zones: verify palette assignment, scrolled zone centers, and collection */
    NGTilemapAddToScene(tm, 0, 0, 0);
    NGTilemapSetZonePalettes(tm, 40, 8, 3); /* 8 zones x 3 tiles (48px) = 384px cycle */
    ASSERT_EQ(g_zone_base_pal, 40, "zone base palette forwarded to graphic");
    ASSERT_EQ(g_zone_count, 8, "zone count forwarded to graphic");
    ASSERT_EQ(g_zone_width, 3, "zone width forwarded to graphic");

    NGDynLightWorld lworld = {0};
    NGDynLightMaterial lmat = {0};
    /* Directional light (radius=0) hits every visible zone */
    lworld.lights[0].active = 1;
    lworld.lights[0].radius = 0;
    g_cam_x =
        FIX(500); /* first_col = 31 -> first_zone = 10 -> slot = 2, world_x = 10*48 + 24 = 504 */
    g_dynlight_calls = 0;
    g_ambient_calls = 0;
    g_pal_queue_calls = 0;
    NGTilemapApplyDynLight(tm, &lworld, &lmat, 144);
    ASSERT_EQ(g_ambient_calls, 1, "ambient palette cached once on initial lighting pass");
    ASSERT_EQ(g_dynlight_calls, 8, "all 8 spatial zones evaluated for directional light");
    ASSERT_EQ(g_pal_queue_ids[0], 42, "first scrolled zone maps to slot (10 % 8) = pal 42");
    ASSERT_EQ(g_dynlight_x[0], 504, "first scrolled zone world center X == 504");
    ASSERT_EQ(g_dynlight_y[0], 144, "zone Y uses caller ref_y");
    ASSERT_EQ(g_pal_queue_ids[6], 40, "wrapped zone gz=16 maps to slot 0 = pal 40");
    ASSERT_EQ(g_dynlight_x[6], 16 * 48 + 24, "wrapped zone gz=16 world center X == 792");
    ASSERT_EQ(g_pal_queue_ids[7], 41, "zone gz=17 maps to slot 1 = pal 41");

    /* Localized point light: only nearby zones run Blinn-Phong; distant zones reuse cached ambient */
    lworld.lights[0].x = 504;
    lworld.lights[0].y = 144;
    lworld.lights[0].radius = 60;
    g_dynlight_calls = 0;
    g_ambient_calls = 0;
    g_pal_queue_calls = 0;
    NGTilemapApplyDynLight(tm, &lworld, &lmat, 144);
    ASSERT_EQ(g_dynlight_calls, 2, "point light radius=60 only shades 2 overlapping zones");
    ASSERT_EQ(g_ambient_calls, 0, "constant ambient reuses cached palette without recomputing");
    ASSERT_EQ(g_pal_queue_calls, 8, "2 lit + 6 transitioning-to-ambient zones queued");

    /* Second frame at same position: already-ambient zones skip redundant NGPalQueueSet */
    g_pal_queue_calls = 0;
    NGTilemapApplyDynLight(tm, &lworld, &lmat, 144);
    ASSERT_EQ(g_pal_queue_calls, 2, "steady-state skips redundant ambient queue writes");

    /* 16px per-column smooth mode + 2-band vertical split */
    NGTilemapSetZonePalettes(tm, 60, 22, 1);
    NGTilemapSetZoneSplit(tm, 6);
    ASSERT_EQ(g_zone_split_row, 6, "zone split row forwarded to graphic");
    g_cam_x = 0;
    lworld.lights[0].x = 128;
    lworld.lights[0].y = 152;
    lworld.lights[0].radius =
        64; /* eff_rad=56: hits lower band (dy=0), misses upper band (dy=76) */
    g_dynlight_calls = 0;
    g_blend_calls = 0;
    NGTilemapApplyDynLight2D(tm, &lworld, &lmat, 76, 152);
    ASSERT_EQ(g_dynlight_calls > 0 && g_dynlight_calls <= 5, 1,
              "16px 2D mode evaluates only nearby even 32px key columns in lower band");
    ASSERT_EQ(g_blend_calls > 0, 1, "intermediate odd 16px columns synthesized via RGB5 midpoint");

    /* Sliced interleaved 2D lighting (3-way viewport slices) */
    lworld.lights[0].x = 48; /* slice 0 (cols 0..7) */
    lworld.lights[0].y = 152;
    lworld.lights[0].radius = 48;
    lworld.lights[1].active = 1;
    lworld.lights[1].x = 272; /* slice 2 (cols 16..21) */
    lworld.lights[1].y = 152;
    lworld.lights[1].radius = 48;
    g_pal_queue_calls = 0;
    NGTilemapApplyDynLight2DSlice(tm, &lworld, &lmat, 76, 152, 0, 8);
    int left_writes = g_pal_queue_calls;
    ASSERT_EQ(left_writes > 0, 1, "slice [0..7] queues left-slice lit palettes");
    for (int i = 0; i < left_writes; i++) {
        u8 slot = (u8)(g_pal_queue_ids[i] - (60 + 22));
        ASSERT_EQ(slot < 8, 1, "slice [0..7] only writes slots 0..7");
    }
    g_pal_queue_calls = 0;
    NGTilemapApplyDynLight2DSlice(tm, &lworld, &lmat, 76, 152, 16, 6);
    int right_writes = g_pal_queue_calls;
    ASSERT_EQ(right_writes > 0, 1, "slice [16..21] queues right-slice lit palettes");
    for (int i = 0; i < right_writes; i++) {
        u8 slot = (u8)(g_pal_queue_ids[i] - (60 + 22));
        ASSERT_EQ(slot >= 16 && slot < 22, 1, "slice [16..21] only writes slots 16..21");
    }
    /* Turning off lights and clearing slice 0 preserves slice 2 until slice 2 runs */
    lworld.lights[0].active = 0;
    lworld.lights[1].active = 0;
    g_pal_queue_calls = 0;
    NGTilemapApplyDynLight2DSlice(tm, &lworld, &lmat, 76, 152, 0, 8);
    ASSERT_EQ(g_pal_queue_calls > 0, 1, "slice [0..7] clears only its own previously lit slots");
    for (int i = 0; i < g_pal_queue_calls; i++) {
        u8 slot = (u8)(g_pal_queue_ids[i] - (60 + 22));
        ASSERT_EQ(slot < 8, 1, "slice [0..7] ambient clear stays inside 0..7");
    }
    g_pal_queue_calls = 0;
    NGTilemapApplyDynLight2DSlice(tm, &lworld, &lmat, 76, 152, 16, 6);
    ASSERT_EQ(g_pal_queue_calls > 0, 1, "slice [16..21] subsequently clears preserved right slots");
    for (int i = 0; i < g_pal_queue_calls; i++) {
        u8 slot = (u8)(g_pal_queue_ids[i] - (60 + 22));
        ASSERT_EQ(slot >= 16 && slot < 22, 1, "slice [16..21] ambient clear stays inside 16..21");
    }

    /* 9) Generational handle safety: destroy & recreate reuses slot with new generation */
    NGTilemapHandle stale = tm;
    NGTilemapDestroy(tm);
    ASSERT_EQ(NGTilemapGetTileAt(stale, 3, 4), 0x0FFF, "destroyed handle rejected");

    NGTilemapHandle fresh = NGTilemapCreate(&asset);
    ASSERT_EQ(fresh != NG_TILEMAP_INVALID, 1, "recreated tilemap valid");
    ASSERT_EQ(NGHandleIndex(fresh), NGHandleIndex(stale), "reuses freed slot index");
    ASSERT_EQ(fresh != stale, 1, "generation incremented on reuse");
    ASSERT_EQ(NGTilemapGetTileAt(stale, 3, 4), 0x0FFF, "stale handle rejected even after reuse");
    ASSERT_EQ(NGTilemapGetTileAt(fresh, 3, 4), 4 * 8 + 3, "fresh handle reads ROM data");

    NGTilemapDestroy(fresh);
}

/* Random boxes on random maps, compared with a search that goes pixel by pixel */
enum { MAP_W = 24, MAP_H = 16 };
static u8 random_cells[MAP_W * MAP_H];

static u8 cell_at(int px, int py) {
    if (px < 0 || py < 0 || px >= MAP_W * 16 || py >= MAP_H * 16)
        return 0;
    return random_cells[(py >> 4) * MAP_W + (px >> 4)];
}

/* What is on a line of pixels, from one end to the other */
static u8 flags_between(int x0, int y0, int x1, int y1) {
    u8 flags = 0;
    for (int y = y0; y <= y1; y++) {
        for (int x = x0; x <= x1; x++)
            flags |= cell_at(x, y);
    }
    return flags;
}

static void test_collision_with_random_maps(void) {
    static u16 tiles[MAP_W * MAP_H];
    static const NGTilemapAsset asset = {
        .name = "random",
        .width_tiles = MAP_W,
        .height_tiles = MAP_H,
        .tile_data = tiles,
        .collision_data = random_cells,
    };
    NGTilemapHandle tm = NGTilemapCreate(&asset);
    srand(1234);
    int hits = 0, wrong = 0;
    for (int n = 0; n < 200000; n++) {
        if (n % 200 == 0) {
            for (int i = 0; i < MAP_W * MAP_H; i++) {
                int r = rand() % 20;
                random_cells[i] = (r == 0) ? NG_TILE_SOLID : (r == 1) ? NG_TILE_PLATFORM : 0;
            }
        }
        int half_w = 3 + rand() % 20, half_h = 4 + rand() % 20;
        int px = rand() % (MAP_W * 16 + 80) - 40, py = rand() % (MAP_H * 16 + 80) - 40;
        if (flags_between(px - half_w, py - half_h, px + half_w, py + half_h) & NG_TILE_SOLID)
            continue;
        int dx = rand() % 81 - 40, dy = rand() % 81 - 40;
        if (rand() % 4 == 0)
            dx = 0;

        /* As it should be: down or up, then to the side */
        int want_x = px, want_y = py;
        u8 want = NG_COLL_NONE;
        for (int i = 0; i < abs(dy) && !want; i++) {
            int next = want_y + (dy > 0 ? 1 : -1);
            int edge = next + (dy > 0 ? half_h : -half_h);
            u8 flags = flags_between(px - half_w, edge, px + half_w, edge);
            /* The upper edge of a platform stops, also what stood there before */
            if (dy > 0 && i == 0 && ((edge - 1) & 15) == 0 &&
                (flags_between(px - half_w, edge - 1, px + half_w, edge - 1) & NG_TILE_PLATFORM)) {
                want = NG_COLL_BOTTOM;
                want_y--;
            } else if ((flags & NG_TILE_SOLID) ||
                       (dy > 0 && (flags & NG_TILE_PLATFORM) && (edge & 15) == 0)) {
                want = (dy > 0) ? NG_COLL_BOTTOM : NG_COLL_TOP;
            } else {
                want_y = next;
            }
        }
        for (int i = 0; i < abs(dx); i++) {
            int next = want_x + (dx > 0 ? 1 : -1);
            int edge = next + (dx > 0 ? half_w : -half_w);
            if (flags_between(edge, want_y - half_h + 2, edge, want_y + half_h - 2) &
                NG_TILE_SOLID) {
                want |= (dx > 0) ? NG_COLL_RIGHT : NG_COLL_LEFT;
                break;
            }
            want_x = next;
        }

        fixed x = FIX(px) + FIX(0.5), y = FIX(py) + FIX(0.5), vx = FIX(dx), vy = FIX(dy);
        u8 got = NGTilemapResolveAABB(tm, &x, &y, FIX(half_w), FIX(half_h), &vx, &vy);
        hits += got != NG_COLL_NONE;
        /* It stops just before the edge of the pixel */
        int got_x =
            (dx > 0) ? FIX_INT(x + FIX(half_w)) - half_w : FIX_INT(x - FIX(half_w)) + half_w;
        int got_y =
            (dy > 0) ? FIX_INT(y + FIX(half_h)) - half_h : FIX_INT(y - FIX(half_h)) + half_h;
        if (got != want || got_x != want_x || got_y != want_y ||
            vx != ((got & (NG_COLL_LEFT | NG_COLL_RIGHT)) ? 0 : FIX(dx)) ||
            vy != ((got & (NG_COLL_TOP | NG_COLL_BOTTOM)) ? 0 : FIX(dy))) {
            if (wrong++ < 5)
                fprintf(stderr, "at %d,%d size %d,%d by %d,%d: got %d %d,%d, want %d %d,%d\n", px,
                        py, half_w, half_h, dx, dy, got, got_x, got_y, want, want_x, want_y);
        }
    }
    ASSERT_EQ(wrong, 0, "boxes on random maps");
    ASSERT_EQ(hits > 20000, 1, "enough of them hit something");
    NGTilemapDestroy(tm);
}

static void test_zoom_without_multiplying(void) {
    int wrong = 0;
    for (int pixels = -20000; pixels < 20000; pixels++)
        wrong += _NGScalePixels75((s16)pixels) != (s16)((pixels * 192) >> 8);
    ASSERT_EQ(wrong, 0, "75% of a distance");
}

int main(void) {
    test_dynamic_arenas();
    test_terrain_collision_and_slopes();
    test_collision_with_random_maps();
    test_zoom_without_multiplying();

    if (g_failures > 0) {
        fprintf(stderr, "FAILED: %d assertion(s) failed\n", g_failures);
        return 1;
    }
    printf("PASS: test_terrain\n");
    return 0;
}
