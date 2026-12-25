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
#include <string.h>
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

#define ASSERT_TRUE(cond, msg)                                              \
    do {                                                                    \
        if (!(cond)) {                                                      \
            fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, msg); \
            g_failures++;                                                   \
        }                                                                   \
    } while (0)

#define ASSERT_NEAR(actual, expected, tol, msg)                                             \
    do {                                                                                    \
        long _a = (long)(actual);                                                           \
        long _e = (long)(expected);                                                         \
        long _d = (_a > _e) ? (_a - _e) : (_e - _a);                                        \
        if (_d > (long)(tol)) {                                                             \
            fprintf(stderr, "FAIL [%s:%d]: %s (got %ld, expected %ld +/- %ld)\n", __FILE__, \
                    __LINE__, msg, _a, _e, (long)(tol));                                    \
            g_failures++;                                                                   \
        }                                                                                   \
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

static void test_distances(void) {
    /* Every distance across a full-size map, where 16.16 squares overflow */
    static const int offsets[] = {0,   1,   40,  127, 128,  180,  181,
                                  182, 255, 256, 400, 1000, 5000, 32000};
    const int n = (int)(sizeof(offsets) / sizeof(offsets[0]));
    for (int i = 0; i < n; i++) {
        for (int j = 0; j < n; j++) {
            NGVec2 v = {FIX(offsets[i]), -FIX(offsets[j])};
            double exact = hypot(offsets[i], offsets[j]);
            fixed got = NGVec2Length(v);
            if (exact < 32767.0)
                ASSERT_TRUE(fabs(got / 65536.0 - exact) <= exact / 16000.0 + 0.001, "length");
            else
                ASSERT_TRUE(got == 0x7FFFFFFF, "length saturates");

            ASSERT_TRUE(NGVec2LengthSq(v) >= 0, "squared length never goes negative");
            if (exact < 181.0)
                ASSERT_NEAR(NGVec2LengthSq(v), (fixed)(exact * exact * 65536.0 + 0.5), 4,
                            "lengthsq");

            static const int limits[] = {1, 16, 100, 200, 300, 600, 3000};
            for (int k = 0; k < 7; k++) {
                if (fabs(exact - limits[k]) > 1.0)
                    ASSERT_TRUE(NGVec2IsWithin(v, FIX(limits[k])) == (exact < limits[k]), "within");
            }

            NGVec2 dir;
            fixed split = NGVec2Split(v, &dir);
            ASSERT_TRUE(split == got, "split length");
            if (exact > 0) {
                ASSERT_NEAR(dir.x, (fixed)(offsets[i] / exact * 65536.0), 16, "direction x");
                ASSERT_NEAR(dir.y, (fixed)(-offsets[j] / exact * 65536.0), 16, "direction y");
            }
        }
    }
    NGVec2 tiny = NGVec2Normalize((NGVec2){3, 4});
    ASSERT_NEAR(tiny.x, FIX(0.6), 16, "even the smallest vectors have a direction");
    ASSERT_NEAR(tiny.y, FIX(0.8), 16, "even the smallest vectors have a direction");
}

typedef struct {
    int count;
    int seen[NG_PHYS_MAX_BODIES][NG_PHYS_MAX_BODIES];
    NGPhysWorld *world;
} PairLog;

static void log_pair(NGCollision *col, void *user) {
    PairLog *log = (PairLog *)user;
    int a = (int)(col->body_a - log->world->bodies);
    int b = (int)(col->body_b - log->world->bodies);
    ASSERT_TRUE(a < b, "body_a is the older body");
    log->seen[a][b]++;
    log->count++;
}

static void test_far_apart_circles_do_not_collide(void) {
    NGPhysWorld world;
    NGPhysWorldInit(&world);
    NGBodyHandle a = NGPhysBodyCreateCircle(&world, 0, 0, FIX(8));
    NGBodyHandle b = NGPhysBodyCreateCircle(&world, 0, 0, FIX(8));
    NGBodyHandle box = NGPhysBodyCreateAABB(&world, 0, 0, FIX(8), FIX(8));
    for (int d = 17; d < 4000; d++) {
        NGPhysBodySetPos(b, FIX(d), 0);
        NGPhysBodySetPos(box, 0, FIX(d));
        ASSERT_TRUE(!NGPhysTestCollision(a, b, NULL), "circles apart");
        ASSERT_TRUE(!NGPhysTestCollision(a, box, NULL), "circle and box apart");
    }

    NGPhysWorldInit(&world);
    a = NGPhysBodyCreateCircle(&world, 0, 0, FIX(300));
    b = NGPhysBodyCreateCircle(&world, FIX(400), FIX(400), FIX(300));
    NGCollision col;
    ASSERT_TRUE(NGPhysTestCollision(a, b, &col), "very large circles touch");
    ASSERT_NEAR(col.penetration, (fixed)((600.0 - 565.685) * 65536.0), 4000, "large penetration");
}

static void test_broadphase_finds_every_pair(void) {
    static PairLog log;
    static NGPhysWorld world;
    unsigned seed = 12345;
    for (int round = 0; round < 200; round++) {
        NGPhysWorldInit(&world);
        log.world = &world;
        /* Triggers stay where they are put, so pairs can be predicted */
        for (int i = 0; i < NG_PHYS_MAX_BODIES; i++) {
            seed = seed * 1103515245u + 12345u;
            fixed x = (fixed)((seed >> 8) % (400u << 16)) - FIX(100);
            seed = seed * 1103515245u + 12345u;
            fixed y = (fixed)((seed >> 8) % (200u << 16)) - FIX(50);
            NGBodyHandle b = (i & 1) ? NGPhysBodyCreateCircle(&world, x, y, FIX(5 + (i % 13)))
                                     : NGPhysBodyCreateAABB(&world, x, y, FIX(9), FIX(2 + (i % 7)));
            NGPhysBodySetFlags(b, NG_BODY_TRIGGER);
            NGPhysBodySetLayer(b, (u8)(1 << (i % 3)), (u8)(1 << ((i / 3) % 3)));
            if (i % 5 == round % 5)
                NGPhysBodyDestroy(b);
        }
        for (int frame = 0; frame < 2; frame++) {
            memset(log.seen, 0, sizeof(log.seen));
            NGPhysWorldUpdate(&world, log_pair, &log);
            for (int i = 0; i < NG_PHYS_MAX_BODIES; i++) {
                for (int j = i + 1; j < NG_PHYS_MAX_BODIES; j++) {
                    int expect = NGPhysTestCollision(&world.bodies[i], &world.bodies[j], NULL);
                    ASSERT_TRUE(log.seen[i][j] == expect, "each touching pair once");
                }
            }
        }
    }
    ASSERT_TRUE(log.count > 100, "the test has pairs to find");
}

static void test_small_world(void) {
    static u8 memory[600];
    memset(memory, 0x5A, sizeof(memory));
    NGArena arena;
    NGArenaInit(&arena, memory, sizeof(memory));
    NGPhysWorldHandle world = NGPhysWorldCreateIn(&arena, 3);
    u32 end = sizeof(memory) - NGArenaRemaining(&arena);
    ASSERT_TRUE(world != 0, "a world in an arena");
    for (int i = 0; i < 3; i++)
        ASSERT_TRUE(NGPhysBodyCreateCircle(world, FIX(i * 10), 0, FIX(6)) != 0, "it has room");
    ASSERT_TRUE(NGPhysBodyCreateCircle(world, 0, 0, FIX(6)) == 0, "and no more than that");
    NGPhysWorldUpdate(world, 0, 0);
    NGPhysWorldReset(world);
    int written = 0;
    for (u32 i = end; i < sizeof(memory); i++)
        written += memory[i] != 0x5A;
    ASSERT_TRUE(written == 0, "it leaves the memory after it alone");
    ASSERT_TRUE(NGPhysWorldCreateIn(&arena, 32) == 0, "no world if there is no room");
}

int main(void) {
    test_fix_mul();
    test_fix_div();
    test_trig_and_vec();
    test_physics_collisions();
    test_distances();
    test_far_apart_circles_do_not_collide();
    test_broadphase_finds_every_pair();
    test_small_world();

    if (g_failures > 0) {
        fprintf(stderr, "FAILED: %d assertion(s) failed\n", g_failures);
        return 1;
    }
    printf("PASS: test_math\n");
    return 0;
}
