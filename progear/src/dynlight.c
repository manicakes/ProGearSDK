/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#include <dynlight.h>
#include <ng_hardware.h>
#include "dynlight_luts.h"

/* Fast table-driven integer square root for values up to 20 bits (~20 cycles on
 * 68000 vs ~600 cycles for bit-by-bit sqrt; used at most 2x per active light). */
static inline u16 fast_isqrt(u32 n) {
    if (n < 256u) {
        return DL_ISQRT_LO[n];
    }
    if (n < 4096u) {
        return DL_ISQRT_HI[n >> 4];
    }
    if (n < 65536u) {
        return (u16)((u16)DL_ISQRT_HI[n >> 8] << 2);
    }
    u32 hi = n >> 12;
    return (u16)((u16)DL_ISQRT_HI[(hi > 255u) ? 255u : hi] << 4);
}

#if defined(__m68k__) && !defined(__CPPCHECK__)
/* Map signed normal component (-128..+127) -> 0..32 (bit-exact to DL_NORM33,
 * avoids address register pressure and memory reads in the inner bucket loop). */
static inline u16 norm33_fast(s8 v) {
    u16 r = (u16)(u8)v;
    __asm__("ext.w %[r]\n\t"
            "add.w #132, %[r]\n\t"
            "lsr.w #3, %[r]\n\t"
            : [r] "+d"(r)
            :
            : "cc");
    return r;
}

/* 3-component signed dot product via pre-selected DL_SMUL33 rows (16-bit indexed). */
static inline s16 dot3_fast(const s8 *rx, const s8 *ry, const s8 *rz, u16 nx, u16 ny, u16 nz) {
    s16 sum;
    s16 tmp;
    __asm__("move.b (%[rx], %[nx].w), %[sum]\n\t"
            "ext.w %[sum]\n\t"
            "move.b (%[ry], %[ny].w), %[tmp]\n\t"
            "ext.w %[tmp]\n\t"
            "add.w %[tmp], %[sum]\n\t"
            "move.b (%[rz], %[nz].w), %[tmp]\n\t"
            "ext.w %[tmp]\n\t"
            "add.w %[tmp], %[sum]\n\t"
            : [sum] "=&d"(sum), [tmp] "=&d"(tmp)
            : [rx] "a"(rx), [ry] "a"(ry), [rz] "a"(rz), [nx] "d"(nx), [ny] "d"(ny), [nz] "d"(nz)
            : "cc");
    return sum;
}

/* Single-table albedo multiply + saturate + NeoGeo RGB5 bit-pack via DL_PACK_RGB.
 * dr/dg/db must be in 0..63; bk->r/g/b are masked to 0..31. */
static inline NGColor pack_diff_rgb(u16 dr, u16 dg, u16 db, const NGDynLightBucket *bk) {
    u16 col;
    u16 idx;
    const u16 *tbl = DL_PACK_RGB;
    __asm__("lsl.w #5, %[dr]\n\t"
            "move.b (%[bk]), %[idx]\n\t"
            "and.w #31, %[idx]\n\t"
            "or.w %[dr], %[idx]\n\t"
            "add.w %[idx], %[idx]\n\t"
            "move.w (%[tbl], %[idx].w), %[col]\n\t"
            "add.w #64, %[dg]\n\t"
            "lsl.w #5, %[dg]\n\t"
            "move.b 1(%[bk]), %[idx]\n\t"
            "and.w #31, %[idx]\n\t"
            "or.w %[dg], %[idx]\n\t"
            "add.w %[idx], %[idx]\n\t"
            "or.w (%[tbl], %[idx].w), %[col]\n\t"
            "add.w #128, %[db]\n\t"
            "lsl.w #5, %[db]\n\t"
            "move.b 2(%[bk]), %[idx]\n\t"
            "and.w #31, %[idx]\n\t"
            "or.w %[db], %[idx]\n\t"
            "add.w %[idx], %[idx]\n\t"
            "or.w (%[tbl], %[idx].w), %[col]\n\t"
            : [col] "=&d"(col), [idx] "=&d"(idx), [dr] "+d"(dr), [dg] "+d"(dg), [db] "+d"(db)
            : [bk] "a"(bk), [tbl] "a"(tbl)
            : "cc");
    return col;
}
#else
static inline u16 norm33_fast(s8 v) {
    return DL_NORM33[(u8)v];
}

static inline s16 dot3_fast(const s8 *rx, const s8 *ry, const s8 *rz, u16 nx, u16 ny, u16 nz) {
    return (s16)((s16)rx[nx] + (s16)ry[ny] + (s16)rz[nz]);
}

static inline NGColor pack_diff_rgb(u16 dr, u16 dg, u16 db, const NGDynLightBucket *bk) {
    return (NGColor)(DL_PACK_RGB[(dr << 5) | (bk->r & 31u)] |
                     DL_PACK_RGB[2048u + ((dg << 5) | (bk->g & 31u))] |
                     DL_PACK_RGB[4096u + ((db << 5) | (bk->b & 31u))]);
}
#endif

/* The tables end at 63, and the ways for a single light do not look. `row` is what it adds to a
 * color at each angle, the most at the end */
static inline u8 has_room(const u8 *row, u16 ambient) {
    return row[31] + ambient < 64;
}

/* Pre-split NeoGeo 16-bit RGB5 packing LUTs with built-in saturation at 31
 * (64 entries each = 384 bytes ROM; eliminates per-channel clamp branches). */
static const u16 PACK_R64[64] = {
    NG_RGB(0, 0, 0),  NG_RGB(1, 0, 0),  NG_RGB(2, 0, 0),  NG_RGB(3, 0, 0),  NG_RGB(4, 0, 0),
    NG_RGB(5, 0, 0),  NG_RGB(6, 0, 0),  NG_RGB(7, 0, 0),  NG_RGB(8, 0, 0),  NG_RGB(9, 0, 0),
    NG_RGB(10, 0, 0), NG_RGB(11, 0, 0), NG_RGB(12, 0, 0), NG_RGB(13, 0, 0), NG_RGB(14, 0, 0),
    NG_RGB(15, 0, 0), NG_RGB(16, 0, 0), NG_RGB(17, 0, 0), NG_RGB(18, 0, 0), NG_RGB(19, 0, 0),
    NG_RGB(20, 0, 0), NG_RGB(21, 0, 0), NG_RGB(22, 0, 0), NG_RGB(23, 0, 0), NG_RGB(24, 0, 0),
    NG_RGB(25, 0, 0), NG_RGB(26, 0, 0), NG_RGB(27, 0, 0), NG_RGB(28, 0, 0), NG_RGB(29, 0, 0),
    NG_RGB(30, 0, 0), NG_RGB(31, 0, 0), NG_RGB(31, 0, 0), NG_RGB(31, 0, 0), NG_RGB(31, 0, 0),
    NG_RGB(31, 0, 0), NG_RGB(31, 0, 0), NG_RGB(31, 0, 0), NG_RGB(31, 0, 0), NG_RGB(31, 0, 0),
    NG_RGB(31, 0, 0), NG_RGB(31, 0, 0), NG_RGB(31, 0, 0), NG_RGB(31, 0, 0), NG_RGB(31, 0, 0),
    NG_RGB(31, 0, 0), NG_RGB(31, 0, 0), NG_RGB(31, 0, 0), NG_RGB(31, 0, 0), NG_RGB(31, 0, 0),
    NG_RGB(31, 0, 0), NG_RGB(31, 0, 0), NG_RGB(31, 0, 0), NG_RGB(31, 0, 0), NG_RGB(31, 0, 0),
    NG_RGB(31, 0, 0), NG_RGB(31, 0, 0), NG_RGB(31, 0, 0), NG_RGB(31, 0, 0), NG_RGB(31, 0, 0),
    NG_RGB(31, 0, 0), NG_RGB(31, 0, 0), NG_RGB(31, 0, 0), NG_RGB(31, 0, 0),
};
static const u16 PACK_G64[64] = {
    NG_RGB(0, 0, 0),  NG_RGB(0, 1, 0),  NG_RGB(0, 2, 0),  NG_RGB(0, 3, 0),  NG_RGB(0, 4, 0),
    NG_RGB(0, 5, 0),  NG_RGB(0, 6, 0),  NG_RGB(0, 7, 0),  NG_RGB(0, 8, 0),  NG_RGB(0, 9, 0),
    NG_RGB(0, 10, 0), NG_RGB(0, 11, 0), NG_RGB(0, 12, 0), NG_RGB(0, 13, 0), NG_RGB(0, 14, 0),
    NG_RGB(0, 15, 0), NG_RGB(0, 16, 0), NG_RGB(0, 17, 0), NG_RGB(0, 18, 0), NG_RGB(0, 19, 0),
    NG_RGB(0, 20, 0), NG_RGB(0, 21, 0), NG_RGB(0, 22, 0), NG_RGB(0, 23, 0), NG_RGB(0, 24, 0),
    NG_RGB(0, 25, 0), NG_RGB(0, 26, 0), NG_RGB(0, 27, 0), NG_RGB(0, 28, 0), NG_RGB(0, 29, 0),
    NG_RGB(0, 30, 0), NG_RGB(0, 31, 0), NG_RGB(0, 31, 0), NG_RGB(0, 31, 0), NG_RGB(0, 31, 0),
    NG_RGB(0, 31, 0), NG_RGB(0, 31, 0), NG_RGB(0, 31, 0), NG_RGB(0, 31, 0), NG_RGB(0, 31, 0),
    NG_RGB(0, 31, 0), NG_RGB(0, 31, 0), NG_RGB(0, 31, 0), NG_RGB(0, 31, 0), NG_RGB(0, 31, 0),
    NG_RGB(0, 31, 0), NG_RGB(0, 31, 0), NG_RGB(0, 31, 0), NG_RGB(0, 31, 0), NG_RGB(0, 31, 0),
    NG_RGB(0, 31, 0), NG_RGB(0, 31, 0), NG_RGB(0, 31, 0), NG_RGB(0, 31, 0), NG_RGB(0, 31, 0),
    NG_RGB(0, 31, 0), NG_RGB(0, 31, 0), NG_RGB(0, 31, 0), NG_RGB(0, 31, 0), NG_RGB(0, 31, 0),
    NG_RGB(0, 31, 0), NG_RGB(0, 31, 0), NG_RGB(0, 31, 0), NG_RGB(0, 31, 0),
};
static const u16 PACK_B64[64] = {
    NG_RGB(0, 0, 0),  NG_RGB(0, 0, 1),  NG_RGB(0, 0, 2),  NG_RGB(0, 0, 3),  NG_RGB(0, 0, 4),
    NG_RGB(0, 0, 5),  NG_RGB(0, 0, 6),  NG_RGB(0, 0, 7),  NG_RGB(0, 0, 8),  NG_RGB(0, 0, 9),
    NG_RGB(0, 0, 10), NG_RGB(0, 0, 11), NG_RGB(0, 0, 12), NG_RGB(0, 0, 13), NG_RGB(0, 0, 14),
    NG_RGB(0, 0, 15), NG_RGB(0, 0, 16), NG_RGB(0, 0, 17), NG_RGB(0, 0, 18), NG_RGB(0, 0, 19),
    NG_RGB(0, 0, 20), NG_RGB(0, 0, 21), NG_RGB(0, 0, 22), NG_RGB(0, 0, 23), NG_RGB(0, 0, 24),
    NG_RGB(0, 0, 25), NG_RGB(0, 0, 26), NG_RGB(0, 0, 27), NG_RGB(0, 0, 28), NG_RGB(0, 0, 29),
    NG_RGB(0, 0, 30), NG_RGB(0, 0, 31), NG_RGB(0, 0, 31), NG_RGB(0, 0, 31), NG_RGB(0, 0, 31),
    NG_RGB(0, 0, 31), NG_RGB(0, 0, 31), NG_RGB(0, 0, 31), NG_RGB(0, 0, 31), NG_RGB(0, 0, 31),
    NG_RGB(0, 0, 31), NG_RGB(0, 0, 31), NG_RGB(0, 0, 31), NG_RGB(0, 0, 31), NG_RGB(0, 0, 31),
    NG_RGB(0, 0, 31), NG_RGB(0, 0, 31), NG_RGB(0, 0, 31), NG_RGB(0, 0, 31), NG_RGB(0, 0, 31),
    NG_RGB(0, 0, 31), NG_RGB(0, 0, 31), NG_RGB(0, 0, 31), NG_RGB(0, 0, 31), NG_RGB(0, 0, 31),
    NG_RGB(0, 0, 31), NG_RGB(0, 0, 31), NG_RGB(0, 0, 31), NG_RGB(0, 0, 31), NG_RGB(0, 0, 31),
    NG_RGB(0, 0, 31), NG_RGB(0, 0, 31), NG_RGB(0, 0, 31), NG_RGB(0, 0, 31),
};

/* Precomputed quadratic Blinn-Phong specular curve: min(31, (s * s) >> 6) for s = 1..56 */
static const u8 SPEC_CURVE5[56] = {
    0,  0,  0,  0,  0,  0,  0,  1,  1,  1,  1,  2,  2,  3,  3,  4,  4,  5,  5,
    6,  6,  7,  8,  9,  9,  10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22,
    23, 25, 26, 27, 28, 30, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31,
};

typedef struct {
    const s8 *dx_row;
    const s8 *dy_row;
    const s8 *dz_row;
    const s8 *hx_row;
    const s8 *hy_row;
    const s8 *hz_row;
    const u8 *lr_row;
    const u8 *lg_row;
    const u8 *lb_row;
    const u8 *sr_row;
    const u8 *sg_row;
    const u8 *sb_row;
} PreparedLight;

/* No two states of any lights have the same number, except after a very long time */
static u16 last_version;

static inline u16 changed(NGDynLightWorld *world) {
    world->version = ++last_version;
    return last_version;
}

static inline u8 at_most_31(u8 value) {
    return (value > 31) ? 31 : value;
}

