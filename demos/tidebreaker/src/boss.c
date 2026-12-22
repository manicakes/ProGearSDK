/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* The Leviathan. The head flies where its state wants it. The body is a chain that is
 * pulled along, one of 16 pictures per piece. All of it shares one palette, and dynamic
 * lights work out its colors: shots, fire and lightning shine on it. */

#include "boss.h"
#include "boss_light.h"
#include "effects.h"
#include "foes.h"
#include "hero.h"
#include "game_hud.h"
#include "world.h"

#define PIECES      8  /* The last one is the tail */
#define PIECE_SPACE 32 /* Pixels from one to the next */
#define UNDER_WATER (VIEW_BOTTOM + 70)
#define WATER_Y     (ROOF_Y + 14)

#define HEAD_X 60 /* The point that moves, in the 128x112 frames */
#define HEAD_Y 54

typedef enum {
    BOSS_AWAY,
    BOSS_RISE,   /* Out of the sea, with a roar */
    BOSS_HOVER,  /* A pause */
    BOSS_SPIT,   /* Fans of fire balls */
    BOSS_BREATH, /* A sweeping flame */
    BOSS_DIVE,   /* Back into the sea */
    BOSS_LEAP,   /* In an arc from one side to the other, and it rains fire */
    BOSS_LURK,   /* Waits outside the picture */
    BOSS_RUSH,   /* Along the roof */
    BOSS_DYING,
    BOSS_DEAD,
} BossState;

typedef struct {
    NGActorHandle actor;
    s16 x, y; /* 12.4 */
    u8 picture;
} Piece;

static NGActorHandle head;
static Piece pieces[PIECES];
static fixed head_x, head_y, speed_x, speed_y;
static u8 state, step, jaw, pitch, faces_right, in_front;
static u16 frames;
static u16 life, max_life;
static s8 side; /* Where it stands: -1 left, 1 right */
static u8 leaps;
static u8 flash;
static u8 shown;

static u8 is_angry(void) {
    return life < (max_life >> 1);
}

/* Its body can move in every second frame when it stands */
static u8 is_fast(void) {
    return state == BOSS_LEAP || state == BOSS_RUSH || state == BOSS_RISE || state == BOSS_DIVE;
}

/* === Fire === */

typedef struct {
    NGActorHandle actor;
    fixed x, y, vx, vy;
    u8 age;
} Flame;

#define FLAMES     9
#define FLAME_LIFE 44

static NGPool flames;

static void mouth(fixed *x, fixed *y) {
    static const s8 down[3] = {-10, 6, 20};
    *x = head_x + (faces_right ? FIX(34) : FIX(-34));
    *y = head_y + FIX(down[pitch]);
}

static void breathe(angle_t angle) {
    Flame *f = NGPoolSpawn(&flames);
    if (!f)
        return;
    mouth(&f->x, &f->y);
    f->vx = FIX_MUL(NGCos(angle), FIX(5.4));
    f->vy = FIX_MUL(NGSin(angle), FIX(5.4));
    f->age = 0;
    NGActorSetFrame(f->actor, 0);
    NGActorSetPos(f->actor, f->x, f->y);
}

static void update_flames(void) {
    NG_POOL_FOREACH(Flame, f, &flames) {
        f->x += f->vx;
        f->y += f->vy;
        if (++f->age >= FLAME_LIFE || f->y > FIX(ROOF_Y + 20)) {
            if (f->y > FIX(ROOF_Y - 10))
                EffectSparks(f->x, f->y, 2, SPARK_FIRE);
            NGPoolRetire(&flames, f);
            continue;
        }
        if (!(f->age & 7))
            NGActorSetFrame(f->actor, (u16)(f->age >> 3));
        NGActorSetPos(f->actor, f->x, f->y);
        if (IsNear(f->x, f->y, hero.x, hero.y - FIX(26), 22, 30))
            HeroHurt(1, f->x);
    }
}

/* === Light === */

static NGDynLightWorld lights;

