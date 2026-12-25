/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* Tilemaps, parallax layers and the camera: what is in VRAM is compared with
 * the map at every tile on the screen. */

#include "rt.h"

typedef struct {
    s16 x, y; /* scene position of the top left corner of the screen */
    u16 scale;
} View;

static View current_view(void) {
    fixed x, y;
    NGCameraScreenToWorld(0, 0, &x, &y);
    return (View){FIX_INT(x), FIX_INT(y), NGCameraGetScale()};
}

static s16 on_screen(s16 pixels, u16 scale) {
    return (s16)(((s32)pixels * scale) >> 8);
}

/* Tile numbers in the band of sprites of a layer: the renderer's own range
 * would do, but tilemaps do not tell theirs */
static RtTile world_tile_at(s16 x, s16 y) {
    NGSpriteBands bands;
    NGGraphicGetBands(&bands);
    return rt_tile_at(x, y, (u16)(1 + bands.background), bands.world);
}

/* Compare every map tile whose middle is on screen. Returns the number that differ. */
static u16 wrong_tiles(const NGTilemapAsset *map, const u16 *tiles, s16 map_x, s16 map_y) {
    View view = current_view();
    u16 wrong = 0;
    u16 span = (u16)(((u32)320 << 8) / view.scale);
    s16 first_col = (s16)((view.x - map_x - 16) >> 4);
    s16 last_col = (s16)(first_col + (s16)(span >> 4) + 3);
    for (s16 row = -1; row <= (s16)map->height_tiles; row++) {
        for (s16 col = first_col; col <= last_col; col++) {
            s16 x = on_screen((s16)(map_x + col * 16 + 8 - view.x), view.scale);
            s16 y = on_screen((s16)(map_y + row * 16 + 8 - view.y), view.scale);
            if (x < 0 || x >= 320 || y < 0 || y >= 224)
                continue;
            u32 expect = 0;
            if (row >= 0 && row < (s16)map->height_tiles && col >= 0 &&
                col < (s16)map->width_tiles) {
                u8 prev = NGBankOpen(tiles, map->bank);
                u16 entry = tiles[(u16)row * map->width_tiles + (u16)col];
                NGBankClose(prev);
                if ((entry & NG_TILE_MASK) != NG_TILE_EMPTY)
                    expect = map->base_tile + (entry & NG_TILE_MASK);
            }
            if (world_tile_at(x, y).tile != expect)
                wrong++;
        }
    }
    return wrong;
}

static void show(void) {
    rt_frames(2);
    rt_scan();
}

static void test_scroll(void) {
    const NGTilemapAsset *map = &NGTilemapAsset_level_b;

    rt_case("scrolling a tilemap in every direction");
    rt_reset();
    NGTilemapHandle tm = NGTilemapCreate(map);
    NGTilemapAddToScene(tm, FIX(0), FIX(0), 0);
    u16 wrong = 0;
    s16 x = 0, y = 0;
    static const s8 steps[][3] = {{3, 0, 40},   {7, 2, 20},  {-5, 1, 30}, {16, 0, 20},
                                  {-16, 0, 12}, {40, 0, 10}, {-90, 5, 8}, {0, -4, 30},
                                  {1, 1, 20},   {0, 17, 6},  {0, -33, 5}, {-37, 0, 25}};
    for (u8 s = 0; s < sizeof(steps) / sizeof(steps[0]); s++) {
        for (u8 n = 0; n < steps[s][2]; n++) {
            x = (s16)(x + steps[s][0]);
            y = (s16)(y + steps[s][1]);
            NGCameraSetPos(FIX(x), FIX(y));
            rt_frames(1);
            if (n % 5 == 4) {
                rt_frames(1);
                rt_scan();
                wrong = (u16)(wrong + wrong_tiles(map, map->tile_data, 0, 0));
            }
        }
    }
    RT_CHECK_EQ(wrong, 0);

    rt_case("jumping anywhere");
    NGRandSeed(99);
    wrong = 0;
    for (u8 n = 0; n < 40; n++) {
        NGCameraSetPos(FIX(NGRandRange(-200, 900)), FIX(NGRandRange(-150, 200)));
        show();
        wrong = (u16)(wrong + wrong_tiles(map, map->tile_data, 0, 0));
    }
    RT_CHECK_EQ(wrong, 0);
}

