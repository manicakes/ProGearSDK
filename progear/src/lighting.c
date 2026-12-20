/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#include <lighting.h>
#include <ng_palette.h>
#include <ng_color.h>

#include "sdk_internal.h"

/** Maximum palettes to back up for lighting effects.
 *  Sparse list of palettes actively in use by the scene. */
#define LIGHTING_MAX_BACKUP_PALETTES 64

/** Backup entry for a single palette */
typedef struct {
    u8 palette_index;
    NGColor colors[NG_PAL_SIZE];
} PaletteBackup;

/** Internal layer state */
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

    /* Independent fade animation states for brightness and tint */
    u8 fade_active;
    u8 fade_tint_active;
    u16 fade_brightness_frames;
    u16 fade_tint_frames;
    fixed fade_brightness_current;
    fixed fade_brightness_target;
    fixed fade_brightness_step;
    s8 fade_tint_target_r;
    s8 fade_tint_target_g;
    s8 fade_tint_target_b;
    s16 fade_tint_current_r; /* 8.8 fixed point accumulator */
    s16 fade_tint_current_g;
    s16 fade_tint_current_b;
    s16 fade_tint_step_r; /* 8.8 fixed point step per frame */
    s16 fade_tint_step_g;
    s16 fade_tint_step_b;
} LightingLayer;

/** Global lighting system state */
static struct {
    LightingLayer layers[NG_LIGHTING_MAX_LAYERS];
    u8 dirty;
    u8 initialized;
    u8 backup_valid;

    /* Palettes exempt from lighting (1 bit per palette, e.g. UI palettes) */
    u8 exclude_mask[NG_PAL_COUNT / 8];

    /* Sparse backup of only palettes in use */
    PaletteBackup backup[LIGHTING_MAX_BACKUP_PALETTES];
    u8 backup_count; /* Number of palettes actually backed up */

    /* Pre-computed combined transform for all layers */
    s16 combined_tint_r;
    s16 combined_tint_g;
    s16 combined_tint_b;
    fixed combined_brightness;
    fixed combined_saturation;

    /* Additive tint (from BLEND_ADDITIVE layers) applied after brightness */
    s16 additive_tint_r;
    s16 additive_tint_g;
    s16 additive_tint_b;

    /* Pre-baked preset state */
    NGLightingLayerHandle prebaked_handle; /* Active preset handle (NG_LIGHTING_INVALID = none) */
    u8 prebaked_gen;
    u8 prebaked_preset_id;    /* Current preset ID */
    u8 prebaked_fading;       /* Is a fade animation in progress? */
    u8 prebaked_fade_out;     /* Fading out (pop) vs fading in (push)? */
    u8 prebaked_current_step; /* Current fade step */
    u8 prebaked_max_steps;    /* Total steps in preset */
    u16 prebaked_frames_remaining;
    u16 prebaked_frames_per_step;
    u16 prebaked_frame_counter;
} g_lighting;

/* Forward declarations */
static void backup_palettes(void);
static void restore_palettes(void);
static void resolve_palettes(void);
static void apply_prebaked_step(u8 preset_id, u8 step);
static void recalc_combined_transform(void);
static s16 clamp_tint(s16 val);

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

/** Check if any lighting layer is currently active. */
static u8 any_layer_active(void) {
    for (u8 i = 0; i < NG_LIGHTING_MAX_LAYERS; i++) {
        if (g_lighting.layers[i].active)
            return 1;
    }
    return 0;
}

/* Weak default - games with lighting_presets in assets.yaml provide a strong definition */
__attribute__((weak)) void NGLightingInitPresets(void) {}

