/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* Transitions, read back from the fix layer in VRAM */

#include "rt.h"

#define TOP    NG_FIX_VISIBLE_TOP
#define BOTTOM NG_FIX_VISIBLE_BOTTOM
#define PAL    3
#define CLEAR  0
#define FULL   16

#define PREPARE 4 /* Frames before a cover begins */

static u16 fix(u8 x, u8 y) {
    return rt_vram_read((u16)(NG_FIX_VRAM + x * 32 + y));
}

/* How far a tile is covered, 0 to 16, or -1 if it is not one of these tiles in this place */
static s16 step_at(const NGWipeTiles *tiles, u8 x, u8 y) {
    u16 entry = fix(x, y);
    u16 tile = (u16)((entry & 0xFFF) - tiles->tile);
    u8 in_step = (u8)(tiles->size * tiles->size);
    if ((entry >> 12) != PAL || tile >= 17 * in_step)
        return -1;
    u8 part = (u8)(((y - TOP) % tiles->size) * tiles->size + x % tiles->size);
    return tile % in_step == part ? (s16)(tile / in_step) : -1;
}

static u16 count_covered(const NGWipeTiles *tiles) {
    u16 count = 0;
    for (u8 x = 0; x < NG_FIX_WIDTH; x++) {
        for (u8 y = TOP; y <= BOTTOM; y++)
            count = (u16)(count + (step_at(tiles, x, y) == FULL));
    }
    return count;
}

static u16 count_empty(void) {
    u16 count = 0;
    for (u8 x = 0; x < NG_FIX_WIDTH; x++) {
        for (u8 y = TOP; y <= BOTTOM; y++)
            count = (u16)(count + (fix(x, y) == 0));
    }
    return count;
}

/* In columns that are partly covered, clear is a tile too */
static u8 is_clear(const NGWipeTiles *tiles, u8 x, u8 y) {
    return fix(x, y) == 0 || step_at(tiles, x, y) == CLEAR;
}

#define ALL (NG_FIX_WIDTH * (BOTTOM + 1 - TOP))

static u16 run_until_done(void) {
    u16 frames = 0;
    while (NGTransitionIsRunning() && frames < 400) {
        rt_frames(1);
        frames++;
    }
    return frames;
}

static const NGWipe *const wipes[] = {
    &NGWipe_everywhere,  &NGWipe_right,    &NGWipe_left,    &NGWipe_down,
    &NGWipe_up,          &NGWipe_diagonal, &NGWipe_blinds,  &NGWipe_curtain_in,
    &NGWipe_curtain_out, &NGWipe_box_in,   &NGWipe_box_out, &NGWipe_circle_in,
    &NGWipe_circle_out,  &NGWipe_clock,    &NGWipe_patches, &NGWipe_scattered,
};
static const NGWipeTiles *const tiles[] = {&NGWipeTiles_dots, &NGWipeTiles_diamonds,
                                           &NGWipeTiles_burn};

static void test_all(void) {
    rt_case("every wipe with every kind of tiles");
    RT_CHECK_EQ(NGFIX_PROGEARSDK_DOTS, NGWipeTiles_dots.tile);
    RT_CHECK_EQ(NGFIX_PROGEARSDK_DIAMONDS, NGWipeTiles_diamonds.tile);
    RT_CHECK_EQ(NGFIX_PROGEARSDK_BURN, NGWipeTiles_burn.tile);
    NGFixClearAll();
    u8 i = 0;
    for (u8 w = 0; w < sizeof(wipes) / sizeof(wipes[0]); w++) {
        for (u8 k = 0; k < 3; k++) {
            NGTransition t = {.wipe = wipes[w],
                              .tiles = tiles[k],
                              .frames = (u8)(8 + i * 5 % 41),
                              .tile_frames = (u8)(i % 7),
                              .palette = PAL};
            NGTransitionSetFocus((s16)(i * 37 % 400 - 40), (s16)(i * 23 % 260 - 20));
            i++;
            NGTransitionCover(&t);
            RT_CHECK(NGTransitionIsRunning());
            RT_CHECK(!NGTransitionIsCovered());
            rt_frames((u16)(PREPARE + t.frames - 1));
            u16 before = count_covered(tiles[k]);
            u16 took = run_until_done();
            u16 covered = count_covered(tiles[k]);
            RT_CHECK(NGTransitionIsCovered());
            if (covered != ALL || before >= ALL || took > 5) {
                rt_print("wipe ");
                rt_print_int(w);
                rt_print("\n");
                RT_CHECK_EQ(covered, ALL);
                RT_CHECK(before < ALL);
                RT_CHECK_EQ(took, 5);
            }
            NGTransitionReveal(&t);
            RT_CHECK(!NGTransitionIsCovered());
            rt_frames(2);
            RT_CHECK(count_covered(tiles[k]) > 0 || t.frames < 12);
            run_until_done();
            RT_CHECK_EQ(count_empty(), ALL);
        }
    }
}