static void test_zoom(void) {
    const NGTilemapAsset *map = &NGTilemapAsset_level_b;

    rt_case("zooming out and back in");
    rt_reset();
    NGTilemapHandle tm = NGTilemapCreate(map);
    NGTilemapAddToScene(tm, FIX(0), FIX(0), 0);
    NGCameraSetPos(FIX(133), FIX(11));
    show();
    u16 wrong = 0;
    NGCameraSetTargetScale(NG_CAM_SCALE_50);
    for (u8 n = 0; n < 70; n++) {
        rt_frames(1);
        if (n % 6 == 5) {
            rt_frames(1);
            rt_scan();
            View view = current_view();
            (void)view;
        }
    }
    RT_CHECK_EQ(NGCameraGetScale(), NG_CAM_SCALE_50);
    show();
    wrong = wrong_tiles(map, map->tile_data, 0, 0);
    RT_CHECK_EQ(wrong, 0);

    rt_case("scrolling at every scale");
    wrong = 0;
    s16 x = 0;
    for (u16 scale = 128; scale <= 256; scale = (u16)(scale + 7)) {
        NGCameraSetScale(scale);
        x = (s16)((x + 77) % 500);
        NGCameraSetPos(FIX(x), FIX(x & 15));
        show();
        wrong = (u16)(wrong + wrong_tiles(map, map->tile_data, 0, 0));
    }
    RT_CHECK_EQ(wrong, 0);
}

static u16 sprites_of(NGParallaxHandle p) {
    u16 first = 0;
    u8 count = 0;
    NGGraphicGetSpriteRange(NGParallaxGetGraphic(p), &first, &count);
    return count;
}

/* What the first step of a zoom has to upload, in words */
static u16 step_words(u16 plan) {
    rt_reset();
    NGParallaxHandle p =
        NGParallaxCreate(&NGVisualAsset_vista, NG_PARALLAX_WIDTH_INFINITE, 0, FIX_ONE, FIX_ONE);
    NGParallaxAddToScene(p, 0, 0, 0);
    show();
    u16 before = sprites_of(p);
    NGCameraPlanScale(plan);
    show();
    RT_CHECK_EQ(NGCameraGetScale(), NG_CAM_SCALE_100);
    RT_CHECK_EQ(sprites_of(p) > before, plan < NG_CAM_SCALE_100);
    u16 planned = sprites_of(p);

    NGCameraSetScale(NG_CAM_SCALE_75);
    NGEngineFrameStart();
    NGEngineFrameEnd();
    u16 words = (u16)(NG_VRAMQ_WORDS - NGVramQFree());
    show();
    if (plan < NG_CAM_SCALE_100)
        RT_CHECK_EQ(sprites_of(p), planned);
    NGParallaxDestroy(p);
    return words;
}

/* A game that steps through the scales itself gets the sprites before the first step, which
 * then only loads the columns that come into the picture */
static void test_plan(void) {
    rt_case("planning a zoom");
    u16 planned = step_words(NG_CAM_SCALE_75);
    u16 unplanned = step_words(NG_CAM_SCALE_100);
    RT_CHECK(planned > 0);
    RT_CHECK(planned < unplanned >> 1);
}

static void test_two(void) {
    rt_case("two tilemaps");
    rt_reset();
    NGTilemapHandle back = NGTilemapCreate(&NGTilemapAsset_level_b);
    NGTilemapHandle front = NGTilemapCreate(&NGTilemapAsset_level_a);
    /* One below the other, so each can be looked at on its own */
    NGTilemapAddToScene(back, FIX(0), FIX(0), 0);
    NGTilemapAddToScene(front, FIX(40), FIX(300), 1);
    NGCameraSetPos(FIX(100), FIX(0));
    show();
    RT_CHECK_EQ(wrong_tiles(&NGTilemapAsset_level_b, NGTilemapAsset_level_b.tile_data, 0, 0), 0);
    NGCameraSetPos(FIX(100), FIX(300));
    show();
    RT_CHECK_EQ(wrong_tiles(&NGTilemapAsset_level_a, NGTilemapAsset_level_a.tile_data, 40, 300), 0);
    RT_CHECK_EQ(NGGraphicGetDropped(), 0);

    NGCameraSetPos(FIX(100), FIX(140));
    show();
    RT_CHECK_EQ(NGGraphicGetDropped(), 0);
    RT_CHECK(rt_peak_load() >= 21);
}

