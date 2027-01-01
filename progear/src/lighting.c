/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/*
 * The palettes that the scene uses are shadowed (see ng_palette.h): the shadow
 * holds the colors that the game or a dynamic light sets. Once per frame the
 * ones that changed are shown: a pre-baked preset replaces the colors, then the
 * layers adjust them. So effects can come and go in any order and never add up
 * from frame to frame.
 */

#include <lighting.h>
#include <ng_palette.h>
#include <ng_color.h>

#include "sdk_internal.h"

/* Palettes to show per frame during a fade, the others follow in the next */
#define FADE_BATCH 16

/* Palettes to read from palette RAM in one VBlank */
#define CAPTURE_BATCH 16

/* Time to read or write one in VBlank, in words of the VRAM queue */

/* Values of NGPalShadow.changed */
#define CHANGED_NOW   1
#define CHANGED_FADED 2 /* may wait for its turn */

typedef struct {
    u8 active;
    u8 gen;
    u8 priority;
    s8 tint_r;
    s8 tint_g;
    s8 tint_b;
    fixed brightness;
    fixed saturation;
    u16 duration;
    NGLightingBlendMode blend_mode;

    /* Fades of brightness and tint run independently */
    u16 fade_brightness_frames;
    u16 fade_tint_frames;
    fixed fade_brightness_target;
    fixed fade_brightness_step;
    s8 fade_tint_target_r;
    s8 fade_tint_target_g;
    s8 fade_tint_target_b;
    s16 fade_tint_current_r; /* 8.8 */
    s16 fade_tint_current_g;
    s16 fade_tint_current_b;
    s16 fade_tint_step_r;
    s16 fade_tint_step_g;
    s16 fade_tint_step_b;
} LightingLayer;

/* What the layers do to a color, in this order */
typedef struct {
    u16 saturation; /* 8.8 */
    u16 brightness; /* 8.8 */
    s8 r, g, b;
} Transform;

/*
 * New color for each value of the old one's channels. The value is not used as
 * an index, that would take too long: these are laid out so that its bits only
 * have to be masked and rotated to get the offset in bytes. For a color
 * 0rgb RRRR GGGG BBBB (r, g and b are the lowest bits of the channels):
 *   red   0000 0000 r00R RRR0
 *   green 0000 0000 GGGG g000, + 4
 *   blue  0000 000B BBB0 00b0, green fits in between
 */
typedef struct {
    u16 red[80];
    u16 green_blue[242];
} ColorTables;

static struct {
    LightingLayer layers[NG_LIGHTING_MAX_LAYERS];
    u8 dirty;       /* The layers changed: CHANGED_NOW or CHANGED_FADED */
    u8 initialized; /* And the tables are there */

    u8 excluded[NG_PAL_COUNT / 8]; /* Bit per palette that lighting leaves alone */
    u8 wanted[NG_PAL_COUNT / 8];   /* Bit per palette to shadow in the next VBlank */
    u8 wanted_count;

    /* Palettes in use. The first three belong together by index. */
    NGPalShadow *shadows;  /* NULL if the game wants no lighting, like the other tables */
    const NGColor **baked; /* From the preset, or NULL */
    u8 count;
    u8 next;    /* First one to show, so that all get their turn */
    u8 waiting; /* There is no room for some of the new palettes */

    Transform transform;
    u8 neutral;
    ColorTables *tables;

    NGLightingLayerHandle preset_handle; /* NG_LIGHTING_INVALID = none */
    u8 preset_gen;
    u8 preset_id;
    u8 preset_fading; /* 1 in, 2 out */
    u8 preset_steps;
    u8 preset_step;
    u8 preset_again; /* Palettes joined that need the current step */
    u16 preset_frames;
    u8 layer_count;
    fixed preset_position; /* In steps */
    fixed preset_speed;
} g_lighting;

void _NGLightingSystemReserve(u8 wanted) {
    g_lighting.shadows = NULL;
    if (!wanted)
        return;
    g_lighting.baked = NGArenaSystemReserve(NG_LIGHTING_MAX_PALETTES * sizeof(g_lighting.baked[0]));
    g_lighting.tables = NGArenaSystemReserve(sizeof(ColorTables));
    if (g_lighting.baked && g_lighting.tables)
        g_lighting.shadows = NGArenaSystemReserve(NG_LIGHTING_MAX_PALETTES * sizeof(NGPalShadow));
}

u8 _ng_lighting_version;
u8 _ng_lighting_new; /* There are bits in the mask below */
u8 _ng_lighting_new_palettes[NG_PAL_COUNT / 8];

static NGLightingApplyStepFn g_preset_apply = 0;
static NGLightingGetInfoFn g_preset_info = 0;

/* Weak default - games with lighting_presets in assets.yaml provide a strong definition */
__attribute__((weak)) void NGLightingInitPresets(void) {}

static inline u8 has_bit(const u8 *mask, u8 palette) {
    return (mask[palette >> 3] & (1 << (palette & 7))) ? 1 : 0;
}

