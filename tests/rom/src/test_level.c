/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* Levels that have the same palettes for different colors, checked in palette RAM */

#include "rt.h"

static u8 shows(u8 palette, const NGColor colors[NG_PAL_SIZE]) {
    for (u8 i = 0; i < NG_PAL_SIZE; i++) {
        if (*NGPalGetColorPtr(palette, i) != colors[i])
            return 0;
    }
    return 1;
}

static void test_load(void) {
    rt_case("the first level is there from the start");
    RT_CHECK_EQ(NGLevelGetCurrent(), NGLEVEL_COAST);
    RT_CHECK_EQ(NGPAL_VISTA_P1, NGPAL_CITY_P0);
    RT_CHECK(shows(NGPAL_VISTA_P0, NGPal_vista_p0));
    RT_CHECK(shows(NGPAL_VISTA_P7, NGPal_vista_p7));
    RT_CHECK(shows(NGPAL_FIGHTER, NGPal_fighter));

    rt_case("another one brings its colors, and leaves what is not its own");
    u8 mine = NGPalAlloc(1);
    NGPalCopy(mine, NGPAL_BALL_RED);
    NGPalSetColor(NGPAL_FIGHTER, 3, NG_COLOR_CYAN);
    NGLevelLoad(NGLEVEL_TOWN);
    RT_CHECK_EQ(NGLevelGetCurrent(), NGLEVEL_TOWN);
    RT_CHECK(shows(NGPAL_CITY_P0, NGPal_city_p0));
    RT_CHECK(shows(NGPAL_CITY_P5, NGPal_city_p5));
    RT_CHECK(shows(NGPAL_WALKER, NGPal_walker));
    RT_CHECK(shows(mine, NGPal_ball_red));
    RT_CHECK_EQ(NGPalGetColor(NGPAL_FIGHTER, 3), NG_COLOR_CYAN);
    NGPalSet(NGPAL_FIGHTER, NGPal_fighter);

    rt_case("no level has what NGPalAlloc() returns");
    u8 all = NGPalFreeCount();
    NGLevelLoad(NGLEVEL_EMPTY);
    RT_CHECK_EQ(NGPalFreeCount(), all);
    for (u8 p = NGPalAlloc(1); p; p = NGPalAlloc(1)) {
        RT_CHECK(p > NGPAL_VISTA_P7 && p > NGPAL_CITY_P5 && p > NGPAL_WALKER);
        NGPalSet(p, NGPal_ball_red);
    }
    NGLevelLoad(NGLEVEL_COAST);
    RT_CHECK(shows(mine, NGPal_ball_red));
    RT_CHECK(shows(NGPAL_VISTA_P0, NGPal_vista_p0));

    rt_case("loading it again undoes what the game changed");
    NGPalClear(NGPAL_VISTA_P1);
    NGLevelLoad(NGLEVEL_COAST);
    RT_CHECK(shows(NGPAL_VISTA_P1, NGPal_vista_p1));
    NGLevelLoad(NGLEVEL_COUNT);
    RT_CHECK_EQ(NGLevelGetCurrent(), NGLEVEL_COAST);
}

static void test_scene(u8 ahead) {
    rt_case("the colors arrive with the sprites, though lighting keeps a copy of the old ones");
    NGLevelLoad(NGLEVEL_COAST);
    NGParallaxHandle view = NGParallaxCreate(&NGVisualAsset_vista, 320, 224, FIX(1), FIX(1));
    NGParallaxAddToScene(view, 0, 0, 1);
    rt_frames(4);
    RT_CHECK(shows(NGPAL_VISTA_P0, NGPal_vista_p0));

    NGSceneReset();
    NGLevelLoad(NGLEVEL_TOWN);
    view = NGParallaxCreate(&NGVisualAsset_city, 320, 224, FIX(1), FIX(1));
    NGParallaxAddToScene(view, 0, 0, 1);
    rt_frames((u16)(1 + ahead));
    NGEngineFrameStart();
    RT_CHECK(shows(NGPAL_CITY_P0, NGPal_city_p0));
    RT_CHECK(shows(NGPAL_CITY_P3, NGPal_city_p3));
    NGEngineFrameEnd();
    rt_frames(4);
    RT_CHECK(shows(NGPAL_CITY_P0, NGPal_city_p0));
    RT_CHECK(shows(NGPAL_CITY_P5, NGPal_city_p5));

    rt_case("a pre-baked preset changes the colors of the level that is loaded");
    NGLightingLayerHandle night = NGLightingPushPreset(NG_LIGHTING_PREBAKED_NIGHT, 0);
    rt_frames(4);
    RT_CHECK(!shows(NGPAL_CITY_P0, NGPal_city_p0));
    NGColor at_night[NG_PAL_SIZE];
    for (u8 i = 0; i < NG_PAL_SIZE; i++)
        at_night[i] = *NGPalGetColorPtr(NGPAL_CITY_P0, i);

    NGSceneReset();
    NGLevelLoad(NGLEVEL_COAST);
    view = NGParallaxCreate(&NGVisualAsset_vista, 320, 224, FIX(1), FIX(1));
    NGParallaxAddToScene(view, 0, 0, 1);
    rt_frames(4);
    RT_CHECK(!shows(NGPAL_VISTA_P0, NGPal_vista_p0));
    RT_CHECK(!shows(NGPAL_VISTA_P0, at_night));

    NGSceneReset();
    NGLevelLoad(NGLEVEL_TOWN);
    view = NGParallaxCreate(&NGVisualAsset_city, 320, 224, FIX(1), FIX(1));
    NGParallaxAddToScene(view, 0, 0, 1);
    rt_frames(4);
    RT_CHECK(shows(NGPAL_CITY_P0, at_night));
    NGLightingPopPreset(night, 0);
    rt_frames((u16)(2 + ahead));
    RT_CHECK(shows(NGPAL_CITY_P0, NGPal_city_p0));
    rt_reset();
}

int main(void) {
    NGEngineInit();
    test_load();
    NGEngineInit();
    test_scene(0);

    static const NGEngineLimits ahead = {.frames_ahead = 1};
    NGEngineInitWith(&ahead);
    rt_case("one frame ahead");
    test_scene(1);

    rt_case("a game without lighting");
    u32 room = NGArenaSystemTotalFree();
    static const NGEngineLimits no_lighting = {.frames_ahead = 1, .no_lighting = 1};
    NGEngineInitWith(&no_lighting);
    RT_CHECK(NGArenaSystemTotalFree() >= room + 3000);
    RT_CHECK_EQ(NGLightingPush(NG_LIGHTING_PRIORITY_AMBIENT), NG_LIGHTING_INVALID);
    RT_CHECK_EQ(NGLightingPushPreset(0, 0), NG_LIGHTING_INVALID);
    NGLevelLoad(NGLEVEL_TOWN);
    rt_frames(3);
    RT_CHECK(shows(NGPAL_CITY_P0, NGPal_city_p0));
    rt_done();
}
