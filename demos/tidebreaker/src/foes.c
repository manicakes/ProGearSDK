/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* Drones, their shots, crates with physics, pickups, and the player's special attack. */

#include "foes.h"
#include "boss.h"
#include "effects.h"
#include "game_hud.h"
#include "world.h"

/* === Drones === */

#define DRONES 5

typedef struct {
    NGActorHandle actor;
    fixed x, y, vx, vy;
    s16 home_x, home_y; /* On the screen at 100% */
    u16 frames;
    u8 kind, hp, phase, flash, attack;
    s8 side;
} Drone;

static NGPool drones, shots, pickups;
static u8 white_palette;

typedef struct {
    NGActorHandle actor;
    fixed x, y, vx, vy;
} EnemyShot;

typedef struct {
    NGActorHandle actor;
    fixed x, y, vy;
    u16 life;
} Pickup;

void FoesSpawnDrone(DroneKind kind, s8 side, s16 y) {
    Drone *d = NGPoolSpawn(&drones);
    if (!d)
        return;
    d->kind = (u8)kind;
    d->side = side;
    d->x = FIX(side < 0 ? WorldLeft() - 30 : WorldRight() + 30);
    d->y = FIX(WorldTop() + y);
    d->vx = d->vy = 0;
    d->home_x = (s16)(side < 0 ? RandomBetween(40, 110) : RandomBetween(210, 280));
    d->home_y = y;
    d->frames = 0;
    d->attack = 0;
    d->hp = (kind == DRONE_BOMBER) ? 8 : 5;
    d->phase = (u8)Random();
    d->flash = 0;
    NGActorSetPalette(d->actor, NGPAL_DRONE);
    NGActorSetPos(d->actor, d->x, d->y);
}

static void kill_drone(Drone *d) {
    EffectExplosion(d->x, d->y, 200);
    EffectSparks(d->x, d->y, 6, SPARK_FIRE);
    NGSfxPlay(NGSFX_BOOM);
    WorldShake(2, 6);
    HudAddScore(d->kind == DRONE_BOMBER ? 500 : 300);
    HeroAddEnergy(6);
    if (d->kind == DRONE_BOMBER && !d->attack)
        FoesDropCrate(d->x, d->y + FIX(20));
    else if ((Random() & 3) == 0)
        FoesDropPickup(d->x, d->y);
    NGPoolRetire(&drones, d);
}

static void hit_drone(Drone *d, u8 damage) {
    HudAddHit();
    if (d->hp <= damage) {
        kill_drone(d);
        return;
    }
    d->hp = (u8)(d->hp - damage);
    d->flash = 3;
    NGActorSetPalette(d->actor, white_palette);
    NGSfxPlayPriority(NGSFX_CLANG, NG_PAN_CENTER, NG_SFX_PRIORITY_LOW);
}

/* Fly smoothly to a point */
static void steer(Drone *d, fixed x, fixed y) {
    d->vx += ((x - d->x) >> 9) - (d->vx >> 4);
    d->vy += ((y - d->y) >> 9) - (d->vy >> 4);
}

u8 FoesFindDrone(fixed *x, fixed *y) {
    const Drone *d = NGPoolFirst(&drones);
    if (!d)
        return 0;
    *x = d->x;
    *y = d->y;
    return 1;
}

static void update_shooter(Drone *d) {
    steer(d, FIX(WorldLeft() + d->home_x), FIX(WorldTop() + d->home_y));
    u8 pause = (u8)(110 - game.difficulty * 25);
    if (d->frames > 70 && ++d->attack >= pause) {
        d->attack = 0;
        FoesShoot(d->x, d->y + FIX(8), FoesAim(d->x, d->y), FIX(1.9));
    }
    /* Not for ever */
    if (d->frames > 900)
        d->home_y = -60;
}