/* ---- Palettes in use ---- */

static void change_all(u8 how) {
    if (g_lighting.count)
        ng_pal_shadow_changed = 1;
    NGPalShadow *shadow = g_lighting.shadows;
    for (u8 i = g_lighting.count; i > 0; i--, shadow++) {
        if (shadow->changed != CHANGED_NOW)
            shadow->changed = how;
    }
}

static void add_shadow(u8 palette) {
    _NGPalShadow(palette, g_lighting.count);
    g_lighting.baked[g_lighting.count] = NULL;
    g_lighting.count++;
    if (g_lighting.preset_handle != NG_LIGHTING_INVALID)
        g_lighting.preset_again = 1;
}

static void remove_shadow(u8 index) {
    _NGPalUnshadow(g_lighting.shadows[index].palette);
    u8 last = --g_lighting.count;
    if (index != last) {
        g_lighting.shadows[index] = g_lighting.shadows[last];
        g_lighting.baked[index] = g_lighting.baked[last];
        ng_pal_where[g_lighting.shadows[index].palette] = (u8)(NG_PAL_SHADOWED + index);
        g_lighting.shadows[index].changed = CHANGED_NOW; /* the queue may point to the old place */
        ng_pal_shadow_changed = 1;
    }
}

static void want_palette(u8 palette) {
    if (!has_bit(g_lighting.wanted, palette)) {
        _NGPaletteMaskSet(g_lighting.wanted, palette);
        g_lighting.wanted_count++;
    }
}

static u8 is_lit(void) {
    return (!g_lighting.neutral || g_lighting.preset_handle != NG_LIGHTING_INVALID) ? 1 : 0;
}

static u8 is_full(void) {
    return (g_lighting.count + g_lighting.wanted_count >= NG_LIGHTING_MAX_PALETTES) ? 1 : 0;
}

/* Forget the palettes that no graphic uses any more. Looks at all tiles of the scene */
static void make_room(u8 used[NG_PAL_COUNT / 8]) {
    for (u8 i = 0; i < NG_PAL_COUNT / 8; i++)
        used[i] = 0;
    _NGGraphicCollectPalettes(used);
    for (u8 i = g_lighting.count; i-- > 0;) {
        if (!g_lighting.baked[i] && !has_bit(used, g_lighting.shadows[i].palette))
            remove_shadow(i);
    }
}

/* Look after the palettes that came into use. When there are too many, the others stay in the
 * mask until some light needs them: most games with that many palettes use none. */
static void take_new_palettes(void) {
    u8 used[NG_PAL_COUNT / 8];
    u8 room_made = 0;
    _ng_lighting_new = 0;
    g_lighting.waiting = 0;
    for (u8 byte = 0; byte < NG_PAL_COUNT / 8; byte++) {
        u8 bits = _ng_lighting_new_palettes[byte];
        if (!bits)
            continue;
        _ng_lighting_new_palettes[byte] = 0;
        u8 bit = 1;
        for (u8 palette = (u8)(byte << 3); bit <= bits && bit; bit = (u8)(bit << 1), palette++) {
            if (!(bits & bit) || palette == 0 || _NGPalIsShadowed(palette) ||
                has_bit(g_lighting.excluded, palette))
                continue;

            if (is_full() && !is_lit()) {
                _ng_lighting_new_palettes[byte] = (u8)(bits & (u8)-bit);
                g_lighting.waiting = 1;
                return;
            }
            if (is_full() && !room_made) {
                make_room(used);
                room_made = 1;
            }
            if (is_full() || (room_made && !has_bit(used, palette)))
                continue;

            /* Reading palette RAM now shows as a few dots, which is still better
             * than something bright appearing in the dark for a frame. */
            if (is_lit() || _NGPalIsQueued(palette))
                add_shadow(palette);
            else
                want_palette(palette);
        }
    }
}

void _NGLightingCapture(void) {
    if (g_lighting.wanted_count == 0)
        return;
    u8 left = CAPTURE_BATCH;
    for (u8 byte = 0; byte < NG_PAL_COUNT / 8; byte++) {
        for (u8 bit = 0; g_lighting.wanted[byte] && bit < 8; bit++) {
            u8 mask = (u8)(1 << bit);
            if (!(g_lighting.wanted[byte] & mask))
                continue;
            if (left-- == 0)
                return;
            u8 palette = (u8)((byte << 3) + bit);
            g_lighting.wanted[byte] &= (u8)~mask;
            g_lighting.wanted_count--;
            if (!_NGPalIsShadowed(palette) && !has_bit(g_lighting.excluded, palette) &&
                g_lighting.count < NG_LIGHTING_MAX_PALETTES)
                add_shadow(palette);
        }
    }
}

u16 _NGLightingVBlankCost(void) {
    u8 reads = g_lighting.wanted_count;
    if (reads > CAPTURE_BATCH)
        reads = CAPTURE_BATCH;
    return (u16)((NGPalQueueCount() + reads) * NG_PALETTE_VBLANK_COST);
}

