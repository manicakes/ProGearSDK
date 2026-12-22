/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file ng_sprite.h
 * @brief Low-level NeoGeo hardware sprite utilities.
 *
 * This module provides shared constants and inline functions for
 * manipulating NeoGeo sprite hardware. Used internally by actor,
 * tilemap, parallax, and UI modules.
 *
 * @section scb Sprite Control Blocks (SCB)
 * NeoGeo sprites are controlled via four SCB regions in VRAM:
 * - SCB1: Tile indices and attributes (palette, flip bits)
 * - SCB2: Shrink values (horizontal and vertical scaling)
 * - SCB3: Y position and sprite height
 * - SCB4: X position
 *
 * @section coords Coordinate System
 * The NeoGeo uses an inverted Y coordinate for sprites:
 * - Hardware Y 496 = screen top (Y=0)
 * - Hardware Y decreases as screen Y increases
 * - Values wrap at 512 (9-bit field)
 */

#ifndef NG_SPRITE_H
#define NG_SPRITE_H

#include <ng_types.h>
#include <ng_hardware.h>
#include <ng_interrupt.h>

/**
 * @defgroup sprite Sprite Hardware
 * @ingroup hal
 * @brief Low-level Sprite Control Block (SCB) operations.
 * @{
 */

/** @name SCB Register Addresses */
/** @{ */

/** SCB1: Tile index (16-bit) + attributes (16-bit) per row, 64 bytes per sprite */
#define NG_SCB1_BASE 0x0000

/** SCB2: Shrink value (upper nibble=H, lower byte=V), 1 word per sprite */
#define NG_SCB2_BASE 0x8000

/** SCB3: Y position (bits 15-7) | sticky (bit 6) | height (bits 5-0) */
#define NG_SCB3_BASE 0x8200

/** SCB4: X position (bits 15-7), 1 word per sprite */
#define NG_SCB4_BASE 0x8400
/** @} */

/** @name Constants */
/** @{ */

/** Full-size shrink value (no scaling): h_shrink=255, v_shrink=255 */
#define NG_SPRITE_SHRINK_NONE 0xFFFF

/** Sticky bit for SCB3 (sprite inherits Y/height from previous sprite) */
#define NG_SPRITE_STICKY_BIT 0x40

/** Maximum normal sprite height in tiles */
#define NG_SPRITE_MAX_HEIGHT 32

/** Hardware wraparound height (33 = infinite 512px vertical wrap of all 32 SCB1 slots) */
#define NG_SPRITE_HEIGHT_WRAP 33

/** Hardware auto-animation modes (SCB1 attribute bits 3-2) */
#define NG_SPRITE_AUTOANIM_NONE 0 /**< Disabled */
#define NG_SPRITE_AUTOANIM_4    1 /**< 4-frame hardware cycle (tile aligned to 4) */
#define NG_SPRITE_AUTOANIM_8    2 /**< 8-frame hardware cycle (tile aligned to 8) */
/** @} */

/** @name Inline Utility Functions */
/** @{ */

/**
 * Convert screen Y coordinate to NeoGeo hardware Y value.
 *
 * NeoGeo sprites use inverted Y: 496 at screen top, decreasing downward.
 * Values wrap at 512 (9-bit field).
 *
 * @param screen_y Screen Y coordinate (0 = top of screen)
 * @return Hardware Y value (9-bit, 0-511)
 */
static inline s16 NGSpriteScreenToHardwareY(s16 screen_y) {
    return (s16)((496 - screen_y) & 0x1FF);
}

/**
 * Calculate adjusted sprite height for zoom/shrink.
 *
 * When sprites are shrunk vertically, fewer tile rows are visible.
 * This calculates the actual number of rows needed to fill the
 * display area without garbage pixels.
 *
 * @param rows Original height in tiles (1-32)
 * @param v_shrink Vertical shrink value (0-255, 255 = full size)
 * @return Adjusted height in tiles (1-32)
 */
static inline u8 NGSpriteAdjustedHeight(u8 rows, u8 v_shrink) {
    /* Ceiling division by 256: ((rows * (v_shrink + 1)) + 255) >> 8.
     * Exact for v_shrink=255 (returns rows) and avoids slow 68000 division. */
    u16 adjusted = (u16)(((u16)rows * ((u16)v_shrink + 1) + 255) >> 8);
    if (adjusted < 1)
        adjusted = 1;
    if (adjusted > NG_SPRITE_MAX_HEIGHT)
        adjusted = NG_SPRITE_MAX_HEIGHT;
    return (u8)adjusted;
}

