/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* Raster effects, checked by reading the registers while the picture is drawn */

#include "rt.h"
#include <ng_copper.h>

#define LINES SCREEN_HEIGHT

static u16 seen[LINES];

static inline u16 beam(void) {
    return (u16)((NG_REG_LSPCMODE >> 7) & 0x1FF);
}

/* What a VRAM word holds on each line, or the backdrop with address 0 */
static void sample(u16 address) {
    while (beam() != 0x100) {} /* Before the first line */
    for (u16 line = 0; line < LINES; line++) {
        while (beam() != (u16)(0x110 + line)) {}
        for (volatile u8 i = 0; i < 2; i++) {} /* The interrupt may still be busy */
        if (address) {
            u16 sr = NGInterruptDisable();
            seen[line] = rt_vram_read(address);
            NGInterruptRestore(sr);
        } else {
            seen[line] = NG_REG_BACKDROP;
        }
    }
}

/* One more frame, and look at the picture after it */
static void show(u16 address) {
    rt_frames(1);
    NGWaitVBlank();
    NGPalFlushVBlank();
    NGVramQFlush();
    sample(address);
}

/* The number of lines on which seen[] is not what it should be */
static u16 wrong_from(u16 first, u16 end, u16 value) {
    u16 wrong = 0;
    for (u16 i = first; i < end && i < LINES; i++)
        wrong = (u16)(wrong + (seen[i] != value));
    return wrong;
}

static NGGraphic *picture(s16 x, s16 y, u16 width) {
    NGGraphicConfig config = {.width = width,
                              .height = 128,
                              .tile_mode = NG_GRAPHIC_TILE_REPEAT,
                              .layer = NG_GRAPHIC_LAYER_ENTITY};
    NGGraphic *g = NGGraphicCreate(&config);
    NGGraphicSetSource(g, &NGVisualAsset_fighter, NGVisualAsset_fighter.palette);
    NGGraphicSetPosition(g, x, y);
    return g;
}

static u16 x_register(const NGGraphic *g) {
    NGGraphicRasterXInfo info = {0};
    RT_CHECK(NGGraphicGetRasterXInfo(g, &info));
    return (u16)(NG_SCB4_BASE + info.sprite[0]);
}