void NGLightingInit(void) {
    for (u8 i = 0; i < NG_LIGHTING_MAX_LAYERS; i++) {
        g_lighting.layers[i].active = 0;
        if (g_lighting.layers[i].gen == 0) {
            g_lighting.layers[i].gen = 1;
        }
    }
    g_lighting.dirty = 0;
    g_lighting.initialized = 1;
    g_lighting.backup_valid = 0;
    g_lighting.backup_count = 0;

    for (u8 i = 0; i < (NG_PAL_COUNT / 8); i++) {
        g_lighting.exclude_mask[i] = 0;
    }

    /* Initialize pre-baked preset state */
    g_lighting.prebaked_handle = NG_LIGHTING_INVALID;
    if (g_lighting.prebaked_gen == 0) {
        g_lighting.prebaked_gen = 1;
    }
    g_lighting.prebaked_fading = 0;

    /* Register pre-baked presets if available (provided by progear_assets.h) */
    NGLightingInitPresets();
}

void NGLightingReset(void) {
    /* Remove all layers and advance generations so stale handles are rejected */
    for (u8 i = 0; i < NG_LIGHTING_MAX_LAYERS; i++) {
        if (g_lighting.layers[i].active) {
            g_lighting.layers[i].active = 0;
            g_lighting.layers[i].gen = NGHandleNextGen(g_lighting.layers[i].gen);
        }
    }

    if (g_lighting.prebaked_handle != NG_LIGHTING_INVALID) {
        g_lighting.prebaked_handle = NG_LIGHTING_INVALID;
        g_lighting.prebaked_gen = NGHandleNextGen(g_lighting.prebaked_gen);
        g_lighting.prebaked_fading = 0;
    }

    /* Restore original palettes if we have a backup */
    if (g_lighting.backup_valid) {
        restore_palettes();
        g_lighting.backup_valid = 0;
    }

    g_lighting.dirty = 0;
    g_lighting.backup_count = 0;
}

NGLightingLayerHandle NGLightingPush(u8 priority) {
    /* Find first available slot */
    for (u8 i = 0; i < NG_LIGHTING_MAX_LAYERS; i++) {
        if (!g_lighting.layers[i].active) {
            LightingLayer *layer = &g_lighting.layers[i];
            layer->active = 1;
            if (layer->gen == 0) {
                layer->gen = 1;
            }
            layer->priority = priority;
            layer->tint_r = 0;
            layer->tint_g = 0;
            layer->tint_b = 0;
            layer->brightness = FIX_ONE;
            layer->saturation = FIX_ONE;
            layer->duration = 0;
            layer->blend_mode = NG_LIGHTING_BLEND_NORMAL;
            layer->fade_active = 0;
            layer->fade_tint_active = 0;
            layer->fade_brightness_frames = 0;
            layer->fade_tint_frames = 0;

            /* Back up palettes on first layer activation */
            if (!g_lighting.backup_valid) {
                backup_palettes();
                g_lighting.backup_valid = 1;
            }

            g_lighting.dirty = 1;
            return NGHandleMake(i, layer->gen);
        }
    }
    return NG_LIGHTING_INVALID;
}

void NGLightingPop(NGLightingLayerHandle handle) {
    LightingLayer *layer = resolve_layer(handle);
    if (!layer)
        return;

    layer->active = 0;
    layer->gen = NGHandleNextGen(layer->gen);
    g_lighting.dirty = 1;

    /* If no layers active, restore to appropriate state */
    if (!any_layer_active() && g_lighting.backup_valid) {
        if (g_lighting.prebaked_handle != NG_LIGHTING_INVALID) {
            apply_prebaked_step(g_lighting.prebaked_preset_id, g_lighting.prebaked_current_step);
        } else {
            restore_palettes();
            g_lighting.backup_valid = 0;
        }
        g_lighting.dirty = 0;
    }
}

u8 NGLightingLayerActive(NGLightingLayerHandle handle) {
    return resolve_layer(handle) ? 1 : 0;
}

u8 NGLightingGetLayerCount(void) {
    u8 count = 0;
    for (u8 i = 0; i < NG_LIGHTING_MAX_LAYERS; i++) {
        if (g_lighting.layers[i].active)
            count++;
    }
    return count;
}

void NGLightingSetTint(NGLightingLayerHandle handle, s8 r, s8 g, s8 b) {
    LightingLayer *layer = resolve_layer(handle);
    if (!layer)
        return;
    if (layer->tint_r != r || layer->tint_g != g || layer->tint_b != b) {
        layer->tint_r = r;
        layer->tint_g = g;
        layer->tint_b = b;
        g_lighting.dirty = 1;
    }
}

