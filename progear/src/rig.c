/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#include <graphic.h>
#include <ng_hardware.h>
#include <rig.h>

/* 129-entry ROM lookup table: acos(i / 128) mapped to angle_t (0..64 = 0..90 deg). */
static const u8 ACOS_LUT[129] = {
    64, 64, 63, 63, 63, 62, 62, 62, 61, 61, 61, 60, 60, 60, 60, 59, 59, 59, 58, 58, 58, 57,
    57, 57, 56, 56, 56, 55, 55, 55, 54, 54, 54, 53, 53, 53, 52, 52, 52, 51, 51, 51, 50, 50,
    50, 49, 49, 49, 48, 48, 48, 47, 47, 47, 46, 46, 46, 45, 45, 44, 44, 44, 43, 43, 43, 42,
    42, 42, 41, 41, 40, 40, 40, 39, 39, 38, 38, 38, 37, 37, 36, 36, 36, 35, 35, 34, 34, 34,
    33, 33, 32, 32, 31, 31, 30, 30, 29, 29, 28, 28, 27, 27, 26, 26, 25, 25, 24, 24, 23, 22,
    22, 21, 21, 20, 19, 19, 18, 17, 16, 15, 14, 14, 13, 11, 10, 9,  7,  5,  0,
};

/* ============================================================
 * Forward Kinematics (NGRig)
 * ============================================================ */

void NGRigInit(NGRig *rig) {
    if (!rig) {
        return;
    }
    rig->count = 0;
}

s8 NGRigAddPart(NGRig *rig, s8 parent, s16 length, u32 scb1_entry, u8 palette) {
    if (!rig || rig->count >= NG_RIG_MAX_PARTS) {
        return -1;
    }
    if (parent >= (s8)rig->count) {
        parent = NG_RIG_NO_PARENT;
    }

    u8 idx = rig->count++;
    NGRigPart *p = &rig->parts[idx];
    p->parent = parent;
    p->visible = 1;
    p->angle = 0;
    p->inherit_rot = 1;
    p->length = length;
    p->local_x = 0;
    p->local_y = 0;
    p->scb1_entry = scb1_entry;
    p->palette = palette;
    p->shrink_h = 15;
    p->shrink_v = 255;
    p->_pad = 0;
    p->world_x = 0;
    p->world_y = 0;
    p->world_angle = 0;
    p->_pad2 = 0;
    return (s8)idx;
}

void NGRigSetPartOffset(NGRig *rig, u8 part, s16 local_x, s16 local_y) {
    if (!rig || part >= rig->count) {
        return;
    }
    rig->parts[part].local_x = local_x;
    rig->parts[part].local_y = local_y;
}

void NGRigSetPartAngle(NGRig *rig, u8 part, angle_t angle, u8 inherit_rot) {
    if (!rig || part >= rig->count) {
        return;
    }
    rig->parts[part].angle = angle;
    rig->parts[part].inherit_rot = inherit_rot ? 1 : 0;
}

void NGRigSetPartScale(NGRig *rig, u8 part, u8 shrink_h, u8 shrink_v) {
    if (!rig || part >= rig->count) {
        return;
    }
    rig->parts[part].shrink_h = (shrink_h > 15) ? 15 : shrink_h;
    rig->parts[part].shrink_v = shrink_v;
}

void NGRigSetPartTile(NGRig *rig, u8 part, u32 scb1_entry, u8 palette) {
    if (!rig || part >= rig->count) {
        return;
    }
    rig->parts[part].scb1_entry = scb1_entry;
    rig->parts[part].palette = palette;
}

