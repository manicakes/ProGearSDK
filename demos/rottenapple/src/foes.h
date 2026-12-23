/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#ifndef FOES_H
#define FOES_H

#include "fighter.h"

typedef struct {
    Fighter f;
    u8 variant;
    u8 attacks;         /* It is this one's turn */
    u8 side;            /* Of the hero that it goes to, 1 is the left one */
    u8 thrown;          /* Knocks others over while it flies */
    u8 slammed;         /* On the ground already, and bounces */
    u8 struck;          /* Frames until the same swing can hit again */
    u8 broken;          /* Dazed because the guard broke, not just parried */
    u8 combo;           /* Blows in a row */
    u8 angry;           /* The boss, when it hurts */
    s16 away_x, away_y; /* Where it waits, from the hero */
    u16 rest;           /* Frames until it may attack again */
    u16 think;
} Foe;

#define FOES 5
extern Foe foes[FOES];
extern Foe *boss; /* 0 if he is not here */

void FoesInit(void);
void FoesUpdate(void);
void FoesClear(void);
/** Somebody comes in at x. */
Foe *FoesSpawn(Kind kind, u8 variant, s16 x, s16 y);
/** Those that still stand, or will again. */
u8 FoesCount(void);
/** Whom the hero hit last, for the display, or 0. */
extern Foe *foe_shown;

/** Take a blow. `right` is where it sends them. */
void FoeHit(Foe *foe, const Attack *attack, u8 right);
/** Only the damage, for those who are held. */
void FoeDamage(Foe *foe, u8 damage, u8 posture);
/** Strike, whoever's turn it is. */
void FoeAttack(Foe *foe);
/** An attack met a parry. */
void FoeParried(Foe *foe);
/** Let go of somebody. They fly, and `thrown` hits others on the way. */
void FoeThrow(Foe *foe, fixed vx, fixed vh, u8 thrown);
/** Can one get hold of this one now? */
u8 FoeCanBeHeld(const Foe *foe);

/** All that an attack of the hero reaches, each once. Returns how many. */
u8 FoesStrike(const Attack *attack, Fighter *from);
/** Everybody close to a place on the ground falls over. */
void FoesShake(fixed x, fixed y, s16 reach, u8 damage, const Foe *not_this_one);

/** The closest one in front of the hero in one of these states. */
#define FIND_STANDING 1  /* One can get hold of them */
#define FIND_LYING    2  /* The same for those who lie, and will get up again */
#define FIND_DAZED    4  /* Without a guard */
#define FIND_UPRIGHT  8  /* On their feet, whatever they do */
#define FIND_DOWN     16 /* On the ground, or nearly. Also for good */
Foe *FoesFind(const Fighter *from, s16 near, s16 far, s16 depth, u8 what);

/** Does one of them come close to x? Birds want to know. */
u8 FoesFrighten(s16 x);
/** Everybody lies down, as the hero gets up again. */
void FoesDropAll(void);
/** The boss is beaten. His people fall down, and stay there */
void FoesGiveUp(void);

#endif