void NGDynLightWorldInit(NGDynLightWorld *world, u8 amb_r, u8 amb_g, u8 amb_b) {
    if (!world) {
        return;
    }
    world->amb_r = at_most_31(amb_r);
    world->amb_g = at_most_31(amb_g);
    world->amb_b = at_most_31(amb_b);
    world->_pad = 0;
    for (u8 i = 0; i < NG_DYNLIGHT_MAX; i++) {
        world->lights[i].x = 0;
        world->lights[i].y = 0;
        world->lights[i].z = 64;
        world->lights[i].r = 0;
        world->lights[i].g = 0;
        world->lights[i].b = 0;
        world->lights[i].radius = 0;
        world->lights[i].active = 0;
    }
    world->beams = (NGDynLightBeams){0};
    NGDynLightSetBeams(world, NULL);
    NGDynLightWorldChanged(world);
}

void NGDynLightWorldChanged(NGDynLightWorld *world) {
    if (!world) {
        return;
    }
    u16 version = changed(world);
    world->beams_version++;
    world->amb_version = version;
    for (u8 i = 0; i < NG_DYNLIGHT_MAX; i++) {
        world->lights[i].version = version;
    }
}

void NGDynLightSetAmbient(NGDynLightWorld *world, u8 r, u8 g, u8 b) {
    if (!world) {
        return;
    }
    r = at_most_31(r);
    g = at_most_31(g);
    b = at_most_31(b);
    if (world->amb_r == r && world->amb_g == g && world->amb_b == b) {
        return;
    }
    world->amb_r = r;
    world->amb_g = g;
    world->amb_b = b;
    world->amb_version = changed(world);
}

u16 _NGDynLightChanged(NGDynLightWorld *world) {
    return changed(world);
}

void NGDynLightSetEnabled(NGDynLightWorld *world, u8 index, u8 enabled) {
    if (!world || index >= NG_DYNLIGHT_MAX) {
        return;
    }
    enabled = enabled ? 1 : 0;
    if (world->lights[index].active != enabled) {
        world->lights[index].active = enabled;
        world->lights[index].version = changed(world);
    }
}

void NGDynLightSetLamps(NGDynLightWorld *world, u8 first, u8 slots, const NGDynLamp *lamps,
                        const u8 *bright, u8 count, s16 x) {
    if (!world || !lamps || !slots || first + slots > NG_DYNLIGHT_MAX)
        return;
    /* While the next lamp is closer than the first one of these */
    u8 from = 0;
    while (from + slots < count && (s32)lamps[from + slots].x - x < (s32)x - lamps[from].x)
        from++;
    /* Each lamp always has the same light, so a step to the side changes only one of them */
    u8 slot = (u8)(from % slots);
    for (u8 i = 0; i < slots; i++) {
        u8 number = (u8)(from + i);
        const NGDynLamp *l = &lamps[number];
        u8 part = number >= count ? 0 : bright ? bright[number] : 16;
        if (part >= 16)
            NGDynLightSetPoint(world, (u8)(first + slot), l->x, l->y, l->z, l->r, l->g, l->b,
                               l->radius);
        else if (part)
            NGDynLightSetPoint(world, (u8)(first + slot), l->x, l->y, l->z,
                               (u8)(NGMulu16(l->r, part) >> 4), (u8)(NGMulu16(l->g, part) >> 4),
                               (u8)(NGMulu16(l->b, part) >> 4), l->radius);
        else
            NGDynLightSetEnabled(world, (u8)(first + slot), 0);
        if (++slot == slots)
            slot = 0;
    }
}

/* === Beams === */

void NGDynLightSetBeams(NGDynLightWorld *world, const NGDynLightBeams *beams) {
    if (!world)
        return;
    NGDynLightBeams *b = &world->beams;
    world->beams_version++;
    world->beams_look++;
    if (!beams) {
        b->width = 0;
        return;
    }
    *b = *beams;
    b->r = at_most_31(b->r);
    b->g = at_most_31(b->g);
    b->b = at_most_31(b->b);
    if (b->every && b->width > b->every)
        b->width = b->every;
    u16 part, rest;
    NG_DIVU16(64u << 8, (u16)(b->edge + 1u), part, rest);
    (void)rest;
    world->beams_part = part;
}

void NGDynLightMoveBeams(NGDynLightWorld *world, s16 x) {
    if (!world || world->beams.x == x)
        return;
    world->beams.x = x;
    if (world->beams.width)
        world->beams_version++;
}

/* How far a place is behind the begin of the last patch before it */
static u16 into_beam(const NGDynLightBeams *b, s16 x, s16 y) {
    s16 into = (s16)(x - b->x - (NGMuls16(b->lean, y) >> 4));
    const u16 every = b->every;
    if (!every)
        return (u16)into;
    /* Without `%`, which divides 32 bits by 32 bits here */
    u16 parts, rest;
    if (into >= 0) {
        if ((u16)into < every)
            return (u16)into;
        NG_DIVU16((u32)(u16)into, every, parts, rest);
    } else {
        NG_DIVU16((u32)(u16)~into, every, parts, rest);
        rest = (u16)(every - 1 - rest);
    }
    (void)parts;
    return rest;
}

/* 0..4 */
static inline u16 beam_step(const NGDynLightWorld *world, u16 into) {
    const NGDynLightBeams *b = &world->beams;
    if (into >= b->width)
        return 0;
    u16 inside = (u16)(b->width - into);
    if (inside > into)
        inside = (u16)(into + 1);
    return inside > b->edge ? 4 : (u16)((u16)NGMulu16(inside, world->beams_part) >> 12);
}

u8 NGDynLightBeamAt(const NGDynLightWorld *world, s16 x, s16 y) {
    if (!world || !world->beams.width || y < world->beams.top || y >= world->beams.bottom)
        return 0;
    return (u8)(beam_step(world, into_beam(&world->beams, x, y)) << 4);
}

/* The next light that may reach a thing: those of the world, and then its beams, which are a
 * light without a place where they fall. NULL at the end */
static const NGDynLight *light_of(const NGDynLightWorld *world, u8 i, s16 x, s16 y,
                                  NGDynLight *beam) {
    if (i < NG_DYNLIGHT_MAX)
        return &world->lights[i];
    u8 much = (i == NG_DYNLIGHT_MAX && world->beams.width) ? NGDynLightBeamAt(world, x, y) : 0;
    if (!much)
        return NULL;
    const NGDynLightBeams *b = &world->beams;
    beam->x = b->from_x;
    beam->y = b->from_y;
    beam->z = b->from_z;
    beam->r = (u8)(NGMulu16(b->r, much) >> 6);
    beam->g = (u8)(NGMulu16(b->g, much) >> 6);
    beam->b = (u8)(NGMulu16(b->b, much) >> 6);
    beam->active = 1;
    beam->radius = 0;
    return beam;
}

void _NGDynLightBeamRow(const NGDynLightWorld *world, s16 x, s16 y, s16 step, u8 count, u8 *steps) {
    const NGDynLightBeams *b = &world->beams;
    if (!b->width || y < b->top || y >= b->bottom) {
        for (; count; count--)
            *steps++ = 0;
        return;
    }
    const u16 every = b->every;
    u16 into = into_beam(b, x, y);
    for (; count; count--) {
        *steps++ = (u8)beam_step(world, into);
        into = (u16)(into + step);
        while (into >= every && every)
            into = (u16)(into - every);
    }
}

/* Compares the steps from `old` to `end` with those that the beams have now. This runs for each row
 * of each surface in every frame that beams move, so a place that stays dark takes 60 cycles */
static _NGBeamChange *piece_changes(const NGDynLightWorld *world, u16 *into_first, u16 width,
                                    u16 step, u16 last, const u8 *old, const u8 *end,
                                    const u8 *zero, _NGBeamChange *out) {
    const u16 every = world->beams.every;
    u16 into = *into_first;
#if defined(__m68k__) && !defined(__CPPCHECK__)
    const u16 edge = world->beams.edge, part = world->beams_part;
    const u8 *after = zero + 1;
    u16 now, scratch;
    __asm__ volatile("1:\n\t"
                     "cmp.w %[width],%[into]\n\t"
                     "bcs.s 5f\n\t"
                     "tst.b (%[old])+\n\t"
                     "bne.s 4f\n"
                     "2:\n\t"
                     "add.w %[step],%[into]\n\t"
                     "cmp.w %[last],%[into]\n\t"
                     "bhi.s 7f\n"
                     "3:\n\t"
                     "cmpa.l %[end],%[old]\n\t"
                     "bne.s 1b\n\t"
                     "bra.s 9f\n"
                     "4:\n\t" /* It was bright */
                     "clr.w %[now]\n\t"
                     "bra.s 8f\n"
                     "5:\n\t" /* In a beam. How far is it from the closer edge? */
                     "move.w %[width],%[now]\n\t"
                     "sub.w %[into],%[now]\n\t"
                     "cmp.w %[into],%[now]\n\t"
                     "bls.s 6f\n\t"
                     "move.w %[into],%[now]\n\t"
                     "addq.w #1,%[now]\n"
                     "6:\n\t"
                     "cmp.w %[edge],%[now]\n\t"
                     "bhi.s 10f\n\t"
                     "mulu.w %[part],%[now]\n\t"
                     "rol.w #4,%[now]\n\t"
                     "and.w #15,%[now]\n"
                     "11:\n\t"
                     "cmp.b (%[old])+,%[now]\n\t"
                     "beq.s 2b\n"
                     "8:\n\t" /* This place changes */
                     "move.w %[old],%[scratch]\n\t"
                     "sub.w %[after],%[scratch]\n\t"
                     "move.b %[scratch],(%[out])+\n\t"
                     "move.b %[now],(%[out])+\n\t"
                     "bra.s 2b\n"
                     "10:\n\t"
                     "moveq #4,%[now]\n\t"
                     "bra.s 11b\n"
                     "7:\n\t" /* The next beam */
                     "sub.w %[every],%[into]\n\t"
                     "cmp.w %[last],%[into]\n\t"
                     "bhi.s 7b\n\t"
                     "bra.s 3b\n"
                     "9:"
                     : [into] "+&d"(into), [old] "+&a"(old), [out] "+&a"(out), [now] "=&d"(now),
                       [scratch] "=&d"(scratch)
                     : [width] "d"(width), [step] "d"(step), [last] "d"(last), [end] "a"(end),
                       [after] "a"(after), [every] "a"(every), [edge] "a"(edge), [part] "d"(part)
                     : "cc", "memory");
#else
    for (; old != end; old++) {
        u8 now = into < width ? (u8)beam_step(world, into) : 0;
        if (*old != now) {
            out->at = (u8)(old - zero);
            out->step = now;
            out++;
        }
        into = (u16)(into + step);
        while (into > last)
            into = (u16)(into - every);
    }
#endif
    *into_first = into;
    return out;
}

u8 _NGDynLightBeamChanges(const NGDynLightWorld *world, s16 x, s16 y, s16 step, u8 count,
                          const u8 *steps, u8 first, u8 size, _NGBeamChange *out) {
    const NGDynLightBeams *b = &world->beams;
    const u16 every = b->every, last = (u16)(every - 1); /* 0xFFFF if there is only one patch */
    u16 width = 0, into = 0;
    if (b->width && y >= b->top && y < b->bottom) {
        width = b->width;
        into = into_beam(b, x, y);
    }
    const _NGBeamChange *begin = out;
    /* The steps are in a ring, so there are up to two pieces */
    const u8 *old = steps + first, *end = steps + size, *zero = old;
    if (end > old + count)
        end = old + count;
    count = (u8)(count - (u8)(end - old));
    for (;;) {
        const u8 *from = old;
        out = piece_changes(world, &into, width, (u16)step, last, old, end, zero, out);
        old = end;
        if (!count)
            return (u8)(out - begin);
        zero = steps - (old - from);
        old = steps;
        end = steps + count;
        count = 0;
    }
}

void _NGDynLightBeamLevels(const NGDynLightWorld *world, u16 levels[5]) {
    const NGDynLightBeams *b = &world->beams;
    for (u8 i = 0; i < 5; i++)
        levels[i] = NG_DYNLIGHT_LEVEL((b->r * i) >> 2, (b->g * i) >> 2, (b->b * i) >> 2);
}

/* When a color gets too bright. If only this one stopped at 31, all bright light would turn
 * white, so the others get darker with it */
static __attribute__((noinline)) u16 too_bright(u16 a, u16 b) {
    u16 r = (u16)((a >> 10) + (b >> 10));
    u16 g = (u16)(((a >> 5) & 31) + ((b >> 5) & 31));
    u16 blue = (u16)((a & 31) + (b & 31));
    u16 most = r > g ? r : g;
    if (blue > most)
        most = blue;
    u16 part, rest;
    NG_DIVU16((31ul << 11) + most - 1, most, part, rest);
    (void)rest;
    return NG_DYNLIGHT_LEVEL((u16)(NGMulu16(r, part) >> 11), (u16)(NGMulu16(g, part) >> 11),
                             (u16)(NGMulu16(blue, part) >> 11));
}

u16 _NGDynLightAddLevels(u16 a, u16 b) {
    u16 sum = (u16)(a + b);
    /* A color that has no room left changes the lowest bit of the next one */
    return ((a ^ b ^ sum) & 0x8420) ? too_bright(a, b) : sum;
}

/* All lights that can reach a thing */
#define LIGHTS (NG_DYNLIGHT_MAX + 1)

typedef struct {
    u16 dx_off; /* +0  (0..32) * 33 into DL_SMUL33 */
    u16 dy_off; /* +2  (0..32) * 33 into DL_SMUL33 */
    u16 dz_off; /* +4  (0..32) * 33 into DL_SMUL33 */
    u16 lr_off; /* +6  (0..31) * 32 into DL_MUL_DIFF */
    u16 lg_off; /* +8  (0..31) * 32 into DL_MUL_DIFF */
    u16 lb_off; /* +10 (0..31) * 32 into DL_MUL_DIFF */
} PreparedDiffuseLight;

