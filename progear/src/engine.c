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
#include <ng_bios.h>
#include <ui.h>
#include <lighting.h>
#include <ng_interrupt.h>
#include <ng_copper.h>
#include <ng_vramq.h>
#include "sdk_internal.h"

static NGMenuHandle g_active_menu = 0;
static u8 g_paused = 0;
static u8 g_paused_timer_mode = 0;
static u8 g_frame_interval = 1;
static u32 g_last_frame_start = 0;

#if NG_DEBUG
static u32 g_reported_lag = 0;
#endif

void (*_ng_raster_update)(void);
void (*_ng_raster_clear)(void);
u8 _ng_raster_active;
void (*_ng_lit_first)(void);
void (*_ng_lit_rest)(void);
void (*_ng_lit_clear)(void);

// Weak default - games using progear_assets.py provide a strong definition that loads palette data
__attribute__((weak)) void NGPalInitAssets(void) {}

static u8 limit_or(u8 limit, u8 standard) {
    if (!limit)
        return standard;
    return (limit > NG_ENGINE_LIMIT) ? NG_ENGINE_LIMIT : limit;
}

void NGEngineInit(void) {
    static const NGEngineLimits standard = {0};
    NGEngineInitWith(&standard);
}

void NGEngineInitWith(const NGEngineLimits *limits) {
    NGArenaSystemRelease();
    _NGActorSystemReserve(limit_or(limits->actors, NG_ACTOR_MAX));
    _NGGraphicSystemReserve(limit_or(limits->graphics, NG_GRAPHIC_MAX));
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
    ng_system_io_late = 1;
    g_active_menu = 0;
    g_paused = 0;
    g_paused_timer_mode = 0;
    g_frame_interval = 1;
    g_last_frame_start = NGGetFrameCount();
#if NG_DEBUG
    g_reported_lag = ng_lag_count;
#endif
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

    /* Stop the game's own timer handlers and command lists: they would go on moving.
     * The effects of raster.c stand still by themselves. */
    if (!_ng_raster_active) {
        g_paused_timer_mode = NGTimerGetMode();
        if (g_paused_timer_mode) {
            NGTimerDisable();
        }
        if (NGCopperIsActive()) {
            NGCopperSetPaused(1);
        }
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
    } else if (g_paused_timer_mode) {
        NGTimerEnableMode(g_paused_timer_mode);
    }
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

/* VBlank starts at 0x1F0, and the count goes on at 0xF8 after 0x1FF */
u16 _NGEngineLine(void) {
    u16 line = (u16)(NGSystemGetRasterLine() & 0x1FF);
    return (u16)((line >= 0x1F0) ? line - 0x1F0 : line - 0xF8 + 16);
}

u16 _NGEngineLinesLeft(u16 line) {
    u16 left = (u16)(NG_FRAME_LINES - line);
    if (g_frame_interval > 1) {
        u16 vblanks = _NGEngineElapsedVBlanks();
        if (vblanks + 1 < g_frame_interval)
            left = (u16)(left + (u16)(g_frame_interval - 1 - vblanks) * NG_FRAME_LINES);
    }
    return left;
}

void NGEngineFrameStart(void) {
    wait_for_frame();
    _NGDebugFrameStart();
    NGWatchdogKick();

    // Upload during VBlank, before any game logic runs. Palettes go first:
    // writing them while the picture is drawn shows as dots on the screen.
    NGPalFlushVBlank();
    _NGLightingCapture();
    NGVramQFlush();
    _NGDebugUploaded();
    NGBiosSystemIO(); /* Coins and start buttons can wait until after the uploads */
#if NG_DEBUG
    if (ng_lag_count != g_reported_lag) {
        g_reported_lag = ng_lag_count;
        NG_LOG_ONCE("frame %lu came late. NGDebugDrawHUD() and NGDebugDrawProfile() show why",
                    NGGetFrameCount());
    }
#endif
    if (g_active_menu && NGMenuNeedsDraw(g_active_menu)) {
        NGMenuDraw(g_active_menu);
    }

    NGArenaReset(&ng_arena_frame);
    NGInputUpdate();
}

void NGEngineFrameEnd(void) {
    _NGDebugEngineStart();

    // Advance the simulation and queue what changed on screen
    NGSceneUpdate();
    if (_ng_lit_first)
        _ng_lit_first();
    NGLightingUpdate();
    NGVramQReserve(_NGLightingVBlankCost());
    NGGraphicSystemDraw();
    if (_ng_raster_update)
        _ng_raster_update();
    NGAudioFrame();

    _NGDebugFrameEnd();

    // In the time that is left
    if (_ng_lit_rest)
        _ng_lit_rest();
}

void NGEngineSetActiveMenu(NGMenuHandle menu) {
    g_active_menu = menu;
}

NGMenuHandle NGEngineGetActiveMenu(void) {
    return g_active_menu;
}
