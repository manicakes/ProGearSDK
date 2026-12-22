/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#include <ng_math.h>

// sin(i * 2 * PI / 256) * 65536 (16.16 fixed), 256 entries covering 0-360
// degrees. Stored at full scale so NGSin/NGCos are a plain table lookup and
// peak at exactly +/-FIX_ONE.
const fixed ng_sin_table[256] = {
    0,      1608,   3216,   4821,   6424,   8022,   9616,   11204,  12785,  14359,  15924,  17479,
    19024,  20557,  22078,  23586,  25080,  26558,  28020,  29466,  30893,  32303,  33692,  35062,
    36410,  37736,  39040,  40320,  41576,  42806,  44011,  45190,  46341,  47464,  48559,  49624,
    50660,  51665,  52639,  53581,  54491,  55368,  56212,  57022,  57798,  58538,  59244,  59914,
    60547,  61145,  61705,  62228,  62714,  63162,  63572,  63944,  64277,  64571,  64827,  65043,
    65220,  65358,  65457,  65516,  65536,  65516,  65457,  65358,  65220,  65043,  64827,  64571,
    64277,  63944,  63572,  63162,  62714,  62228,  61705,  61145,  60547,  59914,  59244,  58538,
    57798,  57022,  56212,  55368,  54491,  53581,  52639,  51665,  50660,  49624,  48559,  47464,
    46341,  45190,  44011,  42806,  41576,  40320,  39040,  37736,  36410,  35062,  33692,  32303,
    30893,  29466,  28020,  26558,  25080,  23586,  22078,  20557,  19024,  17479,  15924,  14359,
    12785,  11204,  9616,   8022,   6424,   4821,   3216,   1608,   0,      -1608,  -3216,  -4821,
    -6424,  -8022,  -9616,  -11204, -12785, -14359, -15924, -17479, -19024, -20557, -22078, -23586,
    -25080, -26558, -28020, -29466, -30893, -32303, -33692, -35062, -36410, -37736, -39040, -40320,
    -41576, -42806, -44011, -45190, -46341, -47464, -48559, -49624, -50660, -51665, -52639, -53581,
    -54491, -55368, -56212, -57022, -57798, -58538, -59244, -59914, -60547, -61145, -61705, -62228,
    -62714, -63162, -63572, -63944, -64277, -64571, -64827, -65043, -65220, -65358, -65457, -65516,
    -65536, -65516, -65457, -65358, -65220, -65043, -64827, -64571, -64277, -63944, -63572, -63162,
    -62714, -62228, -61705, -61145, -60547, -59914, -59244, -58538, -57798, -57022, -56212, -55368,
    -54491, -53581, -52639, -51665, -50660, -49624, -48559, -47464, -46341, -45190, -44011, -42806,
    -41576, -40320, -39040, -37736, -36410, -35062, -33692, -32303, -30893, -29466, -28020, -26558,
    -25080, -23586, -22078, -20557, -19024, -17479, -15924, -14359, -12785, -11204, -9616,  -8022,
    -6424,  -4821,  -3216,  -1608,
};

// round(atan(i / 64.0) * 128.0 / pi) for i = 0..64 (max error < 0.69 deg)
static const u8 atan_lut[65] = {
    0,  1,  1,  2,  3,  3,  4,  4,  5,  6,  6,  7,  8,  8,  9,  9,  10, 11, 11, 12, 12, 13,
    13, 14, 15, 15, 16, 16, 17, 17, 18, 18, 19, 19, 20, 20, 21, 21, 22, 22, 23, 23, 24, 24,
    25, 25, 25, 26, 26, 27, 27, 27, 28, 28, 29, 29, 29, 30, 30, 30, 31, 31, 31, 32, 32,
};

#if defined(__m68k__) && !defined(__CPPCHECK__)
#define CORE_DIVU16(dividend, divisor, q, r)                              \
    do {                                                                  \
        u32 _d = (u32)(dividend);                                         \
        __asm__("divu.w %1, %0" : "+d"(_d) : "d"((u16)(divisor)) : "cc"); \
        (q) = (u16)_d;                                                    \
        (r) = (u16)(_d >> 16);                                            \
    } while (0)
#else
#define CORE_DIVU16(dividend, divisor, q, r) \
    do {                                     \
        u32 _d = (u32)(dividend);            \
        u16 _v = (u16)(divisor);             \
        (q) = (u16)(_d / _v);                \
        (r) = (u16)(_d % _v);                \
    } while (0)
#endif

fixed NGFixDiv(fixed a, fixed b) {
    if (b == 0)
        return (a >= 0) ? 0x7FFFFFFF : -0x7FFFFFFF;
    if (a == 0)
        return 0;

    u8 neg = (u8)(((a ^ b) < 0) ? 1 : 0);
    u32 ua = (a < 0) ? (u32)(-(u32)a) : (u32)a;
    u32 ub = (b < 0) ? (u32)(-(u32)b) : (u32)b;

    /* Scale both down so divisor fits in 16 bits for hardware DIVU.W */
    while (ub > 0xFFFFu) {
        ub >>= 1;
        ua >>= 1;
    }

    /* Quotient integer part >= 65536 would overflow DIVU.W and signed 16.16 */
    if ((ua >> 16) >= ub) {
        return neg ? -0x7FFFFFFF : 0x7FFFFFFF;
    }

    u16 div16 = (u16)ub;
    u16 q_hi, rem, q_lo, rem2;
    CORE_DIVU16(ua, div16, q_hi, rem);
    CORE_DIVU16((u32)rem << 16, div16, q_lo, rem2);
    (void)rem2;

    u32 res = ((u32)q_hi << 16) | q_lo;
    if (res > 0x7FFFFFFFu)
        res = 0x7FFFFFFFu;
    return neg ? -(fixed)res : (fixed)res;
}