static inline u8 prepare_lights_diffuse(const NGDynLightWorld *world, s16 obj_x, s16 obj_y,
                                        u8 flip_h, u8 flip_v, PreparedDiffuseLight out[LIGHTS]) {
    u8 count = 0;

    NGDynLight beam;
    const NGDynLight *l;
    for (u8 i = 0; (l = light_of(world, i, obj_x, obj_y, &beam)) != NULL; i++) {
        if (!l->active) {
            continue;
        }

        s16 vx, vy;
        u16 eff_rad = 0;
        if (l->radius > 0) {
            vx = (s16)(l->x - obj_x);
            vy = (s16)(l->y - obj_y);
            eff_rad = (u16)(l->radius - (l->radius >> 3));
            s16 ax = (vx < 0) ? (s16)-vx : vx;
            s16 ay = (vy < 0) ? (s16)-vy : vy;
            if ((u16)ax >= eff_rad || (u16)ay >= eff_rad) {
                continue;
            }
        } else {
            vx = l->x;
            vy = l->y;
        }

        if (flip_h) {
            vx = (s16)(-vx);
        }
        if (flip_v) {
            vy = (s16)(-vy);
        }
        s16 vz = l->z;

        if (l->radius == 0 || l->radius > 512u) {
            if (vx > 512)
                vx = 512;
            else if (vx < -512)
                vx = -512;
            if (vy > 512)
                vy = 512;
            else if (vy < -512)
                vy = -512;
        }
        if (vz > 512)
            vz = 512;
        else if (vz < -512)
            vz = -512;

        u32 dist_sq = (u32)NGMuls16(vx, vx) + (u32)NGMuls16(vy, vy) + (u32)NGMuls16(vz, vz);

        u16 dist;
        u16 atten = 256;
        if (l->radius > 0) {
            if (dist_sq >= NGMulu16(eff_rad, eff_rad)) {
                continue;
            }
            dist = fast_isqrt(dist_sq);
            if (dist < 1) {
                dist = 1;
            }
            if (dist >= l->radius) {
                continue;
            }
            u16 rem = (u16)(l->radius - dist);
            u16 q, r;
            NG_DIVU16((u32)rem << 8, l->radius, q, r);
            (void)r;
            atten = (u16)(NGMulu16(q, q) >> 8);
            if (atten < 8) {
                continue;
            }
        } else {
            dist = fast_isqrt(dist_sq);
            if (dist < 1) {
                dist = 1;
            }
        }

        u16 inv_d, rem_d;
        NG_DIVU16(127u << 8, dist, inv_d, rem_d);
        (void)rem_d;

        s16 dx = (s16)(NGMuls16(vx, (s16)inv_d) >> 8);
        s16 dy = (s16)(NGMuls16(vy, (s16)inv_d) >> 8);
        s16 dz = (s16)(NGMuls16(vz, (s16)inv_d) >> 8);
        if (dx > 127)
            dx = 127;
        else if (dx < -127)
            dx = -127;
        if (dy > 127)
            dy = 127;
        else if (dy < -127)
            dy = -127;
        if (dz > 127)
            dz = 127;
        else if (dz < -127)
            dz = -127;

        PreparedDiffuseLight *pl = &out[count++];
        u16 dxi = DL_NORM33[(u8)(s8)dx];
        u16 dyi = DL_NORM33[(u8)(s8)dy];
        u16 dzi = DL_NORM33[(u8)(s8)dz];
        pl->dx_off = (u16)((dxi << 5) + dxi);
        pl->dy_off = (u16)((dyi << 5) + dyi);
        pl->dz_off = (u16)((dzi << 5) + dzi);

        u8 lr5 = (u8)(NGMulu16(l->r, atten) >> 8);
        u8 lg5 = (u8)(NGMulu16(l->g, atten) >> 8);
        u8 lb5 = (u8)(NGMulu16(l->b, atten) >> 8);
        if (lr5 > 31)
            lr5 = 31;
        if (lg5 > 31)
            lg5 = 31;
        if (lb5 > 31)
            lb5 = 31;
        pl->lr_off = (u16)((u16)lr5 << 5);
        pl->lg_off = (u16)((u16)lg5 << 5);
        pl->lb_off = (u16)((u16)lb5 << 5);
    }

    return count;
}

static u8 prepare_lights(const NGDynLightWorld *world, s16 obj_x, s16 obj_y, u8 flip_h, u8 flip_v,
                         u8 spec_str, PreparedLight out[LIGHTS]) {
    u8 count = 0;

    NGDynLight beam;
    const NGDynLight *l;
    for (u8 i = 0; (l = light_of(world, i, obj_x, obj_y, &beam)) != NULL; i++) {
        if (!l->active) {
            continue;
        }

        s16 vx = (l->radius > 0) ? (s16)(l->x - obj_x) : l->x;
        s16 vy = (l->radius > 0) ? (s16)(l->y - obj_y) : l->y;

        /* Fast AABB pre-rejection before squaring & isqrt:
         * atten < 8 rejects dist > 0.823 * radius, so eff_rad = 0.875 * radius is conservative. */
        if (l->radius > 0) {
            u16 eff_rad = (u16)(l->radius - (l->radius >> 3));
            s16 ax = (vx < 0) ? (s16)-vx : vx;
            s16 ay = (vy < 0) ? (s16)-vy : vy;
            if ((u16)ax >= eff_rad || (u16)ay >= eff_rad) {
                continue;
            }
        }

        if (flip_h) {
            vx = (s16)(-vx);
        }
        if (flip_v) {
            vy = (s16)(-vy);
        }
        s16 vz = l->z;

        /* Clamp components to avoid overflow in vx*vx + vy*vy + vz*vz */
        if (vx > 512)
            vx = 512;
        else if (vx < -512)
            vx = -512;
        if (vy > 512)
            vy = 512;
        else if (vy < -512)
            vy = -512;
        if (vz > 512)
            vz = 512;
        else if (vz < -512)
            vz = -512;

        u32 dist_sq = (u32)NGMuls16(vx, vx) + (u32)NGMuls16(vy, vy) + (u32)NGMuls16(vz, vz);
        if (l->radius > 0) {
            u16 eff_rad = (u16)(l->radius - (l->radius >> 3));
            if (dist_sq >= NGMulu16(eff_rad, eff_rad)) {
                continue;
            }
        }
        u16 dist = fast_isqrt(dist_sq);
        if (dist < 1) {
            dist = 1;
        }

        /* Quadratic distance attenuation in 0..256 (0 outside radius) */
        u16 atten = 256;
        if (l->radius > 0) {
            if (dist >= l->radius) {
                continue;
            }
            u16 rem = (u16)(l->radius - dist);
            u16 q, r;
            NG_DIVU16((u32)rem << 8, l->radius, q, r);
            (void)r;
            atten = (u16)(NGMulu16(q, q) >> 8);
            if (atten < 8) {
                continue;
            }
        }

        /* Compute reciprocal inv_dist = (127 << 8) / dist using single hardware DIVU.W */
        u16 inv_d, rem_d;
        NG_DIVU16(127u << 8, dist, inv_d, rem_d);
        (void)rem_d;

        s16 dx = (s16)(NGMuls16(vx, (s16)inv_d) >> 8);
        s16 dy = (s16)(NGMuls16(vy, (s16)inv_d) >> 8);
        s16 dz = (s16)(NGMuls16(vz, (s16)inv_d) >> 8);
        if (dx > 127)
            dx = 127;
        else if (dx < -127)
            dx = -127;
        if (dy > 127)
            dy = 127;
        else if (dy < -127)
            dy = -127;
        if (dz > 127)
            dz = 127;
        else if (dz < -127)
            dz = -127;

        PreparedLight *pl = &out[count++];
        pl->dx_row = DL_SMUL33[DL_NORM33[(u8)(s8)dx]];
        pl->dy_row = DL_SMUL33[DL_NORM33[(u8)(s8)dy]];
        pl->dz_row = DL_SMUL33[DL_NORM33[(u8)(s8)dz]];

        u8 lr5 = (u8)(NGMulu16(l->r, atten) >> 8);
        u8 lg5 = (u8)(NGMulu16(l->g, atten) >> 8);
        u8 lb5 = (u8)(NGMulu16(l->b, atten) >> 8);
        if (lr5 > 31)
            lr5 = 31;
        if (lg5 > 31)
            lg5 = 31;
        if (lb5 > 31)
            lb5 = 31;
        pl->lr_row = DL_MUL_DIFF[lr5];
        pl->lg_row = DL_MUL_DIFF[lg5];
        pl->lb_row = DL_MUL_DIFF[lb5];

        if (spec_str > 0) {
            /* Blinn-Phong half-vector H = normalize(L + V) with view V = (0, 0, +127) */
            s16 hvx = dx;
            s16 hvy = dy;
            s16 hvz = (s16)(dz + 127);
            u32 hlen_sq =
                (u32)NGMuls16(hvx, hvx) + (u32)NGMuls16(hvy, hvy) + (u32)NGMuls16(hvz, hvz);
            u16 hlen = fast_isqrt(hlen_sq);
            if (hlen < 1) {
                hlen = 1;
            }
            u16 inv_h, rem_h;
            NG_DIVU16(127u << 8, hlen, inv_h, rem_h);
            (void)rem_h;

            s16 hx = (s16)(NGMuls16(hvx, (s16)inv_h) >> 8);
            s16 hy = (s16)(NGMuls16(hvy, (s16)inv_h) >> 8);
            s16 hz = (s16)(NGMuls16(hvz, (s16)inv_h) >> 8);
            if (hx > 127)
                hx = 127;
            else if (hx < -127)
                hx = -127;
            if (hy > 127)
                hy = 127;
            else if (hy < -127)
                hy = -127;
            if (hz > 127)
                hz = 127;
            else if (hz < -127)
                hz = -127;

            pl->hx_row = DL_SMUL33[DL_NORM33[(u8)(s8)hx]];
            pl->hy_row = DL_SMUL33[DL_NORM33[(u8)(s8)hy]];
            pl->hz_row = DL_SMUL33[DL_NORM33[(u8)(s8)hz]];

            u8 sr5 = (u8)(NGMulu16(lr5, spec_str) >> 5);
            u8 sg5 = (u8)(NGMulu16(lg5, spec_str) >> 5);
            u8 sb5 = (u8)(NGMulu16(lb5, spec_str) >> 5);
            if (sr5 > 31)
                sr5 = 31;
            if (sg5 > 31)
                sg5 = 31;
            if (sb5 > 31)
                sb5 = 31;
            pl->sr_row = DL_MUL_SPEC[sr5];
            pl->sg_row = DL_MUL_SPEC[sg5];
            pl->sb_row = DL_MUL_SPEC[sb5];
        } else {
            pl->hx_row = NULL;
            pl->hy_row = NULL;
            pl->hz_row = NULL;
            pl->sr_row = NULL;
            pl->sg_row = NULL;
            pl->sb_row = NULL;
        }
    }

    return count;
}

void NGDynLightComputeAmbient(const NGDynLightWorld *world, const NGDynLightMaterial *mat,
                              NGColor out_pal[NG_PAL_SIZE]) {
    if (!world || !mat || !out_pal) {
        return;
    }

    out_pal[0] = 0x8000u;

    u8 n = mat->bucket_count;
    if (n > NG_DYNLIGHT_BUCKETS) {
        n = NG_DYNLIGHT_BUCKETS;
    }

    u16 ar = (u16)((world->amb_r > 31) ? 31 : world->amb_r);
    u16 ag = (u16)((world->amb_g > 31) ? 31 : world->amb_g);
    u16 ab = (u16)((world->amb_b > 31) ? 31 : world->amb_b);

    const u16 *pr = &DL_PACK_RGB[ar << 5];
    const u16 *pg = &DL_PACK_RGB[2048u + (ag << 5)];
    const u16 *pb = &DL_PACK_RGB[4096u + (ab << 5)];

    const NGDynLightBucket *bk = mat->buckets;
    NGColor *dst = &out_pal[1];

#if defined(__m68k__) && !defined(__CPPCHECK__)
    if (n > 0) {
        u16 cnt = (u16)(n - 1u);
        u16 idx = 0;
        u16 col;
        __asm__ volatile(
            "1:\n\t"
            "move.b (%[bk])+, %[idx]\n\t"
            "and.w #31, %[idx]\n\t"
            "add.w %[idx], %[idx]\n\t"
            "move.w (%[pr], %[idx].w), %[col]\n\t"
            "move.b (%[bk])+, %[idx]\n\t"
            "and.w #31, %[idx]\n\t"
            "add.w %[idx], %[idx]\n\t"
            "or.w (%[pg], %[idx].w), %[col]\n\t"
            "move.b (%[bk])+, %[idx]\n\t"
            "and.w #31, %[idx]\n\t"
            "add.w %[idx], %[idx]\n\t"
            "or.w (%[pb], %[idx].w), %[col]\n\t"
            "move.w %[col], (%[dst])+\n\t"
            "addq.l #3, %[bk]\n\t"
            "dbra %[cnt], 1b\n\t"
            : [bk] "+a"(bk), [dst] "+a"(dst), [cnt] "+d"(cnt), [idx] "=&d"(idx), [col] "=&d"(col)
            : [pr] "a"(pr), [pg] "a"(pg), [pb] "a"(pb)
            : "memory", "cc");
    }
#else
    for (u8 i = n; i > 0; i--, bk++) {
        *dst++ = (NGColor)(pr[bk->r & 31u] | pg[bk->g & 31u] | pb[bk->b & 31u]);
    }
#endif

    for (u8 i = (u8)(n + 1u); i < NG_PAL_SIZE; i++) {
        out_pal[i] = NG_COLOR_BLACK;
    }
}

#if defined(__m68k__) && !defined(__CPPCHECK__)
typedef struct {
    u16 dx_off;   /* +0  */
    u16 dy_off;   /* +2  */
    u16 dz_off;   /* +4  */
    u16 hx_off;   /* +6  */
    u16 hy_off;   /* +8  */
    u16 hz_off;   /* +10 */
    u16 lr_off;   /* +12 */
    u16 lg_off;   /* +14 */
    u16 lb_off;   /* +16 */
    u16 amb_r;    /* +18 */
    u16 amb_g64;  /* +20 */
    u16 amb_b128; /* +22 */
    u16 amb_r5;   /* +24 */
    u16 amb_g5;   /* +26 */
    u16 amb_b5;   /* +28 */
    u16 has_spec; /* +30 */
} Light1FastCtx;

