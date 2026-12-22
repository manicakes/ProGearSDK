/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * Host-compiled unit tests for Phase 3C modules:
 * - Core xorshift32 PRNG (ng_rand.c)
 * - HAL input ring buffer, Any queries, buffering, and fighting-game motions (ng_input.c)
 * - Generational 16-bit NGHandle helpers (ng_types.h)
 */

#include <stdio.h>
#include <stdlib.h>

#include <ng_types.h>
#include <ng_math.h>
#include <ng_rand.h>
#include <ng_input.h>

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

#define ASSERT_TRUE(cond, msg)                                              \
    do {                                                                    \
        if (!(cond)) {                                                      \
            fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, msg); \
            g_failures++;                                                   \
        }                                                                   \
    } while (0)

static void test_handles(void) {
    ASSERT_EQ(NGHandleIsValid(NG_INVALID_HANDLE), 0, "NG_INVALID_HANDLE is invalid");
    ASSERT_EQ(NGHandleIsValid(0), 0, "Zero handle (gen=0) is invalid");

    NGHandle h = NGHandleMake(42, 1);
    ASSERT_EQ(NGHandleIsValid(h), 1, "Constructed handle is valid");
    ASSERT_EQ(NGHandleIndex(h), 42, "NGHandleIndex extracts index");
    ASSERT_EQ(NGHandleGen(h), 1, "NGHandleGen extracts gen");

    ASSERT_EQ(NGHandleNextGen(1), 2, "NGHandleNextGen increments normally");
    ASSERT_EQ(NGHandleNextGen(254), 255, "NGHandleNextGen reaches 255");
    ASSERT_EQ(NGHandleNextGen(255), 1, "NGHandleNextGen wraps 255 -> 1 skipping 0");
    ASSERT_EQ(NGHandleNextGen(0), 1, "NGHandleNextGen advances 0 -> 1");
}

static void test_rand(void) {
    /* Zero seed must substitute non-zero default seed */
    NGRandSeed(0);
    ASSERT_EQ(NGRandGetSeed(), (long)NG_RAND_DEFAULT_SEED, "NGRandSeed(0) uses default seed");
    u32 first_default = NGRand32();
    ASSERT_TRUE(first_default != 0, "NGRand32 never returns 0");

    /* Deterministic sequence */
    NGRandSeed(0x12345678u);
    u32 seq1[8];
    for (int i = 0; i < 8; i++) {
        seq1[i] = NGRand32();
        ASSERT_TRUE(seq1[i] != 0, "NGRand32 output is non-zero");
    }
    NGRandSeed(0x12345678u);
    for (int i = 0; i < 8; i++) {
        ASSERT_EQ((long)NGRand32(), (long)seq1[i], "NGRandSeed replays exact sequence");
    }

    /* Range edge cases */
    ASSERT_EQ(NGRandRange(5, 5), 5, "NGRandRange(5, 5) == 5");
    ASSERT_EQ(NGRandRange(10, 3), 10, "NGRandRange(min > max) returns min");
    ASSERT_EQ(NGRandRangeFix(FIX(7), FIX(7)), FIX(7), "NGRandRangeFix equal returns min");
    ASSERT_EQ(NGRandRangeFix(FIX(7), FIX(2)), FIX(7), "NGRandRangeFix(min > max) returns min");

    /* Small signed range [-3, 3]: all 7 buckets must be hit and stay in bounds */
    u8 seen[7] = {0};
    for (int i = 0; i < 1000; i++) {
        s16 v = NGRandRange(-3, 3);
        ASSERT_TRUE(v >= -3 && v <= 3, "NGRandRange(-3, 3) stays within bounds");
        seen[v + 3] = 1;
    }
    for (int i = 0; i < 7; i++) {
        ASSERT_EQ(seen[i], 1, "NGRandRange(-3, 3) covers all inclusive buckets");
    }

    /* Large signed range (> 32767 span) checks against signed 16-bit offset wraparound */
    int saw_neg = 0, saw_pos = 0;
    for (int i = 0; i < 500; i++) {
        s16 v = NGRandRange(-20000, 20000);
        ASSERT_TRUE(v >= -20000 && v <= 20000, "NGRandRange(-20000, 20000) in bounds");
        if (v < -10000)
            saw_neg = 1;
        if (v > 10000)
            saw_pos = 1;
    }
    ASSERT_EQ(saw_neg, 1, "Large range produces negative values");
    ASSERT_EQ(saw_pos, 1, "Large range produces positive values");

    /* Full s16 span */
    int saw_full_lo = 0, saw_full_hi = 0;
    for (int i = 0; i < 500; i++) {
        s16 v = NGRandRange(-32768, 32767);
        if (v < -20000)
            saw_full_lo = 1;
        if (v > 20000)
            saw_full_hi = 1;
    }
    ASSERT_EQ(saw_full_lo, 1, "Full s16 range hits lower end");
    ASSERT_EQ(saw_full_hi, 1, "Full s16 range hits upper end");

    /* Fixed-point helpers */
    for (int i = 0; i < 500; i++) {
        fixed f = NGRandFixed();
        ASSERT_TRUE(f >= 0 && f < FIX_ONE, "NGRandFixed in [0, FIX_ONE)");

        fixed rf = NGRandRangeFix(FIX(-10), FIX(10));
        ASSERT_TRUE(rf >= FIX(-10) && rf < FIX(10), "NGRandRangeFix in [min, max)");
    }
}

