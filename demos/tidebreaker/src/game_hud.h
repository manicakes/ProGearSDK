/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#ifndef GAME_HUD_H
#define GAME_HUD_H

#include "game.h"

void HudInit(void);
void HudUpdate(void);

/* The gauges, or a clean picture */
void HudShow(u8 visible);
void HudShowBoss(u8 visible);
/* Draw all of it again, after the menu */
void HudRedraw(void);
void HudReset(void);

void HudAddScore(u16 points);
/* A hit counts for the combo */
void HudAddHit(void);
void HudBreakCombo(void);
u8 HudGetMaxCombo(void);

/* Large letters in the middle, up to 14, for some frames */
void HudShowText(const char *text, u16 frames);
void HudHideText(void);

/* The logo falls into the picture, or leaves it */
void HudShowTitle(u8 visible);

/* A dialog. NULL closes it. Returns 1 while it is open */
void HudTalk(const char *text);
u8 HudIsTalking(void);
void HudNextPage(void);

/* A line of text at the bottom, or NULL */
void HudHint(const char *text);

#endif