static __attribute__((noinline)) void compute_1light_m68k(const NGDynLightMaterial *mat,
                                                          const PreparedLight *lp, u16 amb_r,
                                                          u16 amb_g, u16 amb_b, u8 spec_str, u8 n,
                                                          NGColor out_pal[NG_PAL_SIZE]) {
    Light1FastCtx ctx;
    const s8 *smul = &DL_SMUL33[0][0];
    const u8 *mdiff = &DL_MUL_DIFF[0][0];
    const u16 *prgb = DL_PACK_RGB;

    ctx.dx_off = (u16)(lp->dx_row - smul);
    ctx.dy_off = (u16)(lp->dy_row - smul);
    ctx.dz_off = (u16)(lp->dz_row - smul);
    ctx.hx_off = spec_str ? (u16)(lp->hx_row - smul) : 0u;
    ctx.hy_off = spec_str ? (u16)(lp->hy_row - smul) : 0u;
    ctx.hz_off = spec_str ? (u16)(lp->hz_row - smul) : 0u;
    ctx.lr_off = (u16)(lp->lr_row - mdiff);
    ctx.lg_off = (u16)(lp->lg_row - mdiff);
    ctx.lb_off = (u16)(lp->lb_row - mdiff);
    ctx.amb_r = amb_r;
    ctx.amb_g64 = (u16)(amb_g + 64u);
    ctx.amb_b128 = (u16)(amb_b + 128u);
    ctx.amb_r5 = (u16)(amb_r << 5);
    ctx.amb_g5 = (u16)((amb_g + 64u) << 5);
    ctx.amb_b5 = (u16)((amb_b + 128u) << 5);
    ctx.has_spec = spec_str ? 1u : 0u;

    const NGDynLightBucket *bk = mat->buckets;
    NGColor *dst = &out_pal[1];
    Light1FastCtx *cptr = &ctx;
    u16 cnt = (u16)(n - 1u);
    u16 nx, ny, nz, acc, tmp;

    __asm__ volatile("1:\n\t"
                     "move.b 3(%[bk]), %[nx]\n\t"
                     "ext.w %[nx]\n\t"
                     "add.w #132, %[nx]\n\t"
                     "lsr.w #3, %[nx]\n\t"
                     "move.b 4(%[bk]), %[ny]\n\t"
                     "ext.w %[ny]\n\t"
                     "add.w #132, %[ny]\n\t"
                     "lsr.w #3, %[ny]\n\t"
                     "move.b 5(%[bk]), %[nz]\n\t"
                     "ext.w %[nz]\n\t"
                     "add.w #132, %[nz]\n\t"
                     "lsr.w #3, %[nz]\n\t"
                     "move.w (%[ctx]), %[tmp]\n\t"
                     "add.w %[nx], %[tmp]\n\t"
                     "move.b (%[smul], %[tmp].w), %[acc]\n\t"
                     "ext.w %[acc]\n\t"
                     "move.w 2(%[ctx]), %[tmp]\n\t"
                     "add.w %[ny], %[tmp]\n\t"
                     "move.b (%[smul], %[tmp].w), %[tmp]\n\t"
                     "ext.w %[tmp]\n\t"
                     "add.w %[tmp], %[acc]\n\t"
                     "move.w 4(%[ctx]), %[tmp]\n\t"
                     "add.w %[nz], %[tmp]\n\t"
                     "move.b (%[smul], %[tmp].w), %[tmp]\n\t"
                     "ext.w %[tmp]\n\t"
                     "add.w %[tmp], %[acc]\n\t"
                     "ble 2f\n\t"
                     "cmp.w #127, %[acc]\n\t"
                     "ble 3f\n\t"
                     "moveq #127, %[acc]\n\t"
                     "3:\n\t"
                     "lsr.w #2, %[acc]\n\t"
                     "tst.w 30(%[ctx])\n\t"
                     "beq 4f\n\t"
                     "move.w 6(%[ctx]), %[tmp]\n\t"
                     "add.w %[nx], %[tmp]\n\t"
                     "move.b (%[smul], %[tmp].w), %[nx]\n\t"
                     "ext.w %[nx]\n\t"
                     "move.w 8(%[ctx]), %[tmp]\n\t"
                     "add.w %[ny], %[tmp]\n\t"
                     "move.b (%[smul], %[tmp].w), %[tmp]\n\t"
                     "ext.w %[tmp]\n\t"
                     "add.w %[tmp], %[nx]\n\t"
                     "move.w 10(%[ctx]), %[tmp]\n\t"
                     "add.w %[nz], %[tmp]\n\t"
                     "move.b (%[smul], %[tmp].w), %[tmp]\n\t"
                     "ext.w %[tmp]\n\t"
                     "add.w %[tmp], %[nx]\n\t"
                     "cmp.w #100, %[nx]\n\t"
                     "bge 5f\n\t"
                     "4:\n\t"
                     "move.w 12(%[ctx]), %[tmp]\n\t"
                     "add.w %[acc], %[tmp]\n\t"
                     "moveq #0, %[nx]\n\t"
                     "move.b (%[mdiff], %[tmp].w), %[nx]\n\t"
                     "add.w 18(%[ctx]), %[nx]\n\t"
                     "lsl.w #5, %[nx]\n\t"
                     "or.b (%[bk])+, %[nx]\n\t"
                     "add.w %[nx], %[nx]\n\t"
                     "move.w (%[prgb], %[nx].w), %[ny]\n\t"
                     "move.w 14(%[ctx]), %[tmp]\n\t"
                     "add.w %[acc], %[tmp]\n\t"
                     "moveq #0, %[nx]\n\t"
                     "move.b (%[mdiff], %[tmp].w), %[nx]\n\t"
                     "add.w 20(%[ctx]), %[nx]\n\t"
                     "lsl.w #5, %[nx]\n\t"
                     "or.b (%[bk])+, %[nx]\n\t"
                     "add.w %[nx], %[nx]\n\t"
                     "or.w (%[prgb], %[nx].w), %[ny]\n\t"
                     "move.w 16(%[ctx]), %[tmp]\n\t"
                     "add.w %[acc], %[tmp]\n\t"
                     "moveq #0, %[nx]\n\t"
                     "move.b (%[mdiff], %[tmp].w), %[nx]\n\t"
                     "add.w 22(%[ctx]), %[nx]\n\t"
                     "lsl.w #5, %[nx]\n\t"
                     "or.b (%[bk])+, %[nx]\n\t"
                     "add.w %[nx], %[nx]\n\t"
                     "or.w (%[prgb], %[nx].w), %[ny]\n\t"
                     "move.w %[ny], (%[dst])+\n\t"
                     "addq.l #3, %[bk]\n\t"
                     "dbra %[cnt], 1b\n\t"
                     "bra 6f\n\t"
                     "2:\n\t"
                     "move.w 24(%[ctx]), %[nx]\n\t"
                     "or.b (%[bk])+, %[nx]\n\t"
                     "add.w %[nx], %[nx]\n\t"
                     "move.w (%[prgb], %[nx].w), %[ny]\n\t"
                     "move.w 26(%[ctx]), %[nx]\n\t"
                     "or.b (%[bk])+, %[nx]\n\t"
                     "add.w %[nx], %[nx]\n\t"
                     "or.w (%[prgb], %[nx].w), %[ny]\n\t"
                     "move.w 28(%[ctx]), %[nx]\n\t"
                     "or.b (%[bk])+, %[nx]\n\t"
                     "add.w %[nx], %[nx]\n\t"
                     "or.w (%[prgb], %[nx].w), %[ny]\n\t"
                     "move.w %[ny], (%[dst])+\n\t"
                     "addq.l #3, %[bk]\n\t"
                     "dbra %[cnt], 1b\n\t"
                     "bra 6f\n\t"
                     "5:\n\t"
                     "addq.w #1, 30(%[ctx])\n\t"
                     "sub.w #73, %[nx]\n\t"
                     "cmp.w #55, %[nx]\n\t"
                     "ble 7f\n\t"
                     "moveq #55, %[nx]\n\t"
                     "7:\n\t"
                     "lsl.w #7, %[acc]\n\t"
                     "or.w %[acc], %[nx]\n\t"
                     "bset #15, %[nx]\n\t"
                     "move.w %[nx], (%[dst])+\n\t"
                     "addq.l #6, %[bk]\n\t"
                     "dbra %[cnt], 1b\n\t"
                     "6:\n\t"
                     : [bk] "+a"(bk), [dst] "+a"(dst), [cnt] "+d"(cnt), [nx] "=&d"(nx),
                       [ny] "=&d"(ny), [nz] "=&d"(nz), [acc] "=&d"(acc), [tmp] "=&d"(tmp)
                     : [smul] "a"(smul), [mdiff] "a"(mdiff), [prgb] "a"(prgb), [ctx] "a"(cptr)
                     : "memory", "cc");

    /* Rare specular hit fixup (only buckets with ndoth >= 100) */
    if (ctx.has_spec > 1u) {
        const u8 *lr_r = lp->lr_row;
        const u8 *lg_r = lp->lg_row;
        const u8 *lb_r = lp->lb_row;
        const u8 *sr_r = lp->sr_row;
        const u8 *sg_r = lp->sg_row;
        const u8 *sb_r = lp->sb_row;
        const u8 *albedo_tbl = &DL_MUL_ALBEDO[0][0];
        const NGDynLightBucket *b = mat->buckets;
        NGColor *p = &out_pal[1];
        for (u8 i = n; i > 0; i--, b++, p++) {
            u16 v = *p;
            if (v & 0x8000u) {
                u16 f5 = (v >> 7) & 31u;
                u16 sp5 = SPEC_CURVE5[v & 63u];
                u16 idx_r = (u16)(((u16)(amb_r + lr_r[f5]) << 5) | (b->r & 31u));
                u16 idx_g = (u16)(((u16)(amb_g + lg_r[f5]) << 5) | (b->g & 31u));
                u16 idx_b = (u16)(((u16)(amb_b + lb_r[f5]) << 5) | (b->b & 31u));
                u16 out_r = (u16)(albedo_tbl[idx_r] + sr_r[sp5]);
                u16 out_g = (u16)(albedo_tbl[idx_g] + sg_r[sp5]);
                u16 out_b = (u16)(albedo_tbl[idx_b] + sb_r[sp5]);
                *p = (NGColor)(PACK_R64[out_r] | PACK_G64[out_g] | PACK_B64[out_b]);
            }
        }
    }
}

/* The sums are bytes. A light adds up to 60 to them, so after three of them this is necessary.
 * What stops at 63 now would have done so in the end */
#define LIGHTS_IN_A_BYTE 3
static void stop_at_63(u8 *sums, u8 count) {
    for (; count; count--, sums++) {
        if (*sums > 63)
            *sums = 63;
    }
}

typedef struct {
    u16 dx_off; /* +0  */
    u16 dy_off; /* +2  */
    u16 dz_off; /* +4  */
    u16 lr_off; /* +6  */
    u16 lg_off; /* +8  */
    u16 lb_off; /* +10 */
} LightNDiffEntry;

/* Zero-spill multi-light diffuse 68000 fast path (used for specular == 0
 * materials such as tilemap walls illuminated by 2..4 simultaneous bullets). */
