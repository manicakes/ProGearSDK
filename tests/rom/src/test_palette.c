/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* Palettes, lighting layers and pre-baked presets, checked in palette RAM. */

#include "rt.h"

#define WHITE NG_RGB(31, 31, 31)
#define GRAY  NG_RGB(16, 16, 16)
#define DIM   NG_RGB(8, 8, 8)

static NGColor shown(u8 palette, u8 index) {
    return *NGPalGetColorPtr(palette, index);
}

static void fill(u8 palette, NGColor color) {
    NGColor colors[NG_PAL_SIZE];
    colors[0] = NG_COLOR_REFERENCE;
    for (u8 i = 1; i < NG_PAL_SIZE; i++)
        colors[i] = color;
    NGPalQueueSet(palette, colors);
}

/* Puts something with this palette on screen */
static NGGraphic *use(u8 palette) {
    NGGraphicConfig config = {.width = 16,
                              .height = 16,
                              .tile_mode = NG_GRAPHIC_TILE_REPEAT,
                              .layer = NG_GRAPHIC_LAYER_ENTITY};
    NGGraphic *g = NGGraphicCreate(&config);
    NGGraphicSetSourceRaw(g, 256, 16, 16, palette);
    return g;
}

static void test_queue(void) {
    rt_case("a direct write wins over an older queued one");
    fill(200, GRAY);
    NGPalFlushVBlank();
    fill(200, WHITE);
    NGPalSetColor(200, 3, DIM);
    RT_CHECK_EQ(NGPalGetColor(200, 3), DIM);
    RT_CHECK_EQ(NGPalGetColor(200, 4), WHITE);
    NGPalFlushVBlank();
    RT_CHECK_EQ(shown(200, 3), DIM);
    RT_CHECK_EQ(shown(200, 4), WHITE);

    rt_case("queueing one color leaves the others alone");
    NGPalQueueColor(200, 5, GRAY);
    *NGPalGetColorPtr(200, 6) = DIM;
    RT_CHECK_EQ(NGPalGetColor(200, 5), GRAY);
    RT_CHECK_EQ(NGPalGetColor(200, 4), WHITE);
    RT_CHECK_EQ(shown(200, 5), WHITE);
    NGPalFlushVBlank();
    RT_CHECK_EQ(shown(200, 5), GRAY);
    RT_CHECK_EQ(shown(200, 6), DIM);

    rt_case("copies and backups see queued colors");
    NGPalQueueColor(200, 7, GRAY);
    NGPalCopy(201, 200);
    RT_CHECK_EQ(shown(201, 7), GRAY);
    RT_CHECK_EQ(shown(201, 5), GRAY);
    NGPalQueueClear();
    RT_CHECK_EQ(NGPalGetColor(200, 7), WHITE);

    rt_case("fades arrive at the color");
    NGPalFadeToColor(200, NG_COLOR_BLACK, 31);
    RT_CHECK_EQ(shown(200, 4), NG_COLOR_BLACK);
    NGPalGradient(200, 1, 15, NG_COLOR_BLACK, WHITE);
    RT_CHECK_EQ(shown(200, 1), NG_COLOR_BLACK);
    RT_CHECK_EQ(shown(200, 15), WHITE);
}