void NGLightingExcludePalette(u8 palette) {
    if (has_bit(g_lighting.excluded, palette))
        return;
    _NGPaletteMaskSet(g_lighting.excluded, palette);
    if (_NGPalIsShadowed(palette))
        remove_shadow((u8)(ng_pal_where[palette] & (u8)~NG_PAL_SHADOWED));
}

void NGLightingIncludePalette(u8 palette) {
    if (!has_bit(g_lighting.excluded, palette))
        return;
    g_lighting.excluded[palette >> 3] &= (u8) ~(1 << (palette & 7));
    _NGPaletteMaskSet(_ng_lighting_new_palettes, palette);
    _ng_lighting_new = 1;
    if (g_lighting.preset_handle != NG_LIGHTING_INVALID)
        g_lighting.preset_again = 1;
}

u8 NGLightingIsPaletteExcluded(u8 palette) {
    return has_bit(g_lighting.excluded, palette);
}

void NGLightingApplyPalette(u8 palette, const u16 *colors) {
    if (has_bit(g_lighting.excluded, palette))
        return;
    if (!_NGPalIsShadowed(palette)) {
        if (!is_full())
            want_palette(palette);
        return;
    }
    u8 index = (u8)(ng_pal_where[palette] & (u8)~NG_PAL_SHADOWED);
    if (g_lighting.baked[index] != colors) {
        g_lighting.baked[index] = colors;
        g_lighting.shadows[index].changed = CHANGED_NOW;
        ng_pal_shadow_changed = 1;
    }
}

/* ---- Layers ---- */

static LightingLayer *resolve_layer(NGLightingLayerHandle handle) {
    if (handle == NG_LIGHTING_INVALID)
        return NULL;
    u8 idx = NGHandleIndex(handle);
    if (idx >= NG_LIGHTING_MAX_LAYERS)
        return NULL;
    LightingLayer *layer = &g_lighting.layers[idx];
    if (!layer->active || layer->gen != NGHandleGen(handle))
        return NULL;
    return layer;
}

static void remove_layer(LightingLayer *layer) {
    layer->active = 0;
    g_lighting.layer_count--;
    layer->gen = NGHandleNextGen(layer->gen);
    g_lighting.dirty = CHANGED_NOW;
}

void NGLightingInit(void) {
    for (u8 i = 0; i < NG_LIGHTING_MAX_LAYERS; i++) {
        g_lighting.layers[i].active = 0;
        if (g_lighting.layers[i].gen == 0) {
            g_lighting.layers[i].gen = 1;
        }
    }
    for (u8 i = 0; i < NG_PAL_COUNT / 8; i++) {
        g_lighting.excluded[i] = 0;
        g_lighting.wanted[i] = 0;
        _ng_lighting_new_palettes[i] = 0;
    }
    g_lighting.layer_count = 0;
    g_lighting.wanted_count = 0;
    g_lighting.count = 0;
    g_lighting.next = 0;
    g_lighting.waiting = 0;
    _NGPalSetShadows(g_lighting.shadows);
    _NGGraphicCollectPalettes(_ng_lighting_new_palettes);
    _ng_lighting_new = 1;

    g_lighting.dirty = CHANGED_NOW;
    g_lighting.neutral = 1;
    g_lighting.initialized = g_lighting.shadows != NULL;

    g_lighting.preset_handle = NG_LIGHTING_INVALID;
    if (g_lighting.preset_gen == 0) {
        g_lighting.preset_gen = 1;
    }
    g_lighting.preset_fading = 0;

    /* Register pre-baked presets if available (provided by progear_assets.h) */
    NGLightingInitPresets();
}

static void forget_baked(void) {
    for (u8 i = 0; i < g_lighting.count; i++) {
        if (g_lighting.baked[i]) {
            g_lighting.baked[i] = NULL;
            g_lighting.shadows[i].changed = CHANGED_NOW;
            ng_pal_shadow_changed = 1;
        }
    }
}

static void end_preset(void) {
    g_lighting.preset_handle = NG_LIGHTING_INVALID;
    g_lighting.preset_gen = NGHandleNextGen(g_lighting.preset_gen);
    g_lighting.preset_fading = 0;
    forget_baked();
}

void _NGLightingLevelChanged(void) {
    if (g_lighting.preset_handle != NG_LIGHTING_INVALID) {
        forget_baked();
        g_lighting.preset_again = 1;
    }
}

void NGLightingReset(void) {
    for (u8 i = 0; i < NG_LIGHTING_MAX_LAYERS; i++) {
        if (g_lighting.layers[i].active)
            remove_layer(&g_lighting.layers[i]);
    }
    if (g_lighting.preset_handle != NG_LIGHTING_INVALID)
        end_preset();
}

