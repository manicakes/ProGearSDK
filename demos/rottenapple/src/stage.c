/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* The way down the avenue: three places where the picture stops until everybody is down,
 * and then the lot at the river. Also what lies around there. */

#include "stage.h"
#include "effects.h"
#include "game_hud.h"
#include "hero.h"
#include "things_data.h"
#include "world.h"

/* === Who waits where === */

typedef struct {
    u8 kind;
    u8 variant;
    u8 from_left;
    u8 wave; /* All of a wave have to fall before the next one comes */
} Arrival;

#define ARRIVALS 7

typedef struct {
    s16 trigger;     /* Where Lou has to be */
    s16 left, right; /* The picture stays between these */
    u8 count;
    Arrival who[ARRIVALS];
} Fight;

#define FIGHTS 3
static const Fight fights[FIGHTS] = {
    {210,
     40,
     440,
     4,
     {{KIND_RAZOR, 0, 0, 0}, {KIND_RAZOR, 1, 0, 1}, {KIND_SLICK, 0, 1, 1}, {KIND_SLICK, 1, 0, 1}}},
    {720,
     560,
     960,
     5,
     {{KIND_TANK, 0, 0, 0},
      {KIND_SLICK, 1, 1, 0},
      {KIND_RAZOR, 0, 0, 1},
      {KIND_RAZOR, 1, 1, 1},
      {KIND_SLICK, 0, 0, 1}}},
    {1250,
     1090,
     1490,
     7,
     {{KIND_TANK, 1, 0, 0},
      {KIND_RAZOR, 1, 1, 0},
      {KIND_SLICK, 0, 0, 0},
      {KIND_TANK, 0, 1, 1},
      {KIND_RAZOR, 0, 0, 1},
      {KIND_SLICK, 1, 1, 1},
      {KIND_RAZOR, 1, 0, 1}}},
};

#define ARENA_LEFT    1600
#define ARENA_TRIGGER 1800

static u8 fight, wave, fighting;
static u16 go_frames;

static u8 arrivals; /* So many of the list have come */

/* One after the other. Putting somebody together takes a while */
static void call_wave(void) {
    const Fight *f = &fights[fight];
    if (arrivals >= f->count || f->who[arrivals].wave != wave || (game.frame & 7))
        return;
    const Arrival *a = &f->who[arrivals];
    s16 x = a->from_left ? (s16)(WorldLeft() - 40) : (s16)(WorldRight() + 40);
    if (FoesSpawn((Kind)a->kind, a->variant, x, (s16)(244 + (arrivals * 19) % 42)))
        arrivals++;
}

/* All of this wave have come and gone */
static u8 wave_is_over(void) {
    const Fight *f = &fights[fight];
    return (arrivals >= f->count || f->who[arrivals].wave != wave) && !FoesCount();
}

static u8 last_wave(void) {
    const Fight *f = &fights[fight];
    return f->who[f->count - 1].wave;
}

u8 StageUpdateStreet(void) {
    s16 x = FighterX(&hero.f);
    if (!fighting) {
        /* No way back */
        s16 end = fight < FIGHTS ? fights[fight].right : STREET_LENGTH;
        WorldSetLimits(WorldLeft(), end);
        if (go_frames) {
            go_frames--;
            HudShowGo((go_frames & 31) > 10);
            if ((go_frames & 63) == 63)
                NGSfxPlay(NGSFX_BELL);
        }
        if (fight == FIGHTS) {
            if (x < ARENA_TRIGGER)
                return 0;
            HudShowGo(0);
            go_frames = 0;
            WorldSetLimits((s16)NG_MIN(WorldLeft(), ARENA_LEFT), STREET_LENGTH);
            return 1;
        }
        if (x > fights[fight].trigger) {
            fighting = 1;
            wave = 0;
            go_frames = 0;
            HudShowGo(0);
            WorldSetLimits((s16)NG_MIN(WorldLeft(), fights[fight].left), fights[fight].right);
            arrivals = 0;
        }
        return 0;
    }
    call_wave();
    WorldSetLimits((s16)NG_MAX(WorldLeft() - 2, fights[fight].left), fights[fight].right);
    if (!wave_is_over())
        return 0;
    if (wave < last_wave()) {
        /* The next ones do not wait until the ground is clean */
        wave++;
        return 0;
    }
    fighting = 0;
    fight++;
    go_frames = 320;
    return 0;
}

void StageFoeFell(const Foe *foe) {
    static const u16 worth[KINDS] = {0, 400, 500, 900, 10000};
    HudAddScore(worth[foe->f.kind]);
    if (foe->f.kind == KIND_LORD) {
        game.slow = 90;
        GameFreeze(20);
        WorldSetZoom(NG_CAM_SCALE_100, 6);
        WorldShake(6, 40);
        return;
    }
    /* The last one falls slowly */
    if (game.act == ACT_STREET && wave == last_wave() && wave_is_over()) {
        game.slow = 40;
        GameFreeze(12);
        WorldSetZoom(NG_CAM_SCALE_100, 6);
    }
}

/* === The boss === */

