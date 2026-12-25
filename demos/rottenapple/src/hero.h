/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#ifndef HERO_H
#define HERO_H

#include "fighter.h"
#include "foes.h"

typedef struct {
    s8 x, y;
} Stick;

typedef struct {
    Fighter f;
    Foe *victim; /* Whom he holds, or 0 */
    Foe *mark;   /* Whom his blows are meant for, or 0 */
    u8 combo;
    u8 butts;      /* Headbutts so far in this hold */
    u8 controlled; /* By the player */
    u8 is_led;     /* The place takes over, and sets his stick */
    Stick stick;   /* Where he goes if the player does not control him */
} Hero;

extern Hero hero;

void HeroInit(void);
/** To the start of the street, with all his life. */
void HeroReset(s16 x);
/** The next life. */
void HeroReturn(void);
void HeroUpdate(void);
void HeroHeal(u8 life);
/** Arms up. */
void HeroWin(void);

enum { HERO_MISSED, HERO_HIT, HERO_PARRIED };
u8 HeroHit(Fighter *from, const Attack *attack);

/* === grapple.c === */

/** Take hold of somebody who stands in front of him. */
void GrappleBegin(Foe *foe);
/** Take somebody who lies there by the feet. */
void GrappleFeet(Foe *foe);
/** While he holds somebody, or throws them. */
void GrappleUpdate(void);
/** Where his hands are. After every new picture of his. */
void GrapplePlaceVictim(void);
/** Let go, because something hit him. */
void GrappleBreak(void);

/* === What the player wants === */

Stick HeroStick(void);
enum { WISH_A, WISH_B, WISH_C, WISH_D, WISHES };
/** Each frame, also while everybody stands still. */
void HeroReadButtons(void);
/** Press a button for him, while the player has no control. */
void HeroPress(u8 wish);
/** Was the button pressed a moment ago? Then it counts now, and only once. */
u8 HeroWants(u8 wish);

#endif