/* Every column has the palette of its zone */
static u8 wrong_zones(u8 base, u8 zones, u8 split) {
    View view = current_view();
    u8 wrong = 0;
    for (s16 x = 8; x < 320; x += 16) {
        for (s16 y = 8; y < 200; y += 16) {
            RtTile t = world_tile_at(x, y);
            if (!t.tile)
                continue;
            u8 expect = (u8)(base + ((view.x + x) >> 4) % zones);
            if ((view.y + y) >> 4 >= split)
                expect = (u8)(expect + zones);
            if (t.palette != expect)
                wrong++;
        }
    }
    return wrong;
}

static void test_zones(void) {
    rt_case("as many zones of light as there can be");
    rt_reset();
    NGTilemapHandle tm = NGTilemapCreate(&NGTilemapAsset_level_b);
    NGTilemapAddToScene(tm, FIX(0), FIX(0), 0);
    NGTilemapSetZonePalettes(tm, 100, NG_TILEMAP_MAX_ZONES, 1);
    NGTilemapSetZoneSplit(tm, 5);
    show();
    RT_CHECK_EQ(wrong_zones(100, NG_TILEMAP_MAX_ZONES, 5), 0);
    NGCameraSetPos(FIX(384), FIX(0));
    show();
    RT_CHECK_EQ(wrong_zones(100, NG_TILEMAP_MAX_ZONES, 5), 0);

    rt_case("too many zones are none");
    RT_CHECK(world_tile_at(8, 200).tile != 0);
    u8 before = world_tile_at(8, 200).palette;
    NGTilemapSetZonePalettes(tm, 100, NG_TILEMAP_MAX_ZONES + 1, 1);
    show();
    RT_CHECK(world_tile_at(8, 200).palette != before);
    RT_CHECK_EQ(world_tile_at(8, 200).palette, world_tile_at(24, 200).palette);
}

static void test_mutate(void) {
    const NGTilemapAsset *map = &NGTilemapAsset_level_a;
    NGArenaMark mark = NGArenaSave(&ng_arena_state);

    rt_case("changed tiles show, on and off screen");
    rt_reset();
    NGTilemapHandle tm = NGTilemapCreate(map);
    NGTilemapAddToScene(tm, FIX(0), FIX(0), 0);
    RT_CHECK(NGTilemapEnableMutable(tm, &ng_arena_state));
    static u16 expect[60 * 14];
    for (u16 i = 0; i < 60 * 14; i++)
        expect[i] = map->tile_data[i];
    show();
    for (u16 i = 0; i < 60; i++) {
        u16 col = (u16)((i * 7) % 60), row = (u16)((i * 5) % 14);
        NGTilemapSetTile(tm, col, row, (u16)(i & 1));
        expect[row * 60 + col] = (u16)(i & 1);
    }
    show();
    RT_CHECK_EQ(wrong_tiles(map, expect, 0, 0), 0);
    NGCameraSetPos(FIX(400), FIX(0));
    show();
    RT_CHECK_EQ(wrong_tiles(map, expect, 0, 0), 0);
    NGTilemapDestroy(tm);
    rt_frames(2);
    NGArenaRestore(&ng_arena_state, mark);
}

