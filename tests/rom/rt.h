/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file rt.h
 * @brief ROM test support: checks and timings that run on an emulated console.
 *
 * Each src/test_*.c is a cartridge. It reports to run.py through writes to an
 * unused ROM address, which rt.lua watches. The writes do nothing on hardware.
 */

#ifndef RT_H
#define RT_H

#include <progear.h>
#include <progear_assets.h>

/** Print to the test log. Supports what NGTextPrintf supports, minus padding. */
void rt_print(const char *text);
void rt_print_int(s32 value);

/** Start a named group of checks. */
void rt_case(const char *name);

/** Record a check. Failures print the expression and values and fail the ROM. */
void rt_check(u8 ok, const char *expr, u16 line);
void rt_check_eq(s32 actual, s32 expected, const char *expr, u16 line);

#define RT_CHECK(cond)              rt_check((cond) ? 1 : 0, #cond, __LINE__)
#define RT_CHECK_EQ(actual, expect) rt_check_eq((s32)(actual), (s32)(expect), #actual, __LINE__)

/** Finish: report the result and stop. */
void rt_done(void) __attribute__((noreturn));

/**
 * Time a statement in 68000 cycles, interrupts included.
 * Fails if it takes more than max cycles (0 = only report).
 */
#define RT_TIME(label, max, stmt)    \
    do {                             \
        rt_time_begin();             \
        stmt;                        \
        rt_time_end((label), (max)); \
    } while (0)
void rt_time_begin(void);
void rt_time_end(const char *label, u32 max_cycles);

/**
 * Record the beam position of each write to a palette or VRAM data address.
 * rt_watch_drift() then checks writes of the values first..last: value v must
 * land (v - first) scanlines after value first, within max_pixels.
 */
void rt_watch(u32 address);
void rt_watch_drift(const char *label, u16 first, u16 last, u16 max_pixels);

/** Run whole engine frames. */
void rt_frames(u16 count);

/** Reset scene, camera and lighting between cases. */
void rt_reset(void);

/** Direct VRAM access. Only safe while no interrupt handler uses VRAM. */
u16 rt_vram_read(u16 address);
void rt_vram_write(u16 address, u16 value);

/** Sprite registers of a graphic's first column, or 0 when it has no sprites. */
u16 rt_sprite_height(const NGGraphic *g);
s16 rt_sprite_x(u16 sprite);
s16 rt_sprite_y(u16 sprite);

/** Rows on screen for an actor: 0 when it is not drawn. */
u16 rt_actor_rows(NGActorHandle actor);

#endif /* RT_H */