void NGLightingSetBrightness(NGLightingLayerHandle handle, fixed brightness) {
    LightingLayer *layer = resolve_layer(handle);
    if (!layer)
        return;
    if (layer->brightness != brightness) {
        layer->brightness = brightness;
        g_lighting.dirty = 1;
    }
}

void NGLightingSetSaturation(NGLightingLayerHandle handle, fixed saturation) {
    LightingLayer *layer = resolve_layer(handle);
    if (!layer)
        return;
    if (layer->saturation != saturation) {
        layer->saturation = saturation;
        g_lighting.dirty = 1;
    }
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
    if (layer->blend_mode != mode) {
        layer->blend_mode = mode;
        g_lighting.dirty = 1;
    }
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
    if (frames == 0)
        frames = 1;

    layer->fade_active = 1;
    layer->fade_brightness_frames = frames;
    layer->fade_brightness_current = layer->brightness;
    layer->fade_brightness_target = target;
    layer->fade_brightness_step = (target - layer->brightness) / (s32)frames;
}

void NGLightingFadeTint(NGLightingLayerHandle handle, s8 r, s8 g, s8 b, u16 frames) {
    LightingLayer *layer = resolve_layer(handle);
    if (!layer)
        return;
    if (frames == 0)
        frames = 1;

    layer->fade_tint_active = 1;
    layer->fade_tint_frames = frames;
    layer->fade_tint_target_r = r;
    layer->fade_tint_target_g = g;
    layer->fade_tint_target_b = b;
    layer->fade_tint_current_r = (s16)layer->tint_r << 8;
    layer->fade_tint_current_g = (s16)layer->tint_g << 8;
    layer->fade_tint_current_b = (s16)layer->tint_b << 8;
    layer->fade_tint_step_r = (s16)(((s16)r - layer->tint_r) << 8) / (s16)frames;
    layer->fade_tint_step_g = (s16)(((s16)g - layer->tint_g) << 8) / (s16)frames;
    layer->fade_tint_step_b = (s16)(((s16)b - layer->tint_b) << 8) / (s16)frames;
}

void NGLightingUpdate(void) {
    if (!g_lighting.initialized)
        return;

    u8 any_expired = 0;

    /* Update layer durations and fade animations */
    for (u8 i = 0; i < NG_LIGHTING_MAX_LAYERS; i++) {
        LightingLayer *layer = &g_lighting.layers[i];
        if (!layer->active)
            continue;

        /* Process duration countdown */
        if (layer->duration > 0) {
            layer->duration--;
            if (layer->duration == 0) {
                layer->active = 0;
                layer->gen = NGHandleNextGen(layer->gen);
                any_expired = 1;
            }
        }

        /* Process brightness and tint fades independently */
        if (layer->active && layer->fade_active) {
            if (layer->fade_brightness_frames > 0) {
                layer->fade_brightness_frames--;
                layer->fade_brightness_current += layer->fade_brightness_step;
                layer->brightness = layer->fade_brightness_current;
                g_lighting.dirty = 1;
                if (layer->fade_brightness_frames == 0) {
                    layer->brightness = layer->fade_brightness_target;
                    layer->fade_active = 0;
                }
            }
        }

        if (layer->active && layer->fade_tint_active) {
            if (layer->fade_tint_frames > 0) {
                layer->fade_tint_frames--;
                layer->fade_tint_current_r += layer->fade_tint_step_r;
                layer->fade_tint_current_g += layer->fade_tint_step_g;
                layer->fade_tint_current_b += layer->fade_tint_step_b;
                layer->tint_r = (s8)(layer->fade_tint_current_r >> 8);
                layer->tint_g = (s8)(layer->fade_tint_current_g >> 8);
                layer->tint_b = (s8)(layer->fade_tint_current_b >> 8);
                g_lighting.dirty = 1;
                if (layer->fade_tint_frames == 0) {
                    layer->tint_r = layer->fade_tint_target_r;
                    layer->tint_g = layer->fade_tint_target_g;
                    layer->tint_b = layer->fade_tint_target_b;
                    layer->fade_tint_active = 0;
                }
            }
        }
    }

    if (any_expired) {
        g_lighting.dirty = 1;

        if (!any_layer_active() && g_lighting.backup_valid) {
            /* If a pre-baked preset is active, re-apply it instead of
             * restoring to original palettes */
            if (g_lighting.prebaked_handle != NG_LIGHTING_INVALID) {
                apply_prebaked_step(g_lighting.prebaked_preset_id,
                                    g_lighting.prebaked_current_step);
            } else {
                restore_palettes();
                g_lighting.backup_valid = 0;
            }
            g_lighting.dirty = 0;
            return;
        }
    }

    /* Only resolve if something changed */
    if (g_lighting.dirty) {
        recalc_combined_transform();
        resolve_palettes();
        g_lighting.dirty = 0;
    }

    /* Drive pre-baked preset fade animation automatically */
    NGLightingUpdatePrebakedFade();
}