NGLightingLayerHandle NGLightingPush(u8 priority) {
    if (!g_lighting.shadows) {
        NG_LOG("no lighting: the game has set no_lighting in NGEngineLimits");
        return NG_LIGHTING_INVALID;
    }
    for (u8 i = 0; i < NG_LIGHTING_MAX_LAYERS; i++) {
        LightingLayer *layer = &g_lighting.layers[i];
        if (layer->active)
            continue;
        if (layer->gen == 0)
            layer->gen = 1;
        *layer = (LightingLayer){
            .active = 1,
            .gen = layer->gen,
            .priority = priority,
            .brightness = FIX_ONE,
            .saturation = FIX_ONE,
            .blend_mode = NG_LIGHTING_BLEND_NORMAL,
        };
        g_lighting.layer_count++;
        return NGHandleMake(i, layer->gen);
    }
    NG_LOG("no lighting layer: all are in use");
    return NG_LIGHTING_INVALID;
}

void NGLightingPop(NGLightingLayerHandle handle) {
    LightingLayer *layer = resolve_layer(handle);
    if (layer)
        remove_layer(layer);
}

u8 NGLightingLayerActive(NGLightingLayerHandle handle) {
    return resolve_layer(handle) ? 1 : 0;
}

u8 NGLightingGetLayerCount(void) {
    return g_lighting.layer_count;
}

void NGLightingSetTint(NGLightingLayerHandle handle, s8 r, s8 g, s8 b) {
    LightingLayer *layer = resolve_layer(handle);
    if (!layer)
        return;
    layer->tint_r = r;
    layer->tint_g = g;
    layer->tint_b = b;
    layer->fade_tint_frames = 0;
    g_lighting.dirty = CHANGED_NOW;
}

void NGLightingSetBrightness(NGLightingLayerHandle handle, fixed brightness) {
    LightingLayer *layer = resolve_layer(handle);
    if (!layer)
        return;
    layer->brightness = brightness;
    layer->fade_brightness_frames = 0;
    g_lighting.dirty = CHANGED_NOW;
}

void NGLightingSetSaturation(NGLightingLayerHandle handle, fixed saturation) {
    LightingLayer *layer = resolve_layer(handle);
    if (!layer)
        return;
    layer->saturation = saturation;
    g_lighting.dirty = CHANGED_NOW;
}

void NGLightingSetDuration(NGLightingLayerHandle handle, u16 frames) {
    LightingLayer *layer = resolve_layer(handle);
    if (!layer)
        return;
    layer->duration = frames;
}

void NGLightingSetBlendMode(NGLightingLayerHandle handle, NGLightingBlendMode mode) {
    LightingLayer *layer = resolve_layer(handle);
    if (!layer)
        return;
    layer->blend_mode = mode;
    g_lighting.dirty = CHANGED_NOW;
}

NGLightingLayerHandle NGLightingFlash(s8 r, s8 g, s8 b, u16 duration) {
    NGLightingLayerHandle handle = NGLightingPush(NG_LIGHTING_PRIORITY_TRANSIENT);
    if (handle == NG_LIGHTING_INVALID)
        return handle;

    NGLightingSetTint(handle, r, g, b);
    NGLightingSetBrightness(handle, FIX(1.3));
    NGLightingSetDuration(handle, duration);
    NGLightingSetBlendMode(handle, NG_LIGHTING_BLEND_ADDITIVE);

    return handle;
}

NGLightingLayerHandle NGLightingApplyPreset(NGLightingPreset preset) {
    NGLightingLayerHandle handle = NGLightingPush(NG_LIGHTING_PRIORITY_AMBIENT);
    if (handle == NG_LIGHTING_INVALID)
        return handle;

    switch (preset) {
        case NG_LIGHTING_PRESET_DAY:
            /* No modification needed - neutral */
            break;

        case NG_LIGHTING_PRESET_NIGHT:
            NGLightingSetTint(handle, -8, -5, 12);
            NGLightingSetBrightness(handle, FIX(0.65));
            break;

        case NG_LIGHTING_PRESET_SUNSET:
            NGLightingSetTint(handle, 12, 4, -6);
            NGLightingSetBrightness(handle, FIX(0.9));
            break;

        case NG_LIGHTING_PRESET_DAWN:
            NGLightingSetTint(handle, 6, -2, 8);
            NGLightingSetBrightness(handle, FIX(0.85));
            break;

        case NG_LIGHTING_PRESET_SANDSTORM:
            NGLightingSetTint(handle, 10, 6, -4);
            NGLightingSetBrightness(handle, FIX(0.85));
            NGLightingSetSaturation(handle, FIX(0.6));
            break;

        case NG_LIGHTING_PRESET_FOG:
            NGLightingSetTint(handle, 4, 4, 4);
            NGLightingSetBrightness(handle, FIX(0.9));
            NGLightingSetSaturation(handle, FIX(0.4));
            break;

        case NG_LIGHTING_PRESET_UNDERWATER:
            NGLightingSetTint(handle, -6, 4, 10);
            NGLightingSetBrightness(handle, FIX(0.8));
            NGLightingSetSaturation(handle, FIX(0.85));
            break;

        case NG_LIGHTING_PRESET_SEPIA:
            NGLightingSetTint(handle, 8, 4, -4);
            NGLightingSetSaturation(handle, FIX(0.3));
            break;

        case NG_LIGHTING_PRESET_MENU_DIM:
            NGLightingSetBrightness(handle, FIX(0.5));
            break;
    }

    return handle;
}

