/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* The engine starts, an actor reaches the screen, and frames keep running. */

#include "rt.h"

/* Catches code generation that a 68000 cannot run: word access at odd
 * addresses faults, and byte fields are where compilers merge stores. */
typedef struct {
    u8 lead;
    u8 a, b, c, d;
    u16 tail;
} OddFields;

static OddFields odd;
static u32 initialized = 0x12345678;

static void __attribute__((noinline)) clear_odd(OddFields *o) {
    o->a = 0;
    o->b = 0;
    o->c = 0;
    o->d = 0;
}

int main(void) {
    rt_case("startup copies .data and clears .bss");
    RT_CHECK_EQ(initialized, 0x12345678);
    RT_CHECK_EQ(odd.tail, 0);

    rt_case("byte fields at odd addresses");
    odd.a = odd.d = 0xFF;
    clear_odd(&odd);
    RT_CHECK_EQ(odd.a, 0);
    RT_CHECK_EQ(odd.d, 0);

    rt_case("engine frames");
    NGEngineInit();
    u32 before = NGGetFrameCount();
    rt_frames(10);
    RT_CHECK(NGGetFrameCount() - before >= 10);

    rt_case("actor on screen");
    NGActorHandle ball = NGActorCreate(&NGVisualAsset_ball);
    RT_CHECK(ball != NG_ACTOR_INVALID);
    NGActorAddToScene(ball, FIX(100), FIX(50), 5);
    rt_frames(2);
    RT_CHECK_EQ(rt_actor_rows(ball), 2);

    u16 first = 0;
    u8 count = 0;
    RT_CHECK(NGGraphicGetSpriteRange(NGActorGetGraphic(ball), &first, &count));
    RT_CHECK_EQ(count, 2);
    RT_CHECK_EQ(rt_sprite_x(first), 100);
    RT_CHECK_EQ(rt_sprite_y(first), 50);

    rt_done();
}
