/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file shade.h
 * @brief Things that are as bright and as colorful as the lights around them.
 */

#ifndef SHADE_H
#define SHADE_H

#include "game.h"
#include "things_data.h"

/** A palette that follows the lights of the street. */
typedef struct {
    NGDynLightPrepped light;
    const NGDynLightMaterial *material;
    u8 palette;
    u8 shines; /**< So many colors at the end shine by themselves */
} Shade;

void ShadeInit(Shade *s, const NGDynLightMaterial *material, u8 palette, u8 shines);

/** What the light does to something with its middle here. */
void ShadeUpdate(const Shade *s, s16 x, s16 y, u8 left);

#endif