static void test_layers(void) {
    rt_case("lighting changes what is shown, not the colors");
    rt_reset();
    fill(20, GRAY);
    fill(21, GRAY);
    use(20);
    rt_frames(3);
    NGLightingLayerHandle night = NGLightingPush(NG_LIGHTING_PRIORITY_AMBIENT);
    NGLightingSetBrightness(night, FIX(0.5));
    rt_frames(2);
    RT_CHECK_EQ(shown(20, 1), DIM);
    RT_CHECK_EQ(NGPalGetColor(20, 1), GRAY);
    RT_CHECK_EQ(shown(20, 0), NG_COLOR_REFERENCE);
    RT_CHECK_EQ(shown(21, 1), GRAY);

    rt_case("something that appears later is lit from the start");
    use(21);
    fill(22, GRAY);
    use(22);
    rt_frames(2);
    RT_CHECK_EQ(shown(21, 1), DIM);
    RT_CHECK_EQ(shown(22, 1), DIM);

    rt_case("particles, too");
    fill(23, GRAY);
    for (u8 i = 0; i < 4; i++) {
        NGSpriteBatchPush(50, 50, 0x01000000u, 23);
        rt_frames(1);
    }
    RT_CHECK_EQ(shown(23, 1), DIM);

    rt_case("colors set while lit");
    fill(20, WHITE);
    NGPalSetColor(20, 2, NG_RGB(0, 20, 0));
    rt_frames(2);
    RT_CHECK_EQ(shown(20, 1), NG_RGB(15, 15, 15));
    RT_CHECK_EQ(shown(20, 2), NG_RGB(0, 10, 0));
    NGLightingPop(night);
    rt_frames(2);
    RT_CHECK_EQ(shown(20, 1), WHITE);
    RT_CHECK_EQ(shown(20, 2), NG_RGB(0, 20, 0));
    RT_CHECK_EQ(shown(21, 1), GRAY);

    rt_case("flashes add, end and leave nothing behind");
    fill(20, GRAY);
    night = NGLightingPush(NG_LIGHTING_PRIORITY_AMBIENT);
    NGLightingSetBrightness(night, FIX(0.5));
    rt_frames(1);
    NGLightingLayerHandle flash = NGLightingPush(NG_LIGHTING_PRIORITY_TRANSIENT);
    NGLightingSetBlendMode(flash, NG_LIGHTING_BLEND_ADDITIVE);
    NGLightingSetBrightness(flash, FIX(1.25));
    NGLightingSetTint(flash, 4, 0, 0);
    NGLightingSetDuration(flash, 5);
    rt_frames(3);
    RT_CHECK_EQ(shown(20, 1), NG_RGB(16, 12, 12)); /* 16 * (0.5 + 0.25), +4 red */
    rt_frames(5);
    RT_CHECK_EQ(NGLightingLayerActive(flash), 0);
    RT_CHECK_EQ(shown(20, 1), DIM);

    rt_case("no color");
    fill(20, NG_RGB(31, 0, 0));
    NGLightingSetSaturation(night, 0);
    NGLightingSetBrightness(night, FIX_ONE);
    rt_frames(2);
    RT_CHECK_EQ(shown(20, 1), NG_RGB(9, 9, 9));

    rt_case("excluded palettes");
    NGLightingSetSaturation(night, FIX_ONE);
    NGLightingSetBrightness(night, FIX(0.5));
    fill(20, GRAY);
    rt_frames(2);
    NGLightingExcludePalette(21);
    rt_frames(2);
    RT_CHECK_EQ(shown(20, 1), DIM);
    RT_CHECK_EQ(shown(21, 1), GRAY);
    NGLightingIncludePalette(21);
    rt_frames(3);
    RT_CHECK_EQ(shown(21, 1), DIM);

    rt_case("a fade ends exactly where it should");
    NGLightingFadeBrightness(night, FIX_ONE, 7);
    NGLightingFadeTint(night, -3, 0, 2, 11);
    rt_frames(6);
    RT_CHECK(NGLightingIsAnimating());
    rt_frames(8);
    RT_CHECK(!NGLightingIsAnimating());
    RT_CHECK_EQ(shown(20, 1), NG_RGB(13, 16, 18));
    NGLightingReset();
    rt_frames(2);
    RT_CHECK_EQ(shown(20, 1), GRAY);
}

/* A preset with three steps for palettes 20 and 21 */
static NGColor baked[2][3][NG_PAL_SIZE];

