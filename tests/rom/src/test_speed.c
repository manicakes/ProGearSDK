/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* Frame cost of actors. The limits leave some room above what was measured, to
 * catch code that gets a lot slower. */

#include "rt.h"

#define ANIM_WALK 1

static NGActorHandle spawn(const NGVisualAsset *asset, s16 x, s16 y, u8 z) {
    NGActorHandle a = NGActorCreate(asset);
    NGActorAddToScene(a, FIX(x), FIX(y), z);
    return a;
}

static void test_speed(void) {
    NGActorHandle a[32];

    rt_case("timing: 28 actors of 64x128");
    rt_reset();
    for (u8 i = 0; i < 28; i++)
        a[i] = spawn(&NGVisualAsset_fighter, (s16)(i * 9), 40, i);
    rt_frames(8);
    RT_TIME("idle", 10500, NGEngineFrameEnd());
    NGWaitVBlank();
    RT_TIME("idle upload", 500, NGVramQFlush());
    for (u8 i = 0; i < 28; i++)
        NGActorMove(a[i], FIX(1), FIX(1));
    RT_TIME("all move", 45000, NGEngineFrameEnd());
    NGWaitVBlank();
    RT_TIME("all move, upload", 6000, NGVramQFlush());
    for (u8 i = 0; i < 28; i++)
        NGActorSetFrame(a[i], 5);
    RT_TIME("all change frame", 50000, NGEngineFrameEnd());
    NGWaitVBlank();
    RT_TIME("all change frame, upload", 30000, NGVramQFlush());
    rt_frames(3);
    NGActorHandle ball = spawn(&NGVisualAsset_ball, 10, 10, 0);
    RT_TIME("one more behind them", 66000, NGEngineFrameEnd());
    NGWaitVBlank();
    RT_TIME("one more behind them, upload", 4000, NGVramQFlush());
    NGActorDestroy(ball);
    RT_TIME("one leaves", 25000, NGEngineFrameEnd());

    rt_case("walking crowds do not miss frames");
    rt_frames(4);
    for (u8 i = 0; i < 28; i++)
        NGActorSetAnim(a[i], ANIM_WALK);
    rt_frames(4);
    u32 lag = NGGetLagCount();
    rt_frames(60);
    RT_CHECK_EQ(NGGetLagCount() - lag, 0);
}

/* While the camera zooms, every step gives everything on the screen another size */
static void test_zoom_speed(void) {
    NGActorHandle a[12], shadow[12];

    rt_case("timing: zooming with 12 fighters and their shadows");
    rt_reset();
    for (u8 i = 0; i < 12; i++) {
        a[i] = spawn(&NGVisualAsset_boxer, (s16)(i * 22), 40, i);
        NGActorSetAnim(a[i], 0);
        shadow[i] = spawn(&NGVisualAsset_ball, (s16)(i * 22), 160, 0);
        NGActorSetScale(shadow[i], 256, 128);
    }
    rt_frames(8);
    for (u16 step = 0; step < 6; step++) {
        NGCameraSetScale((u16)(250 - 6 * step));
        NGEngineFrameStart();
        if (step == 0)
            RT_TIME("first step", 206000, NGEngineFrameEnd());
        else if (step == 3)
            RT_TIME("later step", 184000, NGEngineFrameEnd());
        else
            NGEngineFrameEnd();
        NGWaitVBlank();
        if (step == 0)
            RT_TIME("first step, upload", 36500, NGVramQFlush());
        else if (step == 3)
            RT_TIME("later step, upload", 29500, NGVramQFlush());
        else
            NGVramQFlush();
        for (u8 i = 0; i < 12; i++)
            NGActorMove(a[i], FIX(1), 0);
        rt_frames(1);
        if (step == 4) {
            for (u8 i = 0; i < 12; i++)
                NGActorMove(a[i], FIX(1), 0);
            NGEngineFrameStart();
            RT_TIME("no step, all walk", 62000, NGEngineFrameEnd());
            NGWaitVBlank();
            RT_TIME("no step, all walk, upload", 8000, NGVramQFlush());
        }
    }
}

int main(void) {
    NGEngineInit();
    test_speed();
    test_zoom_speed();
    rt_done();
}
