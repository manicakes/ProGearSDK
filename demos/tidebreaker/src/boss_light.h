/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* Written by art/boss.py: the color and the mean direction of each palette entry */

#ifndef BOSS_LIGHT_H
#define BOSS_LIGHT_H

#include <dynlight.h>
#include <progear_assets.h>

/* clang-format off */
static const NGDynLightMaterial boss_material = {
    .palette = NGPAL_BOSS,
    .bucket_count = 15,
    .specular = 10,
    .buckets = {
        {1, 1, 4, 0, 0, 0},
        {1, 5, 8, 0, 80, 98},
        {2, 10, 12, -2, 35, 122},
        {3, 16, 15, 19, 1, 126},
        {8, 23, 18, 13, -43, 119},
        {20, 30, 24, 26, -74, 100},
        {11, 6, 3, -22, 75, 100},
        {21, 12, 4, 9, 16, 126},
        {29, 21, 7, 16, -20, 124},
        {31, 29, 18, 28, -57, 110},
        {3, 3, 6, -17, 7, 126},
        {6, 7, 11, 26, 7, 124},
        {11, 13, 18, 24, -38, 119},
        {28, 4, 8, 0, 0, 0},
        {31, 18, 8, 0, 0, 0},
    },
};
/* clang-format on */

#endif
