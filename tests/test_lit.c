/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * Host-compiled unit tests for lit.c: who gets light in which frame, on a clock that the test
 * moves, and for the light on flat surfaces.
 */

#include "../progear/src/sdk_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <camera.h>
#include <lit.h>
#include <ng_vramq.h>

#define ASSERT_EQ(actual, expected, msg)                                                    \
    do {                                                                                    \
        long a_ = (long)(actual), e_ = (long)(expected);                                    \
        if (a_ != e_) {                                                                     \
            fprintf(stderr, "FAIL line %d: %s: got %ld, not %ld\n", __LINE__, msg, a_, e_); \
            g_failures++;                                                                   \
        }                                                                                   \
    } while (0)

static int g_failures;

/* === The engine around it === */

void (*_ng_lit_first)(void);
void (*_ng_lit_rest)(void);
void (*_ng_lit_clear)(void);
u8 _ng_lit_active;

static u32 now;         /* In lines */
static u8 lit_cost;     /* For each palette of a thing, 0 for floors */
static u8 queue_room;   /* Palettes per frame */
static u16 vblank_used; /* Words for sprites */
static u16 vram_words[NG_VRAMQ_WORDS + 1];
u16 *ng_vramq_buffer = vram_words;
u16 *ng_vramq_head, *ng_vramq_limit;
static u8 queued;
static u16 times[256]; /* That a palette got colors */
static NGColor colors_of[256][NG_PAL_SIZE];

u16 _NGEngineLine(void) {
    return (u16)(now % NG_FRAME_LINES);
}
u16 _NGEngineLinesToDeadline(u16 line) {
    (void)line;
    return 0xFFFF;
}
u16 _NGEngineLinesLeft(u16 line) {
    return (u16)(NG_FRAME_LINES - line);
}
/* The bank that nobody sees. What goes to both of them gets there with the next frame */
static NGColor hidden_colors[256][NG_PAL_SIZE];
static u8 for_both[256], has_hidden[256];
u8 ng_pal_where[256];
static u16 copied;
NGPalBanks ng_pal_banks;

static NGColor *queue(NGColor *colors) {
    if (queued >= queue_room)
        return NULL;
    queued++;
    now += lit_cost;
    return colors;
}
NGColor *NGPalQueueAlloc(u8 palette) {
    NGColor *colors = queue(colors_of[palette]);
    if (colors) {
        times[palette]++;
        for_both[palette] = !has_hidden[palette];
    }
    return colors;
}
NGColor *_NGPalQueueHidden(u8 palette) {
    NGColor *colors = ng_pal_banks == NG_PAL_READY ? queue(hidden_colors[palette]) : NULL;
    if (colors) {
        has_hidden[palette] = 1;
        for_both[palette] = 0;
    }
    return colors;
}
void NGLightingAdjustColors(NGColor *out, const NGColor *colors, u16 count) {
    (void)out;
    (void)colors;
    (void)count;
}
void _NGPalUseBoth(void) {
    memset(has_hidden, 0, sizeof(has_hidden));
    if (ng_pal_banks != NG_PAL_ONE_BANK)
        return;
    ng_pal_banks = NG_PAL_COPIES;
    copied = 0;
}
void _NGPalCopy(u8 count) {
    for (; count && copied < 256; count--, copied++)
        memcpy(hidden_colors[copied], colors_of[copied], sizeof(colors_of[0]));
}
static void swap_banks(void) {
    static NGColor other[256][NG_PAL_SIZE];
    memcpy(other, colors_of, sizeof(other));
    memcpy(colors_of, hidden_colors, sizeof(other));
    memcpy(hidden_colors, other, sizeof(other));
}
void _NGPalShowHidden(void) {
    swap_banks();
    memset(has_hidden, 0, sizeof(has_hidden));
    ng_pal_banks = NG_PAL_COPIES_BACK;
    copied = 0;
}
void _NGPalUseOne(void) {
    ng_pal_banks = NG_PAL_ONE_BANK;
}
static void upload_banks(void) {
    for (u16 i = 0; i < 256; i++) {
        if (for_both[i])
            memcpy(hidden_colors[i], colors_of[i], sizeof(colors_of[0]));
        for_both[i] = 0;
    }
    if (copied < 256)
        return;
    if (ng_pal_banks == NG_PAL_COPIES) {
        ng_pal_banks = NG_PAL_READY;
    } else if (ng_pal_banks == NG_PAL_COPIES_BACK) {
        swap_banks();
        ng_pal_banks = NG_PAL_ONE_BANK;
    }
}
void NGPalQueueSet(u8 palette, const NGColor colors[NG_PAL_SIZE]) {
    memcpy(colors_of[palette], colors, sizeof(colors_of[0]));
}

void NGPalSet(u8 palette, const NGColor colors[NG_PAL_SIZE]) {
    NGPalQueueSet(palette, colors);
}

static s16 camera_x;
void _NGCameraGetView(NGCameraView *view) {
    *view = (NGCameraView){.x = camera_x, .scale = 256, .plan_scale = 256};
}
u16 NGCameraGetVisibleWidth(void) {
    return 320;
}
u16 NGCameraGetVisibleHeight(void) {
    return 224;
}

static struct {
    s16 x, y;
    u8 flip_h, shown;
} actors[4];
u8 _NGActorGetPlace(NGActorHandle actor, s16 dx, s16 dy, const NGSceneArea *area,
                    NGActorPlace *out) {
    if (!actor || actor > 4)
        return 0;
    s16 x = actors[actor - 1].x, y = actors[actor - 1].y;
    out->flip_h = actors[actor - 1].flip_h;
    out->flip_v = 0;
    out->x = (s16)(out->flip_h ? x - dx : x + dx);
    out->y = (s16)(y + dy);
    out->seen = actors[actor - 1].shown && x >= area->left && x <= area->right && y >= area->top &&
                y <= area->bottom;
    return 1;
}

static NGTilemapZones zones;
u8 _NGTilemapGetZones(NGTilemapHandle tilemap, NGTilemapZones *out) {
    *out = zones;
    return tilemap == 1;
}

