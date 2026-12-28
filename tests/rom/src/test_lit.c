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

/* The fast way for things without a shine has to say the same as the one that is written in C. There
 * a shine of 1 is too weak to show */
static void test_many_lights(void) {
    static const NGDynLightBeams beam = {.width = 512,
                                         .edge = 14,
                                         .top = 0,
                                         .bottom = 224,
                                         .r = 31,
                                         .g = 20,
                                         .b = 6,
                                         .from_x = -30,
                                         .from_y = -60,
                                         .from_z = 70};
    rt_case("lights that add up to more than white");
    NGDynLightMaterial fast = {.bucket_count = 15};
    for (u8 i = 0; i < 15; i++)
        fast.buckets[i] =
            (NGDynLightBucket){(u8)(3 + i * 2),   (u8)(31 - i * 2),  (u8)(16 + i),
                               (s8)(i * 14 - 98), (s8)(i * 6 - 102), (s8)(110 - i * 5)};
    NGDynLightMaterial plain = fast;
    plain.specular = 1;
    NGDynLightPrepped prepped;
    NGDynLightPrepMaterial(&fast, &prepped);
    NGDynLightWorldInit(&world, 11, 7, 16);
    for (u8 lights = 0; lights < 5; lights++) {
        if (lights)
            NGDynLightSetPoint(&world, lights, (s16)(100 + lights * 20), 60, 70, 31, 24, 28, 300);
        for (u8 beams = 0; beams < 2; beams++) {
            NGDynLightSetBeams(&world, beams ? &beam : NULL);
            NGColor expect[NG_PAL_SIZE], got[NG_PAL_SIZE], also[NG_PAL_SIZE];
            NGDynLightComputePaletteFlipped(&world, &plain, 140, 110, 0, 0, expect);
            NGDynLightComputePaletteFlipped(&world, &fast, 140, 110, 0, 0, got);
            NGDynLightComputePreppedFlipped(&world, &prepped, 140, 110, 0, 0, also);
            for (u8 i = 1; i < NG_PAL_SIZE; i++) {
                RT_CHECK_EQ(got[i], expect[i]);
                RT_CHECK_EQ(also[i], expect[i]);
            }
        }
    }
    NGDynLightSetBeams(&world, NULL);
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

/* All places of the wall that show have the colors that their light makes of them */
static u16 wrong_places_of(const NGVisualAsset *asset, u8 repeats, NGDynLightWorld *lights,
                           s16 camera, s16 at_x, s16 at_y) {
    const NGPictureZones *zones = asset->zones;
    u8 columns = (u8)asset->width_tiles;
    u16 wrong = 0;
    s16 top = at_y;
    for (u8 band = 0; band < zones->bands; band++) {
        s16 y = (s16)(top + zones->rows[band] * 8);
        top = (s16)(top + zones->rows[band] * 16);
        for (s16 column = (s16)((camera - at_x) >> 4); column <= (camera - at_x + 319) >> 4;
             column++) {
            if (!repeats && (column < 0 || column >= columns))
                continue;
            s16 at = (s16)((column + columns * 8) % columns);
            u16 level = NGDynLightLevelAt(lights, (s16)(at_x + column * 16 + 8), y);
            NGColor expect[NG_PAL_SIZE];
            _NGDynLightShadePlace(zones->colors[band * columns + at], level, expect);
            for (u8 i = 1; i < NG_PAL_SIZE; i++) {
                if (shown((u8)(zones->palette + band * zones->zones + at % zones->zones), i) !=
                    expect[i]) {
                    wrong++;
                    break;
                }
            }
        }
    }
    return wrong;
}

static u16 wrong_places(NGDynLightWorld *lights, s16 camera, s16 at_x, s16 at_y) {
    return wrong_places_of(&NGVisualAsset_wall, 0, lights, camera, at_x, at_y);
}

static void test_picture(void) {
    rt_case("a picture, place by place");
    rt_reset();
    NGLevelLoad(NGLEVEL_CELLAR);
    static NGDynLightWorld cellar;
    NGDynLightWorldInit(&cellar, 6, 6, 9);
    NGDynLightSetPoint(&cellar, 0, 200, 60, 40, 24, 18, 10, 180);
    NGParallaxHandle wall = NGParallaxCreate(&NGVisualAsset_wall, 0, 0, FIX(0.5), 0);
    RT_CHECK_EQ(NGLitCreatePicture(&cellar, wall), NG_LIT_INVALID); /* Not in the scene */
    NGParallaxAddToScene(wall, 40, 16, 2);
    NGLitHandle light = NGLitCreatePicture(&cellar, wall);
    RT_CHECK(light != NG_LIT_INVALID);
    rt_frames(8);
    RT_CHECK_EQ(wrong_places(&cellar, 0, 40, 16), 0);

    /* The camera moves at a different speed, and what enters is right at once */
    u16 wrong = 0;
    for (s16 x = 0; x < 320; x = (s16)(x + 6)) {
        NGCameraSetPos(FIX(x), 0);
        rt_frames(2);
        wrong = (u16)(wrong + wrong_places(&cellar, x >> 1, 40, 16));
    }
    RT_CHECK_EQ(wrong, 0);
    for (s16 x = 300; x > 0; x = (s16)(x - 14)) {
        NGCameraSetPos(FIX(x), 0);
        rt_frames(2);
        wrong = (u16)(wrong + wrong_places(&cellar, x >> 1, 40, 16));
    }
    RT_CHECK_EQ(wrong, 0);
    NGCameraSetPos(0, 0);
    rt_frames(3);

    rt_case("beams pass over it");
    static const NGDynLightBeams lamps = {
        .every = 120, .width = 50, .edge = 15, .lean = 6, .bottom = 512, .r = 20, .g = 14, .b = 6};
    NGDynLightSetBeams(&cellar, &lamps);
    rt_frames(8);
    RT_CHECK_EQ(wrong_places(&cellar, 0, 40, 16), 0);
    RT_CHECK_EQ(NGDynLightBeamAt(&cellar, 25 + 6 * 2, 32), 64);
    RT_CHECK_EQ(NGDynLightBeamAt(&cellar, 25 + 6 * 2 - 120, 32), 64);
    RT_CHECK_EQ(NGDynLightBeamAt(&cellar, 80, 32), 0);
    rt_frames(2);
    u32 late = NGGetLagCount();
    u16 lines = 0, most = 0;
    for (s16 x = 0; x > -400; x = (s16)(x - 8)) {
        NGDynLightMoveBeams(&cellar, x);
        rt_frames(1);
        most = (u16)NG_MAX(most, NGLitGetLines());
        lines = (u16)(lines + NGLitGetLines());
    }
    rt_print("lines for beams that move 8 pixels in each frame: ");
    rt_print_int(lines / 50);
    rt_print(", at most ");
    rt_print_int(most);
    rt_print("\n");
    RT_CHECK_EQ(NGGetLagCount() - late, 0);
    rt_frames(8);
    RT_CHECK_EQ(wrong_places(&cellar, 0, 40, 16), 0);
    NGDynLightSetBeams(&cellar, NULL);
    rt_frames(8);
    RT_CHECK_EQ(wrong_places(&cellar, 0, 40, 16), 0);

    rt_case("what changes in a row");
    static NGDynLightWorld row;
    NGDynLightWorldInit(&row, 0, 0, 0);
    u16 wrong_steps = 0;
    for (u16 i = 0; i < 240; i++) {
        NGDynLightBeams b = {.every = (u16)((i & 3) ? 40 + i * 2 : 0),
                             .width = (u16)(1 + i % 50),
                             .edge = (u8)(i % 19),
                             .lean = (s8)(i % 9 - 4),
                             .x = (s16)(i * 7 - 500),
                             .bottom = 300,
                             .r = 31};
        NGDynLightSetBeams(&row, i % 11 ? &b : NULL);
        u8 size = (u8)(20 + i % 13), first = (u8)(i % size), count = (u8)(size - (i & 3));
        s16 step = (s16)((i & 4) ? 16 : 8 + i % 60), x = (s16)(i * 5 - 700), y = (s16)(i & 0x7F);
        u8 steps[33], changed[33];
        for (u8 k = 0; k < size; k++) {
            steps[k] = (u8)(NGRandRange(0, 4));
            changed[k] = steps[k];
        }
        _NGBeamChange changes[33];
        u8 n = _NGDynLightBeamChanges(&row, x, y, step, count, steps, first, size, changes);
        for (u8 k = 0; k < n; k++) {
            u8 *at = &changed[(changes[k].at + first) % size];
            wrong_steps += *at == changes[k].step || changes[k].at >= count;
            *at = changes[k].step;
        }
        for (u8 k = 0; k < count; k++)
            wrong_steps +=
                changed[(k + first) % size] << 4 != NGDynLightBeamAt(&row, (s16)(x + k * step), y);
    }
    RT_CHECK_EQ(wrong_steps, 0);

    rt_case("beams pass a thing");
    static const NGDynLightBeams window = {.x = 100,
                                           .width = 60,
                                           .edge = 15,
                                           .bottom = 512,
                                           .r = 31,
                                           .g = 31,
                                           .b = 31,
                                           .from_x = 60,
                                           .from_z = 60};
    NGDynLightWorldInit(&world, 3, 3, 5);
    palettes = NGPalAlloc(1);
    NGLitHandle rock = NGLitCreate(&world, &stone, palettes);
    NGLitSetPos(rock, 30, 100);
    rt_frames(3);
    u8 dark = NGColorGetRed(shown(palettes, 14));
    NGDynLightSetBeams(&world, &window);
    rt_frames(4);
    RT_CHECK_EQ(NGColorGetRed(shown(palettes, 14)), dark);
    NGDynLightMoveBeams(&world, 0);
    rt_frames(4);
    RT_CHECK(NGColorGetRed(shown(palettes, 14)) > dark + 6);
    RT_CHECK(is_lit_at(palettes, 30, 100, 0));
    rt_frames(4);
    RT_CHECK(NGLitGetLines() < 12); /* Nothing moves, so nothing is lit */
    NGDynLightSetBeams(&world, NULL);
    NGLitDestroy(light);
    NGLitDestroy(rock);

    rt_case("a picture that repeats, also to the left");
    NGParallaxDestroy(wall);
    NGParallaxHandle quay =
        NGParallaxCreate(&NGVisualAsset_quay, NG_PARALLAX_WIDTH_INFINITE, 0, FIX_ONE, FIX_ONE);
    NGParallaxAddToScene(quay, 0, 100, 2);
    light = NGLitCreatePicture(&cellar, quay);
    wrong = 0;
    for (s16 x = 30; x > -800; x = (s16)(x - 13)) {
        NGCameraSetPos(FIX(x), 0);
        rt_frames(2);
        wrong = (u16)(wrong + wrong_places_of(&NGVisualAsset_quay, 1, &cellar, x, 0, 100));
    }
    RT_CHECK_EQ(wrong, 0);
    NGLitDestroy(light);
    NGCameraSetPos(0, 0);
}

/* Late frames of these. The checks between them take longer than a frame */
static u16 late_in(u16 frames) {
    rt_frames(1);
    u32 before = NGGetLagCount();
    rt_frames(frames);
    return (u16)(NGGetLagCount() - before);
}

/* Reads the bank that shows, so this sees what is on the screen */
static void test_switch(void) {
    rt_case("lamps go out in one picture");
    rt_reset();
    NGLevelLoad(NGLEVEL_CELLAR);
    static NGDynLightWorld lamps, dark;
    NGDynLightWorldInit(&lamps, 6, 6, 9);
    NGDynLightSetPoint(&lamps, 0, 200, 60, 40, 24, 18, 10, 180);
    NGDynLightWorldInit(&dark, 2, 2, 5);
    NGDynLightSetPoint(&dark, 1, 40, 60, 40, 4, 10, 12, 120);
    NGParallaxHandle wall = NGParallaxCreate(&NGVisualAsset_wall, 0, 0, FIX(0.5), 0);
    NGParallaxAddToScene(wall, 40, 16, 2);
    NGLitCreatePicture(&lamps, wall);
    palettes = NGPalAlloc(THINGS);
    for (u8 i = 0; i < THINGS; i++)
        NGLitSetPos(NGLitCreate(&lamps, &stone, (u8)(palettes + i)), (s16)(20 + i * 38), 90);
    u8 plain = NGPalAlloc(1);
    NGPalSetColor(plain, 1, NG_RGB(3, 14, 20));
    rt_frames(8);
    NGLitLightAll();
    RT_CHECK_EQ(wrong_places(&lamps, 0, 40, 16), 0);
    /* lighting.h looks after what is on the screen, and shows it in its own way */
    RT_CHECK(_NGPalIsShadowed(NGVisualAsset_wall.zones->palette));

    static const NGDynLightBeams pass = {
        .every = 256, .width = 90, .edge = 15, .lean = 4, .bottom = 512, .r = 18, .g = 11, .b = 3};
    u16 late = 0;
    for (u8 round = 0; round < 4; round++) {
        const NGDynLightWorld old = lamps;
        if (round & 1)
            NGDynLightSetBeams(&lamps, &pass);
        NGLitPrepare(&lamps, &dark);
        u16 wait = 0;
        rt_frames(1);
        u32 before = NGGetLagCount();
        for (; wait < 200 && (wait < 100 || !NGLitSwitch()); wait++) {
            /* The old light goes on until then, and nothing of it may stay */
            if (round & 1)
                NGDynLightMoveBeams(&lamps, (s16)(-wait * 8));
            else
                NGDynLightSetPoint(&lamps, 2, 160, 60, 40, (u8)(wait & 15), 9, 9, 200);
            rt_frames(1);
            /* Colors that change on the way count in both banks */
            NGPalSetColor(plain, 2, (NGColor)(wait + 1));
            NGPalQueueColor(plain, 3, (NGColor)(wait + 1));
        }
        late = (u16)(late + NGGetLagCount() - before);
        RT_CHECK(wait < 200);
        rt_frames(1); /* Uploads it */
        RT_CHECK_EQ(wrong_places(&lamps, 0, 40, 16), 0);
        world = dark;
        for (u8 i = 0; i < THINGS; i++)
            RT_CHECK(is_lit_at((u8)(palettes + i), (s16)(20 + i * 38), 90, 0));
        RT_CHECK_EQ(shown(plain, 1), NG_RGB(3, 14, 20));
        RT_CHECK_EQ(shown(plain, 2), wait);
        RT_CHECK_EQ(shown(plain, 3), wait);
        dark = old;
        late = (u16)(late + late_in(round & 1 ? 2 : 40)); /* Also before the copies are back */
        RT_CHECK_EQ(wrong_places(&lamps, 0, 40, 16), 0);
        RT_CHECK_EQ(shown(plain, 3), wait);
    }
    RT_CHECK_EQ(late, 0);

    rt_case("a scene that ends on the way");
    NGLitPrepare(&lamps, &dark);
    rt_frames(4);
    rt_reset();
    RT_CHECK_EQ(NGLitSwitch(), 0);
    RT_CHECK_EQ(shown(plain, 1), NG_RGB(3, 14, 20));
    NGPalSetBank(0);
    RT_CHECK_EQ(shown(plain, 1), NG_RGB(3, 14, 20));
}

/* Colors for the switch may still be in the queue then */
static void test_no_switch(void) {
    rt_case("a scene that ends just before");
    static NGDynLightWorld dark;
    NGDynLightWorldInit(&dark, 1, 1, 2);
    u16 waited = 0;
    for (u8 frames = 20; frames < 32; frames++) {
        rt_reset();
        create_things();
        NGLitLightAll();
        rt_frames(2);
        NGLitPrepare(&world, &dark);
        rt_frames(frames);
        waited = (u16)(waited + (ng_pal_banks == NG_PAL_READY));
        rt_reset();
        RT_CHECK_EQ(ng_pal_banks, NG_PAL_ONE_BANK);
        for (u8 i = 0; i < THINGS; i++)
            RT_CHECK(is_lit_at((u8)(palettes + i), (s16)(24 + i * 38), 92, 0));
        NGPalFree(palettes, THINGS);
    }
    RT_CHECK(waited > 1);
}

static void test_speed(void) {
    rt_case("speed");
    NGColor pal[NG_PAL_SIZE];
    u16 level = 0;
    for (u8 i = 0; i < 4; i++)
        NGDynLightSetPoint(&world, i, (s16)(90 + i * 20), 60, 40, 24, 16, 8, 200);
    NGDynLightLevelAt(&world, 100, 100);
    u16 row[22];
    rt_frames(1); /* The next VBlank is far away */
    RT_TIME("22 flat places, four lights", 33000, NGDynLightLevelRow(&world, 0, 100, 16, 22, row));
    NGDynLightPrepped flat;
    NGDynLightPrepMaterial(&stone, &flat);
    level = NGDynLightLevelAt(&world, 100, 100);
    RT_TIME("a palette for one", 2500, NGDynLightComputeLevel(&flat, level, pal));
    RT_TIME("a place of a picture", 1700,
            _NGDynLightShadePlace(NGVisualAsset_wall.zones->colors[0], level, pal));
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
    test_many_lights();
    test_follow();
    test_time();
    test_floor();
    test_picture();
    test_switch();
    test_no_switch();
    test_speed();
    rt_done();
}
