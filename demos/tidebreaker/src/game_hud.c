/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* Gauges, score and dialogs are on the fix layer, which costs no sprites. The logo and
 * the large letters are sprites that springs move. */

#include "game_hud.h"
#include "boss.h"
#include "hero.h"

#define ROW 3

/* Fix palettes. The portraits have 1 and 2 */
#define PAL_TEXT   0
#define PAL_ENERGY 3
#define PAL_BOSS   4
#define PAL_HINT   5
#define PAL_LIFE   6

static NGGauge life, energy, boss_life;
static NGCounter score;
static NGTextBox box;
static NGCredits credits;
static u8 shown, boss_shown;

static NGSpriteText *banner, *combo;
static NGSpring banner_scale, combo_scale;
static u16 banner_frames;
static u8 hits, max_hits, combo_frames;

static NGGraphic *title;
static NGSpring title_y;
static u8 title_shown;

/* === Gauges === */

void HudRedraw(void) {
    if (!shown)
        return;
    NGFixDrawImage(NG_FIX_SAFE_LEFT, ROW, &NGFixImage_portrait_hero);
    NGGaugeRedraw(&life);
    NGGaugeRedraw(&energy);
    NGTextPrint(NGFixLayoutXY(8, ROW), PAL_TEXT, "LIFE");
    NGTextPrint(NGFixLayoutXY(8, ROW + 2), PAL_TEXT, "TIDE");
    NGTextPrint(NGFixLayoutXY(18, ROW), PAL_HINT, "SCORE");
    NGCounterRedraw(&score);
    if (boss_shown) {
        NGFixDrawImage(NG_FIX_SAFE_RIGHT - 3, ROW, &NGFixImage_portrait_boss);
        NGTextPrint(NGFixLayoutXY(24, ROW), PAL_BOSS, "LEVIATHAN");
        NGGaugeRedraw(&boss_life);
    }
}

void HudShow(u8 visible) {
    if (visible == shown)
        return;
    shown = visible;
    if (visible)
        HudRedraw();
    else
        NGFixClear(0, ROW, 40, 5);
}

void HudShowBoss(u8 visible) {
    boss_shown = visible;
    if (visible) {
        NGGaugeInit(&boss_life, 25, ROW + 1, 8, BossGetMaxLife(), PAL_BOSS);
        NGGaugeSetMirrored(&boss_life, 1);
        NGGaugeSet(&boss_life, BossGetLife());
        HudRedraw();
    } else {
        NGFixClear(24, ROW, 15, 4);
    }
}

void HudReset(void) {
    NGGaugeInit(&life, 8, ROW + 1, 8, hero.max_life, PAL_LIFE);
    NGGaugeInit(&energy, 8, ROW + 3, 8, HERO_ENERGY, PAL_ENERGY);
    NGGaugeJump(&energy, hero.energy);
    game.score = 0;
    NGCounterJump(&score, 0);
    hits = max_hits = 0;
    combo_frames = 0;
    NGSpriteTextSet(combo, "");
    NGSpriteTextSet(banner, "");
    banner_frames = 0;
}

void HudAddScore(u16 points) {
    /* A combo multiplies */
    game.score += NGMulu16(points, (u16)(1 + hits / 10));
    NGCounterSet(&score, game.score);
}

/* === Combo === */

void HudAddHit(void) {
    if (!shown)
        return;
    if (hits < 99)
        hits++;
    if (hits > max_hits)
        max_hits = hits;
    combo_frames = 100;
    if (hits < 3)
        return;
    char text[8];
    NGTextFormat(text, sizeof(text), "%u HIT", hits);
    NGSpriteTextSet(combo, text);
    if (hits % 5 == 0)
        NGSpringImpulse(&combo_scale, FIX(32));
}

void HudBreakCombo(void) {
    hits = 0;
    if (combo_frames > 8)
        combo_frames = 8;
}

u8 HudGetMaxCombo(void) {
    return max_hits;
}

static void update_combo(void) {
    if (!combo_frames)
        return;
    if (--combo_frames == 0) {
        hits = 0;
        NGSpriteTextSet(combo, "");
        return;
    }
    NGSpringSetTarget(&combo_scale, combo_frames < 8 ? FIX(24) : FIX(176));
    NGSpringUpdate(&combo_scale);
    if (hits >= 3 || combo_frames < 8)
        NGSpriteTextPlace(combo, 248, 82, (u16)NGClamp(NGSpringGetInt(&combo_scale), 24, 256));
}

/* === Large text === */

void HudShowText(const char *text, u16 frames) {
    NGSpriteTextSet(banner, text);
    NGSpringSnap(&banner_scale, FIX(20));
    NGSpringSetTarget(&banner_scale, FIX(248));
    banner_frames = frames;
}

void HudHideText(void) {
    banner_frames = 0;
    NGSpriteTextSet(banner, "");
}

static void update_banner(void) {
    if (!banner_frames)
        return;
    if (--banner_frames == 0) {
        HudHideText();
        return;
    }
    if (banner_frames == 10)
        NGSpringSetTarget(&banner_scale, FIX(16));
    NGSpringUpdate(&banner_scale);
    NGSpriteTextPlace(banner, 160, 62, (u16)NGClamp(NGSpringGetInt(&banner_scale), 16, 256));
}

