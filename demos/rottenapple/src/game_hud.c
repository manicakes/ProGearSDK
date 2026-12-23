/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* Life bars, score and dialogs are on the fix layer, which costs no sprites. The logo and
 * the large letters are sprites that springs move. */

#include "game_hud.h"
#include "foes.h"
#include "hero.h"

#define ROW 3

/* Fix palettes. The portraits have 1 and 2 */
#define PAL_TEXT    0
#define PAL_LIFE    3
#define PAL_FOE     4
#define PAL_HINT    5
#define PAL_POSTURE 6
#define PAL_RED     7
#define PAL_GREEN   8
#define PAL_BLUE    9

#define FOE_X     21 /* The panel of whom the hero fights */
#define FOE_WIDTH 12

static NGGauge life, foe_life, foe_posture;
static NGCounter score;
static NGTextBox box;
static u8 shown;
static const Foe *panel; /* Who is in the panel */
static u8 panel_kind;

static NGSpriteText *banner, *shout, *combo;
static NGSpring banner_scale, shout_scale, combo_scale;
static u16 banner_frames;
static u8 shout_frames, combo_frames, hits, max_hits;
static u8 hits_written; /* The number that the text shows */

static NGGraphic *title;
static NGSpring title_y;
static u8 title_shown;

static u8 hint_frames, dangers;

/* === Panels === */

void HudShowLives(void) {
    char text[8];
    NGTextFormat(text, sizeof(text), "x%u ", game.lives);
    NGTextPrint(NGFixLayoutXY(16, ROW), PAL_TEXT, text);
}

static void draw_panel(void) {
    static const char *const names[KINDS] = {"", "      RAZOR", "      SLICK", "       TANK",
                                             "THE LANDLORD"};
    const Fighter *f = &panel->f;
    NGFixClear(FOE_X, ROW, 18, 5);
    panel_kind = f->kind;
    u8 is_boss = f->kind == KIND_LORD;
    u8 right = is_boss ? 33 : 39;
    const char *name = names[f->kind];
    NGTextPrint(NGFixLayoutXY((u8)(right - (is_boss ? 12 : 11)), ROW), PAL_FOE, name);
    NGGaugeInit(&foe_life, (u8)(right - FOE_WIDTH), ROW + 1, FOE_WIDTH, f->body->life, PAL_FOE);
    NGGaugeSetMirrored(&foe_life, 1);
    NGGaugeJump(&foe_life, (u16)f->life);
    NGGaugeInit(&foe_posture, (u8)(right - FOE_WIDTH), ROW + 2, FOE_WIDTH, f->body->posture,
                PAL_POSTURE);
    NGGaugeSetMirrored(&foe_posture, 1);
    NGGaugeJump(&foe_posture, (u16)f->posture);
    if (is_boss)
        NGFixDrawImage(34, ROW, &NGFixImage_portrait_lord);
}

static void update_panel(void) {
    if (foe_shown != panel || (panel && panel->f.kind != panel_kind)) {
        panel = foe_shown;
        if (panel)
            draw_panel();
        else
            NGFixClear(FOE_X, ROW, 18, 5);
    }
    if (!panel)
        return;
    if (game.frame & 1) {
        NGGaugeSet(&foe_life, (u16)panel->f.life);
        NGGaugeUpdate(&foe_life);
    } else {
        NGGaugeSet(&foe_posture, (u16)panel->f.posture);
        NGGaugeUpdate(&foe_posture);
    }
}

void HudRedraw(void) {
    if (!shown)
        return;
    NGFixDrawImage(1, ROW, &NGFixImage_portrait_lou);
    NGTextPrint(NGFixLayoutXY(7, ROW), PAL_TEXT, "LOU");
    HudShowLives();
    NGGaugeRedraw(&life);
    NGCounterRedraw(&score);
    if (panel)
        draw_panel();
}

void HudShow(u8 visible) {
    if (visible == shown)
        return;
    shown = visible;
    panel = 0;
    if (visible)
        HudRedraw();
    else
        NGFixClear(0, ROW, 40, 5);
}

void HudReset(void) {
    NGGaugeInit(&life, 7, ROW + 1, 12, bodies[KIND_LOU].life, PAL_LIFE);
    NGGaugeJump(&life, bodies[KIND_LOU].life);
    game.score = 0;
    NGCounterJump(&score, 0);
    hits = max_hits = hits_written = 0;
    combo_frames = shout_frames = 0;
    dangers = 0;
    NGSpriteTextSet(combo, "");
    NGSpriteTextSet(shout, "");
    HudHideText();
}

void HudAddScore(u16 points) {
    game.score += points;
    if (game.score > 9999999)
        game.score = 9999999;
    NGCounterSet(&score, game.score);
}

/* The size of large text. It grows and shrinks with a spring, but where it stays, a pixel of the
 * letters is a pixel of the screen. The video chip shrinks by leaving out lines, and letters
 * that are only a little smaller look chewed */
