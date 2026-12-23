/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* Gauges, counters, text boxes and sprite text, read back from VRAM */

#include "rt.h"

static u16 fix(u8 x, u8 y) {
    return rt_vram_read((u16)(NG_FIX_VRAM + x * 32 + y));
}

/* ---- Gauges ---- */

/* What a gauge tile stands for: tile = t * (t + 1) / 2 + f */
static void decode(u16 tile, u8 *full, u8 *lost) {
    u8 t = 0;
    while (tile > t) {
        t++;
        tile = (u16)(tile - t);
    }
    *full = (u8)tile;
    *lost = t;
}

/* Count the pixels of each part, and check that they are next to each other */
static u8 measure(const NGGauge *g, u16 *full, u16 *lost) {
    u8 ok = 1;
    *full = 0;
    *lost = 0;
    u8 before_full = 8, before_lost = 8;
    for (u8 i = 0; i < g->width; i++) {
        u8 column = g->mirrored ? (u8)(g->width - 1 - i) : i;
        u16 entry = fix((u8)(g->x + column), g->y);
        u16 tile = (u16)((entry & 0xFFF) - NG_HUD_GAUGE_TILES - (g->mirrored ? 45 : 0));
        u8 f = 0, l = 0;
        if (tile >= 45 || (entry >> 12) != g->palette)
            return 0;
        decode(tile, &f, &l);
        if ((f && before_full < 8) || (l && before_lost < 8))
            ok = 0;
        before_full = f;
        before_lost = l;
        *full = (u16)(*full + f);
        *lost = (u16)(*lost + l);
    }
    return ok;
}

static void test_gauge(void) {
    rt_case("gauge");
    RT_CHECK_EQ(NGFIX_PROGEARSDK_GAUGE, NG_HUD_GAUGE_TILES);
    RT_CHECK_EQ(NGFIX_PROGEARSDK_FRAME, NG_HUD_FRAME_TILES);
    u16 full, lost;
    NGGauge g;
    NGGaugeInit(&g, 3, 5, 10, 200, 0);
    NGGaugeUpdate(&g);
    RT_CHECK(measure(&g, &full, &lost));
    RT_CHECK_EQ(full, 80);
    RT_CHECK_EQ(fix(2, 5), 0);
    RT_CHECK_EQ(fix(13, 5), 0);

    NGGaugeSet(&g, 101); /* 40.4 pixels */
    NGGaugeUpdate(&g);
    RT_CHECK(measure(&g, &full, &lost));
    RT_CHECK_EQ(full, 40);
    RT_CHECK_EQ(lost, 80);
    for (u8 i = 0; i < 29; i++)
        NGGaugeUpdate(&g);
    measure(&g, &full, &lost);
    RT_CHECK_EQ(lost, 80); /* 30 frames later it starts */
    for (u8 i = 0; i < 6; i++)
        NGGaugeUpdate(&g);
    RT_CHECK(measure(&g, &full, &lost));
    RT_CHECK_EQ(full, 40);
    RT_CHECK_EQ(lost, 74);
    for (u8 i = 0; i < 40; i++)
        NGGaugeUpdate(&g);
    RT_CHECK(measure(&g, &full, &lost));
    RT_CHECK_EQ(lost, 40);

    NGGaugeSet(&g, 1); /* Less than a pixel */
    NGGaugeSetTrail(&g, 0, 0);
    NGGaugeUpdate(&g);
    RT_CHECK(measure(&g, &full, &lost));
    RT_CHECK_EQ(full, 1);
    RT_CHECK_EQ(lost, 1);
    NGGaugeSet(&g, 0);
    NGGaugeUpdate(&g);
    measure(&g, &full, &lost);
    RT_CHECK_EQ(full, 0);
    NGGaugeSet(&g, 500);
    NGGaugeUpdate(&g);
    measure(&g, &full, &lost);
    RT_CHECK_EQ(full, 80);

    rt_case("a value without an animation");
    NGGaugeSetTrail(&g, 10, 1);
    NGGaugeJump(&g, 100);
    NGGaugeUpdate(&g);
    measure(&g, &full, &lost);
    RT_CHECK_EQ(full, 40);
    RT_CHECK_EQ(lost, 40);
    NGGaugeSet(&g, 50);
    NGGaugeUpdate(&g);
    measure(&g, &full, &lost);
    RT_CHECK_EQ(full, 20);
    RT_CHECK_EQ(lost, 40);
    NGGaugeJump(&g, 500);
    NGGaugeUpdate(&g);
    NGGaugeSetTrail(&g, 0, 0);

    rt_case("mirrored gauge");
    NGGauge m;
    NGGaugeInit(&m, 20, 5, 7, 60000, 3);
    NGGaugeSetMirrored(&m, 1);
    NGGaugeSetTrail(&m, 0, 3);
    NGGaugeUpdate(&m);
    NGGaugeSet(&m, 30000);
    NGGaugeUpdate(&m);
    NGGaugeUpdate(&m);
    RT_CHECK(measure(&m, &full, &lost));
    RT_CHECK_EQ(full, 28);
    RT_CHECK_EQ(lost, 50);
    NGWaitVBlank(); /* The interrupt must not come while the time is taken */
    RT_TIME("gauge that did not change", 700, NGGaugeUpdate(&g));
    RT_TIME("gauge whose lost part shrinks", 2500, NGGaugeUpdate(&m));
    NGGaugeRedraw(&g);
    RT_TIME("gauge of 10 tiles, all", 8000, NGGaugeUpdate(&g));
}