static void test_camera(void) {
    rt_case("actors and terrain move together");
    rt_reset();
    NGTilemapHandle tm = NGTilemapCreate(&NGTilemapAsset_level_b);
    NGTilemapAddToScene(tm, FIX(0), FIX(0), 0);
    NGActorHandle a = NGActorCreate(&NGVisualAsset_ball);
    NGActorAddToScene(a, FIX(160), FIX(100), 1);
    NGSpriteBands bands;
    NGGraphicGetBands(&bands);
    u16 apart = 0;
    for (u8 n = 0; n < 48; n++) {
        NGCameraSetPos(FIX(10) + n * FIX(0.37), FIX(3) + n * FIX(0.21));
        rt_frames(2);
        rt_scan();
        /* Map column 10 starts at 160, like the actor */
        u16 first;
        u8 count;
        NGGraphicGetSpriteRange(NGActorGetGraphic(a), &first, &count);
        s16 x = rt_sprite_x(first);
        u8 found = 0;
        for (u16 i = bands.background + 1u; i <= bands.background + bands.world; i++)
            found |= (rt_scan_x(i) == x);
        if (!found)
            apart++;
    }
    RT_CHECK_EQ(apart, 0);

    rt_case("and stay together at other scales");
    static const u16 scales[] = {NG_CAM_SCALE_75, 200, NG_CAM_SCALE_50, 255};
    apart = 0;
    for (u8 s = 0; s < 4; s++) {
        NGCameraSetScale(scales[s]);
        for (u8 n = 0; n < 24; n++) {
            NGCameraSetPos(FIX(10) + n * FIX(1.37), FIX(3) + n * FIX(0.21));
            show();
            View view = current_view();
            u16 first;
            u8 count;
            NGGraphicGetSpriteRange(NGActorGetGraphic(a), &first, &count);
            s16 off = (s16)(rt_sprite_x(first) - on_screen((s16)(160 - view.x), view.scale));
            s16 off_y = (s16)(rt_sprite_y(first) - on_screen((s16)(100 - view.y), view.scale));
            apart = (u16)(apart + (off < -1 || off > 1 || off_y < -1 || off_y > 1));
        }
    }
    RT_CHECK_EQ(apart, 0);
    NGCameraSetScale(NG_CAM_SCALE_100);

    rt_case("actors beside the picture come back when it is their turn");
    NGActorHandle many[8];
    s16 at[8];
    for (u8 i = 0; i < 8; i++) {
        many[i] = NGActorCreate(&NGVisualAsset_fighter); /* 64 pixels wide */
        NGActorSetAnchorPixels(many[i], (s16)(i * 16 - 32), 0);
        at[i] = (s16)(i * 90);
        NGActorAddToScene(many[i], FIX(at[i]), FIX(60), 5);
    }
    u16 missing = 0, too_many = 0, elsewhere = 0;
    for (u8 n = 0; n < 60; n++) {
        NGCameraSetScale(scales[(n >> 2) & 3]);
        NGCameraSetPos(FIX((n * 97) % 480), FIX(0));
        at[n & 7] = (s16)((n * 211) % 700); /* They move while nobody sees them, too */
        NGActorSetPos(many[n & 7], FIX(at[n & 7]), FIX(60));
        show();
        View view = current_view();
        for (u8 i = 0; i < 8; i++) {
            s16 left = on_screen((s16)(at[i] - (i * 16 - 32) - view.x), view.scale);
            s16 right = (s16)(left + on_screen(64, view.scale));
            u16 first = 0;
            u8 count = 0;
            u8 there = NGGraphicGetSpriteRange(NGActorGetGraphic(many[i]), &first, &count);
            missing = (u16)(missing + (!there && right > 2 && left < 318));
            too_many = (u16)(too_many + (there && (right < -2 || left > 322)));
            u16 off = (u16)(there ? rt_sprite_x(first) - left + 1 : 1) & 0x1FF; /* X counts 512 */
            elsewhere = (u16)(elsewhere + (off > 2));
        }
    }
    RT_CHECK_EQ(missing, 0);
    RT_CHECK_EQ(too_many, 0);
    RT_CHECK_EQ(elsewhere, 0);
    for (u8 i = 0; i < 8; i++)
        NGActorDestroy(many[i]);
    NGCameraSetScale(NG_CAM_SCALE_100);

    rt_case("shaking stays inside the world");
    NGCameraSetPos(FIX(0), FIX(0));
    NGCameraSetBounds(64 * 16, 16 * 16);
    NGCameraShake(20, 30);
    u16 outside = 0;
    for (u8 n = 0; n < 28; n++) {
        rt_frames(1);
        fixed x, y;
        NGCameraScreenToWorld(0, 0, &x, &y);
        if (x < 0 || y < 0)
            outside++;
    }
    RT_CHECK_EQ(outside, 0);

    rt_case("sway pushes the picture aside, but not out of the world");
    NGCameraShakeStop();
    NGCameraSetPos(FIX(100), FIX(0));
    NGCameraSetSway(2, -1);
    rt_frames(2);
    fixed left, top;
    NGCameraScreenToWorld(0, 0, &left, &top);
    RT_CHECK_EQ(FIX_INT(left), 102);
    RT_CHECK_EQ(FIX_INT(top), 0);
    RT_CHECK_EQ(FIX_INT(NGCameraGetX()), 100);
    NGCameraSetSway(0, 0);
    rt_frames(1);
    NGCameraScreenToWorld(0, 0, &left, &top);
    RT_CHECK_EQ(FIX_INT(left), 100);

    rt_case("bounds on one axis only");
    NGCameraInit();
    NGCameraSetBounds(1024, 0);
    NGCameraSetPos(FIX(0), FIX(500));
    NGActorSetPos(a, FIX(160), FIX(612));
    NGCameraTrackActor(a);
    rt_frames(10);
    RT_CHECK_EQ(FIX_INT(NGCameraGetY()), 500);
    RT_CHECK_EQ(FIX_INT(NGCameraGetX()), 0);
}