static void test_colors(void) {
    rt_case("gradient");
    NGPalSetBackdrop(NG_RGB(1, 2, 3));
    NGRasterHandle sky = NGRasterAddGradient(20, 100, NG_RGB(31, 0, 10), NG_RGB(0, 31, 10));
    rt_frames(1);
    show(0);
    RT_CHECK_EQ(wrong_from(0, 20, NG_RGB(1, 2, 3)), 0);
    RT_CHECK_EQ(seen[20], NG_RGB(31, 0, 10));
    RT_CHECK_EQ(seen[119], NG_RGB(0, 31, 10));
    RT_CHECK_EQ(wrong_from(120, LINES, NG_RGB(1, 2, 3)), 0);
    u8 uneven = 0;
    for (u8 i = 21; i < 120; i++) {
        s16 r = (s16)(NGColorGetRed(seen[i - 1]) - NGColorGetRed(seen[i]));
        s16 g = (s16)(NGColorGetGreen(seen[i]) - NGColorGetGreen(seen[i - 1]));
        if (r < 0 || r > 1 || g < 0 || g > 1 || NGColorGetBlue(seen[i]) != 10)
            uneven++;
    }
    RT_CHECK_EQ(uneven, 0);

    rt_case("it moves, also partly off the screen");
    NGRasterSetLines(sky, -50, 100);
    rt_frames(1);
    show(0);
    RT_CHECK(NGColorGetRed(seen[0]) >= 15 && NGColorGetRed(seen[0]) <= 16);
    RT_CHECK_EQ(seen[49], NG_RGB(0, 31, 10));
    RT_CHECK_EQ(wrong_from(50, LINES, NG_RGB(1, 2, 3)), 0);
    NGRasterSetLines(sky, 150, 100);
    rt_frames(1);
    show(0);
    RT_CHECK_EQ(wrong_from(0, 150, NG_RGB(1, 2, 3)), 0); /* Put back at the top */
    RT_CHECK_EQ(seen[150], NG_RGB(31, 0, 10));
    NGRasterSetLines(sky, 400, 100);
    rt_frames(1);
    show(0);
    RT_CHECK_EQ(wrong_from(0, LINES, NG_RGB(1, 2, 3)), 0);
    NGRasterSetLines(sky, -200, 100);
    rt_frames(1);
    show(0);
    RT_CHECK_EQ(wrong_from(0, LINES, NG_RGB(1, 2, 3)), 0);

    rt_case("bands of color, next to each other");
    static const NGColor bands[3] = {NG_RGB(1, 0, 0), NG_RGB(2, 0, 0), NG_RGB(3, 0, 0)};
    NGRasterHandle upper = NGRasterAddBackdrop(10, 5, bands, 3);
    NGRasterSetLines(sky, 25, 1);
    rt_frames(1);
    show(0);
    RT_CHECK_EQ(wrong_from(0, 10, NG_RGB(1, 2, 3)), 0);
    RT_CHECK_EQ(wrong_from(10, 15, bands[0]), 0);
    RT_CHECK_EQ(wrong_from(15, 20, bands[1]), 0);
    RT_CHECK_EQ(wrong_from(20, 25, bands[2]), 0);
    RT_CHECK_EQ(seen[25], NG_RGB(31, 0, 10));
    RT_CHECK_EQ(wrong_from(26, LINES, NG_RGB(1, 2, 3)), 0);

    rt_case("removing them");
    NGRasterRemove(upper);
    NGRasterRemove(sky);
    NGRasterRemove(sky);
    rt_frames(1);
    show(0);
    RT_CHECK_EQ(wrong_from(0, LINES, NG_RGB(1, 2, 3)), 0);
    rt_frames(2);
    RT_CHECK(!NGCopperIsActive());
}

