/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#ifndef FOES_H
#define FOES_H

#include "game.h"
#include "hero.h"

typedef enum {
    DRONE_SHOOTER, /* Hovers and aims */
    DRONE_BOMBER,  /* Brings a crate and drops it on the player */
    DRONE_DIVER,   /* Waits a moment, then attacks */
} DroneKind;

void FoesInit(void);
void FoesReset(void);
void FoesUpdate(void);

/* The waves of the first act. Returns 1 when all of them are over */
void FoesStartWaves(void);
u8 FoesUpdateWaves(void);
u8 FoesGetWave(void);

/* side: -1 left, 1 right. y is on the screen */
void FoesSpawnDrone(DroneKind kind, s8 side, s16 y);
void FoesDropCrate(fixed x, fixed y);
void FoesShoot(fixed x, fixed y, angle_t angle, fixed speed);
/* From a point to the middle of the player */
angle_t FoesAim(fixed x, fixed y);
/* Where the first drone is. Returns 0 if there is none */
u8 FoesFindDrone(fixed *x, fixed *y);
void FoesDropPickup(fixed x, fixed y);
/* An explosion that hurts drones, crates and the boss around it */
void FoesBlast(fixed x, fixed y);
void FoesDestroyAll(void);

/* The special attack, if there is enough energy */
void FoesTideBreak(void);

#endif
