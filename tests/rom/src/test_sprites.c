/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* Sprite assignment, tiles and positions of graphics, checked in VRAM. */

#include "rt.h"

#define ANIM_PUNCH 2

static NGActorHandle spawn(const NGVisualAsset *asset, s16 x, s16 y, u8 z) {
    NGActorHandle a = NGActorCreate(asset);
    NGActorAddToScene(a, FIX(x), FIX(y), z);
    return a;
}

static u16 first_sprite(NGActorHandle actor) {
    u16 first = 0;
    u8 count;
    NGGraphicGetSpriteRange(NGActorGetGraphic(actor), &first, &count);
    return first;
}

/* Settle: one frame to work out changes, one to upload them */
static void show(void) {
    rt_frames(2);
    rt_scan();
}

static void test_capacity(void) {
    NGActorHandle a[40];

    rt_case("hidden and off-screen actors use no sprites");
    rt_reset();
    for (u8 i = 0; i < 32; i++)
        a[i] = spawn(&NGVisualAsset_fighter, (s16)((i & 1) ? 400 : -300), 20, i);
    NGActorHandle hidden = spawn(&NGVisualAsset_fighter, 50, 50, 40);
    NGActorSetVisible(hidden, 0);
    NGActorCreate(&NGVisualAsset_fighter); /* never added */
    NGActorHandle seen = spawn(&NGVisualAsset_fighter, 100, 50, 50);
    show();
    RT_CHECK_EQ(first_sprite(a[0]), 0);
    RT_CHECK_EQ(first_sprite(hidden), 0);
    RT_CHECK_EQ(rt_actor_rows(seen), 8);
    RT_CHECK_EQ(NGGraphicGetDropped(), 0);
    RT_CHECK_EQ(rt_peak_load(), 4);

    rt_case("more actors than sprites");
    rt_reset();
    for (u8 i = 0; i < 32; i++)
        a[i] = spawn(&NGVisualAsset_fighter, (s16)(i * 8), 20, i);
    rt_frames(8); /* They are more than one VBlank can load */
    show();
    u8 drawn = 0;
    for (u8 i = 0; i < 32; i++)
        drawn = (u8)(drawn + (first_sprite(a[i]) != 0));
    RT_CHECK_EQ(drawn, 29);
    RT_CHECK_EQ(NGGraphicGetDropped(), 3);

    rt_case("hiding one without sprites leaves the others alone");
    u8 without = 0;
    while (first_sprite(a[without]))
        without++;
    NGActorSetVisible(a[without], 0);
    show();
    drawn = 0;
    for (u8 i = 0; i < 32; i++)
        drawn = (u8)(drawn + (rt_actor_rows(a[i]) == 8));
    RT_CHECK_EQ(drawn, 29);
    RT_CHECK_EQ(NGGraphicGetDropped(), 2);

    rt_case("the next one in line gets the sprites of one that leaves");
    NGActorDestroy(a[31]);
    show();
    RT_CHECK_EQ(NGGraphicGetDropped(), 1);

    rt_case("bands can be resized");
    NGSpriteBands bands = {.background = 42, .world = 42, .entity = 220, .batch = 30, .ui = 22};
    RT_CHECK(NGGraphicSetBands(&bands));
    show();
    RT_CHECK_EQ(NGGraphicGetDropped(), 0);
    RT_CHECK_EQ(rt_actor_rows(a[3]), 8);
    bands.ui = 100;
    RT_CHECK(!NGGraphicSetBands(&bands));
    NGGraphicSetBands(NULL);
}

static void test_stability(void) {
    NGActorHandle a[20];
    u16 before[20];

    rt_case("one more actor behind the others moves at most a few");
    rt_reset();
    for (u8 i = 0; i < 20; i++)
        a[i] = spawn(&NGVisualAsset_fighter, (s16)(i * 12), 20, (u8)(100 + i));
    show();
    for (u8 i = 0; i < 20; i++)
        before[i] = first_sprite(a[i]);
    NGActorHandle ball = spawn(&NGVisualAsset_ball, 10, 10, 1);
    show();
    u8 moved = 0;
    for (u8 i = 0; i < 20; i++)
        moved = (u8)(moved + (first_sprite(a[i]) != before[i]));
    RT_CHECK_EQ(moved, 0);
    RT_CHECK(first_sprite(ball) < first_sprite(a[0]));

    rt_case("passing a neighbour moves one of the two");
    NGActorSetZ(a[10], 112); /* now between 11 and 12, drawn after both */
    show();
    moved = 0;
    for (u8 i = 0; i < 20; i++)
        moved = (u8)(moved + (first_sprite(a[i]) != before[i]));
    RT_CHECK(first_sprite(a[10]) > first_sprite(a[11]));
    RT_CHECK(moved <= 2);
}

