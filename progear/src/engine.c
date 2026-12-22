/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#include <engine.h>
#include <ng_hardware.h>
#include <ng_arena.h>
#include <ng_palette.h>
#include <ng_fix.h>
#include <scene.h>
#include <camera.h>
#include <ng_input.h>
#include <ng_audio.h>
#include <ui.h>
#include <lighting.h>
#include <ng_interrupt.h>
#include <ng_copper.h>
#include "sdk_internal.h"

static NGMenuHandle g_active_menu = 0;
static u8 g_paused = 0;
static u8 g_paused_timer_was_enabled = 0;
static u8 g_frame_interval = 1;
static u32 g_last_frame_start = 0;

// Weak default - games using progear_assets.py provide a strong definition that loads palette data
__attribute__((weak)) void NGPalInitAssets(void) {}

void NGEngineInit(void) {
    NGArenaSystemInit();
    NGPalInitDefault();
    NGTextSetFont(768); // Use game font at tile 768+ (BIOS uses 0-767)
    NGFixClearAll();
    NGSceneInit();
    NGCameraInit();
    NGInputInit();
    NGAudioInit();
    NGLightingInit();
    NGPalInitAssets();
    NGPalSetBackdrop(NG_COLOR_BLACK);
    g_active_menu = 0;
    g_paused = 0;
    g_paused_timer_was_enabled = 0;
    g_frame_interval = 1;
    g_last_frame_start = NGGetFrameCount();
}

void NGEngineSetFrameInterval(u8 vblanks) {
    g_frame_interval = vblanks ? vblanks : 1;
}

u8 NGEngineGetFrameInterval(void) {
    return g_frame_interval;
}

void NGEnginePause(void) {
    if (g_paused)
        return;
    g_paused = 1;

    /* Stop raster effects. Their handlers reprogram VRAMADDR/VRAMMOD, so
     * leaving them armed would corrupt the menu's fix-layer and sprite writes
     * as well as keeping the effect animating. */
    g_paused_timer_was_enabled = NGTimerIsEnabled();
    if (g_paused_timer_was_enabled) {
        NGTimerDisable();
    }
    if (NGCopperIsActive()) {
        NGCopperSetPaused(1);
    }

    _NGGraphicApplyPause(1);
}

void NGEngineResume(void) {
    if (!g_paused)
        return;
    g_paused = 0;

    _NGGraphicApplyPause(0);

    if (NGCopperIsActive()) {
        NGCopperSetPaused(0);
    } else if (g_paused_timer_was_enabled) {
        NGTimerEnable();
    }
    g_paused_timer_was_enabled = 0;
}

u8 NGEngineIsPaused(void) {
    return g_paused;
}

/**
 * Wait until frame_interval VBlanks have passed since the previous frame began.
 *
 * With an interval above 1 the VBlanks in between are expected, so they are
 * taken off the flag before NGWaitVBlank() would count them as lag.
 */
static void wait_for_frame(void) {
    if (g_frame_interval > 1) {
        u32 last_wait = g_last_frame_start + g_frame_interval - 1;
        while ((s32)(NGGetFrameCount() - last_wait) < 0)
            NGWatchdogKick();
        if (NGGetFrameCount() == last_wait)
            ng_vblank_flag = 0;
    }
    NGWaitVBlank();
    g_last_frame_start = NGGetFrameCount();
}

u16 _NGEngineElapsedVBlanks(void) {
    return (u16)(NGGetFrameCount() - g_last_frame_start);
}

void NGEngineFrameStart(void) {
    wait_for_frame();
    _NGDebugFrameStart();
    NGWatchdogKick();

    // VBlank is the only safe window to touch VRAM or Palette RAM: the LSPC
    // is not scanning sprite, fix-layer, or palette memory. Commit queued
    // palettes, UI, and sprites now, before any game logic runs.
    NGPalFlushVBlank();
    if (g_active_menu && NGMenuNeedsDraw(g_active_menu)) {
        NGMenuDraw(g_active_menu);
    }
    NGSceneDraw();

    NGArenaReset(&ng_arena_frame);
    NGInputUpdate();
}

void NGEngineFrameEnd(void) {
    // Advance the simulation and fold the result into the scene graphics. This
    // is all computation - the sprite VRAM commit happens at the next
    // NGEngineFrameStart() during VBlank, trading one frame of latency for
    // tear-free output.
    NGLightingUpdate();
    NGSceneUpdate();

    _NGDebugFrameEnd();
}

void NGEngineSetActiveMenu(NGMenuHandle menu) {
    g_active_menu = menu;
}

NGMenuHandle NGEngineGetActiveMenu(void) {
    return g_active_menu;
}
