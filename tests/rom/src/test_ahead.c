/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* Working one frame ahead: what the VBlank interrupt shows, and when. */

#include "rt.h"

#include <ng_hardware.h>
#include <ng_interrupt.h>
#include <ng_vramq.h>

#define MARK_PAL   200
#define MARK_COLOR ((vu16 *)NG_PAL_RAM_BASE)[MARK_PAL * 16 + 1]

static u16 marked; /* sprite whose X counts frames, as a color does */
static volatile u16 seen, torn, skipped, last;
static u16 late;

/* After the upload in each VBlank */
static void look(void) {
    u16 x = (u16)rt_sprite_x(marked);
    u16 color = MARK_COLOR;
    if (x != color)
        torn++;
    if (x != (u16)(last + 1) && x != last)
        skipped++;
    last = x;
    seen++;
}

static NGActorHandle spawn(const NGVisualAsset *asset, s16 x, s16 y, u8 z) {
    NGActorHandle a = NGActorCreate(asset);
    NGActorAddToScene(a, FIX(x), FIX(y), z);
    return a;
}

/* Until the frames that are finished are on the screen */
static void settle(void) {
    rt_frames(1);
    for (u8 i = 0; i < 3; i++)
        NGWaitVBlank();
}

static void work(u16 lines) {
    for (u16 i = 0; i < lines; i++) {
        for (u8 j = 0; j < 32; j++)
            __asm__ volatile("nop\n nop");
    }
}

static void count_frames(NGActorHandle a, u16 frames, u16 easy, u16 hard) {
    seen = torn = skipped = 0;
    last = (u16)FIX_INT(NGActorGetX(a));
    u32 before = ng_lag_count;
    NGInterruptSetVBlankHandler(look);
    for (u16 i = 0; i < frames; i++) {
        NGEngineFrameStart();
        NGActorMove(a, FIX(1), 0);
        NGPalQueueColor(MARK_PAL, 1, (NGColor)FIX_INT(NGActorGetX(a)));
        work((i & 1) ? hard : easy);
        NGEngineFrameEnd();
    }
    late = (u16)(ng_lag_count - before);
    settle();
    NGInterruptSetVBlankHandler(NULL);
}

static void test_order(void) {
    rt_reset();
    NGActorHandle a = spawn(&NGVisualAsset_ball, 10, 40, 1);
    NGPalSetColor(MARK_PAL, 1, 10);
    settle();
    u8 count;
    NGGraphicGetSpriteRange(NGActorGetGraphic(a), &marked, &count);

    rt_case("every VBlank shows the next frame, with its colors");
    count_frames(a, 40, 0, 0);
    RT_CHECK_EQ(torn, 0);
    RT_CHECK_EQ(skipped, 0);
    RT_CHECK_EQ(last, 50);
    RT_CHECK_EQ(late, 0);

    rt_case("a frame that takes too long does not show when the next one is short");
    count_frames(a, 40, 100, 340);
    RT_CHECK_EQ(torn, 0);
    RT_CHECK_EQ(skipped, 0);
    RT_CHECK_EQ(last, 90);
    RT_CHECK_EQ(late, 0);
    RT_CHECK(seen <= 45);

    rt_case("when all take too long, some are late, but none is lost");
    count_frames(a, 20, 380, 380);
    RT_CHECK_EQ(torn, 0);
    RT_CHECK_EQ(skipped, 0);
    RT_CHECK_EQ(last, 110);
    RT_CHECK(late >= 5);

    rt_case("30 frames per second");
    NGEngineSetFrameInterval(2);
    settle();
    count_frames(a, 20, 300, 600);
    NGEngineSetFrameInterval(1);
    RT_CHECK_EQ(torn, 0);
    RT_CHECK_EQ(skipped, 0);
    RT_CHECK_EQ(last, 130);
    RT_CHECK_EQ(late, 0);
    RT_CHECK(seen >= 40);
}

