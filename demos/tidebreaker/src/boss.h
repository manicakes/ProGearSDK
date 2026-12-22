/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#ifndef BOSS_H
#define BOSS_H

#include "game.h"

/* The camera stays here during the fight, at 75%: the middle car and both gaps */
#define ARENA_X 512

void BossInit(void);
void BossReset(void);
void BossUpdate(void);

/* It comes out of the sea and attacks */
void BossEmerge(void);
/* 1 while there is something to hit */
u8 BossIsHere(void);
/* 1 when it has sunk after its defeat */
u8 BossIsDead(void);

u16 BossGetLife(void);
u16 BossGetMaxLife(void);

void BossDamage(u8 damage);
/* An explosion at (x, y) */
void BossBlast(fixed x, fixed y);

#endif