/* ---- Counters and text ---- */

static u8 same(u8 x, u8 y, u16 font, const char *text) {
    for (; *text; text++, x++) {
        u16 tile = (u16)(fix(x, y) & 0xFFF);
        if (tile != font + (u8)*text)
            return 0;
    }
    return 1;
}

static void test_counter(void) {
    rt_case("counter");
    NGCounter c;
    NGCounterInit(&c, 10, 8, 6, 0);
    NGCounterUpdate(&c);
    RT_CHECK(same(10, 8, NGTextGetFont(), "     0"));
    NGCounterSet(&c, 1000);
    u8 frames = 0;
    u32 before = 0;
    u8 backwards = 0;
    while (c.shown != 1000 && frames < 200) {
        NGCounterUpdate(&c);
        backwards |= (c.shown <= before);
        before = c.shown;
        frames++;
    }
    RT_CHECK(!backwards);
    RT_CHECK(frames > 10 && frames < 60);
    RT_CHECK(same(10, 8, NGTextGetFont(), "  1000"));
    NGCounterSetZeros(&c, 1);
    NGCounterJump(&c, 90210);
    RT_TIME("counter, 6 digits", 6000, NGCounterUpdate(&c));
    RT_CHECK(same(10, 8, NGTextGetFont(), "090210"));
    RT_TIME("counter that did not change", 700, NGCounterUpdate(&c));
    NGCounterSet(&c, 90209); /* It goes down too */
    NGCounterUpdate(&c);
    RT_CHECK(same(10, 8, NGTextGetFont(), "090209"));
    NGCounterJump(&c, 12345678);
    NGCounterUpdate(&c);
    RT_CHECK(same(10, 8, NGTextGetFont(), "999999"));
    NGCounterInit(&c, 10, 9, 10, 0);
    NGCounterJump(&c, 4294967295u);
    NGCounterUpdate(&c);
    RT_CHECK(same(10, 9, NGTextGetFont(), "4294967295"));
}

static NGTextBoxState finish_page(NGTextBox *box) {
    NGTextBoxState state = NGTextBoxUpdate(box);
    for (u16 i = 0; i < 1000 && state == NG_TEXT_TYPING; i++)
        state = NGTextBoxUpdate(box);
    return state;
}

