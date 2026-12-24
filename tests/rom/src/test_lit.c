/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* Things and floors in dynamic light: the colors in palette RAM, and the time it takes. */

#include "rt.h"

#define THINGS 8

static NGDynLightWorld world;
static NGDynLightMaterial stone;
static NGActorHandle actor[THINGS];
static NGLitHandle lit[THINGS];
static u8 palettes;

static NGColor shown(u8 palette, u8 index) {
    return *NGPalGetColorPtr(palette, index);
}

/* Is a palette what the light makes of the stone at a place? */
static u8 is_lit_at(u8 palette, s16 x, s16 y, u8 flip) {
    NGColor expect[NG_PAL_SIZE];
    NGDynLightComputePaletteFlipped(&world, &stone, x, y, flip, 0, expect);
    for (u8 i = 0; i < NG_PAL_SIZE; i++) {
        if (shown(palette, i) != expect[i])
            return 0;
    }
    return 1;
}

static void create_stone(void) {
    stone.bucket_count = 15;
    for (u8 i = 0; i < 15; i++)
        stone.buckets[i] = (NGDynLightBucket){(u8)(8 + i),          (u8)(20 - i),       16,
                                              (i & 1) ? 100 : -100, (i & 2) ? 40 : -40, 60};
}

static void create_things(void) {
    NGDynLightWorldInit(&world, 6, 6, 9);
    palettes = NGPalAlloc(THINGS);
    for (u8 i = 0; i < THINGS; i++) {
        actor[i] = NGActorCreate(&NGVisualAsset_ball);
        NGActorSetAnchor(actor[i], NG_ANCHOR_CENTER);
        NGActorAddToScene(actor[i], FIX(20 + i * 38), FIX(100), 10);
        NGActorSetPalette(actor[i], (u8)(palettes + i));
        lit[i] = NGLitCreate(&world, &stone, (u8)(palettes + i));
        NGLitFollow(lit[i], actor[i], 4, -8);
    }
}

static void test_follow(void) {
    rt_case("palettes follow the lights and the actors");
    create_things();
    NGDynLightSetPoint(&world, 0, 160, 60, 40, 31, 20, 10, 220);
    rt_frames(2);
    for (u8 i = 0; i < THINGS; i++)
        RT_CHECK(is_lit_at((u8)(palettes + i), (s16)(24 + i * 38), 92, 0));

    NGDynLightSetPoint(&world, 1, 60, 120, 40, 5, 10, 31, 150);
    NGActorSetPos(actor[2], FIX(200), FIX(130));
    NGActorSetHFlip(actor[3], 1);
    rt_frames(12);
    RT_CHECK(is_lit_at(palettes, 24, 92, 0));
    RT_CHECK(is_lit_at((u8)(palettes + 2), 204, 122, 0));
    RT_CHECK(is_lit_at((u8)(palettes + 3), 20 + 3 * 38 - 4, 92, 1));
    rt_frames(3);
    RT_CHECK(NGLitGetLines() < 18); /* Only looks. A palette in two lights is 23 lines */

    rt_case("what is far away gets no light, until it comes close");
    NGActorSetPos(actor[7], FIX(320 + 64 + 40), FIX(100));
    NGDynLightSetAmbient(&world, 7, 6, 9);
    rt_frames(12);
    RT_CHECK(is_lit_at(palettes, 24, 92, 0));
    RT_CHECK(!is_lit_at((u8)(palettes + 7), 428, 92, 0));
    NGActorSetPos(actor[7], FIX(320 + 64 + 20), FIX(100)); /* It is 32 pixels wide */
    rt_frames(12);
    RT_CHECK(is_lit_at((u8)(palettes + 7), 408, 92, 0));
    NGActorSetPos(actor[7], FIX(100), FIX(-64 - 40));
    NGDynLightSetAmbient(&world, 6, 6, 9);
    rt_frames(12);
    RT_CHECK(!is_lit_at((u8)(palettes + 7), 104, -112, 0));
    NGActorSetPos(actor[7], FIX(20 + 7 * 38), FIX(100));
    rt_frames(12);

    rt_case("a flash");
    static NGColor white[NG_PAL_SIZE] = {NG_COLOR_REFERENCE};
    for (u8 i = 1; i < NG_PAL_SIZE; i++)
        white[i] = NG_RGB(31, 31, 31);
    NGLitFlash(lit[0], white, 2);
    NGEngineFrameEnd();
    NGEngineFrameStart();
    RT_CHECK_EQ(shown(palettes, 5), NG_RGB(31, 31, 31));
    NGEngineFrameEnd();
    NGEngineFrameStart();
    RT_CHECK_EQ(shown(palettes, 5), NG_RGB(31, 31, 31));
    NGEngineFrameEnd();
    NGEngineFrameStart();
    RT_CHECK(is_lit_at(palettes, 24, 92, 0));
    NGEngineFrameEnd();

    rt_case("a light of the whole scene on top");
    NGLightingLayerHandle dusk = NGLightingPush(NG_LIGHTING_PRIORITY_AMBIENT);
    NGLightingSetBrightness(dusk, FIX(0.5));
    rt_frames(4);
    u8 before = NGColorGetRed(shown(palettes, 9));
    NGDynLightSetAmbient(&world, 31, 31, 31);
    rt_frames(12);
    RT_CHECK(NGColorGetRed(shown(palettes, 9)) > before);
    RT_CHECK(!is_lit_at(palettes, 24, 92, 0));
    NGLightingPop(dusk);
    rt_frames(4);
    RT_CHECK(is_lit_at(palettes, 24, 92, 0));
}