static void update_bomber(Drone *d) {
    d->vx = (d->side < 0) ? FIX(1.7) : FIX(-1.7);
    d->vy = NGSin((angle_t)(d->frames * 3 + d->phase)) >> 2;
    if (!d->attack && IsNear(d->x, 0, hero.x, 0, 14, 1)) {
        d->attack = 1;
        FoesDropCrate(d->x, d->y + FIX(20));
        d->vy = FIX(-2);
    }
}

static void update_diver(Drone *d) {
    if (d->attack == 0) {
        steer(d, FIX(WorldLeft() + d->home_x), FIX(WorldTop() + d->home_y));
        if (d->frames > 90) {
            d->attack = 1;
            angle_t a = FoesAim(d->x, d->y);
            d->vx = FIX_MUL(NGCos(a), FIX(4.2));
            d->vy = FIX_MUL(NGSin(a), FIX(4.2));
        }
        return;
    }
    if ((game.frame & 7) == 0)
        EffectSmoke(d->x, d->y);
    if (d->y > FIX(ROOF_Y - 14)) {
        FoesBlast(d->x, FIX(ROOF_Y - 14));
        NGPoolRetire(&drones, d);
    }
}

static void update_drones(void) {
    fixed far_left = FIX(WorldLeft() - 60), far_right = FIX(WorldRight() + 60);
    NG_POOL_FOREACH(Drone, d, &drones) {
        d->frames++;
        d->x += d->vx;
        d->y += d->vy;
        switch (d->kind) {
            case DRONE_SHOOTER:
                update_shooter(d);
                break;
            case DRONE_BOMBER:
                update_bomber(d);
                break;
            default:
                update_diver(d);
                break;
        }
        if (!NGActorIsValid(d->actor) || d->x < far_left || d->x > far_right ||
            d->y < FIX(WorldTop() - 40)) {
            NGPoolRetire(&drones, d);
            continue;
        }
        if (d->flash && --d->flash == 0)
            NGActorSetPalette(d->actor, NGPAL_DRONE);
        NGActorSetAnim(d->actor, d->vx < FIX(-0.7)  ? NG_ANIM_DRONE_LEFT
                                 : d->vx > FIX(0.7) ? NG_ANIM_DRONE_RIGHT
                                                    : NG_ANIM_DRONE_FRONT);
        fixed bob = NGSin((angle_t)(game.frame * 4 + d->phase)) << 1;
        NGActorSetPos(d->actor, d->x, d->y + bob);

        if (IsNear(d->x, d->y, hero.x, hero.y - FIX(HERO_HALF_H), 24, 32) && hero.life) {
            if (hero.dash)
                hit_drone(d, 5);
            else if (NGActorOverlap(d->actor, NG_BOX_HIT, hero.actor, NG_BOX_HURT, 0))
                HeroHurt(1, d->x);
        }
    }
}

/* === Their shots === */

angle_t FoesAim(fixed x, fixed y) {
    return NGAtan2(hero.y - FIX(26) - y, hero.x - x);
}

void FoesShoot(fixed x, fixed y, angle_t angle, fixed speed) {
    EnemyShot *s = NGPoolSpawn(&shots);
    if (!s)
        return;
    s->x = x;
    s->y = y;
    s->vx = FIX_MUL(NGCos(angle), speed);
    s->vy = FIX_MUL(NGSin(angle), speed);
    NGActorSetAnim(s->actor, NG_ANIM_SHOTS_ENEMY);
    NGActorSetPos(s->actor, x, y);
    NGSfxPlayPriority(NGSFX_TICK, NG_PAN_CENTER, NG_SFX_PRIORITY_LOW);
}

