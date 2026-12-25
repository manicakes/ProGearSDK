/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* Lou. Fists and boots on A, jumps on B, and grips on D, see grapple.c. C is a parry if
 * he stands still, and a roll if he moves: what comes in the first moments of either
 * does not hurt. After a parry, A hits back with all he has. */

#include "hero.h"
#include "effects.h"
#include "game_hud.h"
#include "stage.h"
#include "world.h"

#define WALK_SPEED   FIX(1.8)
#define WALK_SPEED_Y FIX(1.15)
#define JUMP_SPEED   FIX(6.6)
#define GRAVITY      FIX(0.36)
#define ROLL_SPEED   FIX(3.4)
#define ROLL_TICKS   4
#define ROLL_SAFE    5  /* Steps out of six */
#define PARRY_OPEN   12 /* Frames in which a parry works ... */
#define PARRY_SHUT   15 /* ... and in which he only stands there after one that failed */
#define BUFFER       9  /* Frames for which a button counts that comes too early */
#define COMBO_GAP    24 /* Frames after a blow in which the next one still belongs to it */

Hero hero;

/* clang-format off */
static const Attack jab = {
    LOU_JAB, 3, {3, 6, 5}, 1, 1, {14, 74, 60, 96, 12}, 5, 7, HIT_STAGGER, 0, 0,
    NGSFX_WHOOSH, NGSFX_PUNCH};
static const Attack cross = {
    LOU_CROSS, 3, {4, 7, 6}, 1, 1, {14, 80, 60, 96, 12}, 7, 10, HIT_STAGGER, 0, 6,
    NGSFX_WHOOSH, NGSFX_PUNCH};
static const Attack upper = {
    LOU_UPPER, 4, {5, 4, 8, 9}, 2, 2, {8, 60, 40, 130, 12}, 14, 18, HIT_FALL, ATK_HEAVY, 14,
    NGSFX_HYA, NGSFX_SMACK};
static const Attack kick = {
    LOU_KICK, 3, {6, 8, 8}, 1, 1, {14, 76, 40, 90, 12}, 12, 16, HIT_FAR, ATK_HEAVY, 8,
    NGSFX_HYA, NGSFX_SMACK};
static const Attack stomp = {
    LOU_STOMP, 2, {9, 13}, 1, 1, {14, 50, 0, 24, 16}, 11, 0, HIT_STAGGER, ATK_DOWN | ATK_HEAVY, 0,
    NGSFX_WHOOSH, NGSFX_SMACK};
static const Attack riposte = {
    LOU_RIPOSTE, 3, {11, 15, 13}, 1, 1, {0, 84, 40, 96, 20}, 30, 0, HIT_FAR, ATK_HEAVY, 10,
    NGSFX_HYA, NGSFX_SLAM};
/* These go on for as long as he is in the air, or turns */
static const Attack jump_kick = {
    LOU_JUMPKICK, 2, {4, 60}, 1, 1, {4, 58, 0, 70, 14}, 13, 16, HIT_FALL, ATK_HEAVY, 0,
    NGSFX_HYA, NGSFX_SMACK};
static const Attack elbow = {
    LOU_ELBOW, 2, {5, 60}, 1, 1, {0, 40, 0, 40, 18}, 20, 20, HIT_FALL, ATK_HEAVY | ATK_DOWN, 0,
    NGSFX_HYA, NGSFX_SLAM};
static const Attack lariat = {
    LOU_LARIAT, 1, {1}, 0, 0, {0, 62, 20, 100, 18}, 12, 14, HIT_FAR, ATK_HEAVY | ATK_AROUND, 0,
    NGSFX_SWING, NGSFX_SMACK};
/* clang-format on */

static const Attack *const combos[3] = {&jab, &jab, &cross};

/* === Buttons === */

Stick HeroStick(void) {
    if (!hero.controlled)
        return hero.stick;
    Stick s;
    s.x = NGInputGetX(NG_PLAYER_1);
    s.y = NGInputGetY(NG_PLAYER_1);
    return s;
}

/* Frames for which each button still counts */
static u8 wishes[WISHES];

