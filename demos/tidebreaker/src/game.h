/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* Tidebreaker: what its parts share.
 *
 *   main.c      The course of the game, from the title to the ending, and the menu
 *   world.c     What passes by: sky, clouds, city, sea, train, weather. The camera
 *   hero.c      The player
 *   foes.c      Drones, their shots, crates and pickups
 *   boss.c      The Leviathan
 *   effects.c   Explosions, sparks, splashes, rings
 *   game_hud.c  Gauges, score, dialogs, large text
 */

#ifndef GAME_H
#define GAME_H

#include <progear.h>
#include <progear_assets.h>

/* The world is as long as the train. Its lower edge is at the bottom of the screen */
#define TRAIN_LENGTH 1024
#define ROOF_Y       272
#define VIEW_BOTTOM  320
#define HORIZON      118 /* Line on screen */

/* From the back to the front, for actors */
enum {
    Z_TRAIN = 10,
    Z_CONTAINERS = 12,
    Z_PICKUP = 20,
    Z_CRATE = 24,
    Z_BOSS_NECK = 30,
    Z_BOSS_HEAD = 40,
    Z_DRONE = 50,
    Z_GHOST = 58,
    Z_HERO = 60,
    Z_FLASH = 62,
    Z_SHOT = 70,
    Z_SMOKE = 78,
    Z_EXPLOSION = 80,
    Z_RING = 90,
};

typedef enum {
    ACT_TITLE,
    ACT_INTRO,
    ACT_DRONES,
    ACT_WARNING,
    ACT_BOSS,
    ACT_VICTORY,
    ACT_GAME_OVER,
} Act;

typedef struct {
    u8 act;
    u16 act_frames; /* Frames since the act began */
    u16 frame;
    u8 freeze;     /* Frames for which the action stands still after a heavy hit */
    u8 difficulty; /* 0-2 */
    u8 show_profile;
    u8 weather; /* What the menu asks for, see world.h */
    u8 sky;
    u32 score;
    NGAudioBeat beat;
} Game;

extern Game game;

void GameSetAct(u8 act);

/* Is there somebody to fight? Then the player can move */
static inline u8 GameIsAction(void) {
    return game.act == ACT_DRONES || game.act == ACT_BOSS || game.act == ACT_WARNING;
}

/* A quick random number */
u16 Random(void);
static inline s16 RandomBetween(s16 from, s16 to) {
    return (s16)(from + (s16)(NGMulu16(Random(), (u16)(to - from + 1)) >> 16));
}

/* Are two points closer than dx and dy? A quick test before the exact one */
static inline u8 IsNear(fixed ax, fixed ay, fixed bx, fixed by, s16 dx, s16 dy) {
    s16 x = (s16)(FIX_INT(ax) - FIX_INT(bx));
    s16 y = (s16)(FIX_INT(ay) - FIX_INT(by));
    return x < dx && x > -dx && y < dy && y > -dy;
}

#endif
