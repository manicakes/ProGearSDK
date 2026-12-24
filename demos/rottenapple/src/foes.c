/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* The gang and the Landlord. Everybody walks around the hero and waits for a turn, one or
 * two may attack at a time. All of them have the same frames, and so everything that Lou
 * does to one of them, he can do to the boss. */

#include "foes.h"
#include "effects.h"
#include "game_hud.h"
#include "hero.h"
#include "stage.h"
#include "world.h"

/* All 240 palettes for sprites are taken. The fix layer needs only ten of its sixteen */
#define FOE_PALETTES 10

Foe foes[FOES];
Foe *boss;
Foe *foe_shown;

/* Frames for which a light blow stops somebody: long enough for the next one of a combo */
#define STUNNED 34

/* === What they do === */

/* clang-format off */
static const Attack razor_punch = {
    FOE_ATTACK, 5, {17, 5, 5, 6, 8}, 1, 2, {10, 58, 50, 95, 10}, 6, 10, HIT_STAGGER, 0, 0,
    NGSFX_WHOOSH, NGSFX_PUNCH};
static const Attack razor_kick = {
    FOE_HEAVY, 5, {14, 12, 7, 7, 10}, 2, 2, {16, 66, 40, 110, 10}, 10, 16, HIT_FALL, ATK_HEAVY, 8,
    NGSFX_WHOOSH, NGSFX_SMACK};
static const Attack razor_knee = {
    FOE_SPECIAL, 5, {22, 9, 9, 7, 10}, 1, 2, {8, 44, 30, 100, 10}, 10, 16, HIT_FALL,
    ATK_HEAVY | ATK_HOP, 68, NGSFX_HYA, NGSFX_SMACK};

static const Attack slick_slash = {
    FOE_ATTACK, 5, {18, 5, 6, 6, 8}, 1, 2, {10, 64, 30, 100, 10}, 7, 10, HIT_STAGGER, 0, 0,
    NGSFX_WHOOSH, NGSFX_PUNCH};
static const Attack slick_lunge = {
    FOE_HEAVY, 5, {14, 16, 7, 9, 10}, 2, 3, {14, 72, 40, 90, 10}, 12, 18, HIT_FALL, ATK_HEAVY, 60,
    NGSFX_WHOOSH, NGSFX_SMACK};
static const Attack slick_slide = {
    FOE_SPECIAL, 5, {18, 11, 13, 7, 9}, 1, 2, {6, 52, 0, 16, 10}, 8, 10, HIT_FALL,
    ATK_DANGER, 76, NGSFX_ROLL, NGSFX_SMACK};

static const Attack tank_fists = {
    FOE_ATTACK, 5, {14, 15, 7, 12, 10}, 2, 3, {6, 52, 0, 90, 13}, 14, 22, HIT_FALL, ATK_HEAVY, 6,
    NGSFX_SWING, NGSFX_SMACK};
static const Attack tank_charge = {
    FOE_HEAVY, 5, {26, 11, 11, 11, 14}, 1, 3, {0, 40, 0, 80, 13}, 14, 20, HIT_FAR,
    ATK_HEAVY | ATK_DANGER, 60, NGSFX_GROWL, NGSFX_SMACK};
static const Attack tank_belly = {
    FOE_SPECIAL, 5, {16, 7, 9, 9, 8}, 1, 2, {0, 42, 20, 90, 13}, 8, 14, HIT_FALL, 0, 24,
    NGSFX_SWING, NGSFX_SMACK};

static const Attack lord_smash = {
    FOE_ATTACK, 5, {16, 22, 6, 18, 14}, 2, 2, {20, 128, 0, 150, 16}, 20, 34, HIT_FALL, ATK_HEAVY, 0,
    NGSFX_SWING, NGSFX_CANE};