static u16 vista_wrong(NGParallaxHandle p, s16 left, s16 top, u16 scale) {
    const NGVisualAsset *asset = &NGVisualAsset_vista;
    const NGGraphic *g = NGParallaxGetGraphic(p);
    u16 wrong = 0;
    /* left, top: pixel of the layer that is in the corner of the screen */
    for (s16 y = 4; y < 224; y = (s16)(y + 24)) {
        for (s16 x = 4; x < 320; x = (s16)(x + 11)) {
            s16 u = (s16)(left + ((s32)x * 256 + 128) / scale);
            s16 v = (s16)(top + ((s32)y * 256 + 128) / scale);
            /* skip pixels at the edges of tiles when scaled */
            if (scale != 256 && ((u & 15) < 3 || (u & 15) > 12 || (v & 15) < 3 || (v & 15) > 12))
                continue;
            u32 expect = 0;
            if (v >= 0 && v < (s16)asset->height_pixels)
                expect = rt_asset_tile(asset, 0, (u16)(((u % 320) + 320) % 320) >> 4, (u16)v >> 4);
            if (rt_graphic_tile_at(g, x, y).tile != expect)
                wrong++;
        }
    }
    return wrong;
}

static void test_parallax(void) {
    rt_case("an endless layer as wide as the screen");
    rt_reset();
    NGParallaxHandle p =
        NGParallaxCreate(&NGVisualAsset_vista, NG_PARALLAX_WIDTH_INFINITE, 0, FIX(0.5), FIX(0));
    NGParallaxAddToScene(p, 0, 0, 0);
    u16 wrong = 0;
    for (s16 x = -300; x < 900; x = (s16)(x + 46)) {
        NGCameraSetPos(FIX(x), FIX(0));
        show();
        wrong = (u16)(wrong + vista_wrong(p, (s16)(x >> 1), 0, 256));
    }
    RT_CHECK_EQ(wrong, 0);
    RT_CHECK_EQ(rt_peak_load(), 21);

    rt_case("its palette can be changed");
    NGParallaxSetPalette(p, 200);
    show();
    RT_CHECK_EQ(rt_graphic_tile_at(NGParallaxGetGraphic(p), 100, 100).palette, 200);
    NGParallaxSetPalette(p, NG_PAL_PER_TILE);

    rt_case("zoomed out it still fills the width");
    wrong = 0;
    for (u16 scale = 128; scale < 256; scale = (u16)(scale + 13)) {
        NGCameraSetScale(scale);
        NGCameraSetPos(FIX(scale), FIX(0));
        show();
        wrong = (u16)(wrong + vista_wrong(p, (s16)(scale >> 1), 0, scale));
    }
    RT_CHECK_EQ(wrong, 0);

    rt_case("a layer can keep its size when the camera zooms");
    NGParallaxSetZoomScale(p, 0);
    NGCameraSetScale(NG_CAM_SCALE_50);
    NGCameraSetPos(FIX(100), FIX(0));
    show();
    RT_CHECK_EQ(vista_wrong(p, 50, 0, 256), 0);
}