static void apply_step(u8 preset, u8 step) {
    (void)preset;
    NGLightingApplyPalette(20, baked[0][step]);
    NGLightingApplyPalette(21, baked[1][step]);
}

static const NGLightingPresetInfo *preset_info(u8 preset) {
    static const NGLightingPresetInfo info = {"night", 2, 2};
    return preset == 0 ? &info : NULL;
}

static void test_presets(void) {
    rt_case("presets fade in the time given");
    rt_reset();
    for (u8 p = 0; p < 2; p++) {
        for (u8 step = 0; step < 3; step++) {
            for (u8 i = 0; i < NG_PAL_SIZE; i++)
                baked[p][step][i] = NG_RGB(16 - step * 4, 16 - step * 4, 16);
        }
    }
    fill(20, GRAY);
    fill(21, GRAY);
    fill(22, GRAY);
    use(20);
    use(22);
    rt_frames(3);
    NGLightingRegisterPrebaked(apply_step, preset_info);
    NGLightingLayerHandle night = NGLightingPushPreset(0, 20);
    RT_CHECK(night != NG_LIGHTING_INVALID);
    rt_frames(8);
    RT_CHECK_EQ(shown(20, 1), NG_RGB(16, 16, 16));
    rt_frames(5);
    RT_CHECK_EQ(shown(20, 1), NG_RGB(12, 12, 16));
    rt_frames(10);
    RT_CHECK(!NGLightingIsPrebakedFading());
    RT_CHECK_EQ(shown(20, 1), NG_RGB(8, 8, 16));
    RT_CHECK_EQ(shown(21, 1), NG_RGB(8, 8, 16));
    RT_CHECK_EQ(shown(22, 1), GRAY);

    rt_case("layers on top of a preset do not add up");
    NGLightingLayerHandle dim = NGLightingPush(NG_LIGHTING_PRIORITY_OVERLAY);
    NGLightingSetBrightness(dim, FIX(0.5));
    rt_frames(2);
    for (u8 i = 0; i < 4; i++) {
        NGLightingSetTint(dim, (s8)(i & 1), 0, 0);
        rt_frames(1);
    }
    NGLightingSetTint(dim, 0, 0, 0);
    rt_frames(2);
    RT_CHECK_EQ(shown(20, 1), NG_RGB(4, 4, 8));
    RT_CHECK_EQ(shown(22, 1), DIM);

    rt_case("a neutral layer shows the preset again");
    NGLightingSetBrightness(dim, FIX_ONE);
    rt_frames(2);
    RT_CHECK_EQ(shown(20, 1), NG_RGB(8, 8, 16));
    RT_CHECK_EQ(shown(22, 1), GRAY);

    rt_case("palettes of lighting zones");
    NGGraphic *zoned = use(30);
    for (u8 p = 30; p < 74; p++)
        fill(p, GRAY);
    NGGraphicSetZonePalettes(zoned, 30, 22, 1);
    NGGraphicSetZoneSplitRow(zoned, 7);
    NGLightingSetBrightness(dim, FIX(0.5));
    rt_frames(4);
    u8 lit = 0;
    for (u8 p = 30; p < 74; p++)
        lit = (u8)(lit + (shown(p, 9) == DIM));
    RT_CHECK_EQ(lit, 44);
    NGLightingSetBrightness(dim, FIX_ONE);

    rt_case("something new joins the preset");
    use(21);
    NGLightingExcludePalette(20);
    rt_frames(2);
    RT_CHECK_EQ(shown(20, 1), GRAY);
    NGLightingIncludePalette(20);
    rt_frames(3);
    RT_CHECK_EQ(shown(20, 1), NG_RGB(8, 8, 16));

    rt_case("popping restores the colors");
    NGLightingPopPreset(night, 10);
    rt_frames(14);
    RT_CHECK_EQ(NGLightingGetActivePreset(), 0xFF);
    RT_CHECK_EQ(shown(20, 1), GRAY);
    RT_CHECK_EQ(shown(21, 1), GRAY);
    NGLightingPop(dim);
}

