/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * Host-compiled unit tests for Phase 4 SDK modules:
 * - NeoCopper command-list builder & ABI layout (ng_copper.c)
 */

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

#include <ng_copper.h>
#include <ng_sprite.h>
#include <dynlight.h>
#include <rig.h>

/* Stubs for HAL timer & palette queue calls referenced by ng_copper.c / dynlight.c */
static u8 stub_timer_enabled = 0;
u8 NGTimerIsEnabled(void) {
    return stub_timer_enabled;
}
void NGTimerEnableMode(u8 mode_flags) {
    (void)mode_flags;
    stub_timer_enabled = 1;
}
void NGTimerDisable(void) {
    stub_timer_enabled = 0;
}
static u8 stub_queued_pal_id = 0;
static NGColor stub_queued_pal[NG_PAL_SIZE];
void NGPalQueueSet(u8 palette, const NGColor colors[NG_PAL_SIZE]) {
    stub_queued_pal_id = palette;
    for (int i = 0; i < NG_PAL_SIZE; i++) {
        stub_queued_pal[i] = colors[i];
    }
}

typedef struct {
    s16 x, y;
    u32 tile;
    u8 pal, sh, sv;
} StubBatchCall;
static StubBatchCall stub_batch[64];
static u8 stub_batch_count = 0;

u8 NGSpriteBatchPushScaled(s16 screen_x, s16 screen_y, u32 scb1_entry, u8 palette, u8 shrink_h,
                           u8 shrink_v) {
    if (stub_batch_count < 64) {
        stub_batch[stub_batch_count].x = screen_x;
        stub_batch[stub_batch_count].y = screen_y;
        stub_batch[stub_batch_count].tile = scb1_entry;
        stub_batch[stub_batch_count].pal = palette;
        stub_batch[stub_batch_count].sh = shrink_h;
        stub_batch[stub_batch_count].sv = shrink_v;
        stub_batch_count++;
        return 1;
    }
    return 0;
}

static int g_failures = 0;

#define ASSERT_EQ(actual, expected, msg)                                                           \
    do {                                                                                           \
        long _a = (long)(actual);                                                                  \
        long _e = (long)(expected);                                                                \
        if (_a != _e) {                                                                            \
            fprintf(stderr, "FAIL [%s:%d]: %s (got %ld, expected %ld)\n", __FILE__, __LINE__, msg, \
                    _a, _e);                                                                       \
            g_failures++;                                                                          \
        }                                                                                          \
    } while (0)