void NGLightingFadeBrightness(NGLightingLayerHandle handle, fixed target, u16 frames) {
    LightingLayer *layer = resolve_layer(handle);
    if (!layer)
        return;
    if (frames == 0) {
        NGLightingSetBrightness(handle, target);
        return;
    }
    layer->fade_brightness_frames = frames;
    layer->fade_brightness_target = target;
    layer->fade_brightness_step = (target - layer->brightness) / (s32)frames;
}

static s16 tint_step(s8 from, s8 to, u16 frames) {
    return (s16)((((s32)to - from) * 256) / (s32)frames);
}

void NGLightingFadeTint(NGLightingLayerHandle handle, s8 r, s8 g, s8 b, u16 frames) {
    LightingLayer *layer = resolve_layer(handle);
    if (!layer)
        return;
    if (frames == 0) {
        NGLightingSetTint(handle, r, g, b);
        return;
    }
    layer->fade_tint_frames = frames;
    layer->fade_tint_target_r = r;
    layer->fade_tint_target_g = g;
    layer->fade_tint_target_b = b;
    layer->fade_tint_current_r = (s16)(layer->tint_r * 256);
    layer->fade_tint_current_g = (s16)(layer->tint_g * 256);
    layer->fade_tint_current_b = (s16)(layer->tint_b * 256);
    layer->fade_tint_step_r = tint_step(layer->tint_r, r, frames);
    layer->fade_tint_step_g = tint_step(layer->tint_g, g, frames);
    layer->fade_tint_step_b = tint_step(layer->tint_b, b, frames);
}

static void fade_layer(LightingLayer *layer) {
    if (layer->fade_brightness_frames) {
        layer->brightness += layer->fade_brightness_step;
        if (--layer->fade_brightness_frames == 0)
            layer->brightness = layer->fade_brightness_target;
        g_lighting.dirty |= CHANGED_FADED;
    }
    if (layer->fade_tint_frames) {
        layer->fade_tint_current_r = (s16)(layer->fade_tint_current_r + layer->fade_tint_step_r);
        layer->fade_tint_current_g = (s16)(layer->fade_tint_current_g + layer->fade_tint_step_g);
        layer->fade_tint_current_b = (s16)(layer->fade_tint_current_b + layer->fade_tint_step_b);
        layer->tint_r = (s8)(layer->fade_tint_current_r >> 8);
        layer->tint_g = (s8)(layer->fade_tint_current_g >> 8);
        layer->tint_b = (s8)(layer->fade_tint_current_b >> 8);
        if (--layer->fade_tint_frames == 0) {
            layer->tint_r = layer->fade_tint_target_r;
            layer->tint_g = layer->fade_tint_target_g;
            layer->tint_b = layer->fade_tint_target_b;
        }
        g_lighting.dirty |= CHANGED_FADED;
    }
}

/* ---- From layers to colors ---- */

static s8 clamp_tint(s16 v) {
    return (s8)((v > 31) ? 31 : (v < -31) ? -31 : v);
}

static u16 clamp_scale(fixed v) {
    if (v <= 0)
        return 0;
    return (v >= FIX(8)) ? 0x800 : (u16)(v >> 8);
}

/* All operations commute, so the priority of the layers does not matter here */
static Transform combine_layers(void) {
    s16 r = 0, g = 0, b = 0;
    fixed brightness = FIX_ONE;
    fixed extra = 0;
    fixed saturation = FIX_ONE;

    for (u8 i = 0; i < NG_LIGHTING_MAX_LAYERS; i++) {
        const LightingLayer *layer = &g_lighting.layers[i];
        if (!layer->active)
            continue;
        r += layer->tint_r;
        g += layer->tint_g;
        b += layer->tint_b;
        if (layer->blend_mode == NG_LIGHTING_BLEND_ADDITIVE) {
            extra += layer->brightness - FIX_ONE;
            continue;
        }
        if (layer->brightness != FIX_ONE)
            brightness = FIX_MUL(brightness, layer->brightness);
        if (layer->saturation != FIX_ONE)
            saturation = FIX_MUL(saturation, layer->saturation);
    }

    return (Transform){
        .saturation = clamp_scale(saturation),
        .brightness = clamp_scale(brightness + extra),
        .r = clamp_tint(r),
        .g = clamp_tint(g),
        .b = clamp_tint(b),
    };
}