static const Attack lord_sweep = {
    FOE_HEAVY, 5, {16, 18, 7, 7, 14}, 2, 3, {0, 124, 0, 46, 22}, 16, 30, HIT_FALL, ATK_HEAVY, 10,
    NGSFX_SWING, NGSFX_CANE};
static const Attack lord_stomp = {
    FOE_SPECIAL, 5, {16, 24, 6, 14, 14}, 2, 2, {0, 130, 0, 5, 70}, 14, 0, HIT_FALL,
    ATK_HEAVY | ATK_DANGER | ATK_AROUND, 0, NGSFX_SLAM, NGSFX_SMACK};
/* clang-format on */

/* A blow by somebody who was thrown, or by a wave in the ground */
static const Attack collision = {
    0, 1, {1}, 0, 0, {0, 0, 0, 0, 0}, 12, 20, HIT_FALL, ATK_HEAVY, 0, NGSFX_WHOOSH, NGSFX_SMACK};

typedef struct {
    const Attack *attack;
    u8 near, far; /* The distance to the hero at which it makes sense */
    u8 chance;    /* Of 16 */
} Choice;

#define CHOICES 3

typedef struct {
    const char *name;
    u16 speed; /* 16.16 per frame */
    u8 walk_ticks;
    Choice choices[CHOICES]; /* The first that fits and has luck, or else the last */
    u16 rest;                /* Frames between attacks */
    u8 hold;                 /* Frames until it breaks free, divided by 2 */
    u16 score;
} Trade;

static const Trade trades[KINDS] = {
    [KIND_RAZOR] = {"RAZOR",
                    0xF000,
                    6,
                    {{&razor_knee, 70, 130, 7},
                     {&razor_kick, 30, 70, 6},
                     {&razor_punch, 0, 62, 16}},
                    70,
                    80,
                    400},
    [KIND_SLICK] = {"SLICK",
                    0xFFFF,
                    5,
                    {{&slick_slide, 80, 140, 8},
                     {&slick_lunge, 50, 100, 7},
                     {&slick_slash, 0, 66, 16}},
                    64,
                    80,
                    500},
    [KIND_TANK] = {"TANK",
                   0xB800,
                   7,
                   {{&tank_charge, 80, 180, 8}, {&tank_belly, 0, 44, 6}, {&tank_fists, 0, 54, 16}},
                   90,
                   65,
                   900},
    [KIND_LORD] = {"THE LANDLORD",
                   0xE000,
                   8,
                   {{&lord_stomp, 0, 110, 5}, {&lord_sweep, 0, 118, 7}, {&lord_smash, 0, 122, 16}},
                   54,
                   48,
                   5000},
};

/* === Coming and going === */

void FoesInit(void) {
    for (u8 i = 0; i < FOES; i++)
        FighterCreate(&foes[i].f, (u8)(FOE_PALETTES + i));
    boss = foe_shown = 0;
}

Foe *FoesSpawn(Kind kind, u8 variant, s16 x, s16 y) {
    for (u8 i = 0; i < FOES; i++) {
        Foe *foe = &foes[i];
        if (foe->f.state != ST_GONE)
            continue;
        FighterDress(&foe->f, kind, variant);
        foe->f.x = FIX(x);
        foe->f.y = FIX(y);
        foe->f.left = foe->f.x > hero.f.x;
        foe->variant = variant;
        foe->side = !foe->f.left;
        foe->attacks = foe->thrown = foe->slammed = foe->struck = foe->broken = foe->combo =
            foe->angry = 0;
        foe->away_x = (s16)(80 + i * 14);
        foe->away_y = (s16)((i & 1) ? 18 : -18);
        foe->rest = (u16)RandomBetween(30, 90);
        foe->think = 0;
        if (game.difficulty == 0)
            foe->f.life = (s16)(foe->f.life - (foe->f.life >> 2));
        else if (game.difficulty == 2)
            foe->f.life = (s16)(foe->f.life + (foe->f.life >> 2));
        if (kind == KIND_LORD)
            boss = foe;
        return foe;
    }
    return 0;
}