static void test_copper_abi_and_builder(void) {
    /* Verify exact 8-byte struct layout expected by crt0.s _timer ISR */
    ASSERT_EQ(sizeof(NGCopperCmd), 8, "NGCopperCmd must be 8 bytes");
    ASSERT_EQ(offsetof(NGCopperCmd, op), 0, "op at offset 0");
    ASSERT_EQ(offsetof(NGCopperCmd, addr), 2, "addr at offset 2");
    ASSERT_EQ(offsetof(NGCopperCmd, val), 4, "val at offset 4");
    ASSERT_EQ(offsetof(NGCopperCmd, wait), 6, "wait at offset 6");

    NGCopperCmd b0[16];
    NGCopperCmd b1[16];
    NGCopperList list;
    NGCopperListInit(&list, b0, b1, 16);
    NGCopperBegin(&list, 10, NG_COPPER_RESET_PALBANK | NG_COPPER_RESET_SHADOW);

    /* Multi-op same scanline chaining (wait = 0 until NGCopperAdvanceLines) */
    ASSERT_EQ(NGCopperSetBackdrop(&list, 0x0123), 1, "emit backdrop");
    ASSERT_EQ(NGCopperSetPalBank(&list, 1), 1, "emit palbank");
    ASSERT_EQ(NGCopperSetShadow(&list, 1), 1, "emit shadow");
    ASSERT_EQ(NGCopperSetSpriteX(&list, 120, -32), 1, "emit sprite X");
    ASSERT_EQ(NGCopperSetSpriteY(&list, 120, 104, 8), 1, "emit sprite Y");
    ASSERT_EQ(NGCopperSetSpriteShrink(&list, 120, 15, 128), 1, "emit sprite shrink");
    ASSERT_EQ(NGCopperAdvanceLines(&list, 2), 1, "advance 2 lines");

    ASSERT_EQ(list.write_idx, 6, "6 commands emitted before split wait");
    ASSERT_EQ(b0[0].op, NG_COPPER_OP_PAL, "cmd 0 is OP_PAL");
    ASSERT_EQ(b0[0].addr, 0x1FFE, "backdrop addr == 0x1FFE");
    ASSERT_EQ(b0[0].val, 0x0123, "backdrop val");
    ASSERT_EQ(b0[0].wait, 0, "cmd 0 chains to cmd 1 on same scanline");

    ASSERT_EQ(b0[1].op, NG_COPPER_OP_PALBANK, "cmd 1 is OP_PALBANK");
    ASSERT_EQ(b0[1].val, 1, "palbank 1");
    ASSERT_EQ(b0[1].wait, 0, "cmd 1 chains on same scanline");

    ASSERT_EQ(b0[2].op, NG_COPPER_OP_SHADOW, "cmd 2 is OP_SHADOW");
    ASSERT_EQ(b0[2].val, 1, "shadow on");

    ASSERT_EQ(b0[3].op, NG_COPPER_OP_VRAM, "cmd 3 is OP_VRAM");
    ASSERT_EQ(b0[3].addr, NG_SCB4_BASE + 120, "SCB4 addr");
    ASSERT_EQ(b0[3].val, NGSpriteSCB4(-32), "SCB4 value for -32");

    ASSERT_EQ(b0[4].addr, NG_SCB3_BASE + 120, "SCB3 addr");
    ASSERT_EQ(b0[4].val, NGSpriteSCB3(104, 8), "SCB3 value");

    ASSERT_EQ(b0[5].addr, NG_SCB2_BASE + 120, "SCB2 addr");
    ASSERT_EQ(b0[5].val, 0x0F80, "SCB2 shrink (15, 128)");
    ASSERT_EQ(b0[5].wait, 2 * NG_COPPER_TICKS_PER_LINE, "cmd 5 carries 2-line wait");

    /* Wait splitting > NG_COPPER_MAX_WAIT_LINES (160): e.g. 200 lines -> 160 + 40 */
    ASSERT_EQ(NGCopperSetPalColor(&list, 17, 3, 0x7FFF), 1, "emit pal color");
    ASSERT_EQ(b0[6].addr, (((17 << 4) | 3) << 1), "palette 17 color 3 byte offset");
    ASSERT_EQ(NGCopperAdvanceLines(&list, 200), 1, "advance 200 lines splits cleanly");
    ASSERT_EQ(list.write_idx, 8, "split wait added 1 extra OP_WAIT hop");
    ASSERT_EQ(b0[6].wait, 160 * NG_COPPER_TICKS_PER_LINE, "first hop == 160 lines");
    ASSERT_EQ(b0[7].op, NG_COPPER_OP_WAIT, "second hop is OP_WAIT");
    ASSERT_EQ(b0[7].wait, 40 * NG_COPPER_TICKS_PER_LINE, "second hop == 40 lines");

    /* Buffer overflow guard reserves final OP_END slot */
    NGCopperCmd small0[3], small1[3];
    NGCopperList slist;
    NGCopperListInit(&slist, small0, small1, 3);
    NGCopperBegin(&slist, 0, NG_COPPER_RESET_NONE);
    ASSERT_EQ(NGCopperSetBackdrop(&slist, 1), 1, "slot 0 OK");
    ASSERT_EQ(NGCopperSetBackdrop(&slist, 2), 1, "slot 1 OK");
    ASSERT_EQ(NGCopperSetBackdrop(&slist, 3), 0, "slot 2 reserved for OP_END");
    NGCopperCommit(&slist);
    ASSERT_EQ(small0[2].op, NG_COPPER_OP_END, "Commit writes OP_END at slot 2");
    ASSERT_EQ(slist.back_buf, 1, "Commit flips back_buf 0 -> 1");
    ASSERT_EQ(stub_timer_enabled, 1, "Commit enables timer");
}