void NGRigUpdate(NGRig *rig, s16 root_x, s16 root_y) {
    if (!rig) {
        return;
    }

    for (u8 i = 0; i < rig->count; i++) {
        NGRigPart *p = &rig->parts[i];
        s16 base_x = root_x;
        s16 base_y = root_y;
        angle_t w_angle = p->angle;

        if (p->parent >= 0 && (u8)p->parent < i) {
            const NGRigPart *par = &rig->parts[(u8)p->parent];
            base_x = par->world_x;
            base_y = par->world_y;
            if (p->inherit_rot) {
                w_angle = (angle_t)(par->world_angle + p->angle);
            }
        }

        p->world_angle = w_angle;

        s16 ox = p->local_x;
        s16 oy = p->local_y;
        if (p->length != 0) {
            s16 cos8 = (s16)(NGCos(w_angle) >> 8);
            s16 sin8 = (s16)(NGSin(w_angle) >> 8);
            ox = (s16)(ox + (s16)(NGMuls16(p->length, cos8) >> 8));
            oy = (s16)(oy + (s16)(NGMuls16(p->length, sin8) >> 8));
        }

        p->world_x = (s16)(base_x + ox);
        p->world_y = (s16)(base_y + oy);
    }
}

void NGRigDrawBatch(const NGRig *rig, s16 cam_x, s16 cam_y) {
    if (!rig) {
        return;
    }

    for (u8 i = 0; i < rig->count; i++) {
        const NGRigPart *p = &rig->parts[i];
        if (!p->visible) {
            continue;
        }
        s16 half_w = (s16)((p->shrink_h + 1u) >> 1);
        s16 half_h = (s16)((p->shrink_v + 1u) >> 5);
        s16 sx = (s16)(p->world_x - cam_x - half_w);
        s16 sy = (s16)(p->world_y - cam_y - half_h);
        NGSpriteBatchPushScaled(sx, sy, p->scb1_entry, p->palette, p->shrink_h, p->shrink_v);
    }
}

/* ============================================================
 * Analytical 2-Bone Inverse Kinematics
 * ============================================================ */

void NGRigSolveIK2(s16 root_x, s16 root_y, s16 target_x, s16 target_y, s16 len1, s16 len2,
                   s8 bend_dir, angle_t *out_a1, angle_t *out_a2) {
    if (!out_a1 || !out_a2 || len1 <= 0 || len2 <= 0) {
        return;
    }

    s16 dx = (s16)(target_x - root_x);
    s16 dy = (s16)(target_y - root_y);

    angle_t base_angle = NGAtan2((fixed)dy, (fixed)dx);
    u32 dist_sq = (u32)NGMuls16(dx, dx) + (u32)NGMuls16(dy, dy);
    u16 dist = NGSqrt(dist_sq);

    u16 max_reach = (u16)(len1 + len2);
    if (dist >= max_reach) {
        *out_a1 = base_angle;
        *out_a2 = base_angle;
        return;
    }

    s16 diff_len = (len1 >= len2) ? (s16)(len1 - len2) : (s16)(len2 - len1);
    u16 min_reach = (u16)(diff_len + 2);
    if (dist < min_reach) {
        dist = min_reach;
        dist_sq = NGMulu16(dist, dist);
    }

    /* Law of cosines: cos(alpha) = (L1^2 + d^2 - L2^2) / (2 * L1 * d) */
    s32 num = NGMuls16(len1, len1) + (s32)dist_sq - NGMuls16(len2, len2);
    u32 den = NGMulu16((u16)len1, dist) << 1;
    if (den == 0) {
        *out_a1 = base_angle;
        *out_a2 = base_angle;
        return;
    }

    u8 neg = 0;
    u32 abs_num;
    if (num < 0) {
        neg = 1;
        abs_num = (u32)(-num);
    } else {
        abs_num = (u32)num;
    }

    /* Scale denominator into 16 bits for a single hardware DIVU.W */
    while (den > 0xFFFFu) {
        den >>= 1;
        abs_num >>= 1;
    }
    if (den == 0) {
        den = 1;
    }

    /* Prevent DIVU.W overflow if abs_num >= den (clamp cos to +/-1.0) */
    u16 cos_idx;
    if (abs_num >= den) {
        cos_idx = 128;
    } else {
        u16 q, r;
        NG_DIVU16(abs_num << 7, (u16)den, q, r);
        (void)r;
        cos_idx = (q > 128) ? 128 : q;
    }

    angle_t alpha = neg ? (angle_t)(128 - ACOS_LUT[cos_idx]) : ACOS_LUT[cos_idx];
    angle_t a1 = (bend_dir >= 0) ? (angle_t)(base_angle + alpha) : (angle_t)(base_angle - alpha);

    /* Compute elbow world position and aim forearm directly at target */
    s16 ex = (s16)(root_x + (s16)(NGMuls16(len1, (s16)(NGCos(a1) >> 8)) >> 8));
    s16 ey = (s16)(root_y + (s16)(NGMuls16(len1, (s16)(NGSin(a1) >> 8)) >> 8));
    angle_t a2 = NGAtan2((fixed)(target_y - ey), (fixed)(target_x - ex));

    *out_a1 = a1;
    *out_a2 = a2;
}

