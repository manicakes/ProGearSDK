/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file ng_math.h
 * @brief Fixed-point math types and functions.
 *
 * Provides fixed-point arithmetic for systems without FPU.
 * Two formats are supported:
 * - `fixed` (16.16): 32-bit, range ~32767, precision 0.000015
 * - `fixed16` (8.8): 16-bit, range ~127, precision 0.004
 */

#ifndef NG_MATH_H
#define NG_MATH_H

#include <ng_types.h>

/**
 * @defgroup math Fixed-Point Math
 * @ingroup hal
 * @brief Fixed-point arithmetic, trigonometry, and vectors.
 * @{
 */

/** @name Fixed-Point Types */
/** @{ */

/** 16.16 fixed-point (32-bit): range +/-32767.9999 */
typedef s32 fixed;

/** 8.8 fixed-point (16-bit): range +/-127.99 */
typedef s16 fixed16;
/** @} */

/** @name 16-bit Hardware Multiply */
/** @{ */

/**
 * Fast 16-bit signed multiply using hardware MULS.W (16x16 -> 32-bit).
 */
#if defined(__m68k__) && !defined(__CPPCHECK__)
static inline s32 NGMuls16(s16 a, s16 b) {
    s32 res;
    __asm__("muls.w %2, %0" : "=d"(res) : "0"(a), "d"(b) : "cc");
    return res;
}
#else
static inline s32 NGMuls16(s16 a, s16 b) {
    return (s32)a * (s32)b;
}
#endif

/**
 * Fast 16-bit unsigned multiply using hardware MULU.W (16x16 -> 32-bit).
 * Avoids GCC promoting u16 * u16 to signed 32-bit libgcc __mulsi3 on m68000.
 */
#if defined(__m68k__) && !defined(__CPPCHECK__)
static inline u32 NGMulu16(u16 a, u16 b) {
    u32 res;
    __asm__("mulu.w %2, %0" : "=d"(res) : "0"(a), "d"(b) : "cc");
    return res;
}
#else
static inline u32 NGMulu16(u16 a, u16 b) {
    return (u32)a * (u32)b;
}
#endif
/** @} */

/** @name 16.16 Fixed-Point Math */
/** @{ */

#define FIX_SHIFT 16                     /**< Fractional bits in fixed */
#define FIX_ONE   (1 << FIX_SHIFT)       /**< 1.0 in fixed format */
#define FIX_HALF  (1 << (FIX_SHIFT - 1)) /**< 0.5 in fixed format */

/** Convert integer or float literal to fixed: FIX(3), FIX(-1), FIX(0.5) */
#define FIX(x) ((fixed)((x) * FIX_ONE))

/** Convert fixed to integer (rounds down: FIX_INT(FIX(-0.5)) is -1) */
#define FIX_INT(x) ((s16)((x) >> FIX_SHIFT))

/** Convert fixed to integer (rounds to nearest) */
#define FIX_ROUND(x) ((s16)(((x) + FIX_HALF) >> FIX_SHIFT))

/**
 * Multiply two 16.16 fixed-point values.
 * On m68000, uses four hardware MULU.W instructions (zero libgcc __mulsi3 calls).
 * @param a First operand
 * @param b Second operand
 * @return a * b in fixed format (truncated toward zero)
 */