static __attribute__((noinline)) void
compute_nlight_diffuse_m68k(const NGDynLightMaterial *mat, const PreparedLight *pl, u8 light_count,
                            u16 amb_r, u16 amb_g, u16 amb_b, u8 n, NGColor out_pal[NG_PAL_SIZE]) {
    u8 norm_buf[NG_DYNLIGHT_BUCKETS * 3];
    u8 diff_buf[NG_DYNLIGHT_BUCKETS * 3];

    /* Pass 1: quantize bucket normals once & seed diff_buf with ambient */
    {
        const NGDynLightBucket *bk = mat->buckets;
        u8 *np = norm_buf;
        u8 *dp = diff_buf;
        u16 cnt = (u16)(n - 1u);
        u16 tmp;
        __asm__ volatile(
            "1:\n\t"
            "move.b 3(%[bk]), %[tmp]\n\t"
            "ext.w %[tmp]\n\t"
            "add.w #132, %[tmp]\n\t"
            "lsr.w #3, %[tmp]\n\t"
            "move.b %[tmp], (%[np])+\n\t"
            "move.b 4(%[bk]), %[tmp]\n\t"
            "ext.w %[tmp]\n\t"
            "add.w #132, %[tmp]\n\t"
            "lsr.w #3, %[tmp]\n\t"
            "move.b %[tmp], (%[np])+\n\t"
            "move.b 5(%[bk]), %[tmp]\n\t"
            "ext.w %[tmp]\n\t"
            "add.w #132, %[tmp]\n\t"
            "lsr.w #3, %[tmp]\n\t"
            "move.b %[tmp], (%[np])+\n\t"
            "move.b %[ar], (%[dp])+\n\t"
            "move.b %[ag], (%[dp])+\n\t"
            "move.b %[ab], (%[dp])+\n\t"
            "addq.l #6, %[bk]\n\t"
            "dbra %[cnt], 1b\n\t"
            : [bk] "+a"(bk), [np] "+a"(np), [dp] "+a"(dp), [cnt] "+d"(cnt), [tmp] "=&d"(tmp)
            : [ar] "d"(amb_r), [ag] "d"(amb_g), [ab] "d"(amb_b)
            : "memory", "cc");
    }

    /* Pass 2: accumulate each active light's diffuse contribution into diff_buf */
    const s8 *smul = &DL_SMUL33[0][0];
    const u8 *mdiff = &DL_MUL_DIFF[0][0];
    for (u8 l = 0; l < light_count; l++) {
        if (l == LIGHTS_IN_A_BYTE || l == 2 * LIGHTS_IN_A_BYTE)
            stop_at_63(diff_buf, (u8)(n * 3));
        LightNDiffEntry ent;
        ent.dx_off = (u16)(pl[l].dx_row - smul);
        ent.dy_off = (u16)(pl[l].dy_row - smul);
        ent.dz_off = (u16)(pl[l].dz_row - smul);
        ent.lr_off = (u16)(pl[l].lr_row - mdiff);
        ent.lg_off = (u16)(pl[l].lg_row - mdiff);
        ent.lb_off = (u16)(pl[l].lb_row - mdiff);

        const u8 *np = norm_buf;
        u8 *dp = diff_buf;
        const LightNDiffEntry *ep = &ent;
        u16 cnt = (u16)(n - 1u);
        u16 idx, acc;
        __asm__ volatile(
            "1:\n\t"
            "moveq #0, %[idx]\n\t"
            "move.b (%[np])+, %[idx]\n\t"
            "add.w (%[ep]), %[idx]\n\t"
            "move.b (%[smul], %[idx].w), %[acc]\n\t"
            "ext.w %[acc]\n\t"
            "moveq #0, %[idx]\n\t"
            "move.b (%[np])+, %[idx]\n\t"
            "add.w 2(%[ep]), %[idx]\n\t"
            "move.b (%[smul], %[idx].w), %[idx]\n\t"
            "ext.w %[idx]\n\t"
            "add.w %[idx], %[acc]\n\t"
            "moveq #0, %[idx]\n\t"
            "move.b (%[np])+, %[idx]\n\t"
            "add.w 4(%[ep]), %[idx]\n\t"
            "move.b (%[smul], %[idx].w), %[idx]\n\t"
            "ext.w %[idx]\n\t"
            "add.w %[idx], %[acc]\n\t"
            "ble 2f\n\t"
            "cmp.w #127, %[acc]\n\t"
            "ble 3f\n\t"
            "moveq #127, %[acc]\n\t"
            "3:\n\t"
            "lsr.w #2, %[acc]\n\t"
            "move.w 6(%[ep]), %[idx]\n\t"
            "add.w %[acc], %[idx]\n\t"
            "move.b (%[mdiff], %[idx].w), %[idx]\n\t"
            "add.b %[idx], (%[dp])+\n\t"
            "move.w 8(%[ep]), %[idx]\n\t"
            "add.w %[acc], %[idx]\n\t"
            "move.b (%[mdiff], %[idx].w), %[idx]\n\t"
            "add.b %[idx], (%[dp])+\n\t"
            "move.w 10(%[ep]), %[idx]\n\t"
            "add.w %[acc], %[idx]\n\t"
            "move.b (%[mdiff], %[idx].w), %[idx]\n\t"
            "add.b %[idx], (%[dp])+\n\t"
            "dbra %[cnt], 1b\n\t"
            "bra 4f\n\t"
            "2:\n\t"
            "addq.l #3, %[dp]\n\t"
            "dbra %[cnt], 1b\n\t"
            "4:\n\t"
            : [np] "+a"(np), [dp] "+a"(dp), [cnt] "+d"(cnt), [idx] "=&d"(idx), [acc] "=&d"(acc)
            : [smul] "a"(smul), [mdiff] "a"(mdiff), [ep] "a"(ep)
            : "memory", "cc");
    }

    /* Pass 3: clamp accumulated diffuse <= 63 and pack RGB5 via DL_PACK_RGB */
    {
        const NGDynLightBucket *bk = mat->buckets;
        const u8 *dp = diff_buf;
        NGColor *dst = &out_pal[1];
        const u16 *prgb = DL_PACK_RGB;
        u16 cnt = (u16)(n - 1u);
        u16 idx, col;
        __asm__ volatile("1:\n\t"
                         "moveq #0, %[idx]\n\t"
                         "move.b (%[dp])+, %[idx]\n\t"
                         "cmp.w #63, %[idx]\n\t"
                         "ble 2f\n\t"
                         "moveq #63, %[idx]\n\t"
                         "2:\n\t"
                         "lsl.w #5, %[idx]\n\t"
                         "or.b (%[bk])+, %[idx]\n\t"
                         "add.w %[idx], %[idx]\n\t"
                         "move.w (%[prgb], %[idx].w), %[col]\n\t"
                         "moveq #0, %[idx]\n\t"
                         "move.b (%[dp])+, %[idx]\n\t"
                         "cmp.w #63, %[idx]\n\t"
                         "ble 3f\n\t"
                         "moveq #63, %[idx]\n\t"
                         "3:\n\t"
                         "add.w #64, %[idx]\n\t"
                         "lsl.w #5, %[idx]\n\t"
                         "or.b (%[bk])+, %[idx]\n\t"
                         "add.w %[idx], %[idx]\n\t"
                         "or.w (%[prgb], %[idx].w), %[col]\n\t"
                         "moveq #0, %[idx]\n\t"
                         "move.b (%[dp])+, %[idx]\n\t"
                         "cmp.w #63, %[idx]\n\t"
                         "ble 4f\n\t"
                         "moveq #63, %[idx]\n\t"
                         "4:\n\t"
                         "add.w #128, %[idx]\n\t"
                         "lsl.w #5, %[idx]\n\t"
                         "or.b (%[bk])+, %[idx]\n\t"
                         "add.w %[idx], %[idx]\n\t"
                         "or.w (%[prgb], %[idx].w), %[col]\n\t"
                         "move.w %[col], (%[dst])+\n\t"
                         "addq.l #3, %[bk]\n\t"
                         "dbra %[cnt], 1b\n\t"
                         : [bk] "+a"(bk), [dp] "+a"(dp), [dst] "+a"(dst), [cnt] "+d"(cnt),
                           [idx] "=&d"(idx), [col] "=&d"(col)
                         : [prgb] "a"(prgb)
                         : "memory", "cc");
    }
}
#endif

void NGDynLightComputePaletteFlipped(const NGDynLightWorld *world, const NGDynLightMaterial *mat,
                                     s16 obj_x, s16 obj_y, u8 flip_h, u8 flip_v,
                                     NGColor out_pal[NG_PAL_SIZE]) {
    if (!world || !mat || !out_pal) {
        return;
    }

    u8 spec_str = mat->specular;
    PreparedLight pl[LIGHTS];
    u8 light_count = prepare_lights(world, obj_x, obj_y, flip_h, flip_v, spec_str, pl);
    if (light_count == 0) {
        NGDynLightComputeAmbient(world, mat, out_pal);
        return;
    }

    out_pal[0] = 0x8000u; /* NeoGeo reference / transparent slot */

    u8 n = mat->bucket_count;
    if (n > NG_DYNLIGHT_BUCKETS) {
        n = NG_DYNLIGHT_BUCKETS;
    }

    u16 amb_r = (u16)((world->amb_r > 31) ? 31 : world->amb_r);
    u16 amb_g = (u16)((world->amb_g > 31) ? 31 : world->amb_g);
    u16 amb_b = (u16)((world->amb_b > 31) ? 31 : world->amb_b);

    /* Fast path for 1 active light (common case for localized point lights):
     * zero-spill 68000 inner loop with single-lookup DL_PACK_RGB packing. */
    if (light_count == 1 && has_room(pl[0].lr_row, amb_r) && has_room(pl[0].lg_row, amb_g) &&
        has_room(pl[0].lb_row, amb_b)) {
#if defined(__m68k__) && !defined(__CPPCHECK__)
        if (n > 0) {
            compute_1light_m68k(mat, &pl[0], amb_r, amb_g, amb_b, spec_str, n, out_pal);
        }
#else
        const NGDynLightBucket *bk = mat->buckets;
        NGColor *dst = &out_pal[1];
        const PreparedLight *lp = &pl[0];
        const s8 *dx_r = lp->dx_row;
        const s8 *dy_r = lp->dy_row;
        const s8 *dz_r = lp->dz_row;
        const u8 *lr_r = lp->lr_row;
        const u8 *lg_r = lp->lg_row;
        const u8 *lb_r = lp->lb_row;

        for (u8 i = n; i > 0; i--, bk++) {
            u16 nx_i = norm33_fast(bk->nx);
            u16 ny_i = norm33_fast(bk->ny);
            u16 nz_i = norm33_fast(bk->nz);

            s16 ndotl = dot3_fast(dx_r, dy_r, dz_r, nx_i, ny_i, nz_i);
            if (ndotl <= 0) {
                *dst++ = pack_diff_rgb(amb_r, amb_g, amb_b, bk);
                continue;
            }

            if (ndotl > 127)
                ndotl = 127;
            u16 f5 = (u16)(ndotl >> 2);
            u16 dr = (u16)(amb_r + lr_r[f5]);
            u16 dg = (u16)(amb_g + lg_r[f5]);
            u16 db = (u16)(amb_b + lb_r[f5]);

            if (spec_str > 0) {
                s16 ndoth = dot3_fast(lp->hx_row, lp->hy_row, lp->hz_row, nx_i, ny_i, nz_i);
                if (ndoth >= 100) {
                    s16 idx = (s16)(ndoth - 73);
                    if (idx > 55)
                        idx = 55;
                    u16 sp5 = SPEC_CURVE5[idx];
                    s16 out_r = (s16)(DL_MUL_ALBEDO[dr][bk->r & 31u] + lp->sr_row[sp5]);
                    s16 out_g = (s16)(DL_MUL_ALBEDO[dg][bk->g & 31u] + lp->sg_row[sp5]);
                    s16 out_b = (s16)(DL_MUL_ALBEDO[db][bk->b & 31u] + lp->sb_row[sp5]);
                    *dst++ = (NGColor)(PACK_R64[out_r] | PACK_G64[out_g] | PACK_B64[out_b]);
                    continue;
                }
            }

            *dst++ = pack_diff_rgb(dr, dg, db, bk);
        }
#endif
    } else {
#if defined(__m68k__) && !defined(__CPPCHECK__)
        if (spec_str == 0) {
            if (n > 0) {
                compute_nlight_diffuse_m68k(mat, pl, light_count, amb_r, amb_g, amb_b, n, out_pal);
            }
        } else {
#endif
            const NGDynLightBucket *bk = mat->buckets;
            NGColor *dst = &out_pal[1];
            for (u8 i = n; i > 0; i--, bk++) {
                u16 nx_i = norm33_fast(bk->nx);
                u16 ny_i = norm33_fast(bk->ny);
                u16 nz_i = norm33_fast(bk->nz);

                u16 diff_r = amb_r;
                u16 diff_g = amb_g;
                u16 diff_b = amb_b;
                u16 spec_r = 0;
                u16 spec_g = 0;
                u16 spec_b = 0;

                const PreparedLight *lp = pl;
                for (u8 l = light_count; l > 0; l--, lp++) {
                    s16 ndotl = dot3_fast(lp->dx_row, lp->dy_row, lp->dz_row, nx_i, ny_i, nz_i);
                    if (ndotl > 0) {
                        if (ndotl > 127)
                            ndotl = 127;
                        u16 f5 = (u16)(ndotl >> 2);
                        diff_r = (u16)(diff_r + lp->lr_row[f5]);
                        diff_g = (u16)(diff_g + lp->lg_row[f5]);
                        diff_b = (u16)(diff_b + lp->lb_row[f5]);

                        if (spec_str > 0) {
                            s16 ndoth =
                                dot3_fast(lp->hx_row, lp->hy_row, lp->hz_row, nx_i, ny_i, nz_i);
                            if (ndoth >= 100) {
                                s16 idx = (s16)(ndoth - 73);
                                if (idx > 55)
                                    idx = 55;
                                u16 sp5 = SPEC_CURVE5[idx];
                                spec_r = (u16)(spec_r + lp->sr_row[sp5]);
                                spec_g = (u16)(spec_g + lp->sg_row[sp5]);
                                spec_b = (u16)(spec_b + lp->sb_row[sp5]);
                            }
                        }
                    }
                }

                if (diff_r > 63)
                    diff_r = 63;
                if (diff_g > 63)
                    diff_g = 63;
                if (diff_b > 63)
                    diff_b = 63;

                if ((spec_r | spec_g | spec_b) == 0) {
                    *dst++ = pack_diff_rgb(diff_r, diff_g, diff_b, bk);
                } else {
                    if (spec_r > 31)
                        spec_r = 31;
                    if (spec_g > 31)
                        spec_g = 31;
                    if (spec_b > 31)
                        spec_b = 31;
                    s16 out_r = (s16)(DL_MUL_ALBEDO[diff_r][bk->r & 31u] + spec_r);
                    s16 out_g = (s16)(DL_MUL_ALBEDO[diff_g][bk->g & 31u] + spec_g);
                    s16 out_b = (s16)(DL_MUL_ALBEDO[diff_b][bk->b & 31u] + spec_b);
                    *dst++ = (NGColor)(PACK_R64[out_r] | PACK_G64[out_g] | PACK_B64[out_b]);
                }
            }
#if defined(__m68k__) && !defined(__CPPCHECK__)
        }
#endif
    }

    for (u8 i = (u8)(n + 1u); i < NG_PAL_SIZE; i++) {
        out_pal[i] = NG_COLOR_BLACK;
    }
}

void NGDynLightComputePalette(const NGDynLightWorld *world, const NGDynLightMaterial *mat,
                              s16 obj_x, s16 obj_y, NGColor out_pal[NG_PAL_SIZE]) {
    NGDynLightComputePaletteFlipped(world, mat, obj_x, obj_y, 0, 0, out_pal);
}

void NGDynLightApplyFlipped(const NGDynLightWorld *world, const NGDynLightMaterial *mat, s16 obj_x,
                            s16 obj_y, u8 palette, u8 flip_h, u8 flip_v) {
    if (!world || !mat) {
        return;
    }
    NGColor *qdst = NGPalQueueAlloc(palette);
    if (qdst) {
        NGDynLightComputePaletteFlipped(world, mat, obj_x, obj_y, flip_h, flip_v, qdst);
    } else {
        NGColor pal[NG_PAL_SIZE];
        NGDynLightComputePaletteFlipped(world, mat, obj_x, obj_y, flip_h, flip_v, pal);
        NGPalSet(palette, pal);
    }
}

void NGDynLightApplyToPalette(const NGDynLightWorld *world, const NGDynLightMaterial *mat,
                              s16 obj_x, s16 obj_y, u8 palette) {
    NGDynLightApplyFlipped(world, mat, obj_x, obj_y, palette, 0, 0);
}