/* X of the first tile that begins on the screen */
static s16 first_edge(const NGGraphic *g) {
    u16 sprite = rt_graphic_tile_at(g, 0, 100).sprite;
    s16 x = 1;
    while (x < 32 && rt_graphic_tile_at(g, x, 100).sprite == sprite)
        x++;
    return x;
}

/* Is a layer there between two places on the screen, and nowhere else? A column may stick out */
static u16 window_wrong(const NGGraphic *g, s16 layer_x, s16 left, s16 right) {
    u16 wrong = 0;
    for (s16 x = 2; x < 320; x = (s16)(x + 5)) {
        RtTile there = rt_graphic_tile_at(g, x, 40);
        s16 col = (s16)((x - layer_x) >> 4);
        while (col < 0)
            col = (s16)(col + 20);
        u32 want = rt_asset_tile(&NGVisualAsset_vista, 0, (u16)(col % 20), 2);
        if (x >= left && x < right)
            wrong = (u16)(wrong + (there.tile != want));
        else if (x < left - 15 || x >= right + 16)
            wrong = (u16)(wrong + (there.sprite != 0));
        else
            wrong = (u16)(wrong + (there.sprite != 0 && there.tile != want));
    }
    return wrong;
}

static void test_layer_window(void) {
    static const s16 windows[][2] = {{0, 320},   {100, 320}, {200, 320}, {310, 320},
                                     {320, 320}, {0, 7},     {0, 90},    {0, 170},
                                     {60, 90},   {90, 60},   {-50, 160}, {0, 320}};
    static const u16 widths[] = {NG_PARALLAX_WIDTH_INFINITE, 960, 320};
    for (u8 w = 0; w < 3; w++) {
        rt_case(w == 0   ? "a window for an endless layer"
                : w == 1 ? "a window for a wide layer"
                         : "a window for a layer as wide as the screen");
        rt_reset();
        NGParallaxHandle p = NGParallaxCreate(&NGVisualAsset_vista, widths[w], 0, FIX_ONE, FIX(0));
        NGParallaxAddToScene(p, 0, 0, 0);
        const NGGraphic *g = NGParallaxGetGraphic(p);
        for (u8 i = 0; i < 12; i++) {
            s16 at = (s16)(w == 2 ? 0 : i * 23);
            NGCameraSetPos(FIX(at), FIX(0));
            NGParallaxSetWindow(p, windows[i][0], windows[i][1]);
            show();
            RT_CHECK_EQ(window_wrong(g, (s16)-at, windows[i][0], windows[i][1]), 0);
        }
        /* It moves while a window is there, one that hides everything included */
        NGParallaxSetWindow(p, 160, 0);
        for (u8 i = 0; i < 4; i++) {
            NGCameraSetPos(FIX(300 - i * 100), FIX(0));
            NGParallaxSetOffset(p, 0, (s16)-i);
            show();
            RT_CHECK_EQ(window_wrong(g, 0, 400, 400), 0);
        }
        NGCameraSetPos(FIX(0), FIX(0));
        NGParallaxSetOffset(p, 0, 0);
        for (s16 x = 0; x < 320; x = (s16)(x + 40)) {
            NGParallaxSetWindow(p, 0, x);
            show();
            RT_CHECK_EQ(window_wrong(g, 0, 0, x), 0);
        }
        NGParallaxSetWindow(p, 40, 320);
        rt_frames(1);
        RT_TIME("a frame with a window that moved", 0, NGEngineFrameEnd());
        NGEngineFrameStart();
        NGParallaxSetWindow(p, 0, 320);
    }
}