static void test_state(void) {
    rt_case("changing the palette keeps the animation frame");
    rt_reset();
    NGActorHandle a = spawn(&NGVisualAsset_fighter, 100, 50, 5);
    NGActorSetFrame(a, 7);
    NGActorSetPalette(a, 77);
    show();
    RtTile t = rt_graphic_tile_at(NGActorGetGraphic(a), 100 + 24, 50 + 72);
    RT_CHECK_EQ(t.tile, rt_asset_tile(&NGVisualAsset_fighter, 7, 1, 4));
    RT_CHECK_EQ(t.palette, 77);

    rt_case("a new actor shows the first frame of its first animation");
    NGActorHandle idle = spawn(&NGVisualAsset_fighter, 200, 50, 6);
    show();
    t = rt_graphic_tile_at(NGActorGetGraphic(idle), 200 + 24, 50 + 72);
    RT_CHECK_EQ(t.tile, rt_asset_tile(&NGVisualAsset_fighter, 16, 1, 4));

    rt_case("a flipped actor");
    NGActorSetHFlip(idle, 1);
    show();
    t = rt_graphic_tile_at(NGActorGetGraphic(idle), 200 + 24, 50 + 72);
    RT_CHECK_EQ(t.tile, rt_asset_tile(&NGVisualAsset_fighter, 16, 2, 4));
    RT_CHECK_EQ(t.flip, 1);

    rt_case("a one-shot animation is done after its last frame");
    NGActorSetAnim(a, ANIM_PUNCH); /* two frames of 6 */
    u8 frames = 0;
    while (!NGActorAnimDone(a) && frames < 60) {
        rt_frames(1);
        frames++;
    }
    RT_CHECK_EQ(frames, 12);

    rt_case("graphics marked to hide stay hidden while paused");
    NGGraphicSetPauseBehavior(NGActorGetGraphic(a), NG_PAUSE_HIDE);
    NGEnginePause();
    rt_frames(5);
    RT_CHECK_EQ(rt_actor_rows(a), 0);
    RT_CHECK_EQ(rt_actor_rows(idle), 8);
    NGEngineResume();
    rt_frames(2);
    RT_CHECK_EQ(rt_actor_rows(a), 8);
}

static void test_edges(void) {
    rt_case("a wide graphic far to the left does not come back on the right");
    rt_reset();
    NGGraphicConfig cfg = {.width = 384,
                           .height = 32,
                           .tile_mode = NG_GRAPHIC_TILE_REPEAT,
                           .layer = NG_GRAPHIC_LAYER_WORLD};
    NGGraphic *wide = NGGraphicCreate(&cfg);
    NGGraphicSetSource(wide, &NGVisualAsset_ball, 5);
    s16 wrong = 0;
    for (s16 x = -400; x <= 340; x = (s16)(x + 37)) {
        NGGraphicSetPosition(wide, x, 100);
        show();
        for (s16 at = 3; at < 320; at = (s16)(at + 16)) {
            u32 expect = 0;
            if (at >= x && at < x + 384)
                expect = rt_asset_tile(&NGVisualAsset_ball, 0, (u16)(((at - x) >> 4) & 1), 0);
            if (rt_graphic_tile_at(wide, at, 105).tile != expect)
                wrong++;
        }
    }
    RT_CHECK_EQ(wrong, 0);

    rt_case("its columns beside the screen take no room on the lines");
    for (u8 zoomed = 0; zoomed < 2; zoomed++) {
        NGGraphicSetScale(wide, zoomed ? 204 : NG_GRAPHIC_SCALE_ONE);
        s16 column = zoomed ? 12 : 16; /* Not quite 13 */
        for (s16 x = -290; x <= 300; x = (s16)(x + 59)) {
            NGGraphicSetPosition(wide, x, 100);
            show();
            s16 left = (x < 0) ? 0 : x, right = (s16)(x + 24 * column);
            right = (right > 320) ? 320 : right;
            RT_CHECK(rt_peak_load() <= (u16)((right - left) / column + 2));
        }
    }
    NGGraphicSetScale(wide, NG_GRAPHIC_SCALE_ONE);

    rt_case("a graphic wider than the sprites can chain");
    NGGraphicSetSize(wide, 1600, 32);
    wrong = 0;
    for (s16 x = 300; x > -1700; x = (s16)(x - 93)) {
        NGGraphicSetPosition(wide, x, 100);
        show();
        for (s16 at = 3; at < 320; at = (s16)(at + 16)) {
            u32 expect = 0;
            if (at >= x && at < x + 1600)
                expect = rt_asset_tile(&NGVisualAsset_ball, 0, (u16)(((at - x) >> 4) & 1), 0);
            if (rt_graphic_tile_at(wide, at, 105).tile != expect)
                wrong++;
        }
    }
    RT_CHECK_EQ(wrong, 0);
    NGGraphicDestroy(wide);
}

