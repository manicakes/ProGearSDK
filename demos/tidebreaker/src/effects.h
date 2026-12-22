/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#ifndef EFFECTS_H
#define EFFECTS_H

#include "game.h"

void EffectsInit(void);
void EffectsUpdate(void);

/* scale: NG_GRAPHIC_SCALE_ONE is 96 pixels wide */
void EffectExplosion(fixed x, fixed y, u16 scale);
void EffectRing(fixed x, fixed y);
void EffectSmoke(fixed x, fixed y);
/* Water that rises from the sea at x */
void EffectSplash(fixed x, u16 scale);

typedef enum { SPARK_FIRE, SPARK_ICE } SparkKind;
void EffectSparks(fixed x, fixed y, u8 count, SparkKind kind);
/* Sparks that fly to a point and arrive there: something charges */
void EffectGather(fixed x, fixed y, SparkKind kind);

#endif