static void test_layer_height(void) {
    rt_case("a layer can be cut off below");
    rt_reset();
    NGParallaxHandle p =
        NGParallaxCreate(&NGVisualAsset_vista, NG_PARALLAX_WIDTH_INFINITE, 0, FIX(0.5), FIX(0));
    NGParallaxAddToScene(p, 0, 0, 0);
    const NGGraphic *g = NGParallaxGetGraphic(p);
    static const u16 heights[] = {96, 32, 160, 224};
    for (u8 i = 0; i < 4; i++) {
        NGParallaxSetHeight(p, heights[i]);
        NGCameraSetPos(FIX(i * 50), FIX(0));
        show();
        u16 wrong = 0;
        for (s16 y = 4; y < 224; y = (s16)(y + 16)) {
            for (s16 x = 4; x < 320; x = (s16)(x + 32)) {
                u16 col = (u16)((x + i * 25) >> 4);
                u32 want = (y < (s16)heights[i]) ? rt_asset_tile(&NGVisualAsset_vista, 0,
                                                                 (u16)(col % 20), (u16)(y >> 4))
                                                 : 0;
                wrong = (u16)(wrong + (rt_graphic_tile_at(g, x, y).tile != want));
            }
        }
        RT_CHECK_EQ(wrong, 0);
    }

    rt_case("a layer that drifts slowly moves by whole pixels");
    rt_reset();
    p = NGParallaxCreate(&NGVisualAsset_vista, NG_PARALLAX_WIDTH_INFINITE, 0, FIX_ONE, FIX(0));
    NGParallaxAddToScene(p, 0, 0, 0);
    NGCameraSetPos(FIX(0), FIX(0));
    NGParallaxSetAutoScroll(p, FIX(0.125), 0);
    /* The same column of tiles comes by after 8 frames per pixel */
    g = NGParallaxGetGraphic(p);
    show();
    s16 from = first_edge(g);
    u16 wrong = 0;
    for (u8 i = 1; i <= 30; i++) {
        rt_frames(6);
        show();
        s16 went = (s16)((from - first_edge(g)) & 15);
        wrong = (u16)(wrong + (went != (i & 15)));
    }
    RT_CHECK_EQ(wrong, 0);
}

static void test_speed(void) {
    rt_case("timing");
    rt_reset();
    NGTilemapHandle tm = NGTilemapCreate(&NGTilemapAsset_level_b);
    NGTilemapAddToScene(tm, FIX(0), FIX(0), 0);
    RT_TIME("first draw", 140000, NGEngineFrameEnd());
    rt_frames(3);
    RT_TIME("standing still", 9000, NGEngineFrameEnd());
    rt_frames(1);
    NGCameraMove(FIX(4), FIX(0));
    RT_TIME("scroll within a tile", 14000, NGEngineFrameEnd());
    NGWaitVBlank();
    RT_TIME("its upload", 1000, NGVramQFlush());
    NGCameraMove(FIX(14), FIX(0));
    RT_TIME("scroll to a new column", 24000, NGEngineFrameEnd());
    rt_frames(1);
    NGCameraMove(FIX(16), FIX(16));
    RT_TIME("new column and row", 24000, NGEngineFrameEnd());

    rt_reset();
    for (u8 i = 0; i < 5; i++) {
        NGParallaxHandle p = NGParallaxCreate(&NGVisualAsset_vista, NG_PARALLAX_WIDTH_INFINITE, 0,
                                              (fixed)((i + 1) * FIX(0.2)), FIX(0));
        NGParallaxAddToScene(p, 0, 0, i);
    }
    rt_frames(8);
    RT_CHECK_EQ(NGGraphicGetDropped(), 0);
    NGCameraMove(FIX(5), FIX(0));
    RT_TIME("five layers scroll", 35000, NGEngineFrameEnd());
    u32 lag = NGGetLagCount();
    for (u8 i = 0; i < 60; i++) {
        NGCameraMove(FIX(9), FIX(0));
        rt_frames(1);
    }
    RT_CHECK_EQ(NGGetLagCount() - lag, 0);
}

int main(void) {
    NGEngineInit();
    test_scroll();
    test_zoom();
    test_plan();
    test_two();
    test_zones();
    test_mutate();
    test_camera();
    test_parallax();
    test_layer_height();
    test_layer_window();
    test_speed();
    rt_done();
}