static u16 line(void) {
    return NGSystemGetRasterLine() & 0x1FF;
}

static u16 old_sum[THINGS];

/* Frames of a game that takes this many lines of each, with lights that change all the time.
 * Returns how many palettes changed */
static u16 play(u16 frames, u16 lines) {
    u16 changed = 0;
    for (u16 f = 0; f < frames; f++) {
        NGEngineFrameStart();
        u16 start = line(), passed;
        NGDynLightSetPoint(&world, 0, (s16)(40 + (f * 5) % 240), 60, 40, 31, 20, 10, 220);
        for (u8 i = 0; i < THINGS; i++) {
            u16 sum = 0;
            for (u8 c = 1; c < NG_PAL_SIZE; c++)
                sum = (u16)(sum * 3 + shown((u8)(palettes + i), c));
            if (sum != old_sum[i]) {
                old_sum[i] = sum;
                changed++;
            }
        }
        do {
            passed = (u16)(line() + 264 - start);
            while (passed >= 264)
                passed = (u16)(passed - 264);
        } while (passed < lines);
        NGEngineFrameEnd();
    }
    return changed;
}

static void test_time(void) {
    rt_case("light takes the time that is left");
    NGDynLightSetAmbient(&world, 6, 6, 9);
    rt_frames(20);
    play(10, 100);
    u32 late = NGGetLagCount();
    u16 lazy = play(40, 40);
    RT_CHECK_EQ(NGGetLagCount() - late, 0);
    u16 busy = play(40, 150);
    RT_CHECK_EQ(NGGetLagCount() - late, 0);
    rt_print("palettes per 40 frames, idle game: ");
    rt_print_int(lazy);
    rt_print(", busy game: ");
    rt_print_int(busy);
    rt_print("\n");
    RT_CHECK(lazy > busy && busy >= 30);
    RT_CHECK(NGLitGetLines() > 10);

    /* All of it: at least what the budget guarantees */
    NGLitSetBudget(24, 160);
    u16 full = play(40, 240);
    RT_CHECK(full >= 20);
}

