/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* Written by art/make_art.py */

/* clang-format off */

#ifndef THINGS_DATA_H
#define THINGS_DATA_H

#include <dynlight.h>

/* The last colors of some palettes shine by themselves */
#define CAB_SHINES 1
extern const NGDynLightMaterial cab_material;
#define SEDAN_SHINES 1
extern const NGDynLightMaterial sedan_material;
#define VAN_SHINES 1
extern const NGDynLightMaterial van_material;
#define HYDRANT_SHINES 0
extern const NGDynLightMaterial hydrant_material;
#define MAILBOX_SHINES 0
extern const NGDynLightMaterial mailbox_material;
#define BOOTH_SHINES 0
extern const NGDynLightMaterial booth_material;
#define SACKS_SHINES 0
extern const NGDynLightMaterial sacks_material;
#define CAN_SHINES 0
extern const NGDynLightMaterial can_material;
#define BARREL_SHINES 3
extern const NGDynLightMaterial barrel_material;

#endif
/* clang-format on */
