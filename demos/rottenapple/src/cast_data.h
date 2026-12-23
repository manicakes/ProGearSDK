/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* Written by art/make_art.py */

/* clang-format off */

#ifndef CAST_DATA_H
#define CAST_DATA_H

#include <dynlight.h>

enum {
    LOU_IDLE = 0,
    LOU_IDLE_COUNT = 4,
    LOU_WALK = 4,
    LOU_WALK_COUNT = 8,
    LOU_JAB = 12,
    LOU_JAB_COUNT = 3,
    LOU_CROSS = 15,
    LOU_CROSS_COUNT = 3,
    LOU_UPPER = 18,
    LOU_UPPER_COUNT = 4,
    LOU_KICK = 22,
    LOU_KICK_COUNT = 3,
    LOU_LARIAT = 25,
    LOU_LARIAT_COUNT = 8,
    LOU_JUMP = 33,
    LOU_JUMP_COUNT = 3,
    LOU_JUMPKICK = 36,
    LOU_JUMPKICK_COUNT = 2,
    LOU_ELBOW = 38,
    LOU_ELBOW_COUNT = 3,
    LOU_PARRY = 41,
    LOU_PARRY_COUNT = 3,
    LOU_ROLL = 44,
    LOU_ROLL_COUNT = 6,
    LOU_GRAB = 50,
    LOU_GRAB_COUNT = 2,
    LOU_HOLD = 52,
    LOU_HOLD_COUNT = 2,
    LOU_HEADBUTT = 54,
    LOU_HEADBUTT_COUNT = 2,
    LOU_KNEE = 56,
    LOU_KNEE_COUNT = 2,
    LOU_SUPLEX = 58,
    LOU_SUPLEX_COUNT = 5,
    LOU_PRESS = 63,
    LOU_PRESS_COUNT = 5,
    LOU_DRIVER = 68,
    LOU_DRIVER_COUNT = 12,
    LOU_LIFT = 80,
    LOU_LIFT_COUNT = 2,
    LOU_SWING = 82,
    LOU_SWING_COUNT = 8,
    LOU_STOMP = 90,
    LOU_STOMP_COUNT = 2,
    LOU_RIPOSTE = 92,
    LOU_RIPOSTE_COUNT = 3,
    LOU_HURT = 95,
    LOU_HURT_COUNT = 2,
    LOU_FALL = 97,
    LOU_FALL_COUNT = 2,
    LOU_FLAT = 99,
    LOU_FLAT_COUNT = 1,
    LOU_RISE = 100,
    LOU_RISE_COUNT = 3,
    LOU_WIN = 103,
    LOU_WIN_COUNT = 3,
    LOU_FRAMES = 106,
};

enum {
    FOE_IDLE = 0,
    FOE_IDLE_COUNT = 4,
    FOE_WALK = 4,
    FOE_WALK_COUNT = 6,
    FOE_ATTACK = 10,
    FOE_ATTACK_COUNT = 5,
    FOE_HEAVY = 15,
    FOE_HEAVY_COUNT = 5,
    FOE_SPECIAL = 20,
    FOE_SPECIAL_COUNT = 5,
    FOE_HURT = 25,
    FOE_HURT_COUNT = 2,
    FOE_DAZED = 27,
    FOE_DAZED_COUNT = 2,
    FOE_HELD = 29,
    FOE_HELD_COUNT = 2,
    FOE_KNEED = 31,
    FOE_KNEED_COUNT = 1,
    FOE_TURN = 32,
    FOE_TURN_COUNT = 8,
    FOE_DROP = 40,
    FOE_DROP_COUNT = 5,
    FOE_SWUNG = 45,
    FOE_SWUNG_COUNT = 5,
    FOE_FLAT = 50,
    FOE_FLAT_COUNT = 2,
    FOE_RISE = 52,
    FOE_RISE_COUNT = 3,
    FOE_TAUNT = 55,
    FOE_TAUNT_COUNT = 2,
    FOE_FRAMES = 57,
};

/* A frame of a move is a run of pictures, and the last one stays */
typedef struct {
    u16 picture;
    u8 count;
    u8 ticks; /* How long each of them is shown */
} FrameRun;

/* A point of a picture, from the feet: x to the front, y up. What holds or is held */
typedef struct {
    s16 x, y;
    s16 low; /* The lowest pixel, below the feet */
} FramePoint;

/* The sign of the boss has text on it. This is what its picture is when he looks to the
 * left, or 0 */
extern const u16 lord_left[];

extern const FrameRun lou_runs[];
extern const FramePoint lou_points[];
extern const NGDynLightMaterial lou_material;
extern const FrameRun razor_runs[];
extern const FramePoint razor_points[];
extern const NGDynLightMaterial razor_material;
extern const NGDynLightMaterial razor2_material;
extern const FrameRun slick_runs[];
extern const FramePoint slick_points[];
extern const NGDynLightMaterial slick_material;
extern const NGDynLightMaterial slick2_material;
extern const FrameRun tank_runs[];
extern const FramePoint tank_points[];
extern const NGDynLightMaterial tank_material;
extern const NGDynLightMaterial tank2_material;
extern const FrameRun lord_runs[];
extern const FramePoint lord_points[];
extern const NGDynLightMaterial lord_material;

#endif
/* clang-format on */