enum { LIGHT_HIT, LIGHT_FIRE, LIGHT_BOLT };

static u8 hit_light;

static void update_light(void) {
    static const u8 ambient[SKY_COUNT][3] = {
        [SKY_SUNSET] = {25, 20, 21},
        [SKY_DUSK] = {19, 16, 23},
        [SKY_STORM] = {15, 17, 23},
        [SKY_DAWN] = {24, 24, 26},
    };
    const u8 *a = ambient[WorldGetSky() % SKY_COUNT];
    u8 red = 0;
    if (is_angry())
        red = (u8)((NGSin((angle_t)(game.frame * 6)) + FIX_ONE) >> 14);
    NGDynLightSetAmbient(&lights, (u8)NG_MIN(a[0] + red, 31), a[1], a[2]);

    if (hit_light) {
        hit_light = (u8)(hit_light - 7);
        lights.lights[LIGHT_HIT].r = hit_light;
        lights.lights[LIGHT_HIT].g = hit_light;
        lights.lights[LIGHT_HIT].b = (u8)(hit_light >> 1);
        NGDynLightSetEnabled(&lights, LIGHT_HIT, hit_light != 0);
    }

    s16 x = FIX_INT(head_x), y = FIX_INT(head_y);
    NGColor *colors = NGPalQueueAlloc(NGPAL_BOSS);
    if (!colors)
        return;
    if (flash) {
        flash--;
        for (u8 i = 1; i < 16; i++)
            colors[i] = NG_RGB(31, 29, 24);
        colors[0] = NG_COLOR_REFERENCE;
        return;
    }
    NGDynLightComputePaletteFlipped(&lights, &boss_material, x, y, faces_right, 0, colors);
    /* The eyes glow by themselves */
    colors[14] = NGPal_boss[14];
    colors[15] = (game.frame & 8) ? NGPal_boss[15] : NG_RGB(31, 26, 14);
}

static void shine(u8 light, fixed x, fixed y, u8 r, u8 g, u8 b) {
    NGDynLightSetPoint(&lights, light, FIX_INT(x), FIX_INT(y), 40, r, g, b, 170);
}

/* === Body === */

static void show_piece(const Piece *p) {
    s16 y = (s16)(p->y >> 4);
    u8 visible = shown && y < VIEW_BOTTOM + 30 && y > -30;
    NGActorSetVisible(p->actor, visible);
    if (visible) {
        NGActorSetPos(p->actor, (fixed)p->x << 12, (fixed)p->y << 12);
        NGActorSetFrame(p->actor, p->picture);
    }
}

/* NGAtan2() is exact, but this is enough for eight pieces in every frame: the angle is
 * the ratio of both sides in the first eighth of the circle, a bit more in the middle */
static angle_t direction(s16 x, s16 y) {
    static const u8 bent[17] = {0, 3, 5, 8, 10, 12, 15, 17, 19, 21, 23, 25, 26, 28, 29, 31, 32};
    u16 a = (u16)(x < 0 ? -x : x), b = (u16)(y < 0 ? -y : y);
    u16 low = a < b ? a : b, high = a < b ? b : a;
    if (high == 0)
        return 0;
    u16 ratio, rest;
    NG_DIVU16((u32)low << 4, high, ratio, rest);
    (void)rest;
    u8 angle = bent[ratio];
    if (a < b)
        angle = (u8)(64 - angle);
    if (x < 0)
        angle = (u8)(128 - angle);
    return (angle_t)(y < 0 ? -angle : angle);
}