static NGLayerView layer_view;
u8 _NGParallaxGetView(NGParallaxHandle layer, NGLayerView *out) {
    *out = layer_view;
    out->left = (s16)(camera_x - layer_view.world_x);
    out->right = (s16)(out->left + 319);
    return layer == 1;
}
void NGPalClear(u8 palette) {
    memset(colors_of[palette], 0, sizeof(colors_of[0]));
}
void NGPalFlushVBlank(void) {
    queued = 0;
}
void _NGEngineWaitShown(void) {}

/* A frame in which the game takes `before` lines, and the engine `after` for the picture */
static void frame(u16 before, u16 after) {
    now += NG_FRAME_LINES - now % NG_FRAME_LINES;
    queued = 0;
    upload_banks();
    ng_vramq_head = ng_vramq_buffer;
    ng_vramq_limit = ng_vramq_buffer + NG_VRAMQ_WORDS;
    now += before;
    _ng_lit_first();
    ng_vramq_head += NG_MIN(NGVramQFree(), vblank_used);
    now += after;
    _ng_lit_rest();
}

static u16 lit_in(u16 count, u16 before, u8 first, u8 last) {
    u16 sum = 0;
    for (u16 i = first; i <= last; i++)
        times[i] = 0;
    for (; count; count--)
        frame(before, 20);
    for (u16 i = first; i <= last; i++)
        sum = (u16)(sum + times[i]);
    return sum;
}

static NGDynLightWorld world;
static const NGDynLightMaterial stone = {
    .bucket_count = 3,
    .buckets = {{20, 20, 20, 0, 0, 127}, {30, 10, 5, 0, 0, 127}, {31, 31, 0, 0, 0, 127}}};
static const NGDynLightMaterial tin = {.bucket_count = 2,
                                       .buckets = {{9, 9, 9, 0, 0, 127}, {5, 5, 5, 0, 0, 127}}};

/* Something about the light is different in each frame */
static void flicker(void) {
    static u8 bright;
    bright = (u8)(bright < 10 ? bright + 1 : 0);
    NGDynLightSetPoint(&world, 0, 100, 100, 40, (u8)(20 + bright), 20, 20, 200);
}

static void begin(void) {
    if (_ng_lit_clear)
        _ng_lit_clear();
    memset(times, 0, sizeof(times));
    memset(colors_of, 0, sizeof(colors_of));
    lit_cost = 40;
    queue_room = 64;
    vblank_used = 200;
    camera_x = 0;
    NGLitSetBudget(24, 160);
    NGDynLightWorldInit(&world, 8, 8, 8);
}

static NGLitHandle thing(const NGDynLightWorld *lights, const NGDynLightMaterial *material,
                         u8 palette) {
    NGLitHandle lit = NGLitCreate(lights, material, palette);
    if (lit != NG_LIT_INVALID)
        NGLitSetPos(lit, 0, 0);
    return lit;
}

/* === Tests === */

static void test_colors(void) {
    begin();
    NGLitHandle a = thing(&world, &stone, 20);
    NGLitSetGlow(a, 1);
    NGLitSetPos(a, 50, 50);
    frame(100, 20);
    ASSERT_EQ(colors_of[20][0], NG_COLOR_REFERENCE, "color 0");
    ASSERT_EQ(colors_of[20][1], NG_RGB(5, 5, 5), "a quarter of the light");
    ASSERT_EQ(colors_of[20][3], NG_RGB(31, 31, 0), "the last one shines");
    ASSERT_EQ(colors_of[20][4], NG_COLOR_BLACK, "no old colors in the rest");
    ASSERT_EQ(times[20], 1, "lit at once, and only once");

    NGLitSetGlow(a, 200);
    frame(100, 20);
    ASSERT_EQ(colors_of[20][1], NG_RGB(20, 20, 20), "all of them shine");
}

static void test_idle(void) {
    begin();
    NGLitHandle a = thing(&world, &stone, 20);
    NGLitHandle b = thing(&world, &tin, 21);
    NGLitSetPos(b, 90, 0);
    frame(50, 20);
    ASSERT_EQ(lit_in(50, 50, 20, 21), 0, "nothing changes, so nothing is lit");
    NGDynLightSetPoint(&world, 0, 100, 100, 40, 20, 20, 20, 200);
    ASSERT_EQ(lit_in(10, 50, 20, 21), 2, "each once after a change");
    NGDynLightSetPoint(&world, 0, 100, 100, 40, 20, 20, 20, 200);
    NGDynLightSetEnabled(&world, 3, 0);
    NGDynLightSetAmbient(&world, 8, 8, 8);
    ASSERT_EQ(lit_in(10, 50, 20, 21), 0, "the same values are no change");
    NGLitSetPos(b, 91, 0);
    ASSERT_EQ(lit_in(10, 50, 20, 21), 0, "one pixel is not");
    NGLitSetPos(b, 92, 0);
    ASSERT_EQ(lit_in(10, 50, 21, 21), 1, "two are");
    NGLitSetFlip(a, 1, 0);
    ASSERT_EQ(lit_in(10, 50, 20, 20), 1, "mirrored");
    NGLitSetActive(a, 0);
    NGLitSetFlip(a, 0, 0);
    ASSERT_EQ(lit_in(10, 50, 20, 20), 0, "not active");
    NGLitSetActive(a, 1);
    ASSERT_EQ(lit_in(10, 50, 20, 20), 1, "active again");
    NGLitRefresh(a);
    ASSERT_EQ(lit_in(1, 250, 20, 20), 1, "at once, and with no time left");
    NGLitDestroy(a);
    NGLitRefresh(a);
    flicker();
    ASSERT_EQ(lit_in(10, 50, 20, 20), 0, "destroyed");
}