/* ============================================================
 * Verlet Physics Chain (12.4 Fixed-Point)
 * ============================================================ */

/* The origin follows once the head is this far away (pixels). Nodes can then be
 * another NG_VERLET_MAX_LENGTH away without leaving the range of 12.4 numbers. */
#define ORIGIN_RANGE 512

/* Longest segment by number of nodes, NG_VERLET_MAX_LENGTH / (nodes - 1) */
static const u8 max_segment[NG_VERLET_MAX_NODES + 1] = {
    255, 255, 255, 255, 255, 250, 200, 166, 142, 125, 111, 100, 90, 83, 76, 71, 66,
};

void NGVerletInit(NGVerletChain *chain, u8 count, s16 start_x, s16 start_y, u8 seg_len_px,
                  s16 gravity_12_4) {
    if (!chain) {
        return;
    }
    if (count < 2)
        count = 2;
    else if (count > NG_VERLET_MAX_NODES)
        count = NG_VERLET_MAX_NODES;

    /* More would overflow 12.4 numbers */
    u8 max_len = max_segment[count];
    if (seg_len_px > max_len)
        seg_len_px = max_len;

    chain->count = count;
    chain->iterations = 2;
    chain->seg_len = (s16)((s16)seg_len_px << NG_VERLET_SHIFT);
    chain->gravity_y = gravity_12_4;
    chain->wind_x = 0;
    chain->damping = 15;
    chain->_pad = 0;
    chain->origin_x = start_x;
    chain->origin_y = start_y;

    s16 y = 0;
    for (u8 i = 0; i < count; i++) {
        chain->nodes[i].x = 0;
        chain->nodes[i].y = y;
        chain->nodes[i].old_x = 0;
        chain->nodes[i].old_y = y;
        y = (s16)(y + chain->seg_len);
    }
}

/* Keep the nodes where they are while the origin moves by (dx, dy) */
static void move_origin(NGVerletChain *chain, s16 dx, s16 dy) {
    s16 fx = (s16)((u16)dx << NG_VERLET_SHIFT);
    s16 fy = (s16)((u16)dy << NG_VERLET_SHIFT);
    chain->origin_x = (s16)(chain->origin_x + dx);
    chain->origin_y = (s16)(chain->origin_y + dy);
    for (u8 i = 0; i < chain->count; i++) {
        NGVerletNode *n = &chain->nodes[i];
        n->x = (s16)(n->x - fx);
        n->y = (s16)(n->y - fy);
        n->old_x = (s16)(n->old_x - fx);
        n->old_y = (s16)(n->old_y - fy);
    }
}

static inline u8 beyond(s16 v, s16 limit) {
    return v > limit || v < -limit;
}