/**
 * Calculate SCB3 value for a sprite.
 *
 * SCB3 format: Y position (bits 15-7) | sticky (bit 6) | height (bits 5-0)
 *
 * @param screen_y Screen Y coordinate (0 = top of screen)
 * @param height Sprite height in tiles (1-32)
 * @return SCB3 value ready to write to VRAM
 */
static inline u16 NGSpriteSCB3(s16 screen_y, u8 height) {
    s16 hw_y = NGSpriteScreenToHardwareY(screen_y);
    return (u16)(((u16)hw_y << 7) | (height & 0x3F));
}

/**
 * Get SCB3 sticky value for chained sprites.
 *
 * Sprites with the sticky bit set inherit Y position and height
 * from the previous sprite. Used for multi-column actors.
 *
 * @return SCB3 value with only sticky bit set
 */
static inline u16 NGSpriteSCB3Sticky(void) {
    return NG_SPRITE_STICKY_BIT;
}

/**
 * Calculate SCB4 value for a sprite.
 *
 * SCB4 format: X position in bits 15-7 (9-bit value shifted left 7)
 *
 * @param screen_x Screen X coordinate
 * @return SCB4 value ready to write to VRAM
 */
static inline u16 NGSpriteSCB4(s16 screen_x) {
    return (u16)((screen_x & 0x1FF) << 7);
}

/**
 * Hide a range of sprites by zeroing their SCB3 values.
 *
 * Setting SCB3 to 0 makes a sprite invisible (height = 0).
 * Interrupts are held off meanwhile: a handler that moves the VRAM address
 * would leave some of them on screen. Between frames, prefer
 * NGVramQFill(NG_SCB3_BASE + first, 1, 0, count).
 *
 * @param first_sprite First sprite index to hide
 * @param count Number of sprites to hide (may span the whole sprite list)
 */
static inline void NGSpriteHideRange(u16 first_sprite, u16 count) {
    if (count == 0)
        return;
    u16 sr = NGInterruptDisable();
    NG_VRAM_DECLARE_BASE();
    NG_VRAM_SETUP_FAST(NG_SCB3_BASE + first_sprite, 1);
    NG_VRAM_CLEAR_FAST(count);
    NGInterruptRestore(sr);
}
/** @} */

/** @name SCB1: Tile Column Writing */
/** @{ */

/**
 * Begin writing tiles to a sprite's SCB1 column.
 * Sets VRAMADDR to the sprite's tile base and VRAMMOD to 1.
 * Follow with NGSpriteTileWrite() or NGSpriteTileWriteEmpty() calls.
 *
 * @param sprite_idx Hardware sprite index (0-380)
 */
static inline void NGSpriteTileBegin(u16 sprite_idx) {
    NG_VRAM_DECLARE_BASE();
    NG_VRAM_SETUP_FAST(NG_SCB1_BASE + (sprite_idx * 64), 1);
}

/**
 * Write one tile entry (index + attributes) to current column.
 * Auto-advances to next row. Requires prior NGSpriteTileBegin().
 *
 * @param tile_idx  C-ROM tile index (0-65535)
 * @param palette   Palette index (0-255)
 * @param h_flip    Horizontal flip (0=normal, 1=flipped)
 * @param v_flip    Vertical flip (0=normal, 1=flipped)
 */
static inline void NGSpriteTileWrite(u16 tile_idx, u8 palette, u8 h_flip, u8 v_flip) {
    NG_VRAM_DECLARE_BASE();
    NG_VRAM_WRITE_FAST(tile_idx);
    u16 attr = ((u16)palette << 8);
    if (h_flip)
        attr |= 0x01;
    if (v_flip)
        attr |= 0x02;
    NG_VRAM_WRITE_FAST(attr);
}

/**
 * Write one tile entry with full 20-bit C-ROM addressing and auto-animation.
 * Auto-advances to next row. Requires prior NGSpriteTileBegin().
 *
 * @param tile_idx   20-bit C-ROM tile index (0-1048575)
 * @param palette    Palette index (0-255)
 * @param auto_anim  NG_SPRITE_AUTOANIM_NONE / _4 / _8
 * @param h_flip     Horizontal flip (0=normal, 1=flipped)
 * @param v_flip     Vertical flip (0=normal, 1=flipped)
 */
