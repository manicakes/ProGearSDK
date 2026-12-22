/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* The player: run, double jump, dash, shoot, charge, special. The scarf is a chain that
 * swings by itself, drawn with the sprite batch. */

#include "hero.h"
#include "effects.h"
#include "foes.h"
#include "game_hud.h"
#include "world.h"

#define FEET_X 40 /* In the 96x80 frames */
#define FEET_Y 72

#define RUN_SPEED    FIX(2.7)
#define RUN_ACCEL    FIX(0.34)
#define GRAVITY      FIX(0.33)
#define FALL_SPEED   FIX(7)
#define JUMP_SPEED   FIX(-6.3)
#define JUMP_2_SPEED FIX(-5.6)
#define DASH_SPEED   FIX(6.4)
#define DASH_FRAMES  13
#define DASH_REST    16

#define FRAME_RISE       31
#define FRAME_RISE_SHOOT 34

Hero hero;
NGPool hero_shots, hero_blasts;

static u8 dash_rest, shot_rest, flash_frames;
static u8 can_dash_in_air;
static fixed last_ground_x;
static u8 white_palette;

/* === After-images of a dash === */

#define GHOSTS 2

typedef struct {
    NGActorHandle actor;
    u8 life;
} Ghost;

static Ghost ghosts[GHOSTS];
static u8 next_ghost;

static void create_ghosts(void) {
    u8 palette = NGPalAlloc(1);
    NGPalFill(palette, 1, 15, NG_RGB(5, 17, 30));
    NGPalSetColor(palette, 1, NG_RGB(3, 7, 19));
    NGLightingExcludePalette(palette);
    for (u8 i = 0; i < GHOSTS; i++) {
        Ghost *g = &ghosts[i];
        g->actor = NGActorCreate(&NGVisualAsset_hero);
        NGActorSetAnchorPixels(g->actor, FEET_X, FEET_Y);
        NGActorAddToScene(g->actor, 0, 0, Z_GHOST);
        NGActorSetPalette(g->actor, palette);
        NGActorSetFlicker(g->actor, 1);
        NGActorSetVisible(g->actor, 0);
        g->life = 0;
    }
}

static void leave_ghost(void) {
    Ghost *g = &ghosts[next_ghost];
    next_ghost ^= 1;
    g->life = 9;
    NGActorSetPos(g->actor, hero.x, hero.y);
    NGActorSetHFlip(g->actor, hero.left);
    NGActorSetFrame(g->actor, NGActorGetAnimFrame(hero.actor));
}

static void update_ghosts(void) {
    for (u8 i = 0; i < GHOSTS; i++) {
        Ghost *g = &ghosts[i];
        if (!g->life)
            continue;
        g->life--;
        NGActorSetVisible(g->actor, g->life && (g->life & 1));
    }
}

/* === Scarf === */

#define SCARF_NODES 6

static NGVerletChain scarf;

/* How it is drawn, relative to its knot on screen */
typedef struct {
    s16 x, y;
    u32 tile;
} Ribbon;
#define RIBBONS (SCARF_NODES - 1)
static Ribbon ribbons[RIBBONS];

static void scarf_knot(s16 *x, s16 *y) {
    /* Behind the neck. It is lower when the hero ducks into a dash */
    s16 back = 5, up = 46;
    if (hero.dash) {
        back = -14;
        up = 38;
    }
    *x = (s16)(FIX_INT(hero.x) + (hero.left ? back : -back));
    *y = (s16)(FIX_INT(hero.y) - up);
}

/* In every second frame, the others are free for more work */
static void move_scarf(s16 x, s16 y) {
    /* The wind of the ride, in gusts */
    scarf.wind_x = (s16)(-7 - (NGSin((angle_t)(game.frame * 5)) >> 14));
    scarf.gravity_y = (s16)(2 + (NGSin((angle_t)(game.frame * 11)) >> 14));
    NGVerletPinHead(&scarf, x, y);
    NGVerletUpdate(&scarf);
}

