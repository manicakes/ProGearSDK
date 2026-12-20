/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#include <dynlight.h>
#include <ng_hardware.h>

/* Fast integer square root for 32-bit unsigned values (used at most 2x per light
 * per object, never per palette bucket). */
static u16 isqrt32(u32 n) {
    if (n == 0) {
        return 0;
    }
    u32 res = 0;
    u32 bit = 1u << 30;
    while (bit > n) {
        bit >>= 2;
    }
    while (bit != 0) {
        u32 tmp = res + bit;
        res >>= 1;
        if (n >= tmp) {
            n -= tmp;
            res += bit;
        }
        bit >>= 2;
    }
    return (u16)res;
}

/* Pre-split NeoGeo 16-bit RGB5 packing LUTs (192 bytes ROM).
 * Eliminates 6 barrel shifts per bucket on 68000 (~180 cycles saved/bucket). */
static const u16 PACK_R[32] = {
    NG_RGB(0, 0, 0),  NG_RGB(1, 0, 0),  NG_RGB(2, 0, 0),  NG_RGB(3, 0, 0),  NG_RGB(4, 0, 0),
    NG_RGB(5, 0, 0),  NG_RGB(6, 0, 0),  NG_RGB(7, 0, 0),  NG_RGB(8, 0, 0),  NG_RGB(9, 0, 0),
    NG_RGB(10, 0, 0), NG_RGB(11, 0, 0), NG_RGB(12, 0, 0), NG_RGB(13, 0, 0), NG_RGB(14, 0, 0),
    NG_RGB(15, 0, 0), NG_RGB(16, 0, 0), NG_RGB(17, 0, 0), NG_RGB(18, 0, 0), NG_RGB(19, 0, 0),
    NG_RGB(20, 0, 0), NG_RGB(21, 0, 0), NG_RGB(22, 0, 0), NG_RGB(23, 0, 0), NG_RGB(24, 0, 0),
    NG_RGB(25, 0, 0), NG_RGB(26, 0, 0), NG_RGB(27, 0, 0), NG_RGB(28, 0, 0), NG_RGB(29, 0, 0),
    NG_RGB(30, 0, 0), NG_RGB(31, 0, 0),
};
static const u16 PACK_G[32] = {
    NG_RGB(0, 0, 0),  NG_RGB(0, 1, 0),  NG_RGB(0, 2, 0),  NG_RGB(0, 3, 0),  NG_RGB(0, 4, 0),
    NG_RGB(0, 5, 0),  NG_RGB(0, 6, 0),  NG_RGB(0, 7, 0),  NG_RGB(0, 8, 0),  NG_RGB(0, 9, 0),
    NG_RGB(0, 10, 0), NG_RGB(0, 11, 0), NG_RGB(0, 12, 0), NG_RGB(0, 13, 0), NG_RGB(0, 14, 0),
    NG_RGB(0, 15, 0), NG_RGB(0, 16, 0), NG_RGB(0, 17, 0), NG_RGB(0, 18, 0), NG_RGB(0, 19, 0),
    NG_RGB(0, 20, 0), NG_RGB(0, 21, 0), NG_RGB(0, 22, 0), NG_RGB(0, 23, 0), NG_RGB(0, 24, 0),
    NG_RGB(0, 25, 0), NG_RGB(0, 26, 0), NG_RGB(0, 27, 0), NG_RGB(0, 28, 0), NG_RGB(0, 29, 0),
    NG_RGB(0, 30, 0), NG_RGB(0, 31, 0),
};
static const u16 PACK_B[32] = {
    NG_RGB(0, 0, 0),  NG_RGB(0, 0, 1),  NG_RGB(0, 0, 2),  NG_RGB(0, 0, 3),  NG_RGB(0, 0, 4),
    NG_RGB(0, 0, 5),  NG_RGB(0, 0, 6),  NG_RGB(0, 0, 7),  NG_RGB(0, 0, 8),  NG_RGB(0, 0, 9),
    NG_RGB(0, 0, 10), NG_RGB(0, 0, 11), NG_RGB(0, 0, 12), NG_RGB(0, 0, 13), NG_RGB(0, 0, 14),
    NG_RGB(0, 0, 15), NG_RGB(0, 0, 16), NG_RGB(0, 0, 17), NG_RGB(0, 0, 18), NG_RGB(0, 0, 19),
    NG_RGB(0, 0, 20), NG_RGB(0, 0, 21), NG_RGB(0, 0, 22), NG_RGB(0, 0, 23), NG_RGB(0, 0, 24),
    NG_RGB(0, 0, 25), NG_RGB(0, 0, 26), NG_RGB(0, 0, 27), NG_RGB(0, 0, 28), NG_RGB(0, 0, 29),
    NG_RGB(0, 0, 30), NG_RGB(0, 0, 31),
};

