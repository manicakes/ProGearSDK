/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* More objects than by default, and animations of actors that are hidden */

#include "rt.h"

#define ANIM_WALK 1 /* 16 frames of 3, a loop */

static u8 calls;
static NGActorHandle made;

static u16 frame_of(NGActorHandle actor, s16 x, s16 y) {
    rt_scan();
    u32 tile = rt_graphic_tile_at(NGActorGetGraphic(actor), (s16)(x + 24), (s16)(y + 72)).tile;
    for (u16 i = 0; i < 16; i++) {
        if (tile == rt_asset_tile(&NGVisualAsset_fighter, i, 1, 4))
            return i;
    }
    return 0xFFFF;
}

static void test_count(void) {
    rt_case("more than 64 actors");
    NGSpriteBands bands = {.background = 42, .world = 42, .entity = 220, .batch = 30, .ui = 22};
    NGGraphicSetBands(&bands);
    NGActorHandle a[100];
    u8 created = 0;
    for (u8 i = 0; i < 100; i++) {
        a[i] = NGActorCreate(&NGVisualAsset_ball);
        created = (u8)(created + (a[i] != NG_ACTOR_INVALID));
        NGActorAddToScene(a[i], FIX((i % 10) * 32), FIX((i / 10) * 32 - 40), i);
        NGActorSetFrame(a[i], (u16)(i & 15));
    }
    RT_CHECK_EQ(created, 100);
    RT_CHECK_EQ(NGActorCreate(&NGVisualAsset_ball), NG_ACTOR_INVALID);
    rt_frames(4);
    rt_scan();
    u8 wrong = 0;
    for (u8 i = 0; i < 100; i++) {
        s16 y = (s16)((i / 10) * 32 - 40 + 20);
        if (y < 0 || y >= 224)
            continue;
        if (rt_graphic_tile_at(NGActorGetGraphic(a[i]), (s16)((i % 10) * 32 + 5), y).tile !=
            rt_asset_tile(&NGVisualAsset_ball, i & 15, 0, 1))
            wrong++;
    }
    RT_CHECK_EQ(wrong, 0);
    RT_CHECK_EQ(NGGraphicGetDropped(), 0);

    /* The ten graphics that are left */
    NGGraphicConfig config = {.width = 16, .height = 16, .layer = NG_GRAPHIC_LAYER_ENTITY};
    u8 graphics = 0;
    while (NGGraphicCreate(&config))
        graphics++;
    RT_CHECK_EQ(graphics, 10);
    rt_reset();
}

static void on_frame(NGActorHandle actor, u8 anim, u16 step, u16 frame, void *data) {
    (void)actor;
    (void)anim;
    (void)step;
    (void)frame;
    (void)data;
    calls++;
}

/* Leaves, and another one comes in its place */
static void replace_itself(NGActorHandle actor, u8 anim, u16 step, u16 frame, void *data) {
    (void)anim;
    (void)step;
    (void)frame;
    (void)data;
    calls++;
    NGActorDestroy(actor);
    made = NGActorCreate(&NGVisualAsset_fighter);
    NGActorAddToScene(made, FIX(200), FIX(40), 5);
    NGActorSetAnim(made, ANIM_WALK);
}

static void test_hidden(void) {
    rt_case("a hidden loop stands still");
    rt_reset();
    NGActorHandle a = NGActorCreate(&NGVisualAsset_fighter);
    NGActorAddToScene(a, FIX(100), FIX(40), 1);
    NGActorSetAnim(a, ANIM_WALK);
    rt_frames(8);
    u16 before = frame_of(a, 100, 40);
    RT_CHECK(before >= 1 && before <= 3);
    NGActorSetVisible(a, 0);
    rt_frames(30);
    RT_CHECK_EQ(rt_actor_rows(a), 0);
    NGActorSetVisible(a, 1);
    rt_frames(2);
    u16 after = frame_of(a, 100, 40);
    RT_CHECK(after == before || after == before + 1);

    rt_case("and goes on when it is seen again");
    rt_frames(6);
    RT_CHECK_EQ(frame_of(a, 100, 40), after + 2);

    rt_case("with a callback it does not stand still");
    NGActorSetFrameCallback(a, on_frame, NULL);
    NGActorSetVisible(a, 0);
    calls = 0;
    rt_frames(30);
    RT_CHECK_EQ(calls, 10);
    NGActorSetVisible(a, 1);
    rt_frames(2);
    RT_CHECK_EQ(frame_of(a, 100, 40), (after + 2 + 10) & 15);

    rt_case("a hidden one that does not loop comes to its end");
    NGActorSetFrameCallback(a, NULL, NULL);
    NGActorSetVisible(a, 0);
    NGActorSetAnim(a, 2);
    rt_frames(13);
    RT_CHECK(NGActorAnimDone(a));

    rt_case("changes while it is hidden show afterwards");
    NGActorSetFrame(a, 9);
    NGActorSetPos(a, FIX(20), FIX(60));
    rt_frames(3);
    NGActorSetVisible(a, 1);
    rt_frames(2);
    RT_CHECK_EQ(frame_of(a, 20, 60), 9);

    rt_case("a callback may replace the actor");
    NGActorSetAnim(a, ANIM_WALK);
    NGActorSetFrameCallback(a, replace_itself, NULL);
    calls = 0;
    rt_frames(4);
    RT_CHECK_EQ(calls, 1);
    rt_frames(20);
    RT_CHECK_EQ(calls, 1);
    u16 now = frame_of(made, 200, 40);
    RT_CHECK(now >= 5 && now <= 8);
}

int main(void) {
    NGEngineLimits limits = {.actors = 100, .graphics = 110};
    NGEngineInitWith(&limits);
    test_count();
    test_hidden();
    rt_done();
}