static void test_shift(void) {
    rt_case("a table of shifts");
    NGGraphic *g = picture(100, 40, 64);
    static s16 offsets[10] = {1, -2, 3, -4, 5, -6, 7, -8, 9, -10};
    NGRasterHandle shift = NGRasterAddShift(g, 60, 4, offsets, 10);
    rt_frames(1);
    u16 x = x_register(g);
    show(x);
    RT_CHECK_EQ(wrong_from(0, 60, NGSpriteSCB4(100)), 0);
    for (u8 i = 0; i < 10; i++)
        RT_CHECK_EQ(
            wrong_from((u16)(60 + i * 4), (u16)(64 + i * 4), NGSpriteSCB4((s16)(100 + offsets[i]))),
            0);
    RT_CHECK_EQ(wrong_from(100, LINES, NGSpriteSCB4(100)), 0);

    rt_case("it follows the graphic, off the left edge too");
    NGGraphicSetPosition(g, -4, 40);
    offsets[1] = 0;
    NGRasterChanged(shift);
    show(x_register(g));
    RT_CHECK_EQ(wrong_from(0, 60, NGSpriteSCB4(-4)), 0);
    RT_CHECK_EQ(wrong_from(64, 68, NGSpriteSCB4(-4)), 0);
    RT_CHECK_EQ(wrong_from(96, 100, NGSpriteSCB4(-14)), 0);
    NGGraphicSetVisible(g, 0);
    rt_frames(3);
    NGGraphicSetVisible(g, 1);
    rt_frames(1);
    show(x_register(g));
    RT_CHECK_EQ(wrong_from(96, 100, NGSpriteSCB4(-14)), 0);

    rt_case("it stays while the game is paused");
    NGRasterSetLines(shift, 200, 40);
    rt_frames(2);
    NGEnginePause();
    show(x_register(g));
    RT_CHECK_EQ(wrong_from(0, 200, NGSpriteSCB4(-4)), 0);
    RT_CHECK_EQ(wrong_from(200, 204, NGSpriteSCB4(-3)), 0);
    NGEngineResume();
    rt_frames(1);
    show(x_register(g));
    RT_CHECK_EQ(wrong_from(0, 200, NGSpriteSCB4(-4)), 0);
    RT_CHECK_EQ(wrong_from(200, 204, NGSpriteSCB4(-3)), 0);

    rt_case("waves");
    NGRasterRemove(shift);
    NGGraphicSetPosition(g, 100, 40);
    NGRasterHandle wave = NGRasterAddWave(g, 0, 224, 2, 6, 32, 8);
    show(x_register(g));
    s16 low = 1000, high = -1000;
    u16 not_repeated = 0;
    static u16 before[LINES];
    for (u16 i = 0; i < LINES; i++) {
        s16 at = (s16)(seen[i] >> 7);
        low = (at < low) ? at : low;
        high = (at > high) ? at : high;
        before[i] = seen[i];
        if (i >= 32 && seen[i] != seen[i - 32])
            not_repeated++;
    }
    RT_CHECK_EQ(low, 94);
    RT_CHECK_EQ(high, 106);
    RT_CHECK_EQ(not_repeated, 0);
    show(x_register(g));
    u16 not_moved = 0;
    for (u16 i = 0; i < LINES - 4; i++) /* 2 lines per frame, and there were 2 frames */
        not_moved = (u16)(not_moved + (seen[i] != before[i + 2]));
    RT_CHECK_EQ(not_moved, 0);

    rt_case("waves stand still while the game is paused");
    NGEnginePause();
    rt_frames(1);
    show(x_register(g));
    for (u16 i = 0; i < LINES; i++)
        before[i] = seen[i];
    show(x_register(g));
    u16 moved = 0;
    for (u16 i = 0; i < LINES; i++)
        moved = (u16)(moved + (seen[i] != before[i]));
    RT_CHECK_EQ(moved, 0);
    NGEngineResume();
    NGRasterRemove(wave);
    NGGraphicDestroy(g);
}

static void test_lean(void) {
    rt_case("a floor of 512 pixels");
    NGGraphic *g = picture(0, 96, 512);
    NGRasterHandle lean = NGRasterAddLean(g, 100, 101, 1);
    static const s16 ends[4][2] = {{10, 110}, {-300, 500}, {40, 40}, {2000, -2000}};
    for (u8 n = 0; n < 4; n++) {
        NGRasterSetLean(lean, FIX(ends[n][0]), FIX(ends[n][1]));
        rt_frames(1);
        show(x_register(g));
        u16 wrong = 0;
        for (s16 i = 0; i <= 100; i++) {
            s16 want = (s16)(ends[n][0] + ((s32)(ends[n][1] - ends[n][0]) * i) / 100);
            s16 off = (s16)(((seen[100 + i] >> 7) - want) & 0x1FF);
            if (off > 1 && off < 0x1FF) {
                wrong++;
            }
        }
        RT_CHECK_EQ(wrong, 0);
        RT_CHECK_EQ(wrong_from(0, 100, NGSpriteSCB4(0)), 0);
        RT_CHECK_EQ(wrong_from(201, LINES, NGSpriteSCB4(0)), 0);
    }
    /* All of the screen is covered, wherever an effect moves the floor */
    static const s16 none[1] = {0};
    NGRasterHandle below = NGRasterAddShift(g, 300, 1, none, 1); /* Writes nothing */
    NGRasterRemove(lean);
    u16 holes = 0;
    for (s16 x = -500; x < 500; x = (s16)(x + 99)) {
        rt_frames(1);
        NGWaitVBlank();
        NGVramQFlush();
        rt_vram_write(x_register(g), NGSpriteSCB4(x));
        rt_scan();
        for (s16 sx = 0; sx < 320; sx = (s16)(sx + 16))
            holes = (u16)(holes + (rt_graphic_tile_at(g, sx, 150).sprite == 0));
    }
    RT_CHECK_EQ(holes, 0);

    rt_case("it is a loop also when it starts at the right of the screen");
    for (s16 x = -500; x < 700; x = (s16)(x + 119)) {
        NGGraphicSetPosition(g, x, 96);
        rt_frames(2);
        RT_CHECK_EQ((x_register(g) != 0), 1);
        rt_scan();
        for (s16 sx = 0; sx < 320; sx = (s16)(sx + 16)) {
            u32 want = rt_asset_tile(&NGVisualAsset_fighter, 0, (u16)(((sx - x) >> 4) & 3), 3);
            holes = (u16)(holes + (rt_graphic_tile_at(g, sx, 150).tile != want));
        }
    }
    RT_CHECK_EQ(holes, 0);
    NGRasterRemove(below);
    NGGraphicDestroy(g);
}

