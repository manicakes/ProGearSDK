/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* A scene with a ground: actors above it, their shadows, who is in front, and who hits whom */

#include "../rt.h"

#define FIGHTER NGVisualAsset_fighter /* 64x128 */
#define BULLET  NGVisualAsset_bullet  /* 16x16, its hit box is [4, 5, 8, 6] */

static NGActorHandle create(const NGVisualAsset *asset, s16 x, s16 y) {
    NGActorHandle a = NGActorCreate(asset);
    NGActorSetAnchor(a, NG_ANCHOR_BOTTOM);
    NGActorAddToScene(a, FIX(x), FIX(y), 100);
    return a;
}

static void check_place(NGActorHandle a, s16 x, s16 y, u16 line) {
    u16 first = 0;
    u8 count = 0;
    RT_CHECK(NGGraphicGetSpriteRange(NGActorGetGraphic(a), &first, &count));
    rt_check_eq(rt_sprite_x(first), x, "sprite x", line);
    rt_check_eq(rt_sprite_y(first), y, "sprite y", line);
}
#define CHECK_PLACE(a, x, y) check_place((a), (s16)(x), (s16)(y), __LINE__)

/* Sprites with a higher number are drawn over the others */
static u16 sprite_of(NGActorHandle a) {
    u16 first = 0;
    NGGraphicGetSpriteRange(NGActorGetGraphic(a), &first, 0);
    return first;
}

static void test_elevation(void) {
    rt_case("an actor above its place on the ground");
    rt_reset();
    NGActorHandle a = create(&FIGHTER, 100, 180);
    NGActorHandle sword = NGActorCreate(&BULLET);
    NGActorAttach(sword, a, 20, -60, 1);
    NGActorHandle shadow = NGActorCreate(&BULLET);
    NGActorSetAnchorPixels(shadow, 8, 8);
    RT_CHECK(NGActorAttachShadow(shadow, a, 0, 2, 3));
    rt_frames(2);
    CHECK_PLACE(a, 68, 52);
    CHECK_PLACE(sword, 120, 120);
    CHECK_PLACE(shadow, 92, 174);

    NGActorSetElevation(a, FIX(40.5));
    RT_CHECK_EQ(NGActorGetElevation(sword), FIX(40.5)); /* Before the next frame, too */
    RT_CHECK_EQ(NGActorGetElevation(shadow), 0);
    rt_frames(2);
    CHECK_PLACE(a, 68, 52 - 41);
    CHECK_PLACE(sword, 120, 120 - 41);
    CHECK_PLACE(shadow, 92, 174);
    RT_CHECK_EQ(NGActorGetY(a), FIX(180));
    RT_CHECK_EQ(NGActorGetZ(shadow), 3);
    RT_CHECK_EQ(NGActorGetZ(sword), 101);

    NGActorMove(a, FIX(10), FIX(4));
    NGActorSetHFlip(a, 1);
    rt_frames(2);
    CHECK_PLACE(a, 78, 56 - 41);
    CHECK_PLACE(shadow, 102, 178);
    NGActorSetHFlip(a, 0);

    /* It is hidden with its owner, and does not hang from the ceiling */
    NGActorSetVFlip(a, 1);
    rt_frames(2);
    CHECK_PLACE(shadow, 102, 178);
    NGActorSetVFlip(a, 0);
    NGActorSetVisible(a, 0);
    rt_frames(2);
    RT_CHECK(!sprite_of(shadow));
    NGActorSetVisible(a, 1);
    NGActorSetElevation(sword, 0); /* No effect while it is attached */
    rt_frames(2);
    CHECK_PLACE(sword, 130, 124 - 41);

    rt_case("the camera scales the height");
    NGCameraSetScale(NG_CAM_SCALE_50);
    rt_frames(4);
    s16 high = rt_sprite_y(sprite_of(a)), ground = rt_sprite_y(sprite_of(shadow));
    NGActorSetElevation(a, 0);
    rt_frames(2);
    RT_CHECK_EQ(rt_sprite_y(sprite_of(shadow)), ground);
    s16 up = (s16)(rt_sprite_y(sprite_of(a)) - high);
    RT_CHECK(up >= 20 && up <= 21);
    NGCameraSetScale(NG_CAM_SCALE_100);

    rt_case("detached, it stays where it is");
    NGActorSetElevation(a, FIX(30));
    rt_frames(4);
    s16 y = rt_sprite_y(sprite_of(sword));
    NGActorDetach(sword);
    NGActorSetElevation(a, 0);
    rt_frames(2);
    RT_CHECK_EQ(rt_sprite_y(sprite_of(sword)), y);
    NGActorSetElevation(sword, 0);
    rt_frames(2);
    RT_CHECK_EQ(rt_sprite_y(sprite_of(sword)), y + 30);

    /* A shadow can become a normal part, and the other way around */
    RT_CHECK(NGActorAttach(shadow, a, 0, 2, -1));
    NGActorSetElevation(a, FIX(30));
    rt_frames(2);
    CHECK_PLACE(shadow, 102, 178 - 30);
    RT_CHECK(NGActorAttachShadow(shadow, a, 0, 2, 3));
    rt_frames(2);
    CHECK_PLACE(shadow, 102, 178);
    RT_CHECK(!NGActorAttachShadow(a, shadow, 0, 0, 3));
}