static void update_shots(void) {
    fixed left = FIX(WorldLeft() - 10), right = FIX(WorldRight() + 10);
    fixed top = FIX(WorldTop() - 10);
    fixed middle = hero.y - FIX(26);
    NG_POOL_FOREACH(EnemyShot, s, &shots) {
        s->x += s->vx;
        s->y += s->vy;
        if (s->x < left || s->x > right || s->y < top || s->y > FIX(VIEW_BOTTOM)) {
            NGPoolRetire(&shots, s);
            continue;
        }
        if (s->y > FIX(ROOF_Y - 50) && (game.frame & 1) &&
            (NGTilemapGetCollision(world_solid, s->x, s->y) & NG_TILE_SOLID)) {
            EffectSparks(s->x, s->y, 2, SPARK_FIRE);
            NGPoolRetire(&shots, s);
            continue;
        }
        NGActorSetPos(s->actor, s->x, s->y);
        if (IsNear(s->x, s->y, hero.x, middle, 13, 24) && !hero.safe) {
            HeroHurt(1, s->x);
            NGPoolRetire(&shots, s);
        }
    }
}

/* === Crates: bodies that fall, roll and explode === */

#define CRATES 4

typedef struct {
    NGActorHandle actor;
    NGBodyHandle body; /* NULL: free */
    u16 turned;        /* 8.8, in frames of the picture. 8 are a quarter turn */
    u8 hp;
    u8 fuse; /* Frames until it goes off with others */
} Crate;

static Crate crates[CRATES];
static NGPhysWorld physics;

void FoesDropCrate(fixed x, fixed y) {
    for (u8 i = 0; i < CRATES; i++) {
        Crate *c = &crates[i];
        if (c->body)
            continue;
        c->body = NGPhysBodyCreateAABB(&physics, x, y, FIX(14), FIX(14));
        if (!c->body)
            return;
        NGPhysBodySetRestitution(c->body, FIX(0.35));
        NGPhysBodySetMass(c->body, FIX(2));
        NGPhysBodySetVel(c->body, (fixed)(s16)(Random() & 0x7FFF) - 0x4000, FIX(0.5));
        c->turned = 0;
        c->hp = 6;
        c->fuse = 0;
        NGActorAttachBody(c->actor, c->body, 0, 0);
        NGActorSetVisible(c->actor, 1);
        return;
    }
}

static void remove_crate(Crate *c) {
    NGActorDetach(c->actor);
    NGActorSetVisible(c->actor, 0);
    NGPhysBodyDestroy(c->body);
    c->body = 0;
}

static void update_crates(void) {
    NGPhysWorldUpdate(&physics, 0, 0);
    for (u8 i = 0; i < CRATES; i++) {
        Crate *c = &crates[i];
        if (!c->body)
            continue;
        NGVec2 pos = NGPhysBodyGetPos(c->body), vel = NGPhysBodyGetVel(c->body);
        if (c->fuse && --c->fuse == 0) {
            remove_crate(c);
            FoesBlast(pos.x, pos.y);
            continue;
        }
        if (pos.y > FIX(ROOF_Y + 60)) {
            EffectSplash(pos.x, 160);
            remove_crate(c);
            continue;
        }
        /* It rolls as far as it moves, and comes to rest on a side */
        s16 turn = (s16)(vel.x >> 9);
        if (turn > 12 || turn < -12)
            c->turned = (u16)(c->turned + turn);
        else if (c->turned & 0x07FF)
            c->turned = (u16)(c->turned + ((c->turned & 0x0400) ? 64 : -64));
        if (!(c->turned & 0x07C0))
            c->turned &= 0xF800;
        NGActorSetFrame(c->actor, (c->turned >> 8) & 7);
        /* Friction of the roof */
        if (vel.y < FIX(0.6) && vel.y > FIX(-0.6))
            NGPhysBodySetVel(c->body, vel.x - (vel.x >> 5), vel.y);

        if (!IsNear(pos.x, pos.y, hero.x, hero.y - FIX(HERO_HALF_H), 26, 36))
            continue;
        if (hero.dash) {
            NGPhysBodySetVel(c->body, hero.left ? FIX(-7) : FIX(7), FIX(-2.6));
            NGSfxPlay(NGSFX_CLANG);
            HudAddHit();
        } else if (vel.y > FIX(3)) {
            HeroHurt(1, pos.x);
        }
    }
}