static void remove_foe(Foe *foe) {
    FighterUndress(&foe->f);
    foe->attacks = 0;
    if (foe == foe_shown)
        foe_shown = 0;
    if (foe == boss)
        boss = 0;
}

void FoesClear(void) {
    for (u8 i = 0; i < FOES; i++)
        remove_foe(&foes[i]);
}

u8 FoesCount(void) {
    u8 count = 0;
    for (u8 i = 0; i < FOES; i++)
        count = (u8)(count + (foes[i].f.state != ST_GONE && foes[i].f.life > 0));
    return count;
}

static u8 can_be_hit(const Foe *foe) {
    u8 s = foe->f.state;
    return s != ST_GONE && s != ST_HELD && s != ST_ENTER && s != ST_RISE &&
           (foe->f.life > 0 || s == ST_LIE);
}

u8 FoeCanBeHeld(const Foe *foe) {
    u8 s = foe->f.state;
    return s == ST_STAND || s == ST_WALK || s == ST_HURT || s == ST_DAZED || s == ST_TAUNT ||
           (s == ST_ATTACK && !FighterIsHitting(&foe->f) && foe->f.step > foe->f.attack->hit_to);
}

/* How one can find somebody, FIND_... */
static u8 get_position(const Foe *foe) {
    const Fighter *f = &foe->f;
    switch (f->state) {
        case ST_LIE:
            if (f->life > 0)
                return FIND_LYING | FIND_DOWN;
            /* Until he disappears */
            return f->timer > 12 ? FIND_DOWN : 0;
        case ST_FALL:
            return f->vh < 0 && f->h < FIX(30) ? FIND_DOWN : 0;
        case ST_DAZED:
            return FIND_STANDING | FIND_DAZED | FIND_UPRIGHT;
        case ST_GONE:
        case ST_HELD:
        case ST_ENTER:
        case ST_RISE:
            return 0;
        default:
            return FoeCanBeHeld(foe) ? FIND_STANDING | FIND_UPRIGHT : FIND_UPRIGHT;
    }
}

Foe *FoesFind(const Fighter *from, s16 near, s16 far, s16 depth, u8 what) {
    Foe *best = 0;
    s16 best_distance = 0x7FFF;
    for (u8 i = 0; i < FOES; i++) {
        Foe *foe = &foes[i];
        const Fighter *f = &foe->f;
        if (!(get_position(foe) & what))
            continue;
        s16 dx = (s16)(FighterX(f) - FighterX(from));
        if (from->left)
            dx = (s16)-dx;
        s16 more = (s16)(f->body->half_width - 15);
        if (dx < near || dx > far + more ||
            Distance(FighterY(f), FighterY(from)) > depth + (more >> 1))
            continue;
        if (Distance(dx, 0) < best_distance) {
            best_distance = Distance(dx, 0);
            best = foe;
        }
    }
    return best;
}

u8 FoesFrighten(s16 x) {
    for (u8 i = 0; i < FOES; i++) {
        if (foes[i].f.state != ST_GONE && Distance(FighterX(&foes[i].f), x) < 50)
            return 1;
    }
    return 0;
}

/* === Taking it === */

void FoeDamage(Foe *foe, u8 damage, u8 posture) {
    Fighter *f = &foe->f;
    f->life = (s16)(f->life - damage);
    if (f->life < 0)
        f->life = 0;
    f->posture = (s16)(f->posture + posture);
    if (f->posture > (s16)f->body->posture)
        f->posture = (s16)f->body->posture;
    FighterFlash(f);
    foe_shown = foe;
    HudAddScore((u16)(damage * 10));
}

void FoeThrow(Foe *foe, fixed vx, fixed vh, u8 thrown) {
    FighterLaunch(&foe->f, vx, vh);
    foe->thrown = thrown;
    foe->slammed = 0;
    foe->attacks = 0;
    foe->combo = 0;
    foe->broken = 0;
    foe->f.posture = 0;
}