static void test_dynlight_normal_shading(void) {
    NGDynLightWorld world;
    NGDynLightWorldInit(&world, 4, 4, 4);

    /* Material with 3 orthogonal facets: right (+X), left (-X), front (+Z) */
    NGDynLightMaterial mat = {
        .palette = 24,
        .bucket_count = 3,
        .specular = 24,
        ._pad = 0,
        .buckets =
            {
                {28, 28, 28, 127, 0, 0},  /* index 1: faces right (+X) */
                {28, 28, 28, -127, 0, 0}, /* index 2: faces left (-X) */
                {28, 28, 28, 0, 0, 127},  /* index 3: faces viewer (+Z) */
            },
    };

    /* Place bright warm light strictly to the RIGHT of the object */
    NGDynLightSetPoint(&world, 0, 180, 100, 32, 31, 24, 10, 200);
    NGDynLightApply(&world, &mat, 100, 100);

    ASSERT_EQ(stub_queued_pal_id, 24, "NGDynLightApply queues target palette");
    ASSERT_EQ(stub_queued_pal[0], 0x8000, "Palette slot 0 stays 0x8000 reference");

    u8 right_r = NGColorGetRed(stub_queued_pal[1]);
    u8 left_r = NGColorGetRed(stub_queued_pal[2]);
    u8 right_b = NGColorGetBlue(stub_queued_pal[1]);
    ASSERT_EQ(right_r > left_r + 10, 1, "Right-facing facet lit much brighter than left facet");
    ASSERT_EQ(right_r > right_b, 1, "Warm light tints red channel higher than blue");

    /* Move light beyond radius: all facets must fall back to ambient only */
    NGDynLightSetPoint(&world, 0, 500, 100, 32, 31, 31, 31, 100);
    NGColor amb_pal[NG_PAL_SIZE];
    NGDynLightComputePalette(&world, &mat, 100, 100, amb_pal);
    ASSERT_EQ(amb_pal[1], amb_pal[2], "Out-of-radius light leaves opposite facets equal (ambient)");

    /* Direct front-on light should trigger Blinn-Phong specular boost on +Z facet */
    NGDynLightSetPoint(&world, 0, 100, 100, 48, 31, 31, 31, 200);
    NGColor spec_pal[NG_PAL_SIZE];
    NGDynLightComputePalette(&world, &mat, 100, 100, spec_pal);
    ASSERT_EQ(NGColorGetRed(spec_pal[3]) >= 28, 1, "Front-facing facet catches bright specular");
}