static void test_floor(void) {
    rt_case("a tilemap as a floor");
    rt_reset();
    RT_CHECK(!NGLitGetLines());
    static const NGColor pavement[NG_PAL_SIZE] = {NG_COLOR_REFERENCE, NG_RGB(31, 31, 31),
                                                  NG_RGB(20, 10, 5)};
    const u8 zones = 24;
    u8 base = NGPalAlloc((u8)(zones * 2));
    RT_CHECK(base != 0);
    NGTilemapHandle map = NGTilemapCreate(&NGTilemapAsset_level_a);
    NGTilemapSetZonePalettes(map, base, zones, 1);
    NGTilemapSetZoneSplit(map, 5);
    NGTilemapAddToScene(map, 0, 0, 5);
    NGDynLightWorldInit(&world, 4, 4, 6);
    NGDynLightSetPoint(&world, 0, 120, 60, 40, 24, 16, 8, 200);
    NGLitHandle floor = NGLitCreateFloor(&world, map, pavement, 40, 160);
    NGCameraSetPos(FIX(4), 0);
    rt_frames(2);
    u16 wrong = 0, bright = 0;
    for (s16 round = 0; round < 40; round++) {
        /* The camera moves on, and now and then the light */
        NGCameraSetPos(FIX(4 + round * 9), 0);
        if ((round & 7) == 0) {
            NGDynLightSetPoint(&world, 0, (s16)(120 + round * 10), 60, 40, 24, 16, 8, 200);
            rt_frames(10);
        }
        rt_frames(2);
        for (s16 column = (s16)((4 + round * 9) >> 4); column <= (4 + round * 9 + 319) >> 4;
             column++) {
            for (u8 row = 0; row < 2; row++) {
                u16 level = NGDynLightLevelAt(&world, (s16)(column * 16 + 8), row ? 160 : 40);
                u8 palette = (u8)(base + column % zones + (row ? zones : 0));
                NGColor c = shown(palette, 1);
                u8 r = (u8)((31 * (level >> 10)) >> 5);
                if (NGColorGetRed(c) != r)
                    wrong++;
                if (r > 15)
                    bright++;
            }
        }
    }
    RT_CHECK_EQ(wrong, 0);
    RT_CHECK(bright > 100);
    NGLitDestroy(floor);
}

static void test_speed(void) {
    rt_case("speed");
    NGColor pal[NG_PAL_SIZE];
    u16 level = 0;
    for (u8 i = 0; i < 4; i++)
        NGDynLightSetPoint(&world, i, (s16)(90 + i * 20), 60, 40, 24, 16, 8, 200);
    NGDynLightLevelAt(&world, 100, 100);
    u16 row[22];
    RT_TIME("22 flat places, four lights", 33000, NGDynLightLevelRow(&world, 0, 100, 16, 22, row));
    NGDynLightPrepped flat;
    NGDynLightPrepMaterial(&stone, &flat);
    level = NGDynLightLevelAt(&world, 100, 100);
    RT_TIME("a palette for one", 2500, NGDynLightComputeLevel(&flat, level, pal));
    for (u8 i = 1; i < 4; i++)
        NGDynLightSetEnabled(&world, i, 0);
    NGDynLightLevelAt(&world, 100, 100);
    RT_TIME("22 flat places, one light", 12000, NGDynLightLevelRow(&world, 0, 100, 16, 22, row));
    RT_CHECK(level);

    /* The frame with things that have nothing to do, against one without them */
    rt_reset();
    create_things();
    rt_frames(4);
    NGEngineFrameStart();
    /* Each is looked at in every second round. A frame may begin in the middle of one, so it
     * looks at four or five of the eight, and the limit is for five. */
    RT_TIME("a frame with 8 things in the same light", 42000, NGEngineFrameEnd());
    for (u8 i = 0; i < THINGS; i++)
        NGLitDestroy(lit[i]);
    rt_frames(2);
    NGEngineFrameStart();
    RT_TIME("a frame without", 0, NGEngineFrameEnd());
}

int main(void) {
    NGEngineInit();
    create_stone();
    test_follow();
    test_time();
    test_floor();
    test_speed();
    rt_done();
}
