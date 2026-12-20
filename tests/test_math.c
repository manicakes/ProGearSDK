/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * Host unit tests for core fixed-point math and physics collision primitives.
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#ifndef __CPPCHECK__
#define __CPPCHECK__
#endif
#include <ng_math.h>
#include <physics.h>

/* Stub for physics.c tilemap hook (full integration tested in test_terrain.c) */
u8 NGTilemapResolveAABB(NGTilemapHandle tilemap, fixed *x, fixed *y, fixed half_w, fixed half_h,
                        fixed *vel_x, fixed *vel_y) {
    (void)tilemap;
    (void)x;
    (void)y;
    (void)half_w;
    (void)half_h;
    (void)vel_x;
    (void)vel_y;
    return 0;
}

static int g_failures = 0;

#define ASSERT_TRUE(cond, msg)                                                      \
    do {                                                                            \
        if (!(cond)) {                                                              \
            fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, msg);         \
            g_failures++;                                                           \
        }                                                                           \
    } while (0)

#define ASSERT_NEAR(actual, expected, tol, msg)                                                 \
    do {                                                                                        \
        long _a = (long)(actual);                                                               \
        long _e = (long)(expected);                                                             \
        long _d = (_a > _e) ? (_a - _e) : (_e - _a);                                            \
        if (_d > (long)(tol)) {                                                                 \
            fprintf(stderr, "FAIL [%s:%d]: %s (got %ld, expected %ld +/- %ld)\n", __FILE__,     \
                    __LINE__, msg, _a, _e, (long)(tol));                                        \
            g_failures++;                                                                       \
        }                                                                                       \
    } while (0)

static void test_fix_mul(void) {
    ASSERT_NEAR(FIX_MUL(FIX(3.5), FIX(2.0)), FIX(7.0), 0, "3.5 * 2.0 == 7.0");
    ASSERT_NEAR(FIX_MUL(FIX(-3.5), FIX(2.0)), FIX(-7.0), 0, "-3.5 * 2.0 == -7.0");
    ASSERT_NEAR(FIX_MUL(FIX(-3.5), FIX(-2.0)), FIX(7.0), 0, "-3.5 * -2.0 == 7.0");
    ASSERT_NEAR(FIX_MUL(FIX(0.5), FIX(0.5)), FIX(0.25), 0, "0.5 * 0.5 == 0.25");
    ASSERT_NEAR(FIX_MUL(FIX(100), FIX(100)), FIX(10000), 0, "100 * 100 == 10000");
    ASSERT_NEAR(FIX_MUL(FIX(-100.25), FIX(0.125)), FIX(-12.53125), 1, "-100.25 * 0.125");
    ASSERT_NEAR(FIX_MUL(0, FIX(123.45)), 0, 0, "0 * x == 0");

    /* 8.8 fixed16 multiply & divide */
    ASSERT_NEAR(FIX16_MUL(FIX16(3.5), FIX16(2.0)), FIX16(7.0), 0, "fix16 3.5 * 2.0");
    ASSERT_NEAR(FIX16_MUL(FIX16(-4.25), FIX16(2.0)), FIX16(-8.5), 0, "fix16 -4.25 * 2.0");
    ASSERT_NEAR(FIX16_DIV(FIX16(7.0), FIX16(2.0)), FIX16(3.5), 0, "fix16 7.0 / 2.0");
    ASSERT_NEAR(FIX16_DIV(FIX16(-9.0), FIX16(3.0)), FIX16(-3.0), 0, "fix16 -9.0 / 3.0");
}

static void test_fix_div(void) {
    ASSERT_NEAR(FIX_DIV(FIX(7.0), FIX(2.0)), FIX(3.5), 1, "7.0 / 2.0 == 3.5");
    ASSERT_NEAR(FIX_DIV(FIX(-7.0), FIX(2.0)), FIX(-3.5), 1, "-7.0 / 2.0 == -3.5");
    ASSERT_NEAR(FIX_DIV(FIX(1.0), FIX(4.0)), FIX(0.25), 1, "1.0 / 4.0 == 0.25");
    ASSERT_NEAR(FIX_DIV(FIX(1.0), FIX(0.25)), FIX(4.0), 1, "1.0 / 0.25 == 4.0");
    ASSERT_NEAR(FIX_DIV(FIX(100.0), FIX(3.0)), FIX(33.3333), 4, "100 / 3 == 33.3333");
    ASSERT_NEAR(FIX_DIV(FIX(-100.0), FIX(-3.0)), FIX(33.3333), 4, "-100 / -3 == 33.3333");
    ASSERT_NEAR(FIX_DIV(FIX(10.0), 0), 0x7FFFFFFF, 0, "div by zero saturates +max");
    ASSERT_NEAR(FIX_DIV(FIX(-10.0), 0), -0x7FFFFFFF, 0, "div by zero saturates -max");
    ASSERT_NEAR(FIX_DIV(0, FIX(5.0)), 0, 0, "0 / x == 0");
}