/* Only what a light reaches needs new colors when it changes */
static void test_reach(void) {
    begin();
    NGLitHandle a = thing(&world, &stone, 20), b = thing(&world, &tin, 21);
    NGLitSetPos(b, 600, 0);
    NGDynLightSetPoint(&world, 0, 0, 0, 40, 20, 20, 20, 200);
    NGDynLightSetPoint(&world, 1, 600, 0, 40, 20, 20, 20, 200);
    frame(50, 20);
    for (u8 i = 0; i < 20; i++) {
        flicker(); /* Is at 100 */
        frame(50, 20);
    }
    ASSERT_EQ(times[20], 11, "whenever it has its turn");
    ASSERT_EQ(times[21], 1, "never again");
    NGDynLightSetPoint(&world, 0, 100, 500, 40, 20, 20, 20, 200);
    ASSERT_EQ(lit_in(10, 50, 20, 20), 1, "the light went away");
    NGDynLightSetPoint(&world, 0, 100, 600, 40, 20, 20, 20, 200);
    ASSERT_EQ(lit_in(10, 50, 20, 21), 0, "it is away");
    NGDynLightSetPoint(&world, 2, 0, 1, 40, 5, 5, 5, 0);
    ASSERT_EQ(lit_in(10, 50, 20, 21), 2, "one that shines everywhere");
    NGDynLightSetAmbient(&world, 9, 8, 8);
    ASSERT_EQ(lit_in(10, 50, 20, 21), 2, "ambient light");
    NGDynLightSetEnabled(&world, 1, 0);
    ASSERT_EQ(lit_in(10, 50, 20, 20), 0, "far from the one that goes out");
    NGDynLightSetEnabled(&world, 1, 1);
    ASSERT_EQ(lit_in(10, 50, 21, 21), 1, "close to it");
    NGLitSetPos(a, 700, 10);
    ASSERT_EQ(lit_in(10, 50, 20, 20), 1, "it moved to another light");
    NGDynLightSetPoint(&world, 1, 601, 0, 40, 20, 20, 20, 200);
    ASSERT_EQ(lit_in(10, 50, 20, 21), 2, "that is the one that counts now");

    /* Three worlds, which is more than there is memory for */
    static NGDynLightWorld others[2];
    for (u8 i = 0; i < 2; i++) {
        NGDynLightWorldInit(&others[i], 5, 5, 5);
        thing(&others[i], &tin, (u8)(22 + i));
    }
    frame(50, 20);
    ASSERT_EQ(lit_in(10, 50, 20, 23), 0, "nothing changes");
    NGDynLightSetAmbient(&others[1], 6, 5, 5);
    ASSERT_EQ(lit_in(10, 50, 23, 23), 1, "only the last one");
    ASSERT_EQ(lit_in(10, 50, 20, 23), 0, "nothing else");

    /* No place, no light */
    NGLitHandle c = NGLitCreate(&world, &tin, 30);
    flicker();
    ASSERT_EQ(lit_in(10, 50, 30, 30), 0, "it has no place yet");
    NGLitSetActive(c, 1);
    ASSERT_EQ(lit_in(10, 50, 30, 30), 0, "and still not");
    NGLitSetPos(c, 0, 0);
    ASSERT_EQ(lit_in(1, 250, 30, 30), 1, "now, at once");
    NGLitFollow(c, NG_ACTOR_INVALID, 0, 0);
    NGDynLightSetAmbient(&world, 1, 1, 1);
    ASSERT_EQ(lit_in(10, 50, 30, 30), 0, "nothing to follow");
}

static void test_budget(void) {
    begin();
    NGLitHandle a[6];
    for (u8 i = 0; i < 6; i++)
        a[i] = thing(&world, &stone, (u8)(20 + i));
    frame(20, 20);
    for (u8 i = 0; i < 6; i++)
        times[20 + i] = 0;
    /* The rest of the engine takes 20 lines, and 10 stay free */
    for (u8 i = 0; i < 60; i++) {
        flicker();
        u32 vblank = now + NG_FRAME_LINES - now % NG_FRAME_LINES;
        frame((u16)(100 + i), 20);
        ASSERT_EQ(now <= vblank + NG_FRAME_LINES, 1, "never late");
    }
    u16 low = 999, high = 0;
    for (u8 i = 0; i < 6; i++) {
        low = NG_MIN(low, times[20 + i]);
        high = NG_MAX(high, times[20 + i]);
    }
    /* 134 lines are 3 of them, and at the end 75 only one */
    ASSERT_EQ(low >= 18 && high - low <= 1, 1, "everybody has the same share");

    /* The game takes all of the time. 18 lines per frame are saved for one that takes 41 */
    u16 lit = 0;
    for (u8 i = 0; i < 100; i++) {
        flicker();
        lit = (u16)(lit + lit_in(1, 240, 20, 25));
    }
    ASSERT_EQ(lit >= 40 && lit <= 48, 1, "it goes on without any time left");

    /* A frame that is late waits for the next VBlank anyway */
    flicker();
    ASSERT_EQ(lit_in(1, NG_FRAME_LINES + 30, 20, 25) >= 3, 1, "a late one has time again");

    /* No credit for later if nothing has to wait now */
    lit_in(20, 50, 20, 25);
    flicker();
    ASSERT_EQ(lit_in(2, 240, 20, 25), 0, "nothing was saved");

    /* Sprites need the whole VBlank */
    for (u8 i = 0; i < 6; i++)
        NGLitSetPriority(a[i], NG_LIT_HIGH);
    flicker();
    lit_cost = 1;
    vblank_used = NG_VRAMQ_WORDS;
    ASSERT_EQ(lit_in(1, 50, 20, 25), 4, "a few find room");
    ASSERT_EQ(lit_in(2, 50, 20, 25), 2, "and then the others");
    vblank_used = NG_VRAMQ_WORDS - 200;
    flicker();
    ASSERT_EQ(lit_in(1, 50, 20, 25), 6, "there is a little more");
    vblank_used = 200;
    lit_cost = 40;

    NGLitSetBudget(24, 50);
    flicker();
    ASSERT_EQ(lit_in(1, 0, 20, 25), 1, "no more than the limit");
}

static void test_priority(void) {
    begin();
    NGLitHandle a[8];
    for (u8 i = 0; i < 8; i++)
        a[i] = thing(&world, &stone, (u8)(20 + i));
    NGLitSetPriority(a[2], NG_LIT_HIGH);
    NGLitSetPriority(a[5], NG_LIT_LOW);
    frame(20, 20);
    memset(times, 0, sizeof(times));
    for (u16 i = 0; i < 400; i++) {
        flicker();
        frame(150, 20);
    }
    ASSERT_EQ(times[22] > times[20] * 19 / 10 && times[22] < times[20] * 21 / 10, 1, "high: twice");
    ASSERT_EQ(times[25] > times[20] * 4 / 10 && times[25] < times[20] * 6 / 10, 1, "low: half");
    ASSERT_EQ(times[20] - times[27] < 3 && times[27] - times[20] < 3, 1, "the others: the same");
}