static inline fixed FIX_MUL(fixed a, fixed b) {
#if defined(__m68k__) && !defined(__CPPCHECK__)
    fixed res, tmp, sgn;
    __asm__("move.l %[a], %[sgn]\n\t"
            "eor.l  %[b], %[sgn]\n\t"
            "tst.l  %[a]\n\t"
            "bpl.s  1f\n\t"
            "neg.l  %[a]\n"
            "1:\n\t"
            "tst.l  %[b]\n\t"
            "bpl.s  2f\n\t"
            "neg.l  %[b]\n"
            "2:\n\t"
            "move.w %[a], %[res]\n\t"
            "mulu.w %[b], %[res]\n\t"
            "clr.w  %[res]\n\t"
            "swap   %[res]\n\t"
            "move.l %[a], %[tmp]\n\t"
            "swap   %[tmp]\n\t"
            "mulu.w %[b], %[tmp]\n\t"
            "add.l  %[tmp], %[res]\n\t"
            "swap   %[b]\n\t"
            "move.w %[a], %[tmp]\n\t"
            "mulu.w %[b], %[tmp]\n\t"
            "add.l  %[tmp], %[res]\n\t"
            "swap   %[a]\n\t"
            "mulu.w %[b], %[a]\n\t"
            "swap   %[a]\n\t"
            "clr.w  %[a]\n\t"
            "add.l  %[a], %[res]\n\t"
            "tst.l  %[sgn]\n\t"
            "bpl.s  3f\n\t"
            "neg.l  %[res]\n"
            "3:"
            : [a] "+d"(a), [b] "+d"(b), [res] "=&d"(res), [tmp] "=&d"(tmp), [sgn] "=&d"(sgn)
            :
            : "cc");
    return res;
#else
    u8 neg = (u8)(((a ^ b) < 0) ? 1 : 0);
    u32 ua = (a < 0) ? (u32)(-(u32)a) : (u32)a;
    u32 ub = (b < 0) ? (u32)(-(u32)b) : (u32)b;
    u16 a_hi = (u16)(ua >> 16);
    u16 a_lo = (u16)ua;
    u16 b_hi = (u16)(ub >> 16);
    u16 b_lo = (u16)ub;
    u32 res = (((u32)a_hi * b_hi) << 16) + ((u32)a_hi * b_lo) + ((u32)a_lo * b_hi) +
              (((u32)a_lo * b_lo) >> 16);
    return neg ? -(fixed)res : (fixed)res;
#endif
}

/**
 * Divide two 16.16 fixed-point values using two 68000 hardware DIVU.W instructions
 * (avoids 64-bit software __divdi3).
 * @param a Dividend
 * @param b Divisor
 * @return a / b in fixed format (saturated on overflow / divide-by-zero)
 */
fixed NGFixDiv(fixed a, fixed b);

/** Divide two fixed values (uses hardware-accelerated NGFixDiv) */
#define FIX_DIV(a, b) NGFixDiv((a), (b))

/** Absolute value of fixed (single-evaluation inline) */
static inline fixed FIX_ABS(fixed x) {
    return (x < 0) ? -x : x;
}

/** Sign of fixed value: returns -FIX_ONE, 0, or FIX_ONE (single-evaluation inline) */
static inline fixed FIX_SIGN(fixed x) {
    return (x > 0) ? FIX_ONE : ((x < 0) ? -FIX_ONE : 0);
}
/** @} */

/** @name 8.8 Fixed-Point Math */
/** @{ */

#define FIX16_SHIFT 8                        /**< Fractional bits in fixed16 */
#define FIX16_ONE   (1 << FIX16_SHIFT)       /**< 1.0 in fixed16 format */
#define FIX16_HALF  (1 << (FIX16_SHIFT - 1)) /**< 0.5 in fixed16 format */

/** Convert integer or float literal to fixed16 */
#define FIX16(x) ((fixed16)((x) * FIX16_ONE))

/** Convert fixed16 to integer (rounds down) */
#define FIX16_INT(x) ((s8)((x) >> FIX16_SHIFT))

/** Convert fixed16 to integer (rounds) */
#define FIX16_ROUND(x) ((s8)(((x) + FIX16_HALF) >> FIX16_SHIFT))

/**
 * Multiply two 8.8 fixed16 values using a single 68000 MULS.W instruction.
 * Roughly 4x faster than 16.16 FIX_MUL.
 */
static inline fixed16 FIX16_MUL(fixed16 a, fixed16 b) {
#if defined(__m68k__) && !defined(__CPPCHECK__)
    s32 res;
    __asm__("muls.w %[b], %[res]\n\t"
            "asr.l  #8, %[res]"
            : [res] "=d"(res)
            : "0"(a), [b] "d"(b)
            : "cc");
    return (fixed16)res;
#else
    return (fixed16)(((s32)a * (s32)b) >> FIX16_SHIFT);
#endif
}