static void test_trig_and_vec(void) {
    ASSERT_NEAR(NGSin(ANGLE_0), 0, 0, "sin(0)");
    ASSERT_NEAR(NGSin(ANGLE_90), FIX_ONE, 0, "sin(90)");
    ASSERT_NEAR(NGCos(ANGLE_0), FIX_ONE, 0, "cos(0)");
    ASSERT_NEAR(NGCos(ANGLE_180), -FIX_ONE, 0, "cos(180)");

    /* NGAtan2 accuracy across full 360-degree sweep (must be within +/- 1 angle unit ~1.4 deg) */
    for (int deg = 0; deg < 360; deg += 5) {
        double rad = deg * 3.14159265358979323846 / 180.0;
        fixed x = (fixed)(cos(rad) * 100.0 * FIX_ONE);
        fixed y = (fixed)(sin(rad) * 100.0 * FIX_ONE);
        angle_t got = NGAtan2(y, x);
        angle_t expected = (angle_t)((int)lround(deg * 256.0 / 360.0) & 255);
        int diff = (int)((s8)(got - expected));
        if (diff < 0)
            diff = -diff;
        ASSERT_TRUE(diff <= 1, "NGAtan2 within 1 angle unit (~1.4 deg)");
    }

    /* NGVec2Normalize */
    NGVec2 n = NGVec2Normalize((NGVec2){FIX(3.0), FIX(4.0)});
    ASSERT_NEAR(n.x, FIX(0.6), 32, "norm(3,4).x == 0.6");
    ASSERT_NEAR(n.y, FIX(0.8), 32, "norm(3,4).y == 0.8");
}

static void test_physics_collisions(void) {
    NGPhysWorld world;
    NGPhysWorldInit(&world);

    /* Circle vs AABB (overlapping from left) */
    NGBodyHandle circle = NGPhysBodyCreateCircle(&world, FIX(5), FIX(10), FIX(6));
    NGBodyHandle box = NGPhysBodyCreateAABB(&world, FIX(15), FIX(10), FIX(5), FIX(5));

    NGCollision col;
    ASSERT_TRUE(NGPhysTestCollision(circle, box, &col) == 1, "circle vs AABB hits");
    ASSERT_NEAR(col.normal.x, FIX_ONE, 16, "circle->box normal points +X");
    ASSERT_NEAR(col.normal.y, 0, 16, "circle->box normal y == 0");
    ASSERT_NEAR(col.penetration, FIX(1), 16, "circle->box penetration == 1");

    /* Swapped order (AABB vs Circle) reverses normal */
    ASSERT_TRUE(NGPhysTestCollision(box, circle, &col) == 1, "AABB vs circle hits");
    ASSERT_NEAR(col.normal.x, -FIX_ONE, 16, "box->circle normal points -X");

    /* NULL out parameter must not crash */
    ASSERT_TRUE(NGPhysTestCollision(circle, box, NULL) == 1, "NULL out param safe");

    /* Non-overlapping circle vs AABB */
    NGPhysBodySetPos(circle, FIX(0), FIX(10));
    ASSERT_TRUE(NGPhysTestCollision(circle, box, NULL) == 0, "separated circle/box no hit");

    /* Circle center inside AABB */
    NGPhysBodySetPos(circle, FIX(14), FIX(10));
    ASSERT_TRUE(NGPhysTestCollision(circle, box, &col) == 1, "circle inside AABB hits");
    ASSERT_TRUE(col.penetration > FIX(5), "circle inside AABB has positive penetration");
}

int main(void) {
    test_fix_mul();
    test_fix_div();
    test_trig_and_vec();
    test_physics_collisions();

    if (g_failures > 0) {
        fprintf(stderr, "FAILED: %d assertion(s) failed\n", g_failures);
        return 1;
    }
    printf("PASS: test_math\n");
    return 0;
}
