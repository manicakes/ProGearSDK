/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#include <ng_copper.h>
#include <ng_hardware.h>
#include <ng_interrupt.h>
#include <ng_sprite.h>

/* Shared with crt0.s _vblank and _timer bare-metal ASM handlers */
volatile const NGCopperCmd *ng_copper_ptr = 0;
const NGCopperCmd *ng_copper_front = 0;
volatile const NGCopperCmd *ng_copper_pending = 0;
volatile u32 ng_copper_start_ticks = (u32)NG_COPPER_VBLANK_LINES * NG_COPPER_TICKS_PER_LINE;
volatile u8 ng_copper_vb_flags = 0;
volatile u8 ng_copper_paused = 0;

void NGCopperListInit(NGCopperList *list, NGCopperCmd *buf0, NGCopperCmd *buf1, u16 capacity) {
    if (!list) {
        return;
    }
    list->buf[0] = buf0;
    list->buf[1] = buf1;
    list->capacity = capacity;
    list->write_idx = 0;
    list->back_buf = 0;
    list->start_line = 0;
    list->vb_reset_flags = NG_COPPER_RESET_NONE;
}

void NGCopperBegin(NGCopperList *list, u8 start_line, u8 vb_reset_flags) {
    if (!list) {
        return;
    }
    list->write_idx = 0;
    list->start_line = start_line;
    list->vb_reset_flags = vb_reset_flags;
}

void NGCopperCommit(NGCopperList *list) {
    if (!list || !list->buf[list->back_buf] || list->capacity < 2) {
        return;
    }

    NGCopperCmd *buf = list->buf[list->back_buf];
    NGCopperCmd *end = &buf[list->write_idx];
    end->op = NG_COPPER_OP_END;
    end->addr = 0;
    end->val = 0;
    end->wait = 0;

    u32 start_ticks =
        (u32)((u16)NG_COPPER_VBLANK_LINES + (u16)list->start_line) * NG_COPPER_TICKS_PER_LINE;

    u16 sr = NGInterruptDisable();
    ng_copper_start_ticks = start_ticks;
    ng_copper_vb_flags = list->vb_reset_flags;
    ng_copper_pending = buf;
    if (!NGTimerIsEnabled() && !ng_copper_paused) {
        /* Enable timer with RELOAD_WRITE only; _vblank arms the exact start countdown */
        NGTimerEnableMode(NG_LSPC_TIMER_ENABLE | NG_LSPC_TIMER_RELOAD_WRITE);
    }
    NGInterruptRestore(sr);

    /* Flip back buffer for next frame's build */
    list->back_buf ^= 1u;
    list->write_idx = 0;
}

void NGCopperDisable(void) {
    u16 sr = NGInterruptDisable();
    u8 flags = ng_copper_vb_flags;
    u8 was_active = (ng_copper_front != 0 || ng_copper_pending != 0 || ng_copper_ptr != 0) ? 1 : 0;

    ng_copper_ptr = 0;
    ng_copper_front = 0;
    ng_copper_pending = 0;
    ng_copper_vb_flags = 0;
    ng_copper_paused = 0;

    if (was_active) {
        NGTimerDisable();
    }
    if (flags & NG_COPPER_RESET_PALBANK) {
        NG_REG_PALBANK0 = 0;
    }
    if (flags & NG_COPPER_RESET_SHADOW) {
        NG_REG_NOSHADOW = 0;
    }
    NGInterruptRestore(sr);
}

void NGCopperSetPaused(u8 paused) {
    u16 sr = NGInterruptDisable();
    if (paused) {
        u8 was_active =
            (ng_copper_front != 0 || ng_copper_pending != 0 || ng_copper_ptr != 0) ? 1 : 0;
        ng_copper_paused = 1;
        ng_copper_ptr = 0;
        if (was_active) {
            NGTimerDisable();
        }
        if (ng_copper_vb_flags & NG_COPPER_RESET_PALBANK) {
            NG_REG_PALBANK0 = 0;
        }
        if (ng_copper_vb_flags & NG_COPPER_RESET_SHADOW) {
            NG_REG_NOSHADOW = 0;
        }
    } else {
        ng_copper_paused = 0;
        if (ng_copper_front != 0 || ng_copper_pending != 0) {
            NGTimerEnableMode(NG_LSPC_TIMER_ENABLE | NG_LSPC_TIMER_RELOAD_WRITE);
        }
    }
    NGInterruptRestore(sr);
}

u8 NGCopperIsActive(void) {
    return (ng_copper_front != 0 || ng_copper_pending != 0) ? 1 : 0;
}
