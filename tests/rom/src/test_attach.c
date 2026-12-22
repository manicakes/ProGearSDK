/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* Actors that follow other actors and physics bodies */

#include "rt.h"

#define PARENT NGVisualAsset_fighter /* 64x128 */
#define CHILD  NGVisualAsset_bullet

static NGActorHandle parent, child;

/* Where an actor's sprites are on screen, and that they show its picture */
static void check_place(NGActorHandle a, s16 x, s16 y, u16 line) {
    u16 first = 0;
    u8 count = 0;
    RT_CHECK(NGGraphicGetSpriteRange(NGActorGetGraphic(a), &first, &count));
    rt_check_eq(rt_sprite_x(first), x, "sprite x", line);
    rt_check_eq(rt_sprite_y(first), y, "sprite y", line);
}
#define CHECK_PLACE(a, x, y) check_place((a), (s16)(x), (s16)(y), __LINE__)

/* How a child's tile is flipped compared to the asset's */
static u8 flips(NGActorHandle a) {
    u16 first = 0;
    NGGraphicGetSpriteRange(NGActorGetGraphic(a), &first, 0);
    return (u8)((rt_vram_read((u16)(NG_SCB1_BASE + first * 64 + 1)) ^ CHILD.tilemap[0]) & 3);
}

static void start(void) {
    rt_reset();
    parent = NGActorCreate(&PARENT);
    NGActorSetAnchor(parent, NG_ANCHOR_BOTTOM);
    NGActorAddToScene(parent, FIX(100), FIX(180), 10);
    child = NGActorCreate(&CHILD);
}

static void test_place(void) {
    s16 w = (s16)CHILD.width_pixels, h = (s16)CHILD.height_pixels;
    rt_case("a child follows its parent");
    start();
    NGActorSetAnchorPixels(child, 3, 5); /* Held near its top left corner */
    RT_CHECK(NGActorAttach(child, parent, 20, -60, 1));
    rt_frames(2);
    CHECK_PLACE(parent, 68, 52);
    CHECK_PLACE(child, 120 - 3, 120 - 5);
    RT_CHECK_EQ(NGActorGetZ(child), 11);
    RT_CHECK_EQ(NGActorGetParent(child), parent);

    NGActorMove(parent, FIX(30), FIX(-10));
    RT_CHECK_EQ(FIX_INT(NGActorGetX(child)), 150); /* Before the next frame, too */
    RT_CHECK_EQ(FIX_INT(NGActorGetY(child)), 110);
    rt_frames(2);
    CHECK_PLACE(child, 150 - 3, 110 - 5);

    rt_case("flips mirror it around the parent's picture");
    NGActorSetHFlip(parent, 1);
    rt_frames(2);
    CHECK_PLACE(parent, 98, 42);
    CHECK_PLACE(child, 260 - (150 - 3) - w, 110 - 5);
    RT_CHECK_EQ(flips(child), NG_GRAPHIC_FLIP_H);
    NGActorSetHFlip(child, 1); /* Turned around in the hand */
    rt_frames(2);
    CHECK_PLACE(child, 260 - (150 - 3) - w, 110 - 5);
    RT_CHECK_EQ(flips(child), NG_GRAPHIC_FLIP_NONE);
    NGActorSetHFlip(child, 0);
    NGActorSetHFlip(parent, 0);
    NGActorSetVFlip(parent, 1); /* The frame covers lines 42..169 */
    rt_frames(2);
    CHECK_PLACE(child, 150 - 3, 42 + 169 - (110 - 5) - h + 1);
    NGActorSetVFlip(parent, 0);

    rt_case("an anchor beside the middle");
    NGActorSetAnchorPixels(parent, 10, 128);
    NGActorSetPos(parent, FIX(100), FIX(180)); /* Frame from 90 to 153 */
    rt_frames(2);
    CHECK_PLACE(parent, 90, 52);
    CHECK_PLACE(child, 120 - 3, 115);
    NGActorSetHFlip(parent, 1);
    rt_frames(2);
    CHECK_PLACE(parent, 90, 52);
    CHECK_PLACE(child, 90 + 154 - (120 - 3) - w, 115);
    NGActorSetHFlip(parent, 0);
    NGActorSetAnchor(parent, NG_ANCHOR_BOTTOM);

    rt_case("scale");
    NGActorSetScale(parent, 128, 64);
    rt_frames(2);
    CHECK_PLACE(parent, 84, 148);
    CHECK_PLACE(child, 110 - 1, 165 - 1);
    NGActorSetScale(child, 128, 256);
    rt_frames(2);
    u16 first = 0;
    NGGraphicGetSpriteRange(NGActorGetGraphic(child), &first, 0);
    RT_CHECK_EQ(rt_vram_read((u16)(NG_SCB2_BASE + first)), 0x033F); /* A quarter each */
    NGActorSetScale(child, 256, 256);
    NGActorSetScale(parent, 256, 256);

    rt_case("camera, and offsets that change with a frame");
    NGCameraSetPos(FIX(40), FIX(12));
    rt_frames(2);
    CHECK_PLACE(child, 120 - 3 - 40, 115 - 12);
    NGActorAttach(child, parent, -8, -100, -1);
    rt_frames(2);
    CHECK_PLACE(child, 92 - 3 - 40, 80 - 5 - 12);
    RT_CHECK_EQ(NGActorGetZ(child), 9);
}

