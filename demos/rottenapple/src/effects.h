/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#ifndef EFFECTS_H
#define EFFECTS_H

#include "game.h"

enum { SPARK_LIGHT, SPARK_HEAVY, SPARK_PARRY };

void EffectsInit(void);
void EffectsUpdate(void);

/** Where a blow lands: x and y on the street, h above it. */
void EffectHit(fixed x, fixed y, fixed h, u8 kind);
/** A ring of dust around somebody who hit the ground hard. */
void EffectWave(fixed x, fixed y);
void EffectDust(fixed x, fixed y);
/** Pieces that fly, `tile` is one of these. */
enum { BIT_HOT = 0, BIT_COLD = 3, BIT_STAR = 5, BIT_SCRAP = 6, BIT_GLINT = 8 };
void EffectBits(fixed x, fixed y, fixed h, u8 count, u8 tile);
/** Stars around the head of who is dazed. Call this in every frame. */
void EffectStars(fixed x, fixed y, s16 height);
/** An attack comes: a glint, or a sign that it can not be parried. */
void EffectWarning(fixed x, fixed y, s16 height, u8 danger);

#endif