/**
 * Divide two 8.8 fixed16 values using a single 68000 DIVS.W instruction.
 */
static inline fixed16 FIX16_DIV(fixed16 a, fixed16 b) {
    if (b == 0)
        return 0;
#if defined(__m68k__) && !defined(__CPPCHECK__)
    s32 num = (s32)a << FIX16_SHIFT;
    __asm__("divs.w %[b], %[num]" : [num] "+d"(num) : [b] "d"(b) : "cc");
    return (fixed16)num;
#else
    return (fixed16)(((s32)a << FIX16_SHIFT) / (s32)b);
#endif
}

/** Convert fixed (16.16) to fixed16 (8.8) */
#define FIX_TO_FIX16(x) ((fixed16)((x) >> (FIX_SHIFT - FIX16_SHIFT)))

/** Convert fixed16 (8.8) to fixed (16.16) */
#define FIX16_TO_FIX(x) ((fixed)((x) << (FIX_SHIFT - FIX16_SHIFT)))
/** @} */

/** @name Angles (256 units per circle) */
/** @{ */

/** Angle type: 0-255 represents 0-360 degrees */
typedef u8 angle_t;

#define ANGLE_0   0   /**< 0 degrees */
#define ANGLE_45  32  /**< 45 degrees */
#define ANGLE_90  64  /**< 90 degrees */
#define ANGLE_135 96  /**< 135 degrees */
#define ANGLE_180 128 /**< 180 degrees */
#define ANGLE_225 160 /**< 225 degrees */
#define ANGLE_270 192 /**< 270 degrees */
#define ANGLE_315 224 /**< 315 degrees */
#define ANGLE_360 0   /**< 360 degrees (wraps to 0) */
/** @} */

/** @name Trigonometry */
/** @{ */

/** Sine lookup table (256 entries, 16.16 fixed, -FIX_ONE to +FIX_ONE) */
extern const fixed ng_sin_table[256];

/**
 * Get sine of angle (inlined table lookup).
 * @param angle Angle (0-255)
 * @return Sine value as fixed (-FIX_ONE to +FIX_ONE)
 */
static inline fixed NGSin(angle_t angle) {
    return ng_sin_table[angle];
}

/**
 * Get cosine of angle (inlined table lookup).
 * @param angle Angle (0-255)
 * @return Cosine value as fixed (-FIX_ONE to +FIX_ONE)
 */
static inline fixed NGCos(angle_t angle) {
    return ng_sin_table[(u8)(angle + 64)];
}

/**
 * Compute angle from vector.
 * @param y Y component (fixed)
 * @param x X component (fixed)
 * @return Angle from positive X axis (0-255)
 */
angle_t NGAtan2(fixed y, fixed x);
/** @} */

/** @name Math Utilities */
/** @{ */

/**
 * Integer square root.
 * @param x Input value
 * @return Floor of square root
 */
u16 NGSqrt(u32 x);

/**
 * Fixed-point square root.
 * @param x Input value (fixed)
 * @return Square root (fixed)
 */
fixed NGSqrtFix(fixed x);

/**
 * Linear interpolation.
 * @param a Start value
 * @param b End value
 * @param t Interpolation factor (0=a, FIX_ONE=b)
 * @return Interpolated value
 */
static inline fixed NGLerp(fixed a, fixed b, fixed t) {
    return a + FIX_MUL(b - a, t);
}

/**
 * Clamp value to range.
 * @param x Value to clamp
 * @param min Minimum value
 * @param max Maximum value
 * @return Clamped value
 */
static inline fixed NGClamp(fixed x, fixed min, fixed max) {
    if (x < min)
        return min;
    if (x > max)
        return max;
    return x;
}

/** Return minimum of a and b (single-evaluation under GCC) */
#if defined(__GNUC__) && !defined(__CPPCHECK__)
#define NG_MIN(a, b)            \
    ({                          \
        __typeof__(a) _a = (a); \
        __typeof__(b) _b = (b); \
        _a < _b ? _a : _b;      \
    })