static inline void NGSpriteTileWrite20(u32 tile_idx, u8 palette, u8 auto_anim, u8 h_flip,
                                       u8 v_flip) {
    NG_VRAM_DECLARE_BASE();
    NG_VRAM_WRITE_FAST((u16)(tile_idx & 0xFFFFu));
    u16 attr =
        (u16)(((u16)palette << 8) | (((u16)(tile_idx >> 16) & 0x0Fu) << 4) |
              (((u16)auto_anim & 0x03u) << 2) | (v_flip ? 0x02u : 0u) | (h_flip ? 0x01u : 0u));
    NG_VRAM_WRITE_FAST(attr);
}

/**
 * Write a pre-packed 32-bit SCB1 tile entry (from progear_assets.py) with a palette.
 * Upper 16 bits hold tile[15:0]; lower 8 bits hold (tile[19:16]<<4 | auto_anim<<2 | vflip<<1 | hflip).
 *
 * @param scb1_entry Pre-packed 32-bit SCB1 entry
 * @param palette    Palette index (0-255)
 */
static inline void NGSpriteTileWriteSCB1(u32 scb1_entry, u8 palette) {
    NG_VRAM_DECLARE_BASE();
    NG_VRAM_WRITE_FAST((u16)(scb1_entry >> 16));
    NG_VRAM_WRITE_FAST((u16)(((u16)palette << 8) | (u8)scb1_entry));
}

/**
 * Write one raw tile entry (pre-computed index and attributes).
 * For cases where attributes are already calculated (e.g., tilemap lookup).
 *
 * @param tile_idx  C-ROM tile index
 * @param attr      Pre-computed attribute word (palette<<8 | flip bits)
 */
static inline void NGSpriteTileWriteRaw(u16 tile_idx, u16 attr) {
    NG_VRAM_DECLARE_BASE();
    NG_VRAM_WRITE_FAST(tile_idx);
    NG_VRAM_WRITE_FAST(attr);
}

/**
 * Write an empty tile slot (tile 0, no attributes).
 */
static inline void NGSpriteTileWriteEmpty(void) {
    NG_VRAM_DECLARE_BASE();
    NG_VRAM_WRITE_FAST(0);
    NG_VRAM_WRITE_FAST(0);
}

/**
 * Pad remaining rows to 32 with empty tiles.
 * Call after writing all visible rows to clear unused slots.
 *
 * @param rows_written Number of rows already written (0-32)
 */
static inline void NGSpriteTilePadTo32(u8 rows_written) {
    if (rows_written >= 32)
        return;
    NG_VRAM_DECLARE_BASE();
    u8 remaining = (u8)(32 - rows_written);
    NG_VRAM_CLEAR_FAST(remaining * 2);
}
/** @} */

/** @name SCB2: Shrink Values */
/** @{ */

/**
 * Set shrink values for a range of consecutive sprites with smooth scaling.
 *
 * Distributes horizontal shrink across sprites using error accumulation
 * to achieve finer scaling granularity than hardware's native 4-bit limit.
 * This prevents visible stepping when scaling multi-column sprites.
 *
 * @param first_sprite First hardware sprite index
 * @param count        Number of sprites to set
 * @param shrink       Packed shrink value: (h_shrink_8bit << 8) | v_shrink_8bit
 *                     - Upper byte: 8-bit horizontal shrink (distributed across columns)
 *                     - Lower byte: 8-bit vertical shrink (applied uniformly)
 *                     - 0xFFFF = full size, 0x0000 = invisible
 *
 * @note For smooth scaling, pass full 8-bit precision in upper byte.
 *       The function distributes this across columns for sub-sprite-width
 *       scaling steps. See: wiki.neogeodev.org/index.php?title=Scaling_sprite_groups
 */
void NGSpriteShrinkSet(u16 first_sprite, u8 count, u16 shrink);
/** @} */

/** @name SCB3: Y Position and Height */
/** @{ */

/**
 * Set Y position and height for a single sprite.
 *
 * @param sprite_idx Hardware sprite index
 * @param screen_y   Screen Y coordinate (0 = top of screen)
 * @param height     Sprite height in tiles (1-32)
 */
void NGSpriteYSet(u16 sprite_idx, s16 screen_y, u8 height);