/* Effects whose values change are written into the list as it is: it has to be the
 * same as a new one, also after another effect came or went */
static void test_values(void) {
    rt_case("values that change in every frame");
    rt_reset();
    NGGraphic *g = picture(100, 40, 64);
    NGGraphic *h = picture(200, 40, 64);
    static s16 offsets[20];
    static NGColor colors[8];
    NGRasterHandle shift = NGRasterAddShift(g, 40, 3, offsets, 20);
    NGRasterHandle lean = NGRasterAddLean(h, 60, 41, 1);
    NGRasterHandle sky = NGRasterAddBackdrop(30, 10, colors, 8);
    NGRasterHandle more = NG_RASTER_INVALID;
    u16 wrong = 0;
    s16 at = 100;
    for (u8 n = 0; n < 24; n++) {
        for (u8 i = 0; i < 20; i++)
            offsets[i] = NGRandRange(-60, 60);
        for (u8 i = 0; i < 8; i++)
            colors[i] = NG_RGB(n, i, 3);
        NGRasterChanged(shift);
        NGRasterChanged(sky);
        s16 to = NGRandRange(-80, 80);
        NGRasterSetLean(lean, 0, FIX(to));
        if (n & 1) {
            at = NGRandRange(-30, 200);
            NGGraphicSetPosition(g, at, 40);
        }
        if (n == 8)
            more = NGRasterAddShadow(70, 9);
        if (n == 15)
            NGRasterRemove(more);
        if (n == 18)
            NGRasterSetLines(shift, 44, 60);
        u16 first = (n >= 18) ? 44 : 40;
        show(0);
        for (u8 i = 0; i < 8; i++)
            wrong =
                (u16)(wrong + wrong_from((u16)(30 + i * 10), (u16)(40 + i * 10), NG_RGB(n, i, 3)));
        sample(x_register(g));
        for (u8 i = 0; i < 20; i++)
            wrong = (u16)(wrong + wrong_from((u16)(first + i * 3), (u16)(first + 3 + i * 3),
                                             NGSpriteSCB4((s16)(at + offsets[i]))));
        wrong = (u16)(wrong + wrong_from(0, first, NGSpriteSCB4(at)));
        wrong = (u16)(wrong + wrong_from((u16)(first + 60), LINES, NGSpriteSCB4(at)));
        sample(x_register(h));
        for (s16 i = 0; i <= 40; i++) {
            s16 off = (s16)((s16)(seen[60 + i] >> 7) - 200 - (s16)(((s32)to * i) / 40));
            wrong = (u16)(wrong + (off > 1 || off < -1));
        }
    }
    RT_CHECK_EQ(wrong, 0);
    rt_reset();
}