static void test_time_left(void) {
    rt_case("how much time is left");
    rt_reset();
    settle();
    rt_frames(3);
    NGEngineFrameStart();
    u16 left = NGEngineLinesLeft();
    RT_CHECK(left > 264 && left <= 528);
    work(100);
    u16 less = NGEngineLinesLeft();
    RT_CHECK(less < left - 80 && less > left - 140);
    work(400);
    RT_CHECK(NGEngineLinesLeft() < 264); /* The finished frame was shown meanwhile */
    NGEngineFrameEnd();
    settle();
}

/* More than one VBlank can load, in a frame of its own */
static void test_overflow(void) {
    rt_case("a frame that writes more than fits into the queue");
    rt_reset();
    settle();
    NGEngineFrameStart();
    for (u16 part = 0; part < 7; part++) {
        for (u16 i = 0; i < 4; i++) {
            u16 *out = NGVramQRun((u16)(NG_SCB1_BASE + part * 512 + i * 128), 1, 128);
            for (u16 j = 0; j < 128; j++)
                out[j] = (u16)(part * 4096 + i * 256 + j);
        }
    }
    NGEngineFrameEnd();
    settle();
    u16 bad = 0;
    for (u16 part = 0; part < 7; part++) {
        for (u16 i = 0; i < 4; i++) {
            for (u16 j = 0; j < 128; j++) {
                u16 value = rt_vram_read((u16)(NG_SCB1_BASE + part * 512 + i * 128 + j));
                if (value != (u16)(part * 4096 + i * 256 + j))
                    bad++;
            }
        }
    }
    RT_CHECK_EQ(bad, 0);
}

/* What an interrupt reads while it draws has to change with the picture */
static void test_effects(void) {
    rt_case("gradients and waves");
    rt_reset();
    NGActorHandle a = spawn(&NGVisualAsset_ball, 10, 40, 1);
    settle();
    u32 before = ng_lag_count;
    NGRasterHandle gradient = NGRasterAddGradient(0, 128, NG_RGB(0, 0, 8), NG_RGB(31, 31, 8));
    for (u16 i = 0; i < 20; i++) {
        NGEngineFrameStart();
        NGActorMove(a, FIX(1), 0);
        NGEngineFrameEnd();
    }
    RT_CHECK_EQ(ng_lag_count - before, 0);
    NGRasterRemove(gradient);
    settle();
    rt_scan();
    RT_CHECK_EQ(rt_sprite_x(marked), 30);
}

/* One graphic too many for its gap: the others make room, a few in each frame */
static void test_crowd(void) {
    NGActorHandle a[24];

    rt_case("many that have to move are spread over several frames");
    rt_reset();
    for (u8 i = 0; i < 24; i++)
        a[i] = spawn(&NGVisualAsset_fighter, (s16)(i * 10), 20, (u8)(i * 2 + 10));
    rt_frames(12);
    settle();
    RT_CHECK_EQ(NGGraphicGetDropped(), 0);
    u32 before = ng_lag_count;
    NGActorHandle first = spawn(&NGVisualAsset_fighter, 100, 20, 1);
    NGActorHandle middle = spawn(&NGVisualAsset_fighter, 120, 20, 33);
    for (u8 i = 0; i < 24; i++)
        NGActorSetFrame(a[i], 3);
    rt_frames(16);
    RT_CHECK_EQ(ng_lag_count - before, 0);
    settle();
    RT_CHECK_EQ(NGGraphicGetDropped(), 0);
    RT_CHECK_EQ(rt_actor_rows(first), 8);
    RT_CHECK_EQ(rt_actor_rows(middle), 8);
    u16 at = 0, wrong = 0;
    for (u8 i = 0; i < 24; i++) {
        u16 sprite = 0;
        u8 count;
        NGGraphicGetSpriteRange(NGActorGetGraphic(a[i]), &sprite, &count);
        if (!sprite || sprite <= at)
            wrong++;
        at = sprite;
        for (u16 row = 0; row < 8; row++) {
            u16 tile = rt_vram_read((u16)(sprite * 64 + row * 2));
            if (tile != (u16)rt_asset_tile(&NGVisualAsset_fighter, 3, 0, row))
                wrong++;
        }
    }
    RT_CHECK_EQ(wrong, 0);
}