static void test_fall(void) {
    rt_case("a jump");
    rt_reset();
    NGActorHandle a = create(&BULLET, 50, 100);
    fixed speed = FIX(5);
    u16 frames = 1;
    fixed highest = 0;
    while (!NGActorFall(a, &speed, FIX(0.5)) && frames < 100) {
        frames++;
        highest = NG_MAX(highest, NGActorGetElevation(a));
    }
    RT_CHECK_EQ(frames, 21); /* 5 + 4.5 + ... - 5 = 0 */
    RT_CHECK_EQ(highest, FIX(27.5));
    RT_CHECK_EQ(NGActorGetElevation(a), 0);
    RT_CHECK_EQ(speed, FIX(-5.5));

    speed = -speed >> 1; /* A bounce */
    RT_CHECK(!NGActorFall(a, &speed, FIX(0.5)));
    RT_CHECK_EQ(NGActorGetElevation(a), FIX(2.75));
    speed = FIX(-50);
    RT_CHECK(NGActorFall(a, &speed, FIX(0.5)));
    RT_CHECK_EQ(NGActorGetElevation(a), 0);
    speed = 0;
    RT_CHECK(NGActorFall(a, &speed, FIX(0.5)));
    RT_CHECK(NGActorFall(NG_ACTOR_INVALID, &speed, FIX(0.5))); /* No endless loop */
}

static void test_depth(void) {
    rt_case("who stands closer is in front");
    rt_reset();
    NGActorHandle back = create(&FIGHTER, 100, 150), front = create(&FIGHTER, 110, 180);
    NGActorSetDepthFromY(back, 1);
    NGActorSetDepthFromY(front, 1);
    rt_frames(2);
    RT_CHECK(sprite_of(back) < sprite_of(front));
    NGActorSetElevation(front, FIX(60)); /* Higher on the screen than the other one */
    rt_frames(2);
    RT_CHECK(sprite_of(back) < sprite_of(front));
    NGActorSetPos(front, FIX(110), FIX(130));
    rt_frames(2);
    RT_CHECK(sprite_of(back) > sprite_of(front));

    rt_case("a ground with its own range of z");
    NGSceneSetGround(120, 20, 3);
    rt_frames(2);
    RT_CHECK_EQ(NGActorGetZ(back), 20 + 30 * 3);
    RT_CHECK_EQ(NGActorGetZ(front), 20 + 10 * 3);
    RT_CHECK_EQ(NGSceneGroundZ(150), 110);
    RT_CHECK_EQ(NGSceneGroundZ(20), 20);
    RT_CHECK_EQ(NGSceneGroundZ(500), 255);
    NGCameraSetPos(FIX(20), FIX(30));
    rt_frames(2);
    RT_CHECK_EQ(NGActorGetZ(back), 110); /* The camera makes no difference */

    /* Two on the same spot */
    NGActorSetPos(front, FIX(110), FIX(150));
    NGActorSetElevation(front, 0);
    NGActorSetDepthBias(front, 1);
    rt_frames(2);
    RT_CHECK_EQ(NGActorGetZ(front), 111);
    RT_CHECK(sprite_of(back) < sprite_of(front));
    NGActorSetDepthBias(front, -1);
    rt_frames(2);
    RT_CHECK(sprite_of(back) > sprite_of(front));
    NGActorSetDepthBias(front, -120);
    rt_frames(2);
    RT_CHECK_EQ(NGActorGetZ(front), 0);
    NGCameraSetPos(0, 0);
}

