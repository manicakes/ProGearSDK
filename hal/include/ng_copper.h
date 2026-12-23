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
#include <ng_hardware.h>
#include <ng_sprite.h>

/**
 * @defgroup copper NeoCopper Raster Engine
 * @ingroup hal
 * @brief Bare-metal 68000 ASM scanline command-list raster engine.
 * @{
 */

/** @name Command Opcodes: with the address, a 32-bit bus address for _timer in crt0.s */
/** @{ */
#define NG_COPPER_OP_END  0x0000 /**< End of list for this frame */
#define NG_COPPER_OP_WAIT 0x0001 /**< Nothing to write, just a wait (the write goes to ROM) */
#define NG_COPPER_OP_REG  0x003A /**< Touch the system register 0x3Axxxx */
#define NG_COPPER_OP_PAL  0x0040 /**< Write val to palette RAM[addr & 0x1FFE] */
#define NG_COPPER_OP_VRAM 0x8000 /**< Write val to VRAM[addr] (SCB1-4 / Fix) */
/** @} */

/** @name VBlank Auto-Reset Flags */
/** @{ */
#define NG_COPPER_RESET_NONE    0x00 /**< Do not alter palbank/shadow at VBlank */
#define NG_COPPER_RESET_PALBANK 0x01 /**< Reset to Palette Bank 0 at VBlank */
#define NG_COPPER_RESET_SHADOW  0x02 /**< Reset Hardware Shadow OFF at VBlank */
/** @} */

/** LSPC pixel-clock ticks per scanline (6 MHz / 15.625 kHz) */
#define NG_COPPER_TICKS_PER_LINE 384u

/** Max scanlines encoded in a single 16-bit wait field (160 * 384 = 61,440 < 65,536) */
#define NG_COPPER_MAX_WAIT_LINES 160u

/** Entries of a list that NGCopperBegin() and NGCopperCommit() need for themselves */
#define NG_COPPER_OVERHEAD 4u

/**
 * Single 8-byte NeoCopper command read directly by crt0.s _timer ISR.
 * Layout MUST stay packed at 8 bytes (op@+0, addr@+2, val@+4, wait@+6).
 *
 * The timer reloads itself when it reaches zero, so while a group of commands
 * runs, the wait that follows it is already being counted. The wait field of a
 * group's last command is therefore the wait after the NEXT group.
 */
typedef struct {
    u16 op;   /**< Opcode (NG_COPPER_OP_*) */
    u16 addr; /**< VRAM address, palette RAM byte offset or register */
    u16 val;  /**< 16-bit value to write */
    u16 wait; /**< Timer reload value, or 0 if the next command belongs to the same line */
} NGCopperCmd;

/**
 * Double-buffered NeoCopper command-list builder.
 */
typedef struct {
    NGCopperCmd *next;      /**< Where the next command goes */
    NGCopperCmd *limit;     /**< No commands from here on */
    NGCopperCmd *group_end; /**< Last command of the group before the current one */
    u16 line;               /**< Display line the next command is for */
    u16 capacity;           /**< Maximum commands per buffer (including NG_COPPER_OVERHEAD) */
    NGCopperCmd *buf[2];    /**< Caller-provided front/back command arrays */
    u8 back_buf;            /**< Buffer index currently being built (0 or 1) */
    u8 vb_reset_flags;      /**< NG_COPPER_RESET_* flags applied at VBlank */
} NGCopperList;

/** @name Lifecycle */
/** @{ */

/**
 * Initialize a double-buffered NeoCopper list with caller-owned storage.
 *
 * Every command and every wait without a command before it takes one entry, and
 * NG_COPPER_OVERHEAD entries are used by the list itself.
 *
 * @param list     List handle to initialize
 * @param buf0     First command buffer (at least capacity entries)
 * @param buf1     Second command buffer (at least capacity entries)
 * @param capacity Number of NGCopperCmd entries in each buffer (> NG_COPPER_OVERHEAD)
 */
void NGCopperListInit(NGCopperList *list, NGCopperCmd *buf0, NGCopperCmd *buf1, u16 capacity);

/**
 * Begin building next frame's raster command list into the back buffer.
 *
 * The first command of a line is written just before the line begins, while the
 * beam is off the screen. There is time for one or two commands there; each
 * further one shows about 40 pixels later.
 *
 * @param list           Initialized list
 * @param start_line     Display scanline (0..223) of the first commands
 * @param vb_reset_flags Bitmask of NG_COPPER_RESET_* applied automatically at VBlank
 */
