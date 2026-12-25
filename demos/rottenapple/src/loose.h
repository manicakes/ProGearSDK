/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* Cans and bottles that somebody has left on the ground. They roll as physics.h says: a train
 * shakes them, they bump into each other, and whoever walks into one kicks it away. */

#ifndef LOOSE_H
#define LOOSE_H

#include "decor.h"

enum { LOOSE_CAN, LOOSE_BLUE_CAN, LOOSE_BOTTLE };

/* When one of them is far behind us, it lies at its next place ahead of us */
#define LOOSE_PLACES 3
typedef struct {
    u8 kind;
    struct {
        s16 x, y;
    } places[LOOSE_PLACES]; /* From left to right, x = 0 for no more */
} Loose;

/** At most three. `rough` is 0 for a floor and 1 for a street, where they stop sooner. */
void LooseCreate(const Loose *list, u8 count, s16 length, u8 rough);
/** All of them to their first place. */
void LooseReset(void);
/** `push_x` and `push_y` are what the ground does to them, in pixels per frame. `passer` is
 * somebody who walks there besides the fighters, or 0. Every frame. */
void LooseUpdate(fixed push_x, fixed push_y, const Passer *passer);
/** They hop a little, as long as a train goes by. Every frame. */
void LooseTremble(void);
/** Something heavy has hit the ground. */
void LooseShake(void);
/** One of the list flies out of something. */
void LooseThrow(u8 number, s16 x, s16 y, fixed vx);

#endif