u8 StageUpdateArrival(void) {
    u16 t = game.act_frames;
    if (t == 30)
        WorldSendTrain(1);
    if (!boss) {
        if (WorldTrainHasStopped()) {
            s16 x = (s16)(WorldRight() - 110);
            Foe *foe = FoesSpawn(KIND_LORD, 0, x, 262);
            if (foe) {
                FighterSetState(&foe->f, ST_ENTER);
                foe->f.h = FIX(160);
                foe->f.vh = FIX(2);
                foe->f.left = 1;
                foe_shown = foe;
            }
            game.act_frames = 200;
        }
        return 0;
    }
    if (t == 330)
        WorldTrainLeave();
    return t > 360 && boss->f.state != ST_ENTER && boss->f.state != ST_TAUNT;
}

void StageCallHelp(void) {
    if (FoesCount() < 3) {
        FoesSpawn(KIND_RAZOR, 1, (s16)(WorldLeft() - 30), 280);
        if (game.difficulty)
            FoesSpawn(KIND_SLICK, 1, (s16)(WorldRight() + 30), 246);
    }
    HudShout("THROW THEM OUT!");
}

/* === Trash cans === */

typedef struct {
    s16 x, y;
    u8 food; /* What is in it: 1-3, or 0 */
} Can;

#define CANS 9
static const Can can_list[CANS] = {
    {176, 246, 1},  {432, 288, 0},  {646, 246, 2},  {1012, 290, 1}, {1150, 250, 0},
    {1462, 286, 3}, {1690, 290, 2}, {1812, 266, 1}, {2040, 288, 3},
};

/* Never more than this are in the picture, one after the other */
#define CAN_PALETTES 3

enum { CAN_WHOLE, CAN_FLIES, CAN_DOWN };
enum { CAN_FRAME, CAN_FRAME_OPEN, CAN_FRAME_SIDE };

static struct {
    NGActorHandle actor;
    fixed vh, vx;
    u8 state;
    u8 hops; /* It is in the air */
} cans[CANS];

/* === Food === */

#define FOODS 2
static const u8 food_life[4] = {0, 35, 60, 120};

static struct {
    NGActorHandle actor;
    fixed vh;
    u8 falls;
    u8 what;
    u16 frames;
} foods[FOODS];

static void drop_food(u8 what, s16 x, s16 y) {
    for (u8 i = 0; i < FOODS; i++) {
        if (foods[i].what)
            continue;
        foods[i].what = what;
        foods[i].vh = FIX(3.4);
        foods[i].falls = 1;
        foods[i].frames = 900;
        NGActorSetFrame(foods[i].actor, (u8)(what - 1));
        NGActorSetPos(foods[i].actor, FIX(x), FIX(y));
        NGActorSetElevation(foods[i].actor, FIX(40));
        NGActorSetVisible(foods[i].actor, 1);
        return;
    }
}

static void update_food(void) {
    for (u8 i = 0; i < FOODS; i++) {
        u8 what = foods[i].what;
        if (!what)
            continue;
        NGActorHandle a = foods[i].actor;
        if (foods[i].falls) {
            NGActorMove(a, FIX(0.5), 0);
            if (NGActorFall(a, &foods[i].vh, FIX(0.3))) {
                foods[i].falls = foods[i].vh < FIX(-2);
                foods[i].vh = -foods[i].vh >> 1;
            }
        }
        u8 near_hero = Distance(FighterX(&hero.f), FIX_INT(NGActorGetX(a))) < 26 &&
                       Distance(FighterY(&hero.f), FIX_INT(NGActorGetY(a))) < 14 && hero.f.h == 0;
        u8 eaten = near_hero && !foods[i].falls && hero.f.life > 0 && hero.f.state <= ST_WALK;
        if (eaten) {
            HeroHeal(food_life[what]);
            HudAddScore(100);
            NGSfxPlay(NGSFX_PICKUP);
        }
        foods[i].frames--;
        if (eaten || !foods[i].frames) {
            foods[i].what = 0;
            NGActorSetVisible(a, 0);
        } else {
            NGActorSetVisible(a, foods[i].frames > 120 || (foods[i].frames & 4));
        }
    }
}

static void hop(u8 can, fixed speed) {
    cans[can].hops = 1;
    cans[can].vh = speed;
}

void StageStrike(s16 x, s16 y, s16 reach) {
    for (u8 i = 0; i < CANS; i++) {
        const Can *c = &can_list[i];
        if (cans[i].state != CAN_WHOLE || Distance(c->x, x) > reach || Distance(c->y, y) > 18)
            continue;
        cans[i].state = CAN_FLIES;
        hop(i, FIX(4.2));
        cans[i].vx = x < c->x ? FIX(1.8) : FIX(-1.8);
        NGActorSetFrame(cans[i].actor, CAN_FRAME_OPEN);
        EffectBits(FIX(c->x), FIX(c->y), FIX(56), 6, BIT_SCRAP);
        EffectHit(FIX(c->x), FIX(c->y), FIX(42), SPARK_LIGHT);
        NGSfxPlayPan(NGSFX_CLANK, WorldPan(FIX(c->x)));
        HudAddScore(50);
        if (c->food)
            drop_food(c->food, c->x, c->y);
    }
}