static void test_order(void) {
    rt_case("order of the tiles");
    static const NGTransition right = {
        .wipe = &NGWipe_right, .frames = 40, .tile_frames = 10, .palette = PAL};
    NGTransitionCover(&right);
    rt_frames(PREPARE + 25);
    RT_CHECK_EQ(step_at(&NGWipeTiles_dots, 2, 10), FULL);
    RT_CHECK_EQ(fix(36, 10), 0);
    s16 last = FULL;
    for (u8 x = 0; x < NG_FIX_WIDTH; x++) {
        s16 step = fix(x, 10) ? step_at(&NGWipeTiles_dots, x, 10) : 0;
        RT_CHECK(step >= 0 && step <= last + 1); /* Odd and even columns take turns */
        last = step;
    }
    run_until_done();
    NGTransitionReveal(&right);
    rt_frames(26);
    RT_CHECK_EQ(fix(2, 10), 0);
    RT_CHECK_EQ(step_at(&NGWipeTiles_dots, 36, 10), FULL);
    run_until_done();

    rt_case("around the focus");
    static const NGTransition circle = {.wipe = &NGWipe_circle_in,
                                        .tiles = &NGWipeTiles_diamonds,
                                        .frames = 40,
                                        .tile_frames = 8,
                                        .palette = PAL};
    NGTransitionSetFocus(100, 60);
    NGTransitionCover(&circle);
    rt_frames(PREPARE + 33);
    RT_CHECK(is_clear(&NGWipeTiles_diamonds, 12, TOP + 7));
    RT_CHECK_EQ(step_at(&NGWipeTiles_diamonds, 30, 20), FULL);
    RT_CHECK_EQ(step_at(&NGWipeTiles_diamonds, 0, BOTTOM), FULL);
    /* The four tiles of a diamond are of the same step */
    for (u8 x = 0; x < NG_FIX_WIDTH; x += 2) {
        for (u8 y = TOP; y < BOTTOM; y += 2)
            RT_CHECK(fix(x, y) == 0 || step_at(&NGWipeTiles_diamonds, x, y) ==
                                           step_at(&NGWipeTiles_diamonds, x, (u8)(y + 1)));
    }
    run_until_done();
    RT_CHECK(NGTransitionIsCovered());
    NGTransitionReveal(&circle);
    run_until_done();
}

static void test_letters(void) {
    rt_case("letters stay until they are half covered");
    static const NGTransition even = {.frames = 32, .tile_frames = 32, .palette = PAL};
    u16 letter = (u16)(NGTextGetFont() + 'A');
    NGTextPrint(NGFixLayoutXY(10, 10), 0, "A A");
    NGTransitionCover(&even);
    rt_frames(2);
    NGFixPut(0, 5, letter, 0); /* Copied before it changed, and that is noticed */
    NGFixPut(10, 5, letter, 0);
    RT_CHECK_EQ(fix(0, 5), letter);
    rt_frames(PREPARE - 2 + 12);
    RT_CHECK_EQ(fix(10, 10), letter);
    RT_CHECK_EQ(fix(0, 5), letter);
    RT_CHECK_EQ(fix(10, 5), letter);
    NGFixClear(0, 5, 11, 1);
    RT_CHECK(step_at(&NGWipeTiles_dots, 11, 10) >= 5); /* A space is no letter */
    RT_CHECK(step_at(&NGWipeTiles_dots, 10, 11) >= 5);
    rt_frames(8);
    RT_CHECK(step_at(&NGWipeTiles_dots, 10, 10) >= 8);

    rt_case("what is drawn behind the cover");
    run_until_done();
    RT_CHECK(NGTransitionIsCovered());
    NGFixClear(10, 10, 1, 1);
    NGTextPrint(NGFixLayoutXY(20, 20), 0, "A");
    NGFixPut(21, 20, letter, 2);
    NGFixPrintU16(22, 20, 1, 7, 1);
    rt_frames(20);
    RT_CHECK_EQ(count_covered(&NGWipeTiles_dots), ALL);
    NGTransitionReveal(&even);
    rt_frames(6);
    RT_CHECK(step_at(&NGWipeTiles_dots, 20, 20) >= 8);
    rt_frames(20);
    RT_CHECK_EQ(fix(20, 20), letter);
    RT_CHECK_EQ(fix(21, 20), letter | 0x2000);
    RT_CHECK_EQ(fix(22, 20), (NGTextGetFont() + '7') | 0x1000);
    NGFixPut(5, 5, letter, 0);
    NGFixPut(20, 20, 0, 0);
    run_until_done();
    RT_CHECK_EQ(fix(5, 5), letter);
    RT_CHECK_EQ(fix(20, 20), 0);
    RT_CHECK_EQ(fix(12, 10), letter);
    RT_CHECK_EQ(count_empty(), ALL - 5); /* The space of "A A" is one */
    NGFixPut(6, 6, letter, 0);           /* Not hidden any more */
    RT_CHECK_EQ(fix(6, 6), letter);
    NGFixClearAll();
    RT_CHECK_EQ(count_empty(), ALL);
}

