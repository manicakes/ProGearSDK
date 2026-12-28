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
 * Record the beam position of the writes to a palette or work RAM address that
 * are not zero. rt_watch_beam() checks the last one: it must have been in this
 * line, pixel first..first+tolerance (0..383, the picture is 30..349, and what
 * comes after it is before the next line).
 */
void rt_watch(u32 address);
void rt_watch_beam(const char *label, s16 line, u16 first, u16 tolerance);

/** Last value the Z80 wrote to a YM2610 register, 0xFFFF if none. Bank 0 is port
 * A, 1 is port B, and 2 counts the ADPCM-A samples started on channel 0..5. */
u16 rt_ym(u8 bank, u8 reg);

/** Run whole engine frames. */
void rt_frames(u16 count);

/** Press a button of the emulated machine for a moment: the letters of `run.py
 * --press`, such as A, S for start, T for the start of player 2, N for a coin, and M
 * for one in the second slot. Runs a few engine frames. */
void rt_press(char button);

/** Turn a switch of the emulated arcade board. */
void rt_dip(NGDipBit bit, u8 on);

/** Reset scene, camera and lighting between cases. */
void rt_reset(void);

/** Direct VRAM access. Only safe while no interrupt handler uses VRAM. */
u16 rt_vram_read(u16 address);
void rt_vram_write(u16 address, u16 value);

/** Sprite registers of a graphic's first column, or 0 when it has no sprites. */
u16 rt_sprite_height(const NGGraphic *g);
s16 rt_sprite_x(u16 sprite);
s16 rt_sprite_y(u16 sprite);

/**
 * What the sprite hardware shows, worked out from VRAM.
 *
 * rt_scan() follows the chains through all sprites. rt_tile_at() then finds the
 * tile at a screen position, of the topmost sprite in a range that is not blank
 * there. Tile numbers within a shrunk sprite are exact to about a line.
 */
void rt_scan(void);
typedef struct {
    u32 tile; /**< 0 = nothing there */
    u8 palette;
    u8 flip;
    u16 sprite;
} RtTile;
RtTile rt_tile_at(s16 x, s16 y, u16 first, u16 count);
RtTile rt_graphic_tile_at(const NGGraphic *g, s16 x, s16 y);

/** Screen X of a sprite, following its chain. */
s16 rt_scan_x(u16 sprite);

/** Most sprites on one line, after rt_scan(). The hardware draws 96. */
u16 rt_peak_load(void);

/** Tile of an asset frame, counted in tiles from its top left. */
u32 rt_asset_tile(const NGVisualAsset *asset, u16 frame, u16 col, u16 row);

/** Rows on screen for an actor: 0 when it is not drawn. */
u16 rt_actor_rows(NGActorHandle actor);

#endif /* RT_H */
