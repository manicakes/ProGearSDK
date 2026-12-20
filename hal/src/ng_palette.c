/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 *
 * Optimizations applied per NeoGeo dev wiki:
 * - Post-increment (An)+ for memory traversal
 * - Loop unrolling for fixed-size palette operations
 * - Minimized loop overhead for 16-color palettes
 */

#include <ng_hardware.h>
#include <ng_palette.h>

/* VBlank-committed palette staging queue (coalesces repeated edits per palette) */
typedef struct {
    u8 palette;
    NGColor colors[NG_PAL_SIZE];
} PalQueueEntry;

static PalQueueEntry pal_queue[NG_PAL_QUEUE_MAX];
static u8 pal_queue_slot[NG_PAL_COUNT]; /* 0 = not queued, 1..NG_PAL_QUEUE_MAX = slot + 1 */
static u8 pal_queue_count;
static u8 pal_backdrop_dirty;
static NGColor pal_backdrop_pending;

void NGPalSetColor(u8 palette, u8 index, NGColor color) {
    volatile u16 *pal = NGPalGetColorPtr(palette, index);
    *pal = color;
}

NGColor NGPalGetColor(u8 palette, u8 index) {
    volatile u16 *pal = NGPalGetColorPtr(palette, index);
    return *pal;
}

/**
 * Copy 32 bytes (16 colors) using 8 unrolled 32-bit post-increment moves.
 * Takes ~160 cycles on 68000 with zero callee-saved register spills (half the
 * time of 16 indexed word moves).
 */
static inline void pal_copy32(volatile void *dst, const volatile void *src) {
#if defined(__m68k__) && !defined(__CPPCHECK__)
    volatile void *d = dst;
    const volatile void *s = src;
    __asm__ volatile("move.l (%[s])+, (%[d])+\n\t"
                     "move.l (%[s])+, (%[d])+\n\t"
                     "move.l (%[s])+, (%[d])+\n\t"
                     "move.l (%[s])+, (%[d])+\n\t"
                     "move.l (%[s])+, (%[d])+\n\t"
                     "move.l (%[s])+, (%[d])+\n\t"
                     "move.l (%[s])+, (%[d])+\n\t"
                     "move.l (%[s])+, (%[d])+"
                     : [d] "+a"(d), [s] "+a"(s)
                     :
                     : "memory");
#else
    volatile u16 *d16 = (volatile u16 *)dst;
    const volatile u16 *s16 = (const volatile u16 *)src;
    for (u8 i = 0; i < NG_PAL_SIZE; i++) {
        d16[i] = s16[i];
    }
#endif
}

void NGPalSet(u8 palette, const NGColor colors[NG_PAL_SIZE]) {
    pal_copy32(NGPalGetPtr(palette), colors);
}

void NGPalCopy(u8 dst_palette, u8 src_palette) {
    pal_copy32(NGPalGetPtr(dst_palette), NGPalGetPtr(src_palette));
}

void NGPalFill(u8 palette, u8 start_idx, u8 count, NGColor color) {
    volatile u16 *pal = NGPalGetPtr(palette);
    for (u8 i = 0; i < count && (start_idx + i) < NG_PAL_SIZE; i++) {
        pal[start_idx + i] = color;
    }
}

void NGPalClear(u8 palette) {
    volatile u16 *pal = NGPalGetPtr(palette);
    pal[0] = NG_COLOR_REFERENCE;
    for (u8 i = 1; i < NG_PAL_SIZE; i++) {
        pal[i] = NG_COLOR_BLACK;
    }
}

void NGPalGradient(u8 palette, u8 start_idx, u8 end_idx, NGColor start_color, NGColor end_color) {
    if (start_idx >= NG_PAL_SIZE || end_idx >= NG_PAL_SIZE)
        return;
    if (start_idx > end_idx) {
        u8 tmp = start_idx;
        start_idx = end_idx;
        end_idx = tmp;
        NGColor tc = start_color;
        start_color = end_color;
        end_color = tc;
    }

    volatile u16 *pal = NGPalGetPtr(palette);
    u8 steps = end_idx - start_idx;

    if (steps == 0) {
        pal[start_idx] = start_color;
        return;
    }

    for (u8 i = 0; i <= steps; i++) {
        u8 ratio = (u8)((i * 255) / steps);
        pal[start_idx + i] = NGColorBlend(start_color, end_color, ratio);
    }
}

void NGPalFadeToColor(u8 palette, NGColor target, u8 amount) {
    if (amount > 31)
        amount = 31;
    volatile u16 *pal = NGPalGetPtr(palette);
    u8 ratio = amount * 8;
    for (u8 i = 1; i < NG_PAL_SIZE; i++) {
        pal[i] = NGColorBlend(pal[i], target, ratio);
    }
}

void NGPalBackup(u8 palette, NGColor buffer[NG_PAL_SIZE]) {
    u8 slot = pal_queue_slot[palette];
    if (slot) {
        pal_copy32(buffer, pal_queue[slot - 1].colors);
    } else {
        pal_copy32(buffer, NGPalGetPtr(palette));
    }
}