static void test_shrink(void) {
    rt_case("nothing below a shrunk actor");
    rt_reset();
    /* Fill the sprites with 8 rows of tiles, then reuse them for 2 rows */
    NGActorHandle tall = spawn(&NGVisualAsset_fighter, 100, 40, 5);
    show();
    NGActorDestroy(tall);
    NGActorHandle ball = spawn(&NGVisualAsset_ball, 100, 40, 5);
    static const u16 scales[] = {250, 200, 128, 100, 70, 40, 20, 9};
    for (u8 i = 0; i < 8; i++) {
        NGActorSetScale(ball, scales[i], scales[i]);
        show();
        s16 bottom = (s16)(40 + ((32 * scales[i] + 255) >> 8));
        u8 below = 0;
        for (s16 y = (s16)(bottom + 1); y < bottom + 40; y++)
            below = (u8)(below + (rt_graphic_tile_at(NGActorGetGraphic(ball), 101, y).tile != 0));
        RT_CHECK_EQ(below, 0);
        RT_CHECK(rt_graphic_tile_at(NGActorGetGraphic(ball), 101, 40).tile != 0);
    }

    rt_case("a height that is no whole number of tiles");
    NGActorDestroy(ball);
    NGGraphicConfig cfg = {.width = 64, .height = 40, .layer = NG_GRAPHIC_LAYER_WORLD};
    NGGraphic *part = NGGraphicCreate(&cfg);
    NGGraphicSetSource(part, &NGVisualAsset_fighter, 5);
    NGGraphicSetPosition(part, 100, 40);
    /* 40 * 204 / 256 is not quite 32, and 40 * 208 / 256 is a bit more */
    NGGraphicSetScale(part, 204);
    show();
    RT_CHECK(rt_graphic_tile_at(part, 101, 71).sprite != 0);
    RT_CHECK_EQ(rt_graphic_tile_at(part, 101, 72).sprite, 0);
    NGGraphicSetScale(part, 208);
    show();
    RT_CHECK(rt_graphic_tile_at(part, 101, 72).sprite != 0);
    NGGraphicDestroy(part);

    rt_case("shrunk columns have the width of the whole");
    NGActorHandle f = spawn(&NGVisualAsset_fighter, 50, 40, 6);
    s16 wrong = 0;
    for (u16 scale = 30; scale <= 256; scale = (u16)(scale + 23)) {
        NGActorSetScale(f, scale, 256);
        show();
        u16 width = (u16)((64 * scale + 128) >> 8);
        u16 seen = 0;
        while (rt_tile_at((s16)(50 + seen), 100, first_sprite(f), 4).sprite && seen < 100)
            seen++;
        if (seen != width)
            wrong++;
    }
    RT_CHECK_EQ(wrong, 0);
}

static void test_batch(void) {
    rt_case("particles");
    rt_reset();
    const u32 tile = NGVisualAsset_ball.tilemap[0]; /* Not in a bank */
    for (u8 i = 0; i < 36; i++)
        RT_CHECK(NGSpriteBatchPush((s16)(i * 8), 60, tile, 9));
    RT_CHECK(!NGSpriteBatchPush(0, 0, tile, 9));
    show(); /* pushed once: drawn in the first of the two frames */
    rt_frames(1);
    rt_scan();
    RT_CHECK_EQ(rt_peak_load(), 0);
    NGSpriteBatchPushScaled(100, 60, tile, 9, 3, 31);
    rt_frames(1);
    NGWaitVBlank();
    NGVramQFlush();
    rt_scan();
    RT_CHECK_EQ(rt_peak_load(), 1);
    RT_CHECK_EQ(rt_tile_at(101, 60, 1, 380).tile, tile >> 16);
    RT_CHECK_EQ(rt_tile_at(101, 60, 1, 380).palette, 9);
    RT_CHECK_EQ(rt_tile_at(101, 66, 1, 380).tile, 0);
}

