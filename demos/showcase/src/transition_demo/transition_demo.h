/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file transition_demo.h
 * @brief Travels between two places, with every wipe, all tiles and some colors.
 */

#ifndef TRANSITION_DEMO_H
#define TRANSITION_DEMO_H

#include <ng_types.h>

void TransitionDemoInit(void);
u8 TransitionDemoUpdate(void);
void TransitionDemoCleanup(void);

#endif /* TRANSITION_DEMO_H */
