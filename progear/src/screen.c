/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#include <screen.h>
#include <scene.h>
#include <camera.h>
#include <debug.h>
#include <engine.h>
#include <lighting.h>
#include <ng_arena.h>
#include <ng_color.h>
#include <ng_copper.h>
#include <ng_fix.h>
#include <ng_interrupt.h>
#include <ng_palette.h>

#include "sdk_internal.h"

typedef struct {
    const char *name;
    NGScreenInitFn init;
    NGScreenUpdateFn update;
    NGScreenCleanupFn cleanup;
} NGScreenEntry;

static NGScreenEntry g_screens[NG_SCREEN_MAX];
static u8 g_current = NG_SCREEN_ID_NONE;
static u8 g_auto_cleanup = 1;

/* Interrupt handlers that the game set before its first screen: they stay */
static NGInterruptHandler g_game_vblank;
static NGInterruptHandler g_game_timer;
static u8 g_game_timer_mode;

/* Registration order for listing screens */
static u8 g_order[NG_SCREEN_MAX];
static u8 g_count;

void NGScreenRegister(u8 id, const char *name, NGScreenInitFn init, NGScreenUpdateFn update,
                      NGScreenCleanupFn cleanup) {
    if (id == NG_SCREEN_ID_NONE || id >= NG_SCREEN_MAX) {
        return;
    }

    if (!init) {
        return;
    }
    if (!g_screens[id].init && g_count < NG_SCREEN_MAX) {
        g_order[g_count++] = id;
    }

    g_screens[id].name = name;
    g_screens[id].init = init;
    g_screens[id].update = update;
    g_screens[id].cleanup = cleanup;
}

const char *NGScreenGetName(u8 id) {
    if (id == NG_SCREEN_ID_NONE || id >= NG_SCREEN_MAX) {
        return 0;
    }
    return g_screens[id].name;
}

u8 NGScreenCount(void) {
    return g_count;
}

u8 NGScreenIdAt(u8 index) {
    return (index < g_count) ? g_order[index] : NG_SCREEN_ID_NONE;
}

void NGScreenSetAutoCleanup(u8 enabled) {
    g_auto_cleanup = enabled ? 1 : 0;
}

void NGScreenStart(u8 id) {
    if (id == NG_SCREEN_ID_NONE || id >= NG_SCREEN_MAX || !g_screens[id].init) {
        return;
    }
    g_game_vblank = NGInterruptGetVBlankHandler();
    g_game_timer = NGInterruptGetTimerHandler();
    g_game_timer_mode = NGTimerGetMode();
    g_current = id;
    g_screens[id].init();
}

/* Before the rest of the clean-up, because handlers use what it clears */
static void restore_handlers(void) {
    NGCopperDisable();
    NGInterruptSetVBlankHandler(g_game_vblank);
    if (NGInterruptGetTimerHandler() != g_game_timer || NGTimerGetMode() != g_game_timer_mode) {
        NGTimerDisable();
        NGInterruptSetTimerHandler(g_game_timer);
        if (g_game_timer_mode) {
            NGTimerEnableMode(g_game_timer_mode);
        }
    }
}

void NGScreenUpdate(void) {
    if (g_current == NG_SCREEN_ID_NONE || !g_screens[g_current].update) {
        return;
    }

    u8 next = g_screens[g_current].update();
    if (next == NG_SCREEN_ID_NONE || next == g_current) {
        return;
    }
    if (next >= NG_SCREEN_MAX || !g_screens[next].init) {
        return;
    }

    if (g_screens[g_current].cleanup) {
        g_screens[g_current].cleanup();
    }

    if (g_auto_cleanup) {
        NGEngineResume();
        restore_handlers();
        if (_NGPhysReset) {
            _NGPhysReset();
        }
        NGEngineSetActiveMenu(0);
        NGDebugClearBoxes();
        NGDebugSetEnabled(0);
        NGLightingReset();
        NGPalSetBank(0);
        NGPalSetShadow(0);
        NGPalSetBackdrop(NG_COLOR_BLACK);
        NGSceneReset();
        NGCameraInit();
        NGFixClearAll();
        NGPalQueueClear();
    }

    NGArenaReset(&ng_arena_state);

    g_current = next;
    g_screens[g_current].init();
}

u8 NGScreenGetCurrent(void) {
    return g_current;
}