/* === Logo === */

void HudShowTitle(u8 visible) {
    title_shown = visible;
    if (visible) {
        NGSpringSnap(&title_y, FIX(-90));
        NGSpringSetTarget(&title_y, FIX(14));
        NGGraphicSetVisible(title, 1);
    } else {
        NGSpringSetTarget(&title_y, FIX(-110));
    }
}

static void update_title(void) {
    if (!NGGraphicIsVisible(title))
        return;
    NGSpringUpdate(&title_y);
    s16 y = NGSpringGetInt(&title_y);
    if (!title_shown && y < -64) {
        NGGraphicSetVisible(title, 0);
        return;
    }
    NGGraphicSetPosition(title, 16, y);
}

/* === Dialogs === */

void HudTalk(const char *text) {
    if (text)
        NGTextBoxOpen(&box, text);
    else
        NGTextBoxClose(&box);
}

u8 HudIsTalking(void) {
    return box.state != NG_TEXT_CLOSED;
}

void HudNextPage(void) {
    NGTextBoxNext(&box);
}

void HudHint(const char *text) {
    NGFixClear(0, 26, 40, 1);
    if (text) {
        NGFixLayout layout = NGFixLayoutOffset(NG_ALIGN_CENTER, NG_ALIGN_BOTTOM, 0, -2);
        NGTextPrint(layout, PAL_HINT, text);
    }
}

/* === All of it === */

static void set_text_palette(u8 palette, NGColor color) {
    NGPalSetColor(palette, NG_FIX_COLOR_TEXT, color);
    NGPalSetColor(palette, NG_FIX_COLOR_SHADOW, NG_RGB(2, 1, 5));
}

void HudInit(void) {
    NGTextSetFont(NGFIX_FONT);
    set_text_palette(PAL_TEXT, NG_RGB(31, 31, 31));
    set_text_palette(PAL_ENERGY, NG_RGB(20, 30, 31));
    set_text_palette(PAL_BOSS, NG_RGB(31, 20, 12));
    set_text_palette(PAL_HINT, NG_RGB(31, 27, 14));
    set_text_palette(PAL_LIFE, NG_RGB(31, 31, 31));
    NGGaugeSetColors(PAL_LIFE, NG_RGB(30, 9, 10), NG_RGB(31, 28, 16), NG_RGB(7, 4, 10));
    NGGaugeSetColors(PAL_ENERGY, NG_RGB(8, 24, 30), NG_RGB(31, 31, 31), NG_RGB(4, 5, 11));
    NGGaugeSetColors(PAL_BOSS, NG_RGB(9, 24, 17), NG_RGB(31, 14, 9), NG_RGB(3, 6, 9));

    NGCounterInit(&score, 17, ROW + 1, 7, PAL_TEXT);
    NGCounterSetZeros(&score, 1);
    NGCreditsInit(&credits, NG_ARCADE_P1, NGFixLayoutAlign(NG_ALIGN_RIGHT, NG_ALIGN_BOTTOM),
                  PAL_TEXT);
    NGTextBoxInit(&box, NG_FIX_SAFE_LEFT, 9, NG_FIX_SAFE_WIDTH, 7, PAL_TEXT);
    NGTextBoxSetFont(&box, NGFIX_FONT_BOX);
    NGTextBoxSetSound(&box, NGSFX_TICK);

    banner = NGSpriteTextCreate(&ng_arena_state, &NGVisualAsset_letters, 14, NG_GRAPHIC_LAYER_UI);
    combo = NGSpriteTextCreate(&ng_arena_state, &NGVisualAsset_letters_hot, 6, NG_GRAPHIC_LAYER_UI);
    NGSpringInit(&banner_scale, 0, NG_SPRING_BOUNCY_STIFFNESS, NG_SPRING_BOUNCY_DAMPING);
    NGSpringInit(&combo_scale, FIX(24), NG_SPRING_SNAPPY_STIFFNESS, NG_SPRING_SNAPPY_DAMPING);

    NGGraphicConfig config = {
        .width = NGVisualAsset_title.width_pixels,
        .height = NGVisualAsset_title.height_pixels,
        .tile_mode = NG_GRAPHIC_TILE_CLIP,
        .layer = NG_GRAPHIC_LAYER_UI,
        .z_order = 10,
    };
    title = NGGraphicCreate(&config);
    NGGraphicSetSource(title, &NGVisualAsset_title, NGPAL_TITLE);
    NGGraphicSetVisible(title, 0);
    NGSpringInit(&title_y, FIX(-90), FIX(0.06), FIX(0.72));
    shown = boss_shown = 0;
}

void HudUpdate(void) {
    if (shown) {
        if (game.frame & 1) {
            NGGaugeSet(&life, hero.life);
            NGGaugeUpdate(&life);
        } else {
            NGGaugeSet(&energy, hero.energy);
            NGGaugeUpdate(&energy);
        }
        NGCounterUpdate(&score);
        if (boss_shown) {
            NGGaugeSet(&boss_life, BossGetLife());
            NGGaugeUpdate(&boss_life);
        }
    }
    NGCreditsUpdate(&credits);
    NGTextBoxUpdate(&box);
    update_combo();
    update_banner();
    update_title();
}
