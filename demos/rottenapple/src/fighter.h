/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* What Lou and the gang have in common. */

#ifndef FIGHTER_H
#define FIGHTER_H

#include "cast_data.h"
#include "game.h"

typedef enum {
    KIND_LOU,
    KIND_RAZOR,
    KIND_SLICK,
    KIND_TANK,
    KIND_LORD,
    KINDS,
} Kind;

/* Each has some of these */
typedef enum {
    ST_STAND,
    ST_WALK,
    ST_ATTACK,
    ST_HURT,
    ST_FALL, /* In the air, and not by choice */
    ST_LIE,
    ST_RISE,
    /* Lou */
    ST_JUMP,
    ST_AIR_ATTACK,
    ST_PARRY,
    ST_ROLL,
    ST_GRAB,
    ST_HOLD,
    ST_THROW, /* With somebody in the hands, until it is done */
    ST_WIN,
    /* The others */
    ST_DAZED, /* No guard left. This is the time to hit back */
    ST_HELD,
    ST_TAUNT,
    ST_ENTER,
    ST_GONE,
} State;

/* What an attack does to whom it hits */
enum { HIT_STAGGER, HIT_FALL, HIT_FAR };

#define ATK_DOWN   0x01 /* Also hits those who lie on the ground */
#define ATK_HEAVY  0x02 /* A large spark, and a longer stop */
#define ATK_DANGER 0x04 /* Can not be parried */
#define ATK_AROUND 0x08 /* To both sides */
#define ATK_HOP    0x10 /* Leaves the ground while it hits */

#define ATTACK_STEPS 5

typedef struct {
    u8 frame; /* The first one */
    u8 steps;
    u8 ticks[ATTACK_STEPS];
    u8 hit_from, hit_to; /* Steps in which it hits */
    u8 near, far;        /* Pixels in front of the feet */
    u8 low, high;        /* Height above the ground */
    u8 depth;            /* Difference in y */
    u8 damage;
    u8 posture;
    u8 effect;
    u8 flags;
    u8 speed; /* Forward while it hits, in 1/16 pixels per frame */
    u8 swing_sound, hit_sound;
} Attack;

/* How somebody is built */
typedef struct {
    const NGVisualAsset *asset;
    const FrameRun *runs;     /* For each frame */
    const FramePoint *points; /* For each picture */
    const NGDynLightMaterial *materials[2];
    s16 origin_x, origin_y; /* The point of the frames that is on the ground */
    u16 size;               /* 256 is Lou */
    u8 half_width;
    u8 tall;
    u8 shadow;
    u16 life;
    u16 posture;
} Body;

typedef struct {
    NGActorHandle actor, shadow;
    const Body *body;
    fixed x, y, h;
    fixed vx, vy, vh;
    u8 kind;
    u8 state;
    u8 left; /* Looks to the left */
    u8 frame;
    u8 step, ticks; /* Of an animation */
    /* The pictures of the frame: which one, and how long it stays */
    u8 run_frame, run, run_wait;
    u8 backwards;
    u16 timer;
    const Attack *attack;
    u8 landed; /* The attack has hit somebody */
    u8 safe;   /* Frames in which nothing hits */
    u8 flash;  /* Frames in white */
    u8 bounces;
    s8 in_front; /* Of others at the same y */
    u8 visible;
    s16 life;
    s16 posture; /* Rises with every blow. The guard breaks when it is full */
    u8 palette;
    NGDynLightPrepped light;
} Fighter;

extern const Body bodies[KINDS];

void FighterCreate(Fighter *f, u8 palette);
/** Become somebody, `variant` is 0 or 1. */
void FighterDress(Fighter *f, Kind kind, u8 variant);
void FighterUndress(Fighter *f);

void FighterShow(Fighter *f, u8 frame);
/** Go on with an animation. Returns 1 when it has come around. */
u8 FighterAnimate(Fighter *f, u8 first, u8 count, u8 ticks);
void FighterSetState(Fighter *f, State state);

void FighterAttack(Fighter *f, const Attack *attack);
/** Returns 1 when the attack is over. */
u8 FighterUpdateAttack(Fighter *f);
u8 FighterIsHitting(const Fighter *f);
u8 AttackReaches(const Attack *a, const Fighter *from, const Fighter *to);

/** Send somebody through the air. vx is in the direction of the picture. */
void FighterLaunch(Fighter *f, fixed vx, fixed vh);
/** Returns 1 when the ground stops the fall for good. */
u8 FighterUpdateFall(Fighter *f);

/** The picture that shows now. */
u16 FighterPicture(const Fighter *f);
/** Stay with the first picture of the frame. */
void FighterHoldPicture(Fighter *f);
void FighterDraw(Fighter *f);
void FighterUpdateLight(Fighter *f);

static inline s16 FighterX(const Fighter *f) {
    return FIX_INT(f->x);
}
static inline s16 FighterY(const Fighter *f) {
    return FIX_INT(f->y);
}
/* To the front of somebody */
static inline fixed Ahead(const Fighter *f, fixed distance) {
    return f->left ? -distance : distance;
}

#endif
