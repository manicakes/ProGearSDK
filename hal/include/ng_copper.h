/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file ng_copper.h
 * @brief NeoCopper - bare-metal 68000 ASM raster command-list engine.
 *
 * Executes a double-buffered command list directly inside the Level 2 LSPC
 * Timer ISR in crt0.s without C callback overhead. Multiple commands with
 * wait == 0 execute back-to-back on the exact same scanline, enabling:
 * - Per-scanline backdrop/palette gradients (0 sprites)
 * - 1-write sticky-chained sprite H-scroll, Y-scroll, and SCB2 shrink (OutRun
 *   roads, perspective floors, water reflections, waving curtains)
 * - Mid-frame hardware Palette Bank 0/1 flips (512 simultaneous palettes)
 * - Mid-frame hardware Shadow toggles (volumetric light/shadow curtains)
 *
 * Usage:
 * @code
 * static NGCopperCmd copper_buf[2][256];
 * static NGCopperList copper;
 *
 * NGCopperListInit(&copper, copper_buf[0], copper_buf[1], 256);
 *
 * // Each frame (during active display):
 * NGCopperBegin(&copper, 0, NG_COPPER_RESET_PALBANK | NG_COPPER_RESET_SHADOW);
 * NGCopperSetBackdrop(&copper, sky_color);
 * NGCopperAdvanceLines(&copper, 104);
 * NGCopperSetPalBank(&copper, 1);
 * NGCopperSetSpriteX(&copper, road_first, x);
 * NGCopperAdvanceLines(&copper, 2);
 * ...
 * NGCopperCommit(&copper); // Atomic VBlank swap
 * @endcode
 */

#ifndef NG_COPPER_H
#define NG_COPPER_H

#include <ng_types.h>
#include <ng_color.h>
#include <ng_sprite.h>

/**
 * @defgroup copper NeoCopper Raster Engine
 * @ingroup hal
 * @brief Bare-metal 68000 ASM scanline command-list raster engine.
 * @{
 */

/** @name Command Opcodes (matched by crt0.s _timer ISR) */
/** @{ */
#define NG_COPPER_OP_END     0 /**< End of list for this frame */
#define NG_COPPER_OP_VRAM    1 /**< Write val to VRAM[addr] (SCB1-4 / Fix) */
#define NG_COPPER_OP_PAL     2 /**< Write val to Palette RAM[addr & 0x1FFE] */
#define NG_COPPER_OP_PALBANK 3 /**< Switch Palette Bank (val: 0=Bank0, 1=Bank1) */
#define NG_COPPER_OP_SHADOW  4 /**< Toggle Hardware Shadow (val: 0=OFF, 1=ON) */
#define NG_COPPER_OP_WAIT    5 /**< Pure scanline delay (no hardware write) */
/** @} */

/** @name VBlank Auto-Reset Flags */
/** @{ */
#define NG_COPPER_RESET_NONE    0x00 /**< Do not alter palbank/shadow at VBlank */
#define NG_COPPER_RESET_PALBANK 0x01 /**< Reset to Palette Bank 0 at VBlank */
#define NG_COPPER_RESET_SHADOW  0x02 /**< Reset Hardware Shadow OFF at VBlank */
/** @} */

/** Scanlines from VBlank IRQ to active display line 0 on NeoGeo LSPC */
#define NG_COPPER_VBLANK_LINES 40

/** LSPC pixel-clock ticks per scanline (6 MHz / 15.625 kHz) */
#define NG_COPPER_TICKS_PER_LINE 384u

/** Max scanlines encoded in a single 16-bit wait field (160 * 384 = 61,440 < 65,536) */
#define NG_COPPER_MAX_WAIT_LINES 160u

/**
 * Single 8-byte NeoCopper command read directly by crt0.s _timer ISR.
 * Layout MUST stay packed at 8 bytes (op@+0, addr@+2, val@+4, wait@+6).
 */
typedef struct {
    u16 op;   /**< Opcode (NG_COPPER_OP_*) */
    u16 addr; /**< VRAM address or Palette RAM byte offset (0x0000..0x1FFE) */
    u16 val;  /**< 16-bit value to write */
    u16 wait; /**< Timer ticks until next op (0 = run next op immediately on same scanline) */
} NGCopperCmd;