void NGLightingInvalidate(void) {
    g_lighting.dirty = 1;
}

u8 NGLightingIsActive(void) {
    return any_layer_active();
}

u8 NGLightingIsAnimating(void) {
    for (u8 i = 0; i < NG_LIGHTING_MAX_LAYERS; i++) {
        LightingLayer *layer = &g_lighting.layers[i];
        if (layer->active && (layer->fade_active || layer->fade_tint_active)) {
            return 1;
        }
    }
    return 0;
}

/* === Internal functions === */

static void backup_palettes(void) {
    /* Collect palettes from all scene objects into a bitmask */
    u8 palette_mask[32]; /* 256 bits = 256 palettes */
    for (u8 i = 0; i < 32; i++) {
        palette_mask[i] = 0;
    }

    /* Query actors, parallax planes, and tilemaps for their palettes */
    _NGActorCollectPalettes(palette_mask);
    _NGParallaxCollectPalettes(palette_mask);
    _NGTilemapCollectPalettes(palette_mask);

    /* Convert bitmask to sparse list and backup each palette */
    g_lighting.backup_count = 0;
    for (u16 pal = 1; pal < NG_PAL_COUNT; pal++) { /* Skip palette 0 (fix layer) */
        if (g_lighting.exclude_mask[pal >> 3] & (1 << (pal & 7)))
            continue; /* palette is exempt from lighting */
        if (palette_mask[pal >> 3] & (1 << (pal & 7))) {
            if (g_lighting.backup_count < LIGHTING_MAX_BACKUP_PALETTES) {
                PaletteBackup *entry = &g_lighting.backup[g_lighting.backup_count];
                entry->palette_index = (u8)pal;
                NGPalBackup((u8)pal, entry->colors);
                g_lighting.backup_count++;
            }
        }
    }
}

static void restore_palettes(void) {
    for (u8 i = 0; i < g_lighting.backup_count; i++) {
        PaletteBackup *entry = &g_lighting.backup[i];
        NGPalQueueSet(entry->palette_index, entry->colors);
    }
}

void NGLightingExcludePalette(u8 palette) {
    u8 idx = (u8)(palette >> 3);
    u8 bit = (u8)(1 << (palette & 7));
    if (g_lighting.exclude_mask[idx] & bit)
        return;
    g_lighting.exclude_mask[idx] |= bit;

    /* If the palette is already under lighting control, restore its original
     * colors and drop it from the active set so it stops being transformed. */
    if (g_lighting.backup_valid) {
        for (u8 i = 0; i < g_lighting.backup_count; i++) {
            if (g_lighting.backup[i].palette_index == palette) {
                NGPalQueueSet(palette, g_lighting.backup[i].colors);
                g_lighting.backup_count--;
                g_lighting.backup[i] = g_lighting.backup[g_lighting.backup_count];
                break;
            }
        }
    }
}