static void shape_scarf(void) {
    static const u8 width[RIBBONS] = {0, 5, 5, 10, 15};
    /* A piece of ribbon between each two nodes, in the slope that fits best */
    const u32 *tiles = NGVisualAsset_scarf.tilemap;
    s16 x, y;
    NGVerletGetNode(&scarf, 0, &x, &y);
    s16 last_x = x, last_y = y;
    for (u8 i = 0; i < RIBBONS; i++) {
        s16 next_x, next_y;
        NGVerletGetNode(&scarf, (u8)(i + 1), &next_x, &next_y);
        s16 dx = (s16)(next_x - last_x), dy = (s16)(next_y - last_y);
        Ribbon *r = &ribbons[i];
        r->x = (s16)(((last_x + next_x) >> 1) - 8 - x);
        r->y = (s16)(((last_y + next_y) >> 1) - 8 - y);
        if (world_scale != NG_CAM_SCALE_100) {
            r->x = (s16)((r->x * 3) >> 2);
            r->y = (s16)((r->y * 3) >> 2);
        }
        u8 mirrored = (dx ^ dy) < 0;
        if (dx < 0)
            dx = (s16)-dx;
        if (dy < 0)
            dy = (s16)-dy;
        u8 slope = 0;
        if (dy * 5 > dx)
            slope = (dy * 3 > dx * 2) ? 2 : 1;
        if (dy * 2 > dx * 3)
            slope = (dy > dx * 5) ? 4 : 3;
        r->tile = tiles[width[i] + slope] | mirrored;
        last_x = next_x;
        last_y = next_y;
    }
}

void HeroDrawScarf(void) {
    s16 x, y;
    scarf_knot(&x, &y);
    if (game.frame & 1)
        move_scarf(x, y);
    else
        shape_scarf();
    WorldToScreen(x, y, &x, &y);
    u8 shrink = (world_scale == NG_CAM_SCALE_100) ? 15 : 11;
    for (const Ribbon *r = &ribbons[RIBBONS]; r-- != ribbons;)
        NGSpriteBatchPushScaled((s16)(x + r->x), (s16)(y + r->y), r->tile, NGPAL_HERO, shrink,
                                (u8)(shrink * 17));
}

/* === Shots === */

static NGActorHandle flash;

static void init_shots(void) {
    NGPoolConfig config = {
        .arena = &ng_arena_state,
        .stride = sizeof(Shot),
        .capacity = 7,
        .asset = &NGVisualAsset_shots,
        .z = Z_SHOT,
        .anchor = NG_ANCHOR_CENTER,
    };
    NGPoolInit(&hero_shots, &config);
    config.asset = &NGVisualAsset_ball;
    config.capacity = 2;
    NGPoolInit(&hero_blasts, &config);

    flash = NGActorCreate(&NGVisualAsset_flash);
    NGActorSetAnchorPixels(flash, 4, 16);
    NGActorAttach(flash, hero.actor, 26, -38, Z_FLASH - Z_HERO);
    NGActorSetVisible(flash, 0);
}

static void shoot(u8 charged) {
    NGPool *pool = charged ? &hero_blasts : &hero_shots;
    Shot *s = NGPoolSpawn(pool);
    if (!s)
        return;
    s->x = hero.x + (hero.left ? FIX(-34) : FIX(34));
    s->y = hero.y - FIX(38);
    s->vx = charged ? FIX(7) : FIX(9);
    if (hero.left)
        s->vx = -s->vx;
    s->charged = charged;
    s->damage = charged ? CHARGED_DAMAGE : SHOT_DAMAGE;
    s->life = 60;
    NGActorSetHFlip(s->actor, hero.left);
    NGActorSetAnim(s->actor, 0);
    NGActorSetPos(s->actor, s->x, s->y);

    hero.shooting = 18;
    shot_rest = 6;
    flash_frames = 3;
    NGActorSetVisible(flash, 1);
    NGActorSetAnim(flash, 0);
    NGActorAnimRestart(flash);
    if (charged) {
        hero.vx += hero.left ? FIX(3) : FIX(-3);
        WorldShake(3, 8);
        EffectSparks(s->x, s->y, 6, SPARK_ICE);
        NGSfxPlayPriority(NGSFX_BLAST, NG_PAN_CENTER, NG_SFX_PRIORITY_HIGH);
    } else {
        NGSfxPlay(NGSFX_SHOT);
    }
}

void HeroShotHit(NGPool *pool, Shot *shot) {
    if (shot->charged) {
        EffectRing(shot->x, shot->y);
        EffectSparks(shot->x, shot->y, 8, SPARK_ICE);
    } else {
        EffectSparks(shot->x, shot->y, 3, SPARK_FIRE);
        NGPoolRetire(pool, shot);
    }
    HeroAddEnergy(shot->charged ? 4 : 1);
}