static void test_text_box(void) {
    rt_case("text box");
    NGFixClearAll();
    NGTextBox box;
    NGTextBoxInit(&box, 4, 10, 14, 5, 0); /* 12 letters, 3 lines */
    RT_CHECK_EQ(NGTextBoxUpdate(&box), NG_TEXT_CLOSED);
    RT_CHECK_EQ(fix(4, 10), 0);
    NGTextBoxOpen(&box, "The old man looks at you.\n" NG_TEXT_PAL_1 "Extraordinarily" NG_TEXT_PAL_0
                        " slow, he\fturns.");
    RT_CHECK_EQ(fix(4, 10), NG_HUD_FRAME_TILES);
    RT_CHECK_EQ(fix(17, 10), NG_HUD_FRAME_TILES + 2);
    RT_CHECK_EQ(fix(4, 12), NG_HUD_FRAME_TILES + 3);
    RT_CHECK_EQ(fix(8, 12), NG_HUD_FRAME_TILES + 4);
    RT_CHECK_EQ(fix(17, 12), NG_HUD_FRAME_TILES + 5);
    RT_CHECK_EQ(fix(4, 14), NG_HUD_FRAME_TILES + 6);
    RT_CHECK_EQ(fix(8, 14), NG_HUD_FRAME_TILES + 7);
    RT_CHECK_EQ(fix(17, 14), NG_HUD_FRAME_TILES + 8);

    NGTextBoxUpdate(&box);
    RT_CHECK(same(5, 11, 0, "T"));
    RT_CHECK_EQ(fix(6, 11), NG_HUD_FRAME_TILES + 4);
    NGTextBoxUpdate(&box);
    NGTextBoxUpdate(&box);
    RT_CHECK(same(5, 11, 0, "Th")); /* 2 frames for each */

    RT_CHECK_EQ(finish_page(&box), NG_TEXT_WAITING);
    RT_CHECK(same(5, 11, 0, "The"));
    RT_CHECK(same(9, 11, 0, "old"));
    RT_CHECK(same(13, 11, 0, "man"));
    RT_CHECK(same(5, 12, 0, "looks"));
    RT_CHECK(same(11, 12, 0, "at"));
    RT_CHECK(same(5, 13, 0, "you."));
    NGTextBoxUpdate(&box);
    RT_CHECK_EQ(fix(16, 14), NG_HUD_FRAME_TILES + 9);
    for (u8 i = 0; i < 17; i++)
        NGTextBoxUpdate(&box);
    RT_CHECK_EQ(fix(16, 14), NG_HUD_FRAME_TILES + 7);

    RT_CHECK(NGTextBoxNext(&box));
    RT_CHECK_EQ(fix(5, 11), NG_HUD_FRAME_TILES + 4);
    RT_CHECK(NGTextBoxNext(&box)); /* All of the page */
    RT_CHECK(same(5, 11, 0, "Extraordinar"));
    RT_CHECK_EQ(fix(5, 11) >> 12, 1);
    RT_CHECK(same(5, 12, 0, "ily"));
    RT_CHECK(same(9, 12, 0, "slow,"));
    RT_CHECK_EQ(fix(9, 12) >> 12, 0);
    RT_CHECK(same(15, 12, 0, "he"));
    RT_CHECK_EQ(NGTextBoxUpdate(&box), NG_TEXT_WAITING); /* Because of the \f */

    RT_CHECK(NGTextBoxNext(&box));
    NGTextBoxSetSpeed(&box, 0);
    RT_CHECK_EQ(NGTextBoxUpdate(&box), NG_TEXT_DONE);
    RT_CHECK(same(5, 11, 0, "turns."));
    RT_CHECK(!NGTextBoxNext(&box));
    u8 left = 0;
    for (u8 x = 0; x < 40; x++) {
        for (u8 y = 8; y < 16; y++)
            left |= (fix(x, y) != 0);
    }
    RT_CHECK(!left);

    NGTextBoxOpen(&box, "");
    RT_CHECK_EQ(NGTextBoxUpdate(&box), NG_TEXT_DONE);
    NGTextBoxOpen(&box, "exactly 12 l\n\n34");
    RT_CHECK_EQ(NGTextBoxUpdate(&box), NG_TEXT_DONE);
    RT_CHECK(same(5, 11, 0, "exactly"));
    RT_CHECK(same(16, 11, 0, "l"));
    RT_CHECK(same(5, 13, 0, "34"));
    NGTextBoxClose(&box);
}

/* ---- Pictures and fonts from assets.yaml ---- */