static void test_actors(void) {
    begin();
    actors[0].x = 160;
    actors[0].y = 100;
    actors[0].flip_h = 0;
    actors[0].shown = 1;
    NGLitHandle a = thing(&world, &stone, 20);
    NGLitFollow(a, 1, 10, -30);
    NGDynLightSetPoint(&world, 0, 170, 70, 0, 31, 31, 31, 40);
    frame(50, 20);
    ASSERT_EQ(NGColorGetRed(colors_of[20][1]) == 5, 1, "exactly at the light, which is flat there");

    actors[0].x = -70;
    ASSERT_EQ(lit_in(5, 50, 20, 20), 0, "outside");
    actors[0].x = -60;
    ASSERT_EQ(lit_in(5, 50, 20, 20), 1, "almost in the picture");
    camera_x = 400;
    flicker();
    ASSERT_EQ(lit_in(5, 50, 20, 20), 0, "the camera went away");
    camera_x = 0;
    actors[0].shown = 0;
    ASSERT_EQ(lit_in(5, 50, 20, 20), 0, "hidden");
    actors[0].shown = 1;
    ASSERT_EQ(lit_in(5, 50, 20, 20), 1, "and shown again");
    actors[0].flip_h = 1;
    ASSERT_EQ(lit_in(5, 50, 20, 20), 1, "it turned around");
    actors[1] = actors[0];
    NGLitFollow(a, 2, 10, -30);
    ASSERT_EQ(lit_in(1, 250, 20, 20), 1, "another actor: at once");
    NGLitFollow(a, 9, 10, -30);
    frame(50, 20);
    flicker();
    ASSERT_EQ(lit_in(5, 50, 20, 20), 0, "no such actor");
}

static void test_flash(void) {
    static const NGColor white[NG_PAL_SIZE] = {0, 77, 77};
    begin();
    NGLitHandle a = thing(&world, &stone, 20);
    frame(50, 20);
    NGLitFlash(a, white, 3);
    for (u8 i = 0; i < 3; i++) {
        flicker();
        frame(50, 20);
        ASSERT_EQ(colors_of[20][1], 77, "white for 3 frames");
    }
    frame(263, 20);
    ASSERT_EQ(colors_of[20][1] != 77, 1, "then the light is back, even in a late frame");

    /* Several at once, with nothing that changes meanwhile */
    NGColor before[NG_PAL_SIZE];
    begin();
    a = thing(&world, &stone, 20);
    frame(50, 20);
    memcpy(before, colors_of[20], sizeof(before));
    NGLitFlash(a, white, 1);
    frame(50, 20);
    ASSERT_EQ(colors_of[20][1], 77, "white again");
    frame(50, 20);
    ASSERT_EQ(memcmp(before, colors_of[20], sizeof(before)), 0, "all colors are as before");

    NGLitFlash(a, white, 1);
    frame(50, 20);
    NGLitSetMaterial(a, &tin);
    frame(50, 20);
    NGColor tinned[NG_PAL_SIZE];
    memcpy(tinned, colors_of[20], sizeof(tinned));
    begin();
    thing(&world, &tin, 21);
    frame(50, 20);
    ASSERT_EQ(memcmp(tinned, colors_of[21], sizeof(tinned)), 0, "made of something else meanwhile");
}

static void test_limits(void) {
    static NGDynLightMaterial many[NG_LIT_MATERIALS + 1];
    begin();
    NGLitHandle a[NG_LIT_MAX];
    for (u8 i = 0; i < NG_LIT_MAX; i++) {
        a[i] = thing(&world, &tin, i);
        ASSERT_EQ(a[i] != NG_LIT_INVALID, 1, "there is room");
    }
    ASSERT_EQ(thing(&world, &tin, 99), NG_LIT_INVALID, "no more things");
    for (u8 i = 0; i <= NG_LIT_MATERIALS; i++)
        many[i] = tin;
    /* The first thing leaves the common material, and so do the others */
    for (u8 i = 0; i < NG_LIT_MATERIALS - 1; i++)
        NGLitSetMaterial(a[i], &many[i]);
    frame(0, 0);
    memset(times, 0, sizeof(times));
    NGLitSetMaterial(a[20], &many[NG_LIT_MATERIALS]);
    frame(0, 0);
    ASSERT_EQ(times[20], 0, "no more materials: it stays what it is");
    NGLitDestroy(a[3]);
    ASSERT_EQ(thing(&world, &many[4], 98) != NG_LIT_INVALID, 1, "a slot is free again");
    NGLitSetMaterial(a[20], &many[NG_LIT_MATERIALS]);
    frame(0, 0);
    ASSERT_EQ(times[20], 1, "and a material");

    /* There is room for a few palettes only */
    queue_room = 3;
    lit_cost = 1;
    flicker();
    ASSERT_EQ(lit_in(1, 0, 0, 98), 3, "the queue is full");
    ASSERT_EQ(lit_in(40, 0, 0, 98), NG_LIT_MAX - 3, "the others come later");
    _ng_lit_clear();
    NGLitRefresh(a[0]);
    ASSERT_EQ(lit_in(5, 0, 0, 98), 0, "all gone");
}

