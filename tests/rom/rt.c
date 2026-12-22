/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#include "rt.h"

/* Watched by rt.lua. ROM addresses, so a real console ignores these writes. */
#define RT_PORT_CHAR (*(vu16 *)0x0FFFF0)
#define RT_PORT_EXIT (*(vu16 *)0x0FFFF2)
#define RT_PORT_MARK (*(vu16 *)0x0FFFF4)

#define VRAM_ADDR ((vu16 *)NG_VRAM_BASE)[0]
#define VRAM_DATA ((vu16 *)NG_VRAM_BASE)[1]

static u16 g_checks;
static u16 g_failures;

void rt_print(const char *text) {
    while (*text)
        RT_PORT_CHAR = (u8)*text++;
}

void rt_print_int(s32 value) {
    char buf[12];
    u8 n = sizeof(buf) - 1;
    u32 v = value < 0 ? (u32)-value : (u32)value;
    buf[n] = '\0';
    do {
        buf[--n] = (char)('0' + v % 10u);
        v /= 10u;
    } while (v);
    if (value < 0)
        buf[--n] = '-';
    rt_print(&buf[n]);
}

void rt_case(const char *name) {
    rt_print("case ");
    rt_print(name);
    rt_print("\n");
}

static void fail(const char *expr, u16 line) {
    g_failures++;
    rt_print("  FAIL line ");
    rt_print_int(line);
    rt_print(": ");
    rt_print(expr);
}

void rt_check(u8 ok, const char *expr, u16 line) {
    g_checks++;
    if (!ok) {
        fail(expr, line);
        rt_print("\n");
    }
}

void rt_check_eq(s32 actual, s32 expected, const char *expr, u16 line) {
    g_checks++;
    if (actual != expected) {
        fail(expr, line);
        rt_print(" = ");
        rt_print_int(actual);
        rt_print(", expected ");
        rt_print_int(expected);
        rt_print("\n");
    }
}

void rt_done(void) {
    rt_print_int(g_checks);
    rt_print(" checks, ");
    rt_print_int(g_failures);
    rt_print(" failed\n");
    RT_PORT_EXIT = g_failures ? 1 : 0;
    for (;;)
        NGWatchdogKick();
}

void rt_time_begin(void) {
    RT_PORT_MARK = 0;
}

void rt_time_end(const char *label, u32 max_cycles) {
    RT_PORT_MARK = 1;
    rt_print("@time ");
    rt_print_int((s32)max_cycles);
    rt_print(" ");
    rt_print(label);
    rt_print("\n");
}

void rt_watch(u32 address) {
    rt_print("@watch ");
    rt_print_int((s32)address);
    rt_print("\n");
}

void rt_watch_drift(const char *label, u16 first, u16 last, u16 max_pixels) {
    rt_print("@drift ");
    rt_print_int(first);
    rt_print(" ");
    rt_print_int(last);
    rt_print(" ");
    rt_print_int(max_pixels);
    rt_print(" ");
    rt_print(label);
    rt_print("\n");
}

void rt_frames(u16 count) {
    while (count--) {
        NGEngineFrameStart();
        NGEngineFrameEnd();
    }
}

void rt_reset(void) {
    NGSceneReset();
    NGCameraInit();
    NGLightingReset();
    rt_frames(2);
}

u16 rt_vram_read(u16 address) {
    VRAM_ADDR = address;
    __asm__ volatile("nop\n nop\n nop\n nop");
    return VRAM_DATA;
}

void rt_vram_write(u16 address, u16 value) {
    VRAM_ADDR = address;
    VRAM_DATA = value;
    __asm__ volatile("nop\n nop\n nop\n nop");
}

u16 rt_sprite_height(const NGGraphic *g) {
    u16 first;
    u8 count;
    if (!g || !NGGraphicGetSpriteRange(g, &first, &count) || count == 0)
        return 0;
    return (u16)(rt_vram_read((u16)(NG_SCB3_BASE + first)) & 0x3F);
}

s16 rt_sprite_x(u16 sprite) {
    s16 x = (s16)(rt_vram_read((u16)(NG_SCB4_BASE + sprite)) >> 7);
    return x >= 0x1E0 ? (s16)(x - 0x200) : x;
}

s16 rt_sprite_y(u16 sprite) {
    s16 y = (s16)((496 - (rt_vram_read((u16)(NG_SCB3_BASE + sprite)) >> 7)) & 0x1FF);
    return y >= 0x100 ? (s16)(y - 0x200) : y;
}

u16 rt_actor_rows(NGActorHandle actor) {
    return rt_sprite_height(NGActorGetGraphic(actor));
}
