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

#include <ng_audio.h>
#include <ng_copper.h>
#include <ng_sprite.h>
#include <dynlight.h>
#include <rig.h>
#include <scaler3d.h>
#include <flipbook.h>

/* Stubs for HAL timer & palette queue calls referenced by ng_copper.c / dynlight.c */
void NGTimerDisable(void) {}
extern volatile const NGCopperCmd *ng_copper_pending;
extern const u16 ng_copper_intro;
static u8 stub_queued_pal_id = 0;
static NGColor stub_queued_pal[NG_PAL_SIZE];
NGColor *NGPalQueueAlloc(u8 palette) {
    stub_queued_pal_id = palette;
    return stub_queued_pal;
}
void NGPalQueueSet(u8 palette, const NGColor colors[NG_PAL_SIZE]) {
    stub_queued_pal_id = palette;
    for (int i = 0; i < NG_PAL_SIZE; i++) {
        stub_queued_pal[i] = colors[i];
    }
}
void NGPalSet(u8 palette, const NGColor colors[NG_PAL_SIZE]) {
    NGPalQueueSet(palette, colors);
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

static u16 stub_graphic_frame = 0xFFFF;
static u16 stub_graphic_frame_calls = 0;
void NGGraphicSetFrame(struct NGGraphic *g, u16 frame) {
    (void)g;
    stub_graphic_frame = frame;
    stub_graphic_frame_calls++;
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

/* What _timer in crt0.s does with a list */
typedef struct {
    u32 target;
    u16 val;
    u16 line;
} CopperEvent;

static u8 run_copper(const NGCopperCmd *cmd, CopperEvent *events, u8 max) {
    u32 latch = (u32)ng_copper_intro + 1; /* Loaded by the LSPC when VBlank starts */
    u32 now = 0;
    u32 next = latch;
    u8 count = 0;

    for (;;) {
        now += next;
        next = latch;
        do {
            if (cmd->op == NG_COPPER_OP_END && cmd->addr == 0)
                return count;
            if (cmd->op != NG_COPPER_OP_WAIT && count < max) {
                CopperEvent *e = &events[count++];
                e->target = ((u32)cmd->op << 16) | cmd->addr;
                e->val = cmd->val;
                e->line = (u16)((now + 30) / NG_COPPER_TICKS_PER_LINE - 39);
            }
        } while ((cmd++)->wait == 0);
        latch = (u32)cmd[-1].wait + 1;
    }
}

static void test_copper_abi_and_builder(void) {
    /* Verify exact 8-byte struct layout expected by crt0.s _timer ISR */
    ASSERT_EQ(sizeof(NGCopperCmd), 8, "NGCopperCmd must be 8 bytes");
    ASSERT_EQ(offsetof(NGCopperCmd, op), 0, "op at offset 0");
    ASSERT_EQ(offsetof(NGCopperCmd, addr), 2, "addr at offset 2");
    ASSERT_EQ(offsetof(NGCopperCmd, val), 4, "val at offset 4");
    ASSERT_EQ(offsetof(NGCopperCmd, wait), 6, "wait at offset 6");

    NGCopperCmd b0[24];
    NGCopperCmd b1[24];
    NGCopperList list;
    NGCopperListInit(&list, b0, b1, 24);
    NGCopperBegin(&list, 10, NG_COPPER_RESET_PALBANK | NG_COPPER_RESET_SHADOW);

    ASSERT_EQ(NGCopperSetBackdrop(&list, 0x0123), 1, "emit backdrop");
    ASSERT_EQ(NGCopperSetPalBank(&list, 1), 1, "emit palbank");
    ASSERT_EQ(NGCopperSetShadow(&list, 1), 1, "emit shadow");
    ASSERT_EQ(NGCopperSetSpriteX(&list, 120, -32), 1, "emit sprite X");
    ASSERT_EQ(NGCopperSetSpriteY(&list, 120, 104, 8), 1, "emit sprite Y");
    ASSERT_EQ(NGCopperSetSpriteShrink(&list, 120, 15, 128), 1, "emit sprite shrink");
    ASSERT_EQ(NGCopperAdvanceLines(&list, 2), 1, "advance 2 lines");
    ASSERT_EQ(NGCopperSetPalColor(&list, 17, 3, 0x7FFF), 1, "emit pal color");
    ASSERT_EQ(NGCopperAdvanceLines(&list, 200), 1, "advance 200 lines");
    ASSERT_EQ(NGCopperAdvanceLines(&list, 5), 1, "advance 5 more lines");
    ASSERT_EQ(NGCopperSetPalBank(&list, 0), 1, "emit palbank 0");
    ASSERT_EQ(NGCopperSetShadow(&list, 0), 1, "emit shadow off");
    ASSERT_EQ(NGCopperAdvanceLines(&list, 7), 0, "line 224 is below the picture");
    ASSERT_EQ(NGCopperSetBackdrop(&list, 1), 0, "nothing below the picture");
    NGCopperCommit(&list);
    ASSERT_EQ(ng_copper_pending == b0, 1, "Commit hands the list over");
    ASSERT_EQ(list.back_buf, 1, "Commit flips back_buf 0 -> 1");

    const struct {
        u32 target;
        u16 val;
        u16 line;
    } expected[] = {
        {0x00401FFE, 0x0123, 10},
        {0x003A000E, 0, 10},
        {0x003A0010, 0, 10},
        {0x80000000u + NG_SCB4_BASE + 120, NGSpriteSCB4(-32), 10},
        {0x80000000u + NG_SCB3_BASE + 120, NGSpriteSCB3(104, 8), 10},
        {0x80000000u + NG_SCB2_BASE + 120, 0x0F80, 10},
        {0x00400000 + (((17 << 4) | 3) << 1), 0x7FFF, 12},
        {0x003A001E, 0, 217},
        {0x003A0000, 0, 217},
    };
    CopperEvent events[24];
    u8 count = run_copper(b0, events, 24);
    ASSERT_EQ(count, 9, "9 writes");
    for (u8 i = 0; i < count && i < 9; i++) {
        ASSERT_EQ(events[i].target, expected[i].target, "bus address");
        ASSERT_EQ(events[i].val, expected[i].val, "value");
        ASSERT_EQ(events[i].line, expected[i].line, "line");
    }

    /* Two lists between VBlanks: the one that is shown must not be touched */
    const NGCopperCmd *shown = b0;
    ng_copper_pending = 0; /* As _vblank does */
    NGCopperBegin(&list, 0, NG_COPPER_RESET_NONE);
    NGCopperCommit(&list);
    ASSERT_EQ(ng_copper_pending == b1, 1, "second list is in the other buffer");
    NGCopperBegin(&list, 0, NG_COPPER_RESET_NONE);
    ASSERT_EQ(list.buf[list.back_buf] == shown, 0, "third list replaces the second");
    ASSERT_EQ(ng_copper_pending == 0, 1, "which will not be shown");

    /* Room for exactly the commands asked for, whatever the first line */
    NGCopperCmd small0[NG_COPPER_OVERHEAD + 2], small1[NG_COPPER_OVERHEAD + 2];
    NGCopperList slist;
    for (u16 start = 0; start < 224; start = (u16)(start + 223)) {
        NGCopperListInit(&slist, small0, small1, NG_COPPER_OVERHEAD + 2);
        NGCopperBegin(&slist, (u8)start, NG_COPPER_RESET_NONE);
        ASSERT_EQ(NGCopperSetBackdrop(&slist, 1), 1, "command 0 OK");
        ASSERT_EQ(NGCopperSetBackdrop(&slist, 2), 1, "command 1 OK");
        while (NGCopperSetBackdrop(&slist, 3)) {}
        NGCopperCommit(&slist);
        count = run_copper(small0, events, 24);
        ASSERT_EQ(count >= 2, 1, "both commands run");
        ASSERT_EQ(events[1].line, start, "in the first line");
    }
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

    /* H-flip awareness + custom target palette (for instanced actors / zones):
     * Place light strictly to the LEFT of an H-flipped sprite so its stored +X
     * front face (now facing left on screen) catches the light. */
    NGDynLightSetPoint(&world, 0, 20, 100, 32, 31, 24, 10, 200);
    NGDynLightApplyFlipped(&world, &mat, 100, 100, 55, 1, 0);
    ASSERT_EQ(stub_queued_pal_id, 55, "NGDynLightApplyFlipped queues explicit target palette");
    ASSERT_EQ(NGColorGetRed(stub_queued_pal[1]) > NGColorGetRed(stub_queued_pal[2]) + 10, 1,
              "H-flipped sprite lights stored +X front facet from a left-side light");

    /* Pre-quantized batch evaluation matches NGDynLightComputePalette bit-for-bit */
    NGDynLightPrepped prep;
    NGDynLightPrepMaterial(&mat, &prep);
    NGColor direct_pal[NG_PAL_SIZE], prep_pal[NG_PAL_SIZE];
    NGDynLightComputePalette(&world, &mat, 100, 100, direct_pal);
    NGDynLightComputePrepped(&world, &prep, 100, 100, prep_pal);
    for (u8 i = 0; i < NG_PAL_SIZE; i++) {
        ASSERT_EQ(prep_pal[i], direct_pal[i], "NGDynLightComputePrepped matches direct palette");
    }

    /* Diffuse-only prepped flipped evaluation matches direct flipped palette bit-for-bit */
    NGDynLightMaterial diff_mat = mat;
    diff_mat.specular = 0;
    NGDynLightPrepped diff_prep;
    NGDynLightPrepMaterial(&diff_mat, &diff_prep);
    NGColor diff_ref[NG_PAL_SIZE], diff_prep_pal[NG_PAL_SIZE];
    NGDynLightComputePaletteFlipped(&world, &diff_mat, 100, 100, 1, 0, diff_ref);
    NGDynLightComputePreppedFlipped(&world, &diff_prep, 100, 100, 1, 0, diff_prep_pal);
    for (u8 i = 0; i < NG_PAL_SIZE; i++) {
        ASSERT_EQ(diff_prep_pal[i], diff_ref[i],
                  "NGDynLightComputePreppedFlipped diffuse matches direct");
    }

    /* Exact 5-bit NeoGeo RGB5 50/50 palette blend (identity, odd/even carry, max white) */
    NGColor pa[NG_PAL_SIZE] = {0x8000u, NG_RGB(10, 11, 31), NG_RGB(0, 31, 15)};
    NGColor pb[NG_PAL_SIZE] = {0x8000u, NG_RGB(12, 13, 31), NG_RGB(31, 0, 16)};
    NGColor pm[NG_PAL_SIZE];
    NGDynLightBlendPal50(pm, pa, pb);
    ASSERT_EQ(pm[0], 0x8000u, "Blend preserves transparent slot 0");
    ASSERT_EQ(pm[1], NG_RGB(11, 12, 31), "Blend handles exact 5-bit odd/even carry and saturation");
    ASSERT_EQ(pm[2], NG_RGB(15, 15, 15), "Blend averages extremes without channel bleed");
}

/* The closest lamps shine, each always with the same light */
static void test_dynlight_lamps(void) {
    static const NGDynLamp lamps[5] = {{0, 50, 40, 31, 20, 10, 200},
                                       {100, 50, 40, 31, 20, 10, 200},
                                       {200, 50, 40, 31, 20, 10, 200},
                                       {300, 50, 40, 31, 20, 10, 200},
                                       {400, 50, 40, 31, 20, 10, 200}};
    NGDynLightWorld world;
    NGDynLightWorldInit(&world, 8, 8, 8);
    for (s16 x = -50; x < 500; x = (s16)(x + 7)) {
        NGDynLightSetLamps(&world, 2, 3, lamps, NULL, 5, x);
        s16 far = 0;
        for (u8 i = 2; i < 5; i++) {
            ASSERT_EQ(world.lights[i].active, 1, "all three shine");
            ASSERT_EQ((world.lights[i].x / 100) % 3, i - 2, "each lamp has one light");
            far = (s16)NG_MAX(far, abs(world.lights[i].x - x));
        }
        u8 closer = 0;
        for (u8 i = 0; i < 5; i++)
            closer = (u8)(closer + (abs(lamps[i].x - x) < far));
        ASSERT_EQ(closer <= 2, 1, "no other one is closer");
    }
    ASSERT_EQ(world.lights[0].active + world.lights[1].active + world.lights[5].active, 0,
              "the other lights belong to the game");

    u16 version = world.version;
    NGDynLightSetLamps(&world, 2, 3, lamps, NULL, 5, 498);
    ASSERT_EQ(world.version, version, "nothing changes");
    static const u8 bright[5] = {16, 16, 15, 0, 1};
    NGDynLightSetLamps(&world, 2, 3, lamps, bright, 5, 498);
    ASSERT_EQ(world.lights[4].r, 29, "a bit darker");
    ASSERT_EQ(world.lights[2].active, 0, "off");
    ASSERT_EQ(world.lights[3].r, 1, "almost");
    NGDynLightSetLamps(&world, 2, 3, lamps, NULL, 2, 0);
    ASSERT_EQ(world.lights[4].active, 0, "fewer lamps than lights");
}

/* A row of beams has the same light as each of its places */
static void test_dynlight_beams(void) {
    NGDynLightWorld world;
    NGDynLightWorldInit(&world, 6, 6, 8);
    NGDynLightSetPoint(&world, 0, 100, 100, 40, 20, 10, 4, 200);
    u16 wrong = 0, lit = 0;
    for (s16 i = 0; i < 300; i++) {
        NGDynLightBeams beams = {.every = (u16)((i % 5) ? 60 + i : 0),
                                 .width = (u16)(20 + i % 40),
                                 .edge = (u8)(i % 17),
                                 .lean = (s8)(i % 9 - 4),
                                 .x = (s16)(i * 11 - 900),
                                 .top = 20,
                                 .bottom = 200,
                                 .r = 20,
                                 .g = 12,
                                 .b = 5};
        NGDynLightSetBeams(&world, &beams);
        s16 x = (s16)(i * 3 - 400), y = (s16)(i % 220);
        u16 row[24];
        NGDynLightLevelRow(&world, x, y, 16, 24, row);
        for (u8 k = 0; k < 24; k++) {
            wrong += row[k] != NGDynLightLevelAt(&world, (s16)(x + k * 16), y);
            lit += NGDynLightBeamAt(&world, (s16)(x + k * 16), y) != 0;
        }
    }
    ASSERT_EQ(wrong, 0, "a row and its places");
    ASSERT_EQ(lit > 1000, 1, "there were beams");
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
    s16 head_x, head_y;
    NGVerletGetNode(&chain, 0, &head_x, &head_y);
    ASSERT_EQ(head_x, 179, "Verlet pinned head tracks anchor X");
    ASSERT_EQ(head_y, 80, "Verlet pinned head tracks anchor Y");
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

/* A rope works the same wherever in the world it hangs */
static void test_verlet_far_away(void) {
    static const s16 places[][2] = {{160, 80}, {5000, 300}, {-9000, 100}};
    s16 shape[3][2];
    for (u8 p = 0; p < 3; p++) {
        NGVerletChain chain;
        s16 x = places[p][0], y = places[p][1];
        NGVerletInit(&chain, 8, x, y, 10, 6);
        NGVerletImpulse(&chain, 32, 0);
        for (s16 f = 0; f < 60; f++) {
            NGVerletPinHead(&chain, (s16)(x + f * 40), y);
            NGVerletUpdate(&chain);
        }
        s16 head_x, head_y, tail_x, tail_y;
        NGVerletGetNode(&chain, 0, &head_x, &head_y);
        NGVerletGetNode(&chain, 7, &tail_x, &tail_y);
        ASSERT_EQ(head_x, x + 59 * 40, "Rope head X");
        ASSERT_EQ(head_y, y, "Rope head Y");
        shape[p][0] = (s16)(tail_x - head_x);
        shape[p][1] = (s16)(tail_y - head_y);
        ASSERT_EQ(shape[p][0], shape[0][0], "Rope shape X does not depend on the place");
        ASSERT_EQ(shape[p][1], shape[0][1], "Rope shape Y does not depend on the place");
    }

    /* A jump of the head takes the rope along */
    NGVerletChain chain;
    NGVerletInit(&chain, 4, 0, 0, 10, 6);
    NGVerletPinHead(&chain, 20000, -300);
    s16 x, y;
    NGVerletGetNode(&chain, 3, &x, &y);
    ASSERT_EQ(x, 20000, "Rope follows a jump, X");
    ASSERT_EQ(y, -270, "Rope follows a jump, Y");
}

static void test_ik_far_target(void) {
    angle_t a1, a2;
    NGRigSolveIK2(0, 0, 2000, 300, 40, 40, 1, &a1, &a2);
    ASSERT_EQ(a1, NGAtan2(300, 2000), "Reaching for something far away points at it");
    ASSERT_EQ(a2, a1, "with a straight limb");
}

/* Things far to the side must not appear on the screen */
static void test_scaler3d_far_aside(void) {
    NG3DCamera cam;
    NG3DCameraInit(&cam, 92);
    NG3DProjected p;
    u16 seen = 0;
    for (s32 x = 2000; x <= 32000; x += 250) {
        for (s32 z = 8; z < 255; z += 7) {
            seen += NG3DProject(&cam, (s16)x, 20, z, 256, &p);
            seen += NG3DProject(&cam, (s16)-x, 20, z, 256, &p);
        }
    }
    cam.x = -20000;
    seen += NG3DProject(&cam, 32000, 20, 40, 256, &p);
    cam.roll = 32;
    cam.x = 0;
    seen += NG3DProject(&cam, 30000, 20, 100, 256, &p);
    ASSERT_EQ(seen, 0, "No phantoms from objects far to the side");
}

static void test_scaler3d_and_flipbook(void) {
    /* 1. 3D Super-Scaler projection monotonicity & culling */
    NG3DCamera cam;
    NG3DCameraInit(&cam, 92);
    cam.x = 0;
    cam.y = 20;
    cam.z = 100;

    NG3DProjected near_p, far_p, clipped;
    ASSERT_EQ(NG3DProject(&cam, 40, 20, 102, 256, &clipped), 0, "Behind near plane culled");
    ASSERT_EQ(NG3DProject(&cam, 40, 20, 400, 256, &clipped), 0, "Beyond far plane culled");
    ASSERT_EQ(NG3DProject(&cam, 40, 20, 132, 256, &near_p), 1, "Near point visible");
    ASSERT_EQ(NG3DProject(&cam, 40, 20, 228, 256, &far_p), 1, "Far point visible");

    ASSERT_EQ(near_p.screen_x, 200, "dz=32 projects wx=+40 to center(160)+40");
    ASSERT_EQ(near_p.screen_y, 92, "wy == cam.y projects onto horizon_y");
    ASSERT_EQ(near_p.shrink_v > far_p.shrink_v * 2, 1, "Near sprite scales larger than far sprite");
    ASSERT_EQ(far_p.screen_x < near_p.screen_x && far_p.screen_x > 160, 1,
              "Far point converges toward vanishing center");

    /* 2. Z-sorted scene emits strictly far-to-near */
    NG3DScene s3d;
    NG3DSceneBegin(&s3d, &cam);
    NG3DScenePush(&s3d, 0, 20, 132, 0x00010000u, 16, 256); /* Near */
    NG3DScenePush(&s3d, 0, 20, 220, 0x00030000u, 18, 256); /* Far */
    NG3DScenePush(&s3d, 0, 20, 170, 0x00020000u, 17, 256); /* Mid */

    stub_batch_count = 0;
    NG3DSceneFlush(&s3d);
    ASSERT_EQ(stub_batch_count, 3, "NG3DSceneFlush emits all 3 visible sprites");
    ASSERT_EQ(stub_batch[0].tile, 0x00030000u, "Farthest sprite drawn first");
    ASSERT_EQ(stub_batch[1].tile, 0x00020000u, "Mid-depth sprite drawn second");
    ASSERT_EQ(stub_batch[2].tile, 0x00010000u, "Nearest sprite drawn last (on top)");

    /* Ground-anchored 3D sprite places bottom edge at projected Y (screen_y = py - full_h) */
    NG3DSceneBegin(&s3d, &cam);
    NG3DScenePushGrounded(&s3d, 0, 20, 132, 0x00040000u, 19, 256);
    stub_batch_count = 0;
    NG3DSceneFlush(&s3d);
    ASSERT_EQ(stub_batch_count, 1, "NG3DScenePushGrounded emits sprite");
    ASSERT_EQ(stub_batch[0].y, 92 - 16, "Grounded sprite top sits full_h above horizon base");

    /* 3. 360-degree H-mirror turntable selection */
    u8 f = 0, hf = 0;
    NG3DSelectYawFrame(ANGLE_0, 5, &f, &hf);
    ASSERT_EQ(f, 0, "Yaw 0 selects front frame 0");
    ASSERT_EQ(hf, 0, "Yaw 0 unflipped");
    NG3DSelectYawFrame(ANGLE_90, 5, &f, &hf);
    ASSERT_EQ(f, 2, "Yaw 90 selects side frame 2");
    ASSERT_EQ(hf, 0, "Yaw 90 unflipped");
    NG3DSelectYawFrame(ANGLE_180, 5, &f, &hf);
    ASSERT_EQ(f, 4, "Yaw 180 selects back frame 4");
    ASSERT_EQ(hf, 0, "Yaw 180 pole unflipped");
    NG3DSelectYawFrame(ANGLE_270, 5, &f, &hf);
    ASSERT_EQ(f, 2, "Yaw 270 reuses side frame 2");
    ASSERT_EQ(hf, 1, "Yaw 270 sets hardware H-flip");

    /* 4. C-ROM Flipbook streamer (loop, once, ping-pong, speed & dirty optimization) */
    NGVisualAsset fake_asset;
    fake_asset.frame_count = 4;
    NGFlipbook fb;
    stub_graphic_frame_calls = 0;
    stub_graphic_frame = 0xFFFF;
    NGFlipbookInit(&fb, (struct NGGraphic *)1, &fake_asset, 128, NG_FLIPBOOK_LOOP);
    ASSERT_EQ(stub_graphic_frame, 0, "Flipbook init sets frame 0");
    ASSERT_EQ(NGFlipbookUpdate(&fb), 0, "Half-speed tick 1 keeps frame 0 (no redundant flush)");
    ASSERT_EQ(NGFlipbookUpdate(&fb), 1, "Half-speed tick 2 advances to frame 1");
    ASSERT_EQ(NGFlipbookGetFrame(&fb), 1, "Flipbook reports frame 1");
    ASSERT_EQ(stub_graphic_frame, 1, "Bound graphic updated to frame 1");
    for (int i = 0; i < 6; i++) {
        NGFlipbookUpdate(&fb);
    }
    ASSERT_EQ(NGFlipbookGetFrame(&fb), 0, "Loop mode wraps cleanly back to frame 0");

    /* Ping-pong reversal check */
    NGFlipbookInit(&fb, NULL, &fake_asset, 256, NG_FLIPBOOK_PINGPONG);
    NGFlipbookUpdate(&fb); /* 1 */
    NGFlipbookUpdate(&fb); /* 2 */
    NGFlipbookUpdate(&fb); /* 3 -> flips dir to -1 */
    ASSERT_EQ(NGFlipbookGetFrame(&fb), 3, "Ping-pong reaches last frame");
    NGFlipbookUpdate(&fb); /* 2 */
    ASSERT_EQ(NGFlipbookGetFrame(&fb), 2, "Ping-pong reverses cleanly");

    /* Once mode completion check */
    NGFlipbookInit(&fb, NULL, &fake_asset, 256, NG_FLIPBOOK_ONCE);
    for (int i = 0; i < 5; i++) {
        NGFlipbookUpdate(&fb);
    }
    ASSERT_EQ(NGFlipbookGetFrame(&fb), 3, "Once mode clamps at final frame");
    ASSERT_EQ(NGFlipbookIsFinished(&fb), 1, "Once mode sets finished flag");

    /* 5. NGAudioBeat telemetry struct sanity */
    NGAudioBeat beat = {3, 1, 0, 1, 1, 0};
    ASSERT_EQ(beat.beat, 3, "NGAudioBeat beat field");
    ASSERT_EQ(beat.fm_hit + beat.drum_hit + beat.ssg_hit, 2, "NGAudioBeat hit flags");
}

int main(void) {
    test_copper_abi_and_builder();
    test_dynlight_normal_shading();
    test_dynlight_lamps();
    test_dynlight_beams();
    test_rig_fk_ik_and_verlet();
    test_verlet_far_away();
    test_ik_far_target();
    test_scaler3d_far_aside();
    test_scaler3d_and_flipbook();

    if (g_failures > 0) {
        fprintf(stderr, "test_phase4: %d failure(s)\n", g_failures);
        return 1;
    }
    printf("test_phase4: all assertions passed\n");
    return 0;
}
