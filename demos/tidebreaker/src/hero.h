/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#ifndef HERO_H
#define HERO_H

#include "game.h"

#define HERO_ENERGY    100
#define HERO_HALF_W    8
#define HERO_HALF_H    22
#define CHARGE_FRAMES  45
#define SHOT_DAMAGE    2
#define CHARGED_DAMAGE 14

typedef struct {
    NGActorHandle actor;
    fixed x, y; /* Between the feet */
    fixed vx, vy;
    u8 left;     /* Looks to the left */
    u8 grounded; /* Stands on something */
    u8 jumps;    /* Made since the ground */
    u8 dash;     /* Frames left of a dash */
    u8 hurt;     /* Frames left of being thrown back */
    u8 safe;     /* Frames left in which nothing hurts */
    u8 shooting; /* Frames left with the arm raised */
    u8 charge;   /* Frames for which the button is held */
    u8 controlled;
    u8 won;
    u16 life, max_life;
    u16 energy;
} Hero;

extern Hero hero;

void HeroInit(void);
void HeroUpdate(void);
/* In every frame, even while the action stands still */
void HeroDrawScarf(void);
void HeroReset(void);
/* from: where it comes from, so that the hero flies away from it */
void HeroHurt(u8 damage, fixed from);
void HeroHeal(u8 life);
void HeroAddEnergy(u8 energy);

/* Shots, in a pool */
typedef struct {
    NGActorHandle actor;
    fixed x, y, vx;
    u8 life;
    u8 charged;
    u8 damage;
} Shot;

extern NGPool hero_shots, hero_blasts;
/* The shot has hit something */
void HeroShotHit(NGPool *pool, Shot *shot);

#endif