/* Random changes, compared with what each actor should show */
static void test_random(u8 full) {
    enum { COUNT = 24 };
    static NGActorHandle a[COUNT];
    static u8 kind[COUNT];
    static u16 frame[COUNT];
    static u8 z[COUNT];

    rt_case(full ? "random changes with too few sprites" : "random changes");
    rt_reset();
    NGSpriteBands bands = {.background = 42, .world = 42, .entity = 24, .batch = 30, .ui = 22};
    if (full)
        NGGraphicSetBands(&bands);
    NGRandSeed(12345);
    for (u8 i = 0; i < COUNT; i++)
        a[i] = NG_ACTOR_INVALID;

    s16 wrong_tile = 0, wrong_order = 0, missing = 0;
    u16 wrong_count = 0;
    for (u16 step = 0; step < 150; step++) {
        for (u8 n = 0; n < 6; n++) {
            u8 i = (u8)NGRandRange(0, COUNT - 1);
            s16 x = NGRandRange(-80, 340);
            s16 y = NGRandRange(-140, 230);
            if (a[i] == NG_ACTOR_INVALID) {
                kind[i] = (u8)NGRandRange(0, 1);
                z[i] = (u8)NGRandRange(0, 255);
                a[i] = spawn(kind[i] ? &NGVisualAsset_fighter : &NGVisualAsset_ball, x, y, z[i]);
                frame[i] = 3;
                NGActorSetFrame(a[i], 3);
                continue;
            }
            switch (NGRandRange(0, 5)) {
                case 0:
                    NGActorDestroy(a[i]);
                    a[i] = NG_ACTOR_INVALID;
                    break;
                case 1:
                    z[i] = (u8)NGRandRange(0, 255);
                    NGActorSetZ(a[i], z[i]);
                    break;
                case 2:
                    frame[i] = (u16)NGRandRange(0, 15);
                    NGActorSetFrame(a[i], frame[i]);
                    break;
                default:
                    NGActorSetPos(a[i], FIX(x), FIX(y));
                    break;
            }
        }
        rt_frames(4); /* frames may arrive later than the rest */
        rt_scan();
        u8 without = 0;
        u16 used = 0;
        for (u8 i = 0; i < COUNT; i++) {
            if (a[i] == NG_ACTOR_INVALID)
                continue;
            const NGVisualAsset *asset = kind[i] ? &NGVisualAsset_fighter : &NGVisualAsset_ball;
            s16 x = FIX_INT(NGActorGetX(a[i])), y = FIX_INT(NGActorGetY(a[i]));
            u16 first = first_sprite(a[i]);
            u8 on =
                x < 320 && x + asset->width_pixels > 0 && y < 224 && y + asset->height_pixels > 0;
            used = (u16)(used + (first ? asset->width_tiles : 0));
            if (full && on && !first) {
                without++;
                continue;
            }
            for (u16 row = 0; row < asset->height_tiles; row++) {
                for (u16 col = 0; col < asset->width_tiles; col++) {
                    s16 sx = (s16)(x + col * 16 + 5), sy = (s16)(y + row * 16 + 5);
                    if (sx < 0 || sx >= 320 || sy < 0 || sy >= 224)
                        continue;
                    if (rt_graphic_tile_at(NGActorGetGraphic(a[i]), sx, sy).tile !=
                        rt_asset_tile(asset, frame[i], col, row))
                        wrong_tile++;
                }
            }
            if (on != (first != 0))
                missing++;
            for (u8 j = 0; j < COUNT; j++) {
                if (a[j] != NG_ACTOR_INVALID && first && first_sprite(a[j]) > first && z[j] < z[i])
                    wrong_order++;
            }
        }
        wrong_count = (u16)(wrong_count + (without != NGGraphicGetDropped()));
        /* A fighter has four columns, so three may be left over */
        wrong_count = (u16)(wrong_count + (without && used + 3 < 24));
    }
    RT_CHECK_EQ(wrong_count, 0);
    RT_CHECK_EQ(wrong_tile, 0);
    RT_CHECK_EQ(wrong_order, 0);
    RT_CHECK_EQ(missing, 0);
    NGGraphicSetBands(NULL);
}

/* Y counts 512 lines, so the top of a tall graphic comes back at the bottom of
 * the screen when it is far enough above it */