static void test_light(void) {
    rt_case("lighting reaches colors that are lit");
    rt_reset();
    NGPalSetBackdrop(NG_RGB(20, 20, 20));
    static const NGColor bands[2] = {NG_RGB(30, 20, 10), NG_RGB(8, 16, 24)};
    NGRasterHandle sky = NGRasterAddBackdrop(40, 50, bands, 2);
    show(0);
    RT_CHECK_EQ(wrong_from(40, 90, bands[0]), 0);
    NGLightingLayerHandle dark = NGLightingPush(NG_LIGHTING_PRIORITY_AMBIENT);
    NGLightingSetBrightness(dark, FIX(0.5));
    rt_frames(2);
    show(0);
    RT_CHECK_EQ(wrong_from(40, 90, bands[0]), 0); /* Not by itself */
    RT_CHECK(NGRasterSetLit(sky, 1));
    rt_frames(1);
    show(0);
    NGColor want[2];
    NGLightingAdjustColors(want, bands, 2);
    RT_CHECK(NGColorGetRed(want[0]) >= 14 && NGColorGetRed(want[0]) <= 16);
    RT_CHECK_EQ(wrong_from(40, 90, want[0]), 0);
    RT_CHECK_EQ(wrong_from(90, 140, want[1]), 0);
    NGLightingSetBrightness(dark, FIX(0.25));
    rt_frames(2);
    show(0);
    NGLightingAdjustColors(want, bands, 2);
    RT_CHECK_EQ(NGColorGetGreen(want[0]), 5);
    RT_CHECK_EQ(wrong_from(40, 90, want[0]), 0);

    rt_case("until the light is as it was, or they are not lit any more");
    NGRasterSetLit(sky, 0);
    rt_frames(1);
    show(0);
    RT_CHECK_EQ(wrong_from(40, 90, bands[0]), 0);
    NGRasterSetLit(sky, 1);
    NGLightingPop(dark);
    rt_frames(3);
    show(0);
    RT_CHECK_EQ(wrong_from(40, 90, bands[0]), 0);
    RT_CHECK_EQ(wrong_from(90, 140, bands[1]), 0);
    RT_CHECK(!NGRasterSetLit(NGRasterAddShadow(5, 5), 1));
    rt_reset();
}

static void test_layer(void) {
    rt_case("a layer that scrolls endlessly has two registers");
    NGParallaxHandle p =
        NGParallaxCreate(&NGVisualAsset_vista, NG_PARALLAX_WIDTH_INFINITE, 224, FIX_ONE, FIX_ONE);
    NGParallaxAddToScene(p, 0, 0, 0);
    NGGraphic *g = NGParallaxGetGraphic(p);
    NGRasterAddWave(g, 100, 60, 1, 8, 20, 0);
    u8 chains = 0;
    for (u8 i = 0; i < 12; i++) {
        NGCameraSetPos(FIX(i * 45), 0);
        rt_frames(1);
        NGGraphicRasterXInfo info;
        NGGraphicGetRasterXInfo(g, &info);
        chains |= info.count;
        for (u8 n = 0; n < info.count; n++) {
            show((u16)(NG_SCB4_BASE + info.sprite[n]));
            RT_CHECK_EQ(wrong_from(0, 100, NGSpriteSCB4(info.x[n])), 0);
            RT_CHECK_EQ(seen[105], NGSpriteSCB4((s16)(info.x[n] + 8)));
            RT_CHECK_EQ(seen[115], NGSpriteSCB4((s16)(info.x[n] - 8)));
            RT_CHECK_EQ(wrong_from(160, LINES, NGSpriteSCB4(info.x[n])), 0);
        }
    }
    RT_CHECK_EQ(chains, 3); /* There were both one and two */
    NGCameraSetPos(0, 0);
}