void HeroReadButtons(void) {
    static const u16 buttons[WISHES] = {NG_BTN_A, NG_BTN_B, NG_BTN_C, NG_BTN_D};
    for (u8 i = 0; i < WISHES; i++) {
        if (hero.controlled && NGInputPressed(NG_PLAYER_1, buttons[i]))
            wishes[i] = BUFFER;
        else if (wishes[i] && !game.freeze)
            wishes[i]--;
    }
}

void HeroPress(u8 wish) {
    wishes[wish] = BUFFER;
}

u8 HeroWants(u8 wish) {
    u8 wanted = wishes[wish];
    wishes[wish] = 0;
    return wanted != 0;
}

/* Two buttons are never pressed in exactly the same frame */
static u8 wants_lariat(void) {
    if (!wishes[WISH_A] || !wishes[WISH_B] || Distance(wishes[WISH_A], wishes[WISH_B]) > 3)
        return 0;
    wishes[WISH_A] = wishes[WISH_B] = 0;
    return 1;
}

/* === Coming === */

void HeroInit(void) {
    FighterCreate(&hero.f, NGPAL_LOU);
    hero.victim = 0;
}

void HeroReset(s16 x) {
    FighterUndress(&hero.f);
    FighterDress(&hero.f, KIND_LOU, 0);
    hero.f.x = FIX(x);
    hero.f.y = FIX(284);
    hero.victim = 0;
    hero.combo = 0;
    hero.is_led = 0;
    hero.stick.x = hero.stick.y = 0;
}

void HeroReturn(void) {
    hero.f.life = (s16)hero.f.body->life;
    FighterSetState(&hero.f, ST_RISE);
    hero.f.frame = LOU_RISE;
    hero.f.safe = 150;
    FoesDropAll();
    WorldShake(4, 20);
    WorldFlash(hero.f.x, hero.f.y, 31, 28, 20);
}

void HeroHeal(u8 life) {
    hero.f.life = (s16)NG_MIN(hero.f.life + life, (s16)hero.f.body->life);
}

void HeroWin(void) {
    if (hero.victim)
        GrappleBreak();
    FoesGiveUp();
    FighterSetState(&hero.f, ST_WIN);
    hero.f.frame = LOU_WIN;
}

/* === On his feet === */

static void stand(void) {
    FighterSetState(&hero.f, ST_STAND);
    hero.f.h = 0;
    hero.f.frame = LOU_IDLE;
}

static void begin_roll(Stick s) {
    Fighter *f = &hero.f;
    FighterSetState(f, ST_ROLL);
    if (s.x)
        f->left = s.x < 0;
    f->vx = s.x ? (s.x > 0 ? ROLL_SPEED : -ROLL_SPEED) : 0;
    f->vy = s.y ? (s.y > 0 ? FIX(1.7) : FIX(-1.7)) : 0;
    NGSfxPlayPan(NGSFX_ROLL, WorldPan(f->x));
    EffectDust(f->x, f->y);
}

/* To the front of him, or how far in another direction */
static s16 distance_to(const Foe *foe) {
    s16 dx = (s16)(FighterX(&foe->f) - FighterX(&hero.f));
    return hero.f.left ? (s16)-dx : dx;
}

/* Until a blow lands he goes after whom it is meant for. So a combo stays with somebody who
 * gets pushed away by it */
static void follow(const Foe *foe, s16 near, s16 speed) {
    Fighter *f = &hero.f;
    s16 far = (s16)(distance_to(foe) - near);
    if (far > 0)
        f->x += Ahead(f, FIX(NG_MIN(far, speed)));
    f->y += NGClamp(foe->f.y - f->y, FIX(-2), FIX(2));
}

/* The one that the combo has hit so far, if it can go on */
static Foe *get_mark(void) {
    Foe *foe = hero.mark;
    if (!hero.combo || !foe || foe->f.life <= 0 || foe->f.state == ST_GONE ||
        foe->f.state == ST_LIE || foe->f.state == ST_FALL)
        return 0;
    return Distance(distance_to(foe), 0) < 120 ? foe : 0;
}

