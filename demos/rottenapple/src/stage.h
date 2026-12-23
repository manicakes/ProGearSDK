/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#ifndef STAGE_H
#define STAGE_H

#include "foes.h"

void StageInit(void);
void StageReset(void);
/** The way down the street. Returns 1 when the lot at the river is reached. */
u8 StageUpdateStreet(void);
/** Trash cans, food, the sign. Always. */
void StageUpdateThings(void);
/** Light for one of the trash cans. */
void StageLightThings(void);

/** The boss comes with the train. Returns 1 when he is there. */
u8 StageUpdateArrival(void);

/** Something hits what stands around at a place on the street. */
void StageStrike(s16 x, s16 y, s16 reach);
/** The ground jumps, and everything on it. */
void StageShake(void);
/** One of them will not get up again. */
void StageFoeFell(const Foe *foe);
/** The boss wants company. */
void StageCallHelp(void);
/** The boss loses his sign, until he has his hands free again. */
void StageDropSign(void);

#endif