typedef struct {
    s8 dx, dy, dz;  /* Unit light direction (-127..+127) */
    s8 hx, hy, hz;  /* Unit Blinn-Phong half-vector (-127..+127) */
    u16 lr, lg, lb; /* Attenuated light RGB (0..248) */
} PreparedLight;

void NGDynLightWorldInit(NGDynLightWorld *world, u8 amb_r, u8 amb_g, u8 amb_b) {
    if (!world) {
        return;
    }
    world->amb_r = amb_r;
    world->amb_g = amb_g;
    world->amb_b = amb_b;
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
}

void NGDynLightSetAmbient(NGDynLightWorld *world, u8 r, u8 g, u8 b) {
    if (!world) {
        return;
    }
    world->amb_r = (r > 31) ? 31 : r;
    world->amb_g = (g > 31) ? 31 : g;
    world->amb_b = (b > 31) ? 31 : b;
}

void NGDynLightSetPoint(NGDynLightWorld *world, u8 index, s16 x, s16 y, s16 z, u8 r, u8 g, u8 b,
                        u16 radius) {
    if (!world || index >= NG_DYNLIGHT_MAX) {
        return;
    }
    NGDynLight *l = &world->lights[index];
    l->x = x;
    l->y = y;
    l->z = z;
    l->r = (r > 31) ? 31 : r;
    l->g = (g > 31) ? 31 : g;
    l->b = (b > 31) ? 31 : b;
    l->radius = radius;
    l->active = 1;
}

void NGDynLightSetEnabled(NGDynLightWorld *world, u8 index, u8 enabled) {
    if (!world || index >= NG_DYNLIGHT_MAX) {
        return;
    }
    world->lights[index].active = enabled ? 1 : 0;
}