/**
 * Double-buffered NeoCopper command-list builder.
 */
typedef struct {
    NGCopperCmd *buf[2]; /**< Caller-provided front/back command arrays */
    u16 capacity;        /**< Maximum commands per buffer (including OP_END) */
    u16 write_idx;       /**< Commands written to current back buffer */
    u8 back_buf;         /**< Buffer index currently being built (0 or 1) */
    u8 start_line;       /**< Active display line (0..223) of first command */
    u8 vb_reset_flags;   /**< NG_COPPER_RESET_* flags applied at VBlank */
} NGCopperList;

/** @name Lifecycle */
/** @{ */

/**
 * Initialize a double-buffered NeoCopper list with caller-owned storage.
 *
 * @param list     List handle to initialize
 * @param buf0     First command buffer (at least capacity entries)
 * @param buf1     Second command buffer (at least capacity entries)
 * @param capacity Number of NGCopperCmd entries in each buffer (>= 2)
 */
void NGCopperListInit(NGCopperList *list, NGCopperCmd *buf0, NGCopperCmd *buf1, u16 capacity);

/**
 * Begin building next frame's raster command list into the back buffer.
 *
 * @param list           Initialized list
 * @param start_line     First display scanline (0..223) where commands start firing
 * @param vb_reset_flags Bitmask of NG_COPPER_RESET_* applied automatically at VBlank
 */
void NGCopperBegin(NGCopperList *list, u8 start_line, u8 vb_reset_flags);

/**
 * Finalize the back buffer (appending NG_COPPER_OP_END) and schedule an atomic
 * double-buffer swap on the next VBlank. Automatically enables the LSPC timer.
 *
 * @param list List built since NGCopperBegin()
 */
void NGCopperCommit(NGCopperList *list);

/**
 * Stop NeoCopper execution immediately, disable the LSPC timer, and restore
 * Palette Bank 0 and normal shadow state if auto-reset flags were active.
 */
void NGCopperDisable(void);

/**
 * Pause or resume NeoCopper without discarding the active list.
 * Called automatically by NGEnginePause() / NGEngineResume() so pause menus
 * render cleanly in Palette Bank 0 with no mid-frame VRAM interference.
 *
 * @param paused 1 to pause, 0 to resume
 */
void NGCopperSetPaused(u8 paused);

/**
 * Check whether a NeoCopper list is currently active.
 * @return 1 if active, 0 otherwise
 */
u8 NGCopperIsActive(void);
/** @} */

/** @name Command Emitters (inlined for tight per-scanline copper loops) */
/** @{ */

/**
 * Append a raw command to execute on the current scanline (wait = 0).
 *
 * @param list List being built
 * @param op   NG_COPPER_OP_*
 * @param addr Target VRAM address or palette byte offset
 * @param val  16-bit value
 * @return 1 on success, 0 if buffer full (leaves room for OP_END)
 */
static inline u8 NGCopperEmit(NGCopperList *list, u16 op, u16 addr, u16 val) {
    if (!list || !list->buf[list->back_buf] || list->capacity < 2) {
        return 0;
    }
    if ((u16)(list->write_idx + 1u) >= list->capacity) {
        return 0;
    }

    NGCopperCmd *cmd = &list->buf[list->back_buf][list->write_idx++];
    cmd->op = op;
    cmd->addr = addr;
    cmd->val = val;
    cmd->wait = 0;
    return 1;
}

/**
 * Advance the raster beam by the given number of scanlines before the next
 * command executes. Automatically splits delays > 160 lines into chained hops.
 *
 * @param list      List being built
 * @param scanlines Number of scanlines to wait (>= 1)
 * @return 1 on success, 0 if buffer full
 */
static inline u8 NGCopperAdvanceLines(NGCopperList *list, u16 scanlines) {
    if (!list || !list->buf[list->back_buf] || scanlines == 0) {
        return 0;
    }

    u16 remaining = scanlines;

    if (list->write_idx > 0) {
        NGCopperCmd *prev = &list->buf[list->back_buf][list->write_idx - 1u];
        if (prev->wait == 0) {
            u16 chunk =
                (remaining > NG_COPPER_MAX_WAIT_LINES) ? NG_COPPER_MAX_WAIT_LINES : remaining;
            prev->wait = (u16)(chunk * NG_COPPER_TICKS_PER_LINE);
            remaining = (u16)(remaining - chunk);
        }
    }

    while (remaining > 0) {
        u16 chunk = (remaining > NG_COPPER_MAX_WAIT_LINES) ? NG_COPPER_MAX_WAIT_LINES : remaining;
        if (!NGCopperEmit(list, NG_COPPER_OP_WAIT, 0, 0)) {
            return 0;
        }
        list->buf[list->back_buf][list->write_idx - 1u].wait =
            (u16)(chunk * NG_COPPER_TICKS_PER_LINE);
        remaining = (u16)(remaining - chunk);
    }

    return 1;
}

