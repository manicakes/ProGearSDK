/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* Zones of the frame, and how long the upload in VBlank takes */

#include "rt.h"
#include <debug.h>

static void wait_lines(u16 lines) {
    volatile u16 rounds = (u16)(lines * 16);
    while (rounds--) {} /* About 48 cycles each */
}

static u8 text_at(u8 x, u8 y, const char *text) {
    for (; *text; text++, x++) {
        if (rt_vram_read((u16)(NG_FIX_VRAM + x * 32 + y)) != NGTextGetFont() + (u8)*text)
            return 0;
    }
    return 1;
}

int main(void) {
    NGEngineInit();

    rt_case("zones");
    NGProfileBegin(0, "NOTHING"); /* Has no effect yet */
    NGProfileEnd(0);
    rt_frames(1);
    RT_CHECK_EQ(NGProfileGetLines(0), 0);
    NGDebugSetEnabled(1);
    rt_time_begin();
    wait_lines(20);
    rt_time_end("20 lines", 0);
    u16 total = 0, inner = 0;
    for (u8 i = 0; i < 40; i++) {
        NGEngineFrameStart();
        NGProfileBegin(0, "TWICE");
        wait_lines(20);
        NGProfileEnd(0);
        NGProfileBegin(1, "OUTER AND LONG");
        wait_lines(5);
        NGProfileBegin(0, "TWICE");
        wait_lines(20);
        NGProfileEnd(0);
        NGProfileEnd(1);
        NGEngineFrameEnd();
        total = NGProfileGetLines(0);
        inner = NGProfileGetLines(1);
    }
    RT_CHECK(total > 30 && total < 70);
    RT_CHECK(inner > total / 2 && inner < total);
    RT_CHECK(NGDebugVBlankLines() < 12); /* There was nothing to upload */

    rt_case("upload");
    NGVisualAsset const *asset = &NGVisualAsset_fighter;
    NGActorHandle a[20];
    for (u8 i = 0; i < 20; i++) {
        a[i] = NGActorCreate(asset);
        NGActorAddToScene(a[i], FIX(i * 12), FIX(40), i);
    }
    rt_frames(2);
    u16 longest = 0;
    for (u8 frame = 0; frame < 12; frame++) {
        for (u8 i = 0; i < 20; i++)
            NGActorSetFrame(a[i], (u8)(frame & 7));
        rt_frames(1);
        if (NGDebugVBlankLines() > longest)
            longest = NGDebugVBlankLines();
    }
    RT_CHECK(longest > 20 && longest <= NG_DEBUG_VBLANK_LINES);

    rt_case("list");
    rt_frames(32);
    NGDebugDrawProfile(5);
    rt_frames(2);
    RT_CHECK(text_at(NG_FIX_SAFE_LEFT, 5, "VBLANK"));
    RT_CHECK(text_at(NG_FIX_SAFE_LEFT, 6, "GAME"));
    RT_CHECK(text_at(NG_FIX_SAFE_LEFT, 7, "ENGINE"));
    RT_CHECK(text_at(NG_FIX_SAFE_LEFT, 8, "TWICE      0.0 PK  0"));
    RT_CHECK(text_at(NG_FIX_SAFE_LEFT, 9, "OUTER AN"));
    RT_TIME("draw the list", 5000, NGDebugDrawProfile(5));
    /* One line per call, so all are back after as many calls */
    NGFixClear(0, 5, 40, 5);
    for (u8 i = 0; i < 5; i++) {
        NGDebugDrawProfile(5);
        rt_frames(1);
    }
    rt_frames(1);
    RT_CHECK(text_at(NG_FIX_SAFE_LEFT, 5, "VBLANK"));
    RT_CHECK(text_at(NG_FIX_SAFE_LEFT, 9, "OUTER AN"));
    NGDebugSetEnabled(0);
    rt_done();
}
