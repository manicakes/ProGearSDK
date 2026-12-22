/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* Trimmed frames ("boxer" in assets.yaml): the sprites show each one where it is
 * in the whole frame, and nothing around it. */

#include "rt.h"

static NGActorHandle spawn(const NGVisualAsset *asset, s16 x, s16 y, u8 z) {
    NGActorHandle a = NGActorCreate(asset);
    NGActorAddToScene(a, FIX(x), FIX(y), z);
    return a;
}

static u32 entry_tile(const NGVisualAsset *asset, const NGFrameShape *shape, u16 col, u16 row) {
    u8 prev = NGBankOpen(shape->tiles, asset->bank);
    u32 entry = shape->tiles[col * shape->rows + row];
    NGBankClose(prev);
    return (entry >> 16) | ((entry & 0xF0) << 12);
}

/* Look at a grid of points on the screen, in and around the frame */
static u16 wrong_points(NGActorHandle a, u16 frame, s16 x, s16 y, u16 scale, u8 flip) {
    const NGVisualAsset *asset = &NGVisualAsset_boxer;
    const NGFrameShape *shape = &asset->shapes[frame];
    const NGGraphic *g = NGActorGetGraphic(a);
    s16 w = (s16)(shape->columns * 16), h = (s16)(shape->rows * 16);
    s16 left = (flip & 1) ? (s16)(asset->width_pixels - w - shape->x) : shape->x;
    s16 top = (flip & 2) ? (s16)(asset->height_pixels - h - shape->y) : shape->y;
    u16 wrong = 0;
    for (s16 py = (s16)(top - 24); py < top + h + 40; py += 16) {
        for (s16 px = (s16)(left - 24); px < left + w + 40; px += 16) {
            s16 sx = (s16)(x + ((px * scale) >> 8));
            s16 sy = (s16)(y + ((py * scale) >> 8));
            if (sx < 0 || sx >= 320 || sy < 0 || sy >= 224)
                continue;
            u32 want = 0;
            if (px >= left && px < left + w && py >= top && py < top + h) {
                u16 col = (u16)((px - left) >> 4), row = (u16)((py - top) >> 4);
                if (flip & 1)
                    col = (u16)(shape->columns - 1 - col);
                if (flip & 2)
                    row = (u16)(shape->rows - 1 - row);
                want = entry_tile(asset, shape, col, row);
            }
            if (rt_graphic_tile_at(g, sx, sy).tile != want)
                wrong++;
        }
    }
    return wrong;
}