void NGVerletPinHead(NGVerletChain *chain, s16 x_px, s16 y_px) {
    if (!chain || chain->count == 0) {
        return;
    }
    s16 x = (s16)(x_px - chain->origin_x);
    s16 y = (s16)(y_px - chain->origin_y);
    s16 head_x = (s16)(chain->nodes[0].x >> NG_VERLET_SHIFT);
    s16 head_y = (s16)(chain->nodes[0].y >> NG_VERLET_SHIFT);

    if (beyond((s16)(x - head_x), NG_VERLET_MAX_LENGTH) ||
        beyond((s16)(y - head_y), NG_VERLET_MAX_LENGTH)) {
        /* A jump, not a movement: take all nodes along */
        chain->origin_x = (s16)(x_px - head_x);
        chain->origin_y = (s16)(y_px - head_y);
        x = head_x;
        y = head_y;
    } else if (beyond(x, ORIGIN_RANGE) || beyond(y, ORIGIN_RANGE)) {
        move_origin(chain, x, y);
        x = 0;
        y = 0;
    }

    s16 fx = (s16)(x << NG_VERLET_SHIFT);
    s16 fy = (s16)(y << NG_VERLET_SHIFT);
    chain->nodes[0].x = fx;
    chain->nodes[0].y = fy;
    chain->nodes[0].old_x = fx;
    chain->nodes[0].old_y = fy;
}

void NGVerletGetNode(const NGVerletChain *chain, u8 node, s16 *x_px, s16 *y_px) {
    if (!chain || node >= chain->count || !x_px || !y_px) {
        return;
    }
    *x_px = (s16)(chain->origin_x + (chain->nodes[node].x >> NG_VERLET_SHIFT));
    *y_px = (s16)(chain->origin_y + (chain->nodes[node].y >> NG_VERLET_SHIFT));
}

void NGVerletImpulse(NGVerletChain *chain, s16 vx_12_4, s16 vy_12_4) {
    if (!chain) {
        return;
    }
    for (u8 i = 1; i < chain->count; i++) {
        chain->nodes[i].old_x = (s16)(chain->nodes[i].old_x - vx_12_4);
        chain->nodes[i].old_y = (s16)(chain->nodes[i].old_y - vy_12_4);
    }
}

void NGVerletUpdate(NGVerletChain *chain) {
    if (!chain || chain->count < 2) {
        return;
    }

    u8 count = chain->count;
    s16 damp = (s16)chain->damping;
    s16 gx = chain->wind_x;
    s16 gy = chain->gravity_y;

    /* 1. Verlet velocity integration on free nodes 1..count-1 */
    for (u8 i = 1; i < count; i++) {
        NGVerletNode *n = &chain->nodes[i];
        s16 vx = (s16)(NGMuls16((s16)(n->x - n->old_x), damp) >> 4);
        s16 vy = (s16)(NGMuls16((s16)(n->y - n->old_y), damp) >> 4);
        n->old_x = n->x;
        n->old_y = n->y;
        n->x = (s16)(n->x + vx + gx);
        n->y = (s16)(n->y + vy + gy);
    }

    /* 2. Distance constraint relaxation using fast octagonal + 1 Newton step */
    s16 target_len = chain->seg_len;
    u8 iters = chain->iterations;
    if (iters == 0) {
        iters = 1;
    }

    for (u8 it = 0; it < iters; it++) {
        for (u8 i = 0; i < (u8)(count - 1u); i++) {
            NGVerletNode *a = &chain->nodes[i];
            NGVerletNode *b = &chain->nodes[i + 1u];

            s16 dx = (s16)(b->x - a->x);
            s16 dy = (s16)(b->y - a->y);

            u16 adx = (dx < 0) ? (u16)(-dx) : (u16)dx;
            u16 ady = (dy < 0) ? (u16)(-dy) : (u16)dy;
            u16 hi = (adx >= ady) ? adx : ady;
            u16 lo = (adx >= ady) ? ady : adx;

            /* Fast octagonal distance estimate (~3% error), refined by 1 Newton step */
            u16 d0 = (u16)(hi + (((u16)(lo + (lo << 1))) >> 3));
            if (d0 < 2) {
                b->y = (s16)(a->y + target_len);
                continue;
            }
            u32 d_sq = NGMulu16(adx, adx) + NGMulu16(ady, ady);
            u16 q_nr, r_nr;
            /* Guard DIVU.W overflow: d_sq / d0 < 65536 whenever d0 >= hi >= 1 */
            NG_DIVU16(d_sq, d0, q_nr, r_nr);
            (void)r_nr;
            u16 dist = (u16)((d0 + q_nr) >> 1);
            if (dist < 2) {
                dist = 2;
            }

            /* Correction factor in 8.8 signed fixed: ((dist - target_len) << 8) / dist */
            s16 diff = (s16)((s16)dist - target_len);
            if (diff == 0) {
                continue;
            }
            u8 neg = 0;
            u16 adiff;
            if (diff < 0) {
                neg = 1;
                adiff = (u16)(-diff);
            } else {
                adiff = (u16)diff;
            }

            u16 corr_u;
            if (adiff >= dist) {
                corr_u = 256;
            } else {
                u16 rem_c;
                NG_DIVU16((u32)adiff << 8, dist, corr_u, rem_c);
                (void)rem_c;
            }
            s16 corr = neg ? -(s16)corr_u : (s16)corr_u;

            if (i == 0) {
                /* Node 0 is pinned: apply full correction to node 1 */
                s16 cx = (s16)(NGMuls16(dx, corr) >> 8);
                s16 cy = (s16)(NGMuls16(dy, corr) >> 8);
                b->x = (s16)(b->x - cx);
                b->y = (s16)(b->y - cy);
            } else {
                /* Split correction evenly between adjacent free nodes */
                s16 half_c = (s16)(corr >> 1);
                s16 cx = (s16)(NGMuls16(dx, half_c) >> 8);
                s16 cy = (s16)(NGMuls16(dy, half_c) >> 8);
                a->x = (s16)(a->x + cx);
                a->y = (s16)(a->y + cy);
                b->x = (s16)(b->x - cx);
                b->y = (s16)(b->y - cy);
            }
        }
    }
}

