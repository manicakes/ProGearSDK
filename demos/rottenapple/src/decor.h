/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* People and things that are only there: they stand somewhere, move on the spot, and the light
 * falls on them. art/subway.py writes a Look for each picture. */

#ifndef DECOR_H
#define DECOR_H

#include <progear.h>

typedef struct {
    const NGVisualAsset *asset;
    const NGDynLightMaterial *material;
    u8 shines; /* The last colors shine by themselves */
} Look;

typedef struct {
    const Look *look;
    s16 x, y;   /* Its feet */
    u8 palette; /* 0: the one of its picture. Things of one kind that are in the picture together
                   need several, NGLitCreate() */
    u8 frame;
} Decor;

#define DECORS 24

/** All of these are new. Call this once for a place. */
void DecorCreate(const Decor *list, u8 count);
/** In the order of the list. */
NGActorHandle DecorActor(u8 number);
NGLitHandle DecorLight(u8 number);
/** What is far away does not have to be drawn. Every frame. */
void DecorUpdate(void);

/** One that comes and goes. Destroy both, its light and its actor. */
NGActorHandle LookCreate(const Look *look, s16 x, s16 y, u8 palette, NGLitHandle *light);

/** People on their way. They come into the picture, walk through it, and after a while somebody
 * else comes. */
typedef struct {
    const Look *const *looks;
    NGActorHandle actor;
    NGLitHandle light;
    fixed x, speed;
    s16 y;
    u16 wait;
    u8 count, who;
} Passer;
void PasserInit(Passer *p, const Look *const *looks, u8 count, s16 y, u16 wait);
/** `not_him` is the number of a look that somebody else has, waits are in frames. Every frame. */
void PasserUpdate(Passer *p, u8 not_him, u16 min_wait, u16 max_wait);

/** A broken fluorescent tube goes out, tries to start a few times and is bright for a while. */
typedef struct {
    u16 wait; /* Frames until something happens */
    u8 tries;
} BrokenTube;
#define TUBE_OFF 2

/** How bright it is, 0 to 16, from how bright it was. Every frame. */
u8 BrokenTubeUpdate(BrokenTube *tube, u8 bright);

/** The rats: four pictures of one that runs, one that sits up, and four with a slice of pizza. */
enum { RAT_RUNS = 0, RAT_SITS = 4, RAT_CARRIES = 5 };
/** Its legs are as fast as the rat. */
static inline u8 RatStep(s16 x, u8 goes_left) {
    return (u8)(((goes_left ? -x : x) >> 3) & 3);
}

/** A picture without light, by the middle of its lower edge or its own middle. */
NGActorHandle PlainCreate(const NGVisualAsset *asset, u8 from_middle, u8 z);

#endif