static void update_pool(NGPool *pool) {
    fixed left = FIX(WorldLeft() - 16), right = FIX(WorldRight() + 16);
    NG_POOL_FOREACH(Shot, s, pool) {
        s->x += s->vx;
        if (--s->life == 0 || s->x < left || s->x > right) {
            NGPoolRetire(pool, s);
            continue;
        }
        if (NGTilemapGetCollision(world_solid, s->x, s->y) & NG_TILE_SOLID) {
            EffectSparks(s->x, s->y, 3, SPARK_FIRE);
            NGPoolRetire(pool, s);
            continue;
        }
        NGActorSetPos(s->actor, s->x, s->y);
    }
}

/* === Who holds the buttons === */

static u16 held, pressed;

/* Plays behind the title. Waits for a drone with a charged shot, and shows off */
static u16 autopilot(void) {
    fixed x, y;
    u16 t = (u16)(game.act_frames % 420);
    if (FoesFindDrone(&x, &y)) {
        fixed far = x > hero.x ? x - hero.x : hero.x - x;
        u16 turn = 0;
        if (!hero.dash && (x < hero.x) != hero.left)
            turn = (x < hero.x) ? NG_BTN_LEFT : NG_BTN_RIGHT;
        return (far > FIX(100)) ? (u16)(turn | NG_BTN_A) : turn;
    }
    if ((t > 90 && t < 104) || (t > 110 && t < 120))
        return NG_BTN_B;
    if (t == 160)
        return NG_BTN_C;
    if (hero.x > FIX(170) && t < 80)
        return NG_BTN_LEFT;
    return (hero.x < FIX(110) && t < 80) ? NG_BTN_RIGHT : 0;
}

static void read_pad(void) {
    u16 before = held;
    held = (game.act == ACT_TITLE) ? autopilot() : NGInputGetRaw(NG_PLAYER_1);
    pressed = held & (u16)~before;
}

static u8 wants_to_jump(void) {
    if (game.act == ACT_TITLE)
        return (pressed & NG_BTN_B) != 0;
    /* A press shortly before landing counts too */
    if (hero.jumps >= 2 || !NGInputBufferedPress(NG_PLAYER_1, NG_BTN_B, 5))
        return 0;
    NGInputConsumeBuffer(NG_PLAYER_1, NG_BTN_B);
    return 1;
}

static u8 wants_to_dash(void) {
    if (pressed & NG_BTN_C)
        return 1;
    return game.act != ACT_TITLE &&
           NGInputCheckMotion(NG_PLAYER_1, NG_MOTION_DASH_FWD, !hero.left, 12);
}

static void update_charge(void) {
    if (held & NG_BTN_A) {
        if (hero.charge < 255)
            hero.charge++;
        if (hero.charge == 16)
            NGSfxPlay(NGSFX_CHARGE);
        if (hero.charge > 16 && (game.frame & 3) == 0) {
            fixed x = hero.x + (hero.left ? FIX(-28) : FIX(28));
            EffectGather(x, hero.y - FIX(38), SPARK_ICE);
        }
    } else {
        if (hero.charge >= CHARGE_FRAMES)
            shoot(1);
        hero.charge = 0;
    }
    if ((pressed & NG_BTN_A) && !shot_rest)
        shoot(0);
}

/* === Movement === */

static void approach(fixed *v, fixed goal, fixed step) {
    if (*v < goal)
        *v = (*v + step > goal) ? goal : *v + step;
    else if (*v > goal)
        *v = (*v - step < goal) ? goal : *v - step;
}

static void jump(void) {
    if (hero.jumps >= 2)
        return;
    hero.vy = hero.jumps ? JUMP_2_SPEED : JUMP_SPEED;
    if (hero.jumps) {
        EffectRing(hero.x, hero.y - FIX(6));
        EffectSparks(hero.x, hero.y, 5, SPARK_ICE);
    }
    hero.jumps++;
    hero.grounded = 0;
    NGSfxPlay(NGSFX_JUMP);
}