void NGPalRestore(u8 palette, const NGColor buffer[NG_PAL_SIZE]) {
    pal_copy32(NGPalGetPtr(palette), buffer);
}

NGColor *NGPalQueueAlloc(u8 palette) {
    u8 slot = pal_queue_slot[palette];
    if (slot) {
        return pal_queue[slot - 1].colors;
    }
    if (pal_queue_count >= NG_PAL_QUEUE_MAX) {
        return 0;
    }
    u8 idx = pal_queue_count++;
    pal_queue[idx].palette = palette;
    pal_queue_slot[palette] = (u8)(idx + 1);
    return pal_queue[idx].colors;
}

void NGPalQueueSet(u8 palette, const NGColor colors[NG_PAL_SIZE]) {
    NGColor *dst = NGPalQueueAlloc(palette);
    if (dst) {
        pal_copy32(dst, colors);
    } else {
        /* Queue full: fall back to immediate write so no update is dropped */
        NGPalSet(palette, colors);
    }
}

void NGPalQueueColor(u8 palette, u8 index, NGColor color) {
    if (index >= NG_PAL_SIZE)
        return;
    u8 slot = pal_queue_slot[palette];
    if (!slot) {
        if (pal_queue_count >= NG_PAL_QUEUE_MAX) {
            NGPalSetColor(palette, index, color);
            return;
        }
        u8 idx = pal_queue_count++;
        pal_queue[idx].palette = palette;
        pal_copy32(pal_queue[idx].colors, NGPalGetPtr(palette));
        pal_queue_slot[palette] = (u8)(idx + 1);
        slot = (u8)(idx + 1);
    }
    pal_queue[slot - 1].colors[index] = color;
}

void NGPalQueueBackdrop(NGColor color) {
    pal_backdrop_pending = color;
    pal_backdrop_dirty = 1;
}

void NGPalFlushVBlank(void) {
    u8 count = pal_queue_count;
    if (count > 0) {
        for (u8 i = 0; i < count; i++) {
            u8 pal = pal_queue[i].palette;
            pal_copy32(NGPalGetPtr(pal), pal_queue[i].colors);
            pal_queue_slot[pal] = 0;
        }
        pal_queue_count = 0;
    }
    if (pal_backdrop_dirty) {
        NG_REG_BACKDROP = pal_backdrop_pending;
        pal_backdrop_dirty = 0;
    }
}

void NGPalQueueClear(void) {
    for (u8 i = 0; i < pal_queue_count; i++) {
        pal_queue_slot[pal_queue[i].palette] = 0;
    }
    pal_queue_count = 0;
    pal_backdrop_dirty = 0;
}

void NGPalSetupShaded(u8 palette, NGColor base_color) {
    volatile u16 *pal = NGPalGetPtr(palette);

    pal[0] = NG_COLOR_REFERENCE;
    pal[1] = base_color;

    for (u8 i = 2; i < NG_PAL_SIZE; i++) {
        s8 darken_amount = (s8)(-((i - 1) * 2));
        pal[i] = NGColorAdjustBrightness(base_color, darken_amount);
    }
}

void NGPalSetupGrayscale(u8 palette) {
    volatile u16 *pal = NGPalGetPtr(palette);

    pal[0] = NG_COLOR_REFERENCE;

    for (u8 i = 1; i < NG_PAL_SIZE; i++) {
        u8 level = (u8)(31 - ((i - 1) * 2));
        pal[i] = NGColorGray(level);
    }
}

void NGPalSetBackdrop(NGColor color) {
    NG_REG_BACKDROP = color;
}

NGColor NGPalGetBackdrop(void) {
    return NG_REG_BACKDROP;
}

void NGPalSetBank(u8 bank) {
    if (bank) {
        NG_REG_PALBANK1 = 0;
    } else {
        NG_REG_PALBANK0 = 0;
    }
}

void NGPalSetShadow(u8 enabled) {
    if (enabled) {
        NG_REG_SHADOW = 0;
    } else {
        NG_REG_NOSHADOW = 0;
    }
}

void NGPalInitDefault(void) {
    volatile u16 *pal = NGPalGetPtr(0);

    pal[0] = NG_COLOR_REFERENCE;
    pal[1] = NG_COLOR_WHITE;
    pal[2] = NG_COLOR_BLACK;
    pal[3] = NG_COLOR_GRAY;
    pal[4] = NG_COLOR_GRAY_LIGHT;
    pal[5] = NG_COLOR_RED;
    pal[6] = NG_COLOR_GREEN;
    pal[7] = NG_COLOR_BLUE;
    pal[8] = NG_COLOR_YELLOW;
    pal[9] = NG_COLOR_CYAN;
    pal[10] = NG_COLOR_MAGENTA;
    pal[11] = NG_COLOR_ORANGE;

    for (u8 i = 12; i < NG_PAL_SIZE; i++) {
        pal[i] = NG_COLOR_BLACK;
    }
}