static void test_at_once(void) {
    rt_case("at once");
    static const NGTransition now = {.palette = PAL, .color = NG_RGB(31, 0, 0)};
    NGTransitionCover(&now);
    RT_CHECK(run_until_done() <= 3);
    RT_CHECK_EQ(count_covered(&NGWipeTiles_dots), ALL);
    RT_CHECK_EQ(NGPalGetColor(PAL, 8), NG_RGB(31, 0, 0));
    NGTransitionReveal(&now);
    RT_CHECK(run_until_done() <= 3);
    RT_CHECK_EQ(count_empty(), ALL);

    rt_case("showing a screen that is not covered");
    static const NGTransition down = {.wipe = &NGWipe_down, .frames = 30, .palette = PAL};
    NGTransitionReveal(&down);
    rt_frames(3);
    RT_CHECK(count_covered(&NGWipeTiles_dots) > ALL * 3 / 4);
    RT_CHECK_EQ(step_at(&NGWipeTiles_dots, 0, BOTTOM), FULL);
    RT_CHECK_EQ(step_at(&NGWipeTiles_dots, 39, BOTTOM), FULL);

    rt_case("back in the middle of it");
    NGTransitionCover(&down);
    run_until_done();
    RT_CHECK(NGTransitionIsCovered());
    RT_CHECK_EQ(count_covered(&NGWipeTiles_dots), ALL);
    NGTransitionReveal(&down);
    run_until_done();
    RT_CHECK_EQ(count_empty(), ALL);
}

static void test_time(void) {
    rt_case("time");
    static const NGTransition right = {.wipe = &NGWipe_right, .frames = 40, .palette = PAL};
    static const NGTransition circle = {
        .wipe = &NGWipe_circle_in, .tiles = &NGWipeTiles_burn, .frames = 40, .palette = PAL};
    static const NGTransition even = {.frames = 40, .tile_frames = 40, .palette = PAL};
    NGTransitionSetFocus(160, 112);
    NGEngineFrameStart();
    RT_TIME("frame without one", 0, NGEngineFrameEnd());
    RT_TIME("start", 0, NGTransitionCover(&right));
    NGEngineFrameEnd();
    for (u8 i = 0; i < 6; i++) {
        NGEngineFrameStart();
        RT_TIME("first frames", 60000, NGEngineFrameEnd());
    }
    for (u8 i = 0; i < 4; i++) {
        rt_frames(8);
        NGEngineFrameStart();
        RT_TIME("frame to the right", 40000, NGEngineFrameEnd());
    }
    run_until_done();
    NGTransitionReveal(&circle);
    for (u8 i = 0; i < 4; i++) {
        rt_frames(8);
        NGEngineFrameStart();
        RT_TIME("frame of a circle", 64000, NGEngineFrameEnd());
    }
    run_until_done();
    NGTransitionCover(&even);
    for (u8 i = 0; i < 4; i++) {
        rt_frames(8);
        NGEngineFrameStart();
        RT_TIME("frame everywhere", 48000, NGEngineFrameEnd());
    }
    run_until_done();
}

int main(void) {
    NGEngineInit();
    test_all();
    test_order();
    test_letters();
    test_at_once();
    test_time();
    rt_done();
}
