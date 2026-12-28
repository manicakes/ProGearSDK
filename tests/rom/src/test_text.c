/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* Fix layer text, number formatting and menus. */

#include "rt.h"

/* What is on the fix layer in a row, as text */
static const char *row_text(u8 x, u8 y, u8 length) {
    static char text[NG_FIX_WIDTH + 1];
    for (u8 i = 0; i < length; i++) {
        u16 tile = rt_vram_read((u16)(NG_FIX_VRAM + ((x + i) << 5) + y)) & 0xFFF;
        text[i] = tile ? (char)tile : ' ';
    }
    text[length] = '\0';
    return text;
}

static u8 same(const char *a, const char *b) {
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}

#define CHECK_FORMAT(expect, ...)                                 \
    do {                                                          \
        u16 length = NGTextFormat(buf, sizeof(buf), __VA_ARGS__); \
        if (!same(buf, expect)) {                                 \
            rt_print("  got: ");                                  \
            rt_print(buf);                                        \
            rt_print("\n");                                       \
        }                                                         \
        RT_CHECK(same(buf, expect));                              \
        RT_CHECK_EQ(buf[length], 0);                              \
    } while (0)

static void test_format(void) {
    char buf[48];

    rt_case("numbers");
    CHECK_FORMAT("0 -1 7", "%d %d %u", 0, -1, 7);
    CHECK_FORMAT("-2147483648 4294967295", "%d %u", (s32)0x80000000, 0xFFFFFFFFu);
    CHECK_FORMAT("65536 70000 1000000", "%d %d %d", 65536, 70000, 1000000);
    CHECK_FORMAT("DEADBEEF 0F", "%x %02X", 0xDEADBEEFu, 15);
    CHECK_FORMAT("00042|-0005|   42|42   |", "%05d|%05d|%5d|%-5d|", 42, -5, 42, 42);
    CHECK_FORMAT("123456 9", "%ld %hd", (long)123456, 9);

    rt_case("text");
    CHECK_FORMAT("[  AB][AB  ][ABCDE]", "[%4s][%-4s][%4s]", "AB", "AB", "ABCDE");
    CHECK_FORMAT("Z 100% ", "%c %d%% %s", 'Z', 100, (const char *)0);

    rt_case("odd formats end where the string does");
    CHECK_FORMAT("50", "50%");
    CHECK_FORMAT("50", "50%-08l");

    rt_case("no more than fits");
    char small[6];
    RT_CHECK_EQ(NGTextFormat(small, sizeof(small), "%s", "ABCDEFGH"), 5);
    RT_CHECK(same(small, "ABCDE"));
}

static void test_layer(void) {
    rt_case("printing and clearing");
    NGFixClearAll();
    NGTextPrintf(NGFixLayoutXY(2, 5), 0, "SCORE %06d", 1234);
    RT_CHECK(same(row_text(2, 5, 12), "SCORE 001234"));
    NGFixPrintU16(20, 5, 0, 77, 4);
    NGFixPrintS16(26, 5, 0, -32768);
    RT_CHECK(same(row_text(20, 5, 12), "0077  -32768"));
    NGFixClear(4, 5, 3, 1);
    RT_CHECK(same(row_text(2, 5, 12), "SC   001234 ") || same(row_text(2, 5, 6), "SC    "));

    rt_case("areas partly or fully outside");
    NGFixFill(0, 0, 40, 32, 'x', 0);
    NGFixClear(38, 30, 10, 10);
    RT_CHECK_EQ(rt_vram_read(NG_FIX_VRAM + 37 * 32 + 31), 'x');
    RT_CHECK_EQ(rt_vram_read(NG_FIX_VRAM + 38 * 32 + 30), 0);
    RT_CHECK_EQ(rt_vram_read(NG_FIX_VRAM + 39 * 32 + 31), 0);
    rt_vram_write(NG_FIX_VRAM + 41 * 32 + 5, 0x1234); /* past the visible columns */
    NGFixClear(41, 5, 4, 1);
    NGFixClear(250, 5, 40, 1);
    RT_CHECK_EQ(rt_vram_read(NG_FIX_VRAM + 41 * 32 + 5), 0x1234);
    RT_CHECK_EQ(rt_vram_read(NG_FIX_VRAM + 37 * 32 + 5), 'x');
    NGFixClearAll();
}

/* Is the fix layer empty but for the safe area? */
static u8 is_safe(void) {
    for (u8 x = 0; x < NG_FIX_WIDTH; x++) {
        for (u8 y = NG_FIX_VISIBLE_TOP; y <= NG_FIX_VISIBLE_BOTTOM; y++) {
            u8 inside = x >= NG_FIX_SAFE_LEFT && x <= NG_FIX_SAFE_RIGHT && y >= NG_FIX_SAFE_TOP &&
                        y <= NG_FIX_SAFE_BOTTOM;
            u16 tile = rt_vram_read((u16)(NG_FIX_VRAM + (x << 5) + y)) & 0xFFF;
            if (!inside && tile && tile != (NGTextGetFont() + ' '))
                return 0;
        }
    }
    return 1;
}