static void feed_seq(u8 player, const u16 *frames, int count) {
    for (int i = 0; i < count; i++) {
        NGInputInject(player, frames[i]);
    }
}

static void test_input_queries_and_timers(void) {
    NGInputReset();

    /* Frame 1: press A */
    NGInputInject(NG_PLAYER_1, NG_BTN_A);
    ASSERT_EQ(NGInputHeld(NG_PLAYER_1, NG_BTN_A), 1, "A held");
    ASSERT_EQ(NGInputHeld(NG_PLAYER_1, NG_BTN_A | NG_BTN_B), 0, "A&B not both held");
    ASSERT_EQ(NGInputHeldAny(NG_PLAYER_1, NG_BTN_A | NG_BTN_B), 1, "A|B HeldAny true");
    ASSERT_EQ(NGInputPressed(NG_PLAYER_1, NG_BTN_A), 1, "A pressed");
    ASSERT_EQ(NGInputPressed(NG_PLAYER_1, NG_BTN_A | NG_BTN_B), 0, "A&B not both pressed");
    ASSERT_EQ(NGInputPressedAny(NG_PLAYER_1, NG_BTN_A | NG_BTN_B), 1, "A|B PressedAny true");
    ASSERT_EQ(NGInputHeldFrames(NG_PLAYER_1, NG_BTN_A), 1, "A held 1 frame");

    /* Frame 2: hold A, press B */
    NGInputInject(NG_PLAYER_1, NG_BTN_A | NG_BTN_B);
    ASSERT_EQ(NGInputHeld(NG_PLAYER_1, NG_BTN_A | NG_BTN_B), 1, "A&B both held");
    ASSERT_EQ(NGInputPressed(NG_PLAYER_1, NG_BTN_A), 0, "A no longer newly pressed");
    ASSERT_EQ(NGInputPressed(NG_PLAYER_1, NG_BTN_B), 1, "B newly pressed");
    ASSERT_EQ(NGInputPressedAny(NG_PLAYER_1, NG_BTN_A | NG_BTN_B), 1, "PressedAny detects B");
    ASSERT_EQ(NGInputHeldFrames(NG_PLAYER_1, NG_BTN_A), 2, "A held 2 frames");
    ASSERT_EQ(NGInputHeldFrames(NG_PLAYER_1, NG_BTN_B), 1, "B held 1 frame");

    /* Frame 3: release both */
    NGInputInject(NG_PLAYER_1, 0);
    ASSERT_EQ(NGInputReleased(NG_PLAYER_1, NG_BTN_A | NG_BTN_B), 1, "A&B both released");
    ASSERT_EQ(NGInputReleasedAny(NG_PLAYER_1, NG_BTN_A | NG_BTN_C), 1, "ReleasedAny detects A");
    ASSERT_EQ(NGInputReleasedFrames(NG_PLAYER_1, NG_BTN_A), 2, "A released after 2 frames");
    ASSERT_EQ(NGInputReleasedFrames(NG_PLAYER_1, NG_BTN_B), 1, "B released after 1 frame");
    ASSERT_EQ(NGInputHeldFrames(NG_PLAYER_1, NG_BTN_A), 0, "A hold count reset on release");

    /* Frames 4 & 5: idle controller fast path clears release_frames */
    NGInputInject(NG_PLAYER_1, 0);
    ASSERT_EQ(NGInputReleasedFrames(NG_PLAYER_1, NG_BTN_A), 0,
              "A release_frames cleared next idle");
    ASSERT_EQ(NGInputReleasedFrames(NG_PLAYER_1, NG_BTN_B), 0,
              "B release_frames cleared next idle");
    NGInputInject(NG_PLAYER_1, 0);
    ASSERT_EQ(NGInputReleasedFrames(NG_PLAYER_1, NG_BTN_A), 0, "Idle skip keeps timers clean");
}

