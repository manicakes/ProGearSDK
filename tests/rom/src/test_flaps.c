/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* Split-flap boards: the way of a flap to its letter, and what of it is in VRAM. */

#include "rt.h"

#define X 40
#define Y 32

/* The font has more characters. Here the digits are the last ones, as a drum needs them */
static const char drum[] = " !\"#$%&'()*+,-./0123456789";

static NGFlapBoard *board;

/* What a flap shows: its number on the drum */
static u8 shown(u8 column, u8 row) {
    const u32 *tiles = NGVisualAsset_big_font.tilemap;
    RtTile at = rt_graphic_tile_at(NGFlapBoardGetGraphic(board), (s16)(X + column * 10 + 1),
                                   (s16)(Y + row * 32));
    for (u8 i = 0; i < sizeof(drum) - 1; i++) {
        if (at.tile == (((tiles[i * 2] >> 16) & 0xFFFF) | ((tiles[i * 2] & 0xF0) << 12)))
            return (u8)drum[i];
    }
    return 0;
}

/* One frame: turn, and then have it in VRAM */
static u16 turn(void) {
    u16 fallen = NGFlapBoardUpdate(board);
    rt_frames(2);
    rt_scan();
    return fallen;
}

static void test_way(void) {
    rt_case("a flap passes every character on its way");
    static const NGFlapBoardConfig config = {.flaps = &NGVisualAsset_big_font,
                                             .drum = drum,
                                             .steps = 1,
                                             .speed = 1,
                                             .columns = 6,
                                             .rows = 2,
                                             .pitch = 10,
                                             .layer = NG_GRAPHIC_LAYER_UI};
    NGPalSetColor(0, 5, NG_COLOR_RED);
    board = NGFlapBoardCreate(&ng_arena_state, &config);
    RT_CHECK(board != NULL);
    if (!board)
        return;
    NGFlapBoardSetPos(board, X, Y);
    RT_CHECK_EQ(turn(), 0);
    RT_CHECK_EQ(NGPalGetColor(0, 5), NG_COLOR_RED); /* Not the board's business */
    RT_CHECK_EQ(shown(0, 0), ' ');
    RT_CHECK_EQ(NGGraphicGetWidth(NGFlapBoardGetGraphic(board)), 96);

    NGFlapBoardPrint(board, 1, 0, "#", 0);
    RT_CHECK(NGFlapBoardIsTurning(board, 0));
    RT_CHECK(!NGFlapBoardIsTurning(board, 1));
    for (u8 i = 1; i <= 3; i++) {
        RT_CHECK_EQ(turn(), 1);
        RT_CHECK_EQ(shown(1, 0), drum[i]);
        RT_CHECK_EQ(shown(0, 0), ' ');
    }
    RT_CHECK(!NGFlapBoardIsTurning(board, 0));
    RT_CHECK_EQ(turn(), 0);

    rt_case("backwards is the long way around");
    NGFlapBoardPrint(board, 1, 0, "\"", 0);
    u16 fallen = 0;
    while (NGFlapBoardIsTurning(board, 0))
        fallen += NGFlapBoardUpdate(board);
    RT_CHECK_EQ(fallen, sizeof(drum) - 2);

    rt_case("numbers do not go through the letters");
    NGFlapBoardPrint(board, 0, 1, "2", 0);
    turn();
    RT_CHECK_EQ(shown(0, 1), '0');
    turn();
    turn();
    RT_CHECK_EQ(shown(0, 1), '2');
    NGFlapBoardPrint(board, 0, 1, "1", 0);
    fallen = 0;
    while (NGFlapBoardIsTurning(board, 1))
        fallen += NGFlapBoardUpdate(board);
    RT_CHECK_EQ(fallen, 10); /* 3 to 9, the blank, 0 and 1 */

    rt_case("a wave, and a text that is too long");
    NGFlapBoardPrint(board, 3, 1, "0000", 2);
    turn();
    RT_CHECK_EQ(shown(3, 1), '0');
    RT_CHECK_EQ(shown(4, 1), ' ');
    turn();
    turn();
    RT_CHECK_EQ(shown(4, 1), '0');
    RT_CHECK_EQ(shown(5, 1), ' ');
    turn();
    turn();
    RT_CHECK_EQ(shown(5, 1), '0');
    RT_CHECK(!NGFlapBoardIsTurning(board, 1));
}