static void test_state(void) {
    rt_case("visibility and the scene");
    start();
    NGActorAttach(child, parent, 0, -40, 1);
    rt_frames(2);
    RT_CHECK(rt_actor_rows(child));
    NGActorSetVisible(parent, 0);
    rt_frames(2);
    RT_CHECK(!rt_actor_rows(child));
    NGActorMove(parent, FIX(5), 0);
    NGActorSetVisible(parent, 1);
    rt_frames(2);
    RT_CHECK(rt_actor_rows(child));
    CHECK_PLACE(child, 105, 140);
    NGActorSetVisible(child, 0);
    rt_frames(2);
    RT_CHECK(!rt_actor_rows(child));
    RT_CHECK(rt_actor_rows(parent));
    NGActorSetVisible(child, 1);
    NGActorRemoveFromScene(parent);
    rt_frames(2);
    RT_CHECK(!rt_actor_rows(child));
    NGActorAddToScene(parent, FIX(90), FIX(180), 200);
    rt_frames(2);
    CHECK_PLACE(child, 90, 140);
    RT_CHECK_EQ(NGActorGetZ(child), 201);

    rt_case("detached, it stays as it is");
    NGActorSetHFlip(parent, 1);
    NGActorDetach(child);
    RT_CHECK_EQ(NGActorGetParent(child), NG_ACTOR_INVALID);
    NGActorMove(parent, FIX(50), 0);
    NGActorSetHFlip(parent, 0);
    rt_frames(2);
    CHECK_PLACE(child, 90 - (s16)CHILD.width_pixels, 140);
    RT_CHECK_EQ(flips(child), NG_GRAPHIC_FLIP_H);
    NGActorMove(child, FIX(-20), 0);
    rt_frames(2);
    CHECK_PLACE(child, 70 - (s16)CHILD.width_pixels, 140);

    rt_case("chains, in whatever order they are made");
    NGActorHandle a[6];
    start();
    for (u8 i = 0; i < 6; i++)
        a[i] = NGActorCreate(&CHILD);
    static const u8 order[5] = {3, 1, 4, 0, 2};
    for (u8 i = 0; i < 5; i++)
        RT_CHECK(NGActorAttach(a[order[i] + 1], a[order[i]], 7, -9, 1));
    RT_CHECK(!NGActorAttach(a[0], a[5], 0, 0, 0)); /* In a circle */
    RT_CHECK(!NGActorAttach(a[2], a[2], 0, 0, 0));
    RT_CHECK(NGActorAttach(a[0], parent, 0, 0, 1));
    rt_frames(2);
    for (u8 i = 0; i < 6; i++)
        CHECK_PLACE(a[i], 100 + 7 * i, 180 - 9 * i);
    NGActorMove(parent, FIX(11), FIX(-3));
    RT_CHECK_EQ(FIX_INT(NGActorGetX(a[5])), 111 + 35);
    rt_frames(2);
    CHECK_PLACE(a[5], 111 + 35, 177 - 45);
    RT_CHECK_EQ(NGActorGetZ(a[5]), 16);
    /* Mirrored twice, everything beyond the second is as it was */
    NGActorSetHFlip(parent, 1);
    NGActorSetHFlip(a[2], 1);
    rt_frames(2);
    s16 w = (s16)CHILD.width_pixels;
    CHECK_PLACE(a[1], 111 - 7 - w, 177 - 9);
    CHECK_PLACE(a[2], 111 - 14 - w, 177 - 18);
    /* a[3] without the parent's flip: left of a[2]'s right edge by 7 + w */
    CHECK_PLACE(a[3], 222 - (111 + 14 + w - 7 - w) - w, 177 - 27);

    rt_case("destroying one takes along what is attached to it");
    NGActorDestroy(a[2]);
    for (u8 i = 0; i < 6; i++)
        RT_CHECK_EQ(NGActorIsValid(a[i]), i < 2);
    NGActorDestroy(parent);
    RT_CHECK(!NGActorIsValid(a[0]) && !NGActorIsValid(a[1]));
    rt_frames(2);
    NGActorHandle again = NGActorCreate(&CHILD);
    RT_CHECK_EQ(NGActorGetParent(again), NG_ACTOR_INVALID);
}