static void begin_strike(void) {
    Fighter *f = &hero.f;
    /* Hit back at somebody without a guard */
    Foe *foe = FoesFind(f, -10, 92, 20, FIND_DAZED);
    if (foe) {
        FighterAttack(f, &riposte);
        hero.mark = foe;
        f->safe = 40;
        hero.combo = 0;
        WorldSetZoom(NG_CAM_SCALE_100, 8);
        return;
    }
    /* Those on the ground, unless somebody stands closer */
    Stick s = HeroStick();
    const Foe *mark = get_mark();
    if (mark && !s.x) /* He may have walked past */
        f->left = mark->f.x < f->x;
    foe = mark ? 0 : FoesFind(f, -56, 76, 24, FIND_DOWN);
    if (foe) {
        const Foe *other = FoesFind(f, 0, 70, 14, FIND_UPRIGHT);
        if (!other || distance_to(other) > Distance(distance_to(foe), 0)) {
            f->left = foe->f.x < f->x;
            FighterAttack(f, &stomp);
            hero.mark = foe;
            hero.combo = 0;
            return;
        }
    }
    if (!hero.combo)
        hero.mark = 0;
    if (hero.combo < 3) {
        FighterAttack(f, combos[hero.combo++]);
        return;
    }
    FighterAttack(f, (s.x && (s.x < 0) == f->left) ? &kick : &upper);
}

/* Around with both arms. It frees him from everybody, for some of his life */
static void begin_lariat(void) {
    Fighter *f = &hero.f;
    FighterAttack(f, &lariat);
    hero.combo = 0;
    f->life = (s16)(f->life > 8 ? f->life - 8 : 1);
    f->timer = 0;
    f->h = 0;
}

/* Any of the moves that he can begin when he stands. Returns 1 if he did */
static u8 begin_move(void) {
    Fighter *f = &hero.f;
    Stick s = HeroStick();
    if (wants_lariat()) {
        begin_lariat();
        return 1;
    }
    if (HeroWants(WISH_C)) {
        if (s.x || s.y) {
            begin_roll(s);
        } else {
            FighterSetState(f, ST_PARRY);
            f->frame = LOU_PARRY;
            NGSfxPlayPan(NGSFX_WHOOSH, WorldPan(f->x));
        }
        return 1;
    }
    if (HeroWants(WISH_D)) {
        Foe *foe = FoesFind(f, -20, 60, 20, FIND_LYING);
        if (foe && !FoesFind(f, 0, 52, 14, FIND_STANDING)) {
            GrappleFeet(foe);
        } else {
            FighterSetState(f, ST_GRAB);
            f->frame = LOU_GRAB;
        }
        return 1;
    }
    if (HeroWants(WISH_B)) {
        FighterSetState(f, ST_JUMP);
        f->vx = s.x ? (s.x > 0 ? FIX(2.1) : FIX(-2.1)) : 0;
        f->vh = JUMP_SPEED;
        f->frame = LOU_JUMP;
        EffectDust(f->x, f->y);
        return 1;
    }
    if (HeroWants(WISH_A)) {
        begin_strike();
        return 1;
    }
    return 0;
}

static void update_walk(void) {
    Fighter *f = &hero.f;
    if (begin_move())
        return;
    Stick s = HeroStick();
    /* The combo goes on for a moment after the last blow */
    if (hero.combo && ++f->timer > COMBO_GAP)
        hero.combo = 0;
    if (!s.x && !s.y) {
        if (f->state != ST_STAND) {
            u8 combo = hero.combo;
            stand();
            hero.combo = combo;
        }
        FighterAnimate(f, LOU_IDLE, LOU_IDLE_COUNT, 12);
        return;
    }
    if (f->state != ST_WALK)
        FighterSetState(f, ST_WALK);
    if (s.x) {
        f->left = s.x < 0;
        f->x += s.x > 0 ? WALK_SPEED : -WALK_SPEED;
    }
    if (s.y)
        f->y += s.y > 0 ? WALK_SPEED_Y : -WALK_SPEED_Y;
    FighterAnimate(f, LOU_WALK, LOU_WALK_COUNT, 5);
}

/* === Blows === */

