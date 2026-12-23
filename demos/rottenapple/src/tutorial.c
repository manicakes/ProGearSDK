/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* All that Lou can do, before the game begins. Nothing here is a film: each lesson is a list
 * of what to do with the stick and the buttons, it goes to Lou the way a player's hands do,
 * and the panel shows it. */

#include "tutorial.h"
#include "effects.h"
#include "foes.h"
#include "game_hud.h"
#include "hero.h"

/* === Lessons === */

/* What a step waits for */
enum {
    AT_ONCE,
    HOLDS,   /* Lou has got hold of somebody */
    LIES,    /* His partner is on the ground */
    DAZED,   /* ... or without a guard */
    STRIKES, /* His partner strikes, now */
};

#define A (1 << WISH_A)
#define B (1 << WISH_B)
#define C (1 << WISH_C)
#define D (1 << WISH_D)

typedef struct {
    u8 when, wait; /* So many frames after that ... */
    s8 x, y;       /* ... the stick goes there. 1 is to his partner */
    u8 buttons;    /* These go down */
    u8 frames;     /* And all stays like that for so long */
} Step;

#define STEPS 4

typedef struct {
    const char *name, *how;
    u8 lies; /* It begins with his partner on the ground */
    u8 count;
    Step steps[STEPS];
} Lesson;

/* clang-format off */
static const Lesson lessons[] = {
    {"WALK", " STICK ", 0, 4,
     {{AT_ONCE, 0, -1, 0, 0, 20}, {AT_ONCE, 6, 1, 0, 0, 20},
      {AT_ONCE, 6, 0, -1, 0, 18}, {AT_ONCE, 6, 0, 1, 0, 18}}},
    {"COMBO", " A, A, A, A ", 0, 4,
     {{AT_ONCE, 0, 0, 0, A, 7}, {AT_ONCE, 9, 0, 0, A, 7},
      {AT_ONCE, 9, 0, 0, A, 7}, {AT_ONCE, 9, 0, 0, A, 7}}},
    {"COMBO WITH A KICK", " A, A, A, THEN FORWARD + A ", 0, 4,
     {{AT_ONCE, 0, 0, 0, A, 7}, {AT_ONCE, 9, 0, 0, A, 7},
      {AT_ONCE, 9, 0, 0, A, 7}, {AT_ONCE, 9, 1, 0, A, 12}}},
    {"JUMP KICK", " B, THEN A IN THE AIR ", 0, 2,
     {{AT_ONCE, 0, 1, 0, B, 10}, {AT_ONCE, 6, 1, 0, A, 12}}},
    {"PARRY, THEN HIT BACK", " C JUST BEFORE IT HITS, THEN A ", 0, 2,
     {{STRIKES, 11, 0, 0, C, 9}, {DAZED, 10, 0, 0, A, 9}}},
    {"ROLL THROUGH A BLOW", " STICK + C ", 0, 1,
     {{STRIKES, 9, 1, 0, C, 14}}},
    {"LARIAT", " A + B: ALL AROUND, COSTS LIFE ", 0, 1,
     {{AT_ONCE, 0, 0, 0, A | B, 14}}},
    {"GRAB, THEN HEADBUTT", " D CLOSE TO THEM, THEN A, A, A ", 0, 4,
     {{AT_ONCE, 0, 0, 0, D, 9}, {HOLDS, 26, 0, 0, A, 9},
      {HOLDS, 10, 0, 0, A, 9}, {HOLDS, 10, 0, 0, A, 9}}},
    {"GRAB, THEN KNEE", " D, THEN C, C, C ", 0, 4,
     {{AT_ONCE, 0, 0, 0, D, 9}, {HOLDS, 26, 0, 0, C, 9},
      {HOLDS, 10, 0, 0, C, 9}, {HOLDS, 10, 0, 0, C, 9}}},
    {"LIFT AND THROW", " D, THEN FORWARD + A ", 0, 3,
     {{AT_ONCE, 0, 0, 0, D, 9}, {HOLDS, 24, 1, 0, 0, 14}, {AT_ONCE, 0, 1, 0, A, 12}}},
    {"SUPLEX", " D, THEN BACK + A ", 0, 3,
     {{AT_ONCE, 0, 0, 0, D, 9}, {HOLDS, 24, -1, 0, 0, 14}, {AT_ONCE, 0, -1, 0, A, 12}}},
    {"PILEDRIVER", " D, THEN B ", 0, 2,
     {{AT_ONCE, 0, 0, 0, D, 9}, {HOLDS, 28, 0, 0, B, 12}}},
    {"GIANT SWING", " D, THEN D. STICK: WHERE TO ", 0, 3,
     {{AT_ONCE, 0, 0, 0, D, 9}, {HOLDS, 28, 0, 0, D, 12}, {AT_ONCE, 30, 1, 0, 0, 60}}},
    {"STOMP", " A CLOSE TO THEM ON THE GROUND ", 1, 2,
     {{LIES, 12, 0, 0, A, 9}, {AT_ONCE, 26, 0, 0, A, 9}}},
    {"SWING THEM BY THE FEET", " D CLOSE TO THEM ON THE GROUND ", 1, 1,
     {{LIES, 12, 0, 0, D, 12}}},
    {"ELBOW DROP", " B, THEN A ABOVE THEM ", 1, 2,
     {{LIES, 12, 0, 0, B, 9}, {AT_ONCE, 5, 0, 0, A, 12}}},
};
/* clang-format on */

