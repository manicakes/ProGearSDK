/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/*
 * The asset tool gives each palette a number that is free in all of its levels, and packs that into
 * the tiles. So loading a level is nothing more than writing its palettes. Their numbers stay
 * reserved in every level: what a game got from NGPalAlloc() must not suddenly belong to the
 * next one.
 */

#include <level.h>
#include <ng_hardware.h>
#include <ng_palette.h>

#include "sdk_internal.h"

/* The last line of VBlank where there is time for one more */
#define LAST_LINE 38

static const NGLevel *g_levels;
static u8 g_level_count;
static u8 g_level;

void _NGLevelInit(const NGLevelPalette *palettes, u16 palette_count, const NGLevel *levels,
                  u8 level_count) {
    g_levels = levels;
    g_level_count = level_count;
    g_level = 0;
    for (; palette_count > 0; palette_count--, palettes++)
        NGPalSet(palettes->palette, palettes->colors);
    if (level_count) {
        for (u16 i = 0; i < levels->palette_count; i++)
            NGPalSet(levels->palettes[i].palette, levels->palettes[i].colors);
    }
}

void NGLevelLoad(u8 level) {
    if (level >= g_level_count) {
        NG_LOG("no level %d: there are %d in assets.yaml", level, g_level_count);
        return;
    }
    g_level = level;
    const NGLevelPalette *p = g_levels[level].palettes;
    for (u16 left = g_levels[level].palette_count; left > 0; left--, p++) {
        while (_NGEngineLine() > LAST_LINE)
            NGWatchdogKick();
        NGPalSet(p->palette, p->colors);
    }
    _NGLightingLevelChanged();
}

u8 NGLevelGetCurrent(void) {
    return g_level;
}

#if NG_DEBUG
void _NGLevelCheck(const char *name, const u8 *levels) {
    if (!levels)
        return;
    for (; *levels != NG_LEVEL_END; levels++) {
        if (*levels == g_level)
            return;
    }
    NG_LOG("%s is not in the level %s, so its colors are not loaded: see NGLevelLoad()", name,
           g_levels[g_level].name);
}
#endif
