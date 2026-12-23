/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file ng_interrupt.c
 * @brief NeoGeo interrupt handling implementation
 */

#include <ng_interrupt.h>
#include <ng_hardware.h>

/* Custom interrupt handlers and VBlank counters (referenced from crt0.s) */
NGInterruptHandler ng_vblank_handler = 0;
NGInterruptHandler ng_vblank_upload = 0; /* the engine's, before everything else */
NGInterruptHandler ng_timer_handler = 0;
volatile u32 ng_frame_count = 0;
volatile u32 ng_lag_count = 0;
volatile u8 ng_vblank_flag = 0;
volatile u8 ng_unattended_frames = 0;

/* Software shadow of write-only REG_LSPCMODE (0x3C0006), shared with crt0.s.
 * Reading 0x3C0006 returns the raster beam counter, NOT mode bits, so all
 * mode writes MUST go through this shadow to avoid clobbering auto-anim or
 * timer configuration bits. */
volatile u16 ng_lspcmode_shadow = 0;

/* ============================================================================
 * VBlank Interrupt
 * ========================================================================== */

void NGInterruptSetVBlankHandler(NGInterruptHandler handler) {
    ng_vblank_handler = handler;
}

NGInterruptHandler NGInterruptGetVBlankHandler(void) {
    return ng_vblank_handler;
}

/* ============================================================================
 * Timer Interrupt
 * ========================================================================== */

void NGInterruptSetTimerHandler(NGInterruptHandler handler) {
    ng_timer_handler = handler;
}

NGInterruptHandler NGInterruptGetTimerHandler(void) {
    return ng_timer_handler;
}

/* ============================================================================
 * Timer Configuration
 * ========================================================================== */

void NGTimerSetReload(u32 value) {
    /*
     * Timer is a 32-bit down-counter at 6MHz (pixel clock).
     * REG_TIMERHIGH (0x3C0008) = upper 16 bits
     * REG_TIMERLOW (0x3C000A) = lower 16 bits
     *
     * Writing to TIMERLOW triggers reload.
     * Value must be > 4 or CPU gets flooded with interrupts.
     */
    volatile u16 *timer_high = (volatile u16 *)0x3C0008;
    volatile u16 *timer_low = (volatile u16 *)0x3C000A;

    if (value < 5)
        value = 5; /* Prevent interrupt flood */

    *timer_high = (u16)(value >> 16);
    *timer_low = (u16)(value & 0xFFFF);
}

void NGTimerEnableMode(u8 mode_flags) {
    u16 sr = NGInterruptDisable();
    /* Clear any pending timer interrupt first */
    NG_REG_IRQACK = 0x0002;

    ng_lspcmode_shadow =
        (u16)((ng_lspcmode_shadow & (u16)~NG_LSPC_TIMER_MASK) | (mode_flags & NG_LSPC_TIMER_MASK));
    NG_REG_LSPCMODE = ng_lspcmode_shadow;
    NGInterruptRestore(sr);
}

void NGTimerEnable(void) {
    /* Enable: interrupt (4), reload on write (5), reload at vblank (6) */
    NGTimerEnableMode(NG_LSPC_TIMER_ENABLE | NG_LSPC_TIMER_RELOAD_WRITE |
                      NG_LSPC_TIMER_RELOAD_VBLANK);
}

void NGTimerDisable(void) {
    u16 sr = NGInterruptDisable();
    /* Clear timer bits 4-7 in shadow and write to hardware */
    ng_lspcmode_shadow = (u16)(ng_lspcmode_shadow & (u16)~NG_LSPC_TIMER_MASK);
    NG_REG_LSPCMODE = ng_lspcmode_shadow;
    NG_REG_IRQACK = 0x0002;
    NGInterruptRestore(sr);
}

u8 NGTimerIsEnabled(void) {
    return (ng_lspcmode_shadow & NG_LSPC_TIMER_ENABLE) ? 1 : 0;
}

u8 NGTimerGetMode(void) {
    return (u8)(ng_lspcmode_shadow & NG_LSPC_TIMER_MASK);
}

/* ============================================================================
 * Hardware Auto-Animation Control (via LSPCMODE shadow)
 * ========================================================================== */

void NGAutoAnimSetSpeed(u8 speed) {
    u16 sr = NGInterruptDisable();
    ng_lspcmode_shadow = (u16)((ng_lspcmode_shadow & 0x00FF) | ((u16)speed << 8));
    NG_REG_LSPCMODE = ng_lspcmode_shadow;
    NGInterruptRestore(sr);
}

void NGAutoAnimSetDisable(u8 disabled) {
    u16 sr = NGInterruptDisable();
    if (disabled) {
        ng_lspcmode_shadow |= NG_LSPC_AUTOANIM_DISABLE;
    } else {
        ng_lspcmode_shadow = (u16)(ng_lspcmode_shadow & (u16)~NG_LSPC_AUTOANIM_DISABLE);
    }
    NG_REG_LSPCMODE = ng_lspcmode_shadow;
    NGInterruptRestore(sr);
}