static void test_level(void) {
    NGDynLightWorldInit(&world, 4, 5, 6);
    ASSERT_EQ(NGDynLightLevelAt(&world, 0, 0), NG_DYNLIGHT_LEVEL(4, 5, 6), "ambient");
    NGDynLightSetPoint(&world, 1, 300, 200, 60, 20, 10, 0, 100);
    ASSERT_EQ(NGDynLightLevelAt(&world, 300, 200), NG_DYNLIGHT_LEVEL(24, 15, 6), "below a light");
    ASSERT_EQ(NGDynLightLevelAt(&world, 401, 200), NG_DYNLIGHT_LEVEL(4, 5, 6), "out of reach");
    ASSERT_EQ(NGDynLightLevelAt(&world, 380, 280), NG_DYNLIGHT_LEVEL(4, 5, 6), "also at an angle");
    u16 last = 24;
    for (s16 x = 300; x <= 410; x++) {
        u16 r = NGDynLightLevelAt(&world, x, 200) >> 10;
        ASSERT_EQ(r <= last && last - r <= 1, 1, "it fades");
        ASSERT_EQ(r, NGDynLightLevelAt(&world, (s16)(600 - x), 200) >> 10, "to both sides");
        s16 d2 = (s16)((x - 300) * (x - 300));
        long left = d2 >= 10000 ? 0 : (10000L - d2) / 10;
        long exact = 4 + 20 * left * left / 1000000;
        ASSERT_EQ(labs(r - exact) <= 1, 1, "(1 - d^2/r^2)^2");
        last = r;
    }
    /* All sizes that there can be */
    for (u16 radius = 1; radius < 1500; radius++) {
        NGDynLightSetPoint(&world, 1, 0, 0, 60, 31, 0, 0, radius);
        u16 reach = (u16)NG_MIN(NG_MAX(radius, 33), 720);
        ASSERT_EQ(NGDynLightLevelAt(&world, 0, 0) >> 10, 31, "the middle");
        ASSERT_EQ(NGDynLightLevelAt(&world, 0, (s16)(reach + 1)) >> 10, 4, "outside");
        u16 half = NGDynLightLevelAt(&world, (s16)(-reach / 2), 0) >> 10;
        ASSERT_EQ(half >= 20 && half <= 23, 1, "half way: 9/16 of it");
    }
    NGDynLightSetPoint(&world, 1, 5, 5, 60, 3, 0, 31, 0);
    ASSERT_EQ(NGDynLightLevelAt(&world, 9000, 0), NG_DYNLIGHT_LEVEL(6, 4, 31),
              "from everywhere, and too bright: less of all colors");
    NGDynLightWorldInit(&world, 1, 1, 1);
    for (u8 l = 0; l < NG_DYNLIGHT_MAX; l++)
        NGDynLightSetPoint(&world, l, 50, 50, 9, 2, 1, 0, 100);
    ASSERT_EQ(NGDynLightLevelAt(&world, 50, 50),
              NG_DYNLIGHT_LEVEL(1 + 2 * NG_DYNLIGHT_MAX, 1 + NG_DYNLIGHT_MAX, 1), "all of them");
    /* Rows are the same as single points */
    NGDynLightWorldInit(&world, 1, 2, 3);
    static const s16 steps[] = {1, 7, 16, 48, 256};
    for (u16 i = 0; i < 3000; i++) {
        for (u8 l = 0; l < 3; l++)
            NGDynLightSetPoint(&world, l, (s16)(rand() % 900 - 200), (s16)(rand() % 400 - 50), 9,
                               (u8)(rand() % 32), (u8)(rand() % 32), (u8)(rand() % 32),
                               (u16)(1 + rand() % 800));
        s16 x = (s16)(rand() % 700 - 200), y = (s16)(rand() % 300), step = steps[i % 5];
        u8 count = (u8)(1 + rand() % NG_DYNLIGHT_ROW_MAX);
        u16 row[NG_DYNLIGHT_ROW_MAX + 1];
        row[count] = 0xABCD;
        NGDynLightLevelRow(&world, x, y, step, count, row);
        for (u8 k = 0; k < count; k++)
            ASSERT_EQ(row[k], NGDynLightLevelAt(&world, (s16)(x + k * step), y), "a row");
        ASSERT_EQ(row[count], 0xABCD, "no more than that");
    }
    NGDynLightWorldInit(&world, 4, 5, 6);
    NGDynLightSetPoint(&world, 1, 5, 5, 60, 3, 0, 31, 0);
    NGDynLightWorld other;
    NGDynLightWorldInit(&other, 1, 1, 1);
    ASSERT_EQ(NGDynLightLevelAt(&other, 0, 0), NG_DYNLIGHT_LEVEL(1, 1, 1), "another world");
    ASSERT_EQ(NGDynLightLevelAt(&world, 0, 0), NG_DYNLIGHT_LEVEL(6, 4, 31), "and the first again");

    static const NGColor some[NG_PAL_SIZE] = {0, NG_RGB(31, 16, 8), NG_RGB(1, 2, 3)};
    NGDynLightPrepped m;
    NGColor out[NG_PAL_SIZE];
    NGDynLightPrepPalette(some, &m);
    NGDynLightComputeLevel(&m, NG_DYNLIGHT_LEVEL(16, 16, 8), out);
    ASSERT_EQ(out[0], NG_COLOR_REFERENCE, "color 0");
    ASSERT_EQ(out[1], NG_RGB(15, 8, 2), "half of it, and a quarter of the blue");
    NGDynLightWorldInit(&world, 16, 16, 8);
    NGColor even[NG_PAL_SIZE];
    NGDynLightComputeAmbient(&world, &stone, even);
    NGDynLightPrepMaterial(&stone, &m);
    NGDynLightComputeLevel(&m, NG_DYNLIGHT_LEVEL(16, 16, 8), out);
    ASSERT_EQ(memcmp(out, even, sizeof(out)), 0, "the same as in ambient light");
}

static const NGColor pavement[NG_PAL_SIZE] = {0, NG_RGB(31, 31, 31), NG_RGB(16, 16, 16)};

/* Is every zone in the picture what the light there makes of it? */
static u8 floor_is_right(s16 y0, s16 y1, u8 brightest) {
    s16 width = (s16)(zones.width_tiles * 16);
    s16 first = (s16)((camera_x - zones.world_x + 100 * width) / width - 100);
    s16 last = (s16)((camera_x + 319 - zones.world_x + 100 * width) / width - 100);
    for (s16 zone = first; zone <= last; zone++) {
        for (u8 row = 0; row < (zones.split_row ? 2 : 1); row++) {
            u16 level = NGDynLightLevelAt(&world, (s16)(zones.world_x + zone * width + width / 2),
                                          row ? y1 : y0);
            u16 r = (u16)NG_MIN(level >> 10, brightest);
            u8 slot = (u8)((zone + 50 * zones.count) % zones.count + (row ? zones.count : 0));
            if (NGColorGetRed(colors_of[zones.base_pal + slot][1]) != (31 * r) >> 5)
                return 0;
            /* All of these lights are red more than anything else, and have to stay so */
            u16 green = (level >> 5) & 31;
            if (r < level >> 10)
                green = (u16)(green * r / (level >> 10));
            if (abs(NGColorGetGreen(colors_of[zones.base_pal + slot][1]) - ((31 * green) >> 5)) > 1)
                return 0;
        }
    }
    return 1;
}