void NGVerletDrawBatch(const NGVerletChain *chain, s16 cam_x, s16 cam_y, u32 body_tile, u8 body_pal,
                       u32 tip_tile, u8 tip_pal, u8 head_shrink_h, u8 tail_shrink_h) {
    if (!chain || chain->count < 2) {
        return;
    }

    u8 count = chain->count;
    u8 segs = (u8)(count - 1u);
    if (head_shrink_h > 15)
        head_shrink_h = 15;
    if (tail_shrink_h > 15)
        tail_shrink_h = 15;

    for (u8 i = 1; i < count; i++) {
        u8 is_tip = (i == (u8)(count - 1u)) ? 1 : 0;
        u8 sh;
        if (segs <= 1) {
            sh = head_shrink_h;
        } else {
            s16 delta = (s16)tail_shrink_h - (s16)head_shrink_h;
            u16 step = (u16)(i - 1u);
            u16 q, r;
            u16 adelta = (delta < 0) ? (u16)(-delta) : (u16)delta;
            NG_DIVU16(NGMulu16(adelta, step), (u16)(segs - 1u), q, r);
            (void)r;
            sh = (delta < 0) ? (u8)(head_shrink_h - (u8)q) : (u8)(head_shrink_h + (u8)q);
        }
        u8 sv = (u8)((((u16)sh + 1u) << 4) - 1u);

        s16 px = (s16)(chain->origin_x + (chain->nodes[i].x >> NG_VERLET_SHIFT));
        s16 py = (s16)(chain->origin_y + (chain->nodes[i].y >> NG_VERLET_SHIFT));
        s16 half_w = (s16)((sh + 1u) >> 1);
        s16 half_h = (s16)((sv + 1u) >> 5);
        s16 sx = (s16)(px - cam_x - half_w);
        s16 sy = (s16)(py - cam_y - half_h);

        NGSpriteBatchPushScaled(sx, sy, is_tip ? tip_tile : body_tile, is_tip ? tip_pal : body_pal,
                                sh, sv);
    }
}