static void test_frames(void) {
    const NGVisualAsset *asset = &NGVisualAsset_boxer;
    rt_case("frames of different sizes");
    rt_reset();
    RT_CHECK(asset->shape_columns <= asset->width_tiles);
    NGActorHandle a = spawn(asset, 60, 50, 0);
    u16 wrong = 0;
    u8 sizes = 0;
    for (u16 pass = 0; pass < asset->frame_count * 4; pass++) {
        u16 frame = (u16)(pass * 5 % asset->frame_count);
        u8 flip = (u8)(pass / asset->frame_count);
        NGActorSetHFlip(a, flip & 1);
        NGActorSetVFlip(a, flip >> 1);
        NGActorSetFrame(a, frame);
        NGActorSetPos(a, FIX(60 + (pass & 7)), FIX(50 - (pass & 3)));
        rt_frames(2);
        rt_scan();
        wrong = (u16)(wrong + wrong_points(a, frame, (s16)(60 + (pass & 7)), (s16)(50 - (pass & 3)),
                                           256, flip));
        RT_CHECK_EQ(rt_peak_load(), asset->shapes[frame].columns);
        sizes |= (u8)(1u << asset->shapes[frame].columns);
    }
    RT_CHECK_EQ(wrong, 0);
    RT_CHECK(sizes & (sizes - 1)); /* The asset is a useful example */

    rt_case("at the edges of the screen");
    wrong = 0;
    for (s16 x = -72; x <= 320; x += 28) {
        for (u8 flip = 0; flip < 2; flip++) {
            NGActorSetHFlip(a, flip);
            NGActorSetVFlip(a, 0);
            NGActorSetFrame(a, (u16)((x + 72) / 28 % asset->frame_count));
            NGActorSetPos(a, FIX(x), FIX(x / 2));
            rt_frames(2);
            rt_scan();
            if (rt_actor_rows(a))
                wrong = (u16)(wrong + wrong_points(a, (u16)((x + 72) / 28 % asset->frame_count), x,
                                                   (s16)(x / 2), 256, flip));
        }
    }
    RT_CHECK_EQ(wrong, 0);

    rt_case("shrunk to half");
    wrong = 0;
    NGActorSetScale(a, 128, 128);
    NGActorSetPos(a, FIX(100), FIX(80));
    for (u16 frame = 0; frame < asset->frame_count; frame++) {
        NGActorSetFrame(a, frame);
        NGActorSetHFlip(a, frame & 1);
        rt_frames(2);
        rt_scan();
        wrong = (u16)(wrong + wrong_points(a, frame, 100, 80, 128, frame & 1));
    }
    RT_CHECK_EQ(wrong, 0);

    rt_case("a new frame, place and scale at once");
    wrong = 0;
    for (u16 i = 0; i < 40; i++) {
        u16 scale = (i % 3 == 0) ? 256 : (u16)(140 + i);
        u16 frame = (u16)(i * 7 % asset->frame_count);
        NGActorSetHFlip(a, 0);
        NGActorSetFrame(a, frame);
        NGActorSetPos(a, FIX(100 + i), FIX(80 - i));
        NGActorSetScale(a, scale, scale);
        rt_frames(2);
        rt_scan();
        if (scale == 256) /* The others are only close at the tile borders */
            wrong = (u16)(wrong + wrong_points(a, frame, (s16)(100 + i), (s16)(80 - i), 256, 0));
    }
    RT_CHECK_EQ(wrong, 0);

    rt_case("sprites that change between whole and trimmed assets");
    rt_reset();
    NGGraphicConfig config = {.width = 64, .height = 128, .layer = NG_GRAPHIC_LAYER_ENTITY};
    NGGraphic *g = NGGraphicCreate(&config);
    NGGraphicSetPosition(g, 40, 40);
    for (u8 i = 0; i < 6; i++) {
        const NGVisualAsset *now = (i & 1) ? asset : &NGVisualAsset_fighter;
        NGGraphicSetSource(g, now, now->palette);
        NGGraphicSetFrame(g, 5);
        rt_frames(2);
        rt_scan();
        RT_CHECK_EQ(rt_peak_load(), (i & 1) ? asset->shapes[5].columns : 4);
        if (!(i & 1))
            RT_CHECK_EQ(rt_graphic_tile_at(g, 72, 104).tile,
                        rt_asset_tile(&NGVisualAsset_fighter, 5, 2, 4));
    }
    NGGraphicDestroy(g);
}

static void test_cost(void) {
    NGActorHandle a[20];
    rt_case("cost of 20, whole and trimmed");
    for (u8 trimmed = 0; trimmed < 2; trimmed++) {
        rt_reset();
        for (u8 i = 0; i < 20; i++)
            a[i] = spawn(trimmed ? &NGVisualAsset_boxer : &NGVisualAsset_fighter, (s16)(i * 12), 40,
                         i);
        rt_frames(4);
        rt_scan();
        rt_print("  sprites on the busiest line: ");
        rt_print_int(rt_peak_load());
        rt_print("\n");
        NGEngineFrameStart();
        for (u8 i = 0; i < 20; i++) {
            NGActorMove(a[i], FIX(1), 0);
            NGActorSetFrame(a[i], (u16)(5 + i % 8));
        }
        RT_TIME("new frame for all", 0, NGEngineFrameEnd());
        NGWaitVBlank();
        RT_TIME("upload", 0, NGVramQFlush());
    }
}

int main(void) {
    NGEngineInit();
    test_frames();
    test_cost();
    rt_done();
}
