/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#include <ng_copper.h>
#include <ng_hardware.h>
#include <ng_interrupt.h>
#include <ng_sprite.h>

/* From the timer's reload at the start of VBlank to the first line (39 lines and
 * a bit less), minus the time from the interrupt to the first write. Depends on every
 * instruction of _timer in crt0.s before that write: tests/rom/src/test_irq.c checks it.
 * Writes come up to 12 pixels later when the interrupt has to wait for the program. */
#define LATENCY_TICKS 22u

/* The first two waits are the same in every list, as the timer is loaded with
 * the first one before the list for the next picture is known. They only have to
 * be long enough for the VBlank interrupt to come first. */
#define INTRO_LINES 12u
#define INTRO_TICKS ((2u * INTRO_LINES * NG_COPPER_TICKS_PER_LINE - LATENCY_TICKS) / 2u)

/* Shared with crt0.s _vblank and _timer bare-metal ASM handlers */
volatile const NGCopperCmd *ng_copper_ptr = 0;     /* Next command, NULL if the list has ended */
const NGCopperCmd *ng_copper_front = 0;            /* List that runs in every picture */
volatile const NGCopperCmd *ng_copper_pending = 0; /* List to take over at the next VBlank */
volatile u8 ng_copper_primed = 0; /* The timer will be loaded with the first wait by itself */
volatile u8 ng_copper_vb_flags = 0;
volatile u8 ng_copper_paused = 0;
const u16 ng_copper_intro = INTRO_TICKS - 1u;

/* No commands until the next NGCopperBegin() */
static void close_list(NGCopperList *list) {
    list->next = 0;
    list->limit = 0;
    list->line = SCREEN_HEIGHT;
}

void NGCopperListInit(NGCopperList *list, NGCopperCmd *buf0, NGCopperCmd *buf1, u16 capacity) {
    if (!list) {
        return;
    }
    list->buf[0] = buf0;
    list->buf[1] = buf1;
    list->capacity = (buf0 && buf1 && capacity > NG_COPPER_OVERHEAD) ? capacity : 0;
    list->back_buf = 0;
    list->vb_reset_flags = NG_COPPER_RESET_NONE;
    close_list(list);
}

/* A list that has not been shown yet is replaced. The other one is in use. */
static void take_back(NGCopperList *list) {
    u16 sr = NGInterruptDisable();
    if (ng_copper_pending && ng_copper_pending == list->buf[list->back_buf ^ 1u]) {
        ng_copper_pending = 0;
        list->back_buf ^= 1u;
    }
    NGInterruptRestore(sr);
}

/* _vblank takes the list over and starts the timer */
static void show_back(NGCopperList *list) {
    u16 sr = NGInterruptDisable();
    ng_copper_vb_flags = list->vb_reset_flags;
    ng_copper_pending = list->buf[list->back_buf];
    NGInterruptRestore(sr);
    list->back_buf ^= 1u;
}

NGCopperCmd *NGCopperReopen(NGCopperList *list) {
    if (!list || list->capacity == 0) {
        return 0;
    }
    take_back(list);
    return list->buf[list->back_buf];
}

void NGCopperRecommit(NGCopperList *list) {
    if (list && list->capacity) {
        show_back(list);
    }
}

void NGCopperBegin(NGCopperList *list, u8 start_line, u8 vb_reset_flags) {
    if (!list || list->capacity == 0) {
        return;
    }

    take_back(list);
    list->vb_reset_flags = vb_reset_flags;
    list->next = list->buf[list->back_buf];
    list->limit = &list->next[list->capacity - 1u]; /* Leaves room for the end */
    list->group_end = list->next;

    NGCopperEmit(list, NG_COPPER_OP_WAIT, 0, 0);
    list->group_end->wait = 0xFFFF;
    NGCopperEmit(list, NG_COPPER_OP_WAIT, 0, 0);

    u16 lines = (u16)(39u - 2u * INTRO_LINES + start_line);
    if (lines > NG_COPPER_MAX_WAIT_LINES) {
        _NGCopperHop(list, NG_COPPER_MAX_WAIT_LINES);
        lines = (u16)(lines - NG_COPPER_MAX_WAIT_LINES);
    }
    _NGCopperHop(list, lines);
    list->line = start_line;
}

void NGCopperCommit(NGCopperList *list) {
    if (!list || !list->next) {
        return;
    }

    NGCopperCmd *end = list->next;
    end->op = NG_COPPER_OP_END;
    end->addr = 0;
    end->val = 0;
    end->wait = 0;

    show_back(list);
    close_list(list);
}

static void stop(void) {
    if (NGCopperIsActive()) {
        NGTimerDisable();
    }
    ng_copper_ptr = 0;
    ng_copper_primed = 0;
    if (ng_copper_vb_flags & NG_COPPER_RESET_PALBANK) {
        NG_REG_PALBANK0 = 0;
    }
    if (ng_copper_vb_flags & NG_COPPER_RESET_SHADOW) {
        NG_REG_NOSHADOW = 0;
    }
}

void NGCopperDisable(void) {
    u16 sr = NGInterruptDisable();
    stop();
    ng_copper_front = 0;
    ng_copper_pending = 0;
    ng_copper_vb_flags = 0;
    ng_copper_paused = 0;
    NGInterruptRestore(sr);
}

void NGCopperSetPaused(u8 paused) {
    u16 sr = NGInterruptDisable();
    if (paused && !ng_copper_paused) {
        stop();
    }
    ng_copper_paused = paused ? 1 : 0; /* _vblank starts the list again */
    NGInterruptRestore(sr);
}

u8 NGCopperIsActive(void) {
    return (ng_copper_front != 0 || ng_copper_pending != 0) ? 1 : 0;
}