void NGLightingIncludePalette(u8 palette) {
    u8 idx = (u8)(palette >> 3);
    u8 bit = (u8)(1 << (palette & 7));
    if (!(g_lighting.exclude_mask[idx] & bit))
        return;
    g_lighting.exclude_mask[idx] &= (u8)~bit;

    /* The palette kept its own colors while it was exempt. If a pre-baked
     * preset is running, re-apply it so the palette rejoins the preset at its
     * current fade step instead of staying at full brightness. */
    if (g_lighting.prebaked_handle != NG_LIGHTING_INVALID) {
        apply_prebaked_step(g_lighting.prebaked_preset_id, g_lighting.prebaked_current_step);
    }
}

u8 NGLightingIsPaletteExcluded(u8 palette) {
    return (g_lighting.exclude_mask[palette >> 3] & (1 << (palette & 7))) ? 1 : 0;
}

void NGLightingApplyPalette(u8 palette, const u16 *colors) {
    if (NGLightingIsPaletteExcluded(palette))
        return;
    NGPalQueueSet(palette, colors);
}

static s16 clamp_tint(s16 val) {
    if (val > 31)
        return 31;
    if (val < -31)
        return -31;
    return val;
}

static void recalc_combined_transform(void) {
    /* Sort layers by priority (simple insertion sort, max 8 layers) */
    u8 sorted[NG_LIGHTING_MAX_LAYERS];
    u8 sorted_count = 0;

    for (u8 i = 0; i < NG_LIGHTING_MAX_LAYERS; i++) {
        if (g_lighting.layers[i].active) {
            /* Insert in priority order */
            u8 j = sorted_count;
            while (j > 0 &&
                   g_lighting.layers[sorted[j - 1]].priority > g_lighting.layers[i].priority) {
                sorted[j] = sorted[j - 1];
                j--;
            }
            sorted[j] = i;
            sorted_count++;
        }
    }

    /* Compute combined transform */
    s16 tint_r = 0;
    s16 tint_g = 0;
    s16 tint_b = 0;
    fixed brightness = FIX_ONE;
    fixed saturation = FIX_ONE;
    s16 add_r = 0;
    s16 add_g = 0;
    s16 add_b = 0;

    for (u8 i = 0; i < sorted_count; i++) {
        LightingLayer *layer = &g_lighting.layers[sorted[i]];

        if (layer->blend_mode == NG_LIGHTING_BLEND_ADDITIVE) {
            /* Additive layers contribute to additive tint (applied after brightness) */
            add_r += layer->tint_r;
            add_g += layer->tint_g;
            add_b += layer->tint_b;
            /* Brightness is still multiplicative */
            brightness = FIX_MUL(brightness, layer->brightness);
        } else {
            /* Normal layers: tints additive, brightness/saturation multiplicative */
            tint_r += layer->tint_r;
            tint_g += layer->tint_g;
            tint_b += layer->tint_b;
            brightness = FIX_MUL(brightness, layer->brightness);
            saturation = FIX_MUL(saturation, layer->saturation);
        }
    }

    g_lighting.combined_tint_r = clamp_tint(tint_r);
    g_lighting.combined_tint_g = clamp_tint(tint_g);
    g_lighting.combined_tint_b = clamp_tint(tint_b);
    g_lighting.combined_brightness = brightness;
    g_lighting.combined_saturation = saturation;
    g_lighting.additive_tint_r = clamp_tint(add_r);
    g_lighting.additive_tint_g = clamp_tint(add_g);
    g_lighting.additive_tint_b = clamp_tint(add_b);
}

/* Extract a NeoGeo color into exact 5-bit (0-31) R/G/B components:
 * R0=bit 14, G0=bit 13, B0=bit 12; R4..1=bits 11..8, G4..1=bits 7..4, B4..1=bits 3..0. */
static inline void unpack_color5(NGColor c, u16 *r, u16 *g, u16 *b) {
    *r = NGColorGetRed(c);
    *g = NGColorGetGreen(c);
    *b = NGColorGetBlue(c);
}

/* Clamp a single 5-bit color channel to 0-31. */
static inline s16 clamp_channel5(s16 v) {
    if (v < 0)
        return 0;
    if (v > 31)
        return 31;
    return v;
}

