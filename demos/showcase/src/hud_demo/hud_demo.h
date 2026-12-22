/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file hud_demo.h
 * @brief A fight with gauges, a score, a timer, a combo counter and a dialog.
 */

#ifndef HUD_DEMO_H
#define HUD_DEMO_H

#include <ng_types.h>

void HudDemoInit(void);
u8 HudDemoUpdate(void);
void HudDemoCleanup(void);

#endif /* HUD_DEMO_H */