static void daze(Foe *foe, u8 broken) {
    FighterSetState(&foe->f, ST_DAZED);
    foe->broken = broken;
    foe->attacks = 0;
    foe->f.h = 0;
}

void FoeParried(Foe *foe) {
    Fighter *f = &foe->f;
    f->posture = (s16)(f->posture + (f->kind == KIND_LORD ? 44 : 30));
    u8 broken = f->posture >= (s16)f->body->posture;
    daze(foe, broken);
    foe_shown = foe;
    f->x -= Ahead(f, FIX(8));
    if (broken)
        NGSfxPlayPriority(NGSFX_BROKEN, NG_PAN_CENTER, NG_SFX_PRIORITY_HIGH);
}

static void groan(const Fighter *f) {
    static const u8 voices[4] = {NGSFX_UGH, NGSFX_OOF, NGSFX_UGH, NGSFX_OOF};
    if (Random() & 1)
        NGSfxPlayPriority(f->kind >= KIND_TANK ? NGSFX_GROWL : voices[f->kind], WorldPan(f->x),
                          NG_SFX_PRIORITY_NORMAL);
}

void FoeHit(Foe *foe, const Attack *a, u8 right) {
    Fighter *f = &foe->f;
    u8 lay = f->state == ST_LIE;
    u8 heavy = a->flags & ATK_HEAVY;
    u8 damage = a->damage;
    u8 beaten = f->life <= 0; /* Another boot for him is only for the fun of it */
    if (f->state == ST_DAZED) /* Nothing protects them */
        damage = (u8)(damage + (damage >> 1));
    if (!beaten) {
        FoeDamage(foe, damage, a->posture);
        HudAddHit();
    }
    foe->combo++;

    s16 height = (s16)((a->reach.low + a->reach.high) >> 1);
    if (height > f->body->tall - 14)
        height = (s16)(f->body->tall - 14);
    if (lay)
        height = 12;
    EffectHit(f->x + (right ? -FIX(8) : FIX(8)), f->y, f->h + FIX(height),
              heavy ? SPARK_HEAVY : SPARK_LIGHT);
    NGSfxPlayPan(a->hit_sound, WorldPan(f->x));
    GameFreeze(heavy ? 6 : 3);
    if (heavy)
        WorldFlash(f->x, f->y - FIX(height), 24, 20, 12);

    if (lay) {
        /* It hurts, and takes a while longer until they get up */
        f->frame = FOE_FLAT + 1;
        f->ticks = 0;
        if (!beaten)
            f->timer = f->life > 0 ? 50 : 40;
        return;
    }

    u8 is_boss = f->kind == KIND_LORD;
    u8 effect = a->effect;
    if (f->life <= 0)
        effect = HIT_FAR;
    fixed push = right ? FIX_ONE : -FIX_ONE;
    if (f->state == ST_FALL && effect == HIT_STAGGER)
        return; /* He goes on falling */

    if (effect != HIT_STAGGER && (!is_boss || f->life <= 0 || f->state == ST_DAZED)) {
        f->left = right;
        fixed speed = effect == HIT_FAR ? push * 4 : push * 2;
        FoeThrow(foe, is_boss ? speed >> 1 : speed, effect == HIT_FAR ? FIX(4.6) : FIX(4), 0);
        if (f->life <= 0) {
            NGSfxPlayPriority(is_boss ? NGSFX_GROWL : NGSFX_SCREAM, WorldPan(f->x),
                              NG_SFX_PRIORITY_HIGH);
            StageFoeFell(foe);
        }
        return;
    }
    if (f->posture >= (s16)f->body->posture && f->state != ST_DAZED) {
        NGSfxPlayPriority(NGSFX_BROKEN, NG_PAN_CENTER, NG_SFX_PRIORITY_HIGH);
        daze(foe, 1);
        return;
    }
    if (f->state == ST_DAZED)
        return;
    if (is_boss) {
        /* He goes on with what he does, except now and then */
        f->x += push * 2;
        if (f->state == ST_ATTACK || (foe->combo & 3))
            return;
    }
    groan(f);
    f->left = right;
    FighterSetState(f, ST_HURT);
    foe->attacks = 0;
    f->h = 0;
    f->vx = push * 2;
}