static void update_body(void) {
    /* The neck begins behind the head, and turns with it */
    static const s8 joint[3][2] = {{27, 13}, {30, 2}, {28, -9}};
    s16 x = (s16)((head_x >> 12) + (faces_right ? -joint[pitch][0] : joint[pitch][0]) * 16);
    s16 y = (s16)((head_y >> 12) + joint[pitch][1] * 16);
    /* Its weight pulls it down, and it winds */
    s16 weight = (state == BOSS_LEAP || state == BOSS_RUSH) ? 4 : 40;
    angle_t wave = (angle_t)(game.frame * 3);
    s16 space = 8;

    for (u8 i = 0; i < PIECES; i++) {
        Piece *p = &pieces[i];
        s16 dx = (s16)(p->x - x + (NGSin(wave) >> 12));
        s16 dy = (s16)(p->y - y + weight);
        wave = (angle_t)(wave + 37);
        if (y > (VIEW_BOTTOM + 30) * 16 && dy > 0) {
            /* Nobody sees how it hangs under water */
            y = (s16)(y + space * 16);
            p->x = x;
            p->y = y;
            space = PIECE_SPACE;
            continue;
        }
        angle_t angle = direction(dx, dy);
        x = (s16)(x + (NGMuls16((s16)(NGCos(angle) >> 8), space) >> 4));
        y = (s16)(y + (NGMuls16((s16)(NGSin(angle) >> 8), space) >> 4));
        space = PIECE_SPACE;
        p->x = x;
        p->y = y;
        /* The pictures turn the other way round, in steps of 22.5 degrees */
        p->picture = (u8)(((u8)(8 - angle) >> 4) & 15);
    }
}

static void place_body(s16 x, s16 y) {
    for (u8 i = 0; i < PIECES; i++) {
        pieces[i].x = (s16)(x << 4);
        pieces[i].y = (s16)((y + i * PIECE_SPACE) << 4);
        pieces[i].picture = 0;
    }
}

/* === Head === */

static void show_head(void) {
    u8 front = in_front;
    NGActorSetLayer(head, front ? NG_GRAPHIC_LAYER_ENTITY : NG_GRAPHIC_LAYER_BACKGROUND);
    NGActorSetZ(head, front ? Z_BOSS_HEAD : Z_BOSS_NECK);
    NGActorSetVisible(head, shown && head_y < FIX(VIEW_BOTTOM + 60));
    NGActorSetHFlip(head, faces_right);
    NGActorSetFrame(head, (u16)(pitch * 3 + jaw));
    NGActorSetPos(head, head_x, head_y);
}

static void look_at_hero(void) {
    s16 dx = (s16)(FIX_INT(hero.x) - FIX_INT(head_x));
    if (dx > 30)
        faces_right = 1;
    else if (dx < -30)
        faces_right = 0;
    s16 dy = (s16)(FIX_INT(hero.y) - 26 - FIX_INT(head_y));
    if (dx < 0)
        dx = (s16)-dx;
    pitch = (dy * 2 > dx) ? 2 : (dy * 4 > -dx) ? 1 : 0;
}

/* Fly to a point, softly */
static void steer(fixed x, fixed y, u8 softness) {
    speed_x += ((x - head_x) >> softness) - (speed_x >> 3);
    speed_y += ((y - head_y) >> softness) - (speed_y >> 3);
    head_x += speed_x;
    head_y += speed_y;
}

static void hover(void) {
    fixed x = FIX(ARENA_X + side * 130) + NGSin((angle_t)(game.frame * 2)) * 18;
    fixed y = FIX(112) + NGSin((angle_t)(game.frame * 3 + 40)) * 12;
    steer(x, y, 7);
}

/* === States === */

static void set_state(u8 next) {
    state = next;
    frames = 0;
    step = 0;
}

static void splash_here(void) {
    EffectSplash(head_x, NG_GRAPHIC_SCALE_ONE);
    EffectSplash(head_x + FIX(26), NG_GRAPHIC_SCALE_ONE);
    NGSfxPlayPriority(NGSFX_SPLASH, NG_PAN_CENTER, NG_SFX_PRIORITY_HIGH);
    WorldShake(4, 14);
}

static void begin_rise(s8 at) {
    side = at;
    head_x = FIX(ARENA_X + side * 130);
    head_y = FIX(UNDER_WATER);
    speed_x = 0;
    speed_y = FIX(-9);
    in_front = 0;
    place_body(FIX_INT(head_x), UNDER_WATER + 20);
    set_state(BOSS_RISE);
}