/* Bits of a color for each value of a channel */
static const u16 RED_BITS[32] = {
    0x0000, 0x4000, 0x0100, 0x4100, 0x0200, 0x4200, 0x0300, 0x4300, 0x0400, 0x4400, 0x0500,
    0x4500, 0x0600, 0x4600, 0x0700, 0x4700, 0x0800, 0x4800, 0x0900, 0x4900, 0x0A00, 0x4A00,
    0x0B00, 0x4B00, 0x0C00, 0x4C00, 0x0D00, 0x4D00, 0x0E00, 0x4E00, 0x0F00, 0x4F00,
};

static const u16 GREEN_BITS[32] = {
    0x0000, 0x2000, 0x0010, 0x2010, 0x0020, 0x2020, 0x0030, 0x2030, 0x0040, 0x2040, 0x0050,
    0x2050, 0x0060, 0x2060, 0x0070, 0x2070, 0x0080, 0x2080, 0x0090, 0x2090, 0x00A0, 0x20A0,
    0x00B0, 0x20B0, 0x00C0, 0x20C0, 0x00D0, 0x20D0, 0x00E0, 0x20E0, 0x00F0, 0x20F0,
};

static const u16 BLUE_BITS[32] = {
    0x0000, 0x1000, 0x0001, 0x1001, 0x0002, 0x1002, 0x0003, 0x1003, 0x0004, 0x1004, 0x0005,
    0x1005, 0x0006, 0x1006, 0x0007, 0x1007, 0x0008, 0x1008, 0x0009, 0x1009, 0x000A, 0x100A,
    0x000B, 0x100B, 0x000C, 0x100C, 0x000D, 0x100D, 0x000E, 0x100E, 0x000F, 0x100F,
};

static inline s16 clamp_channel(s16 v) {
    if ((u16)v > 31)
        return (v < 0) ? 0 : 31;
    return v;
}

static void set_transform(Transform t) {
    _ng_lighting_version++;
    g_lighting.transform = t;
    g_lighting.neutral = (t.saturation == 256 && t.brightness == 256 && !t.r && !t.g && !t.b);
    if (g_lighting.neutral)
        return;

    u16 *red = g_lighting.tables->red;
    u16 *green_blue = g_lighting.tables->green_blue;
    u16 scaled = 0;
    for (u8 pair = 16; pair > 0; pair--) {
        s16 even = (s16)(scaled >> 8);
        scaled = (u16)(scaled + t.brightness);
        s16 odd = (s16)(scaled >> 8);
        scaled = (u16)(scaled + t.brightness);

        red[0] = RED_BITS[clamp_channel((s16)(even + t.r))];
        red[64] = RED_BITS[clamp_channel((s16)(odd + t.r))];
        red++;
        green_blue[0] = BLUE_BITS[clamp_channel((s16)(even + t.b))];
        green_blue[1] = BLUE_BITS[clamp_channel((s16)(odd + t.b))];
        green_blue += 16;
    }
    green_blue = g_lighting.tables->green_blue + 2;
    scaled = 0;
    for (u8 v = 32; v > 0; v--) {
        *green_blue = GREEN_BITS[clamp_channel((s16)((s16)(scaled >> 8) + t.g))];
        green_blue += 4;
        scaled = (u16)(scaled + t.brightness);
    }
}

/* About 145 cycles per color */
static void light_colors(NGColor *dst, const NGColor *src, u16 count) {
    const ColorTables *t = g_lighting.tables;
#if defined(__m68k__) && !defined(__CPPCHECK__)
    count--;
    u16 color, bits, out;
    __asm__ volatile("1:  move.w  (%[src])+, %[color]\n"
                     "    move.w  %[color], %[bits]\n"
                     "    and.w   %[blue_mask], %[bits]\n"
                     "    rol.w   #5, %[bits]\n"
                     "    move.w  (%[gb],%[bits].w), %[out]\n"
                     "    move.w  %[color], %[bits]\n"
                     "    and.w   %[red_mask], %[bits]\n"
                     "    ror.w   #7, %[bits]\n"
                     "    or.w    (%[red],%[bits].w), %[out]\n"
                     "    and.w   %[green_mask], %[color]\n"
                     "    bclr    #13, %[color]\n"
                     "    beq.s   2f\n"
                     "    addq.w  #8, %[color]\n"
                     "2:  or.w    4(%[gb],%[color].w), %[out]\n"
                     "    move.w  %[out], (%[dst])+\n"
                     "    dbf     %[count], 1b\n"
                     : [src] "+a"(src), [dst] "+a"(dst), [count] "+d"(count), [color] "=&d"(color),
                       [bits] "=&d"(bits), [out] "=&d"(out)
                     : [red] "a"(t->red), [gb] "a"(t->green_blue), [blue_mask] "d"((u16)0x100F),
                       [red_mask] "d"((u16)0x4F00), [green_mask] "d"((u16)0x20F0)
                     : "cc", "memory");
#else
    for (; count > 0; count--) {
        NGColor c = *src++;
        u16 r = (u16)(((c >> 8) & 0xF) + ((c & 0x4000) ? 64 : 0));
        u16 g = (u16)(((c >> 4) & 0xF) * 8 + ((c & 0x2000) ? 4 : 0) + 2);
        u16 b = (u16)((c & 0xF) * 16 + ((c & 0x1000) ? 1 : 0));
        *dst++ = (NGColor)(t->red[r] | t->green_blue[g] | t->green_blue[b]);
    }
#endif
}

