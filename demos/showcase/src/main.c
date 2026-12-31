/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#include <engine.h>
#include <screen.h>
#include <progear_assets.h>

#include "demo_ids.h"
#include "ball/ball_demo.h"
#include "scroll/scroll_demo.h"
#include "blank_scene/blank_scene.h"
#include "tilemap_demo/tilemap_demo.h"
#include "mvs_demo/mvs_demo.h"
#include "raster_demo/raster_demo.h"
#include "brawler/brawler.h"
#include "copper_demo/copper_demo.h"
#include "dynlight_demo/dynlight_demo.h"
#include "rig_demo/rig_demo.h"
#include "scaler3d_demo/scaler3d_demo.h"
#include "beatsync_demo/beatsync_demo.h"
#include "hud_demo/hud_demo.h"
#include "transition_demo/transition_demo.h"

int main(void) {
    NGEngineInit();

    NGScreenRegister(DEMO_ID_BALL, "Ball Demo", BallDemoInit, BallDemoUpdate, BallDemoCleanup);
    NGScreenRegister(DEMO_ID_SCROLL, "Scroll Demo", ScrollDemoInit, ScrollDemoUpdate,
                     ScrollDemoCleanup);
    NGScreenRegister(DEMO_ID_BLANK_SCENE, "Blank Scene", BlankSceneInit, BlankSceneUpdate,
                     BlankSceneCleanup);
    NGScreenRegister(DEMO_ID_TILEMAP, "Tilemap Demo", TilemapDemoInit, TilemapDemoUpdate,
                     TilemapDemoCleanup);
    NGScreenRegister(DEMO_ID_MVS, "MVS Features", MVSDemoInit, MVSDemoUpdate, MVSDemoCleanup);
    NGScreenRegister(DEMO_ID_RASTER, "Raster Effects", RasterDemoInit, RasterDemoUpdate,
                     RasterDemoCleanup);
    NGScreenRegister(DEMO_ID_BRAWLER, "Brawler", BrawlerInit, BrawlerUpdate, BrawlerCleanup);
    NGScreenRegister(DEMO_ID_COPPER, "Copper 3D Road", CopperDemoInit, CopperDemoUpdate,
                     CopperDemoCleanup);
    NGScreenRegister(DEMO_ID_DYNLIGHT, "Dynamic Lighting", DynLightDemoInit, DynLightDemoUpdate,
                     DynLightDemoCleanup);
    NGScreenRegister(DEMO_ID_RIG, "Skeletal Boss", RigDemoInit, RigDemoUpdate, RigDemoCleanup);
    NGScreenRegister(DEMO_ID_SCALER3D, "Super-Scaler 3D", Scaler3DDemoInit, Scaler3DDemoUpdate,
                     Scaler3DDemoCleanup);
    NGScreenRegister(DEMO_ID_BEATSYNC, "Beat Visualizer", BeatSyncDemoInit, BeatSyncDemoUpdate,
                     BeatSyncDemoCleanup);
    NGScreenRegister(DEMO_ID_HUD, "HUD and Text", HudDemoInit, HudDemoUpdate, HudDemoCleanup);
    NGScreenRegister(DEMO_ID_TRANSITIONS, "Transitions", TransitionDemoInit, TransitionDemoUpdate,
                     TransitionDemoCleanup);

    NGScreenStart(DEMO_ID_BALL);

    for (;;) {
        NGEngineFrameStart();
        NGScreenUpdate();
        NGEngineFrameEnd();
    }
}