static void test_input_buffer_and_history(void) {
    NGInputReset();

    /* Press B on frame 0, then 5 neutral frames */
    NGInputInject(NG_PLAYER_1, NG_BTN_B | NG_BTN_A);
    ASSERT_EQ(NGInputBufferedPress(NG_PLAYER_1, NG_BTN_B, 6), 1,
              "Buffered press true on press frame");

    for (int i = 0; i < 5; i++) {
        NGInputInject(NG_PLAYER_1, 0);
        ASSERT_EQ(NGInputBufferedPress(NG_PLAYER_1, NG_BTN_B, 6), 1,
                  "Buffered press stays true within 6-frame window");
    }

    /* 6th frame after press: out of 6-frame window (press is now 6 frames ago, window checks 0..5) */
    NGInputInject(NG_PLAYER_1, 0);
    ASSERT_EQ(NGInputBufferedPress(NG_PLAYER_1, NG_BTN_B, 6), 0,
              "Buffered press expires after 6 frames");

    /* Consume only B, leaving A buffered */
    NGInputInject(NG_PLAYER_1, NG_BTN_A | NG_BTN_B);
    NGInputInject(NG_PLAYER_1, 0);
    ASSERT_EQ(NGInputBufferedPress(NG_PLAYER_1, NG_BTN_B, 4), 1, "B buffered before consume");
    ASSERT_EQ(NGInputBufferedPress(NG_PLAYER_1, NG_BTN_A, 4), 1, "A buffered before consume");
    NGInputConsumeBuffer(NG_PLAYER_1, NG_BTN_B);
    ASSERT_EQ(NGInputBufferedPress(NG_PLAYER_1, NG_BTN_B, 4), 0, "B cleared after consume");
    ASSERT_EQ(NGInputBufferedPress(NG_PLAYER_1, NG_BTN_A, 4), 1, "A unaffected by consuming B");

    /* Ring buffer wraparound (> 16 frames) */
    NGInputReset();
    for (u16 i = 1; i <= 25; i++) {
        NGInputInject(NG_PLAYER_1, i);
    }
    ASSERT_EQ(NGInputGetHistory(NG_PLAYER_1, 0), 25, "History[0] is latest frame");
    ASSERT_EQ(NGInputGetHistory(NG_PLAYER_1, 1), 24, "History[1] is previous frame");
    ASSERT_EQ(NGInputGetHistory(NG_PLAYER_1, 15), 10, "History[15] is oldest retained frame");
    ASSERT_EQ(NGInputGetHistory(NG_PLAYER_1, 16), 0, "History[16] out of range returns 0");
}

static void test_motion_window(void) {
    const u16 qcf[] = {NG_BTN_DOWN, NG_BTN_DOWN | NG_BTN_RIGHT, NG_BTN_RIGHT};
    NGInputReset();
    feed_seq(NG_PLAYER_1, qcf, 3);
    NGInputInject(NG_PLAYER_1, NG_BTN_A);
    ASSERT_EQ(NGInputCheckMotion(NG_PLAYER_1, NG_MOTION_QCF, 1, 12), 1,
              "The button may come after the motion");
    NGInputConsumeMotion(NG_PLAYER_1);
    ASSERT_EQ(NGInputCheckMotion(NG_PLAYER_1, NG_MOTION_QCF, 1, 12), 0, "A used motion is gone");
    NGInputInject(NG_PLAYER_1, NG_BTN_A);
    ASSERT_EQ(NGInputCheckMotion(NG_PLAYER_1, NG_MOTION_QCF, 1, 12), 0, "It stays gone");
    ASSERT_EQ(NGInputBufferedPress(NG_PLAYER_1, NG_BTN_A, 4), 1, "Buffered buttons are kept");
    feed_seq(NG_PLAYER_1, qcf, 3);
    ASSERT_EQ(NGInputCheckMotion(NG_PLAYER_1, NG_MOTION_QCF, 1, 12), 1, "The next motion counts");
}

