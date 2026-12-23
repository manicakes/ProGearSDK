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
void HudReset(void);
void HudShow(u8 visible);
void HudRedraw(void);
void HudShowLives(void);

void HudAddScore(u16 points);
/** One more blow of a combo. */
void HudAddHit(void);
void HudBreakCombo(void);
u8 HudGetMaxCombo(void);

/** Large letters in the middle. */
void HudShowText(const char *text, u16 frames);
void HudHideText(void);
/** Large letters that come and go, for a good move. */
void HudShout(const char *text);
void HudShowGo(u8 visible);
void HudShowTitle(u8 visible);

/** A dialog. 0 closes it. */
void HudTalk(const char *text);
u8 HudIsTalking(void);
void HudNextPage(void);

/** A line at the bottom, 0 for none. */
void HudHint(const char *text);
/** What the tutorial shows: the number of the lesson out of so many. No name for none. */
void HudShowLesson(u8 number, u8 count, const char *name, const char *how);
/** How to get out of there. */
void HudShowSkip(u8 visible);
/** What one can do with somebody in the hands. */
void HudTeachGrips(u8 visible);
/** That some attacks can not be parried. Only for the first ones. */
void HudTeachDanger(void);

#endif