static u16 random16(void) {
    static u32 seed = 1;
    seed = seed * 1103515245u + 12345u;
    return (u16)(seed >> 16);
}

/* Lights and the camera move while there is never enough time. When the lights stand still,
 * everything is right soon after, whatever the camera does */
static void test_floor_at_random(void) {
    begin();
    zones = (NGTilemapZones){.base_pal = 100, .count = 24, .width_tiles = 1, .split_row = 3};
    NGLitHandle floor = NGLitCreateFloor(&world, 1, pavement, 236, 266);
    u16 wrong = 0;
    for (u16 round = 0; round < 3000; round++) {
        if (camera_x > 8000)
            camera_x = -1000;
        lit_cost = (u8)(random16() % 9);
        for (u8 i = (u8)(random16() % 6); i; i--) {
            u8 light = (u8)(random16() % 3);
            NGDynLightSetPoint(&world, light, (s16)(camera_x - 300 + random16() % 900), 230, 40,
                               (u8)(random16() % 32), 12, 4, (u16)(60 + random16() % 200));
            camera_x = (s16)(camera_x + random16() % 13);
            frame((u16)(random16() % 240), 20);
        }
        for (u8 i = 0; i < 40; i++) {
            camera_x = (s16)(camera_x + random16() % 5 - (round & 1) * 4);
            frame((u16)(20 + random16() % 100), 20);
        }
        wrong = (u16)(wrong + !floor_is_right(236, 266, 31));
    }
    ASSERT_EQ(wrong, 0, "rounds that end with an old zone");
    NGLitDestroy(floor);
}

static void test_floor(void) {
    begin();
    lit_cost = 0;
    zones = (NGTilemapZones){.base_pal = 100, .count = 28, .width_tiles = 1, .split_row = 3};
    NGDynLightSetPoint(&world, 0, 160, 230, 40, 20, 12, 4, 180);
    NGLitHandle floor = NGLitCreateFloor(&world, 1, pavement, 236, 266);
    ASSERT_EQ(floor != NG_LIT_INVALID, 1, "a floor");
    frame(263, 20);
    ASSERT_EQ(floor_is_right(236, 266, 31), 1, "all of it at once");
    frame(50, 20);
    ASSERT_EQ(lit_in(50, 50, 0, 255), 0, "nothing changes");

    /* A step to the right: one zone comes in */
    camera_x = 16;
    ASSERT_EQ(lit_in(1, 250, 0, 255), 2, "both rows of one zone");
    for (camera_x = 17; camera_x < 1200; camera_x = (s16)(camera_x + 7)) {
        frame(263, 20);
        ASSERT_EQ(floor_is_right(236, 266, 31), 1, "on the way to the right");
    }
    for (; camera_x > -300; camera_x = (s16)(camera_x - 13)) {
        frame(263, 20);
        ASSERT_EQ(floor_is_right(236, 266, 31), 1, "and back, also below 0");
    }
    camera_x = 0;

    /* The light moves: within some frames all is right, also while the camera moves */
    frame(50, 20);
    for (u8 i = 0; i < 20; i++) {
        NGDynLightSetPoint(&world, 0, (s16)(60 + i * 10), 230, 40, 20, 12, 4, 180);
        for (u8 n = 0; n < 8; n++) {
            camera_x++;
            frame(50, 20);
        }
        ASSERT_EQ(floor_is_right(236, 266, 31), 1, "after the light moved");
    }
    NGLitSetBrightest(floor, 14);
    frame(50, 20);
    ASSERT_EQ(floor_is_right(236, 266, 14), 1, "never brighter");

    /* The queue takes 5 palettes per frame */
    queue_room = 5;
    NGDynLightSetAmbient(&world, 1, 1, 1);
    for (u8 i = 0; i < 14; i++)
        frame(50, 20);
    ASSERT_EQ(floor_is_right(236, 266, 14), 1, "a small queue");
    camera_x = 900;
    for (u8 i = 0; i < 14; i++)
        frame(50, 20);
    ASSERT_EQ(floor_is_right(236, 266, 14), 1, "and a jump");
    queue_room = 64;

    /* Wide zones, one row, and a map that begins somewhere else */
    zones = (NGTilemapZones){.world_x = -40, .base_pal = 60, .count = 8, .width_tiles = 3};
    for (camera_x = -200; camera_x < 300; camera_x = (s16)(camera_x + 11)) {
        frame(50, 20);
        ASSERT_EQ(floor_is_right(236, 0, 14), 1, "wide zones");
    }
    NGLitSetActive(floor, 0);
    NGDynLightSetAmbient(&world, 9, 9, 9);
    ASSERT_EQ(lit_in(10, 50, 0, 255), 0, "not active");
    NGLitDestroy(floor);
    NGLitSetActive(floor, 1);
    ASSERT_EQ(lit_in(10, 50, 0, 255), 0, "destroyed");
    ASSERT_EQ(NGLitCreateFloor(&world, 1, pavement, 0, 0) != floor, 1, "another handle");
    ASSERT_EQ(NGLitCreateFloor(&world, 1, pavement, 0, 0) != NG_LIT_INVALID, 1, "two floors");
    ASSERT_EQ(NGLitCreateFloor(&world, 1, pavement, 0, 0) != NG_LIT_INVALID, 1, "three floors");
    ASSERT_EQ(NGLitCreateFloor(&world, 1, pavement, 0, 0), NG_LIT_INVALID, "not four");
}

/* === Pictures === */

#define COLUMNS 30
#define ZONES   30
static u8 picture_colors[2 * COLUMNS][NG_PICTURE_PLACE];
static const NGPictureZones picture = {.colors = (const u8 (*)[NG_PICTURE_PLACE])picture_colors,
                                       .palette = 80,
                                       .zones = ZONES,
                                       .bands = 2,
                                       .rows = {2, 3}};