static void read_buttons(void) {
    s8 x = (s8)(((held & NG_BTN_RIGHT) != 0) - ((held & NG_BTN_LEFT) != 0));
    fixed step = hero.grounded ? RUN_ACCEL : RUN_ACCEL - FIX(0.1);
    if (!hero.dash) {
        if (x && !hero.shooting)
            hero.left = x < 0;
        else if (x && hero.grounded)
            hero.left = x < 0;
        approach(&hero.vx, x > 0 ? RUN_SPEED : x < 0 ? -RUN_SPEED : 0, step);
    }

    if (wants_to_jump())
        jump();
    /* A short press makes a low jump */
    if (hero.vy < FIX(-2.5) && !(held & NG_BTN_B))
        hero.vy += FIX(0.5);

    if (wants_to_dash() && !hero.dash && !dash_rest && (hero.grounded || can_dash_in_air)) {
        NGInputConsumeMotion(NG_PLAYER_1);
        if (x)
            hero.left = x < 0;
        hero.dash = DASH_FRAMES;
        dash_rest = DASH_REST + DASH_FRAMES;
        can_dash_in_air = 0;
        if (hero.safe < DASH_FRAMES)
            hero.safe = DASH_FRAMES;
        hero.vx = hero.left ? -DASH_SPEED : DASH_SPEED;
        hero.vy = 0;
        NGSfxPlay(NGSFX_DASH);
    }

    update_charge();
    if (pressed & NG_BTN_D)
        FoesTideBreak();
}

/* Between the cars there is nothing to stand on */
static void check_fall(void) {
    if (hero.y < FIX(ROOF_Y + 66))
        return;
    EffectSplash(hero.x, NG_GRAPHIC_SCALE_ONE);
    NGSfxPlay(NGSFX_SPLASH);
    hero.safe = 0;
    HeroHurt(1, hero.x);
    hero.x = last_ground_x;
    hero.y = FIX(ROOF_Y - 70);
    hero.vx = 0;
    hero.vy = FIX(-3);
    hero.hurt = 0;
    hero.jumps = 1;
}

static void move(void) {
    if (hero.dash) {
        hero.dash--;
        if ((hero.dash & 3) == 0)
            leave_ghost();
        if (!hero.dash)
            hero.vx = hero.vx >> 1;
    } else {
        hero.vy += GRAVITY;
        if (hero.vy > FALL_SPEED)
            hero.vy = FALL_SPEED;
    }

    fixed fall = hero.vy;
    fixed y = hero.y - FIX(HERO_HALF_H);
    u8 hit = NGTilemapResolveAABB(world_solid, &hero.x, &y, FIX(HERO_HALF_W), FIX(HERO_HALF_H),
                                  &hero.vx, &hero.vy);
    hero.y = y + FIX(HERO_HALF_H);
    u8 grounded = (hit & NG_COLL_BOTTOM) != 0;
    if (grounded && !hero.grounded) {
        hero.jumps = 0;
        can_dash_in_air = 1;
        if (fall > FIX(5)) {
            NGSfxPlay(NGSFX_LAND);
            EffectSparks(hero.x, hero.y, 2, SPARK_FIRE);
        }
    }
    if (!grounded && hero.grounded && !hero.jumps)
        hero.jumps = 1; /* Walked over an edge */
    hero.grounded = grounded;
    /* A place far enough from the edges to come back to */
    if (grounded && (game.frame & 15) == 0 &&
        (NGTilemapGetCollision(world_solid, hero.x - FIX(24), hero.y + FIX(4)) & NG_TILE_SOLID) &&
        (NGTilemapGetCollision(world_solid, hero.x + FIX(24), hero.y + FIX(4)) & NG_TILE_SOLID))
        last_ground_x = hero.x;

    fixed left = FIX(WorldLeft() + 12), right = FIX(WorldRight() - 12);
    if (hero.x < left)
        hero.x = left;
    if (hero.x > right)
        hero.x = right;
    check_fall();
}

/* === Damage === */

void HeroHurt(u8 damage, fixed from) {
    if (hero.safe || !hero.life || !GameIsAction())
        return;
    hero.life = (hero.life > damage) ? (u16)(hero.life - damage) : 0;
    hero.hurt = 18;
    hero.safe = 90;
    hero.dash = 0;
    hero.charge = 0;
    hero.vx = (from > hero.x) ? FIX(-3) : FIX(3);
    hero.vy = FIX(-3.5);
    hero.grounded = 0;
    game.freeze = 6;
    WorldShake(5, 14);
    WorldFlash(7, -3, -3, 6);
    EffectSparks(hero.x, hero.y - FIX(30), 8, SPARK_FIRE);
    NGSfxPlayPriority(NGSFX_HURT, NG_PAN_CENTER, NG_SFX_PRIORITY_HIGH);
    HudBreakCombo();
}

void HeroHeal(u8 life) {
    hero.life = (u16)(hero.life + life);
    if (hero.life > hero.max_life)
        hero.life = hero.max_life;
}

void HeroAddEnergy(u8 energy) {
    hero.energy = (u16)(hero.energy + energy);
    if (hero.energy > HERO_ENERGY)
        hero.energy = HERO_ENERGY;
}

