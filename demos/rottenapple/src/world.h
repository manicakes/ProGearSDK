/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#ifndef WORLD_H
#define WORLD_H

#include "game.h"

enum { PLACE_STREET, PLACE_PLATFORM, PLACE_RIDE };

/** Go to a place. Nothing may be in the scene, so this is for GameGoTo(). */
void WorldEnter(u8 place);
u8 WorldPlace(void);
/** NGSONG_ */
u8 WorldSong(void);
void WorldUpdate(void);

/* === Camera === */

/** Where the middle of the picture should be. */
void WorldLookAt(s16 x, u8 at_once);
/** The camera, and so everybody, stays between these. */
void WorldSetLimits(s16 left, s16 right);
/* The camera steps back to one of two places. The hardware counts sprites in steps of 16 lines, and
 * here the houses, or the lot and the train, are a whole number of these high when shrunk, and end
 * where the pavement begins. Anywhere else their last row takes up to 30 sprites from the lines
 * where people stand */
#define ZOOM_FIGHT 232 /* Houses: 176 * 232 / 256 is not quite 160 */
#define ZOOM_FAR   209 /* And not quite 144. Lot: 96 to 80, train: 39 to 32 */

/** 256 is full size. `speed` is in steps per frame. */
void WorldSetZoom(u16 scale, u8 speed);
void WorldShake(u8 pixels, u8 frames);
s16 WorldLeft(void);
s16 WorldRight(void);
/** People can go from here to WALK_BOTTOM. */
extern s16 walk_top;
/** Is it in the picture, or close to it? */
u8 WorldIsNear(s16 x);
/** In which speaker something at x should be. */
NGPan WorldPan(fixed x);

/* === Light === */

extern NGDynLightWorld world_light;

/** A flash of light at a place on the street, for a heavy blow. */
void WorldFlash(fixed x, fixed y, u8 r, u8 g, u8 b);

/** A train is close, and everything shakes. */
u8 WorldIsRumbling(void);

#endif
