/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#include <ng_rand.h>

static u32 g_rand_state = NG_RAND_DEFAULT_SEED;

void NGRandSeed(u32 seed) {
    g_rand_state = (seed != 0u) ? seed : NG_RAND_DEFAULT_SEED;
}

u32 NGRandGetSeed(void) {
    return g_rand_state;
}

u32 NGRand32(void) {
    u32 x = g_rand_state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g_rand_state = x;
    return x;
}

u16 NGRand16(void) {
    return (u16)(NGRand32() >> 16);
}

u8 NGRand8(void) {
    return (u8)(NGRand32() >> 24);
}

s16 NGRandRange(s16 min, s16 max) {
    if (max <= min) {
        return min;
    }

    u32 span = (u32)((s32)max - (s32)min) + 1u;
    if (span >= 0x10000u) {
        return (s16)NGRand16();
    }

    /* 16x16 -> 32 multiply (single MULU.W on 68000), zero division */
    u16 offset = (u16)(((u32)NGRand16() * (u16)span) >> 16);
    return (s16)((s32)min + (s32)offset);
}

fixed NGRandFixed(void) {
    return (fixed)NGRand16();
}

fixed NGRandRangeFix(fixed min, fixed max) {
    if (max <= min) {
        return min;
    }
    return min + FIX_MUL(max - min, NGRandFixed());
}
