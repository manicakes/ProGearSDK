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
#define RT_PORT_YM   (*(vu16 *)0x0FFFF6)
#define RT_YM_REPLY  (*(vu16 *)0x10FFE8)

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

void rt_watch_beam(const char *label, s16 line, u16 first, u16 tolerance) {
    rt_print("@beam ");
    rt_print_int(line);
    rt_print(" ");
    rt_print_int(first);
    rt_print(" ");
    rt_print_int(tolerance);
    rt_print(" ");
    rt_print(label);
    rt_print("\n");
}

u16 rt_ym(u8 bank, u8 reg) {
    RT_PORT_YM = (u16)((bank << 8) | reg);
    return RT_YM_REPLY;
}

void rt_frames(u16 count) {
    while (count--) {
        NGEngineFrameStart();
        NGEngineFrameEnd();
    }
}

void rt_press(char button) {
    char command[] = "@press ?\n";
    command[7] = button;
    rt_print(command);
    rt_frames(8);
}

void rt_dip(NGDipBit bit, u8 on) {
    rt_print("@dip ");
    rt_print_int(bit);
    rt_print(on ? " 1\n" : " 0\n");
    rt_frames(2);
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

static struct {
    s16 x[381];
    s16 y[381];
    u8 width[381];
    u8 height[381];
    u8 zoom_y[381];
} scan;

static u16 scan_line(u16 sprite, s16 y) {
    return (u16)((y - scan.y[sprite]) & 0x1FF);
}

void rt_scan(void) {
    s16 x = 0, y = 0;
    u8 height = 0, zoom_y = 0, width = 0;
    for (u16 i = 0; i < 381; i++) {
        u16 scb2 = rt_vram_read((u16)(NG_SCB2_BASE + i));
        u16 scb3 = rt_vram_read((u16)(NG_SCB3_BASE + i));
        if (scb3 & NG_SPRITE_STICKY_BIT) {
            x = (s16)((x + width) & 0x1FF);
        } else {
            x = (s16)(rt_vram_read((u16)(NG_SCB4_BASE + i)) >> 7);
            y = (s16)((496 - (scb3 >> 7)) & 0x1FF);
            height = (u8)(scb3 & 0x3F);
            zoom_y = (u8)scb2;
        }
        width = (u8)(((scb2 >> 8) & 0x0F) + 1);
        scan.x[i] = x;
        scan.y[i] = y;
        scan.width[i] = width;
        scan.height[i] = height;
        scan.zoom_y[i] = zoom_y;
    }
}

/* Tile row a sprite shows on a screen line, or -1 */
static s16 scan_row(u16 sprite, s16 y, u8 *flipped) {
    u16 line = scan_line(sprite, y);
    u16 height = scan.height[sprite];
    u16 span = (u16)(scan.zoom_y[sprite] + 1);
    *flipped = 0;
    if (height == 0 || (height <= 32 && line >= height * 16))
        return -1;
    u8 lower = (u8)((line >> 8) & 1);
    line &= 0xFF;
    if (lower)
        line ^= 0xFF;
    if (height > 32) {
        line = (u16)(line % (span * 2));
        if (line >= span) {
            line = (u16)(span * 2 - 1 - line);
            lower ^= 1;
        }
    }
    u16 source = (line < span) ? (u16)(((u32)line * 256) / span) : 255;
    if (span == 256)
        source = line;
    u16 row = (u16)(source >> 4);
    return (s16)(lower ? (row ^ 0x1F) : row);
}

RtTile rt_tile_at(s16 x, s16 y, u16 first, u16 count) {
    RtTile found = {0, 0, 0, 0};
    for (u16 i = (u16)(first + count); i-- > first;) {
        s16 dx = (s16)((x - scan.x[i]) & 0x1FF);
        if (dx >= scan.width[i])
            continue;
        u8 flipped;
        s16 row = scan_row(i, y, &flipped);
        if (row < 0)
            continue;
        u16 address = (u16)(NG_SCB1_BASE + i * 64 + row * 2);
        u16 attr = rt_vram_read((u16)(address + 1));
        found.tile = rt_vram_read(address) | ((u32)(attr & 0xF0) << 12);
        if (found.tile == 0)
            continue;
        found.palette = (u8)(attr >> 8);
        found.flip = attr & 3;
        found.sprite = i;
        break;
    }
    return found;
}

s16 rt_scan_x(u16 sprite) {
    s16 x = scan.x[sprite];
    return (x >= 0x1E0) ? (s16)(x - 0x200) : x;
}

RtTile rt_graphic_tile_at(const NGGraphic *g, s16 x, s16 y) {
    RtTile none = {0, 0, 0, 0};
    u16 first;
    u8 count;
    if (!NGGraphicGetSpriteRange(g, &first, &count))
        return none;
    return rt_tile_at(x, y, first, count);
}

u16 rt_peak_load(void) {
    u16 peak = 0;
    for (s16 y = 0; y < SCREEN_HEIGHT; y++) {
        u16 load = 0;
        for (u16 i = 1; i < 381; i++) {
            if (scan.height[i] > 32 || scan_line(i, y) < scan.height[i] * 16)
                load++;
        }
        if (load > peak)
            peak = load;
    }
    return peak;
}

u32 rt_asset_tile(const NGVisualAsset *asset, u16 frame, u16 col, u16 row) {
    u8 prev = NGBankOpen(asset->tilemap, asset->bank);
    u32 entry =
        asset->tilemap[(u32)frame * asset->tiles_per_frame + col * asset->height_tiles + row];
    NGBankClose(prev);
    return (entry >> 16) | ((entry & 0xF0) << 12);
}