#define FULL_SIZE FIX(NG_GRAPHIC_SCALE_ONE)

static u16 text_size(NGSpring *spring) {
    NGSpringUpdate(spring);
    s16 size = NGSpringGetInt(spring);
    return (u16)(size > 240 ? NG_GRAPHIC_SCALE_ONE : NG_MAX(size, 16));
}

/* === Combo === */

void HudAddHit(void) {
    if (!shown)
        return;
    if (hits < 99)
        hits++;
    if (hits > max_hits)
        max_hits = hits;
    combo_frames = 110;
    if (hits >= 2)
        NGSpringImpulse(&combo_scale, FIX(-30));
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
    if (hits != hits_written) { /* Once, even if a blow hits three of them */
        hits_written = hits;
        if (hits >= 2) {
            char text[8];
            NGTextFormat(text, sizeof(text), "%u HIT", hits);
            NGSpriteTextSet(combo, text);
        }
    }
    if (--combo_frames == 0) {
        hits = hits_written = 0;
        NGSpriteTextSet(combo, "");
        NGSpringSnap(&combo_scale, FIX(24));
        return;
    }
    NGSpringSetTarget(&combo_scale, combo_frames < 8 ? FIX(24) : FULL_SIZE);
    NGSpriteTextPlace(combo, 268, 88, text_size(&combo_scale));
}

/* === Large text === */

void HudShowText(const char *text, u16 frames) {
    NGSpriteTextSet(banner, text);
    NGSpringSnap(&banner_scale, FIX(20));
    NGSpringSetTarget(&banner_scale, FULL_SIZE);
    banner_frames = frames;
}

void HudHideText(void) {
    banner_frames = 0;
    NGSpriteTextSet(banner, "");
}

void HudShout(const char *text) {
    if (!shown) /* The tutorial says it already */
        return;
    HudHideText();
    NGSpriteTextSet(shout, text);
    NGSpringSnap(&shout_scale, FIX(60));
    NGSpringSetTarget(&shout_scale, FULL_SIZE);
    shout_frames = 60;
}

static void update_text(void) {
    if (banner_frames) {
        if (--banner_frames == 0) {
            HudHideText();
        } else {
            if (banner_frames == 10)
                NGSpringSetTarget(&banner_scale, FIX(16));
            NGSpriteTextPlace(banner, 160, 84, text_size(&banner_scale));
        }
    }
    if (shout_frames) {
        if (--shout_frames == 0) {
            NGSpriteTextSet(shout, "");
            return;
        }
        if (shout_frames == 8)
            NGSpringSetTarget(&shout_scale, FIX(16));
        NGSpriteTextPlace(shout, 160, 62, text_size(&shout_scale));
    }
}

void HudShowGo(u8 visible) {
    static u8 is_visible;
    if (visible == is_visible)
        return;
    is_visible = visible;
    if (visible) {
        NGTextPrint(NGFixLayoutXY(33, 14), PAL_HINT, "GO >>>");
    } else {
        NGFixClear(33, 14, 6, 1);
    }
}

/* === Logo === */

void HudShowTitle(u8 visible) {
    title_shown = visible;
    if (visible) {
        NGSpringSnap(&title_y, FIX(-120));
        NGSpringSetTarget(&title_y, FIX(6));
        NGGraphicSetVisible(title, 1);
    } else {
        NGSpringSetTarget(&title_y, FIX(-140));
    }
}

static void update_title(void) {
    if (!NGGraphicIsVisible(title))
        return;
    NGSpringUpdate(&title_y);
    s16 y = NGSpringGetInt(&title_y);
    if (!title_shown && y < -112) {
        NGGraphicSetVisible(title, 0);
        return;
    }
    NGGraphicSetPosition(title, 16, y);
}

/* === Words === */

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

static void print_bottom(s16 up, u8 palette, const char *text) {
    NGTextPrint(NGFixLayoutOffset(NG_ALIGN_CENTER, NG_ALIGN_BOTTOM, 0, (s8)-up), palette, text);
}

void HudHint(const char *text) {
    NGFixClear(0, 25, 40, 3);
    hint_frames = 0;
    if (text)
        print_bottom(2, PAL_HINT, text);
}

void HudShowSkip(u8 visible) {
    if (visible)
        print_bottom(0, PAL_HINT, "A NEXT     START SKIP TUTORIAL");
    else
        NGFixClear(0, NG_FIX_SAFE_BOTTOM, 40, 1);
}