void NGDynLightApply(const NGDynLightWorld *world, const NGDynLightMaterial *mat, s16 obj_x,
                     s16 obj_y) {
    if (!mat) {
        return;
    }
    NGDynLightApplyFlipped(world, mat, obj_x, obj_y, mat->palette, 0, 0);
}

/* ============================================================
 * Pre-quantized Batch Evaluation & Fast RGB5 Palette Blending
 * ============================================================ */

void NGDynLightPrepMaterial(const NGDynLightMaterial *mat, NGDynLightPrepped *out) {
    if (!mat || !out) {
        return;
    }
    u8 n = mat->bucket_count;
    if (n > NG_DYNLIGHT_BUCKETS) {
        n = NG_DYNLIGHT_BUCKETS;
    }
    out->bucket_count = n;
    out->specular = mat->specular;
    out->_pad = 0;

    for (u8 i = 0; i < n; i++) {
        const NGDynLightBucket *bk = &mat->buckets[i];
        NGDynLightPrepBucket *pb = &out->buckets[i];
        pb->nx_i = norm33_fast(bk->nx);
        pb->ny_i = norm33_fast(bk->ny);
        pb->nz_i = norm33_fast(bk->nz);
        pb->r2 = (u8)((bk->r & 31u) << 1);
        pb->g2 = (u8)((bk->g & 31u) << 1);
        pb->b2 = (u8)((bk->b & 31u) << 1);
        pb->_pad = 0;
    }
}

#if defined(__m68k__) && !defined(__CPPCHECK__)
typedef struct {
    PreparedDiffuseLight l; /* +0..+11 */
    u16 amb_r;              /* +12 */
    u16 amb_g64;            /* +14 */
    u16 amb_b128;           /* +16 */
    u16 amb_r6;             /* +18 */
    u16 amb_g6;             /* +20 */
    u16 amb_b6;             /* +22 */
} Light1PreppedCtx;

/* Ultra-fast 1-light diffuse-only prepped kernel: sequential u16 normal reads
 * and pre-doubled RGB5 albedo eliminate all moveq clears and index shifts. */
static inline void run_1light_prepped_diffuse_m68k(const NGDynLightPrepped *prep,
                                                   const PreparedDiffuseLight *lp, u16 amb_r,
                                                   u16 amb_g, u16 amb_b, u8 n,
                                                   NGColor out_pal[NG_PAL_SIZE]) {
    const s8 *smul = &DL_SMUL33[0][0];
    const u8 *mdiff = &DL_MUL_DIFF[0][0];
    const u16 *prgb = DL_PACK_RGB;

    Light1PreppedCtx ctx;
    ctx.l = *lp;
    ctx.amb_r = amb_r;
    ctx.amb_g64 = (u16)(amb_g + 64u);
    ctx.amb_b128 = (u16)(amb_b + 128u);
    ctx.amb_r6 = (u16)(amb_r << 6);
    ctx.amb_g6 = (u16)((amb_g + 64u) << 6);
    ctx.amb_b6 = (u16)((amb_b + 128u) << 6);

    const NGDynLightPrepBucket *pb = prep->buckets;
    NGColor *dst = &out_pal[1];
    const Light1PreppedCtx *cptr = &ctx;
    u16 cnt = (u16)(n - 1u);
    u16 tmp, acc, cidx, col;

    __asm__ volatile("1:\n\t"
                     "move.w (%[pb])+, %[tmp]\n\t"
                     "add.w (%[ctx]), %[tmp]\n\t"
                     "move.b (%[smul], %[tmp].w), %[acc]\n\t"
                     "ext.w %[acc]\n\t"
                     "move.w (%[pb])+, %[tmp]\n\t"
                     "add.w 2(%[ctx]), %[tmp]\n\t"
                     "move.b (%[smul], %[tmp].w), %[tmp]\n\t"
                     "ext.w %[tmp]\n\t"
                     "add.w %[tmp], %[acc]\n\t"
                     "move.w (%[pb])+, %[tmp]\n\t"
                     "add.w 4(%[ctx]), %[tmp]\n\t"
                     "move.b (%[smul], %[tmp].w), %[tmp]\n\t"
                     "ext.w %[tmp]\n\t"
                     "add.w %[tmp], %[acc]\n\t"
                     "ble 2f\n\t"
                     "cmp.w #127, %[acc]\n\t"
                     "ble 3f\n\t"
                     "moveq #127, %[acc]\n\t"
                     "3:\n\t"
                     "lsr.w #2, %[acc]\n\t"
                     "move.w 6(%[ctx]), %[tmp]\n\t"
                     "add.w %[acc], %[tmp]\n\t"
                     "moveq #0, %[cidx]\n\t"
                     "move.b (%[mdiff], %[tmp].w), %[cidx]\n\t"
                     "add.w 12(%[ctx]), %[cidx]\n\t"
                     "lsl.w #6, %[cidx]\n\t"
                     "or.b (%[pb])+, %[cidx]\n\t"
                     "move.w (%[prgb], %[cidx].w), %[col]\n\t"
                     "move.w 8(%[ctx]), %[tmp]\n\t"
                     "add.w %[acc], %[tmp]\n\t"
                     "moveq #0, %[cidx]\n\t"
                     "move.b (%[mdiff], %[tmp].w), %[cidx]\n\t"
                     "add.w 14(%[ctx]), %[cidx]\n\t"
                     "lsl.w #6, %[cidx]\n\t"
                     "or.b (%[pb])+, %[cidx]\n\t"
                     "or.w (%[prgb], %[cidx].w), %[col]\n\t"
                     "move.w 10(%[ctx]), %[tmp]\n\t"
                     "add.w %[acc], %[tmp]\n\t"
                     "moveq #0, %[cidx]\n\t"
                     "move.b (%[mdiff], %[tmp].w), %[cidx]\n\t"
                     "add.w 16(%[ctx]), %[cidx]\n\t"
                     "lsl.w #6, %[cidx]\n\t"
                     "or.b (%[pb])+, %[cidx]\n\t"
                     "or.w (%[prgb], %[cidx].w), %[col]\n\t"
                     "move.w %[col], (%[dst])+\n\t"
                     "addq.l #1, %[pb]\n\t"
                     "dbra %[cnt], 1b\n\t"
                     "bra 4f\n\t"
                     "2:\n\t"
                     "move.w 18(%[ctx]), %[cidx]\n\t"
                     "or.b (%[pb])+, %[cidx]\n\t"
                     "move.w (%[prgb], %[cidx].w), %[col]\n\t"
                     "move.w 20(%[ctx]), %[cidx]\n\t"
                     "or.b (%[pb])+, %[cidx]\n\t"
                     "or.w (%[prgb], %[cidx].w), %[col]\n\t"
                     "move.w 22(%[ctx]), %[cidx]\n\t"
                     "or.b (%[pb])+, %[cidx]\n\t"
                     "or.w (%[prgb], %[cidx].w), %[col]\n\t"
                     "move.w %[col], (%[dst])+\n\t"
                     "addq.l #1, %[pb]\n\t"
                     "dbra %[cnt], 1b\n\t"
                     "4:\n\t"
                     : [pb] "+a"(pb), [dst] "+a"(dst), [cnt] "+d"(cnt), [tmp] "=&d"(tmp),
                       [acc] "=&d"(acc), [cidx] "=&d"(cidx), [col] "=&d"(col)
                     : [smul] "a"(smul), [mdiff] "a"(mdiff), [prgb] "a"(prgb), [ctx] "a"(cptr)
                     : "memory", "cc");
}

static __attribute__((noinline)) void
compute_nlight_prepped_diffuse_m68k(const NGDynLightPrepped *prep, const PreparedDiffuseLight *pl,
                                    u8 light_count, u16 amb_r, u16 amb_g, u16 amb_b, u8 n,
                                    NGColor out_pal[NG_PAL_SIZE]) {
    u8 diff_buf[NG_DYNLIGHT_BUCKETS * 3];

    /* Seed diff_buf with ambient */
    {
        u8 *dp = diff_buf;
        u16 cnt = (u16)(n - 1u);
        __asm__ volatile("1:\n\t"
                         "move.b %[ar], (%[dp])+\n\t"
                         "move.b %[ag], (%[dp])+\n\t"
                         "move.b %[ab], (%[dp])+\n\t"
                         "dbra %[cnt], 1b\n\t"
                         : [dp] "+a"(dp), [cnt] "+d"(cnt)
                         : [ar] "d"(amb_r), [ag] "d"(amb_g), [ab] "d"(amb_b)
                         : "memory", "cc");
    }

    /* Accumulate each active light directly from pre-quantized normals */
    const s8 *smul = &DL_SMUL33[0][0];
    const u8 *mdiff = &DL_MUL_DIFF[0][0];
    for (u8 l = 0; l < light_count; l++) {
        if (l == LIGHTS_IN_A_BYTE || l == 2 * LIGHTS_IN_A_BYTE)
            stop_at_63(diff_buf, (u8)(n * 3));
        const NGDynLightPrepBucket *pb = prep->buckets;
        u8 *dp = diff_buf;
        const PreparedDiffuseLight *ep = &pl[l];
        u16 cnt = (u16)(n - 1u);
        u16 idx, acc;
        __asm__ volatile(
            "1:\n\t"
            "move.w (%[pb])+, %[idx]\n\t"
            "add.w (%[ep]), %[idx]\n\t"
            "move.b (%[smul], %[idx].w), %[acc]\n\t"
            "ext.w %[acc]\n\t"
            "move.w (%[pb])+, %[idx]\n\t"
            "add.w 2(%[ep]), %[idx]\n\t"
            "move.b (%[smul], %[idx].w), %[idx]\n\t"
            "ext.w %[idx]\n\t"
            "add.w %[idx], %[acc]\n\t"
            "move.w (%[pb])+, %[idx]\n\t"
            "add.w 4(%[ep]), %[idx]\n\t"
            "move.b (%[smul], %[idx].w), %[idx]\n\t"
            "ext.w %[idx]\n\t"
            "add.w %[idx], %[acc]\n\t"
            "ble 2f\n\t"
            "cmp.w #127, %[acc]\n\t"
            "ble 3f\n\t"
            "moveq #127, %[acc]\n\t"
            "3:\n\t"
            "lsr.w #2, %[acc]\n\t"
            "move.w 6(%[ep]), %[idx]\n\t"
            "add.w %[acc], %[idx]\n\t"
            "move.b (%[mdiff], %[idx].w), %[idx]\n\t"
            "add.b %[idx], (%[dp])+\n\t"
            "move.w 8(%[ep]), %[idx]\n\t"
            "add.w %[acc], %[idx]\n\t"
            "move.b (%[mdiff], %[idx].w), %[idx]\n\t"
            "add.b %[idx], (%[dp])+\n\t"
            "move.w 10(%[ep]), %[idx]\n\t"
            "add.w %[acc], %[idx]\n\t"
            "move.b (%[mdiff], %[idx].w), %[idx]\n\t"
            "add.b %[idx], (%[dp])+\n\t"
            "addq.l #4, %[pb]\n\t"
            "dbra %[cnt], 1b\n\t"
            "bra 4f\n\t"
            "2:\n\t"
            "addq.l #3, %[dp]\n\t"
            "addq.l #4, %[pb]\n\t"
            "dbra %[cnt], 1b\n\t"
            "4:\n\t"
            : [pb] "+a"(pb), [dp] "+a"(dp), [cnt] "+d"(cnt), [idx] "=&d"(idx), [acc] "=&d"(acc)
            : [smul] "a"(smul), [mdiff] "a"(mdiff), [ep] "a"(ep)
            : "memory", "cc");
    }

    /* Pack accumulated diffuse into NeoGeo RGB5 */
    {
        const u8 *pbr = &prep->buckets[0].r2;
        const u8 *dp = diff_buf;
        NGColor *dst = &out_pal[1];
        const u16 *prgb = DL_PACK_RGB;
        u16 cnt = (u16)(n - 1u);
        u16 idx, col;
        __asm__ volatile("1:\n\t"
                         "moveq #0, %[idx]\n\t"
                         "move.b (%[dp])+, %[idx]\n\t"
                         "cmp.w #63, %[idx]\n\t"
                         "ble 2f\n\t"
                         "moveq #63, %[idx]\n\t"
                         "2:\n\t"
                         "lsl.w #6, %[idx]\n\t"
                         "or.b (%[pbr])+, %[idx]\n\t"
                         "move.w (%[prgb], %[idx].w), %[col]\n\t"
                         "moveq #0, %[idx]\n\t"
                         "move.b (%[dp])+, %[idx]\n\t"
                         "cmp.w #63, %[idx]\n\t"
                         "ble 3f\n\t"
                         "moveq #63, %[idx]\n\t"
                         "3:\n\t"
                         "add.w #64, %[idx]\n\t"
                         "lsl.w #6, %[idx]\n\t"
                         "or.b (%[pbr])+, %[idx]\n\t"
                         "or.w (%[prgb], %[idx].w), %[col]\n\t"
                         "moveq #0, %[idx]\n\t"
                         "move.b (%[dp])+, %[idx]\n\t"
                         "cmp.w #63, %[idx]\n\t"
                         "ble 4f\n\t"
                         "moveq #63, %[idx]\n\t"
                         "4:\n\t"
                         "add.w #128, %[idx]\n\t"
                         "lsl.w #6, %[idx]\n\t"
                         "or.b (%[pbr])+, %[idx]\n\t"
                         "or.w (%[prgb], %[idx].w), %[col]\n\t"
                         "move.w %[col], (%[dst])+\n\t"
                         "addq.l #7, %[pbr]\n\t"
                         "dbra %[cnt], 1b\n\t"
                         : [pbr] "+a"(pbr), [dp] "+a"(dp), [dst] "+a"(dst), [cnt] "+d"(cnt),
                           [idx] "=&d"(idx), [col] "=&d"(col)
                         : [prgb] "a"(prgb)
                         : "memory", "cc");
    }
}
#endif