static void test_many(void) {
    rt_case("more palettes than fit");
    rt_reset();
    for (u8 p = 0; p < 60; p++) {
        fill((u8)(30 + p), GRAY);
        rt_frames((p & 7) == 7);
    }
    NGGraphic *g[60];
    for (u8 p = 0; p < 60; p++)
        g[p] = use((u8)(30 + p));
    rt_frames(6);
    NGLightingLayerHandle night = NGLightingPush(NG_LIGHTING_PRIORITY_AMBIENT);
    NGLightingSetBrightness(night, FIX(0.5));
    RT_TIME("60 palettes dimmed", 230000, NGLightingUpdate());
    RT_TIME("60 palettes to palette RAM", 25000, NGPalFlushVBlank());
    rt_frames(1);
    u8 lit = 0;
    for (u8 p = 0; p < 60; p++)
        lit = (u8)(lit + (shown((u8)(30 + p), 9) == DIM));
    RT_CHECK_EQ(lit, 60);
    NGLightingSetSaturation(night, FIX(0.5));
    RT_TIME("60 palettes less colorful", 800000, NGLightingUpdate());
    NGLightingSetSaturation(night, FIX_ONE);
    rt_frames(2);
    NGLightingFadeBrightness(night, FIX(0.4), 4);
    RT_TIME("one frame of a fade", 79000, NGLightingUpdate());
    NGLightingSetBrightness(night, FIX(0.5));
    rt_frames(3);

    /* other palettes come into use, unused ones make room */
    for (u8 p = 0; p < 60; p++)
        NGGraphicDestroy(g[p]);
    for (u8 p = 0; p < 20; p++) {
        fill((u8)(120 + p), GRAY);
        use((u8)(120 + p));
    }
    rt_frames(3);
    lit = 0;
    for (u8 p = 0; p < 20; p++)
        lit = (u8)(lit + (shown((u8)(120 + p), 9) == DIM));
    RT_CHECK_EQ(lit, 20);

    rt_case("changing colors without lighting on them");
    NGLightingReset();
    rt_frames(3);
    for (u8 p = 0; p < 20; p++)
        fill((u8)(120 + p), WHITE);
    RT_TIME("20 palettes change", 13000, NGLightingUpdate());
    rt_frames(2);
    RT_CHECK_EQ(shown(130, 5), WHITE);

    rt_case("nothing to do costs nothing");
    RT_TIME("idle", 3000, NGLightingUpdate());
}

/* Games with many palettes and no light on them must not pay for it */
static void test_waiting(void) {
    rt_case("more palettes than fit, before there is light");
    rt_reset();
    for (u8 p = 0; p < 90; p++) {
        fill((u8)(20 + p), GRAY);
        rt_frames((p & 7) == 7);
    }
    NGGraphic *g = use(20);
    for (u8 p = 1; p < 90; p++) {
        NGGraphicSetSourceRaw(g, 256, 16, 16, (u8)(20 + p));
        rt_frames(1);
    }
    /* All have been on screen, and these three are now */
    NGGraphicSetSourceRaw(g, 256, 16, 16, 24);
    use(105);
    rt_frames(3);
    use(107);
    RT_TIME("one more palette", 3000, NGLightingUpdate());
    rt_frames(1);
    NGLightingLayerHandle night = NGLightingPush(NG_LIGHTING_PRIORITY_AMBIENT);
    NGLightingSetBrightness(night, FIX(0.5));
    rt_frames(3);
    RT_CHECK_EQ(shown(24, 9), DIM);
    RT_CHECK_EQ(shown(105, 9), DIM);
    RT_CHECK_EQ(shown(107, 9), DIM);
    /* Now there is room */
    use(100);
    rt_frames(3);
    RT_CHECK_EQ(shown(100, 9), DIM);
    NGLightingPop(night);
    rt_frames(3);
    RT_CHECK_EQ(shown(107, 9), GRAY);
}