/* Pre-pack brightness + tint transform into three 32-entry NeoGeo bit-field LUTs.
 * Replaces 3x MULU + 3x clamp + NG_RGB bit-packing per color with 3 loads + 2 ORs. */
static void build_channel_luts(u16 r_bits[32], u16 g_bits[32], u16 b_bits[32], u16 bright_scale,
                               s16 tint_r, s16 tint_g, s16 tint_b) {
    u8 need_bright = (bright_scale != 256);
    for (u8 v = 0; v < 32; v++) {
        u16 scaled = need_bright ? (u16)(((u16)v * bright_scale) >> 8) : (u16)v;
        u8 tr = (u8)clamp_channel5((s16)scaled + tint_r);
        u8 tg = (u8)clamp_channel5((s16)scaled + tint_g);
        u8 tb = (u8)clamp_channel5((s16)scaled + tint_b);
        r_bits[v] = (u16)(((u16)(tr & 1u) << 14) | ((u16)(tr >> 1) << 8));
        g_bits[v] = (u16)(((u16)(tg & 1u) << 13) | ((u16)(tg >> 1) << 4));
        b_bits[v] = (u16)(((u16)(tb & 1u) << 12) | (u16)(tb >> 1));
    }
}

/**
 * Apply additive effects (flash) to current palettes via VBlank staging queue.
 * Used when a pre-baked preset is active - applies flash on top of pre-baked colors.
 */
static void apply_additive_to_current_palettes(s16 add_r, s16 add_g, s16 add_b, u16 bright_scale) {
    u16 r_bits[32], g_bits[32], b_bits[32];
    build_channel_luts(r_bits, g_bits, b_bits, bright_scale, add_r, add_g, add_b);

    NGColor buf[NG_PAL_SIZE];
    for (u8 i = 0; i < g_lighting.backup_count; i++) {
        u8 pal_idx = g_lighting.backup[i].palette_index;
        NGPalBackup(pal_idx, buf);

        for (u8 c = 1; c < NG_PAL_SIZE; c++) {
            u16 r, g, b;
            unpack_color5(buf[c], &r, &g, &b);
            buf[c] = (NGColor)(r_bits[r] | g_bits[g] | b_bits[b]);
        }
        NGPalQueueSet(pal_idx, buf);
    }
}

/**
 * Apply combined lighting transform to all backed-up palettes via per-channel
 * LUTs and VBlank-committed shadow palette queue (zero snow/tearing, zero
 * per-color multiplies when saturation == 1.0).
 */