static void compute_prepped_ambient(const NGDynLightPrepped *prep, u16 amb_r, u16 amb_g, u16 amb_b,
                                    u8 n, NGColor out_pal[NG_PAL_SIZE]) {
    const u16 *pr = &DL_PACK_RGB[amb_r << 5];
    const u16 *pg = &DL_PACK_RGB[2048u + (amb_g << 5)];
    const u16 *pb_lut = &DL_PACK_RGB[4096u + (amb_b << 5)];
    NGColor *dst = &out_pal[1];
#if defined(__m68k__) && !defined(__CPPCHECK__)
    const u8 *pb = &prep->buckets[0].r2;
    u16 cnt = (u16)(n - 1u);
    u16 idx = 0;
    u16 col;
    __asm__ volatile(
        "1:\n\t"
        "move.b (%[pb])+, %[idx]\n\t"
        "move.w (%[pr], %[idx].w), %[col]\n\t"
        "move.b (%[pb])+, %[idx]\n\t"
        "or.w (%[pg], %[idx].w), %[col]\n\t"
        "move.b (%[pb])+, %[idx]\n\t"
        "or.w (%[pbl], %[idx].w), %[col]\n\t"
        "move.w %[col], (%[dst])+\n\t"
        "addq.l #7, %[pb]\n\t"
        "dbra %[cnt], 1b\n\t"
        : [pb] "+a"(pb), [dst] "+a"(dst), [cnt] "+d"(cnt), [idx] "+d"(idx), [col] "=&d"(col)
        : [pr] "a"(pr), [pg] "a"(pg), [pbl] "a"(pb_lut)
        : "memory", "cc");
#else
    const NGDynLightPrepBucket *pb = prep->buckets;
    for (u8 i = n; i > 0; i--, pb++) {
        *dst++ = (NGColor)(pr[pb->r2 >> 1] | pg[pb->g2 >> 1] | pb_lut[pb->b2 >> 1]);
    }
#endif
}

/* === Flat surfaces === */

#define FLAT_REACH_MAX 720
#define FLAT_REACH_MIN 33

/* A light as it is needed for one row after the other */
typedef struct {
    s16 x, y;
    s16 reach;
    u16 part;             /* 2^22 / reach^2: d^2 times this is 64 << 16 at the edge */
    const u16 *r, *g, *b; /* Rows of FLAT_LIGHT */
} FlatLight;

static struct {
    const NGDynLightWorld *world;
    u16 version;
    u8 count;
    u16 r, g, b; /* From everywhere, times 64 */
    FlatLight lights[NG_DYNLIGHT_MAX];
} flat;

/* (1 - d^2 / reach^2)^2 in 0..64, for d^2 / reach^2 in 64 steps, times a color of the light */
#define FLAT_ROW(c)                                                                     \
    {                                                                                   \
        64 * (c), 62 * (c), 60 * (c), 58 * (c), 56 * (c), 54 * (c), 53 * (c), 51 * (c), \
        49 * (c), 47 * (c), 46 * (c), 44 * (c), 42 * (c), 41 * (c), 39 * (c), 38 * (c), \
        36 * (c), 35 * (c), 33 * (c), 32 * (c), 30 * (c), 29 * (c), 28 * (c), 26 * (c), \
        25 * (c), 24 * (c), 23 * (c), 21 * (c), 20 * (c), 19 * (c), 18 * (c), 17 * (c), \
        16 * (c), 15 * (c), 14 * (c), 13 * (c), 12 * (c), 11 * (c), 11 * (c), 10 * (c), \
        9 * (c),  8 * (c),  8 * (c),  7 * (c),  6 * (c),  6 * (c),  5 * (c),  5 * (c),  \
        4 * (c),  4 * (c),  3 * (c),  3 * (c),  2 * (c),  2 * (c),  2 * (c),  1 * (c),  \
        1 * (c),  1 * (c),  1 * (c),  0 * (c),  0 * (c),  0 * (c),  0 * (c),  0 * (c),  \
    }
#define FLAT_ROWS(c) FLAT_ROW(c), FLAT_ROW((c) + 1), FLAT_ROW((c) + 2), FLAT_ROW((c) + 3)

/* 4 KB that save three multiplications for each place */
static const u16 FLAT_LIGHT[32][64] = {FLAT_ROWS(0),  FLAT_ROWS(4),  FLAT_ROWS(8),  FLAT_ROWS(12),
                                       FLAT_ROWS(16), FLAT_ROWS(20), FLAT_ROWS(24), FLAT_ROWS(28)};

static __attribute__((noinline)) void prepare_flat(const NGDynLightWorld *world) {
    flat.world = world;
    flat.version = world->version;
    flat.count = 0;
    flat.r = (u16)(at_most_31(world->amb_r) << 6);
    flat.g = (u16)(at_most_31(world->amb_g) << 6);
    flat.b = (u16)(at_most_31(world->amb_b) << 6);
    FlatLight *f = flat.lights;
    const NGDynLight *l = world->lights;
    for (u8 i = NG_DYNLIGHT_MAX; i; i--, l++) {
        if (!l->active || !(l->r | l->g | l->b))
            continue;
        if (l->radius == 0) {
            flat.r = (u16)(flat.r + (l->r << 6));
            flat.g = (u16)(flat.g + (l->g << 6));
            flat.b = (u16)(flat.b + (l->b << 6));
            continue;
        }
        u16 reach = (u16)NG_MAX(l->radius, FLAT_REACH_MIN);
        if (reach > FLAT_REACH_MAX)
            reach = FLAT_REACH_MAX;
        if (reach != (u16)f->reach) {
            u16 part, rest;
            /* Rounded up, so that the edge is never bright */
            NG_DIVU16(1ul << 18, (u16)(NGMulu16(reach, reach) >> 4), part, rest);
            f->reach = (s16)reach;
            f->part = (u16)(part + (rest ? 1 : 0));
        }
        f->x = l->x;
        f->y = l->y;
        f->r = FLAT_LIGHT[at_most_31(l->r)];
        f->g = FLAT_LIGHT[at_most_31(l->g)];
        f->b = FLAT_LIGHT[at_most_31(l->b)];
        f++;
        flat.count++;
    }
}

/* A light on a row of points. The square of the distance is
 *   (dx + step)^2 = dx^2 + (2 * dx * step + step^2),
 * and what is in the parentheses grows by 2 * step^2 from one point to the next. So after
 * the first one, two additions are enough. */
static __attribute__((noinline)) void add_flat(const FlatLight *f, s16 x, s16 y, s16 step, u8 count,
                                               u16 *sum) {
    s16 dy = (s16)(f->y - y);
    if (dy < 0)
        dy = (s16)-dy;
    if (dy >= f->reach)
        return;
    s16 dx = (s16)(x - f->x);
    while (dx <= -f->reach) {
        if (!--count)
            return;
        dx = (s16)(dx + step);
        sum += 3;
    }
    if (dx >= f->reach)
        return;
    u16 part = f->part;
    /* Both squares are below 2^20, and the part is so small that each product fits */
    u32 square =
        NGMulu16((u16)(dx < 0 ? -dx : dx), (u16)(dx < 0 ? -dx : dx)) + NGMulu16((u16)dy, (u16)dy);
    u32 distance = NGMulu16((u16)square, part) + (NGMulu16((u16)(square >> 16), part) << 16);
    /* 2 * dx * step + step^2 = step * (2 * dx + step) */
    s32 grows = NGMuls16((s16)(2 * dx + step), step);
    u32 size = (u32)(grows < 0 ? -grows : grows);
    size = NGMulu16((u16)size, part) + (NGMulu16((u16)(size >> 16), part) << 16);
    s32 change = grows < 0 ? -(s32)size : (s32)size;
    u32 square_step = NGMulu16((u16)step, (u16)step) * 2;
    s32 faster =
        (s32)(NGMulu16((u16)square_step, part) + (NGMulu16((u16)(square_step >> 16), part) << 16));
    const u16 *r = f->r, *g = f->g, *b = f->b;
#if defined(__m68k__) && !defined(__CPPCHECK__)
    /* 134 cycles for a point in the light. The compiler needs twice as many */
    u16 left = (u16)(count - 1), at, color;
    __asm__ volatile("1:\n\t"
                     "move.l %[distance], %[at]\n\t"
                     "swap %[at]\n\t"
                     "cmp.w #63, %[at]\n\t"
                     "bhi.s 2f\n\t"
                     "add.w %[at], %[at]\n\t"
                     "move.w (%[r], %[at].w), %[color]\n\t"
                     "add.w %[color], (%[sum])+\n\t"
                     "move.w (%[g], %[at].w), %[color]\n\t"
                     "add.w %[color], (%[sum])+\n\t"
                     "move.w (%[b], %[at].w), %[color]\n\t"
                     "add.w %[color], (%[sum])+\n\t"
                     "add.l %[change], %[distance]\n\t"
                     "add.l %[faster], %[change]\n\t"
                     "dbra %[left], 1b\n\t"
                     "bra.s 3f\n\t"
                     "2:\n\t"
                     "tst.l %[change]\n\t" /* From here on it only gets further away */
                     "bgt.s 3f\n\t"
                     "addq.l #6, %[sum]\n\t"
                     "add.l %[change], %[distance]\n\t"
                     "add.l %[faster], %[change]\n\t"
                     "dbra %[left], 1b\n\t"
                     "3:"
                     : [sum] "+a"(sum), [left] "+d"(left), [distance] "+d"(distance),
                       [change] "+d"(change), [at] "=&d"(at), [color] "=&d"(color)
                     : [r] "a"(r), [g] "a"(g), [b] "a"(b), [faster] "d"(faster)
                     : "memory", "cc");
#else
    do {
        u16 at = (u16)(distance >> 16);
        if (at < 64) {
            sum[0] = (u16)(sum[0] + r[at]);
            sum[1] = (u16)(sum[1] + g[at]);
            sum[2] = (u16)(sum[2] + b[at]);
        } else if (change > 0) {
            return; /* It only gets further away */
        }
        sum += 3;
        distance += (u32)change;
        change += faster;
    } while (--count);
#endif
}

/* The sum of all lights at a point, if one of the colors is brighter than 31. If only this one
 * stopped there, all bright light would turn white */
static __attribute__((noinline)) u16 dazzled(u16 r, u16 g, u16 b) {
    u16 part, rest, most = r > g ? r : g;
    if (b > most)
        most = b;
    NG_DIVU16(0x7FFul << 16, most, part, rest);
    (void)rest;
    return NG_DYNLIGHT_LEVEL((u16)(NGMulu16(r, part) >> 22), (u16)(NGMulu16(g, part) >> 22),
                             (u16)(NGMulu16(b, part) >> 22));
}

/* The numbers from 0 to 31 are in bits 6 to 10 of the sums */
static __attribute__((noinline)) void pack_levels(const u16 *sum, u8 count, u16 *levels) {
#if defined(__m68k__) && !defined(__CPPCHECK__)
    do {
        u16 r, g, b, all;
        __asm__("move.w (%[sum])+, %[r]\n\t"
                "move.w (%[sum])+, %[g]\n\t"
                "move.w (%[sum])+, %[b]\n\t"
                "move.w %[r], %[all]\n\t"
                "or.w %[g], %[all]\n\t"
                "or.w %[b], %[all]"
                : [sum] "+a"(sum), [r] "=&d"(r), [g] "=&d"(g), [b] "=&d"(b), [all] "=&d"(all)
                : "m"(*(const u16(*)[3])sum)
                : "cc");
        if (all > 0x7FF) {
            *levels++ = dazzled(r, g, b);
            continue;
        }
        __asm__("and.w %[mask], %[r]\n\t"
                "lsl.w #4, %[r]\n\t"
                "and.w %[mask], %[g]\n\t"
                "lsr.w #1, %[g]\n\t"
                "or.w %[g], %[r]\n\t"
                "lsr.w #6, %[b]\n\t"
                "or.w %[b], %[r]"
                : [r] "+d"(r), [g] "+d"(g), [b] "+d"(b)
                : [mask] "d"((u16)0x7C0)
                : "cc");
        *levels++ = r;
    } while (--count);
#else
    for (; count; count--, sum += 3) {
        u16 r = sum[0], g = sum[1], b = sum[2];
        *levels++ =
            ((r | g | b) > 0x7FF) ? dazzled(r, g, b) : NG_DYNLIGHT_LEVEL(r >> 6, g >> 6, b >> 6);
    }
#endif
}

void _NGDynLightPlainRow(const NGDynLightWorld *world, s16 x, s16 y, s16 step, u8 count,
                         u16 *levels) {
    if (flat.version != world->version || flat.world != world)
        prepare_flat(world);

    if (!count)
        return;
    u16 sums[NG_DYNLIGHT_ROW_MAX * 3];
    u16 *sum = sums;
    const u16 r = flat.r, g = flat.g, b = flat.b;
    for (u16 i = count; i; i--) {
        *sum++ = r;
        *sum++ = g;
        *sum++ = b;
    }
    const FlatLight *f = flat.lights;
    for (u8 i = flat.count; i; i--, f++)
        add_flat(f, x, y, step, count, sums);

    pack_levels(sums, count, levels);
}

void NGDynLightLevelRow(const NGDynLightWorld *world, s16 x, s16 y, s16 step, u8 count,
                        u16 *levels) {
    if (!world || !levels || !count)
        return;
    if (count > NG_DYNLIGHT_ROW_MAX)
        count = NG_DYNLIGHT_ROW_MAX;
    _NGDynLightPlainRow(world, x, y, step, count, levels);
    if (!world->beams.width)
        return;
    u16 beams[5];
    u8 steps[NG_DYNLIGHT_ROW_MAX];
    _NGDynLightBeamLevels(world, beams);
    _NGDynLightBeamRow(world, x, y, step, count, steps);
    for (u8 i = 0; i < count; i++)
        levels[i] = _NGDynLightAddLevels(levels[i], beams[steps[i]]);
}

u16 NGDynLightLevelAt(const NGDynLightWorld *world, s16 x, s16 y) {
    u16 level = 0;
    NGDynLightLevelRow(world, x, y, 1, 1, &level);
    return level;
}