static void test_shortcuts(void) {
    rt_case("in a hurry: two flaps");
    NGFlapBoardPrint(board, 0, 0, "9/*", 0);
    turn();
    NGFlapBoardHurry(board, 0);
    turn();
    turn();
    RT_CHECK_EQ(shown(0, 0), '9');
    RT_CHECK_EQ(shown(1, 0), '/');
    RT_CHECK_EQ(shown(2, 0), '*');
    RT_CHECK(!NGFlapBoardIsTurning(board, 0));
    NGFlapBoardHurry(board, 0); /* Nothing to do */
    RT_CHECK_EQ(turn(), 0);

    rt_case("at once, and other pictures");
    NGFlapBoardSet(board, 0, 0, "78");
    NGFlapBoardSet(board, 0, 2, "78"); /* There is no such row */
    NGFlapBoardSetPicture(board, 5, 0, 3);
    turn();
    RT_CHECK_EQ(shown(0, 0), '7');
    RT_CHECK_EQ(shown(1, 0), '8');
    RT_CHECK_EQ(shown(5, 0), '#');
    RT_CHECK(!NGFlapBoardIsTurning(board, 0));

    rt_case("colors stay while it turns");
    NGFlapBoardSetPalette(board, 1, 0, 1, 77);
    NGFlapBoardPrint(board, 0, 0, "99", 0);
    turn();
    RtTile a = rt_graphic_tile_at(NGFlapBoardGetGraphic(board), X + 1, Y);
    RtTile b = rt_graphic_tile_at(NGFlapBoardGetGraphic(board), X + 11, Y + 16);
    RT_CHECK_EQ(a.palette, NGVisualAsset_big_font.palette);
    RT_CHECK_EQ(b.palette, 77);
    NGFlapBoardDestroy(board);
}

static void test_memory_and_time(void) {
    rt_case("no memory, no board");
    NGArena small;
    u8 memory[200];
    NGArenaInit(&small, memory, sizeof(memory));
    static const NGFlapBoardConfig large = {.flaps = &NGVisualAsset_big_font,
                                            .drum = drum,
                                            .steps = 1,
                                            .columns = 27,
                                            .rows = 7,
                                            .pitch = 10,
                                            .layer = NG_GRAPHIC_LAYER_UI};
    RT_CHECK(!NGFlapBoardCreate(&small, &large));
    RT_CHECK_EQ(NGArenaUsed(&small), 0);

    rt_case("time");
    board = NGFlapBoardCreate(&ng_arena_state, &large);
    RT_CHECK(board != NULL);
    if (!board)
        return;
    for (u8 row = 0; row < 7; row++)
        NGFlapBoardPrint(board, 0, row, "999999999999999999999999999", 0);
    RT_TIME("81 of 189 flaps turn, two tiles each", 50000, NGFlapBoardUpdate(board));
    RT_TIME("and the other 108", 63000, NGFlapBoardUpdate(board));
    NGFlapBoardDestroy(board);
}

/* From each character to each other one, and hurrying in every frame from any of them on */
static void test_hurry_again(void) {
    rt_case("in a hurry in every frame");
    static const NGFlapBoardConfig config = {.flaps = &NGVisualAsset_big_font,
                                             .drum = " AB0123456789",
                                             .steps = 3,
                                             .speed = 1,
                                             .columns = 1,
                                             .rows = 1,
                                             .layer = NG_GRAPHIC_LAYER_UI};
    static const char *const some[] = {" ", "A", "B", "0", "1", "9"};
    rt_reset();
    board = NGFlapBoardCreate(&ng_arena_state, &config);
    RT_CHECK(board != NULL);
    if (!board)
        return;
    u16 late = 0;
    for (u8 from = 0; from < 6; from++) {
        for (u8 to = 0; to < 6; to++) {
            for (u8 before = 0; before < 9; before++) {
                NGFlapBoardSet(board, 0, 0, some[from]);
                NGFlapBoardPrint(board, 0, 0, some[to], 0);
                for (u8 i = 0; i < before; i++)
                    NGFlapBoardUpdate(board);
                for (u8 i = 0; i < 6; i++) {
                    NGFlapBoardHurry(board, 0);
                    NGFlapBoardUpdate(board);
                }
                late = (u16)(late + NGFlapBoardIsTurning(board, 0));
            }
        }
    }
    RT_CHECK_EQ(late, 0);
}

int main(void) {
    NGEngineInit();
    test_way();
    test_shortcuts();
    test_hurry_again();
    test_memory_and_time();
    rt_done();
}