static void update_strike(void) {
    Fighter *f = &hero.f;
    const Attack *a = f->attack;

    if (a == &lariat) {
        f->safe = 2;
        u8 turn = (u8)(f->timer >> 1);
        f->frame = (u8)(LOU_LARIAT + (turn & 7));
        if ((f->timer & 15) == 0) {
            NGSfxPlayPan(NGSFX_SWING, WorldPan(f->x));
            f->landed = 0;
        }
        Stick s = HeroStick();
        f->x += s.x * FIX(1.4);
        f->y += s.y * FIX(0.9);
        FoesStrike(a, f);
        StageStrike(FighterX(f), FighterY(f), 56);
        if (++f->timer >= 46)
            stand();
        return;
    }

    /* The second button came a moment later */
    if (f->step == 0 && f->ticks < 3 && a != &riposte && wishes[WISH_B] == BUFFER) {
        wishes[WISH_B] = 0;
        begin_lariat();
        return;
    }

    if (f->step < a->hit_from) {
        if (a == &stomp || a == &riposte)
            follow(hero.mark, a == &stomp ? 36 : 60, 5);
        else if (get_mark())
            follow(hero.mark, (s16)(hero.mark->f.body->half_width + 30), 5);
    }
    u8 over = FighterUpdateAttack(f);
    if (over) {
        u8 combo = a == &upper || a == &kick ? 0 : hero.combo;
        stand();
        hero.combo = combo;
        begin_move();
        return;
    }
    if (FighterIsHitting(f)) {
        if (f->ticks == 0 && f->step == a->hit_from)
            StageStrike((s16)(FighterX(f) + (f->left ? -40 : 40)), FighterY(f), 34);
        u8 count = FoesStrike(a, f);
        if (count && !get_mark())
            hero.mark = foe_shown;
        if (count && a == &riposte) {
            GameFreeze(16);
            game.slow = 34;
            WorldShake(5, 22);
            HudShout("CRITICAL!");
            WorldFlash(f->x + Ahead(f, FIX(50)), f->y - FIX(70), 31, 31, 24);
        }
    }
    /* A blow that hit goes over into the next one, or into a roll */
    if (f->landed && f->step > a->hit_to && a != &riposte) {
        if (a == &upper || a == &kick)
            hero.combo = 0;
        if (wishes[WISH_A] || wishes[WISH_C] || wishes[WISH_D])
            begin_move();
    }
}

/* === In the air === */

static void update_jump(void) {
    Fighter *f = &hero.f;
    f->x += f->vx;
    f->h += f->vh;
    f->vh -= GRAVITY;
    if (f->state == ST_JUMP) {
        if (f->timer++ < 3 && wishes[WISH_A] == BUFFER) {
            wishes[WISH_A] = 0;
            begin_lariat();
            return;
        }
        f->frame = (u8)(LOU_JUMP + (f->vh > FIX(2) ? 0 : f->vh > FIX(-3) ? 1 : 2));
        if (HeroWants(WISH_A)) {
            /* The elbow is for those who lie */
            Foe *foe = FoesFind(f, -30, 90, 24, FIND_DOWN);
            if (foe && !FoesFind(f, 0, 76, 14, FIND_UPRIGHT)) {
                FighterSetState(f, ST_AIR_ATTACK);
                f->attack = &elbow;
                /* Straight to where they are */
                fixed ahead = foe->f.x - f->x;
                f->vx = ahead >> 4;
                f->vy = (foe->f.y - f->y) >> 4;
                f->vh = FIX(2.6);
            } else {
                FighterSetState(f, ST_AIR_ATTACK);
                f->attack = &jump_kick;
            }
            NGSfxPlayPan(NGSFX_HYA, WorldPan(f->x));
        }
    } else {
        const Attack *a = f->attack;
        if (f->step == 0 && ++f->ticks >= a->ticks[0])
            f->step = 1;
        f->frame = (u8)(a->frame + f->step);
        f->y += f->vy;
        /* The elbow has to come down on them first */
        u8 close = a != &elbow || (f->h < FIX(26) && f->vh < 0);
        if (f->step && close && FoesStrike(a, f) && a == &elbow) {
            GameFreeze(9);
            WorldShake(4, 14);
        }
    }
    if (f->h > 0)
        return;
    f->h = 0;
    f->vy = 0;
    EffectDust(f->x, f->y);
    if (f->state == ST_AIR_ATTACK && f->attack == &elbow) {
        StageStrike(FighterX(f), FighterY(f), 30);
        FighterSetState(f, ST_RISE);
        f->frame = LOU_ELBOW + 2;
        f->step = 1; /* He is half up already */
        f->ticks = 0;
        f->timer = 12;
        return;
    }
    stand();
}

