/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* The VRAM command queue: every kind of entry, and what happens when it fills. */

#include "rt.h"

#include <ng_hardware.h>

#define AREA NG_SCB1_BASE /* tiles of sprites that are not shown */

static u16 differing(u16 address, u16 step, const u16 *expect, u16 count) {
    u16 bad = 0;
    for (u16 i = 0; i < count; i++) {
        if (rt_vram_read((u16)(address + i * step)) != expect[i])
            bad++;
    }
    return bad;
}

static void test_words(void) {
    static u16 expect[200];

    rt_case("runs of every length");
    u16 bad = 0;
    for (u16 count = 1; count < 70; count++) {
        u16 *out = NGVramQRun(AREA, 1, count);
        for (u16 i = 0; i < count; i++)
            out[i] = expect[i] = (u16)(count * 256 + i);
        NGVramQPut((u16)(AREA + count), 0xBEEF);
        expect[count] = 0xBEEF;
        NGVramQFlush();
        bad = (u16)(bad + differing(AREA, 1, expect, (u16)(count + 1)));
    }
    RT_CHECK_EQ(bad, 0);
    RT_CHECK(NGVramQIsEmpty());

    rt_case("address steps");
    u16 *out = NGVramQRun(AREA + 1, 64, 20);
    for (u16 i = 0; i < 20; i++)
        out[i] = expect[i] = (u16)(0x5500 + i);
    NGVramQFill(AREA + 2, 64, 0x1234, 20);
    NGVramQFlush();
    RT_CHECK_EQ(differing(AREA + 1, 64, expect, 20), 0);
    for (u16 i = 0; i < 20; i++)
        expect[i] = 0x1234;
    RT_CHECK_EQ(differing(AREA + 2, 64, expect, 20), 0);

    rt_case("the address step is 1 afterwards");
    rt_vram_write(AREA, 1);
    *(vu16 *)(NG_VRAM_BASE + 2) = 2;
    __asm__ volatile("nop\n nop\n nop\n nop");
    RT_CHECK_EQ(rt_vram_read(AREA + 1), 2);
}

static void test_tiles(void) {
    static u32 map[35 * 6];
    for (u16 i = 0; i < 35 * 6; i++)
        map[i] = 0x10000000u + i * 0x10101u;

    rt_case("tile blocks of every height");
    u16 bad = 0, spilled = 0;
    for (u8 rows = 1; rows <= 32; rows++) {
        for (u8 kind = 0; kind < 4; kind++) {
            NGVramQTileBlock block = {.addr = AREA + 64,
                                      .tiles = map,
                                      .stride = 35,
                                      .columns = 5,
                                      .rows = rows,
                                      .keep = 0xFFFF};
            if (kind & 1) {
                block.tiles = map + 5 * 35; /* mirrored: from the last column */
                block.stride = -35;
                block.change = 1;
            }
            if (kind & 2) {
                block.keep = 0x00FF;
                block.change = (u16)(block.change | 0x4200);
            }
            NGVramQFill(AREA, 1, 0xAAAA, 7 * 64);
            NGVramQTiles(&block);
            NGVramQFlush();
            for (u8 col = 0; col < 5; col++) {
                u16 address = (u16)(AREA + 64 + col * 64);
                for (u8 row = 0; row < rows; row++) {
                    u32 entry = map[((kind & 1) ? 5 - col : col) * 35 + row];
                    u16 attr = (u16)((u16)entry & block.keep) ^ block.change;
                    if (rt_vram_read(address) != (u16)(entry >> 16) ||
                        rt_vram_read((u16)(address + 1)) != attr)
                        bad++;
                    address += 2;
                }
                if (rows < 32 && rt_vram_read(address) != 0xAAAA)
                    spilled++;
            }
        }
    }
    RT_CHECK_EQ(bad, 0);
    RT_CHECK_EQ(spilled, 0);
}

static void test_limits(void) {
    rt_case("more than fits is not lost");
    for (u16 i = 0; i < 1500; i++)
        NGVramQPut((u16)(AREA + i), (u16)(i ^ 0x3C3C));
    NGVramQFlush();
    u16 bad = 0;
    for (u16 i = 0; i < 1500; i++) {
        if (rt_vram_read((u16)(AREA + i)) != (i ^ 0x3C3C))
            bad++;
    }
    RT_CHECK_EQ(bad, 0);

    rt_case("what was reserved is free again after each frame");
    NGVramQFlush();
    const u16 all = NGVramQFree();
    NGVramQReserve(300);
    RT_CHECK_EQ(NGVramQFree(), all - 300);
    NGVramQFlush(); /* Nothing to upload */
    RT_CHECK_EQ(NGVramQFree(), all);

    rt_case("tile blocks take their share of the time");
    static u32 map[32];
    NGVramQTileBlock block = {
        .addr = AREA, .tiles = map, .columns = 20, .rows = 32, .keep = 0xFFFF};
    u16 before = NGVramQFree();
    NGVramQTiles(&block);
    RT_CHECK_EQ(before - NGVramQFree(), NGVramQTilesCost(20, 32, 0));
    NGVramQFlush();
    RT_CHECK_EQ(NGVramQFree(), NG_VRAMQ_WORDS);

    rt_case("a full queue fits in VBlank");
    while (NGVramQFree() >= 100) {
        u16 *out = NGVramQRun(AREA, 1, 97);
        for (u8 i = 0; i < 97; i++)
            out[i] = 0;
    }
    NGWaitVBlank();
    RT_TIME("full of runs", 40 * 768, NGVramQFlush());
    while (NGVramQFree() >= NGVramQTilesCost(4, 8, 0)) {
        block.columns = 4;
        block.rows = 8;
        NGVramQTiles(&block);
    }
    NGWaitVBlank();
    RT_TIME("full of tiles", 40 * 768, NGVramQFlush());
    block.change = 1;
    while (NGVramQFree() >= NGVramQTilesCost(4, 8, 1))
        NGVramQTiles(&block);
    NGWaitVBlank();
    RT_TIME("full of mirrored tiles", 40 * 768, NGVramQFlush());
}

int main(void) {
    test_words();
    test_tiles();
    test_limits();
    rt_done();
}
