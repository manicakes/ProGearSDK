/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file ng_sprite.c
 * @brief Low-level NeoGeo sprite hardware abstraction.
 *
 * Implements VRAM/SCB write patterns used by actor, backdrop, terrain,
 * and UI modules. Uses optimized indexed addressing for performance.
 */

#include <ng_sprite.h>
#include <ng_hardware.h>
#include <ng_interrupt.h>

/* ============================================================
 * SCB1: Tile Column Writing
 *
 * The per-row streaming writers (NGSpriteTileBegin/Write/WriteRaw/WriteEmpty/
 * PadTo32) are static inline in ng_sprite.h so the VRAM base register stays
 * loaded across a column instead of being reloaded on every write.
 * ============================================================ */

/* ============================================================
 * SCB2: Shrink Values
 * ============================================================ */

void NGSpriteShrinkSet(u16 first_sprite, u8 count, u16 shrink) {
    if (count == 0)
        return;

    u16 sr = NGInterruptDisable();
    NG_VRAM_DECLARE_BASE();
    NG_VRAM_SETUP_FAST(NG_SCB2_BASE + first_sprite, 1);

    u8 h_shrink_8 = (u8)(shrink >> 8); /* Full 8-bit horizontal (0-255, 255=16px) */
    u8 v_shrink = (u8)(shrink & 0xFF); /* 8-bit vertical */

    /* Hardware 4-bit horizontal shrink h (0..15) renders width = h + 1 pixels
     * (1..16 px). Convert 8-bit scale shrink (0..255 -> 1..16 px) to 4.4 fixed-point
     * hardware h (0x00 = 0.0 -> 1px, 0x70 = 7.0 -> 8px, 0xF0 = 15.0 -> 16px). */
    u8 h_fp4 = (h_shrink_8 >= 15) ? (u8)(h_shrink_8 - 15) : 0;

    /* Single sprite: round to nearest 4-bit hardware shrink */
    if (count == 1) {
        u8 h = (u8)((h_fp4 + 8) >> 4);
        if (h > 15)
            h = 15;
        u16 scb2 = (u16)(((u16)h << 8) | v_shrink);
        NG_VRAM_WRITE_FAST(scb2);
        NGInterruptRestore(sr);
        return;
    }

    /* Distribute 4.4 horizontal shrink across sprites using Bresenham error
     * accumulation with modulus 16 (matching the 4 fractional bits of h_fp4).
     * See: https://wiki.neogeodev.org/index.php?title=Scaling_sprite_groups */
    u8 base_h = (u8)(h_fp4 >> 4); /* Integer part (0-15) */
    u8 frac = (u8)(h_fp4 & 0x0F); /* Fractional part (0-15, over 16) */
    u8 error = 8;                 /* Start centered (16 / 2) for balanced spacing */

    for (u8 i = 0; i < count; i++) {
        u8 h = base_h;
        error = (u8)(error + frac);
        if (error >= 16) {
            error = (u8)(error - 16);
            if (h < 15)
                h++;
        }
        u16 scb2 = (u16)(((u16)h << 8) | v_shrink);
        NG_VRAM_WRITE_FAST(scb2);
    }
    NGInterruptRestore(sr);
}

/* ============================================================
 * SCB3: Y Position and Height
 * ============================================================ */

void NGSpriteYSet(u16 sprite_idx, s16 screen_y, u8 height) {
    u16 sr = NGInterruptDisable();
    NG_VRAM_DECLARE_BASE();
    NG_VRAM_SETUP_FAST(NG_SCB3_BASE + sprite_idx, 1);
    NG_VRAM_WRITE_FAST(NGSpriteSCB3(screen_y, height));
    NGInterruptRestore(sr);
}

void NGSpriteYSetChain(u16 first_sprite, u8 count, s16 screen_y, u8 height) {
    if (count == 0)
        return;
    u16 sr = NGInterruptDisable();
    NG_VRAM_DECLARE_BASE();
    NG_VRAM_SETUP_FAST(NG_SCB3_BASE + first_sprite, 1);
    NG_VRAM_WRITE_FAST(NGSpriteSCB3(screen_y, height));
    if (count > 1) {
        NG_VRAM_FILL_FAST(NGSpriteSCB3Sticky(), count - 1);
    }
    NGInterruptRestore(sr);
}

void NGSpriteYSetUniform(u16 first_sprite, u8 count, s16 screen_y, u8 height) {
    if (count == 0)
        return;
    u16 sr = NGInterruptDisable();
    NG_VRAM_DECLARE_BASE();
    NG_VRAM_SETUP_FAST(NG_SCB3_BASE + first_sprite, 1);
    NG_VRAM_FILL_FAST(NGSpriteSCB3(screen_y, height), count);
    NGInterruptRestore(sr);
}

/* ============================================================
 * SCB4: X Positions
 * ============================================================ */

void NGSpriteXSet(u16 sprite_idx, s16 screen_x) {
    u16 sr = NGInterruptDisable();
    NG_VRAM_DECLARE_BASE();
    NG_VRAM_SETUP_FAST(NG_SCB4_BASE + sprite_idx, 1);
    NG_VRAM_WRITE_FAST(NGSpriteSCB4(screen_x));
    NGInterruptRestore(sr);
}

void NGSpriteXSetSpaced(u16 first_sprite, u8 count, s16 base_x, s16 spacing) {
    if (count == 0)
        return;
    u16 sr = NGInterruptDisable();
    NG_VRAM_DECLARE_BASE();
    NG_VRAM_SETUP_FAST(NG_SCB4_BASE + first_sprite, 1);
    s16 x = base_x;
    for (u8 col = 0; col < count; col++) {
        NG_VRAM_WRITE_FAST(NGSpriteSCB4(x));
        x += spacing;
    }
    NGInterruptRestore(sr);
}

/* NGSpriteXBegin / NGSpriteXWriteNext are static inline in ng_sprite.h so the
 * VRAM base register persists across a batch of X writes. */

/* ============================================================
 * Combined High-Level Operations
 * ============================================================ */

void NGSpriteSetupStrip(u16 first_sprite, u8 num_cols, s16 screen_x, s16 screen_y, u8 height,
                        u16 shrink) {
    NGSpriteShrinkSet(first_sprite, num_cols, shrink);
    NGSpriteYSetChain(first_sprite, num_cols, screen_y, height);
    NGSpriteXSet(first_sprite, screen_x);
}

void NGSpriteSetupGrid(u16 first_sprite, u8 num_cols, s16 screen_x, s16 screen_y, u8 height,
                       s16 tile_width, u16 shrink) {
    NGSpriteShrinkSet(first_sprite, num_cols, shrink);
    NGSpriteYSetUniform(first_sprite, num_cols, screen_y, height);
    NGSpriteXSetSpaced(first_sprite, num_cols, screen_x, tile_width);
}
