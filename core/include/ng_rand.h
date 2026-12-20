/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file ng_rand.h
 * @brief Fast division-free pseudo-random number generator (xorshift32).
 *
 * Provides deterministic, fast random numbers tailored for the 68000:
 * - Period 2^32 - 1 (xorshift32, never locks up at zero)
 * - Zero integer division in range helpers (uses 16x16 -> 32 multiply-high)
 * - Fixed-point helpers for physics, particles, and AI
 */

#ifndef NG_RAND_H
#define NG_RAND_H

#include <ng_types.h>
#include <ng_math.h>

/**
 * @defgroup rand Pseudo-Random Number Generator
 * @ingroup core
 * @brief Fast 68000-friendly xorshift32 PRNG with division-free ranges.
 * @{
 */

/** Default non-zero PRNG seed */
#define NG_RAND_DEFAULT_SEED 0xA3C59AC3u

/**
 * Seed the PRNG state.
 * Passing 0 automatically substitutes NG_RAND_DEFAULT_SEED so the generator
 * never enters the degenerate all-zero state.
 *
 * @param seed 32-bit seed value
 */
void NGRandSeed(u32 seed);

/**
 * Read the current 32-bit internal PRNG state.
 * Useful for deterministic replay recording or save states.
 *
 * @return Current non-zero PRNG state
 */
u32 NGRandGetSeed(void);

/**
 * Generate a 32-bit pseudo-random unsigned integer in [1, 0xFFFFFFFF].
 *
 * @return Random 32-bit value
 */
u32 NGRand32(void);

/**
 * Generate a 16-bit pseudo-random unsigned integer in [0, 65535].
 * Uses the high 16 bits of the xorshift32 output.
 *
 * @return Random 16-bit value
 */
u16 NGRand16(void);

/**
 * Generate an 8-bit pseudo-random unsigned integer in [0, 255].
 * Uses the top 8 bits of the xorshift32 output.
 *
 * @return Random 8-bit value
 */
u8 NGRand8(void);

/**
 * Generate a signed integer in the inclusive range [min, max].
 * Division-free: maps NGRand16() into [min, max] via a single 16x16->32 multiply.
 * If max <= min, returns min.
 *
 * @param min Minimum value (inclusive)
 * @param max Maximum value (inclusive)
 * @return Random integer in [min, max]
 */
s16 NGRandRange(s16 min, s16 max);

/**
 * Generate a 16.16 fixed-point value uniformly distributed in [0, FIX_ONE).
 *
 * @return Random fixed value in [0.0, 1.0)
 */
fixed NGRandFixed(void);

/**
 * Generate a 16.16 fixed-point value in [min, max).
 * If max <= min, returns min.
 *
 * @param min Minimum fixed-point value (inclusive)
 * @param max Maximum fixed-point value (exclusive)
 * @return Random fixed-point value in [min, max)
 */
fixed NGRandRangeFix(fixed min, fixed max);

/** @} */ /* end of rand group */

#endif /* NG_RAND_H */