/* === Parry and roll === */

static void update_parry(void) {
    Fighter *f = &hero.f;
    f->timer++;
    if (f->landed) { /* It worked: he can do whatever he likes at once */
        f->frame = LOU_PARRY + 1;
        if (f->timer > 4 && begin_move())
            return;
        if (f->timer > 20)
            stand();
        return;
    }
    f->frame = (u8)(LOU_PARRY + (f->timer <= 2 ? 0 : f->timer <= PARRY_OPEN ? 1 : 2));
    if (f->timer > PARRY_OPEN + PARRY_SHUT)
        stand();
}

static void update_roll(void) {
    Fighter *f = &hero.f;
    f->x += f->vx;
    f->y += f->vy;
    if (FighterAnimate(f, LOU_ROLL, LOU_ROLL_COUNT, ROLL_TICKS)) {
        stand();
        begin_move();
    }
}

/* === Trouble === */

u8 HeroHit(Fighter *from, const Attack *a) {
    Fighter *f = &hero.f;
    u8 s = f->state;
    if (s == ST_FALL || s == ST_LIE || s == ST_RISE || s == ST_WIN || f->life <= 0)
        return HERO_MISSED;
    if (s == ST_PARRY && (f->timer <= PARRY_OPEN || f->landed) && !(a->flags & ATK_DANGER)) {
        f->left = from->x < f->x;
        f->timer = 0;
        f->landed = 1;
        f->safe = 24;
        fixed x = f->x + Ahead(f, FIX(28));
        EffectHit(x, f->y, FIX(74), SPARK_PARRY);
        WorldFlash(x, f->y - FIX(70), 12, 24, 31);
        NGSfxPlayPriority(NGSFX_PARRY, NG_PAN_CENTER, NG_SFX_PRIORITY_MAX);
        GameFreeze(12);
        WorldShake(2, 8);
        HudShout("PARRY!");
        HudAddScore(200);
        return HERO_PARRIED;
    }
    if (f->safe || s == ST_THROW || (s == ST_ROLL && f->step < ROLL_SAFE))
        return HERO_MISSED;
    if (s == ST_HOLD) {
        /* Whom he holds is a good shield */
        if ((from->x < f->x) == f->left)
            return HERO_MISSED;
        GrappleBreak();
    }

    u8 damage = a->damage;
    if (game.difficulty == 0)
        damage = (u8)((damage * 3) >> 2);
    f->life = (s16)(f->life - damage);
    FighterFlash(f);
    hero.combo = 0;
    HudBreakCombo();
    fixed height = FIX((s16)NGClamp((a->reach.low + a->reach.high) >> 1, 16, 84));
    u8 right = from->x < f->x;
    EffectHit(f->x, f->y, f->h + height, (a->flags & ATK_HEAVY) ? SPARK_HEAVY : SPARK_LIGHT);
    NGSfxPlayPan(a->hit_sound, WorldPan(f->x));
    GameFreeze((a->flags & ATK_HEAVY) ? 7 : 3);
    if (a->flags & ATK_HEAVY)
        WorldShake(3, 12);
    f->left = !right;
    if (f->life <= 0) {
        f->life = 0;
        game.slow = 50;
        NGSfxPlayPriority(NGSFX_SCREAM, NG_PAN_CENTER, NG_SFX_PRIORITY_MAX);
    } else {
        NGSfxPlayPriority(NGSFX_UGH, NG_PAN_CENTER, NG_SFX_PRIORITY_NORMAL);
    }
    if (a->effect != HIT_STAGGER || f->life <= 0 || f->h > 0) {
        fixed speed = a->effect == HIT_FAR ? FIX(4) : FIX(2.2);
        fixed h = f->h;
        FighterLaunch(f, right ? speed : -speed, FIX(4));
        f->h = h;
        return HERO_HIT;
    }
    FighterSetState(f, ST_HURT);
    f->vx = right ? FIX(2) : FIX(-2);
    return HERO_HIT;
}