static void test_safe_area(void) {
    rt_case("the safe area is 24 pixels from the sides, and 8 from the top and bottom");
    RT_CHECK_EQ(NG_FIX_SAFE_LEFT, 3);
    RT_CHECK_EQ(NG_FIX_SAFE_RIGHT, 36);
    RT_CHECK_EQ(NG_FIX_SAFE_TOP, 3);
    RT_CHECK_EQ(NG_FIX_SAFE_BOTTOM, 28);

    rt_case("text is aligned to its edges");
    NGFixClearAll();
    NGTextPrint(NGFixLayoutAlign(NG_ALIGN_LEFT, NG_ALIGN_TOP), 0, "ABC");
    NGTextPrint(NGFixLayoutAlign(NG_ALIGN_RIGHT, NG_ALIGN_BOTTOM), 0, "XYZ");
    NGTextPrint(NGFixLayoutAlign(NG_ALIGN_CENTER, NG_ALIGN_TOP), 0, "MID!");
    RT_CHECK(same(row_text(3, 3, 3), "ABC"));
    RT_CHECK(same(row_text(34, 28, 3), "XYZ"));
    RT_CHECK(same(row_text(18, 3, 4), "MID!"));
    RT_CHECK(is_safe());

    rt_case("a menu stays inside, wherever it should be");
    rt_reset();
    NGMenuHandle menu = NGMenuCreateFix(&ng_arena_state, 10);
    NGMenuSetTitle(menu, "WIDE");
    NGMenuAddItem(menu, "AN ITEM THAT IS AS LONG AS IT CAN");
    NGMenuAddItem(menu, "SHORT");
    NGEngineSetActiveMenu(menu);
    NGMenuShow(menu);
    static const s16 places[4][2] = {{0, 0}, {300, 0}, {0, 220}, {300, 220}};
    for (u8 i = 0; i < 4; i++) {
        NGMenuSetPosition(menu, places[i][0], places[i][1]);
        for (u8 n = 0; n < 4; n++) {
            NGMenuUpdate(menu);
            rt_frames(1);
        }
        RT_CHECK(is_safe());
    }
    NGEngineSetActiveMenu(NULL);
    NGFixClearAll();
}

/* Row of the menu cursor, or 0 */
static u8 cursor_row(void) {
    for (u8 y = 2; y < 30; y++) {
        for (u8 x = 1; x < 39; x++) {
            if ((rt_vram_read((u16)(NG_FIX_VRAM + (x << 5) + y)) & 0xFFF) == NGTextGetFont() + '>')
                return y;
        }
    }
    return 0;
}

static void test_menu(void) {
    rt_case("a menu shows the item that was selected");
    rt_reset();
    NGMenuHandle menu = NGMenuCreateFix(&ng_arena_state, 10);
    RT_CHECK(menu != NULL);
    NGMenuAddItem(menu, "ONE");
    NGMenuAddSeparator(menu, "---");
    NGMenuAddItem(menu, "TWO");
    NGMenuAddItem(menu, "THREE");
    NGEngineSetActiveMenu(menu);
    NGMenuShow(menu);
    NGMenuSetSelection(menu, 1); /* a separator */
    RT_CHECK_EQ(NGMenuGetSelection(menu), 0);
    NGMenuSetSelection(menu, 3);
    for (u8 i = 0; i < 4; i++) {
        NGMenuUpdate(menu);
        rt_frames(1);
    }
    RT_CHECK_EQ(NGMenuGetSelection(menu), 3);
    u8 row = cursor_row();
    RT_CHECK(row != 0);

    rt_case("new items start at the first");
    NGMenuClearItems(menu);
    NGMenuAddItem(menu, "FOUR");
    NGMenuAddItem(menu, "FIVE");
    for (u8 i = 0; i < 4; i++) {
        NGMenuUpdate(menu);
        rt_frames(1);
    }
    RT_CHECK_EQ(NGMenuGetSelection(menu), 0);
    RT_CHECK_EQ(cursor_row(), row - 3);

    rt_case("a menu goes away even while the light is changing");
    NGLightingLayerHandle dusk = NGLightingPush(NG_LIGHTING_PRIORITY_AMBIENT);
    NGLightingFadeBrightness(dusk, FIX(0.5), 250);
    NGMenuHide(menu);
    u8 frames = 0;
    while (NGMenuIsVisible(menu) && frames < 100) {
        NGMenuUpdate(menu);
        rt_frames(1);
        frames++;
    }
    RT_CHECK(frames < 20);
    RT_CHECK_EQ(cursor_row(), 0);
    NGMenuDestroy(menu);
}

int main(void) {
    NGEngineInit();
    test_format();
    test_layer();
    test_menu();
    rt_done();
}
