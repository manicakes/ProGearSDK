/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* Maps in switchable ROM banks (see assets.yaml), while the game has another bank
 * selected that holds something of its own. */

#include "rt.h"

NG_BANKED_DATA(0) static const u16 own_data[4] = {0x1111, 0x2222, 0x3333, 0x4444};

static void check_own_bank(void) {
    u16 sum = 0;
    for (u8 i = 0; i < 4; i++)
        sum = (u16)(sum + *(const vu16 *)&own_data[i]);
    RT_CHECK_EQ(sum, 0xAAAA);
    RT_CHECK_EQ(NGBankGetCurrent(), 0);
}

static void show(void) {
    rt_frames(2);
    rt_scan();
}

static void test_actor(void) {
    rt_case("an actor whose frames are in a bank");
    rt_reset();
    const NGVisualAsset *asset = &NGVisualAsset_fighter;
    RT_CHECK_EQ(asset->bank, 1);
    RT_CHECK((u32)asset->tilemap >= NG_BANK_WINDOW_ADDR);
    NGActorHandle a = NGActorCreate(asset);
    NGActorAddToScene(a, FIX(50), FIX(20), 0);

    /* As it is, mirrored, and upside down: the last is put together by the CPU */
    for (u8 pass = 0; pass < 3; pass++) {
        NGActorSetFrame(a, (u16)(3 + pass));
        NGActorSetHFlip(a, pass == 1);
        NGActorSetVFlip(a, pass == 2);
        show();
        u16 wrong = 0;
        for (u8 col = 0; col < 4; col++) {
            for (u8 row = 0; row < 8; row++) {
                RtTile t = rt_tile_at((s16)(58 + col * 16), (s16)(28 + row * 16), 1, 380);
                u16 from_col = (pass == 1) ? (u16)(3 - col) : col;
                u16 from_row = (pass == 2) ? (u16)(7 - row) : row;
                if (t.tile != rt_asset_tile(asset, (u16)(3 + pass), from_col, from_row))
                    wrong++;
            }
        }
        RT_CHECK_EQ(wrong, 0);
        check_own_bank();
    }
}

static void test_level(void) {
    rt_case("collision data of a level in a bank");
    rt_reset();
    const NGTilemapAsset *map = &NGTilemapAsset_level_b;
    RT_CHECK_EQ(map->bank, 2);
    RT_CHECK((u32)map->collision_data >= NG_BANK_WINDOW_ADDR);
    NGTilemapHandle tm = NGTilemapCreate(map);
    NGTilemapAddToScene(tm, 0, 0, 0);
    show();

    u16 wrong = 0, solid = 0;
    for (u16 y = 0; y < map->height_tiles; y++) {
        for (u16 x = 0; x < map->width_tiles; x += 3) {
            u32 i = (u32)y * map->width_tiles + x;
            u8 prev = NGBankOpen(map->collision_data, map->bank);
            u8 collision = map->collision_data[i];
            u16 tile = map->tile_data[i];
            NGBankClose(prev);
            solid += (collision & NG_TILE_SOLID) ? 1 : 0;
            fixed cx = FIX(x * 16 + 8), cy = FIX(y * 16 + 8);
            u8 flags;
            NGTilemapTestAABB(tm, cx, cy, FIX(2), FIX(2), &flags);
            if (NGTilemapGetCollision(tm, cx, cy) != collision || flags != collision ||
                NGTilemapGetTileAt(tm, x, y) != tile)
                wrong++;
        }
    }
    RT_CHECK(solid > 20);
    RT_CHECK_EQ(wrong, 0);
    check_own_bank();

    rt_case("a body falls on it");
    fixed x = FIX(100), y = 0, vx = 0, vy = FIX(8);
    u8 hit = 0;
    for (u8 i = 0; i < 60 && !hit; i++)
        hit = NGTilemapResolveAABB(tm, &x, &y, FIX(6), FIX(6), &vx, &vy) & NG_COLL_BOTTOM;
    RT_CHECK(hit);
    RT_CHECK(NGTilemapGetCollision(tm, x, y + FIX(8)) != 0);
    check_own_bank();
}

int main(void) {
    NGEngineInit();
    test_actor();
    test_level();
    rt_done();
}