/* === Blasts === */

void FoesBlast(fixed x, fixed y) {
    EffectExplosion(x, y, NG_GRAPHIC_SCALE_ONE);
    EffectRing(x, y);
    EffectSparks(x, y, 8, SPARK_FIRE);
    WorldShake(5, 12);
    WorldFlash(9, 5, 0, 5);
    NGSfxPlayPriority(NGSFX_BIG_BOOM, NG_PAN_CENTER, NG_SFX_PRIORITY_HIGH);
    NG_POOL_FOREACH(Drone, d, &drones) {
        if (IsNear(d->x, d->y, x, y, 60, 60))
            hit_drone(d, 20);
    }
    for (u8 i = 0; i < CRATES; i++) {
        Crate *c = &crates[i];
        if (!c->body || c->fuse)
            continue;
        NGVec2 pos = NGPhysBodyGetPos(c->body);
        if (IsNear(pos.x, pos.y, x, y, 60, 60))
            c->fuse = 9;
    }
    if (IsNear(hero.x, hero.y - FIX(26), x, y, 34, 40))
        HeroHurt(1, x);
    BossBlast(x, y);
}

/* === The player's shots against drones and crates === */

static u8 shot_hits(NGPool *pool, Shot *s) {
    NG_POOL_FOREACH(Drone, d, &drones) {
        if (IsNear(s->x, s->y, d->x, d->y, 32, 26) &&
            NGActorOverlap(s->actor, NG_BOX_HIT, d->actor, NG_BOX_HURT, 0)) {
            if (s->charged && d->flash)
                continue;
            HeroShotHit(pool, s);
            hit_drone(d, s->damage);
            return 1;
        }
    }
    for (u8 i = 0; i < CRATES; i++) {
        Crate *c = &crates[i];
        if (!c->body || c->fuse)
            continue;
        NGVec2 pos = NGPhysBodyGetPos(c->body);
        if (!IsNear(s->x, s->y, pos.x, pos.y, 24, 20))
            continue;
        if (c->hp <= s->damage) {
            c->fuse = 1;
        } else {
            c->hp = (u8)(c->hp - s->damage);
            NGPhysBodySetVel(c->body, s->vx >> 2, FIX(-2));
            NGSfxPlayPriority(NGSFX_CLANG, NG_PAN_CENTER, NG_SFX_PRIORITY_LOW);
        }
        HudAddHit();
        HeroShotHit(pool, s);
        return 1;
    }
    return 0;
}

static void test_hits(NGPool *pool) {
    NG_POOL_FOREACH(Shot, s, pool) {
        shot_hits(pool, s);
    }
}

/* === Pickups === */

void FoesDropPickup(fixed x, fixed y) {
    Pickup *p = NGPoolSpawn(&pickups);
    if (!p)
        return;
    p->x = x;
    p->y = y;
    p->vy = FIX(-3);
    p->life = 600;
    NGActorSetAnim(p->actor, NG_ANIM_PICKUP_TURN);
}

static void update_pickups(void) {
    NG_POOL_FOREACH(Pickup, p, &pickups) {
        p->vy += FIX(0.2);
        fixed vx = 0;
        u8 hit = NGTilemapResolveAABB(world_solid, &p->x, &p->y, FIX(6), FIX(12), &vx, &p->vy);
        if ((hit & NG_COLL_BOTTOM) && p->life > 540)
            p->vy = FIX(-1.8);
        if (--p->life == 0 || p->y > FIX(ROOF_Y + 50)) {
            NGPoolRetire(&pickups, p);
            continue;
        }
        NGActorSetPos(p->actor, p->x, p->y);
        NGActorSetVisible(p->actor, p->life > 120 || (p->life & 4));
        if (IsNear(p->x, p->y, hero.x, hero.y - FIX(HERO_HALF_H), 20, 34)) {
            HeroHeal(1);
            HeroAddEnergy(25);
            HudAddScore(100);
            EffectSparks(p->x, p->y, 6, SPARK_ICE);
            NGSfxPlayPriority(NGSFX_PICKUP, NG_PAN_CENTER, NG_SFX_PRIORITY_HIGH);
            NGPoolRetire(&pickups, p);
        }
    }
}