void NGDynLightPrepPalette(const NGColor colors[NG_PAL_SIZE], NGDynLightPrepped *out) {
    if (!colors || !out)
        return;
    out->bucket_count = NG_DYNLIGHT_BUCKETS;
    out->specular = 0;
    out->_pad = 0;
    for (u8 i = 0; i < NG_DYNLIGHT_BUCKETS; i++) {
        NGDynLightPrepBucket *b = &out->buckets[i];
        NGColor c = colors[i + 1];
        b->nx_i = b->ny_i = 16;
        b->nz_i = 32;
        b->r2 = (u8)(NGColorGetRed(c) << 1);
        b->g2 = (u8)(NGColorGetGreen(c) << 1);
        b->b2 = (u8)(NGColorGetBlue(c) << 1);
        b->_pad = 0;
    }
}

/* The table has a row of 32 colors for each brightness of red, green and blue, and the place
 * has the offsets in these rows. */
void _NGDynLightShadePlace(const u8 *colors, u16 level, NGColor out_pal[NG_PAL_SIZE]) {
    const u16 *r = &DL_PACK_RGB[(u16)(level >> 5) & 0x3E0u];
    const u16 *g = &DL_PACK_RGB[2048u + (level & 0x3E0u)];
    const u16 *b = &DL_PACK_RGB[4096u + ((u16)(level << 5) & 0x3E0u)];
    *out_pal++ = NG_COLOR_REFERENCE;
#if defined(__m68k__) && !defined(__CPPCHECK__)
    u16 at = 0, color;
    /* 74 cycles for each */
    __asm__ volatile(".rept 15\n\t"
                     "move.b (%[in])+, %[at]\n\t"
                     "move.w (%[r], %[at].w), %[color]\n\t"
                     "move.b (%[in])+, %[at]\n\t"
                     "or.w (%[g], %[at].w), %[color]\n\t"
                     "move.b (%[in])+, %[at]\n\t"
                     "or.w (%[b], %[at].w), %[color]\n\t"
                     "move.w %[color], (%[out])+\n\t"
                     ".endr"
                     : [in] "+a"(colors), [out] "+a"(out_pal), [at] "+d"(at), [color] "=&d"(color)
                     : [r] "a"(r), [g] "a"(g), [b] "a"(b)
                     : "memory", "cc");
#else
    for (u8 i = 0; i < 15; i++, colors += 3)
        *out_pal++ = (NGColor)(r[colors[0] >> 1] | g[colors[1] >> 1] | b[colors[2] >> 1]);
#endif
}

void NGDynLightComputeLevel(const NGDynLightPrepped *prep, u16 level,
                            NGColor out_pal[NG_PAL_SIZE]) {
    if (!prep || !out_pal)
        return;
    u8 n = (u8)NG_MIN(prep->bucket_count, NG_DYNLIGHT_BUCKETS);
    out_pal[0] = NG_COLOR_REFERENCE;
    if (n)
        compute_prepped_ambient(prep, (level >> 10) & 31, (level >> 5) & 31, level & 31, n,
                                out_pal);
    for (u8 i = (u8)(n + 1); i < NG_PAL_SIZE; i++)
        out_pal[i] = NG_COLOR_BLACK;
}

void NGDynLightComputePreppedFlipped(const NGDynLightWorld *world, const NGDynLightPrepped *prep,
                                     s16 obj_x, s16 obj_y, u8 flip_h, u8 flip_v,
                                     NGColor out_pal[NG_PAL_SIZE]) {
    if (!world || !prep || !out_pal) {
        return;
    }

    u8 n = prep->bucket_count;
    if (n > NG_DYNLIGHT_BUCKETS) {
        n = NG_DYNLIGHT_BUCKETS;
    }

    u16 amb_r = (u16)((world->amb_r > 31) ? 31 : world->amb_r);
    u16 amb_g = (u16)((world->amb_g > 31) ? 31 : world->amb_g);
    u16 amb_b = (u16)((world->amb_b > 31) ? 31 : world->amb_b);
    u8 spec_str = prep->specular;

    out_pal[0] = 0x8000u;

    if (spec_str == 0) {
        PreparedDiffuseLight pl[LIGHTS];
        u8 light_count = prepare_lights_diffuse(world, obj_x, obj_y, flip_h, flip_v, pl);
        if (light_count == 0) {
            compute_prepped_ambient(prep, amb_r, amb_g, amb_b, n, out_pal);
        } else if (n > 0) {
#if defined(__m68k__) && !defined(__CPPCHECK__)
            const u8 *adds = &DL_MUL_DIFF[0][0];
            if (light_count == 1 && has_room(adds + pl[0].lr_off, amb_r) &&
                has_room(adds + pl[0].lg_off, amb_g) && has_room(adds + pl[0].lb_off, amb_b)) {
                run_1light_prepped_diffuse_m68k(prep, &pl[0], amb_r, amb_g, amb_b, n, out_pal);
            } else {
                compute_nlight_prepped_diffuse_m68k(prep, pl, light_count, amb_r, amb_g, amb_b, n,
                                                    out_pal);
            }
#else
            const s8 *smul = &DL_SMUL33[0][0];
            const u8 *mdiff = &DL_MUL_DIFF[0][0];
            const NGDynLightPrepBucket *pb = prep->buckets;
            NGColor *dst = &out_pal[1];
            for (u8 i = n; i > 0; i--, pb++) {
                u16 diff_r = amb_r;
                u16 diff_g = amb_g;
                u16 diff_b = amb_b;
                const PreparedDiffuseLight *lp = pl;
                for (u8 l = light_count; l > 0; l--, lp++) {
                    s16 ndotl =
                        (s16)((s16)smul[lp->dx_off + pb->nx_i] + (s16)smul[lp->dy_off + pb->ny_i] +
                              (s16)smul[lp->dz_off + pb->nz_i]);
                    if (ndotl > 0) {
                        if (ndotl > 127)
                            ndotl = 127;
                        u16 f5 = (u16)(ndotl >> 2);
                        diff_r = (u16)(diff_r + mdiff[lp->lr_off + f5]);
                        diff_g = (u16)(diff_g + mdiff[lp->lg_off + f5]);
                        diff_b = (u16)(diff_b + mdiff[lp->lb_off + f5]);
                    }
                }
                if (diff_r > 63)
                    diff_r = 63;
                if (diff_g > 63)
                    diff_g = 63;
                if (diff_b > 63)
                    diff_b = 63;
                *dst++ = (NGColor)(DL_PACK_RGB[(diff_r << 5) | (pb->r2 >> 1)] |
                                   DL_PACK_RGB[2048u + ((diff_g << 5) | (pb->g2 >> 1))] |
                                   DL_PACK_RGB[4096u + ((diff_b << 5) | (pb->b2 >> 1))]);
            }
#endif
        }
    } else {
        PreparedLight pl[LIGHTS];
        u8 light_count = prepare_lights(world, obj_x, obj_y, flip_h, flip_v, spec_str, pl);
        if (light_count == 0) {
            compute_prepped_ambient(prep, amb_r, amb_g, amb_b, n, out_pal);
        } else {
            const NGDynLightPrepBucket *pb = prep->buckets;
            NGColor *dst = &out_pal[1];
            for (u8 i = n; i > 0; i--, pb++) {
                u16 nx_i = pb->nx_i;
                u16 ny_i = pb->ny_i;
                u16 nz_i = pb->nz_i;

                u16 diff_r = amb_r;
                u16 diff_g = amb_g;
                u16 diff_b = amb_b;
                u16 spec_r = 0;
                u16 spec_g = 0;
                u16 spec_b = 0;

                const PreparedLight *lp = pl;
                for (u8 l = light_count; l > 0; l--, lp++) {
                    s16 ndotl = dot3_fast(lp->dx_row, lp->dy_row, lp->dz_row, nx_i, ny_i, nz_i);
                    if (ndotl > 0) {
                        if (ndotl > 127)
                            ndotl = 127;
                        u16 f5 = (u16)(ndotl >> 2);
                        diff_r = (u16)(diff_r + lp->lr_row[f5]);
                        diff_g = (u16)(diff_g + lp->lg_row[f5]);
                        diff_b = (u16)(diff_b + lp->lb_row[f5]);

                        s16 ndoth = dot3_fast(lp->hx_row, lp->hy_row, lp->hz_row, nx_i, ny_i, nz_i);
                        if (ndoth >= 100) {
                            s16 idx = (s16)(ndoth - 73);
                            if (idx > 55)
                                idx = 55;
                            u16 sp5 = SPEC_CURVE5[idx];
                            spec_r = (u16)(spec_r + lp->sr_row[sp5]);
                            spec_g = (u16)(spec_g + lp->sg_row[sp5]);
                            spec_b = (u16)(spec_b + lp->sb_row[sp5]);
                        }
                    }
                }

                if (diff_r > 63)
                    diff_r = 63;
                if (diff_g > 63)
                    diff_g = 63;
                if (diff_b > 63)
                    diff_b = 63;

                u8 br = (u8)(pb->r2 >> 1);
                u8 bg = (u8)(pb->g2 >> 1);
                u8 bb = (u8)(pb->b2 >> 1);
                if ((spec_r | spec_g | spec_b) == 0) {
                    *dst++ = (NGColor)(DL_PACK_RGB[(diff_r << 5) | br] |
                                       DL_PACK_RGB[2048u + ((diff_g << 5) | bg)] |
                                       DL_PACK_RGB[4096u + ((diff_b << 5) | bb)]);
                } else {
                    if (spec_r > 31)
                        spec_r = 31;
                    if (spec_g > 31)
                        spec_g = 31;
                    if (spec_b > 31)
                        spec_b = 31;
                    s16 out_r = (s16)(DL_MUL_ALBEDO[diff_r][br] + spec_r);
                    s16 out_g = (s16)(DL_MUL_ALBEDO[diff_g][bg] + spec_g);
                    s16 out_b = (s16)(DL_MUL_ALBEDO[diff_b][bb] + spec_b);
                    *dst++ = (NGColor)(PACK_R64[out_r] | PACK_G64[out_g] | PACK_B64[out_b]);
                }
            }
        }
    }

    for (u8 i = (u8)(n + 1u); i < NG_PAL_SIZE; i++) {
        out_pal[i] = NG_COLOR_BLACK;
    }
}

void NGDynLightComputePrepped(const NGDynLightWorld *world, const NGDynLightPrepped *prep,
                              s16 obj_x, s16 obj_y, NGColor out_pal[NG_PAL_SIZE]) {
    NGDynLightComputePreppedFlipped(world, prep, obj_x, obj_y, 0, 0, out_pal);
}

void NGDynLightApplyPreppedFlipped(const NGDynLightWorld *world, const NGDynLightPrepped *prep,
                                   s16 obj_x, s16 obj_y, u8 palette, u8 flip_h, u8 flip_v) {
    if (!world || !prep) {
        return;
    }
    NGColor *qdst = NGPalQueueAlloc(palette);
    if (qdst) {
        NGDynLightComputePreppedFlipped(world, prep, obj_x, obj_y, flip_h, flip_v, qdst);
    } else {
        NGColor pal[NG_PAL_SIZE];
        NGDynLightComputePreppedFlipped(world, prep, obj_x, obj_y, flip_h, flip_v, pal);
        NGPalSet(palette, pal);
    }
}

void NGDynLightBlendPal50(NGColor out_pal[NG_PAL_SIZE], const NGColor pal_a[NG_PAL_SIZE],
                          const NGColor pal_b[NG_PAL_SIZE]) {
    if (!out_pal || !pal_a || !pal_b) {
        return;
    }

    out_pal[0] = 0x8000u;

#if defined(__m68k__) && !defined(__CPPCHECK__)
    /* Ultra-fast identity-preserving 68000 SWAR NeoGeo RGB5 50/50 blend (~1.6 scanlines):
     * averages the top 4 bits of R, G, B in parallel with zero inter-channel carry and
     * preserves shared LSB bits (R0,G0,B0 in bits 14..12) so blend(X, X) == X identically. */
    const NGColor *pa = &pal_a[1];
    const NGColor *pb = &pal_b[1];
    NGColor *dst = &out_pal[1];
    u16 cnt = NG_DYNLIGHT_BUCKETS - 1u;
    u16 m777 = 0x0777u;
    u16 m111 = 0x0111u;
    u16 m7000 = 0x7000u;
    u16 da, db, shared, tmp;

    __asm__ volatile("1:\n\t"
                     "move.w (%[pa])+, %[da]\n\t"
                     "move.w (%[pb])+, %[db]\n\t"
                     "move.w %[da], %[shared]\n\t"
                     "and.w %[db], %[shared]\n\t"
                     "move.w %[shared], %[tmp]\n\t"
                     "and.w %[m111], %[tmp]\n\t"
                     "and.w %[m7000], %[shared]\n\t"
                     "lsr.w #1, %[da]\n\t"
                     "and.w %[m777], %[da]\n\t"
                     "lsr.w #1, %[db]\n\t"
                     "and.w %[m777], %[db]\n\t"
                     "add.w %[db], %[da]\n\t"
                     "add.w %[tmp], %[da]\n\t"
                     "or.w %[shared], %[da]\n\t"
                     "move.w %[da], (%[dst])+\n\t"
                     "dbra %[cnt], 1b\n\t"
                     : [pa] "+a"(pa), [pb] "+a"(pb), [dst] "+a"(dst), [cnt] "+d"(cnt),
                       [da] "=&d"(da), [db] "=&d"(db), [shared] "=&d"(shared), [tmp] "=&d"(tmp)
                     : [m777] "d"(m777), [m111] "d"(m111), [m7000] "d"(m7000)
                     : "memory", "cc");
#else
    for (u8 i = 1; i < NG_PAL_SIZE; i++) {
        NGColor a = pal_a[i];
        NGColor b = pal_b[i];
        u8 r = (u8)((NGColorGetRed(a) + NGColorGetRed(b)) >> 1);
        u8 g = (u8)((NGColorGetGreen(a) + NGColorGetGreen(b)) >> 1);
        u8 bl = (u8)((NGColorGetBlue(a) + NGColorGetBlue(b)) >> 1);
        out_pal[i] = NG_RGB(r, g, bl);
    }
#endif
}
