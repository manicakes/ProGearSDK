/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#ifndef WORLD_H
#define WORLD_H

#include "game.h"

typedef enum { SKY_SUNSET, SKY_DUSK, SKY_STORM, SKY_DAWN, SKY_COUNT } Sky;

/* The collision map of the train. It is not shown */
extern NGTilemapHandle world_solid;

void WorldInit(void);
void WorldUpdate(void);

/* Change the time of day within some frames, 0 = at once */
void WorldSetSky(u8 sky, u16 frames);
u8 WorldGetSky(void);
void WorldSetRain(u8 on);

/* The city stays behind and only the sea is left, or it comes back */
void WorldSetOpenSea(u8 on, u8 at_once);

/* A bolt with a flash and thunder. x is on the screen */
void WorldLightning(s16 x);

/* Light up the whole picture for a moment */
void WorldFlash(s8 r, s8 g, s8 b, u16 frames);

/* === Camera === */

/* 100% or 75%. The lower edge stays where it is */
void WorldSetZoom(u16 scale);
void WorldShake(u8 pixels, u8 frames);
/* What the camera looks at. It gets there smoothly */
void WorldLookAt(fixed x, u8 at_once);

/* The part of the world that is on the screen */
s16 WorldLeft(void);
s16 WorldRight(void);
s16 WorldTop(void);

/* Where the camera is: the top left corner in the world, and its zoom (256 = 100%) */
extern s16 world_camera_x, world_camera_y;
extern u16 world_scale;

/* From the world to the screen, without shaking */
static inline void WorldToScreen(s16 x, s16 y, s16 *sx, s16 *sy) {
    s16 dx = (s16)(x - world_camera_x), dy = (s16)(y - world_camera_y);
    if (world_scale != NG_CAM_SCALE_100) {
        dx = (s16)(NGMuls16(dx, (s16)world_scale) >> 8);
        dy = (s16)(NGMuls16(dy, (s16)world_scale) >> 8);
    }
    *sx = dx;
    *sy = dy;
}

#endif