/* Move colors towards gray, or away from it. The sums of the tables are the new
 * channel in 8.8: its share of the gray plus its share of the old channel. */
static __attribute__((noinline)) void saturate_colors(NGColor *dst, const NGColor *src, u16 count) {
    static u16 made_for = 0xFFFF;
    static s16 gray_r[32], gray_g[32], gray_b[32], own[32];
    s16 keep = (s16)g_lighting.transform.saturation;
    if (made_for != (u16)keep) {
        made_for = (u16)keep;
        s16 drop = (s16)(256 - keep);
        s16 step_r = (s16)((77 * drop) / 256), step_g = (s16)((150 * drop) / 256);
        s16 step_b = (s16)(drop - step_r - step_g);
        s16 r = 0, g = 0, b = 128, o = 0;
        for (u8 v = 0; v < 32; v++) {
            gray_r[v] = r;
            gray_g[v] = g;
            gray_b[v] = b;
            own[v] = o;
            r = (s16)(r + step_r);
            g = (s16)(g + step_g);
            b = (s16)(b + step_b);
            o = (s16)(o + keep);
        }
    }
    for (; count > 0; count--) {
        NGColor c = *src++;
        s16 r = (s16)((c >> 7) & 0x1E); /* signed, they make faster indices */
        s16 g = (s16)((c >> 3) & 0x1E);
        s16 b = (s16)((u16)(c + c) & 0x1E);
        if (c & 0x4000)
            r++;
        if (c & 0x2000)
            g++;
        if (c & 0x1000)
            b++;
        s16 gray = (s16)(gray_r[r] + gray_g[g] + gray_b[b]);
        s16 new_r = (s16)((s16)(gray + own[r]) >> 8);
        s16 new_g = (s16)((s16)(gray + own[g]) >> 8);
        s16 new_b = (s16)((s16)(gray + own[b]) >> 8);
        if ((u16)(new_r | new_g | new_b) > 31) { /* only with more than full saturation */
            new_r = clamp_channel(new_r);
            new_g = clamp_channel(new_g);
            new_b = clamp_channel(new_b);
        }
        *dst++ = (NGColor)(RED_BITS[new_r] | GREEN_BITS[new_g] | BLUE_BITS[new_b]);
    }
}

/* What the layers make of some colors */
static void adjust_colors(NGColor *dst, const NGColor *src, u16 count) {
    if (g_lighting.transform.saturation != 256) {
        saturate_colors(dst, src, count);
        src = dst;
    }
    light_colors(dst, src, count);
}

void NGLightingAdjustColors(NGColor *out, const NGColor *colors, u16 count) {
    if (count == 0)
        return;
    if (g_lighting.initialized && !g_lighting.neutral) {
        adjust_colors(out, colors, count);
    } else {
        while (count--)
            *out++ = *colors++;
    }
}

/* Queue a palette as it should be seen, return 0 if the queue is full */
static u8 show_palette(NGPalShadow *shadow, u8 index) {
    const NGColor *src = shadow->colors;
    if (g_lighting.baked[index])
        src = g_lighting.baked[index];

    if (g_lighting.neutral) {
        if (!_NGPalQueueShownFrom(shadow->palette, src))
            return 0;
    } else {
        NGColor *dst = _NGPalQueueShown(shadow->palette);
        if (!dst)
            return 0;
        dst[0] = src[0];
        adjust_colors(dst + 1, src + 1, NG_PAL_SIZE - 1);
    }
    shadow->changed = 0;
    return 1;
}

static void show_palettes(void) {
    if (!ng_pal_shadow_changed)
        return;

    u8 budget = FADE_BATCH;
    u8 count = g_lighting.count;
    u8 index = g_lighting.next;
    u8 waiting = 0xFF; /* The first one that has to wait for the next frame */
    if (index >= count)
        index = 0;
    NGPalShadow *shadow = &g_lighting.shadows[index];
    for (u8 left = count; left > 0; left--) {
        u8 changed = shadow->changed;
        if (changed) {
            if (changed == CHANGED_FADED && budget == 0) {
                if (waiting == 0xFF)
                    waiting = index;
            } else if (!show_palette(shadow, index)) {
                if (waiting == 0xFF)
                    waiting = index;
                break;
            } else if (changed == CHANGED_FADED) {
                budget--;
            }
        }
        index++;
        shadow++;
        if (index == count) {
            index = 0;
            shadow = g_lighting.shadows;
        }
    }
    ng_pal_shadow_changed = (waiting != 0xFF);
    g_lighting.next = (waiting != 0xFF) ? waiting : 0;
}