static void test_alloc(void) {
    rt_case("free palettes");
    u8 all = NGPalFreeCount();
    RT_CHECK(all > 100 && all < 240); /* Assets have theirs */
    u8 a = NGPalAlloc(1), b = NGPalAlloc(4), c = NGPalAlloc(1);
    RT_CHECK(a >= NG_PAL_BANK_SPR && b > a && c == b + 4);
    RT_CHECK(a != NGVisualAsset_fighter.palette && a != NGVisualAsset_ball.palette);
    RT_CHECK_EQ(NGPalFreeCount(), all - 6);
    NGPalFree(b, 4);
    RT_CHECK_EQ(NGPalAlloc(5), c + 1); /* The gap is too small */
    RT_CHECK_EQ(NGPalAlloc(2), b);
    RT_CHECK_EQ(NGPalAlloc(all), 0); /* Not in one piece */
    RT_CHECK_EQ(NGPalAlloc(0), 0);
    NGPalReserve(250, 20); /* 14 of them do not exist */
    NGPalFree(0, 255);
    RT_CHECK_EQ(NGPalFreeCount(), 255 - NG_PAL_BANK_SPR);
    u8 last = 0;
    for (u8 p = NGPalAlloc(1); p; p = NGPalAlloc(1)) {
        RT_CHECK(p > last || last == 0);
        last = p;
    }
    RT_CHECK_EQ(NGPalFreeCount(), 0);
    RT_CHECK_EQ(last, 254);
}

/* The light of a lamp from the left, on two surfaces */
static void test_dynlight(void) {
    rt_case("dynamic light");
    NGDynLightMaterial m = {.bucket_count = 15};
    for (u8 i = 0; i < 15; i++)
        m.buckets[i] = (NGDynLightBucket){16, 16, 16, (i & 1) ? 100 : -100, 0, 78};
    NGDynLightWorld world;
    NGDynLightWorldInit(&world, 8, 8, 8);
    NGDynLightPrepped plain, shiny;
    NGDynLightPrepMaterial(&m, &plain);
    m.specular = 12;
    NGDynLightPrepMaterial(&m, &shiny);

    NGColor pal[NG_PAL_SIZE];
    NGDynLightComputePrepped(&world, &plain, 100, 100, pal);
    RT_CHECK_EQ(pal[1], pal[2]); /* Only ambient light */
    NGColor dark = pal[1];
    NGDynLightSetPoint(&world, 0, 40, 100, 30, 28, 20, 10, 200);
    NGDynLightComputePrepped(&world, &plain, 100, 100, pal);
    RT_CHECK(NGColorGetRed(pal[1]) > NGColorGetRed(dark) + 3);
    RT_CHECK(NGColorGetRed(pal[1]) > NGColorGetRed(pal[2]) + 3);
    RT_CHECK(NGColorGetRed(pal[1]) > NGColorGetBlue(pal[1]));
    NGDynLightComputePreppedFlipped(&world, &plain, 100, 100, 1, 0, pal);
    RT_CHECK(NGColorGetRed(pal[2]) > NGColorGetRed(pal[1]) + 3);

    RT_TIME("a palette, one light", 12000, NGDynLightComputePrepped(&world, &plain, 100, 100, pal));
    NGDynLightSetPoint(&world, 1, 160, 100, 30, 10, 20, 28, 200);
    RT_TIME("two lights", 20000, NGDynLightComputePrepped(&world, &plain, 100, 100, pal));
    RT_TIME("with specular", 42000, NGDynLightComputePrepped(&world, &shiny, 100, 100, pal));
}

int main(void) {
    NGEngineInit();
    test_alloc();
    test_dynlight();
    test_queue();
    test_layers();
    test_presets();
    test_many();
    test_waiting();
    rt_done();
}