#define NG_MAX(a, b)            \
    ({                          \
        __typeof__(a) _a = (a); \
        __typeof__(b) _b = (b); \
        _a > _b ? _a : _b;      \
    })
#else
#define NG_MIN(a, b) ((a) < (b) ? (a) : (b))
#define NG_MAX(a, b) ((a) > (b) ? (a) : (b))
#endif
/** @} */

/** @name 2D Vectors */
/** @{ */

/** 2D vector with fixed-point components */
typedef struct {
    fixed x; /**< X component */
    fixed y; /**< Y component */
} NGVec2;

/** Add two vectors */
static inline NGVec2 NGVec2Add(NGVec2 a, NGVec2 b) {
    return (NGVec2){a.x + b.x, a.y + b.y};
}

/** Subtract two vectors */
static inline NGVec2 NGVec2Sub(NGVec2 a, NGVec2 b) {
    return (NGVec2){a.x - b.x, a.y - b.y};
}

/** Scale vector by scalar */
static inline NGVec2 NGVec2Scale(NGVec2 v, fixed s) {
    return (NGVec2){FIX_MUL(v.x, s), FIX_MUL(v.y, s)};
}

/** Dot product of two vectors */
static inline fixed NGVec2Dot(NGVec2 a, NGVec2 b) {
    return FIX_MUL(a.x, b.x) + FIX_MUL(a.y, b.y);
}

/**
 * Squared length (avoids sqrt).
 *
 * A fixed value cannot hold the square of anything longer than 181, so longer
 * vectors return the largest fixed value. To compare a distance with a limit
 * of any size, use NGVec2IsWithin().
 */
static inline fixed NGVec2LengthSq(NGVec2 v) {
    if (FIX_ABS(v.x) >= FIX(181) || FIX_ABS(v.y) >= FIX(181))
        return 0x7FFFFFFF;
    u32 sum = (u32)FIX_MUL(v.x, v.x) + (u32)FIX_MUL(v.y, v.y);
    return (sum > 0x7FFFFFFFu) ? 0x7FFFFFFF : (fixed)sum;
}

/**
 * Is a vector shorter than a limit?
 *
 * Works at any distance and costs three 16-bit multiplies, about a third of
 * comparing NGVec2LengthSq(). Precision is 1/256 up to a limit of 128, and
 * 1/64 up to 512.
 * @param v Vector, usually the difference of two positions
 * @param limit Length to compare with
 * @return 1 if the length of v is below limit
 */
static inline u8 NGVec2IsWithin(NGVec2 v, fixed limit) {
    fixed ax = FIX_ABS(v.x);
    fixed ay = FIX_ABS(v.y);
    if (ax >= limit || ay >= limit)
        return 0;

    u16 x, y, l;
    if (limit < FIX(128)) {
        x = (u16)(ax >> 8);
        y = (u16)(ay >> 8);
        l = (u16)(limit >> 8);
    } else if (limit < FIX(512)) {
        x = (u16)(ax >> 10);
        y = (u16)(ay >> 10);
        l = (u16)(limit >> 10);
    } else {
        x = (u16)(ax >> 16);
        y = (u16)(ay >> 16);
        l = (u16)(limit >> 16);
    }
    return (NGMulu16(x, x) + NGMulu16(y, y) < NGMulu16(l, l)) ? 1 : 0;
}

/**
 * Vector length, at any distance.
 * @param v Input vector
 * @return Length (fixed)
 */
fixed NGVec2Length(NGVec2 v);

/**
 * Normalize vector to unit length.
 * @param v Input vector
 * @return Unit vector in same direction, or zero for a zero vector
 */
NGVec2 NGVec2Normalize(NGVec2 v);

/**
 * Get length and direction together, for the price of one square root.
 * @param v Input vector
 * @param[out] direction Unit vector in the direction of v, or zero
 * @return Length (fixed)
 */
fixed NGVec2Split(NGVec2 v, NGVec2 *direction);
/** @} */

/** @} */ /* end of math group */

#endif /* NG_MATH_H */