static void apply_preset_step(u8 step) {
    g_lighting.preset_step = step;
    g_lighting.preset_again = 0;
    if (g_preset_apply)
        g_preset_apply(g_lighting.preset_id, step);
}

static void update_preset(void) {
    if (g_lighting.preset_handle == NG_LIGHTING_INVALID)
        return;
    u8 step = g_lighting.preset_step;
    if (g_lighting.preset_fading) {
        g_lighting.preset_position += g_lighting.preset_speed;
        step = (u8)FIX_INT(g_lighting.preset_position);
        if (--g_lighting.preset_frames == 0) {
            if (g_lighting.preset_fading == 2) {
                end_preset();
                return;
            }
            g_lighting.preset_fading = 0;
            step = g_lighting.preset_steps;
            g_lighting.preset_position = FIX(step);
        }
    }
    if (step != g_lighting.preset_step || g_lighting.preset_again)
        apply_preset_step(step);
}

void NGLightingUpdate(void) {
    if (!g_lighting.initialized)
        return;

    for (u8 i = 0; g_lighting.layer_count && i < NG_LIGHTING_MAX_LAYERS; i++) {
        LightingLayer *layer = &g_lighting.layers[i];
        if (!layer->active)
            continue;
        if (layer->duration > 0 && --layer->duration == 0) {
            remove_layer(layer);
            continue;
        }
        fade_layer(layer);
    }

    if (g_lighting.dirty) {
        Transform t = combine_layers();
        const Transform *old = &g_lighting.transform;
        if (t.saturation != old->saturation || t.brightness != old->brightness || t.r != old->r ||
            t.g != old->g || t.b != old->b) {
            set_transform(t);
            change_all((g_lighting.dirty & CHANGED_NOW) ? CHANGED_NOW : CHANGED_FADED);
        }
        g_lighting.dirty = 0;
    }

    if (_ng_lighting_new || (g_lighting.waiting && is_lit()))
        take_new_palettes();
    update_preset();
    show_palettes();
}

void NGLightingInvalidate(void) {
    change_all(CHANGED_NOW);
}

u8 NGLightingIsActive(void) {
    return NGLightingGetLayerCount() ? 1 : 0;
}

u8 NGLightingIsAnimating(void) {
    for (u8 i = 0; i < NG_LIGHTING_MAX_LAYERS; i++) {
        const LightingLayer *layer = &g_lighting.layers[i];
        if (layer->active && (layer->fade_brightness_frames || layer->fade_tint_frames))
            return 1;
    }
    return 0;
}

/* ---- Pre-baked presets ---- */

void NGLightingRegisterPrebaked(NGLightingApplyStepFn apply_fn, NGLightingGetInfoFn info_fn) {
    g_preset_apply = apply_fn;
    g_preset_info = info_fn;
}

NGLightingLayerHandle NGLightingPushPreset(u8 preset_id, u16 fade_frames) {
    if (!g_lighting.shadows || g_lighting.preset_handle != NG_LIGHTING_INVALID) {
        return NG_LIGHTING_INVALID;
    }
    const NGLightingPresetInfo *info = g_preset_info ? g_preset_info(preset_id) : NULL;
    if (!info) {
        return NG_LIGHTING_INVALID;
    }

    u8 steps = info->fade_steps ? info->fade_steps : 1;
    g_lighting.preset_handle = NGHandleMake(NG_LIGHTING_MAX_LAYERS, g_lighting.preset_gen);
    g_lighting.preset_id = preset_id;
    g_lighting.preset_steps = steps;
    g_lighting.preset_position = fade_frames ? 0 : FIX(steps);
    g_lighting.preset_speed = fade_frames ? FIX(steps) / (s32)fade_frames : 0;
    g_lighting.preset_frames = fade_frames;
    g_lighting.preset_fading = fade_frames ? 1 : 0;
    apply_preset_step(fade_frames ? 0 : steps);
    return g_lighting.preset_handle;
}

void NGLightingPopPreset(NGLightingLayerHandle handle, u16 fade_frames) {
    if (handle == NG_LIGHTING_INVALID || handle != g_lighting.preset_handle) {
        return;
    }
    if (fade_frames == 0) {
        end_preset();
        return;
    }
    g_lighting.preset_fading = 2;
    g_lighting.preset_frames = fade_frames;
    g_lighting.preset_speed = -(g_lighting.preset_position / (s32)fade_frames);
}

u8 NGLightingUpdatePrebakedFade(void) {
    return NGLightingIsPrebakedFading();
}

u8 NGLightingIsPrebakedFading(void) {
    return g_lighting.preset_fading ? 1 : 0;
}

u8 NGLightingGetActivePreset(void) {
    return (g_lighting.preset_handle != NG_LIGHTING_INVALID) ? g_lighting.preset_id : 0xFF;
}