static void begin_leap(void) {
    /* From the side where it is not */
    side = (s8)-side;
    head_x = FIX(ARENA_X + side * 250);
    head_y = FIX(UNDER_WATER);
    speed_x = FIX(side * -5);
    speed_y = FIX(-14);
    faces_right = side < 0;
    in_front = 0;
    place_body(FIX_INT(head_x), UNDER_WATER + 20);
    set_state(BOSS_LEAP);
}

static void roar(void) {
    jaw = 2;
    WorldShake(6, 50);
    NGSfxPlayPriority(NGSFX_ROAR, NG_PAN_CENTER, NG_SFX_PRIORITY_MAX);
}

static void spit(u8 count) {
    fixed x, y;
    mouth(&x, &y);
    angle_t aim = FoesAim(x, y);
    aim = (angle_t)(aim - (count - 1) * 7);
    while (count--) {
        FoesShoot(x, y, aim, FIX(2.6));
        aim = (angle_t)(aim + 14);
    }
    shine(LIGHT_HIT, x, y, 31, 22, 8);
    hit_light = 28;
    NGSfxPlay(NGSFX_BLAST);
}

/* What it does after a pause, in turn */
static void choose_attack(void) {
    static const u8 plan[] = {BOSS_SPIT, BOSS_BREATH, BOSS_DIVE, BOSS_SPIT,
                              BOSS_LURK, BOSS_BREATH, BOSS_DIVE, BOSS_LURK};
    static u8 next;
    set_state(plan[next]);
    if (++next >= sizeof(plan))
        next = 0;
}

static void update_rise(void) {
    if (frames == 8)
        splash_here();
    if (frames < 50)
        jaw = 0;
    hover();
    look_at_hero();
    if (head_y < FIX(200))
        in_front = 1;
    if (frames == 50)
        roar();
    if (frames == 100)
        jaw = 0;
    if (frames > 120)
        set_state(BOSS_HOVER);
}

static void update_spit(void) {
    hover();
    look_at_hero();
    u8 every = is_angry() ? 34 : 46;
    u8 t = (u8)(frames % every);
    jaw = (t > every - 14) ? 1 : (t < 8 && frames > every) ? 2 : 0;
    if (t == 0) {
        jaw = 2;
        spit(is_angry() ? 4 : 3);
        speed_x -= faces_right ? FIX(2) : FIX(-2);
    }
    if (frames > every * 4)
        set_state(BOSS_HOVER);
}

#define BREATH_START 50
#define BREATH_END   140

static void update_breath(void) {
    hover();
    fixed x, y;
    mouth(&x, &y);
    if (frames < BREATH_START) {
        look_at_hero();
        pitch = 2;
        jaw = (frames > 30) ? 2 : 1;
        if (frames & 1)
            EffectGather(x, y, SPARK_FIRE);
        return;
    }
    if (frames == BREATH_START)
        NGSfxPlayPriority(NGSFX_BEAM, NG_PAN_CENTER, NG_SFX_PRIORITY_MAX);
    if (frames < BREATH_END) {
        /* From below itself to the far side */
        jaw = 2;
        s16 sweep = (s16)(100 - ((frames - BREATH_START) * 80) / (BREATH_END - BREATH_START));
        angle_t angle = (angle_t)(faces_right ? sweep - 32 : 160 - sweep);
        if (frames % 5 == 0)
            breathe(angle);
        shine(LIGHT_FIRE, x, y, 31, 16, 4);
        return;
    }
    NGDynLightSetEnabled(&lights, LIGHT_FIRE, 0);
    set_state(BOSS_HOVER);
}

static void update_dive(void) {
    if (frames < 16) {
        speed_y -= FIX(0.25);
        jaw = 1;
    } else {
        speed_y += FIX(0.75);
        in_front = 0;
        pitch = 2;
        jaw = 0;
    }
    speed_x -= speed_x >> 4;
    head_x += speed_x;
    head_y += speed_y;
    if (!step && head_y > FIX(WATER_Y)) {
        step = 1;
        splash_here();
    }
    if (head_y > FIX(UNDER_WATER))
        head_y = FIX(UNDER_WATER);
    if (frames > 90) {
        leaps = is_angry() ? 3 : 2;
        begin_leap();
    }
}

