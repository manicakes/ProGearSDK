/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#ifndef TUTORIAL_H
#define TUTORIAL_H

#include "game.h"

void TutorialInit(void);
void TutorialBegin(void);
/** Each frame: the panel, and what the player says to it. Returns 1 when it is over. */
u8 TutorialUpdate(void);
/** Each frame in which people move: Lou goes on with the lesson. */
void TutorialPlay(void);

#endif