u8 FoesStrike(const Attack *a, Fighter *from) {
    u8 count = 0;
    for (u8 i = 0; i < FOES; i++) {
        Foe *foe = &foes[i];
        if (!can_be_hit(foe) || (from->landed & (1 << i)) || !AttackReaches(a, from, &foe->f))
            continue;
        from->landed |= (u8)(1 << i);
        FoeHit(foe, a, foe->f.x > from->x);
        count++;
    }
    return count;
}

void FoesShake(fixed x, fixed y, s16 reach, u8 damage, const Foe *not_this_one) {
    Attack wave = collision;
    wave.damage = damage;
    for (u8 i = 0; i < FOES; i++) {
        Foe *foe = &foes[i];
        Fighter *f = &foe->f;
        if (foe == not_this_one || !can_be_hit(foe) || f->state == ST_LIE || f->state == ST_FALL)
            continue;
        if (Distance(FighterX(f), FIX_INT(x)) < reach &&
            Distance(FighterY(f), FIX_INT(y)) < (reach >> 1))
            FoeHit(foe, &wave, f->x > x);
    }
}

void FoesDropAll(void) {
    for (u8 i = 0; i < FOES; i++) {
        Foe *foe = &foes[i];
        if (!can_be_hit(foe) || foe->f.state == ST_LIE)
            continue;
        u8 right = foe->f.x > hero.f.x;
        foe->f.left = right;
        FoeThrow(foe, right ? FIX(3) : FIX(-3), FIX(4), 0);
    }
}

void FoesGiveUp(void) {
    for (u8 i = 0; i < FOES; i++) {
        Foe *foe = &foes[i];
        u8 s = foe->f.state;
        if (foe == boss || s == ST_GONE)
            continue;
        foe->f.life = 0;
        if (s != ST_LIE && s != ST_FALL && s != ST_HELD)
            FoeThrow(foe, foe->f.x > hero.f.x ? FIX(3) : FIX(-3), FIX(4), 0);
    }
}

/* === Thinking === */

static u8 count_attackers(void) {
    u8 count = 0;
    for (u8 i = 0; i < FOES; i++)
        count = (u8)(count + (foes[i].f.state != ST_GONE && foes[i].attacks));
    return count;
}

/* Walk towards a point. Returns 1 when it is there */
static u8 walk_to(Foe *foe, s16 x, s16 y) {
    Fighter *f = &foe->f;
    const Trade *t = &trades[f->kind];
    s16 dx = (s16)(x - FighterX(f)), dy = (s16)(y - FighterY(f));
    fixed speed = t->speed;
    if (foe->angry)
        speed += speed >> 2;
    u8 there = 1, back = 0;
    if (dx > 3 || dx < -3) {
        there = 0;
        f->x += dx > 0 ? speed : -speed;
        back = (dx < 0) != f->left;
    }
    if (dy > 2 || dy < -2) {
        there = 0;
        f->y += dy > 0 ? speed >> 1 : -(speed >> 1);
    }
    if (there) {
        if (f->state != ST_STAND)
            FighterSetState(f, ST_STAND);
        return 1;
    }
    if (f->state != ST_WALK)
        FighterSetState(f, ST_WALK);
    FighterAnimate(f, FOE_WALK, FOE_WALK_COUNT, t->walk_ticks);
    f->backwards = back; /* Without turning around */
    if (back)
        f->frame = (u8)(FOE_WALK + FOE_WALK_COUNT - 1 - f->step);
    return 0;
}

