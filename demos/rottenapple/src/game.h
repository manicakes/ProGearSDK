/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* Rotten Apple, a beat 'em up: what its parts share.
 *
 *   main.c       The course of the game, from the title to the ending
 *   tutorial.c   All that Lou can do, before it begins
 *   stage.c      Who waits where on the street, trash cans and what is in them
 *   world.c      What all places need: camera, quakes, flashes. See place.h
 *   street.c     Ninth Avenue: light, trains, cars, birds, steam, neon
 *   platform.c   The subway station under it: trains that stop, and trains that do not
 *   ride.c       In the train
 *   decor.c      People and things that are only there, for the light to fall on
 *   fighter.c    What everybody has in common: falling, lying, being lit
 *   hero.c       Lou, the super of number 418
 *   grapple.c    What he does to people that he got hold of
 *   foes.c       The gang, and the Landlord
 *   effects.c    Sparks, dust, shock waves
 *   game_hud.c   Life bars, score, dialogs, large text
 *   *_data.c     Numbers about the pictures, written by art/
 *
 * The street has three axes. x goes to the right. y goes towards the viewer, and is also
 * where the feet are on the picture. h is the height above the ground.
 */

#ifndef GAME_H
#define GAME_H

#include <progear.h>
#include <progear_assets.h>

#define STREET_LENGTH 2080
#define VIEW_BOTTOM   297 /* The lower edge of the picture never moves from here */
#define WALK_TOP      236 /* People can go from here ... */
#define WALK_BOTTOM   289 /* ... to here */

typedef enum {
    ACT_TITLE,
    ACT_INTRO,
    ACT_STREET,
    ACT_BOSS_INTRO,
    ACT_BOSS,
    ACT_CLEAR,
    ACT_GAME_OVER,
    ACT_TUTORIAL, /* Between the title and the introduction */
    ACT_VISIT,    /* Lou has a look at a place that nobody fights in yet */
} Act;

typedef struct {
    u8 act;
    u16 act_frames; /* Frames since the act began */
    u16 frame;
    u8 freeze; /* Everybody stands still for some frames after a heavy hit */
    u8 slow;   /* Slow motion for some frames */
    u8 difficulty;
    u8 lives;
    u32 score;
} Game;

extern Game game;

void GameSetAct(u8 act);

/** Leave for another place, PLACE_ in world.h. The picture goes dark for a moment. */
void GameGoTo(u8 place);

/* Can the player play? */
static inline u8 GameIsAction(void) {
    return game.act == ACT_STREET || game.act == ACT_BOSS || game.act == ACT_VISIT;
}

/* Hits of different weight stop the time for a different while. The longest one counts */
static inline void GameFreeze(u8 frames) {
    if (game.freeze < frames)
        game.freeze = frames;
}

/* A quick random number */
u16 Random(void);
static inline s16 RandomBetween(s16 from, s16 to) {
    return (s16)(from + (s16)(NGMulu16(Random(), (u16)(to - from + 1)) >> 16));
}

static inline s16 Distance(s16 a, s16 b) {
    return (s16)(a > b ? a - b : b - a);
}

/* What stands closer to the viewer is in front: 3 for each line of the street, from
 * GROUND_TOP on. See NGSceneSetGround() */
#define GROUND_TOP 228
#define Z_SHADOW   2
#define Z_STREET   10
#define Z_EFFECT   235

#endif
