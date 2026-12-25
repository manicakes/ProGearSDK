/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* Where the game takes place. world.c has what all places need: the camera, a light for people,
 * flashes and quakes. A place adds everything that one sees there. */

#ifndef PLACE_H
#define PLACE_H

#include "game.h"

typedef struct {
    u8 level; /* NGLEVEL_ */
    u8 song;  /* NGSONG_ */
    u8 zooms; /* Its layers have enough sprites for a camera that steps back */
    s16 length;
    void (*init)(void);
    void (*update)(void);
    void (*shaken)(u8 pixels); /* Something heavy hit the ground. Or 0 */
    u8 (*is_rumbling)(void);   /* Or 0 */
} Place;

extern const Place place_street;
extern const Place place_platform;
extern const Place place_ride;

/* What the camera shows, in the scene. For places, which are updated right after it */
typedef struct {
    s16 left, right, top;
} View;
extern View view;

#endif