static void test_tiles(void) {
    rt_case("pictures and fonts");
    const NGFixImage *logo = &NGFixImage_logo;
    RT_CHECK(logo->tile >= 0x464);
    RT_CHECK_EQ(logo->palette, NGPAL_LOGO);
    RT_CHECK(NGPAL_LOGO < 16);
    NGFixDrawImage(36, 20, logo);
    RT_CHECK_EQ(fix(36, 20), (logo->palette << 12) + logo->tile);
    RT_CHECK_EQ(fix(37, 20), (logo->palette << 12) + logo->tile + 1);
    RT_CHECK_EQ(fix(36, 21), (logo->palette << 12) + logo->tile + logo->width);
    RT_CHECK_EQ(fix(39, 20), (logo->palette << 12) + logo->tile + 3);
    RT_CHECK_EQ(fix(0, 21), 0); /* Cut off at the edge */
    RT_CHECK_EQ(NGFIX_SMALL_FONT + ' ', logo->tile + logo->width * logo->height);
}

/* ---- Sprite text ---- */

static void test_sprite_text(void) {
    rt_case("sprite text");
    NGSpriteText *t =
        NGSpriteTextCreate(&ng_arena_state, &NGVisualAsset_big_font, 8, NG_GRAPHIC_LAYER_UI);
    RT_CHECK(t != NULL);
    if (!t)
        return;
    rt_frames(2);
    NGGraphic *g = NGSpriteTextGetGraphic(t);
    RT_CHECK(!NGGraphicGetSpriteRange(g, NULL, NULL));

    NGSpriteTextSet(t, "Go 12");
    NGSpriteTextPlace(t, 160, 100, NG_GRAPHIC_SCALE_ONE);
    rt_frames(2);
    rt_scan();
    const u32 *tiles = NGVisualAsset_big_font.tilemap;
    const char *text = "GO 12";
    for (u8 i = 0; i < 5; i++) {
        u16 frame = (u16)(text[i] - ' ');
        for (u8 row = 0; row < 2; row++) {
            u32 want = tiles[frame * 2 + row];
            RtTile at = rt_graphic_tile_at(g, (s16)(120 + i * 16), (s16)(84 + row * 16));
            RT_CHECK_EQ(at.tile, ((want >> 16) & 0xFFFF) | ((want & 0xF0) << 12));
        }
    }
    RT_CHECK_EQ(rt_graphic_tile_at(g, 119, 90).sprite, 0);
    RT_CHECK_EQ(rt_graphic_tile_at(g, 200, 90).sprite, 0);

    NGSpriteTextSet(t, "GO 13"); /* The same length */
    rt_frames(2);
    rt_scan();
    RT_CHECK_EQ(rt_graphic_tile_at(g, 184, 84).tile, tiles[('3' - ' ') * 2] >> 16);

    NGSpriteTextSet(t, "0123456789"); /* No more than 8 */
    NGSpriteTextPlace(t, 160, 100, 128);
    rt_frames(2);
    RT_CHECK_EQ(NGGraphicGetWidth(g), 128);
    RT_CHECK_EQ(NGGraphicGetX(g), 160 - 32);
    RT_CHECK_EQ(NGGraphicGetY(g), 100 - 8);
    NGSpriteTextSet(t, "");
    rt_frames(2);
    RT_CHECK(!NGGraphicGetSpriteRange(g, NULL, NULL));
    NGSpriteTextDestroy(t);

    NGArena small;
    u8 memory[64];
    NGArenaInit(&small, memory, sizeof(memory));
    RT_CHECK(!NGSpriteTextCreate(&small, &NGVisualAsset_big_font, 8, NG_GRAPHIC_LAYER_UI));
    RT_CHECK_EQ(NGArenaUsed(&small), 0);
    RT_CHECK(!NGSpriteTextCreate(&ng_arena_state, &NGVisualAsset_boxer, 8, NG_GRAPHIC_LAYER_UI));
}

int main(void) {
    NGEngineInit();
    test_gauge();
    test_counter();
    test_text_box();
    test_tiles();
    test_sprite_text();
    rt_done();
}