/* Under the control panel. The names of buttons have the colors that they have there */
void HudShowLesson(u8 number, u8 count, const char *name, const char *how) {
#define LESSON_ROW 12
    static const u8 colors[4] = {PAL_RED, PAL_HINT, PAL_GREEN, PAL_BLUE};
    NGFixClear(0, LESSON_ROW, 40, 2);
    if (!name)
        return;
    NGTextSetFont(NGFIX_FONT_BOX);
    char text[41];
    NGTextFormat(text, sizeof(text), " %u/%u  %s ", number, count, name);
    NGTextPrint(NGFixLayoutOffset(NG_ALIGN_CENTER, NG_ALIGN_TOP, 0, LESSON_ROW - NG_FIX_SAFE_TOP),
                PAL_TEXT, text);
    u8 length = 0;
    while (how[length])
        length++;
    u8 x = (u8)((40 - length) >> 1);
    NGTextPrint(NGFixLayoutXY(x, LESSON_ROW + 1), PAL_FOE, how);
    for (u8 i = 0; i < length; i++) {
        char c = how[i], next = how[i + 1];
        if (c < 'A' || c > 'D' || (i && how[i - 1] != ' ') || (next >= 'A' && next <= 'Z'))
            continue;
        text[0] = c;
        text[1] = 0;
        NGTextPrint(NGFixLayoutXY((u8)(x + i), LESSON_ROW + 1), colors[c - 'A'], text);
    }
    NGTextSetFont(NGFIX_FONT);
}

void HudTeachGrips(u8 visible) {
    if (!shown)
        return;
    HudHint(0);
    if (!visible)
        return;
    print_bottom(3, PAL_HINT, "A BUTT  B PILEDRIVER  C KNEE  D SWING");
    print_bottom(2, PAL_TEXT, "BACK+A SUPLEX    FORWARD+A THROW");
}

void HudTeachDanger(void) {
    if (dangers >= 3)
        return;
    dangers++;
    HudHint(0);
    print_bottom(2, PAL_RED, "THIS CAN NOT BE PARRIED: ROLL OR JUMP");
    hint_frames = 100;
}

/* === All of it === */

static void set_text_palette(u8 palette, NGColor color) {
    NGPalSetColor(palette, NG_FIX_COLOR_TEXT, color);
    NGPalSetColor(palette, NG_FIX_COLOR_SHADOW, NG_RGB(2, 1, 3));
}

void HudInit(void) {
    NGTextSetFont(NGFIX_FONT);
    set_text_palette(PAL_TEXT, NG_RGB(31, 31, 31));
    set_text_palette(PAL_LIFE, NG_RGB(31, 31, 31));
    set_text_palette(PAL_FOE, NG_RGB(31, 22, 14));
    set_text_palette(PAL_HINT, NG_RGB(31, 27, 10));
    set_text_palette(PAL_POSTURE, NG_RGB(31, 31, 31));
    set_text_palette(PAL_RED, NG_RGB(31, 11, 9));
    set_text_palette(PAL_GREEN, NG_RGB(10, 28, 14));
    set_text_palette(PAL_BLUE, NG_RGB(13, 20, 31));
    NGGaugeSetColors(PAL_LIFE, NG_RGB(31, 25, 5), NG_RGB(29, 5, 5), NG_RGB(8, 3, 6));
    NGGaugeSetColors(PAL_FOE, NG_RGB(31, 13, 6), NG_RGB(31, 30, 22), NG_RGB(8, 3, 6));
    NGGaugeSetColors(PAL_POSTURE, NG_RGB(11, 24, 31), NG_RGB(31, 31, 31), NG_RGB(3, 4, 9));

    NGCounterInit(&score, 7, ROW + 3, 7, PAL_TEXT);
    NGCounterSetZeros(&score, 1);
    NGTextBoxInit(&box, 2, 17, 36, 7, PAL_TEXT);
    NGTextBoxSetFont(&box, NGFIX_FONT_BOX);
    NGTextBoxSetSound(&box, NGSFX_TICK);

    banner = NGSpriteTextCreate(&ng_arena_state, &NGVisualAsset_letters, 15, NG_GRAPHIC_LAYER_UI);
    shout =
        NGSpriteTextCreate(&ng_arena_state, &NGVisualAsset_letters_cold, 15, NG_GRAPHIC_LAYER_UI);
    combo = NGSpriteTextCreate(&ng_arena_state, &NGVisualAsset_letters, 6, NG_GRAPHIC_LAYER_UI);
    NGSpringInit(&banner_scale, 0, NG_SPRING_BOUNCY_STIFFNESS, NG_SPRING_BOUNCY_DAMPING);
    NGSpringInit(&shout_scale, 0, NG_SPRING_BOUNCY_STIFFNESS, NG_SPRING_BOUNCY_DAMPING);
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
    NGSpringInit(&title_y, FIX(-120), FIX(0.06), FIX(0.72));
    shown = 0;
    panel = 0;
}

void HudUpdate(void) {
    if (shown) {
        NGGaugeSet(&life, (u16)hero.f.life);
        NGGaugeUpdate(&life);
        NGCounterUpdate(&score);
        update_panel();
    }
    if (hint_frames && --hint_frames == 0)
        HudHint(0);
    NGTextBoxUpdate(&box);
    update_combo();
    update_text();
    update_title();
}