static const NGVisualAsset picture_asset = {.name = "wall",
                                            .width_pixels = COLUMNS * 16,
                                            .height_pixels = 80,
                                            .width_tiles = COLUMNS,
                                            .height_tiles = 5,
                                            .zones = &picture};

/* In frames, for each palette: how long it has not had the light that is there */
static u16 wrong_for[256];

static u16 wrong_places(void) {
    u16 wrong = 0;
    s16 left = (s16)(camera_x - layer_view.world_x);
    for (s16 x = (s16)(left - (left & 15)); x < left + 320; x = (s16)(x + 16)) {
        if (!layer_view.endless && (x < 0 || x >= COLUMNS * 16))
            continue;
        u16 column = (u16)(((x >> 4) + 100 * COLUMNS) % COLUMNS);
        for (u8 band = 0; band < 2; band++) {
            u16 level;
            s16 y = (s16)(layer_view.world_y + (band ? 56 : 16));
            NGDynLightLevelRow(&world, (s16)(layer_view.world_x + x + 8), y, 16, 1, &level);
            NGColor right[NG_PAL_SIZE];
            _NGDynLightShadePlace(picture_colors[band * COLUMNS + column], level, right);
            u8 palette = (u8)(80 + band * ZONES + column % ZONES);
            u8 is_wrong = memcmp(right, colors_of[palette], sizeof(right)) != 0;
            wrong_for[palette] = (u16)(is_wrong ? wrong_for[palette] + 1 : 0);
            wrong = (u16)(wrong + is_wrong);
        }
    }
    return wrong;
}

static void test_picture(void) {
    begin();
    lit_cost = 0;
    for (u8 i = 0; i < 2 * COLUMNS; i++) {
        for (u8 k = 0; k < NG_PICTURE_PLACE; k++)
            picture_colors[i][k] = (u8)((random16() % 32) * 2);
    }
    layer_view = (NGLayerView){.asset = &picture_asset, .world_x = 40, .world_y = 60};
    NGDynLightSetPoint(&world, 0, 160, 100, 40, 20, 12, 4, 180);
    ASSERT_EQ(NGLitCreatePicture(&world, 2), NG_LIT_INVALID, "not in the scene");
    NGLitHandle wall = NGLitCreatePicture(&world, 1);
    ASSERT_EQ(wall != NG_LIT_INVALID, 1, "a picture");
    frame(50, 20);
    ASSERT_EQ(wrong_places(), 0, "all of it at once");
    ASSERT_EQ(lit_in(20, 50, 0, 255), 0, "nothing changes");

    for (u8 endless = 0; endless < 2; endless++) {
        layer_view.endless = endless;
        u16 wrong = 0;
        for (camera_x = 0; camera_x < 900; camera_x = (s16)(camera_x + 9)) {
            frame(50, 20);
            wrong = (u16)(wrong + wrong_places());
        }
        for (; camera_x > -700; camera_x = (s16)(camera_x - 11)) {
            frame(50, 20);
            wrong = (u16)(wrong + wrong_places());
        }
        ASSERT_EQ(wrong, 0, endless ? "it repeats" : "it ends");
    }

    /* Beams, with enough time and with too little of it, at the end of which they stand still */
    NGDynLightBeams beams = {
        .every = 130, .width = 60, .edge = 12, .lean = 5, .bottom = 300, .r = 20, .g = 9, .b = 3};
    NGDynLightSetBeams(&world, &beams);
    u16 wrong = 0;
    for (u16 i = 0; i < 2000; i++) {
        NGDynLightMoveBeams(&world, (s16)(i * 13 % 4000));
        camera_x = (s16)((i >> 2) - 200);
        frame(50, 20);
        wrong = (u16)(wrong + wrong_places());
    }
    ASSERT_EQ(wrong, 0, "beams that move with the camera");
    for (u16 i = 0; i < 400; i++) {
        lit_cost = (u8)(random16() % 12);
        for (u8 n = (u8)(random16() % 9); n; n--) {
            NGDynLightMoveBeams(&world, (s16)(random16() % 4000));
            camera_x = (s16)(camera_x + random16() % 9 - 4);
            frame((u16)(random16() % 240), 20);
        }
        if ((i & 31) == 0)
            NGDynLightSetBeams(&world, (i & 32) ? NULL : &beams);
        for (u8 n = 0; n < 40; n++)
            frame(20, 20);
        wrong = (u16)(wrong + wrong_places());
    }
    ASSERT_EQ(wrong, 0, "and at random");
    NGLitDestroy(wall);
}

/* Beams move over a floor and a wall, and all of them change once, so that this takes long. Then
 * there is less time than all of it needs. Nothing may wait for good: a place that has no turn
 * keeps the light of a beam that has long passed */
static void test_beams_share(void) {
    begin();
    lit_cost = 2;
    zones = (NGTilemapZones){.base_pal = 150, .count = 28, .width_tiles = 1, .split_row = 3};
    layer_view = (NGLayerView){.asset = &picture_asset, .world_y = 60, .endless = 1};
    NGDynLightBeams beams = {
        .every = 160, .width = 70, .edge = 15, .lean = 4, .bottom = 300, .r = 20, .g = 9, .b = 3};
    NGDynLightSetBeams(&world, &beams);
    NGLitCreateFloor(&world, 1, pavement, 236, 266);
    NGLitCreatePicture(&world, 1);
    for (u8 i = 0; i < 6; i++)
        thing(&world, &stone, (u8)(20 + i));
    for (u8 i = 0; i < 40; i++)
        frame(20, 20);
    ASSERT_EQ(wrong_places(), 0, "all of it with enough time");

    beams.r = 24;
    NGDynLightSetBeams(&world, &beams);
    memset(wrong_for, 0, sizeof(wrong_for));
    u16 longest = 0;
    for (u16 i = 0; i < 300; i++) {
        NGDynLightMoveBeams(&world, (s16)(i * 13));
        NGDynLightSetPoint(&world, 0, 0, 0, 40, (u8)(10 + (i & 7)), 9, 9, 30); /* On the things */
        camera_x = (s16)(400 - i);
        frame(i < 4 ? 20 : 200, 20);
        wrong_places();
        for (u16 p = 80; p < 80 + 2 * ZONES; p++)
            longest = NG_MAX(longest, wrong_for[p]);
    }
    ASSERT_EQ(longest < 16, 1, "no place keeps old light");
}