static void resolve_palettes(void) {
    if (g_lighting.backup_count == 0)
        return;

    /* Check for additive effects (like flash) */
    const s16 add_r = g_lighting.additive_tint_r;
    const s16 add_g = g_lighting.additive_tint_g;
    const s16 add_b = g_lighting.additive_tint_b;
    const u16 add_bright = (u16)(g_lighting.combined_brightness >> 8);
    const u8 has_additive = (add_r != 0 || add_g != 0 || add_b != 0 || add_bright != 256);

    if (g_lighting.prebaked_handle != NG_LIGHTING_INVALID) {
        if (has_additive) {
            apply_prebaked_step(g_lighting.prebaked_preset_id, g_lighting.prebaked_current_step);
            apply_additive_to_current_palettes(add_r, add_g, add_b, add_bright);
        }
        return;
    }

    const s16 total_tint_r = g_lighting.combined_tint_r + add_r;
    const s16 total_tint_g = g_lighting.combined_tint_g + add_g;
    const s16 total_tint_b = g_lighting.combined_tint_b + add_b;

    const u16 bright_scale = (u16)(g_lighting.combined_brightness >> 8);
    const u16 sat_scale = (u16)(g_lighting.combined_saturation >> 8);

    /* Check if transform is neutral (no-op) - just restore if so */
    if (bright_scale == 256 && sat_scale == 256 && total_tint_r == 0 && total_tint_g == 0 &&
        total_tint_b == 0) {
        restore_palettes();
        return;
    }

    /* Build 32-entry per-channel NeoGeo color LUTs once for all palettes */
    u16 r_bits[32], g_bits[32], b_bits[32];
    build_channel_luts(r_bits, g_bits, b_bits, bright_scale, total_tint_r, total_tint_g,
                       total_tint_b);

    const u8 need_saturation = (sat_scale != 256);
    NGColor out[NG_PAL_SIZE];

    for (u8 i = 0; i < g_lighting.backup_count; i++) {
        PaletteBackup *entry = &g_lighting.backup[i];
        const NGColor *src = entry->colors;
        out[0] = src[0];

        if (!need_saturation) {
            /* Fast path: 3 table lookups + 2 ORs per color, zero multiplies */
            for (u8 c = 1; c < NG_PAL_SIZE; c++) {
                u16 r, g, b;
                unpack_color5(src[c], &r, &g, &b);
                out[c] = (NGColor)(r_bits[r] | g_bits[g] | b_bits[b]);
            }
        } else {
            for (u8 c = 1; c < NG_PAL_SIZE; c++) {
                u16 r, g, b;
                unpack_color5(src[c], &r, &g, &b);

                u16 lum = (u16)((r * 77 + g * 150 + b * 29) >> 8);
                s16 sr = (s16)lum + (s16)((((s16)r - (s16)lum) * (s16)sat_scale) >> 8);
                s16 sg = (s16)lum + (s16)((((s16)g - (s16)lum) * (s16)sat_scale) >> 8);
                s16 sb = (s16)lum + (s16)((((s16)b - (s16)lum) * (s16)sat_scale) >> 8);
                sr = clamp_channel5(sr);
                sg = clamp_channel5(sg);
                sb = clamp_channel5(sb);
                out[c] = (NGColor)(r_bits[sr] | g_bits[sg] | b_bits[sb]);
            }
        }

        NGPalQueueSet(entry->palette_index, out);
    }
}

/* === Pre-baked preset functions === */

/* Function pointers for pre-baked preset operations.
 * These are set by NGLightingRegisterPrebaked(), which is called
 * automatically by generated code in progear_assets.h. */
static NGLightingApplyStepFn g_prebaked_apply_fn = 0;
static NGLightingGetInfoFn g_prebaked_info_fn = 0;

void NGLightingRegisterPrebaked(NGLightingApplyStepFn apply_fn, NGLightingGetInfoFn info_fn) {
    g_prebaked_apply_fn = apply_fn;
    g_prebaked_info_fn = info_fn;
}

static void apply_prebaked_step(u8 preset_id, u8 step) {
    if (g_prebaked_apply_fn) {
        g_prebaked_apply_fn(preset_id, step);
    }
}

static const NGLightingPresetInfo *get_prebaked_info(u8 preset_id) {
    if (g_prebaked_info_fn) {
        return g_prebaked_info_fn(preset_id);
    }
    return 0;
}

NGLightingLayerHandle NGLightingPushPreset(u8 preset_id, u16 fade_frames) {
    if (g_lighting.prebaked_handle != NG_LIGHTING_INVALID) {
        return NG_LIGHTING_INVALID;
    }

    const NGLightingPresetInfo *info = get_prebaked_info(preset_id);
    if (!info) {
        return NG_LIGHTING_INVALID;
    }

    u8 fade_steps = info->fade_steps;
    if (fade_steps == 0) {
        fade_steps = 1;
    }

    if (!g_lighting.backup_valid) {
        backup_palettes();
        g_lighting.backup_valid = 1;
    }

    if (g_lighting.prebaked_gen == 0) {
        g_lighting.prebaked_gen = 1;
    }
    g_lighting.prebaked_handle = NGHandleMake(NG_LIGHTING_MAX_LAYERS, g_lighting.prebaked_gen);
    g_lighting.prebaked_preset_id = preset_id;
    g_lighting.prebaked_max_steps = fade_steps;

    if (fade_frames == 0) {
        g_lighting.prebaked_fading = 0;
        g_lighting.prebaked_current_step = fade_steps;
        apply_prebaked_step(preset_id, fade_steps);
    } else {
        g_lighting.prebaked_fading = 1;
        g_lighting.prebaked_fade_out = 0;
        g_lighting.prebaked_current_step = 0;
        g_lighting.prebaked_frames_remaining = fade_frames;
        g_lighting.prebaked_frames_per_step =
            (fade_frames >= fade_steps) ? fade_frames / (u16)fade_steps : 1;
        g_lighting.prebaked_frame_counter = 0;
        apply_prebaked_step(preset_id, 0);
    }

    return g_lighting.prebaked_handle;
}

