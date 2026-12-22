/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* Raster interrupts: when copper commands and timer handlers run. */

#include "rt.h"

#define PROBE NGPalGetColorPtr(255, 1)

/* The beam counter is 0x110 on the first visible line, 0x1F0 when VBlank starts */
static inline u16 beam(void) {
    return (u16)((NG_REG_LSPCMODE >> 7) & 0x1FF);
}

/* Writes just before a line are seen when the beam counter already shows it. How
 * exact they are is measured by rt_watch_beam(). */

static s16 wait_for_write(void) {
    *PROBE = 0;
    while (*PROBE == 0) {}
    return (s16)(beam() - 0x110);
}

static NGCopperCmd commands[2][256];
static NGCopperList list;

/* Lets the copper write once after the given waits, and tells when it did */
static s16 copper_write(u8 start_line, u16 hops, u16 lines_per_hop) {
    for (u8 i = 0; i < 2; i++) {
        NGCopperBegin(&list, start_line, NG_COPPER_RESET_NONE);
        for (u16 h = 0; h < hops; h++) {
            NGCopperEmit(&list, NG_COPPER_OP_WAIT, 0, 0);
            NGCopperAdvanceLines(&list, lines_per_hop);
        }
        NGCopperEmit(&list, NG_COPPER_OP_PAL, 255 * 32 + 2, 0x7FFF);
        NGCopperCommit(&list);
        NGWaitVBlank();
    }
    NGWaitVBlank();
    while (beam() >= 0x1F0) {}
    return wait_for_write();
}

static void test_copper(void) {
    NGCopperListInit(&list, commands[0], commands[1], 256);

    rt_watch(0x401FE2);

    rt_case("commands run just before the line they are for");
    for (u8 line = 0; line < 187; line = (u8)(line + 37)) {
        RT_CHECK_EQ(copper_write(line, 0, 0), line);
        rt_watch_beam("write before the line", (s16)(line - 1), 350, 14);
    }

    rt_case("many short waits take as long as a long one");
    RT_CHECK_EQ(copper_write(10, 1, 180), 190);
    rt_watch_beam("after one wait", 189, 350, 14);
    RT_CHECK_EQ(copper_write(10, 180, 1), 190);
    rt_watch_beam("after 180 waits", 189, 350, 14);

    rt_case("commands below the picture are dropped");
    NGCopperBegin(&list, 100, NG_COPPER_RESET_NONE);
    RT_CHECK_EQ(NGCopperSetBackdrop(&list, 1), 1);
    RT_CHECK_EQ(NGCopperAdvanceLines(&list, 123), 1);
    RT_CHECK_EQ(NGCopperSetBackdrop(&list, 2), 1);
    RT_CHECK_EQ(NGCopperAdvanceLines(&list, 1), 0);
    RT_CHECK_EQ(NGCopperSetBackdrop(&list, 3), 0);
    NGCopperCommit(&list);
    NGCopperDisable();
}

/* As for a road: two sprite writes and a color every other line */
static void build_road(void) {
    NGCopperBegin(&list, 0, NG_COPPER_RESET_NONE);
    for (u8 i = 0; i < 84; i++) {
        NGCopperSetSpriteX(&list, 100, (s16)(i - 20));
        NGCopperSetSpriteY(&list, 100, 100, 8);
        NGCopperSetBackdrop(&list, i);
        NGCopperAdvanceLines(&list, 2);
    }
    NGCopperCommit(&list);
}

static void test_copper_speed(void) {
    rt_case("building and running a list");
    RT_TIME("build 252 commands", 60000, build_road());
    u32 end = NGGetFrameCount() + 2;
    u32 with = 0, without = 0;
    NGWaitVBlank();
    while (NGGetFrameCount() < end)
        with++;
    NGCopperDisable();
    NGWaitVBlank();
    end = NGGetFrameCount() + 1;
    while (NGGetFrameCount() < end)
        without++;
    RT_CHECK(with > without * 80 / 100);
    rt_print_int((s32)(with * 100 / without));
    rt_print("% of the time left to the program\n");
}

static volatile u16 timer_calls;

static void on_timer(void) {
    timer_calls++;
}

static void test_timer(void) {
    rt_case("a timer set to one line keeps step with the lines");
    NGInterruptSetTimerHandler(on_timer);
    NGWaitVBlank();
    NGTimerSetScanline(1);
    NGTimerEnableMode(NG_LSPC_TIMER_ENABLE | NG_LSPC_TIMER_RELOAD_WRITE |
                      NG_LSPC_TIMER_RELOAD_ZERO);
    NGTimerSetScanline(1);
    for (u8 i = 0; i < 10; i++)
        NGWaitVBlank();
    u16 calls = timer_calls;
    for (u8 i = 0; i < 20; i++)
        NGWaitVBlank();
    calls = (u16)(timer_calls - calls);
    RT_CHECK(calls >= 20 * 264 - 1 && calls <= 20 * 264 + 1);
    NGTimerDisable();
    NGInterruptSetTimerHandler(0);
}

static u16 tiles_hidden(void) {
    u16 hidden = 0;
    for (u16 s = 1; s < 381; s++)
        hidden = (u16)(hidden + ((rt_vram_read((u16)(NG_SCB3_BASE + s)) & 0x3F) == 0));
    return hidden;
}

static void vram_user(void) {
    rt_vram_write(0x7400, (u16)(timer_calls++));
}

static void test_shared_vram(void) {
    rt_case("hiding sprites is safe from handlers that use VRAM");
    for (u16 s = 0; s < 381; s++)
        rt_vram_write((u16)(NG_SCB3_BASE + s), 1);
    NGInterruptSetTimerHandler(vram_user);
    NGTimerSetReload(300);
    NGTimerEnableMode(NG_LSPC_TIMER_ENABLE | NG_LSPC_TIMER_RELOAD_WRITE |
                      NG_LSPC_TIMER_RELOAD_ZERO);
    NGTimerSetReload(300);
    NGSpriteHideRange(1, 380);
    NGTimerDisable();
    NGInterruptSetTimerHandler(0);
    RT_CHECK_EQ(tiles_hidden(), 380);
}

static void test_wait(void) {
    rt_case("waiting for VBlank always finds a new one");
    NGWaitVBlank();
    u32 lag = NGGetLagCount();
    u32 frames = NGGetFrameCount();
    while (NGGetFrameCount() == frames) {}
    while (beam() >= 0x1F0 || beam() < 0x150) {}
    NGWaitVBlank();
    RT_CHECK(beam() >= 0x1F0 && beam() < 0x1F4);
    RT_CHECK_EQ(NGGetLagCount(), lag + 1);
}

int main(void) {
    NGPalInitDefault();
    test_copper();
    test_copper_speed();
    test_timer();
    test_shared_vram();
    test_wait();
    rt_done();
}