static void update_leap(void) {
    head_x += speed_x;
    head_y += speed_y;
    speed_y += FIX(0.31);
    pitch = (speed_y < FIX(-4)) ? 0 : (speed_y < FIX(4)) ? 1 : 2;
    jaw = (speed_y > FIX(-6) && speed_y < FIX(5)) ? 2 : 0;
    if (step == 0 && head_y < FIX(WATER_Y)) {
        step = 1;
        splash_here();
        NGSfxPlay(NGSFX_ROAR);
    }
    if (step == 1 && speed_y > FIX(-5) && speed_y < FIX(6) && frames % (is_angry() ? 7 : 10) == 0)
        FoesShoot(head_x, head_y + FIX(24), 64, FIX(1.7));
    if (step == 1 && speed_y > 0 && head_y > FIX(WATER_Y)) {
        step = 2;
        splash_here();
    }
    /* Until the body is in the water too */
    if (head_y > FIX(UNDER_WATER + 200)) {
        if (--leaps)
            begin_leap();
        else
            begin_rise((s8)-side);
    }
}

static void update_lurk(void) {
    /* Away to its side, then an alarm on the side from which it comes */
    if (frames < 50) {
        steer(FIX(ARENA_X + side * 330), FIX(ROOF_Y - 40), 7);
        jaw = 0;
        return;
    }
    head_x = FIX(ARENA_X + side * 330);
    head_y = FIX(ROOF_Y - 34);
    faces_right = side < 0;
    pitch = 1;
    if (frames == 50) {
        HudShowText("DANGER!", 50);
        NGSfxPlayPriority(NGSFX_ALARM, NG_PAN_CENTER, NG_SFX_PRIORITY_MAX);
    }
    if (frames > 105) {
        set_state(BOSS_RUSH);
        NGSfxPlayPriority(NGSFX_ROAR, NG_PAN_CENTER, NG_SFX_PRIORITY_MAX);
        WorldShake(4, 60);
    }
}

static void update_rush(void) {
    jaw = 2;
    in_front = 1;
    speed_x = FIX(side * (is_angry() ? -9 : -8));
    speed_y = 0;
    head_x += speed_x;
    head_y = FIX(ROOF_Y - 34) + NGSin((angle_t)(frames * 10)) * 4;
    if ((frames & 3) == 0)
        EffectSparks(head_x - (speed_x << 2), FIX(ROOF_Y - 4), 2, SPARK_FIRE);
    if (frames > 85)
        begin_rise((s8)-side);
}

#define DYING_FRAMES 230

static void update_dying(void) {
    jaw = 2;
    pitch = (frames & 16) ? 2 : 1;
    if (frames % 11 == 0) {
        /* From the tail to the head */
        u8 i = (u8)(PIECES - 1 - (frames / 22) % PIECES);
        fixed x = (fixed)pieces[i].x << 12, y = (fixed)pieces[i].y << 12;
        if (y > FIX(VIEW_BOTTOM - 40)) {
            x = head_x + FIX(RandomBetween(-40, 40));
            y = head_y + FIX(RandomBetween(-30, 30));
        }
        EffectExplosion(x, y, NG_GRAPHIC_SCALE_ONE);
        EffectSparks(x, y, 5, SPARK_FIRE);
        NGSfxPlay(NGSFX_BOOM);
        shine(LIGHT_HIT, x, y, 31, 22, 8);
        hit_light = 28;
        WorldShake(4, 10);
    }
    if (frames < 150) {
        steer(FIX(ARENA_X + side * 110), FIX(130), 8);
        head_x += FIX(RandomBetween(-1, 1));
        return;
    }
    if (frames == 150) {
        WorldFlash(31, 31, 31, 30);
        WorldShake(8, 60);
        EffectRing(head_x, head_y);
        EffectExplosion(head_x, head_y, NG_GRAPHIC_SCALE_ONE);
        NGSfxPlayPriority(NGSFX_BIG_BOOM, NG_PAN_CENTER, NG_SFX_PRIORITY_MAX);
        speed_x = 0;
        speed_y = FIX(-2);
        in_front = 0;
    }
    speed_y += FIX(0.14);
    head_y += speed_y;
    if (!step && head_y > FIX(WATER_Y)) {
        step = 1;
        splash_here();
    }
    if (frames > DYING_FRAMES + 60) {
        shown = 0;
        set_state(BOSS_DEAD);
    }
}