/* A new scene has all of its light before the first frame, however long that takes */
static void test_all(void) {
    begin();
    lit_cost = 30;
    queue_room = 5;
    camera_x = 100;
    layer_view = (NGLayerView){.asset = &picture_asset};
    NGLitCreatePicture(&world, 1);
    for (u8 i = 0; i < 20; i++)
        NGLitSetPos(thing(&world, &stone, (u8)(1 + i)), (s16)(100 + i * 10), 50);
    NGDynLightSetPoint(&world, 0, 160, 100, 40, 20, 12, 4, 180);
    NGLitLightAll();
    ASSERT_EQ(wrong_places(), 0, "the picture");
    u16 sum = 0;
    for (u8 i = 0; i < 20; i++)
        sum = (u16)(sum + times[1 + i]);
    ASSERT_EQ(sum, 20, "every thing once");
    ASSERT_EQ(lit_in(20, 50, 0, 255), 0, "so nothing is left to do");
}

/* Nothing changes for the eye until all of it does, in one frame */
static void test_switch(void) {
    begin();
    static NGDynLightWorld dark;
    NGDynLightWorldInit(&dark, 2, 2, 4);
    ASSERT_EQ(NGLitSwitch(), 0, "to nothing");
    lit_cost = 7;
    layer_view = (NGLayerView){.asset = &picture_asset};
    NGLitCreatePicture(&world, 1);
    for (u8 i = 0; i < 12; i++)
        NGLitSetPos(thing(&world, &stone, (u8)(1 + i)), (s16)(100 + i * 10), 50);
    NGDynLightSetPoint(&world, 0, 160, 100, 40, 20, 12, 4, 180);
    NGLitLightAll();
    for (u8 round = 0; round < 4; round++) {
        static NGColor before[256][NG_PAL_SIZE];
        memcpy(before, colors_of, sizeof(before));
        const NGColor thing_in_light = before[5][1];
        NGLitPrepare(&world, &dark);
        u16 wait = 0;
        for (; wait < 300 && !NGLitSwitch(); wait++) {
            ASSERT_EQ(memcmp(before, colors_of, sizeof(before)), 0, "nobody sees that");
            frame(150, 20);
        }
        ASSERT_EQ(wait > 5 && wait < 300, 1, "it takes some time");
        ASSERT_EQ(world.amb_b, dark.amb_b, "the other light");
        ASSERT_EQ(wrong_places(), 0, "the picture, all at once");
        NGColor expect[NG_PAL_SIZE];
        for (u8 i = 0; i < 12; i++) {
            NGDynLightComputePalette(&dark, &stone, (s16)(100 + i * 10), 50, expect);
            ASSERT_EQ(colors_of[1 + i][1], expect[1], "a thing");
        }
        ASSERT_EQ(colors_of[5][1] != thing_in_light, 1, "it is another light");
        ASSERT_EQ(NGLitSwitch(), 0, "only once");
        /* The next one may be wanted before the copies are back */
        memcpy(before, colors_of, sizeof(before));
        for (u8 i = 0; i < (round & 1 ? 3 : 60); i++) {
            frame(50, 20);
            ASSERT_EQ(memcmp(before, colors_of, sizeof(before)), 0, "it stays like that");
        }
        NGDynLightSetAmbient(&dark, (u8)(round * 5), 6, (u8)(9 + round));
    }

    /* The camera goes on meanwhile, and one lamp flickers */
    NGLitPrepare(&world, &dark);
    u16 wait = 0;
    for (; wait < 300 && !NGLitSwitch(); wait++) {
        camera_x = (s16)(camera_x + 3);
        NGDynLightSetPoint(&world, 0, 160, 100, 40, (u8)(10 + (wait & 7)), 12, 4, 180);
        frame(50, 20);
    }
    ASSERT_EQ(wait < 300, 1, "it gets there");
    ASSERT_EQ(wrong_places(), 0, "with what came into the picture");

    /* A new scene forgets it */
    NGLitPrepare(&world, &dark);
    frame(50, 20);
    begin();
    ASSERT_EQ(ng_pal_banks, NG_PAL_ONE_BANK, "one bank again");
    ASSERT_EQ(NGLitSwitch(), 0, "nothing is prepared");
}

/* A floor whose light changes all the time leaves enough for things, and the other way around */
static void test_share(void) {
    begin();
    lit_cost = 7; /* A palette of the floor is really a sixth of a thing, this is less even */
    zones = (NGTilemapZones){.base_pal = 100, .count = 28, .width_tiles = 1, .split_row = 3};
    NGLitCreateFloor(&world, 1, pavement, 236, 266);
    for (u8 i = 0; i < 6; i++)
        thing(&world, &stone, (u8)(20 + i));
    frame(0, 20);
    memset(times, 0, sizeof(times));
    for (u16 i = 0; i < 200; i++) {
        NGDynLightSetAmbient(&world, (u8)(i & 15), 3, 3);
        frame(263, 20);
    }
    u16 on_floor = 0, on_things = 0;
    for (u16 i = 100; i < 156; i++)
        on_floor = (u16)(on_floor + times[i]);
    for (u16 i = 20; i < 26; i++)
        on_things = (u16)(on_things + times[i]);
    ASSERT_EQ(on_floor > 100, 1, "the floor goes on");
    ASSERT_EQ(on_things > 200, 1, "and so do the things");
}

int main(void) {
    test_colors();
    test_idle();
    test_reach();
    test_budget();
    test_priority();
    test_actors();
    test_flash();
    test_limits();
    test_level();
    test_floor();
    test_floor_at_random();
    test_share();
    test_picture();
    test_beams_share();
    test_all();
    test_switch();
    if (g_failures) {
        fprintf(stderr, "test_lit: %d failure(s)\n", g_failures);
        return 1;
    }
    printf("test_lit: all assertions passed\n");
    return 0;
}