static void begin_attack(Foe *foe, const Attack *a) {
    Fighter *f = &foe->f;
    FighterAttack(f, a);
    u8 danger = a->flags & ATK_DANGER;
    s16 height = (s16)(f->body->tall + (danger ? 6 : -10));
    EffectWarning(f->x + Ahead(f, danger ? 0 : FIX(14)), f->y, height, danger);
    if (danger) {
        NGSfxPlayPriority(NGSFX_DANGER, WorldPan(f->x), NG_SFX_PRIORITY_HIGH);
        HudTeachDanger();
    }
    foe->rest = (u16)(trades[f->kind].rest + (Random() & 63));
    if (foe->angry)
        foe->rest >>= 1;
    if (game.difficulty == 0)
        foe->rest = (u16)(foe->rest + 50);
}

void FoeAttack(Foe *foe) {
    begin_attack(foe, trades[foe->f.kind].choices[CHOICES - 1].attack);
}

static void think(Foe *foe) {
    Fighter *f = &foe->f;
    const Trade *t = &trades[f->kind];
    s16 x = FighterX(&hero.f), y = FighterY(&hero.f);
    s16 dx = (s16)(x - FighterX(f));
    f->left = dx < 0;
    u8 far = (u8)NG_MIN(Distance(x, FighterX(f)), 255);
    u8 victim_ready = hero.f.state != ST_LIE && hero.f.state != ST_FALL &&
                      hero.f.state != ST_RISE && hero.f.state != ST_THROW && hero.f.life > 0;

    if (foe->rest)
        foe->rest--;
    if (!foe->attacks) {
        /* Around the hero, and somewhere else after a while */
        if (!foe->think--) {
            foe->think = (u16)RandomBetween(60, 150);
            foe->away_x = RandomBetween(76, 130);
            foe->away_y = RandomBetween(-26, 26);
            if ((Random() & 3) == 0)
                foe->side ^= 1;
        }
        s16 goal_x = (s16)(foe->side ? x - foe->away_x : x + foe->away_x);
        if (goal_x < WorldLeft() + 20 || goal_x > WorldRight() - 20)
            foe->side ^= 1;
        s16 goal_y = (s16)NGClamp(y + foe->away_y, WALK_TOP, WALK_BOTTOM);
        if (walk_to(foe, goal_x, goal_y))
            FighterAnimate(f, FOE_IDLE, FOE_IDLE_COUNT, 12);
        /* Is it my turn? */
        u8 most = (u8)(game.difficulty == 2 || FoesCount() > 3 ? 2 : 1);
        if (!foe->rest && victim_ready && count_attackers() < most)
            foe->attacks = 1;
        return;
    }

    if (!victim_ready) {
        foe->attacks = 0;
        foe->rest = 30;
        return;
    }
    /* Special attacks on the way, the others from close up */
    u8 lined_up = Distance(y, FighterY(f)) < 7;
    if (lined_up && !foe->rest) {
        for (u8 i = 0; i < CHOICES; i++) {
            const Choice *c = &t->choices[i];
            if (far < c->near || far > c->far)
                continue;
            /* A chance only counts once in a while, or it would always come */
            if (i < CHOICES - 1 && ((game.frame & 15) || (Random() & 15) >= c->chance))
                continue;
            if (i == CHOICES - 1 && (game.frame & 7))
                continue;
            begin_attack(foe, c->attack);
            return;
        }
    }
    s16 close = (s16)(t->choices[CHOICES - 1].far - 14);
    walk_to(foe, (s16)(dx < 0 ? x + close : x - close), y);
    if (f->state == ST_STAND)
        FighterAnimate(f, FOE_IDLE, FOE_IDLE_COUNT, 12);
}

/* === States === */