static void busy_frame(u16 lines) {
    NGEngineFrameStart();
    work(lines);
    NGEngineFrameEnd();
}

/* Steps that find no time are made up for by the next one */
static void test_zoom(void) {
    rt_case("a zoom takes as long with much to do as with little");
    rt_reset();
    spawn(&NGVisualAsset_fighter, 100, 20, 1);
    for (u8 busy = 0; busy < 2; busy++) {
        NGCameraSetScale(NG_CAM_SCALE_100);
        NGCameraSetZoomSpeed(FIX(1) / 8);
        settle();
        for (u8 i = 0; i < 6; i++)
            busy_frame(busy ? 300 : 0);
        NGCameraSetTargetScale(NG_CAM_SCALE_100 - 40); /* 20 steps of 2 */
        u8 steps = 0;
        u16 scale = NG_CAM_SCALE_100;
        for (u8 i = 0; i < 24; i++) {
            busy_frame(busy ? 300 : 0);
            steps = (u8)(steps + (NGCameraGetScale() != scale));
            scale = NGCameraGetScale();
            RT_CHECK(i < 14 || scale <= NG_CAM_SCALE_100 - 20); /* Five frames behind at most */
        }
        RT_CHECK_EQ(scale, NG_CAM_SCALE_100 - 40);
        RT_CHECK(busy ? steps < 20 : steps > 10);
    }
    NGCameraSetScale(NG_CAM_SCALE_100);
}

/* The cover is on the screen when the game is told so, and nothing comes late after the end */
static void test_transition(void) {
    rt_case("transitions");
    static const NGTransition t = {.wipe = &NGWipe_box_in, .frames = 20};
    u16 covered = 0, empty = 0;
    NGFixClearAll();
    NGTransitionCover(&t);
    while (!NGTransitionIsCovered()) {
        NGEngineFrameStart();
        NGEngineFrameEnd();
    }
    for (u16 i = 0; i < NG_FIX_WIDTH; i++) {
        for (u16 y = NG_FIX_VISIBLE_TOP; y <= NG_FIX_VISIBLE_BOTTOM; y++)
            covered = (u16)(covered + (rt_vram_read((u16)(NG_FIX_VRAM + i * 32 + y)) ==
                                       NGWipeTiles_dots.tile + 16));
    }
    RT_CHECK_EQ(covered, 40 * 28);
    NGTransitionReveal(&t);
    while (NGTransitionIsRunning()) {
        NGFixPut(3, 5, 0x123, 1);
        NGEngineFrameStart();
        NGEngineFrameEnd();
    }
    NGFixPut(3, 5, 0x124, 1);
    settle();
    RT_CHECK_EQ(rt_vram_read(NG_FIX_VRAM + 3 * 32 + 5), 0x1124);
    for (u16 i = 0; i < NG_FIX_WIDTH; i++) {
        for (u16 y = NG_FIX_VISIBLE_TOP; y <= NG_FIX_VISIBLE_BOTTOM; y++)
            empty = (u16)(empty + (rt_vram_read((u16)(NG_FIX_VRAM + i * 32 + y)) == 0));
    }
    RT_CHECK_EQ(empty, 40 * 28 - 1);
    NGFixClearAll();
}

int main(void) {
    static const NGEngineLimits limits = {.frames_ahead = 1};
    NGEngineInitWith(&limits);
    test_order();
    test_time_left();
    test_overflow();
    test_effects();
    test_crowd();
    test_zoom();
    test_transition();
    rt_done();
}