/**
 * Set Y/height for a chained multi-column sprite.
 * First sprite is "driving" (has Y and height).
 * Subsequent sprites are "sticky" (inherit from previous).
 * Used by actors where columns share the same vertical position.
 *
 * @param first_sprite First hardware sprite index
 * @param count        Number of columns in the chain
 * @param screen_y     Screen Y coordinate
 * @param height       Sprite height in tiles
 */
void NGSpriteYSetChain(u16 first_sprite, u8 count, s16 screen_y, u8 height);

/**
 * Set same Y/height for a range of independent sprites.
 * Each sprite gets its own Y position (no sticky bit).
 * Used by backdrops and terrain where columns move independently.
 *
 * @param first_sprite First hardware sprite index
 * @param count        Number of sprites
 * @param screen_y     Screen Y coordinate
 * @param height       Sprite height in tiles
 */
void NGSpriteYSetUniform(u16 first_sprite, u8 count, s16 screen_y, u8 height);
/** @} */

/** @name SCB4: X Positions */
/** @{ */

/**
 * Set X position for a single sprite.
 *
 * @param sprite_idx Hardware sprite index
 * @param screen_x   Screen X coordinate
 */
void NGSpriteXSet(u16 sprite_idx, s16 screen_x);

/**
 * Set X positions for a range with regular spacing.
 * Computes: x[col] = base_x + col * spacing
 *
 * @param first_sprite First hardware sprite index
 * @param count        Number of sprites
 * @param base_x       X position of first sprite
 * @param spacing      Pixel spacing between sprite columns
 */
void NGSpriteXSetSpaced(u16 first_sprite, u8 count, s16 base_x, s16 spacing);

/**
 * Begin batch X position writing.
 * Sets up VRAMADDR for SCB4 and VRAMMOD for auto-increment.
 * Follow with NGSpriteXWriteNext() calls.
 *
 * @param first_sprite First hardware sprite index
 */
static inline void NGSpriteXBegin(u16 first_sprite) {
    NG_VRAM_DECLARE_BASE();
    NG_VRAM_SETUP_FAST(NG_SCB4_BASE + first_sprite, 1);
}

/**
 * Write next X position in batch sequence.
 * Requires prior NGSpriteXBegin(). Auto-advances to next sprite.
 *
 * @param screen_x Screen X coordinate
 */
static inline void NGSpriteXWriteNext(s16 screen_x) {
    NG_VRAM_DECLARE_BASE();
    NG_VRAM_WRITE_FAST(NGSpriteSCB4(screen_x));
}
/** @} */

/** @name Combined High-Level Operations */
/** @{ */

/**
 * Setup all position registers for a chained multi-column sprite strip.
 * Sets shrink (SCB2), Y position as chain (SCB3), and head X (SCB4).
 * Chained follower sprites inherit X automatically from the hardware, so
 * only first_sprite's SCB4 needs to be written.
 * Does NOT write tile data (SCB1) - call NGSpriteTile* separately.
 *
 * @param first_sprite First hardware sprite index
 * @param num_cols     Number of columns
 * @param screen_x     Screen X of leftmost column
 * @param screen_y     Screen Y position
 * @param height       Sprite height in tiles (1-32, or NG_SPRITE_HEIGHT_WRAP)
 * @param shrink       Packed shrink: (h_shrink_8bit << 8) | v_shrink_8bit
 */
void NGSpriteSetupStrip(u16 first_sprite, u8 num_cols, s16 screen_x, s16 screen_y, u8 height,
                        u16 shrink);

/**
 * Setup position registers for independent columns (non-chained).
 * Like NGSpriteSetupStrip but uses uniform Y instead of chained.
 * Used by backdrops and terrain.
 *
 * @param first_sprite First hardware sprite index
 * @param num_cols     Number of columns
 * @param screen_x     Screen X of leftmost column
 * @param screen_y     Screen Y position
 * @param height       Sprite height in tiles
 * @param tile_width   Pixel width per column
 * @param shrink       Packed shrink: (h_shrink_8bit << 8) | v_shrink_8bit
 */
void NGSpriteSetupGrid(u16 first_sprite, u8 num_cols, s16 screen_x, s16 screen_y, u8 height,
                       s16 tile_width, u16 shrink);
/** @} */

/** @} */ /* end of sprite group */

#endif /* NG_SPRITE_H */