static void update_trouble(void) {
    Fighter *f = &hero.f;
    switch (f->state) {
        case ST_HURT:
            f->x += f->vx;
            f->vx = (f->vx * 3) >> 2;
            f->frame = (u8)(LOU_HURT + (f->timer > 6));
            if (++f->timer > 15)
                stand();
            break;
        case ST_FALL:
            f->frame = (u8)(LOU_FALL + (f->vh < FIX(1)));
            if (FighterUpdateFall(f)) {
                f->h = 0;
                FighterSetState(f, ST_LIE);
                f->frame = LOU_FLAT;
            }
            break;
        case ST_LIE:
            /* Whoever hammers the buttons is up again sooner */
            f->timer++;
            if (hero.controlled && NGInputPressedAny(NG_PLAYER_1, NG_BTN_A | NG_BTN_B | NG_BTN_C))
                f->timer = (u16)(f->timer + 8);
            if (f->timer > 44 && f->life > 0) {
                FighterSetState(f, ST_RISE);
                f->frame = LOU_RISE;
            }
            break;
        default: /* Rising */
            if (f->timer) {
                f->timer--;
                break;
            }
            if (FighterAnimate(f, LOU_RISE, LOU_RISE_COUNT, 6)) {
                stand();
                f->safe = (u8)NG_MAX(f->safe, 40);
            }
            break;
    }
}

/* === All of it === */

static void update_grab(void) {
    Fighter *f = &hero.f;
    if (f->timer == 0)
        NGSfxPlayPan(NGSFX_WHOOSH, WorldPan(f->x));
    f->timer++;
    if (f->timer < 9)
        f->x += Ahead(f, FIX(2));
    f->frame = (u8)(LOU_GRAB + (f->timer > 4));
    if (f->timer > 3 && f->timer < 13) {
        /* As far as his hands go. If they are not close enough, he steps up to them */
        Foe *foe = FoesFind(f, 0, 66, 18, FIND_STANDING);
        if (foe && distance_to(foe) > foe->f.body->half_width + 33) {
            follow(foe, 40, 5);
        } else if (foe) {
            GrappleBegin(foe);
            return;
        }
    }
    if (f->timer > 22)
        stand();
}

void HeroUpdate(void) {
    Fighter *f = &hero.f;
    if (f->state == ST_GONE)
        return;
    if (f->safe)
        f->safe--;
    switch (f->state) {
        case ST_STAND:
        case ST_WALK:
            update_walk();
            break;
        case ST_ATTACK:
            update_strike();
            break;
        case ST_JUMP:
        case ST_AIR_ATTACK:
            update_jump();
            break;
        case ST_PARRY:
            update_parry();
            break;
        case ST_ROLL:
            update_roll();
            break;
        case ST_GRAB:
            update_grab();
            break;
        case ST_HOLD:
        case ST_THROW:
            GrappleUpdate();
            break;
        case ST_WIN:
            if (f->timer < 200)
                f->timer++;
            f->h = f->h > FIX(5) ? f->h - FIX(5) : 0;
            /* In front of whom he has beaten */
            if (boss && f->y <= boss->f.y)
                f->y += FIX_ONE;
            f->in_front = 1;
            f->frame = (u8)(LOU_WIN + (f->timer > 70 ? 2 : (f->timer >> 3) & 1));
            break;
        default:
            update_trouble();
            break;
    }
    s16 x = FighterX(f), y = FighterY(f);
    if (x < WorldLeft() + 28)
        f->x = FIX(WorldLeft() + 28);
    else if (x > WorldRight() - 28)
        f->x = FIX(WorldRight() - 28);
    if (y < walk_top)
        f->y = FIX(walk_top);
    else if (y > WALK_BOTTOM)
        f->y = FIX(WALK_BOTTOM);
    f->visible = !(f->safe > 40 && (game.frame & 2)); /* He is back, and nothing can hit him */
    FighterDraw(f);
    if (hero.victim) /* They follow his hands from picture to picture */
        GrapplePlaceVictim();
}