void NGLightingPopPreset(NGLightingLayerHandle handle, u16 fade_frames) {
    /* Validate handle */
    if (handle != g_lighting.prebaked_handle) {
        return; /* Not the active preset */
    }

    if (g_lighting.prebaked_handle == NG_LIGHTING_INVALID) {
        return; /* No preset active */
    }

    if (fade_frames == 0) {
        /* Instant restore */
        restore_palettes();
        g_lighting.prebaked_handle = NG_LIGHTING_INVALID;
        g_lighting.prebaked_gen = NGHandleNextGen(g_lighting.prebaked_gen);
        g_lighting.prebaked_fading = 0;
        g_lighting.backup_valid = 0;
    } else {
        /* Start fade-out animation */
        g_lighting.prebaked_fading = 1;
        g_lighting.prebaked_fade_out = 1;
        g_lighting.prebaked_frames_remaining = fade_frames;

        /* Calculate frames per step based on current position */
        u8 steps_to_fade = g_lighting.prebaked_current_step;
        if (steps_to_fade == 0) {
            steps_to_fade = 1;
        }

        if (fade_frames >= steps_to_fade) {
            g_lighting.prebaked_frames_per_step = fade_frames / (u16)steps_to_fade;
        } else {
            g_lighting.prebaked_frames_per_step = 1;
        }
        g_lighting.prebaked_frame_counter = 0;
    }
}

u8 NGLightingUpdatePrebakedFade(void) {
    if (!g_lighting.prebaked_fading) {
        return 0;
    }

    /* Increment frame counter */
    g_lighting.prebaked_frame_counter++;

    /* Check if it's time to advance to next step */
    if (g_lighting.prebaked_frame_counter >= g_lighting.prebaked_frames_per_step) {
        g_lighting.prebaked_frame_counter = 0;

        if (g_lighting.prebaked_fade_out) {
            /* Fading out - decrement step */
            if (g_lighting.prebaked_current_step > 0) {
                g_lighting.prebaked_current_step--;
                apply_prebaked_step(g_lighting.prebaked_preset_id,
                                    g_lighting.prebaked_current_step);
            }
        } else {
            /* Fading in - increment step */
            if (g_lighting.prebaked_current_step < g_lighting.prebaked_max_steps) {
                g_lighting.prebaked_current_step++;
                apply_prebaked_step(g_lighting.prebaked_preset_id,
                                    g_lighting.prebaked_current_step);
            }
        }
    }

    /* Decrement frames remaining */
    if (g_lighting.prebaked_frames_remaining > 0) {
        g_lighting.prebaked_frames_remaining--;
    }

    /* Check if fade is complete */
    if (g_lighting.prebaked_frames_remaining == 0) {
        g_lighting.prebaked_fading = 0;

        if (g_lighting.prebaked_fade_out) {
            /* Fade-out complete - restore original palettes */
            restore_palettes();
            g_lighting.prebaked_handle = NG_LIGHTING_INVALID;
            g_lighting.prebaked_gen = NGHandleNextGen(g_lighting.prebaked_gen);
            g_lighting.backup_valid = 0;
        } else {
            /* Fade-in complete - snap to final step */
            apply_prebaked_step(g_lighting.prebaked_preset_id, g_lighting.prebaked_max_steps);
        }
        return 0;
    }

    return 1;
}

u8 NGLightingIsPrebakedFading(void) {
    return g_lighting.prebaked_fading;
}

u8 NGLightingGetActivePreset(void) {
    if (g_lighting.prebaked_handle != NG_LIGHTING_INVALID) {
        return g_lighting.prebaked_preset_id;
    }
    return 0xFF;
}
