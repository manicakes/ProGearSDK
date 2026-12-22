/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#include <graphic.h>
#include <ng_hardware.h>
#include <scaler3d.h>

/* Precomputed 256-entry 1/z reciprocal ROM LUT: round(8192 / z).
 * At dz = 32, inv_z = 256 (1.0x scale). Zero runtime divisions on 68000! */
static const u16 NG_INV_Z_LUT[256] = {
    0,   8192, 4096, 2731, 2048, 1638, 1365, 1170, 1024, 910, 819, 745, 683, 630, 585, 546,
    512, 482,  455,  431,  410,  390,  372,  356,  341,  328, 315, 303, 293, 282, 273, 264,
    256, 248,  241,  234,  228,  221,  216,  210,  205,  200, 195, 191, 186, 182, 178, 174,
    171, 167,  164,  161,  158,  155,  152,  149,  146,  144, 141, 139, 137, 134, 132, 130,
    128, 126,  124,  122,  120,  119,  117,  115,  114,  112, 111, 109, 108, 106, 105, 104,
    102, 101,  100,  99,   98,   96,   95,   94,   93,   92,  91,  90,  89,  88,  87,  86,
    85,  84,   84,   83,   82,   81,   80,   80,   79,   78,  77,  77,  76,  75,  74,  74,
    73,  72,   72,   71,   71,   70,   69,   69,   68,   68,  67,  67,  66,  66,  65,  65,
    64,  64,   63,   63,   62,   62,   61,   61,   60,   60,  59,  59,  59,  58,  58,  57,
    57,  56,   56,   56,   55,   55,   55,   54,   54,   54,  53,  53,  53,  52,  52,  52,
    51,  51,   51,   50,   50,   50,   49,   49,   49,   48,  48,  48,  48,  47,  47,  47,
    47,  46,   46,   46,   46,   45,   45,   45,   45,   44,  44,  44,  44,  43,  43,  43,
    43,  42,   42,   42,   42,   42,   41,   41,   41,   41,  41,  40,  40,  40,  40,  40,
    39,  39,   39,   39,   39,   38,   38,   38,   38,   38,  38,  37,  37,  37,  37,  37,
    37,  36,   36,   36,   36,   36,   36,   35,   35,   35,  35,  35,  35,  35,  34,  34,
    34,  34,   34,   34,   34,   33,   33,   33,   33,   33,  33,  33,  33,  32,  32,  32,
};

void NG3DCameraInit(NG3DCamera *cam, s16 horizon_y) {
    if (!cam) {
        return;
    }
    cam->x = 0;
    cam->y = 24;
    cam->z = 0;
    cam->horizon_y = horizon_y;
    cam->center_x = 160;
    cam->focal = 256;
    cam->roll = 0;
    cam->_pad = 0;
}

u8 NG3DProject(const NG3DCamera *cam, s16 wx, s16 wy, s32 wz, u16 scale_256, NG3DProjected *out) {
    if (!cam || !out) {
        return 0;
    }

    s32 dz32 = wz - cam->z;
    if (dz32 < NG_3D_Z_MIN || dz32 > NG_3D_Z_MAX) {
        return 0;
    }
    u16 dz = (u16)dz32;
    u16 inv = NG_INV_Z_LUT[dz];
    if (cam->focal != 256) {
        inv = (u16)(NGMulu16(inv, cam->focal) >> 8);
    }

    /* 32 bits: an object far to the side must not wrap around into the picture */
    s32 bx = (s32)wx - cam->x;
    s32 by = (s32)wy - cam->y;
    if (bx != (s16)bx || by != (s16)by) {
        return 0;
    }

    /* Optional camera roll/bank shear (zero trig, 2 hardware MULS.W) */
    if (cam->roll != 0) {
        s16 r = cam->roll;
        s16 rx = (s16)bx;
        s16 ry = (s16)by;
        bx += NGMuls16(ry, r) >> 7;
        by -= NGMuls16(rx, r) >> 7;
        if (bx != (s16)bx || by != (s16)by) {
            return 0;
        }
    }

    /* Project into screen coordinates (+Y world maps to -Y screen) */
    s32 px = cam->center_x + (NGMuls16((s16)bx, (s16)inv) >> 8);
    s32 py = cam->horizon_y - (NGMuls16((s16)by, (s16)inv) >> 8);

    if (px < -24 || px > 344 || py < -24 || py > 248) {
        return 0;
    }
    s16 sx = (s16)px;
    s16 sy = (s16)py;

    /* Compute hardware SCB2 shrink (16..255) from perspective inv * object scale */
    u32 sc = (scale_256 == 256) ? (u32)inv : (NGMulu16(inv, scale_256) >> 8);
    if (sc < 16)
        sc = 16;
    else if (sc > 255)
        sc = 255;

    out->screen_x = sx;
    out->screen_y = sy;
    out->shrink_v = (u8)sc;
    out->shrink_h = (u8)(sc >> 4);
    out->depth = dz;
    return 1;
}