void NGCopperBegin(NGCopperList *list, u8 start_line, u8 vb_reset_flags);

/**
 * Finalize the back buffer (appending NG_COPPER_OP_END) and schedule an atomic
 * double-buffer swap on the next VBlank, which also starts the LSPC timer.
 *
 * @param list List built since NGCopperBegin()
 */
void NGCopperCommit(NGCopperList *list);

/**
 * Open the back buffer again as it was committed before, to change values in it: that is
 * many times faster than building the list. Change only the val fields.
 *
 * The two buffers take turns, so what it holds is the list before the latest one, or the
 * latest if that has not been shown yet: list->back_buf tells which one it is. Both have to
 * have been built with the same commands.
 *
 * @param list List of which both buffers were built
 * @return Its commands, NULL if the list has no room for any. Commands follow each other in
 *         the order in which they were emitted, after the ones that NGCopperBegin() needs
 */
NGCopperCmd *NGCopperReopen(NGCopperList *list);

/** Show the list that NGCopperReopen() has opened from the next VBlank on. */
void NGCopperRecommit(NGCopperList *list);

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
 * Append a raw command to execute on the current scanline.
 *
 * @param list List being built
 * @param op   NG_COPPER_OP_*
 * @param addr Target VRAM address or palette byte offset
 * @param val  16-bit value
 * @return 1 on success, 0 if the buffer is full or the line is below the picture
 */
static inline u8 NGCopperEmit(NGCopperList *list, u16 op, u16 addr, u16 val) {
    NGCopperCmd *cmd = list->next;
    if (cmd >= list->limit) {
        return 0;
    }
    cmd->op = op;
    cmd->addr = addr;
    cmd->val = val;
    cmd->wait = 0;
    list->next = cmd + 1;
    return 1;
}

/** Continue the list the given number of lines (1..160) further down */
static inline u8 _NGCopperHop(NGCopperList *list, u16 lines) {
    if (list->next[-1].wait != 0 && !NGCopperEmit(list, NG_COPPER_OP_WAIT, 0, 0)) {
        return 0;
    }
    NGCopperCmd *last = list->next - 1;
    list->group_end->wait = (u16)(lines * NG_COPPER_TICKS_PER_LINE - 1u);
    last->wait = 0xFFFF; /* Until there is a next group */
    list->group_end = last;
    return 1;
}

/**
 * Advance the raster beam by the given number of scanlines before the next
 * command executes. Automatically splits delays > 160 lines into chained hops.
 * Commands for lines below the picture are dropped.
 *
 * @param list      List being built
 * @param scanlines Number of scanlines to wait (>= 1)
 * @return 1 on success, 0 if buffer full or the end of the picture is reached
 */
static inline u8 NGCopperAdvanceLines(NGCopperList *list, u16 scanlines) {
    u16 line = (u16)(list->line + scanlines);
    if (line >= SCREEN_HEIGHT) {
        list->line = SCREEN_HEIGHT;
        list->limit = list->next;
        return 0;
    }
    if (scanlines > NG_COPPER_MAX_WAIT_LINES) {
        if (!_NGCopperHop(list, NG_COPPER_MAX_WAIT_LINES)) {
            return 0;
        }
        scanlines = (u16)(scanlines - NG_COPPER_MAX_WAIT_LINES);
    }
    if (scanlines == 0 || !_NGCopperHop(list, scanlines)) {
        return 0;
    }
    list->line = line;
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
 * For chained strips, updating the head sprite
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
 * @param list          Command list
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
 * Enables 512 simultaneous palettes (7,680 colors) on screen.
 */
static inline u8 NGCopperSetPalBank(NGCopperList *list, u8 bank) {
    return NGCopperEmit(list, NG_COPPER_OP_REG, bank ? 0x000Eu : 0x001Eu, 0);
}

/**
 * Enable or disable hardware global screen shadow on the current scanline.
 * Creates instant mid-frame shadow curtains or volumetric light bands.
 */
static inline u8 NGCopperSetShadow(NGCopperList *list, u8 enabled) {
    return NGCopperEmit(list, NG_COPPER_OP_REG, enabled ? 0x0010u : 0x0000u, 0);
}
/** @} */

/** @} */ /* end of copper group */

#endif /* NG_COPPER_H */