static void test_bodies(void) {
    static NGPhysWorld world;
    rt_case("an actor on a physics body");
    start();
    NGPhysWorldInit(&world);
    NGBodyHandle body = NGPhysBodyCreateCircle(&world, FIX(50), FIX(60), FIX(8));
    NGPhysBodySetVel(body, FIX(2), FIX(1));
    NGActorSetAnchor(parent, NG_ANCHOR_CENTER);
    RT_CHECK(NGActorAttachBody(parent, body, 0, 4));
    NGActorAttach(child, parent, 0, 0, 1);
    rt_frames(2);
    CHECK_PLACE(parent, 50 - 32, 60 + 4 - 64);
    for (u8 i = 0; i < 10; i++) {
        NGPhysWorldUpdate(&world, 0, 0);
        rt_frames(1);
    }
    rt_frames(1);
    CHECK_PLACE(parent, 70 - 32, 70 + 4 - 64);
    CHECK_PLACE(child, 70, 74);

    NGPhysBodyDestroy(body);
    body = NGPhysBodyCreateCircle(&world, FIX(200), FIX(60), FIX(8)); /* in the same place */
    rt_frames(2);
    CHECK_PLACE(parent, 70 - 32, 70 + 4 - 64);
    RT_CHECK(!NGActorAttachBody(parent, 0, 0, 0));
    RT_CHECK(NGActorAttachBody(parent, body, 0, 0));
    NGPhysWorldReset(&world);
    rt_frames(2);
    CHECK_PLACE(parent, 70 - 32, 70 + 4 - 64);
}

static void test_cost(void) {
    static NGPhysWorld world;
    static NGBodyHandle bodies[20];
    NGActorHandle a[20];
    for (u8 kind = 0; kind < 3; kind++) {
        rt_case(kind == 0   ? "20 actors moved by the game"
                : kind == 1 ? "on bodies"
                            : "on an actor");
        start();
        NGPhysWorldInit(&world);
        for (u8 i = 0; i < 20; i++) {
            a[i] = NGActorCreate(&CHILD);
            NGActorAddToScene(a[i], FIX(i * 10), FIX(50), i);
            bodies[i] = NGPhysBodyCreateCircle(&world, FIX(i * 10), FIX(50), FIX(4));
            if (kind == 1)
                NGActorAttachBody(a[i], bodies[i], 0, 0);
            else if (kind == 2)
                NGActorAttach(a[i], parent, (s16)(i * 4), -50, 1);
        }
        rt_frames(4);
        NGEngineFrameStart();
        NGActorMove(parent, FIX(1), 0);
        for (u8 i = 0; i < 20; i++)
            bodies[i]->pos.x += FIX_ONE;
        RT_TIME("frame", 0, {
            if (kind == 0) {
                for (u8 i = 0; i < 20; i++)
                    NGActorSetPos(a[i], bodies[i]->pos.x, bodies[i]->pos.y);
            }
            NGEngineFrameEnd();
        });
        NGWaitVBlank();
        NGVramQFlush();
    }
}

int main(void) {
    NGEngineInit();
    test_place();
    test_state();
    test_bodies();
    test_cost();
    rt_done();
}