static void update_attack(Foe *foe) {
    Fighter *f = &foe->f;
    const Attack *a = f->attack;
    u8 before = f->step;
    if (FighterUpdateAttack(f)) {
        FighterSetState(f, ST_STAND);
        f->frame = FOE_IDLE;
        foe->attacks = 0;
        foe->combo = 0;
        return;
    }
    if (f->step != before && f->step == a->hit_from) {
        if (a == &lord_stomp || a == &lord_smash) {
            fixed x = f->x + Ahead(f, a == &lord_stomp ? FIX(30) : FIX(108));
            WorldShake(a == &lord_stomp ? 5 : 3, 18);
            EffectWave(x, f->y);
            WorldFlash(x, f->y - FIX(20), 26, 22, 14);
            StageShake();
            if (a == &lord_smash)
                NGSfxPlayPriority(NGSFX_CANE, NG_PAN_CENTER, NG_SFX_PRIORITY_HIGH);
        } else if (a == &razor_knee) {
            NGSfxPlayPan(NGSFX_WHOOSH, WorldPan(f->x));
        }
    }
    if (!FighterIsHitting(f) || f->landed || !AttackReaches(a, f, &hero.f))
        return;
    u8 result = HeroHit(f, a);
    if (result == HERO_PARRIED)
        FoeParried(foe);
    else if (result == HERO_HIT)
        f->landed = 1;
}

/* Those in the way of somebody who flies */
static void strike_others(Foe *foe) {
    Fighter *f = &foe->f;
    for (u8 i = 0; i < FOES; i++) {
        Foe *other = &foes[i];
        if (other == foe || other->struck || !can_be_hit(other) || other->f.state == ST_LIE ||
            other->f.state == ST_FALL)
            continue;
        if (Distance(FighterX(&other->f), FighterX(f)) < 30 + other->f.body->half_width &&
            Distance(FighterY(&other->f), FighterY(f)) < 18 && f->h < FIX(other->f.body->tall)) {
            other->struck = 30;
            FoeHit(other, &collision, f->vx > 0);
        }
    }
    StageStrike(FighterX(f), FighterY(f), 24);
}

static void update_fall(Foe *foe) {
    Fighter *f = &foe->f;
    if (foe->thrown)
        strike_others(foe);
    /* On the back, or once around if it is a long way */
    f->frame = (u8)(foe->slammed ? FOE_FLAT + 1 : FOE_TURN + (f->vh > FIX(1) ? 7 : 6));
    if (!FighterUpdateFall(f))
        return;
    if (foe->thrown == 2) { /* This was the end of a throw, not of a blow */
        FoeDamage(foe, 14, 10);
        WorldShake(3, 12);
    }
    foe->thrown = foe->slammed = 0;
    f->h = 0;
    FighterSetState(f, ST_LIE);
    f->frame = FOE_FLAT;
    f->timer = f->life > 0 ? (f->kind == KIND_LORD ? 80 : 60) : 60;
}

static void update_lie(Foe *foe) {
    Fighter *f = &foe->f;
    if (f->frame == FOE_FLAT + 1 && ++f->ticks > 7)
        f->frame = FOE_FLAT;
    if (--f->timer)
        return;
    if (f->life > 0) {
        FighterSetState(f, ST_RISE);
        f->frame = FOE_RISE;
        return;
    }
    if (f->kind == KIND_LORD) { /* He stays there */
        f->timer = 60;
        return;
    }
    remove_foe(foe);
}

