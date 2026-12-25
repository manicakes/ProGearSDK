/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* Physics on the real CPU: the assembly paths and what a full world costs. */

#include "rt.h"
#include <progear.h>
#include <physics.h>

static NGPhysWorld world;
static u16 hits;

static void count_hit(NGCollision *col, void *user) {
    (void)col;
    (void)user;
    hits++;
}

static void fill(u8 count, u8 circles, s16 spacing_x, s16 spacing_y, u8 per_row) {
    NGPhysWorldInit(&world);
    s16 x = 20, y = 20;
    u8 column = 0;
    for (u8 i = 0; i < count; i++) {
        NGBodyHandle b = circles ? NGPhysBodyCreateCircle(&world, FIX(x), FIX(y), FIX(8))
                                 : NGPhysBodyCreateAABB(&world, FIX(x), FIX(y), FIX(8), FIX(8));
        NGPhysBodySetVel(b, (i & 1) ? FIX(0.25) : -FIX(0.25), 0);
        x = (s16)(x + spacing_x);
        if (++column == per_row) {
            column = 0;
            x = 20;
            y = (s16)(y + spacing_y);
        }
    }
}

int main(void) {
    NGEngineInit();

    rt_case("circles more than 181 pixels apart do not touch");
    NGPhysWorldInit(&world);
    NGBodyHandle a = NGPhysBodyCreateCircle(&world, 0, 0, FIX(8));
    NGBodyHandle b = NGPhysBodyCreateCircle(&world, 0, 0, FIX(8));
    u16 false_hits = 0;
    for (s16 d = 17; d < 900; d++) {
        NGPhysBodySetPos(b, FIX(d), FIX(3));
        false_hits = (u16)(false_hits + NGPhysTestCollision(a, b, NULL));
    }
    RT_CHECK_EQ(false_hits, 0);

    rt_case("touching circles separate and bounce");
    NGPhysBodySetPos(b, FIX(12), 0);
    NGPhysBodySetVel(a, FIX(1), 0);
    NGPhysBodySetVel(b, FIX(-1), 0);
    NGCollision col;
    RT_CHECK(NGPhysTestCollision(a, b, &col));
    RT_CHECK_EQ(col.normal.x, FIX_ONE);
    RT_CHECK_EQ(col.normal.y, 0);
    RT_CHECK_EQ(col.penetration, FIX(4));
    NGPhysWorldUpdate(&world, count_hit, NULL);
    RT_CHECK_EQ(hits, 1);
    RT_CHECK(NGPhysBodyGetVel(a).x < 0);
    RT_CHECK(NGPhysBodyGetVel(b).x > 0);

    rt_case("a body that the game moves kicks others away, and they slow down");
    NGPhysWorldInit(&world);
    NGBodyHandle foot = NGPhysBodyCreateAABB(&world, 0, 0, FIX(10), FIX(4));
    NGBodyHandle can = NGPhysBodyCreateCircle(&world, FIX(16), 0, FIX(4));
    NGPhysBodySetStatic(foot, 1);
    NGPhysBodySetRestitution(can, FIX(0.5));
    NGPhysBodySetDamping(can, FIX(0.05));
    for (u8 i = 1; i <= 4; i++) {
        NGPhysBodyMoveTo(foot, FIX(i), 0);
        NGPhysWorldUpdate(&world, NULL, NULL);
    }
    fixed fast = NGPhysBodyGetVel(can).x;
    RT_CHECK(fast > FIX(1) && fast <= FIX(1.5));
    RT_CHECK_EQ(NGPhysBodyGetPos(foot).x, FIX(4));
    for (u8 i = 0; i < 40; i++) {
        NGPhysBodyMoveTo(foot, FIX(4), 0);
        NGPhysWorldUpdate(&world, NULL, NULL);
    }
    RT_CHECK_EQ(NGPhysBodyGetVel(foot).x, 0);
    fixed slow = NGPhysBodyGetVel(can).x;
    RT_CHECK(slow > 0 && slow < fast >> 2);
    RT_CHECK(NGPhysBodyGetPos(can).x > FIX(30));

    rt_case("a world for a few bodies takes little memory");
    NGArenaMark mark = NGArenaSave(&ng_arena_state);
    u32 before = NGArenaRemaining(&ng_arena_state);
    NGPhysWorldHandle few = NGPhysWorldCreateIn(&ng_arena_state, 3);
    u32 taken = before - NGArenaRemaining(&ng_arena_state);
    RT_CHECK(few != NULL && taken < 3 * 66 + 90);
    u8 *next = NGArenaAlloc(&ng_arena_state, 4);
    next[0] = 77;
    for (u8 i = 0; i < 3; i++)
        RT_CHECK(NGPhysBodyCreateCircle(few, FIX(i * 10), 0, FIX(6)) != NULL);
    RT_CHECK(NGPhysBodyCreateCircle(few, 0, 0, FIX(6)) == NULL);
    hits = 0;
    NGPhysWorldUpdate(few, count_hit, NULL);
    RT_CHECK_EQ(hits, 2);
    RT_CHECK_EQ(next[0], 77);
    NGArenaRestore(&ng_arena_state, mark);

    rt_case("a world in which nothing moves rests, until something does");
    NGPhysWorldInit(&world);
    a = NGPhysBodyCreateCircle(&world, 0, 0, FIX(6));
    b = NGPhysBodyCreateCircle(&world, FIX(40), 0, FIX(6));
    foot = NGPhysBodyCreateAABB(&world, FIX(100), 0, FIX(10), FIX(4));
    NGPhysBodySetStatic(foot, 1);
    NGPhysBodySetDamping(a, FIX(0.05));
    NGPhysBodySetVel(a, FIX(1), 0);
    for (u8 i = 0; i < 120; i++)
        NGPhysWorldUpdate(&world, NULL, NULL);
    RT_CHECK_EQ(NGPhysBodyGetVel(a).x, 0); /* It has stopped, and does not creep */
    RT_CHECK(NGPhysBodyGetPos(a).x > FIX(15) && NGPhysBodyGetPos(a).x < FIX(20));
    RT_TIME("3 bodies at rest", 1500, NGPhysWorldUpdate(&world, NULL, NULL));
    hits = 0;
    NGPhysBodyMoveTo(foot, FIX(100), 0); /* It stands where it stood */
    NGPhysWorldUpdate(&world, count_hit, NULL);
    RT_CHECK_EQ(hits, 0);
    NGPhysBodySetPos(foot, FIX(50), 0);
    NGPhysWorldUpdate(&world, count_hit, NULL);
    RT_CHECK_EQ(hits, 1);
    RT_CHECK(NGPhysBodyGetPos(b).x < FIX(40));
    NGPhysWorldUpdate(&world, NULL, NULL);
    NGPhysWorldUpdate(&world, NULL, NULL);
    NGPhysBodySetVel(b, FIX(-1), 0);
    fixed was = NGPhysBodyGetPos(b).x;
    NGPhysWorldUpdate(&world, NULL, NULL);
    RT_CHECK_EQ(NGPhysBodyGetPos(b).x, was - FIX(1));
    NGPhysWorldSetBounds(&world, FIX(30), FIX(400), FIX(-50), FIX(50));
    NGPhysWorldUpdate(&world, NULL, NULL);
    RT_CHECK_EQ(NGPhysBodyGetPos(a).x, FIX(36));
    NGPhysWorldSetGravity(&world, 0, FIX(0.001)); /* Less than what it stops at */
    for (u8 i = 0; i < 20; i++)
        NGPhysWorldUpdate(&world, NULL, NULL);
    RT_CHECK(NGPhysBodyGetVel(a).y > FIX(0.01));

    rt_case("vector length and direction");
    NGVec2 dir;
    RT_CHECK_EQ(NGVec2Split((NGVec2){FIX(300), FIX(-400)}, &dir), FIX(500));
    RT_CHECK(FIX_ABS(dir.x - FIX(0.6)) < 8);
    RT_CHECK(FIX_ABS(dir.y + FIX(0.8)) < 8);
    RT_CHECK_EQ(NGVec2LengthSq((NGVec2){FIX(200), 0}), 0x7FFFFFFF);

    rt_case("cost of a world, two frames in");
    fill(8, 1, 36, 40, 8);
    NGPhysWorldUpdate(&world, NULL, NULL);
    RT_TIME("8 circles in a row", 21000, NGPhysWorldUpdate(&world, NULL, NULL));
    fill(16, 1, 36, 40, 8);
    NGPhysWorldUpdate(&world, NULL, NULL);
    RT_TIME("16 circles, 2 rows", 40000, NGPhysWorldUpdate(&world, NULL, NULL));
    fill(32, 1, 36, 40, 8);
    NGPhysWorldUpdate(&world, NULL, NULL);
    RT_TIME("32 circles, 4 rows", 80000, NGPhysWorldUpdate(&world, NULL, NULL));
    fill(32, 0, 36, 40, 8);
    NGPhysWorldUpdate(&world, NULL, NULL);
    RT_TIME("32 boxes, 4 rows", 80000, NGPhysWorldUpdate(&world, NULL, NULL));
    fill(32, 1, 0, 40, 1);
    NGPhysWorldUpdate(&world, NULL, NULL);
    RT_TIME("32 circles in one column (worst case)", 0, NGPhysWorldUpdate(&world, NULL, NULL));

    rt_done();
}