#define LESSONS (sizeof(lessons) / sizeof(lessons[0]))

/* Where the two stand when a lesson begins */
#define HERO_X    118
#define PARTNER_X 174
#define LANE      274

#define TIME_TO_READ 54
#define TIME_TO_SEE  34 /* What came of it */
#define PATIENCE     200

enum { COME, READ, PLAY, SEE, LEAVE };

static u8 number, phase, step, held; /* `held`: the buttons of the step are down */
static u16 frames, waited;
static Foe *partner;
static u8 leaves; /* Frames until he is gone, and comes back */

/* === The control panel === */

#define PANEL_X     56
#define PANEL_Y     15
#define PANEL_UP    (-90)
#define BUTTON_X(i) (64 + ((i) << 5))

static NGGraphic *panel, *stick, *buttons[WISHES];
static NGSpring panel_y;

static NGGraphic *create_part(const NGVisualAsset *asset, u16 width, u16 height, u8 palette, u8 z) {
    NGGraphicConfig config = {
        .width = width,
        .height = height,
        .tile_mode = NG_GRAPHIC_TILE_CLIP,
        .layer = NG_GRAPHIC_LAYER_UI,
        .z_order = z,
    };
    NGGraphic *g = NGGraphicCreate(&config);
    NGGraphicSetSource(g, asset, palette);
    NGGraphicSetVisible(g, 0);
    return g;
}

void TutorialInit(void) {
    panel = create_part(&NGVisualAsset_panel, 208, 64, NG_PAL_PER_TILE, 1);
    for (u8 i = 0; i < WISHES; i++) { /* A piece of the picture with all of them down */
        buttons[i] = create_part(&NGVisualAsset_panel, 32, 32, NG_PAL_PER_TILE, 2);
        NGGraphicSetFrame(buttons[i], 1);
        NGGraphicSetSourceOffset(buttons[i], (s16)BUTTON_X(i), 0);
    }
    stick = create_part(&NGVisualAsset_stick, 48, 64, NGPAL_STICK, 3);
    NGSpringInit(&panel_y, FIX(PANEL_UP), NG_SPRING_SNAPPY_STIFFNESS, NG_SPRING_SNAPPY_DAMPING);
}

/* The stick leans to where Lou goes, not to where his partner is */
static void show_panel(s8 x, s8 y, u8 down) {
    s16 top = NGSpringGetInt(&panel_y);
    u8 visible = top > PANEL_UP + 4;
    NGGraphicSetVisible(panel, visible);
    NGGraphicSetPosition(panel, PANEL_X, top);
    NGGraphicSetVisible(stick, visible);
    NGGraphicSetPosition(stick, PANEL_X + 10, (s16)(top - 15));
    NGGraphicSetFrame(stick, x < 0 ? 1 : x > 0 ? 2 : y < 0 ? 3 : y > 0 ? 4 : 0);
    for (u8 i = 0; i < WISHES; i++) {
        NGGraphicSetVisible(buttons[i], visible && (down & (1 << i)));
        NGGraphicSetPosition(buttons[i], (s16)(PANEL_X + BUTTON_X(i)), top);
    }
}

/* === One after the other === */

static void bring_partner(void) {
    FoesClear();
    partner = FoesSpawn((number & 1) ? KIND_SLICK : KIND_RAZOR, (number >> 1) & 1, PARTNER_X, LANE);
    EffectDust(partner->f.x - FIX(12), partner->f.y);
    EffectDust(partner->f.x + FIX(12), partner->f.y);
}

static void set_phase(u8 next) {
    phase = next;
    frames = 0;
}

static void begin_lesson(u8 next) {
    number = next;
    step = held = 0;
    waited = 0;
    hero.stick.x = hero.stick.y = 0;
    HudShowLesson(0, 0, 0, 0);
    leaves = 0;
    set_phase(COME);
}

void TutorialBegin(void) {
    FoesClear();
    partner = 0;
    NGSpringSnap(&panel_y, FIX(PANEL_UP));
    NGSpringSetTarget(&panel_y, FIX(PANEL_UP));
    begin_lesson(0);
}