void StageShake(void) {
    for (u8 i = 0; i < CANS; i++) {
        if (cans[i].state == CAN_WHOLE && !cans[i].hops)
            hop(i, FIX(1.8));
    }
}

static void update_cans(void) {
    u8 next = game.frame & 15;
    if (next < CANS)
        NGActorSetVisible(cans[next].actor, WorldIsNear(can_list[next].x));
    u8 rumbling = WorldIsRumbling() && (game.frame & 7) == 0;
    for (u8 i = 0; i < CANS; i++) {
        NGActorHandle a = cans[i].actor;
        if (!WorldIsNear(can_list[i].x))
            continue;
        if (rumbling && !cans[i].hops)
            hop(i, FIX(0.7));
        if (!cans[i].hops)
            continue;
        if (cans[i].state == CAN_FLIES)
            NGActorMove(a, cans[i].vx, 0);
        if (NGActorFall(a, &cans[i].vh, FIX(0.32))) {
            cans[i].hops = 0;
            if (cans[i].state == CAN_FLIES) {
                cans[i].state = CAN_DOWN;
                NGActorSetFrame(a, CAN_FRAME_SIDE);
                NGSfxPlayPriority(NGSFX_CLANK, WorldPan(NGActorGetX(a)), NG_SFX_PRIORITY_LOW);
            }
        }
    }
}

/* === The sign === */

static NGActorHandle sign;
static fixed sign_h;
static u8 sign_lies;

/* While he can fight he has it in his hands. Whenever he can not, it falls down next to him */
static void update_sign(void) {
    u8 s = boss ? boss->f.state : ST_STAND;
    u8 lost = s > ST_ATTACK && s < ST_TAUNT;
    if (lost != sign_lies) {
        sign_lies = lost;
        NGActorSetVisible(sign, lost);
        if (lost) {
            /* In front of him, or he would lie on top of it, or behind him if there is no room */
            fixed x = NGClamp(boss->f.x, FIX(WorldLeft() + 70), FIX(WorldRight() - 70));
            fixed y = boss->f.y + FIX(26);
            if (y > FIX(WALK_BOTTOM + 3))
                y = NG_MAX(boss->f.y - FIX(34), FIX(WALK_TOP));
            NGActorSetPos(sign, x, y);
            sign_h = FIX(60);
        }
    }
    if (sign_h > 0) {
        sign_h -= FIX(5);
        NGActorSetElevation(sign, sign_h);
        if (!sign_h && lost)
            NGSfxPlayPriority(NGSFX_CLANK, WorldPan(boss->f.x), NG_SFX_PRIORITY_HIGH);
    }
}

/* === All of it === */

void StageInit(void) {
    u8 palettes = NGPalAlloc(CAN_PALETTES);
    for (u8 i = 0; i < CANS; i++) {
        NGActorHandle a = cans[i].actor = NGActorCreate(&NGVisualAsset_can);
        NGActorSetAnchorPixels(a, 32, 77);
        u8 palette = (u8)(palettes + i % CAN_PALETTES);
        NGActorSetPalette(a, palette);
        NGLitHandle lit = NGLitCreate(&world_light, &can_material, palette);
        NGLitFollow(lit, a, 0, -34);
        NGLitSetGlow(lit, CAN_SHINES);
        NGLitSetPriority(lit, NG_LIT_LOW);
        NGActorAddToScene(a, FIX(can_list[i].x), FIX(can_list[i].y), 0);
        NGActorSetDepthFromY(a, 1);
    }
    for (u8 i = 0; i < FOODS; i++) {
        NGActorHandle a = foods[i].actor = NGActorCreate(&NGVisualAsset_food);
        NGActorSetAnchorPixels(a, 16, 29);
        NGActorAddToScene(a, FIX(-300), 0, 0);
        NGActorSetDepthFromY(a, 1);
        NGActorSetDepthBias(a, 1);
    }
    sign = NGActorCreate(&NGVisualAsset_sign);
    NGActorSetAnchorPixels(sign, 60, 34);
    NGActorAddToScene(sign, FIX(-300), 0, Z_FLOOR);
    StageReset();
}

void StageReset(void) {
    fight = wave = fighting = 0;
    go_frames = 0;
    HudShowGo(0);
    for (u8 i = 0; i < CANS; i++) {
        cans[i].state = CAN_WHOLE;
        cans[i].hops = 0;
        NGActorSetFrame(cans[i].actor, CAN_FRAME);
        NGActorSetPos(cans[i].actor, FIX(can_list[i].x), FIX(can_list[i].y));
        NGActorSetElevation(cans[i].actor, 0);
    }
    for (u8 i = 0; i < FOODS; i++) {
        foods[i].what = 0;
        NGActorSetVisible(foods[i].actor, 0);
    }
    sign_lies = 0;
    sign_h = 0;
    NGActorSetVisible(sign, 0);
    WorldSetLimits(0, fights[0].right);
}

void StageUpdateThings(void) {
    update_cans();
    update_food();
    update_sign();
}