void NG3DSceneBegin(NG3DScene *scene, const NG3DCamera *cam) {
    if (!scene) {
        return;
    }
    scene->cam = cam;
    scene->count = 0;
}

u8 NG3DScenePush(NG3DScene *scene, s16 wx, s16 wy, s32 wz, u32 scb1_entry, u8 palette,
                 u16 scale_256) {
    if (!scene || !scene->cam || scene->count >= NG_3D_MAX_SPRITES) {
        return 0;
    }

    NG3DProjected p;
    if (!NG3DProject(scene->cam, wx, wy, wz, scale_256, &p)) {
        return 0;
    }

    u8 idx = scene->count++;
    NG3DItem *it = &scene->items[idx];
    s16 half_w = (s16)((p.shrink_h + 1u) >> 1);
    s16 half_h = (s16)((p.shrink_v + 1u) >> 5);
    it->screen_x = (s16)(p.screen_x - half_w);
    it->screen_y = (s16)(p.screen_y - half_h);
    it->scb1_entry = scb1_entry;
    it->depth = p.depth;
    it->palette = palette;
    it->shrink_h = p.shrink_h;
    it->shrink_v = p.shrink_v;
    it->_pad[0] = 0;
    it->_pad[1] = 0;
    it->_pad[2] = 0;
    scene->order[idx] = idx;
    return 1;
}

u8 NG3DScenePushGrounded(NG3DScene *scene, s16 wx, s16 wy_base, s32 wz, u32 scb1_entry, u8 palette,
                         u16 scale_256) {
    if (!scene || !scene->cam || scene->count >= NG_3D_MAX_SPRITES) {
        return 0;
    }

    NG3DProjected p;
    if (!NG3DProject(scene->cam, wx, wy_base, wz, scale_256, &p)) {
        return 0;
    }

    u8 idx = scene->count++;
    NG3DItem *it = &scene->items[idx];
    s16 half_w = (s16)((p.shrink_h + 1u) >> 1);
    s16 full_h = (s16)((p.shrink_v + 1u) >> 4);
    it->screen_x = (s16)(p.screen_x - half_w);
    it->screen_y = (s16)(p.screen_y - full_h);
    it->scb1_entry = scb1_entry;
    it->depth = p.depth;
    it->palette = palette;
    it->shrink_h = p.shrink_h;
    it->shrink_v = p.shrink_v;
    it->_pad[0] = 0;
    it->_pad[1] = 0;
    it->_pad[2] = 0;
    scene->order[idx] = idx;
    return 1;
}

void NG3DSceneFlush(NG3DScene *scene) {
    if (!scene || scene->count == 0) {
        return;
    }

    u8 n = scene->count;
    const NG3DItem *items = scene->items;
    u16 keys[NG_3D_MAX_SPRITES];

    /* Pack (depth << 5) | idx into 16-bit sort keys so insertion sort runs purely
     * on contiguous u16 words with zero struct indexing inside the inner loop. */
    for (u8 i = 0; i < n; i++) {
        keys[i] = (u16)((items[i].depth << 5) | i);
    }

    /* Insertion sort descending (far-to-near painter's order) */
    for (u8 i = 1; i < n; i++) {
        u16 key = keys[i];
        s8 j = (s8)(i - 1);
        while (j >= 0 && keys[(u8)j] < key) {
            keys[(u8)(j + 1)] = keys[(u8)j];
            j--;
        }
        keys[(u8)(j + 1)] = key;
    }

    for (u8 i = 0; i < n; i++) {
        u8 idx = (u8)(keys[i] & 0x1Fu);
        scene->order[i] = idx;
        const NG3DItem *it = &items[idx];
        NGSpriteBatchPushScaled(it->screen_x, it->screen_y, it->scb1_entry, it->palette,
                                it->shrink_h, it->shrink_v);
    }
}

void NG3DSelectYawFrame(angle_t yaw, u8 half_frames, u8 *out_frame, u8 *out_hflip) {
    if (!out_frame || !out_hflip) {
        return;
    }
    if (half_frames < 2) {
        *out_frame = 0;
        *out_hflip = 0;
        return;
    }

    u8 max_f = (u8)(half_frames - 1u);
    u8 hflip = 0;
    u16 a = yaw;
    if (a > 128u) {
        a = (u16)(256u - a);
        hflip = 1;
    }

    u8 frame = (u8)((NGMulu16(a, max_f) + 64u) >> 7);
    if (frame > max_f) {
        frame = max_f;
    }
    /* Clear flip on front/back poles for clean symmetry */
    if (frame == 0 || frame == max_f) {
        hflip = 0;
    }

    *out_frame = frame;
    *out_hflip = hflip;
}