/* === Hits === */

u8 BossIsHere(void) {
    return state != BOSS_AWAY && state < BOSS_DYING;
}

u8 BossIsDead(void) {
    return state == BOSS_DEAD;
}

u16 BossGetLife(void) {
    return life;
}

u16 BossGetMaxLife(void) {
    return max_life;
}

void BossDamage(u8 damage) {
    if (!BossIsHere())
        return;
    if (damage > 1)
        flash = 1;
    HudAddHit();
    u8 was_angry = is_angry();
    if (life <= damage) {
        life = 0;
        set_state(BOSS_DYING);
        NGDynLightSetEnabled(&lights, LIGHT_FIRE, 0);
        NGPoolRetireAll(&flames);
        FoesDestroyAll();
        HudAddScore(20000);
        game.freeze = 20;
        WorldFlash(31, 31, 31, 10);
        NGMusicFadeOut(120);
        roar();
        return;
    }
    life = (u16)(life - damage);
    if (!was_angry && is_angry()) {
        roar();
        HudShowText("IT IS ANGRY!", 80);
        WorldLightning(RandomBetween(30, 230));
        FoesDropPickup(FIX(ARENA_X), FIX(WorldTop() + 20));
        FoesDropCrate(FIX(ARENA_X - 60), FIX(WorldTop() - 10));
    }
}

void BossBlast(fixed x, fixed y) {
    if (BossIsHere() && IsNear(x, y, head_x, head_y, 90, 80))
        BossDamage(18);
}

/* The neck is armoured. Shots leave a scratch and bounce off */
static u8 hits_neck(const Shot *s) {
    s16 x = (s16)(s->x >> 12), y = (s16)(s->y >> 12); /* Sixteenths, like the pieces */
    const Piece *p = pieces;
    for (u8 i = PIECES; i > 0; i--, p++) {
        s16 dx = (s16)(p->x - x), dy = (s16)(p->y - y);
        if (dx < 14 * 16 && dx > -14 * 16 && dy < 18 * 16 && dy > -18 * 16)
            return 1;
    }
    return 0;
}

static void hit_head(NGPool *pool, Shot *s) {
    shine(LIGHT_HIT, s->x, s->y, 24, 28, 31);
    hit_light = 28;
    u8 damage = s->damage;
    /* The open mouth is its weak point */
    if (jaw == 2)
        damage = (u8)(damage + (damage >> 1));
    HudAddScore(10);
    NGSfxPlayPriority(NGSFX_CLANG, NG_PAN_CENTER, NG_SFX_PRIORITY_LOW);
    if (s->charged) {
        s->damage = 0;
        game.freeze = 4;
    }
    HeroShotHit(pool, s);
    BossDamage(damage);
}

static void test_hits(NGPool *pool) {
    NG_POOL_FOREACH(Shot, s, pool) {
        /* The charged shot goes through, but it counts once */
        if (!s->damage)
            continue;
        if (IsNear(s->x, s->y, head_x, head_y, 64, 50) &&
            NGActorOverlap(s->actor, NG_BOX_HIT, head, NG_BOX_HURT, 0)) {
            hit_head(pool, s);
        } else if (!s->charged && hits_neck(s)) {
            NGSfxPlayPriority(NGSFX_CLANG, NG_PAN_CENTER, NG_SFX_PRIORITY_LOW);
            HeroShotHit(pool, s);
            BossDamage(1);
        }
        if (!BossIsHere())
            return;
    }
}