/* === Special attack === */

#define BREAK_FRAMES 90
#define BREAK_HIT    52

static u8 break_frames;

void FoesTideBreak(void) {
    if (hero.energy < HERO_ENERGY || break_frames)
        return;
    hero.energy = 0;
    hero.safe = BREAK_FRAMES + 30;
    break_frames = BREAK_FRAMES;
    game.freeze = 26;
    HudShowText("TIDE BREAK!", 70);
    NGLightingLayerHandle dark = NGLightingPush(NG_LIGHTING_PRIORITY_OVERLAY);
    NGLightingSetBrightness(dark, FIX(0.45));
    NGLightingSetDuration(dark, 34);
    NGMusicDuck(6, 60);
    NGSfxPlayPriority(NGSFX_ROAR, NG_PAN_CENTER, NG_SFX_PRIORITY_MAX);
}

static void update_tide_break(void) {
    if (!break_frames)
        return;
    break_frames--;
    s16 left = WorldLeft();
    if (break_frames > BREAK_HIT && (break_frames % 9) == 0) {
        EffectSplash(FIX(left + 40 + (BREAK_FRAMES - break_frames) * 6), NG_GRAPHIC_SCALE_ONE);
        NGSfxPlay(NGSFX_SPLASH);
    }
    if (break_frames == BREAK_HIT) {
        WorldFlash(14, 20, 31, 14);
        WorldShake(8, 40);
        NG_POOL_FOREACH(Drone, d, &drones) {
            hit_drone(d, 50);
        }
        NGPoolRetireAll(&shots);
        for (u8 i = 0; i < CRATES; i++) {
            if (crates[i].body)
                crates[i].fuse = (u8)(4 + i * 5);
        }
        BossDamage(40);
    }
    if (break_frames < BREAK_HIT && (break_frames & 7) == 0) {
        fixed x = FIX(left + RandomBetween(30, 290)), y = FIX(WorldTop() + RandomBetween(50, 150));
        EffectExplosion(x, y, NG_GRAPHIC_SCALE_ONE);
        EffectRing(x, y);
        NGSfxPlay(NGSFX_BOOM);
    }
}

/* === Waves === */

typedef struct {
    u8 wait; /* Frames / 4 after the one before */
    u8 kind;
    s8 side;
    u8 y;
} Entry;

#define WAVES 4

static const Entry wave_1[] = {
    {10, DRONE_SHOOTER, 1, 60}, {30, DRONE_SHOOTER, -1, 80}, {50, DRONE_SHOOTER, 1, 100}, {0}};
static const Entry wave_2[] = {{10, DRONE_BOMBER, 1, 50},  {25, DRONE_SHOOTER, -1, 70},
                               {30, DRONE_BOMBER, -1, 60}, {30, DRONE_BOMBER, 1, 50},
                               {20, DRONE_SHOOTER, 1, 90}, {0}};
static const Entry wave_3[] = {{10, DRONE_DIVER, 1, 50},  {15, DRONE_DIVER, -1, 60},
                               {25, DRONE_DIVER, 1, 70},  {20, DRONE_BOMBER, 1, 45},
                               {10, DRONE_DIVER, -1, 55}, {0}};
static const Entry wave_4[] = {
    {10, DRONE_SHOOTER, 1, 60}, {5, DRONE_SHOOTER, -1, 60}, {20, DRONE_BOMBER, 1, 45},
    {20, DRONE_DIVER, -1, 60},  {15, DRONE_BOMBER, -1, 45}, {20, DRONE_DIVER, 1, 70},
    {15, DRONE_SHOOTER, 1, 90}, {20, DRONE_BOMBER, 1, 45},  {0}};