/* === What it looks like === */

static void show(void) {
    if (hero.won && hero.grounded) {
        NGActorSetAnim(hero.actor, NG_ANIM_HERO_WIN);
        NGActorAnimPlay(hero.actor);
    } else if (hero.hurt || !hero.life) {
        NGActorSetAnim(hero.actor, NG_ANIM_HERO_HURT);
    } else if (hero.dash) {
        NGActorSetAnim(hero.actor, NG_ANIM_HERO_DASH);
        NGActorAnimPlay(hero.actor);
    } else if (!hero.grounded) {
        u8 falling = hero.vy > FIX(1.5), rising = hero.vy < FIX(-1.5);
        u16 frame;
        if (hero.shooting)
            frame = rising ? FRAME_RISE_SHOOT : FRAME_RISE_SHOOT + 1;
        else
            frame = rising ? FRAME_RISE : falling ? FRAME_RISE + 2 : FRAME_RISE + 1;
        NGActorSetFrame(hero.actor, frame);
    } else {
        u8 runs = hero.vx > FIX(0.5) || hero.vx < FIX(-0.5);
        u8 anim = runs ? (hero.shooting ? NG_ANIM_HERO_RUN_SHOOT : NG_ANIM_HERO_RUN)
                       : (hero.shooting ? NG_ANIM_HERO_IDLE_SHOOT : NG_ANIM_HERO_IDLE);
        NGActorSetAnim(hero.actor, anim);
        NGActorAnimPlay(hero.actor);
    }
    NGActorSetHFlip(hero.actor, hero.left);
    NGActorSetPos(hero.actor, hero.x, hero.y);
    NGActorSetVisible(hero.actor, !(hero.safe && !hero.dash && !hero.hurt && (hero.safe & 2)));
    /* Glows while the charge is ready */
    NGActorSetPalette(hero.actor, (hero.charge >= CHARGE_FRAMES && (game.frame & 4)) ? white_palette
                                                                                     : NGPAL_HERO);
}

void HeroReset(void) {
    hero.x = FIX(120);
    hero.y = FIX(ROOF_Y);
    hero.vx = hero.vy = 0;
    hero.left = 0;
    hero.grounded = 1;
    hero.jumps = 0;
    hero.dash = hero.hurt = hero.safe = hero.shooting = hero.charge = 0;
    hero.won = 0;
    hero.max_life = NGSoftDipGet(NG_SOFT_DIP_LIFE);
    hero.life = hero.max_life;
    hero.energy = 0;
    last_ground_x = hero.x;
    dash_rest = shot_rest = 0;
    can_dash_in_air = 1;
    NGPoolRetireAll(&hero_shots);
    NGPoolRetireAll(&hero_blasts);
    s16 x, y;
    scarf_knot(&x, &y);
    NGVerletInit(&scarf, SCARF_NODES, x, y, 5, 2);
    scarf.damping = 14;
    scarf.iterations = 1;
    show();
}

void HeroInit(void) {
    white_palette = NGPalAlloc(1);
    NGPalCopy(white_palette, NGPAL_HERO);
    for (u8 i = 2; i < 15; i++)
        NGPalSetColor(white_palette, i, NGColorBlend(NGPal_hero[i], NG_RGB(24, 31, 31), 170));
    NGLightingExcludePalette(white_palette);

    hero.actor = NGActorCreate(&NGVisualAsset_hero);
    NGActorSetAnchorPixels(hero.actor, FEET_X, FEET_Y);
    NGActorAddToScene(hero.actor, FIX(120), FIX(ROOF_Y), Z_HERO);
    create_ghosts();
    init_shots();
    HeroReset();
}

void HeroUpdate(void) {
    if (hero.safe)
        hero.safe--;
    if (hero.shooting)
        hero.shooting--;
    if (shot_rest)
        shot_rest--;
    if (dash_rest)
        dash_rest--;
    if (flash_frames && --flash_frames == 0)
        NGActorSetVisible(flash, 0);

    read_pad();
    if (hero.hurt) {
        hero.hurt--;
    } else if (hero.controlled && hero.life) {
        read_buttons();
    } else {
        hero.charge = 0; /* Nobody holds the button any more */
        if (!hero.dash)
            approach(&hero.vx, 0, RUN_ACCEL);
    }
    move();
    show();
    update_ghosts();
    update_pool(&hero_shots);
    update_pool(&hero_blasts);
}
