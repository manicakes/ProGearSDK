/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* Game logic on top of actors: hitboxes, entity pools, screens */

#include "../rt.h"

/* The bullet's hit box is [4, 5, 8, 6] in a picture of 16x16 */
static void test_boxes(void) {
    rt_case("hitboxes follow anchor, flip and scale");
    NGActorHandle a = NGActorCreate(&NGVisualAsset_bullet);
    NGActorAddToScene(a, FIX(100), FIX(100), 10);
    NGRect r;
    RT_CHECK(NGActorGetBox(a, NG_BOX_HIT, 0, &r));
    RT_CHECK_EQ(r.x, 104);
    RT_CHECK_EQ(r.y, 105);

    NGActorSetScale(a, 128, 128);
    RT_CHECK(NGActorGetBox(a, NG_BOX_HIT, 0, &r));
    RT_CHECK_EQ(r.x, 102);
    RT_CHECK_EQ(r.y, 102);
    RT_CHECK_EQ(r.w, 4);
    RT_CHECK_EQ(r.h, 3);

    NGActorSetAnchor(a, NG_ANCHOR_BOTTOM);
    NGActorSetPos(a, FIX(100), FIX(100));
    NGActorSetVFlip(a, 1);
    RT_CHECK(NGActorGetBox(a, NG_BOX_HIT, 0, &r));
    RT_CHECK_EQ(r.x, 98); /* The scaled picture is 96..104, 92..100 */
    RT_CHECK_EQ(r.y, 94);

    /* A small enemy is hit only where it is */
    NGActorHandle big = NGActorCreate(&NGVisualAsset_fighter);
    NGActorSetAnchor(big, NG_ANCHOR_BOTTOM);
    NGActorAddToScene(big, FIX(100), FIX(200), 10);
    NGActorSetAnchor(a, NG_ANCHOR_TOP_LEFT);
    NGActorSetScale(a, 256, 256);
    NGActorSetPos(a, FIX(92), FIX(100));
    RT_CHECK(NGActorOverlap(a, NG_BOX_HIT, big, NG_BOX_HURT, NULL));
    NGActorSetScale(big, 128, 128);
    RT_CHECK(!NGActorOverlap(a, NG_BOX_HIT, big, NG_BOX_HURT, NULL));
    NGActorSetPos(a, FIX(92), FIX(170));
    RT_CHECK(NGActorOverlap(a, NG_BOX_HIT, big, NG_BOX_HURT, NULL));
    rt_reset();
}

typedef struct {
    NGActorHandle actor;
    u16 value;
} Entity;

static void test_pool(void) {
    rt_case("a pool that does not get everything says so and works");
    static NGPool pools[4];
    NGPoolConfig cfg = {
        .arena = &ng_arena_state,
        .stride = sizeof(Entity),
        .capacity = 48,
        .asset = &NGVisualAsset_bullet,
    };
    u8 ok = 1, i = 0;
    while (ok && i < 4)
        ok = NGPoolInit(&pools[i++], &cfg);
    NGPool *last = &pools[i - 1];
    RT_CHECK_EQ(ok, 0);
    RT_CHECK_EQ((i - 1) * 48 + NGPoolCapacity(last), NG_ACTOR_MAX);
    u8 got = 0;
    while (NGPoolSpawn(last))
        got++;
    RT_CHECK_EQ(got, NGPoolCapacity(last));

    static u32 memory[8];
    NGArena small;
    NGArenaInit(&small, memory, sizeof(memory));
    NGPool none;
    cfg.arena = &small;
    cfg.asset = NULL;
    RT_CHECK(!NGPoolInit(&none, &cfg));
    RT_CHECK(NGPoolSpawn(&none) == NULL);
    rt_reset();
}

static u8 go_to, inits, game_vblanks, screen_vblanks, timers;
static NGPhysWorldHandle world;

static void game_vblank(void) {
    game_vblanks++;
}
static void screen_vblank(void) {
    screen_vblanks++;
}
static void screen_timer(void) {
    timers++;
}

static void one_init(void) {
    inits++;
    world = NGPhysWorldCreate();
    NGInterruptSetVBlankHandler(screen_vblank);
    NGInterruptSetTimerHandler(screen_timer);
    NGTimerEnable();
    NGTimerSetReload(40000);
}
static u8 one_update(void) {
    return go_to;
}
static void still_init(void) {
    inits++;
}

static void test_screens(void) {
    rt_case("a screen takes its handlers and its physics world along");
    NGScreenRegister(1, "one", one_init, one_update, NULL);
    NGScreenRegister(2, "still", still_init, NULL, NULL);
    NGScreenRegister(3, "broken", NULL, one_update, NULL);
    RT_CHECK_EQ(NGScreenCount(), 2);

    NGInterruptSetVBlankHandler(game_vblank);
    NGScreenStart(1);
    RT_CHECK(world != NULL);
    NGWaitVBlank();
    NGScreenUpdate();
    NGWaitVBlank();
    RT_CHECK_EQ(screen_vblanks, 2);
    RT_CHECK(timers > 0);

    go_to = 1; /* The same screen: nothing happens */
    NGScreenUpdate();
    RT_CHECK_EQ(inits, 1);

    go_to = 3; /* Not registered: stay */
    NGScreenUpdate();
    RT_CHECK_EQ(NGScreenGetCurrent(), 1);

    go_to = 2;
    NGScreenUpdate();
    RT_CHECK_EQ(NGScreenGetCurrent(), 2);
    RT_CHECK_EQ(inits, 2);
    game_vblanks = screen_vblanks = timers = 0;
    NGScreenUpdate(); /* Has no update function */
    NGWaitVBlank();
    NGWaitVBlank();
    RT_CHECK_EQ(screen_vblanks, 0);
    RT_CHECK_EQ(timers, 0);
    RT_CHECK_EQ(game_vblanks, 2);
    RT_CHECK(NGPhysWorldCreate() != NULL);
    NGInterruptSetVBlankHandler(NULL);
}

int main(void) {
    NGEngineInit();
    test_boxes();
    test_pool();
    test_screens();
    rt_done();
}