static void test_input_motions(void) {
    /* QCF facing right: D -> DF -> F (+ A button on final frame) */
    NGInputReset();
    {
        const u16 seq[] = {NG_BTN_DOWN, NG_BTN_DOWN | NG_BTN_RIGHT, NG_BTN_RIGHT | NG_BTN_A};
        feed_seq(NG_PLAYER_1, seq, 3);
        ASSERT_EQ(NGInputCheckMotion(NG_PLAYER_1, NG_MOTION_QCF, 1, 12), 1, "QCF facing right");
        ASSERT_EQ(NGInputCheckMotion(NG_PLAYER_1, NG_MOTION_QCF, 0, 12), 0,
                  "QCF rejects wrong facing");
        ASSERT_EQ(NGInputCheckMotion(NG_PLAYER_1, NG_MOTION_QCB, 0, 12), 1,
                  "Right QCF is QCB when facing left");
        ASSERT_EQ(NGInputCheckMotion(NG_PLAYER_1, NG_MOTION_DP, 1, 12), 0,
                  "QCF does not trigger DP");
    }

    /* QCF facing left: D -> DL -> L */
    NGInputReset();
    {
        const u16 seq[] = {NG_BTN_DOWN, NG_BTN_DOWN | NG_BTN_LEFT, NG_BTN_LEFT};
        feed_seq(NG_PLAYER_1, seq, 3);
        ASSERT_EQ(NGInputCheckMotion(NG_PLAYER_1, NG_MOTION_QCF, 0, 12), 1, "QCF facing left");
        ASSERT_EQ(NGInputCheckMotion(NG_PLAYER_1, NG_MOTION_QCF, 1, 12), 0,
                  "Left QCF rejected when facing right");
    }

    /* Missing diagonal: D -> F should NOT match QCF */
    NGInputReset();
    {
        const u16 seq[] = {NG_BTN_DOWN, 0, NG_BTN_RIGHT};
        feed_seq(NG_PLAYER_1, seq, 3);
        ASSERT_EQ(NGInputCheckMotion(NG_PLAYER_1, NG_MOTION_QCF, 1, 12), 0,
                  "QCF requires diagonal DF");
    }

    /* DP facing right: F -> D -> DF */
    NGInputReset();
    {
        const u16 seq[] = {NG_BTN_RIGHT, NG_BTN_RIGHT, NG_BTN_DOWN, NG_BTN_DOWN | NG_BTN_RIGHT};
        feed_seq(NG_PLAYER_1, seq, 4);
        ASSERT_EQ(NGInputCheckMotion(NG_PLAYER_1, NG_MOTION_DP, 1, 12), 1, "DP facing right");
        ASSERT_EQ(NGInputCheckMotion(NG_PLAYER_1, NG_MOTION_DP, 0, 12), 0,
                  "DP rejects wrong facing");
    }

    /* DP facing left: L -> D -> DL */
    NGInputReset();
    {
        const u16 seq[] = {NG_BTN_LEFT, 0, NG_BTN_DOWN, NG_BTN_DOWN | NG_BTN_LEFT};
        feed_seq(NG_PLAYER_1, seq, 4);
        ASSERT_EQ(NGInputCheckMotion(NG_PLAYER_1, NG_MOTION_DP, 0, 12), 1, "DP facing left");
    }

    /* HCF facing right: B -> DB -> D -> DF -> F */
    NGInputReset();
    {
        const u16 seq[] = {NG_BTN_LEFT, NG_BTN_DOWN | NG_BTN_LEFT, NG_BTN_DOWN,
                           NG_BTN_DOWN | NG_BTN_RIGHT, NG_BTN_RIGHT};
        feed_seq(NG_PLAYER_1, seq, 5);
        ASSERT_EQ(NGInputCheckMotion(NG_PLAYER_1, NG_MOTION_HCF, 1, 14), 1, "HCF facing right");
        ASSERT_EQ(NGInputCheckMotion(NG_PLAYER_1, NG_MOTION_HCB, 1, 14), 0, "HCF is not HCB");
        ASSERT_EQ(NGInputCheckMotion(NG_PLAYER_1, NG_MOTION_HCB, 0, 14), 1,
                  "Right HCF is HCB when facing left");
    }

    /* HCB facing right: F -> D -> B */
    NGInputReset();
    {
        const u16 seq[] = {NG_BTN_RIGHT, NG_BTN_DOWN, NG_BTN_LEFT};
        feed_seq(NG_PLAYER_1, seq, 3);
        ASSERT_EQ(NGInputCheckMotion(NG_PLAYER_1, NG_MOTION_HCB, 1, 12), 1, "HCB facing right");
    }

    /* Double-tap Dash Forward (F -> neutral -> F) */
    NGInputReset();
    {
        NGInputInject(NG_PLAYER_1, NG_BTN_RIGHT);
        NGInputInject(NG_PLAYER_1, NG_BTN_RIGHT);
        ASSERT_EQ(NGInputCheckMotion(NG_PLAYER_1, NG_MOTION_DASH_FWD, 1, 10), 0,
                  "Holding F does not trigger dash");
        NGInputInject(NG_PLAYER_1, 0);
        NGInputInject(NG_PLAYER_1, 0);
        NGInputInject(NG_PLAYER_1, NG_BTN_RIGHT);
        ASSERT_EQ(NGInputCheckMotion(NG_PLAYER_1, NG_MOTION_DASH_FWD, 1, 10), 1,
                  "F -> neutral -> F triggers DASH_FWD on 2nd tap");
        ASSERT_EQ(NGInputCheckMotion(NG_PLAYER_1, NG_MOTION_DASH_BACK, 0, 10), 1,
                  "Same taps trigger DASH_BACK when facing left");
        /* Next frame holding F must NOT re-trigger */
        NGInputInject(NG_PLAYER_1, NG_BTN_RIGHT);
        ASSERT_EQ(NGInputCheckMotion(NG_PLAYER_1, NG_MOTION_DASH_FWD, 1, 10), 0,
                  "Holding F after dash does not double-trigger");
    }

    /* Single tap F and diagonal DF -> neutral -> F must NOT trigger dash */
    NGInputReset();
    {
        const u16 single[] = {0, 0, NG_BTN_RIGHT};
        feed_seq(NG_PLAYER_1, single, 3);
        ASSERT_EQ(NGInputCheckMotion(NG_PLAYER_1, NG_MOTION_DASH_FWD, 1, 10), 0,
                  "Single tap F is not a dash");

        NGInputReset();
        const u16 diag[] = {NG_BTN_DOWN | NG_BTN_RIGHT, 0, NG_BTN_RIGHT};
        feed_seq(NG_PLAYER_1, diag, 3);
        ASSERT_EQ(NGInputCheckMotion(NG_PLAYER_1, NG_MOTION_DASH_FWD, 1, 10), 0,
                  "DF -> neutral -> F is not a dash");
    }

    /* SOCD cancellation: LEFT | RIGHT cancels to neutral */
    NGInputReset();
    {
        const u16 socd[] = {NG_BTN_RIGHT, NG_BTN_LEFT | NG_BTN_RIGHT, NG_BTN_RIGHT};
        feed_seq(NG_PLAYER_1, socd, 3);
        ASSERT_EQ(NGInputCheckMotion(NG_PLAYER_1, NG_MOTION_DASH_FWD, 1, 10), 0,
                  "Holding RIGHT throughout LEFT|RIGHT has no new RIGHT edge");
    }

    /* ClearHistory resets detected motion */
    NGInputReset();
    {
        const u16 qcf[] = {NG_BTN_DOWN, NG_BTN_DOWN | NG_BTN_RIGHT, NG_BTN_RIGHT};
        feed_seq(NG_PLAYER_1, qcf, 3);
        ASSERT_EQ(NGInputCheckMotion(NG_PLAYER_1, NG_MOTION_QCF, 1, 12), 1,
                  "QCF active before clear");
        NGInputClearHistory(NG_PLAYER_1);
        ASSERT_EQ(NGInputCheckMotion(NG_PLAYER_1, NG_MOTION_QCF, 1, 12), 0,
                  "QCF cleared after ClearHistory");
    }
}

int main(void) {
    test_handles();
    test_rand();
    test_input_queries_and_timers();
    test_input_buffer_and_history();
    test_motion_window();
    test_input_motions();

    if (g_failures > 0) {
        fprintf(stderr, "test_phase3: %d failure(s)\n", g_failures);
        return 1;
    }
    printf("test_phase3: all assertions passed\n");
    return 0;
}