static void test_tall(void) {
    rt_case("tall graphics that scroll up do not come back");
    rt_reset();
    NGGraphicConfig config = {.width = 64, .height = 400, .layer = NG_GRAPHIC_LAYER_BACKGROUND};
    for (u8 pass = 0; pass < 2; pass++) {
        config.tile_mode = pass ? NG_GRAPHIC_TILE_INFINITE : NG_GRAPHIC_TILE_REPEAT;
        NGGraphic *g = NGGraphicCreate(&config);
        NGGraphicSetSource(g, &NGVisualAsset_fighter, NGVisualAsset_fighter.palette);
        u16 wrong = 0;
        for (s16 y = 0; y > -400; y = (s16)(y - 37)) {
            for (u8 back = 0; back < 2; back++) {
                s16 at = (s16)(y + back * 21); /* down again a bit */
                NGGraphicSetPosition(g, 40, at);
                if (pass)
                    NGGraphicSetSourceOffset(g, (s16)(at / 2 + 200), 0);
                show();
                for (s16 line = 4; line < 224; line += 8) {
                    s16 inside = (s16)(line - at);
                    u32 tile = rt_graphic_tile_at(g, 60, line).tile;
                    s16 col = pass ? (s16)(((60 - 40 + at / 2 + 200) >> 4) & 3) : 1;
                    u32 want = (inside >= 0 && inside < 400)
                                   ? rt_asset_tile(&NGVisualAsset_fighter, 0, (u16)col,
                                                   (u16)((inside >> 4) & 7))
                                   : 0;
                    if (tile != want)
                        wrong++;
                }
            }
        }
        RT_CHECK_EQ(wrong, 0);
        NGGraphicDestroy(g);
    }
}

/* More sprites on a line than the hardware draws */
static void test_flicker(void) {
    NGActorHandle a[30];
    u8 seen[30] = {0};
    rt_case("too many sprites on a line");
    rt_reset();
    NGActorHandle player = NGActorCreate(&NGVisualAsset_fighter);
    NGActorAddToScene(player, FIX(100), FIX(60), 255);
    for (u8 i = 0; i < 30; i++) {
        a[i] = NGActorCreate(&NGVisualAsset_ball); /* 2 columns */
        NGActorAddToScene(a[i], FIX(i * 8), FIX(i < 27 ? 100 : 200), i);
        NGActorSetFlicker(a[i], 1);
        NGActorAnimPause(a[i]);
    }
    NGActorHandle wall[12];
    for (u8 i = 0; i < 12; i++) {
        wall[i] = NGActorCreate(&NGVisualAsset_fighter);
        NGActorAddToScene(wall[i], FIX(i * 20), FIX(50 + i), 0);
        NGActorAnimPause(wall[i]);
    }
    rt_frames(2);
    u16 peak = 0, player_seen = 0, least = 0xFFFF;
    for (u16 frame = 0; frame < 24; frame++) {
        for (u8 i = 0; i < 30; i++)
            NGActorMove(a[i], 0, (frame & 1) ? FIX(1) : FIX(-1));
        rt_frames(1);
        NGWaitVBlank();
        NGVramQFlush();
        rt_scan();
        u16 load = rt_peak_load();
        peak = (load > peak) ? load : peak;
        least = (load < least) ? load : least;
        for (u8 i = 0; i < 30; i++)
            seen[i] = (u8)(seen[i] + (rt_actor_rows(a[i]) ? 1 : 0));
        player_seen = (u16)(player_seen + (rt_actor_rows(player) ? 1 : 0));
    }
    RT_CHECK_EQ(peak, 96);
    RT_CHECK(least > 90);
    RT_CHECK_EQ(player_seen, 24);
    /* 52 columns are solid, which leaves room for 22 of the 27 */
    for (u8 i = 0; i < 30; i++) {
        if (i < 27)
            RT_CHECK(seen[i] >= 18 && seen[i] <= 21);
        else
            RT_CHECK_EQ(seen[i], 24); /* On lines with room */
    }

    rt_case("it ends when there is room again");
    for (u8 i = 0; i < 8; i++)
        NGActorSetVisible(wall[i], 0);
    rt_frames(3);
    rt_scan();
    for (u8 i = 0; i < 30; i++)
        RT_CHECK(rt_actor_rows(a[i]));
    RT_CHECK_EQ(rt_peak_load(), 5 * 4 + 27 * 2);

    NGEngineFrameStart();
    for (u8 i = 0; i < 8; i++)
        NGActorSetVisible(wall[i], 1);
    NGEngineFrameEnd();
    NGEngineFrameStart();
    RT_TIME("frame with 43 graphics that has to choose", 0, NGEngineFrameEnd());
    for (u8 i = 0; i < 30; i++)
        NGActorSetFlicker(a[i], 0);
    rt_frames(1);
    NGEngineFrameStart();
    RT_TIME("without", 0, NGEngineFrameEnd());
    rt_frames(2);
    rt_scan();
    RT_CHECK_EQ(rt_peak_load(), 13 * 4 + 27 * 2);
}

int main(void) {
    NGEngineInit();
    test_capacity();
    test_stability();
    test_state();
    test_edges();
    test_shrink();
    test_batch();
    test_random(0);
    test_random(1);
    test_tall();
    test_flicker();
    rt_done();
}
