/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#ifndef WORLD_H
#define WORLD_H

#include "game.h"

void WorldInit(void);
void WorldUpdate(void);

/* === Camera === */

/** Where the middle of the picture should be. */
void WorldLookAt(s16 x, u8 at_once);
/** The camera, and so everybody, stays between these. */
void WorldSetLimits(s16 left, s16 right);
/* The camera steps back to one of two places. The hardware counts sprites in steps of 16 lines, and
 * here the houses, or the lot, are a whole number of these high when shrunk. Anywhere else their last
 * row takes up to 30 sprites from the lines where people stand */
#define ZOOM_FIGHT 230 /* Houses: 160 * 230 / 256 is not quite 144 */
#define ZOOM_FAR   213 /* Lot: 96 * 213 / 256 is not quite 80 */

/** 256 is full size. `speed` is in steps per frame. */
void WorldSetZoom(u16 scale, u8 speed);
void WorldShake(u8 pixels, u8 frames);
s16 WorldLeft(void);
s16 WorldRight(void);
/** Is it in the picture, or close to it? */
u8 WorldIsNear(s16 x);
/** In which speaker something at x should be. */
NGPan WorldPan(fixed x);

/* === Light === */

extern NGDynLightWorld world_light;

/** A flash of light at a place on the street, for a heavy blow. */
void WorldFlash(fixed x, fixed y, u8 r, u8 g, u8 b);

/** Light for cars and furniture, some of it in each frame. */
void WorldLightThings(void);

/* === The elevated train === */

/** Send a train, which may stop over the street and wait. */
void WorldSendTrain(u8 stops);
u8 WorldTrainHasStopped(void);
void WorldTrainLeave(void);
/** The street shakes. */
u8 WorldIsRumbling(void);
/** There is so much to do that light has to wait for every other frame. */
u8 WorldIsBusy(void);

#endif