static void end(void) {
    hero.stick.x = hero.stick.y = 0;
    if (hero.victim)
        GrappleBreak();
    FoesClear();
    HudShowLesson(0, 0, 0, 0);
    HudShowSkip(0);
    NGSpringSetTarget(&panel_y, FIX(PANEL_UP));
    set_phase(LEAVE);
}

u8 TutorialUpdate(void) {
    /* The logo has to be gone, it needs the same sprites */
    if (game.act_frames == 34) {
        NGSpringSetTarget(&panel_y, FIX(PANEL_Y));
        HudShowSkip(1);
    }
    NGSpringUpdate(&panel_y);
    show_panel(held ? hero.stick.x : 0, held ? hero.stick.y : 0,
               held ? lessons[number].steps[step].buttons : 0);
    if (phase == LEAVE)
        return NGSpringGetInt(&panel_y) < PANEL_UP + 4;
    if (game.act_frames < 20) /* The same START that began the game */
        return 0;
    if (NGInputPressed(NG_PLAYER_1, NG_BTN_START)) {
        NGSfxPlay(NGSFX_SELECT);
        end();
    } else if (game.act_frames > 34 && NGInputPressed(NG_PLAYER_1, NG_BTN_A)) {
        NGSfxPlay(NGSFX_TICK);
        if (number + 1u == LESSONS) {
            end();
            return 0;
        }
        if (hero.victim)
            GrappleBreak();
        HeroReset(HERO_X);
        hero.f.y = FIX(LANE);
        begin_lesson((u8)(number + 1));
        bring_partner();
    }
    return 0;
}

/* Both go to their places. Returns 1 when they are there */
static u8 come(void) {
    Fighter *f = &hero.f;
    if (leaves) { /* As those do who are beaten */
        partner->f.visible = (leaves & 2) != 0;
        if (--leaves == 0)
            bring_partner();
    } else if (!partner) {
        bring_partner();
    } else if (Distance(FighterX(&partner->f), PARTNER_X) > 8 || partner->f.state != ST_STAND) {
        leaves = 24;
    }
    s16 dx = (s16)(HERO_X - FighterX(f)), dy = (s16)(LANE - FighterY(f));
    hero.stick.x = (s8)(dx > 2 ? 1 : dx < -2 ? -1 : 0);
    hero.stick.y = (s8)(dy > 1 ? 1 : dy < -1 ? -1 : 0);
    if (hero.stick.x || hero.stick.y || leaves || f->state != ST_STAND)
        return 0;
    f->left = 0;
    return 1;
}

static u8 has_happened(u8 when) {
    switch (when) {
        case HOLDS:
            return hero.f.state == ST_HOLD;
        case LIES:
            return partner->f.state == ST_LIE;
        case DAZED:
            return partner->f.state == ST_DAZED;
        case STRIKES:
            if (!waited)
                FoeAttack(partner);
            return 1;
        default:
            return 1;
    }
}

/* Returns 1 when all steps are done */
static u8 play(const Lesson *l) {
    const Step *s = &l->steps[step];
    if (held) {
        if (++waited < s->frames)
            return 0;
        held = 0;
        waited = 0;
        hero.stick.x = hero.stick.y = 0;
        return ++step == l->count;
    }
    if (!has_happened(s->when))
        return frames > PATIENCE;
    if (waited++ < s->wait)
        return 0;
    waited = 0;
    held = 1;
    frames = 0;
    hero.stick.x = s->x;
    hero.stick.y = s->y;
    for (u8 i = 0; i < WISHES; i++)
        if (s->buttons & (1 << i))
            HeroPress(i);
    return 0;
}

void TutorialPlay(void) {
    if (game.act_frames < 34 || phase == LEAVE)
        return;
    const Lesson *l = &lessons[number];
    frames++;
    if (partner) { /* He is patient */
        partner->f.life = (s16)partner->f.body->life;
        hero.f.life = (s16)hero.f.body->life;
        if (l->lies && phase <= PLAY && partner->f.state == ST_LIE)
            partner->f.timer = 60;
    }
    switch (phase) {
        case COME:
            if (!come())
                return;
            HudShowLesson((u8)(number + 1), LESSONS, l->name, l->how);
            partner->f.posture = 0;
            if (l->lies)
                FoeThrow(partner, 0, FIX(3), 0);
            set_phase(READ);
            break;
        case READ:
            if (frames >= TIME_TO_READ)
                set_phase(PLAY);
            break;
        case PLAY:
            if (play(l)) {
                held = 0;
                set_phase(SEE);
            }
            break;
        case SEE: {
            /* Until both have come to rest */
            u8 s = partner->f.state;
            if (hero.f.state != ST_STAND || s == ST_FALL || s == ST_HELD || s == ST_HURT)
                frames = 0;
            if (frames < TIME_TO_SEE)
                return;
            if (number + 1u == LESSONS)
                end();
            else
                begin_lesson((u8)(number + 1));
            break;
        }
        default:
            break;
    }
}