static void test_rig_fk_ik_and_verlet(void) {
    /* 1. Hierarchical FK propagation & rotation inheritance */
    NGRig rig;
    NGRigInit(&rig);
    s8 p0 = NGRigAddPart(&rig, NG_RIG_NO_PARENT, 20, 0x00010000u, 16);
    s8 p1 = NGRigAddPart(&rig, p0, 20, 0x00020000u, 17);
    ASSERT_EQ(p0, 0, "Root part gets index 0");
    ASSERT_EQ(p1, 1, "Child part gets index 1");

    /* p0 points +X (angle 0), p1 turns +90 deg (angle 64) -> world angle 64 (+Y) */
    NGRigSetPartAngle(&rig, 0, ANGLE_0, 0);
    NGRigSetPartAngle(&rig, 1, ANGLE_90, 1);
    NGRigUpdate(&rig, 100, 50);

    ASSERT_EQ(rig.parts[0].world_x, 120, "FK root part X = 100 + 20");
    ASSERT_EQ(rig.parts[0].world_y, 50, "FK root part Y = 50");
    ASSERT_EQ(rig.parts[1].world_x, 120, "FK child part X inherits parent X");
    ASSERT_EQ(rig.parts[1].world_y, 70, "FK child part Y = 50 + 20 (+Y)");

    /* 2. Analytical 2-bone IK solver: reachable target (40, 0) with L1=40, L2=40 */
    angle_t a1 = 0, a2 = 0;
    NGRigSolveIK2(100, 100, 140, 100, 40, 40, 1, &a1, &a2);
    s16 ex = (s16)(100 + (s16)(((s32)40 * (s16)(NGCos(a1) >> 8)) >> 8));
    s16 ey = (s16)(100 + (s16)(((s32)40 * (s16)(NGSin(a1) >> 8)) >> 8));
    s16 hx = (s16)(ex + (s16)(((s32)40 * (s16)(NGCos(a2) >> 8)) >> 8));
    s16 hy = (s16)(ey + (s16)(((s32)40 * (s16)(NGSin(a2) >> 8)) >> 8));
    ASSERT_EQ(abs(hx - 140) <= 3, 1, "IK2 hand X reaches target within 3px");
    ASSERT_EQ(abs(hy - 100) <= 3, 1, "IK2 hand Y reaches target within 3px");
    ASSERT_EQ(ey > 120, 1, "IK2 bend_dir +1 bows elbow in +Y direction");

    /* Opposite bend direction (-1) must bow elbow on the other side */
    angle_t b1 = 0, b2 = 0;
    NGRigSolveIK2(100, 100, 140, 100, 40, 40, -1, &b1, &b2);
    s16 ey_neg = (s16)(100 + (s16)(((s32)40 * (s16)(NGSin(b1) >> 8)) >> 8));
    ASSERT_EQ(ey_neg < 80, 1, "IK2 bend_dir -1 bows elbow in -Y direction");

    /* Out-of-reach target extends straight along target ray */
    angle_t ext1 = 0, ext2 = 0;
    NGRigSolveIK2(100, 100, 300, 100, 40, 40, 1, &ext1, &ext2);
    ASSERT_EQ(ext1, ANGLE_0, "Out-of-reach IK2 upper limb aims at target");
    ASSERT_EQ(ext2, ANGLE_0, "Out-of-reach IK2 lower limb aims at target");

    /* 3. Verlet chain simulation & batch submission */
    NGVerletChain chain;
    NGVerletInit(&chain, 8, 160, 80, 10, 6);
    NGVerletImpulse(&chain, 32, 0);
    for (int f = 0; f < 20; f++) {
        NGVerletPinHead(&chain, (s16)(160 + f), 80);
        NGVerletUpdate(&chain);
    }
    ASSERT_EQ(chain.nodes[0].x >> NG_VERLET_SHIFT, 179, "Verlet pinned head tracks anchor X");
    ASSERT_EQ(chain.nodes[0].y >> NG_VERLET_SHIFT, 80, "Verlet pinned head tracks anchor Y");
    /* Verify segment length constraint stays near rest length (10px = 160 in 12.4) */
    s16 seg_dx = (s16)((chain.nodes[1].x - chain.nodes[0].x) >> NG_VERLET_SHIFT);
    s16 seg_dy = (s16)((chain.nodes[1].y - chain.nodes[0].y) >> NG_VERLET_SHIFT);
    u16 seg_d = NGSqrt((u32)(seg_dx * seg_dx + seg_dy * seg_dy));
    ASSERT_EQ(seg_d >= 8 && seg_d <= 12, 1, "Verlet distance constraint preserves segment length");

    stub_batch_count = 0;
    NGRigDrawBatch(&rig, 0, 0);
    ASSERT_EQ(stub_batch_count, 2, "NGRigDrawBatch emits 1 batch sprite per visible part");

    stub_batch_count = 0;
    NGVerletDrawBatch(&chain, 0, 0, 0x00100000u, 20, 0x00200000u, 21, 14, 7);
    ASSERT_EQ(stub_batch_count, 7, "NGVerletDrawBatch emits count-1 sprites");
    ASSERT_EQ(stub_batch[0].sh, 14, "Verlet head sprite uses head_shrink_h");
    ASSERT_EQ(stub_batch[6].sh, 7, "Verlet tip sprite tapers to tail_shrink_h");
    ASSERT_EQ(stub_batch[6].pal, 21, "Verlet tip sprite uses tip_pal");
}

int main(void) {
    test_copper_abi_and_builder();
    test_dynlight_normal_shading();
    test_rig_fk_ik_and_verlet();

    if (g_failures > 0) {
        fprintf(stderr, "test_phase4: %d failure(s)\n", g_failures);
        return 1;
    }
    printf("test_phase4: all assertions passed\n");
    return 0;
}