static u8 prepare_lights(const NGDynLightWorld *world, s16 obj_x, s16 obj_y, u8 flip_h, u8 flip_v,
                         PreparedLight out[NG_DYNLIGHT_MAX]) {
    u8 count = 0;

    for (u8 i = 0; i < NG_DYNLIGHT_MAX; i++) {
        const NGDynLight *l = &world->lights[i];
        if (!l->active) {
            continue;
        }

        s16 vx = (l->radius > 0) ? (s16)(l->x - obj_x) : l->x;
        s16 vy = (l->radius > 0) ? (s16)(l->y - obj_y) : l->y;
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
        u16 dist = isqrt32(dist_sq);
        if (dist < 1) {
            dist = 1;
        }

        /* Distance attenuation in 0..256 (linear-smooth falloff, 0 outside radius) */
        u16 atten = 256;
        if (l->radius > 0) {
            if (dist >= l->radius) {
                continue;
            }
            u16 rem = (u16)(l->radius - dist);
            u16 q, r;
            NG_DIVU16((u32)rem << 8, l->radius, q, r);
            (void)r;
            /* Quadratic falloff feels much more natural for torches/fireballs */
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

        /* Blinn-Phong half-vector H = normalize(L + V) with view V = (0, 0, +127) */
        s16 hvx = dx;
        s16 hvy = dy;
        s16 hvz = (s16)(dz + 127);
        u32 hlen_sq = (u32)NGMuls16(hvx, hvx) + (u32)NGMuls16(hvy, hvy) + (u32)NGMuls16(hvz, hvz);
        u16 hlen = isqrt32(hlen_sq);
        if (hlen < 1) {
            hlen = 1;
        }
        u16 inv_h, rem_h;
        NG_DIVU16(127u << 8, hlen, inv_h, rem_h);
        (void)rem_h;

        PreparedLight *pl = &out[count++];
        pl->dx = (s8)dx;
        pl->dy = (s8)dy;
        pl->dz = (s8)dz;
        pl->hx = (s8)(NGMuls16(hvx, (s16)inv_h) >> 8);
        pl->hy = (s8)(NGMuls16(hvy, (s16)inv_h) >> 8);
        pl->hz = (s8)(NGMuls16(hvz, (s16)inv_h) >> 8);

        /* Scale light RGB5 (0..31) by attenuation (0..256) into 0..248 fixed intensity */
        pl->lr = (u16)(NGMulu16(l->r, atten) >> 5);
        pl->lg = (u16)(NGMulu16(l->g, atten) >> 5);
        pl->lb = (u16)(NGMulu16(l->b, atten) >> 5);
    }

    return count;
}

void NGDynLightComputePaletteFlipped(const NGDynLightWorld *world, const NGDynLightMaterial *mat,
                                     s16 obj_x, s16 obj_y, u8 flip_h, u8 flip_v,
                                     NGColor out_pal[NG_PAL_SIZE]) {
    if (!world || !mat || !out_pal) {
        return;
    }

    out_pal[0] = 0x8000u; /* NeoGeo reference / transparent slot */

    PreparedLight pl[NG_DYNLIGHT_MAX];
    u8 light_count = prepare_lights(world, obj_x, obj_y, flip_h, flip_v, pl);

    u8 n = mat->bucket_count;
    if (n > NG_DYNLIGHT_BUCKETS) {
        n = NG_DYNLIGHT_BUCKETS;
    }

    u16 amb_r = (u16)((u16)world->amb_r << 3); /* 0..248 */
    u16 amb_g = (u16)((u16)world->amb_g << 3);
    u16 amb_b = (u16)((u16)world->amb_b << 3);
    u8 spec_str = mat->specular;

    for (u8 i = 0; i < n; i++) {
        const NGDynLightBucket *bk = &mat->buckets[i];
        s16 nx = bk->nx;
        s16 ny = bk->ny;
        s16 nz = bk->nz;

        u16 diff_r = amb_r;
        u16 diff_g = amb_g;
        u16 diff_b = amb_b;
        u16 spec_r = 0;
        u16 spec_g = 0;
        u16 spec_b = 0;

        for (u8 l = 0; l < light_count; l++) {
            const PreparedLight *lp = &pl[l];

            /* Lambertian diffuse: N . L in 0..127 */
            s16 ndotl =
                (s16)((NGMuls16(nx, lp->dx) + NGMuls16(ny, lp->dy) + NGMuls16(nz, lp->dz)) >> 7);
            if (ndotl > 0) {
                if (ndotl > 127)
                    ndotl = 127;
                u16 f = (u16)ndotl;
                diff_r = (u16)(diff_r + (u16)((u16)NGMulu16(lp->lr, f) >> 6));
                diff_g = (u16)(diff_g + (u16)((u16)NGMulu16(lp->lg, f) >> 6));
                diff_b = (u16)(diff_b + (u16)((u16)NGMulu16(lp->lb, f) >> 6));

                /* Glossy Blinn-Phong specular glint when N . H > 72 */
                if (spec_str > 0) {
                    s16 ndoth = (s16)((NGMuls16(nx, lp->hx) + NGMuls16(ny, lp->hy) +
                                       NGMuls16(nz, lp->hz)) >>
                                      7);
                    if (ndoth > 72) {
                        u16 s = (u16)(ndoth - 72);      /* 1..55 */
                        u16 s_sq = (u16)NGMulu16(s, s); /* 1..3025, single MULU.W */
                        u16 sp = (u16)(NGMulu16(s_sq, spec_str) >> 9);
                        spec_r = (u16)(spec_r + (u16)(NGMulu16(lp->lr, sp) >> 10));
                        spec_g = (u16)(spec_g + (u16)(NGMulu16(lp->lg, sp) >> 10));
                        spec_b = (u16)(spec_b + (u16)(NGMulu16(lp->lb, sp) >> 10));
                    }
                }
            }
        }

        /* Modulate bucket albedo (0..31) by accumulated diffuse (0..256+) + specular */
        u16 out_r = (u16)((NGMulu16(bk->r, diff_r) >> 8) + spec_r);
        u16 out_g = (u16)((NGMulu16(bk->g, diff_g) >> 8) + spec_g);
        u16 out_b = (u16)((NGMulu16(bk->b, diff_b) >> 8) + spec_b);
        if (out_r > 31)
            out_r = 31;
        if (out_g > 31)
            out_g = 31;
        if (out_b > 31)
            out_b = 31;

        out_pal[i + 1u] = (NGColor)(PACK_R[out_r] | PACK_G[out_g] | PACK_B[out_b]);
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
    NGColor pal[NG_PAL_SIZE];
    NGDynLightComputePaletteFlipped(world, mat, obj_x, obj_y, flip_h, flip_v, pal);
    NGPalQueueSet(palette, pal);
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
