/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file ng_interrupt.h
 * @brief NeoGeo interrupt handling - VBlank and Timer interrupts
 *
 * The NeoGeo has two main interrupts:
 * - Level 1 (VBlank): Fires once per frame at the start of vertical blank
 * - Level 2 (Timer): Fires when the LSPC timer reaches zero
 *
 * The timer interrupt is essential for raster effects (mid-frame changes).
 *
 * Usage for raster effects:
 * @code
 * void my_raster_handler(void) {
 *     // Change palette or scroll registers at specific scanline
 *     NGPalSet(0, 0, new_color);
 *     // Set timer for next scanline interrupt
 *     NGTimerSetReload(0x100);
 * }
 *
 * void init(void) {
 *     NGInterruptSetTimerHandler(my_raster_handler);
 *     NGTimerSetReload(0x1000); // Fire at specific scanline
 *     NGTimerEnable();
 * }
 * @endcode
 */

#ifndef NG_INTERRUPT_H
#define NG_INTERRUPT_H

#include <ng_types.h>

/**
 * @defgroup interrupt Interrupt Handling
 * @ingroup hal
 * @brief VBlank and Timer interrupt management.
 * @{
 */

/**
 * Interrupt handler function type
 */
typedef void (*NGInterruptHandler)(void);

/* ============================================================================
 * VBlank Interrupt (Level 1)
 * ========================================================================== */

/**
 * Set custom VBlank handler
 * Called once per frame at the start of vertical blank.
 * The SDK's own handler has already counted the frame when it is called.
 *
 * @param handler Function to call on VBlank, or NULL to restore default
 */
void NGInterruptSetVBlankHandler(NGInterruptHandler handler);

/** @cond INTERNAL */
extern NGInterruptHandler ng_vblank_upload;
/** @endcond */

/**
 * Get current VBlank handler
 *
 * @return Current handler, or NULL if using default
 */
NGInterruptHandler NGInterruptGetVBlankHandler(void);

/* ============================================================================
 * Timer Interrupt (Level 2)
 * ========================================================================== */

/**
 * Set custom Timer handler
 * Called when the LSPC timer reaches zero.
 * Essential for raster effects (palette/scroll changes mid-frame).
 *
 * @param handler Function to call on Timer interrupt, or NULL to disable
 */
void NGInterruptSetTimerHandler(NGInterruptHandler handler);

/**
 * Get current Timer handler
 *
 * @return Current handler, or NULL if none set
 */
NGInterruptHandler NGInterruptGetTimerHandler(void);

/* ============================================================================
 * Timer Configuration
 * ========================================================================== */

/**
 * Timer reload register address
 * The timer counts down once per pixel (6 MHz, 384 per scanline).
 */
#define NG_REG_TIMER_HIGH (*(vu16 *)0x3C0008) /**< Timer reload high 16 bits */
#define NG_REG_TIMER_LOW  (*(vu16 *)0x3C000A) /**< Timer reload low 16 bits */

/**
 * Set timer reload value (32-bit)
 * The timer counts down at 6MHz (pixel clock) and fires one tick after it has
 * reached zero, that is after value + 1 ticks. Each scanline is 384 ticks (use
 * NGTimerScanlineToReload()).
 *
 * Value must be > 4 or CPU gets flooded with interrupts.
 *
 * @param value Timer reload value (32-bit, 0x00000005 to 0xFFFFFFFF)
 */
void NGTimerSetReload(u32 value);

/**
 * Enable the timer interrupt with default mode
 * (enable + reload on TIMERLOW write + reload at VBlank).
 * Writes through the LSPCMODE shadow so auto-animation settings are preserved.
 */
void NGTimerEnable(void);

/**
 * Enable the timer interrupt with explicit LSPCMODE timer mode flags.
 * Combine NG_LSPC_TIMER_ENABLE, NG_LSPC_TIMER_RELOAD_WRITE,
 * NG_LSPC_TIMER_RELOAD_VBLANK, and NG_LSPC_TIMER_RELOAD_ZERO (auto-reload
 * every N scanlines with zero CPU reload writes).
 *
 * @param mode_flags Bitmask of NG_LSPC_TIMER_* flags
 */
void NGTimerEnableMode(u8 mode_flags);

/**
 * Disable the timer interrupt
 */
void NGTimerDisable(void);

/**
 * Check if timer is enabled
 *
 * @return 1 if enabled, 0 if disabled
 */
u8 NGTimerIsEnabled(void);

/**
 * Get the timer mode, to hand to NGTimerEnableMode() later
 *
 * @return NG_LSPC_TIMER_* flags, 0 if the timer is disabled
 */
u8 NGTimerGetMode(void);

/**
 * Convert scanline count to timer reload value
 * With NG_LSPC_TIMER_RELOAD_ZERO the timer then keeps step with the scanlines.
 *
 * @param scanlines Number of scanlines to wait (at least 1)
 * @return Timer reload value (32-bit)
 */
static inline u32 NGTimerScanlineToReload(u16 scanlines) {
    return (u32)scanlines * 384 - 1;
}

/**
 * Convenience: Set timer to fire after N scanlines
 *
 * @param scanlines Number of scanlines to wait before interrupt
 */
static inline void NGTimerSetScanline(u16 scanlines) {
    NGTimerSetReload(NGTimerScanlineToReload(scanlines));
}

/* ============================================================
 * Interrupt Masking
 * ========================================================== */

/**
 * Disable CPU interrupts (raise the 68k mask to level 7).
 *
 * Use around main-thread VRAM write sequences that must not interleave
 * with a raster timer handler: VRAMADDR is shared and write-only, so an
 * interrupt that moves it mid-sequence corrupts the remaining writes.
 * Interrupts raised while masked stay pending and fire on restore.
 *
 * @return Previous status register value for NGInterruptRestore()
 */
static inline u16 NGInterruptDisable(void) {
#ifdef __CPPCHECK__
    return 0;
#else
    u16 sr;
    __asm__ volatile("move.w %%sr,%0\n"
                     "\tori.w #0x0700,%%sr"
                     : "=d"(sr)
                     :
                     : "cc");
    return sr;
#endif
}

/**
 * Restore the CPU interrupt mask saved by NGInterruptDisable().
 *
 * @param sr Status register value returned by NGInterruptDisable()
 */
static inline void NGInterruptRestore(u16 sr) {
#ifdef __CPPCHECK__
    (void)sr;
#else
    __asm__ volatile("move.w %0,%%sr" : : "d"(sr) : "cc");
#endif
}

/** @} */ /* end of interrupt group */

#endif /* NG_INTERRUPT_H */