/**
 * Write a 16-bit value to any NeoGeo VRAM address (SCB1..4 or Fix layer).
 */
static inline u8 NGCopperSetVRAM(NGCopperList *list, u16 vram_addr, u16 val) {
    return NGCopperEmit(list, NG_COPPER_OP_VRAM, vram_addr, val);
}

/**
 * Set a sprite's X position (SCB4) on the current scanline.
 * For sticky-chained strips (NG_GRAPHIC_CHAIN_ON), updating the head sprite
 * shifts the entire multi-column strip in 1 single VRAM write.
 */
static inline u8 NGCopperSetSpriteX(NGCopperList *list, u16 sprite_idx, s16 screen_x) {
    return NGCopperEmit(list, NG_COPPER_OP_VRAM, (u16)(NG_SCB4_BASE + sprite_idx),
                        NGSpriteSCB4(screen_x));
}

/**
 * Set a sprite's Y position and tile height (SCB3) on the current scanline.
 */
static inline u8 NGCopperSetSpriteY(NGCopperList *list, u16 sprite_idx, s16 screen_y, u8 height) {
    return NGCopperEmit(list, NG_COPPER_OP_VRAM, (u16)(NG_SCB3_BASE + sprite_idx),
                        NGSpriteSCB3(screen_y, height));
}

/**
 * Set a sprite's hardware shrink register (SCB2) on the current scanline.
 *
 * @param sprite_idx    Hardware sprite index
 * @param h_shrink_4bit Horizontal shrink (0..15, 15 = 16px full width)
 * @param v_shrink_8bit Vertical shrink (0..255, 255 = full height)
 */
static inline u8 NGCopperSetSpriteShrink(NGCopperList *list, u16 sprite_idx, u8 h_shrink_4bit,
                                         u8 v_shrink_8bit) {
    u16 shrink = (u16)(((u16)(h_shrink_4bit & 0x0Fu) << 8) | v_shrink_8bit);
    return NGCopperEmit(list, NG_COPPER_OP_VRAM, (u16)(NG_SCB2_BASE + sprite_idx), shrink);
}

/**
 * Set a single color in the active Palette RAM bank on the current scanline.
 */
static inline u8 NGCopperSetPalColor(NGCopperList *list, u8 palette, u8 color_idx, NGColor color) {
    u16 byte_off = (u16)((((u16)palette << 4) | (color_idx & 0x0Fu)) << 1);
    return NGCopperEmit(list, NG_COPPER_OP_PAL, (u16)(byte_off & 0x1FFEu), color);
}

/**
 * Set the display backdrop color (0x401FFE) on the current scanline.
 */
static inline u8 NGCopperSetBackdrop(NGCopperList *list, NGColor color) {
    return NGCopperEmit(list, NG_COPPER_OP_PAL, 0x1FFEu, color);
}

/**
 * Switch the hardware Palette RAM bank (0 or 1) on the current scanline.
 * Enables 512 simultaneous palettes (7,680+ colors) on screen at 1-cycle cost.
 */
static inline u8 NGCopperSetPalBank(NGCopperList *list, u8 bank) {
    return NGCopperEmit(list, NG_COPPER_OP_PALBANK, 0, bank ? 1u : 0u);
}

/**
 * Enable or disable hardware global screen shadow on the current scanline.
 * Creates instant mid-frame shadow curtains or volumetric light bands.
 */
static inline u8 NGCopperSetShadow(NGCopperList *list, u8 enabled) {
    return NGCopperEmit(list, NG_COPPER_OP_SHADOW, 0, enabled ? 1u : 0u);
}
/** @} */

/** @} */ /* end of copper group */

#endif /* NG_COPPER_H */