static void test_strikes(void) {
    rt_case("boxes go up with the actor, and lanes stay");
    rt_reset();
    NGActorHandle foe = create(&FIGHTER, 100, 180);
    NGRect hurt, r;
    RT_CHECK(NGActorGetBox(foe, NG_BOX_HURT, 0, &hurt));
    NGActorSetElevation(foe, FIX(25));
    RT_CHECK(NGActorGetBox(foe, NG_BOX_HURT, 0, &r));
    RT_CHECK_EQ(r.y, hurt.y - 25);
    NGActorSetElevation(foe, 0);

    /* A fist at the height of the feet */
    NGActorHandle fist = create(&BULLET, 100, 180);
    s16 lower = (s16)(hurt.y + (s16)hurt.h);
    NGActorSetPos(fist, FIX(100), FIX(lower + 6)); /* Box from lower-5 to lower+1 */
    RT_CHECK_EQ(NGCombatStrikeEx(fist, foe, 0, NULL), NG_STRIKE_HIT);
    NGCombatBeginAttack(fist);
    NGActorSetPos(foe, FIX(100), FIX(174)); /* Other lane, the same height: still a hit */
    NGHit hit;
    RT_CHECK_EQ(NGCombatStrikeEx(fist, foe, 20, &hit), NG_STRIKE_HIT);
    s16 apart = (s16)(174 - (lower + 6));
    RT_CHECK_EQ(hit.overlap.y, NG_MAX(lower - 5 + apart, hurt.y - 6));
    NGCombatBeginAttack(fist);
    NGActorSetElevation(foe, FIX(20)); /* Jumps over it */
    RT_CHECK_EQ(NGCombatStrikeEx(fist, foe, 20, NULL), NG_STRIKE_NONE);
    NGActorSetElevation(fist, FIX(20));
    RT_CHECK_EQ(NGCombatStrikeEx(fist, foe, 20, NULL), NG_STRIKE_HIT);
    NGCombatBeginAttack(fist);
    NGActorSetElevation(foe, 0);
    NGActorSetElevation(fist, 0);
    NGActorSetPos(foe, FIX(100), FIX(lower + 6 + 21));
    RT_CHECK_EQ(NGCombatStrikeEx(fist, foe, 20, NULL), NG_STRIKE_NONE);

    /* A weapon is in the lane of who holds it, and not in that of its own Y */
    NGActorHandle hero = create(&FIGHTER, 90, 180);
    RT_CHECK(NGActorAttach(fist, hero, 10, -40, 1));
    NGActorSetPos(foe, FIX(100), FIX(186));
    RT_CHECK_EQ(NGCombatStrikeEx(fist, foe, 10, NULL), NG_STRIKE_HIT);

    rt_case("volumes around actors");
    static const NGVolume kick = {.back = 10, .front = 62, .low = 30, .high = 70, .depth = 12};
    static const NGVolume body = {.back = -15, .front = 15, .low = 0, .high = 98, .depth = 0};
    NGActorSetPos(hero, FIX(100), FIX(180));
    NGActorSetPos(foe, FIX(170), FIX(190));
    RT_CHECK(NGActorVolumeOverlap(hero, &kick, foe, &body, &r));
    RT_CHECK_EQ(r.x, 155);
    RT_CHECK_EQ(r.w, 7);
    RT_CHECK_EQ(r.y, 190 - 70);
    RT_CHECK_EQ(r.h, 40);
    NGActorSetPos(foe, FIX(170), FIX(193)); /* Too far back */
    RT_CHECK(!NGActorVolumeOverlap(hero, &kick, foe, &body, NULL));
    NGActorSetPos(foe, FIX(177), FIX(168)); /* Too far to the right */
    RT_CHECK(!NGActorVolumeOverlap(hero, &kick, foe, &body, NULL));
    NGActorSetPos(foe, FIX(176), FIX(168));
    RT_CHECK(NGActorVolumeOverlap(hero, &kick, foe, &body, NULL));
    NGActorSetElevation(foe, FIX(70)); /* Above it */
    RT_CHECK(!NGActorVolumeOverlap(hero, &kick, foe, &body, NULL));
    NGActorSetElevation(foe, FIX(69));
    RT_CHECK(NGActorVolumeOverlap(hero, &kick, foe, &body, NULL));
    NGActorSetHFlip(hero, 1); /* Looks away */
    RT_CHECK(!NGActorVolumeOverlap(hero, &kick, foe, &body, NULL));
    NGActorSetPos(foe, FIX(24), FIX(180));
    RT_CHECK(NGActorVolumeOverlap(hero, &kick, foe, &body, &r));
    RT_CHECK_EQ(r.x, 38);
    RT_CHECK(!NGActorVolumeOverlap(hero, &kick, NG_ACTOR_INVALID, &body, NULL));
}

static void test_speed(void) {
    NGActorHandle a[10];
    for (u8 kind = 0; kind < 3; kind++) {
        rt_case(kind == 0 ? "10 actors walk" : kind == 1 ? "with depth" : "with depth, in the air");
        rt_reset();
        NGSceneSetGround(120, 20, 3);
        for (u8 i = 0; i < 10; i++) {
            a[i] = create(&BULLET, (s16)(i * 30), (s16)(130 + i));
            NGActorSetDepthFromY(a[i], kind > 0);
        }
        rt_frames(4);
        NGEngineFrameStart();
        RT_TIME("frame", 0, {
            for (u8 i = 0; i < 10; i++) {
                NGActorMove(a[i], FIX(1), 0);
                if (kind == 2)
                    NGActorSetElevation(a[i], FIX(20));
            }
            NGEngineFrameEnd();
        });
        NGWaitVBlank();
        NGVramQFlush();
    }
}

int main(void) {
    NGEngineInit();
    test_elevation();
    test_fall();
    test_depth();
    test_strikes();
    test_speed();
    rt_done();
}