static void update_state(Foe *foe) {
    Fighter *f = &foe->f;
    switch (f->state) {
        case ST_STAND:
        case ST_WALK:
            if (GameIsAction() || game.act == ACT_GAME_OVER)
                think(foe);
            else
                FighterAnimate(f, FOE_IDLE, FOE_IDLE_COUNT, 12);
            break;
        case ST_ATTACK:
            update_attack(foe);
            break;
        case ST_HURT:
            f->x += f->vx;
            f->vx = (f->vx * 3) >> 2;
            f->frame = (u8)(FOE_HURT + (f->timer > 7));
            if (++f->timer > STUNNED) {
                foe->combo = 0;
                FighterSetState(f, ST_STAND);
            }
            break;
        case ST_DAZED: {
            f->frame = (u8)(FOE_DAZED + ((f->timer >> 5) & 1));
            if (foe->broken)
                EffectStars(f->x, f->y, (s16)(f->body->tall + 4));
            u16 end = foe->broken ? 130 : 52;
            if (++f->timer > end) {
                if (foe->broken)
                    f->posture = 0;
                foe->broken = 0;
                foe->rest = 20;
                FighterSetState(f, ST_STAND);
            }
            break;
        }
        case ST_FALL:
            update_fall(foe);
            break;
        case ST_LIE:
            update_lie(foe);
            break;
        case ST_RISE:
            if (FighterAnimate(f, FOE_RISE, FOE_RISE_COUNT, 8)) {
                FighterSetState(f, ST_STAND);
                f->frame = FOE_IDLE;
                foe->rest = 20;
                foe->combo = 0;
                if (f->kind == KIND_LORD && !foe->angry && f->life * 2 < (s16)f->body->life) {
                    foe->angry = 1;
                    FighterSetState(f, ST_TAUNT);
                    StageCallHelp();
                }
            }
            break;
        case ST_TAUNT:
            if (f->timer == 0)
                NGSfxPlayPriority(NGSFX_LAUGH, NG_PAN_CENTER, NG_SFX_PRIORITY_MAX);
            f->timer++;
            FighterAnimate(f, FOE_TAUNT, FOE_TAUNT_COUNT, 7);
            if (f->timer > 90)
                FighterSetState(f, ST_STAND);
            break;
        case ST_ENTER: /* Out of the train */
            f->h += f->vh;
            f->vh -= FIX(0.36);
            f->frame = FOE_SPECIAL + 1;
            if (f->h <= 0) {
                f->h = 0;
                FighterSetState(f, ST_TAUNT);
                f->frame = FOE_SPECIAL + 2;
                WorldShake(7, 40);
                EffectWave(f->x, f->y);
                EffectDust(f->x - FIX(40), f->y);
                EffectDust(f->x + FIX(40), f->y);
                WorldFlash(f->x, f->y - FIX(20), 31, 26, 16);
                StageShake();
                NGSfxPlayPriority(NGSFX_SLAM, NG_PAN_CENTER, NG_SFX_PRIORITY_MAX);
            }
            break;
        default: /* Held: the hero moves them */
            break;
    }
}

void FoesUpdate(void) {
    for (u8 i = 0; i < FOES; i++) {
        Foe *foe = &foes[i];
        Fighter *f = &foe->f;
        if (f->state == ST_GONE)
            continue;
        if (foe->struck)
            foe->struck--;
        if (f->state != ST_DAZED && f->posture && (game.frame & 7) == 0)
            f->posture--;
        update_state(foe);
        if (f->state == ST_GONE)
            continue;
        /* Nobody leaves the picture who was in it, and nobody the pavement */
        s16 x = FighterX(f), y = FighterY(f);
        if (f->state == ST_FALL || f->state == ST_HURT) {
            s16 room = f->kind == KIND_LORD ? 40 : 18;
            if (x < WorldLeft() + room) {
                f->x = FIX(WorldLeft() + room);
                f->vx = -f->vx >> 1;
            } else if (x > WorldRight() - room) {
                f->x = FIX(WorldRight() - room);
                f->vx = -f->vx >> 1;
            }
        }
        if (f->state != ST_HELD) {
            if (y < WALK_TOP)
                f->y = FIX(WALK_TOP);
            else if (y > WALK_BOTTOM)
                f->y = FIX(WALK_BOTTOM);
        }
        if (f->state == ST_LIE && f->life <= 0 && f->kind != KIND_LORD)
            f->visible = f->timer > 30 || (f->timer & 2);
        FighterDraw(f);
    }
}