static void test_all(void) {
    rt_case("everything at once");
    rt_reset(); /* This removes the wave above */
    rt_frames(3);
    RT_CHECK(!NGCopperIsActive());

    NGPalSetBackdrop(NG_COLOR_BLACK);
    NGGraphic *a = picture(100, 40, 64);
    NGGraphic *b = picture(200, 60, 64);
    NGRasterAddGradient(0, 128, NG_RGB(0, 0, 8), NG_RGB(31, 31, 8));
    NGRasterAddWave(a, 50, 100, 2, 5, 30, 0);
    NGRasterHandle lean = NGRasterAddLean(b, 100, 60, 2);
    NGRasterSetLean(lean, 0, FIX(59));
    NGRasterAddShadow(120, 104);
    static const u16 heights[4] = {1, 2, 3, 4};
    NGRasterAddVram(NG_SCB3_BASE + 380, 70, 10, heights, 4, 9);
    rt_frames(1);
    show(0);
    RT_CHECK_EQ(seen[0], NG_RGB(0, 0, 8));
    RT_CHECK_EQ(seen[127], NG_RGB(31, 31, 8));
    RT_CHECK_EQ(wrong_from(128, LINES, NG_COLOR_BLACK), 0);
    show(x_register(a));
    RT_CHECK_EQ(wrong_from(0, 50, NGSpriteSCB4(100)), 0);
    RT_CHECK_EQ(seen[57], NGSpriteSCB4(105));
    RT_CHECK_EQ(wrong_from(150, LINES, NGSpriteSCB4(100)), 0);
    show(x_register(b));
    RT_CHECK_EQ(wrong_from(0, 100, NGSpriteSCB4(200)), 0);
    RT_CHECK_EQ(seen[159], NGSpriteSCB4(259));
    show(NG_SCB3_BASE + 380);
    RT_CHECK_EQ(wrong_from(70, 80, 1) + wrong_from(100, 110, 4) + wrong_from(110, LINES, 9), 0);
    RT_CHECK(!NGRasterIsFull());

    for (u8 i = 5; i < NG_RASTER_MAX; i++)
        RT_CHECK(NGRasterAddShadow(5, 5) != NG_RASTER_INVALID);
    RT_CHECK_EQ(NGRasterAddShadow(5, 5), NG_RASTER_INVALID);
    NGRasterClear();
    rt_frames(3);

    rt_case("too many commands");
    NGArenaReset(&ng_arena_state);
    RT_CHECK(NGRasterInit(&ng_arena_state, 60));
    NGRasterAddWave(a, 0, 224, 1, 5, 30, 0);
    rt_frames(2);
    RT_CHECK(NGRasterIsFull());
    RT_CHECK(!NGRasterInit(&ng_arena_state, 8000));
    RT_CHECK_EQ(NGRasterAddShadow(5, 5), NG_RASTER_INVALID);
}

/* How often the program gets round a loop in a frame */
static u32 count_loops(void) {
    u32 loops = 0;
    NGWaitVBlank();
    u32 frame = NGGetFrameCount();
    while (NGGetFrameCount() == frame)
        loops++;
    return loops;
}

static void test_cost(void) {
    rt_case("cost");
    rt_reset();
    NGArenaReset(&ng_arena_state);
    NGRasterInit(&ng_arena_state, 300);
    NGGraphic *a = picture(100, 40, 64);
    rt_frames(4);
    u32 without = count_loops();
    NGEngineFrameStart();
    RT_TIME("frame without effects", 0, NGEngineFrameEnd());
    NGRasterHandle wave = NGRasterAddWave(a, 100, 100, 1, 5, 30, 4);
    rt_frames(3);
    NGEngineFrameStart();
    RT_TIME("wave over 100 lines", 27000, NGEngineFrameEnd());
    u32 used = without - count_loops();
    rt_print("  cycles per interrupt: ");
    rt_print_int((s32)(used * 2000 / without));
    rt_print("\n");
    RT_CHECK(used < without * 22 / 100);
    NGRasterRemove(wave);
    NGRasterAddGradient(0, 128, NG_RGB(0, 0, 8), NG_RGB(31, 31, 8));
    NGEngineFrameStart();
    RT_TIME("gradient, new", 26000, NGEngineFrameEnd());
    NGEngineFrameStart();
    RT_TIME("gradient, the same", 7000, NGEngineFrameEnd());
}

int main(void) {
    NGEngineInit();
    RT_CHECK(NGRasterInit(&ng_arena_state, 400));
    test_colors();
    test_shift();
    test_lean();
    test_values();
    test_light();
    test_layer();
    test_all();
    test_cost();
    rt_done();
}