static const Entry *const waves[WAVES] = {wave_1, wave_2, wave_3, wave_4};

static u8 wave, wave_entry;
static u16 wave_wait;

void FoesStartWaves(void) {
    wave = 0;
    wave_entry = 0;
    wave_wait = 60;
}

u8 FoesGetWave(void) {
    return (u8)(wave + 1);
}

u8 FoesUpdateWaves(void) {
    if (wave >= WAVES)
        return 1;
    if (wave_wait) {
        wave_wait--;
        return 0;
    }
    const Entry *e = &waves[wave][wave_entry];
    if (!e->wait) {
        /* The next wave when this one is over */
        if (NGPoolCount(&drones))
            return 0;
        wave++;
        wave_entry = 0;
        wave_wait = 80;
        FoesDropPickup(FIX(WorldLeft() + 160), FIX(WorldTop() + 40));
        if (wave == 2)
            WorldSetSky(SKY_DUSK, 600);
        return 0;
    }
    if (NGPoolIsFull(&drones))
        return 0;
    FoesSpawnDrone((DroneKind)e->kind, e->side, e->y);
    wave_entry++;
    wave_wait = (u16)(waves[wave][wave_entry].wait * 4);
    return 0;
}

/* === All of it === */

static void init_pool(NGPool *pool, const NGVisualAsset *asset, u16 stride, u8 capacity, u8 z) {
    NGPoolConfig config = {
        .arena = &ng_arena_state,
        .stride = stride,
        .capacity = capacity,
        .asset = asset,
        .z = z,
        .anchor = NG_ANCHOR_CENTER,
    };
    NGPoolInit(pool, &config);
}

void FoesInit(void) {
    init_pool(&drones, &NGVisualAsset_drone, sizeof(Drone), DRONES, Z_DRONE);
    init_pool(&shots, &NGVisualAsset_shots, sizeof(EnemyShot), 9, Z_SHOT);
    init_pool(&pickups, &NGVisualAsset_pickup, sizeof(Pickup), 2, Z_PICKUP);

    white_palette = NGPalAlloc(1);
    NGPalFill(white_palette, 1, 15, NG_RGB(31, 30, 27));
    NGLightingExcludePalette(white_palette);

    NGPhysWorldInit(&physics);
    NGPhysWorldSetGravity(&physics, 0, FIX(0.22));
    NGPhysWorldSetTilemap(&physics, world_solid);
    for (u8 i = 0; i < CRATES; i++) {
        crates[i].body = 0;
        crates[i].actor = NGActorCreate(&NGVisualAsset_crate);
        NGActorSetAnchor(crates[i].actor, NG_ANCHOR_CENTER);
        NGActorAddToScene(crates[i].actor, 0, 0, Z_CRATE);
        NGActorSetVisible(crates[i].actor, 0);
    }
    break_frames = 0;
}

void FoesReset(void) {
    NGPoolRetireAll(&drones);
    NGPoolRetireAll(&shots);
    NGPoolRetireAll(&pickups);
    for (u8 i = 0; i < CRATES; i++) {
        if (crates[i].body)
            remove_crate(&crates[i]);
    }
    break_frames = 0;
}

void FoesDestroyAll(void) {
    NG_POOL_FOREACH(Drone, d, &drones) {
        kill_drone(d);
    }
    NGPoolRetireAll(&shots);
    for (u8 i = 0; i < CRATES; i++) {
        if (crates[i].body)
            crates[i].fuse = (u8)(4 + i * 6);
    }
}

void FoesUpdate(void) {
    update_drones();
    update_shots();
    update_crates();
    update_pickups();
    test_hits(&hero_shots);
    test_hits(&hero_blasts);
    update_tide_break();
}