static void test_touch(void) {
    if (in_front && IsNear(head_x, head_y, hero.x, hero.y - FIX(26), 74, 70) &&
        NGActorOverlap(head, NG_BOX_HIT, hero.actor, NG_BOX_HURT, 0))
        HeroHurt(state == BOSS_RUSH ? 2 : 1, head_x);
}

/* === All of it === */

void BossEmerge(void) {
    static const u16 lives[3] = {220, 300, 380};
    max_life = lives[game.difficulty % 3];
    life = max_life;
    shown = 1;
    begin_rise(1);
}

void BossReset(void) {
    shown = 0;
    state = BOSS_AWAY;
    life = max_life = 1;
    jaw = 0;
    pitch = 1;
    flash = 0;
    hit_light = 0;
    head_x = FIX(ARENA_X);
    head_y = FIX(UNDER_WATER);
    NGPoolRetireAll(&flames);
    place_body(ARENA_X, UNDER_WATER);
    show_head();
    for (u8 i = 0; i < PIECES; i++)
        show_piece(&pieces[i]);
}

void BossInit(void) {
    head = NGActorCreate(&NGVisualAsset_boss_head);
    NGActorSetAnchorPixels(head, HEAD_X, HEAD_Y);
    NGActorAddToScene(head, 0, 0, Z_BOSS_HEAD);
    for (u8 i = 0; i < PIECES; i++) {
        NGActorHandle a =
            NGActorCreate(i == PIECES - 1 ? &NGVisualAsset_boss_tail : &NGVisualAsset_boss_body);
        NGActorSetLayer(a, NG_GRAPHIC_LAYER_BACKGROUND);
        NGActorSetAnchor(a, NG_ANCHOR_CENTER);
        NGActorAddToScene(a, 0, 0, (u8)(Z_BOSS_NECK - 1 - i));
        pieces[i].actor = a;
    }
    NGPoolConfig config = {
        .arena = &ng_arena_state,
        .stride = sizeof(Flame),
        .capacity = FLAMES,
        .asset = &NGVisualAsset_flame,
        .z = Z_SMOKE,
        .anchor = NG_ANCHOR_CENTER,
    };
    NGPoolInit(&flames, &config);
    NGDynLightWorldInit(&lights, 20, 20, 24);
    BossReset();
}

void BossUpdate(void) {
    if (!shown)
        return;
    frames++;
    switch (state) {
        case BOSS_RISE:
            update_rise();
            break;
        case BOSS_HOVER:
            hover();
            look_at_hero();
            jaw = 0;
            if (frames > (is_angry() ? 25 : 50))
                choose_attack();
            break;
        case BOSS_SPIT:
            update_spit();
            break;
        case BOSS_BREATH:
            update_breath();
            break;
        case BOSS_DIVE:
            update_dive();
            break;
        case BOSS_LEAP:
            update_leap();
            break;
        case BOSS_LURK:
            update_lurk();
            break;
        case BOSS_RUSH:
            update_rush();
            break;
        case BOSS_DYING:
            update_dying();
            break;
        default:
            break;
    }
    show_head();
    /* While it is slow, the body moves in every other frame and half of it is drawn then */
    u8 fast = is_fast(), odd = game.frame & 1;
    if (fast || !odd)
        update_body();
    for (u8 i = 0; i < PIECES; i++) {
        if (fast || (i >= PIECES / 2) == odd)
            show_piece(&pieces[i]);
    }
    update_flames();
    /* A shot moves 9 pixels per frame, so it does not miss anything in two */
    if (odd && BossIsHere()) {
        test_hits(&hero_shots);
        test_hits(&hero_blasts);
        test_touch();
    }
    /* The scarf moves in the frames with odd numbers, and light changes in half of those */
    if (odd && (game.frame & 2))
        update_light();
}