angle_t NGAtan2(fixed y, fixed x) {
    if (x == 0 && y == 0)
        return 0;

    u32 abs_x = (x < 0) ? (u32)(-(u32)x) : (u32)x;
    u32 abs_y = (y < 0) ? (u32)(-(u32)y) : (u32)y;

    u8 octant = 0;
    u32 larger, smaller;
    if (abs_x >= abs_y) {
        larger = abs_x;
        smaller = abs_y;
    } else {
        larger = abs_y;
        smaller = abs_x;
        octant = 1;
    }

    /* Scale larger down to 16 bits so a single hardware DIVU.W computes ratio * 64 */
    while (larger > 0xFFFFu) {
        larger >>= 1;
        smaller >>= 1;
    }

    u16 idx = 0;
    if (larger) {
        u16 rem;
        CORE_DIVU16(smaller << 6, (u16)larger, idx, rem);
        (void)rem;
        if (idx > 64)
            idx = 64;
    }
    angle_t angle = atan_lut[idx];

    if (octant)
        angle = (angle_t)(64 - angle);
    if (x < 0)
        angle = (angle_t)(128 - angle);
    if (y < 0)
        angle = (angle_t)(-angle);

    return angle;
}

u16 NGSqrt(u32 x) {
    if (x == 0)
        return 0;

    u32 result = 0;
    u32 bit = 1UL << 30;

    while (bit > x)
        bit >>= 2;

    while (bit != 0) {
        if (x >= result + bit) {
            x -= result + bit;
            result = (result >> 1) + bit;
        } else {
            result >>= 1;
        }
        bit >>= 2;
    }

    return (u16)result;
}

fixed NGSqrtFix(fixed x) {
    if (x <= 0)
        return 0;

    // For 16.16 fixed point: sqrt(x * 65536) = sqrt(x) * 256
    u32 val = (u32)x;
    u16 root = NGSqrt(val);
    return ((fixed)root) << (FIX_SHIFT / 2);
}

/**
 * Length of (ax, ay) after shifting both right until they fit 15 bits, which
 * keeps the most precision that 16-bit multiplies allow. The length has the
 * same scale; shift it left by *shift to get back.
 */
static u16 scaled_length(u32 *ax, u32 *ay, u8 *shift) {
    u32 largest = *ax | *ay;
    u8 s = 0;
    while (largest >= 0x800000u) {
        largest >>= 8;
        s = (u8)(s + 8);
    }
    while (largest >= 0x8000u) {
        largest >>= 1;
        s++;
    }
    *ax >>= s;
    *ay >>= s;
    *shift = s;
    return NGSqrt(NGMulu16((u16)*ax, (u16)*ax) + NGMulu16((u16)*ay, (u16)*ay));
}

fixed NGVec2Length(NGVec2 v) {
    u32 ax = (u32)FIX_ABS(v.x), ay = (u32)FIX_ABS(v.y);
    u8 shift;
    u32 len = scaled_length(&ax, &ay, &shift);
    /* The diagonal of the largest vectors does not fit a fixed value */
    return (len > (0x7FFFFFFFu >> shift)) ? 0x7FFFFFFF : (fixed)(len << shift);
}

/* component / length as 16.16. component <= length < 65536, so the quotient of
 * the shifted value fits the 16 bits that DIVU delivers. */
static fixed unit_component(u32 component, u16 length, fixed sign) {
    u32 num = component << 15;
#if defined(__m68k__) && !defined(__CPPCHECK__)
    __asm__("divu.w %[len], %[num]" : [num] "+d"(num) : [len] "d"(length) : "cc");
    num &= 0xFFFFu;
#else
    num /= length;
#endif
    fixed result = (fixed)(num << 1);
    return (sign < 0) ? -result : result;
}

fixed NGVec2Split(NGVec2 v, NGVec2 *direction) {
    u32 ax = (u32)FIX_ABS(v.x), ay = (u32)FIX_ABS(v.y);
    u8 shift;
    u16 len = scaled_length(&ax, &ay, &shift);
    if (len == 0) {
        *direction = (NGVec2){0, 0};
        return 0;
    }
    direction->x = unit_component(ax, len, v.x);
    direction->y = unit_component(ay, len, v.y);
    return ((u32)len > (0x7FFFFFFFu >> shift)) ? 0x7FFFFFFF : (fixed)((u32)len << shift);
}

NGVec2 NGVec2Normalize(NGVec2 v) {
    NGVec2 direction;
    NGVec2Split(v, &direction);
    return direction;
}
