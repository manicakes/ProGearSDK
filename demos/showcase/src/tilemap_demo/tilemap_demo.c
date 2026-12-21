/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#include "tilemap_demo.h"
#include "../demo_ids.h"
#include "../scenemenu.h"
#include <ng_hardware.h>
#include <ng_fix.h>
#include <ng_input.h>
#include <ng_copper.h>
#include <scene.h>
#include <tilemap.h>
#include <camera.h>
#include <ng_palette.h>
#include <ng_color.h>
#include <ng_math.h>
#include <ui.h>
#include <ng_arena.h>
#include <actor.h>
#include <parallax.h>
#include <engine.h>
#include <graphic.h>
#include <dynlight.h>
#include <ng_audio.h>
#include <ng_rand.h>
#include <hitbox.h>
#include <debug.h>
#include <progear_assets.h>

/* --- AAA 48x48 Hero Physics & Dimensions ------------------------------- */
#define PLAYER_HALF_W FIX(9)
#define PLAYER_HALF_H FIX(21)
#define PLAYER_SPEED  FIX(2.4)

/* Tuned jump physics (Celeste/Mega Man X feel for 112px indoor corridors) */
#define JUMP_FORCE         FIX(-7.4)
#define GRAVITY_UP         FIX(0.36)
#define GRAVITY_DOWN       FIX(0.58)
#define JUMP_CUT_MULT      FIX(0.42)
#define MAX_FALL_SPEED     FIX(10)
#define COYOTE_FRAMES      6
#define JUMP_BUFFER_FRAMES 6

/* --- Combat, Charge Buster, Enemy Fire & One-Hit Restart ---------------
 * Tap A: rapid golden plasma bolts (1 dmg).
 * Hold A: swirling electric-cyan energy pulls into rifle -> FULL CHARGE aura
 *         with blazing cyan-violet dynamic light; release for 32x32 Mega Blast
 *         (4 dmg, zoom kick, screen shake, NeoCopper sky shockwave).
 * B: jump (stomp mech hazard-striped top cap for 3 dmg + bounce).
 * C: toggle hitboxes.  D: cycle Auto / Wide / Close hardware zoom.
 * Enemies shoot telegraphed crimson plasma orbs; 1 hit restarts the level!
 */
#define MAX_BULLETS       4
#define MAX_ENEMY_BOLTS   3
#define MAX_WALKERS       3
#define MAX_SPARKS        8
#define BULLET_SPEED      FIX(5.0)
#define CHARGE_SHOT_SPEED FIX(5.6)
#define ENEMY_BOLT_SPEED  FIX(2.35)
#define BULLET_LIFETIME   85
#define ENEMY_BOLT_LIFE   120

#define WALKER_SPEED     FIX(0.42)
#define WALKER_RANGE     FIX(44)
#define WALKER_HP        10 /* tough mechs reward charged mega-blasts! */
#define CHARGE_SHOT_DMG  4
#define STOMP_DMG        3
#define HIT_KNOCKBACK    FIX(5)
#define CHARGE_KNOCKBACK FIX(12)
#define HIT_FLASH_FRAMES 4
#define DEATH_FRAMES     32
#define PLAYER_DIE_TIME  34

#define STOMP_BOUNCE      FIX(-6.5)
#define STOMP_BOUNCE_HELD FIX(-8.8)

#define SHOOT_POSE_FRAMES   10
#define MUZZLE_FLASH_FRAMES 5
#define IMPACT_FLASH_FRAMES 7

/* Charge-up thresholds (hold A) */
#define CHARGE_START_FRAMES 8
#define CHARGE_FULL_FRAMES  36

/* Vibrant lively ambient so colors pop while colored dynamic lights bloom vividly on top */
#define AMB_R 13
#define AMB_G 14
#define AMB_B 19

/* 24 x 16px cycling horizontal columns x 2 vertical bands = 48 hardware palettes
 * (covers down to ~85% wide camera zoom with zero column wraparound). */
#define LIGHT_ZONE_COLS        24
#define LIGHT_ZONE_WIDTH_TILES 1
#define LIGHT_ZONE_SPLIT_ROW   5
#define LIGHT_UPPER_REF_Y      64
#define LIGHT_LOWER_REF_Y      170

/* Dynamic light radii tuned for locked 60 FPS with 3 simultaneous on-screen colored lights */
#define BULLET_LIGHT_RADIUS 64
#define CHARGE_LIGHT_RADIUS 74
#define ENEMY_LIGHT_RADIUS  64
#define BULLET_LIGHT_Z      24
#define MAX_FRAME_LIGHTS    3

/* NeoCopper sky gradient & shockwave buffer (16 x 11px bands = 176px smooth sunset sky;
 * rebuilt ONLY when shockwave/full-charge animates -> 0 scanlines CPU when static!) */
#define COPPER_BUF_CAP 48
#define SKY_BANDS      16
#define SKY_BAND_LINES 11

/* Camera hardware zoom targets (256 = 100%, 228 = ~89% wide scenic view) */
#define ZOOM_CLOSE 256
#define ZOOM_WIDE  228

/* Spawn on Neo-Tokyo rooftop landing pad cleanly framed beside parked Hover-Interceptor */
#define SPAWN_X 34
#define SPAWN_Y 200

/* Ground baseline (row 14 * 16 = 224) */
#define GROUND_Y 224

enum {
    HERO_ANIM_NONE = 0xFF,
    HERO_ANIM_IDLE = NG_ANIM_TILEMAP_HERO_IDLE,
    HERO_ANIM_WALK = NG_ANIM_TILEMAP_HERO_WALK,
    HERO_ANIM_JUMP = NG_ANIM_TILEMAP_HERO_JUMP,
    HERO_ANIM_SHOOT = NG_ANIM_TILEMAP_HERO_SHOOT,
};

typedef enum {
    ZOOM_MODE_AUTO = 0,
    ZOOM_MODE_WIDE,
    ZOOM_MODE_CLOSE,
    ZOOM_MODE_COUNT,
} ZoomMode;

typedef struct {
    s16 x, y;
    u8 r, g, b;
    u16 radius;
    u8 pulse_speed;
    u8 phase_off;
} EnvLightDef;

/* Diverse multi-colored architectural lamps, wall LEDs, and landmark lights across the stage */
static const EnvLightDef ENV_LIGHTS[] = {
    {96, 184, 4, 28, 31, 66, 3, 0},    /* Parked Dropship electric-cyan thruster glow */
    {248, 162, 31, 20, 2, 68, 2, 40},  /* Hallway 1 warm golden-amber ceiling lamp */
    {392, 166, 31, 4, 30, 70, 3, 120}, /* Atrium Guardian Statue & neon-magenta reactor */
    {528, 162, 4, 31, 14, 68, 2, 20},  /* Hallway 1 exit emerald-cyan security lamp */
    {712, 170, 31, 12, 24, 70, 3, 70}, /* Cyberpunk Ramen Kiosk neon magenta + warm glow */
    {956, 168, 8, 28, 31, 72, 4, 180}  /* Reactor Chamber floating arcane crystal */
};
#define ENV_LIGHT_COUNT ((u8)(sizeof(ENV_LIGHTS) / sizeof(ENV_LIGHTS[0])))

/* Vibrant 16-band Neo-Tokyo twilight sunset sky palette for NeoCopper HBlank raster */
static const u16 SKY_GRADIENT[SKY_BANDS] = {
    NG_RGB8(18, 16, 54),  NG_RGB8(26, 20, 72),  NG_RGB8(38, 24, 90),   NG_RGB8(54, 30, 104),
    NG_RGB8(72, 34, 112), NG_RGB8(94, 38, 114), NG_RGB8(118, 42, 112), NG_RGB8(142, 48, 104),
    NG_RGB8(164, 58, 96), NG_RGB8(184, 72, 86), NG_RGB8(200, 92, 78),  NG_RGB8(192, 86, 76),
    NG_RGB8(162, 68, 74), NG_RGB8(122, 50, 70), NG_RGB8(80, 34, 64),   NG_RGB8(44, 22, 52),
};

typedef struct {
    NGActorHandle actor;
    fixed x, y;
    s8 dir;
    u8 alive;
    u8 life;
    u8 flash;
} Bullet;

typedef struct {
    NGActorHandle actor;
    fixed x, y;
    s8 dir;
    u8 alive;
    u8 life;
} ChargeShot;

typedef struct {
    NGActorHandle actor;
    fixed x, y;
    s8 dir;
    u8 alive;
    u8 life;
} EnemyBolt;

typedef struct {
    NGActorHandle actor;
    fixed x, y;
    fixed home_x;
    s8 dir;
    u8 alive;
    u8 in_scene;
    u8 hp;
    u8 flash;
    u8 dying;
    u8 die_timer;
    u8 fire_cd;   /* frames until next shot */
    u8 telegraph; /* muzzle warning frames before firing crimson orb */
    u8 pal;
    u8 lit;
} Walker;

typedef struct {
    fixed x, y;
    fixed vx, vy;
    u8 life;
    u8 pal;
    u8 use_fx;
} HitSpark;

typedef struct TilemapDemoState {
    NGMenuHandle menu;
    NGSceneMenu scene_menu;
    NGActorHandle player;
    NGTilemapHandle tilemap;
    NGParallaxHandle city_bg;
    NGActorHandle prop_dropship;
    NGActorHandle prop_statue;
    NGActorHandle prop_kiosk;
    NGActorHandle prop_crystal;
    NGCopperList copper;
    NGCopperCmd *copper_buf0;
    NGCopperCmd *copper_buf1;
    u16 level_width;
    u16 level_height;
    fixed player_x;
    fixed player_y;
    fixed player_vel_x;
    fixed player_vel_y;
    u16 player_scale_x;
    u16 player_scale_y;
    u16 frame;
    u8 menu_open;
    u8 switch_target;
    u8 on_ground;
    u8 coyote_timer;
    u8 jumping;
    s8 facing;
    u8 hero_anim;
    u8 shoot_pose_timer;
    u8 show_boxes;
    ZoomMode zoom_mode;
    u8 zoom_kick_timer;
    /* Charge-up plasma buster state */
    u8 charge_timer;
    u8 charge_prev_tier; /* 0=off, 1=charging, 2=full (for HUD dirty check) */
    /* Player defeat / instant level restart */
    u8 player_die_timer;
    /* Copper scanline shockwave (0=idle, >0 sweeps glowing band across sky) */
    u8 copper_wave;
    u8 copper_wave_color; /* 0=cyan mega-blast, 1=gold kill, 2=crimson hit alarm */
    u8 copper_dirty;      /* rebuild static sky list once on init/restore -> 0 CPU when idle */
    /* Real-time dynamic lighting state */
    u8 impact_flash;
    u8 impact_is_charge;
    s16 impact_x, impact_y;
    u8 lights_dirty;
    u8 light_phase; /* 0..3: priority/rr 4-col tilemap slices + dedicated actor phase */
    u8 light_rr;    /* 0..5: round-robin 4-column viewport span (cols 0..23) */
    u8 skip_light_frames;
    u16 prev_cam_scale;
    u8 hero_lit;
    u8 boot_frames;
    NGColor hero_amb[NG_PAL_SIZE];
    NGColor walker_amb[NG_PAL_SIZE];
    NGColor tiles_amb[NG_PAL_SIZE];
    NGDynLightPrepped hero_prep;
    NGDynLightPrepped walker_prep;
    Bullet bullets[MAX_BULLETS];
    ChargeShot charge_shot;
    EnemyBolt enemy_bolts[MAX_ENEMY_BOLTS];
    Walker walkers[MAX_WALKERS];
    HitSpark sparks[MAX_SPARKS];
    u8 defeated;
    u8 stage_cleared;
} TilemapDemoState;

static TilemapDemoState *state;

#define ACT_RESUME  0
#define ACT_RESTART 1

static const s16 WALKER_HOME_X[MAX_WALKERS] = {320, 560, 864};

/* Full 15-color arcade hit-flash palettes so 48x48 sprites flash solid without dark gaps */
static const NGColor FLASH_WHITE_PAL[NG_PAL_SIZE] = {
    0x8000u,
    NG_RGB(31, 31, 28),
    NG_RGB(31, 31, 24),
    NG_RGB(31, 30, 22),
    NG_RGB(31, 31, 30),
    NG_RGB(31, 29, 20),
    NG_RGB(31, 31, 28),
    NG_RGB(31, 30, 24),
    NG_RGB(31, 31, 31),
    NG_RGB(31, 28, 18),
    NG_RGB(31, 31, 26),
    NG_RGB(31, 30, 22),
    NG_RGB(31, 31, 30),
    NG_RGB(31, 29, 20),
    NG_RGB(31, 31, 28),
    NG_RGB(31, 31, 31),
};
static const NGColor FLASH_RED_PAL[NG_PAL_SIZE] = {
    0x8000u,           NG_RGB(31, 10, 10), NG_RGB(31, 6, 8),   NG_RGB(31, 16, 14),
    NG_RGB(31, 8, 8),  NG_RGB(31, 14, 12), NG_RGB(31, 6, 6),   NG_RGB(31, 22, 18),
    NG_RGB(31, 8, 10), NG_RGB(31, 12, 10), NG_RGB(31, 6, 6),   NG_RGB(31, 18, 14),
    NG_RGB(31, 8, 8),  NG_RGB(31, 14, 12), NG_RGB(31, 24, 20), NG_RGB(31, 10, 10),
};

static void set_menu_open(u8 open) {
    state->menu_open = open;
    if (!open) {
        state->copper_dirty = 1;
    }
}

static void set_hero_anim(u8 anim) {
    if (state->hero_anim != anim) {
        state->hero_anim = anim;
        NGActorSetAnim(state->player, anim);
    }
}

static void draw_hud(void) {
    if (state->stage_cleared) {
        NGTextPrint(NGFixLayoutOffset(NG_ALIGN_RIGHT, NG_ALIGN_TOP, -1, 1), 0, "STAGE CLEAR! ");
    } else {
        NGTextPrintf(NGFixLayoutOffset(NG_ALIGN_RIGHT, NG_ALIGN_TOP, -1, 1), 0, "MECHS %d/%d  ",
                     state->defeated, MAX_WALKERS);
    }
}

static void draw_charge_hud(u8 force) {
    u8 tier = 0;
    if (state->charge_timer >= CHARGE_FULL_FRAMES) {
        tier = 5;
    } else if (state->charge_timer >= CHARGE_START_FRAMES) {
        tier = (u8)(1 + ((state->charge_timer - CHARGE_START_FRAMES) * 3) /
                            (CHARGE_FULL_FRAMES - CHARGE_START_FRAMES));
    }
    if (!force && tier == state->charge_prev_tier) {
        return;
    }
    state->charge_prev_tier = tier;
    static const char *const BARS[6] = {
        "CHG [----]  ", "CHG [=---]  ", "CHG [==--]  ",
        "CHG [===-]  ", "CHG [====]  ", "CHG [MAX!!] ",
    };
    u8 pal = (tier == 5) ? 3 : 0;
    NGTextPrint(NGFixLayoutOffset(NG_ALIGN_LEFT, NG_ALIGN_TOP, 1, 2), pal, BARS[tier]);
}

static void spawn_sparks(fixed x, fixed y, u8 count, u8 pal, u8 use_fx) {
    u8 spawned = 0;
    for (u8 i = 0; i < MAX_SPARKS && spawned < count; i++) {
        HitSpark *s = &state->sparks[i];
        if (s->life > 0)
            continue;
        s->x = x;
        s->y = y;
        s->vx = NGRandRangeFix(FIX(-2.8), FIX(2.8));
        s->vy = NGRandRangeFix(FIX(-3.6), FIX(-0.4));
        s->life = (u8)NGRandRange(9, 15);
        s->pal = pal;
        s->use_fx = use_fx;
        spawned++;
    }
}

static void trigger_impact_flash(fixed x, fixed y, u8 is_charge) {
    state->impact_flash = IMPACT_FLASH_FRAMES;
    state->impact_is_charge = is_charge;
    state->impact_x = FIX_INT(x);
    state->impact_y = FIX_INT(y);
}

static void retire_bullet(Bullet *b) {
    b->alive = 0;
    NGActorSetVisible(b->actor, 0);
    NGActorSetPos(b->actor, FIX(-64), FIX(-64));
}

static void retire_charge_shot(void) {
    state->charge_shot.alive = 0;
    NGActorSetVisible(state->charge_shot.actor, 0);
    NGActorSetPos(state->charge_shot.actor, FIX(-64), FIX(-64));
}

static void retire_enemy_bolt(EnemyBolt *eb) {
    eb->alive = 0;
    NGActorSetVisible(eb->actor, 0);
    NGActorSetPos(eb->actor, FIX(-64), FIX(-64));
}

/* Clean in-place level restart (triggered on 1-hit player defeat or menu Restart). */
static void reset_level_state(void) {
    state->player_x = FIX(SPAWN_X);
    state->player_y = FIX(SPAWN_Y);
    state->player_vel_x = 0;
    state->player_vel_y = 0;
    state->player_scale_x = NG_GRAPHIC_SCALE_ONE;
    state->player_scale_y = NG_GRAPHIC_SCALE_ONE;
    state->on_ground = 0;
    state->coyote_timer = 0;
    state->jumping = 0;
    state->facing = 1;
    state->hero_anim = HERO_ANIM_NONE;
    state->shoot_pose_timer = 0;
    state->charge_timer = 0;
    state->charge_prev_tier = 0xFF;
    state->player_die_timer = 0;
    state->impact_flash = 0;
    state->impact_is_charge = 0;
    state->copper_wave = 0;
    state->copper_dirty = 1;
    state->zoom_kick_timer = 0;
    state->defeated = 0;
    state->stage_cleared = 0;
    state->lights_dirty = 0;
    state->light_phase = 0;
    state->light_rr = 0;
    state->skip_light_frames = 3;
    state->prev_cam_scale = ZOOM_WIDE;
    state->hero_lit = 1;

    NGActorSetVisible(state->player, 1);
    NGActorSetPalette(state->player, NGPAL_TILEMAP_HERO);
    NGActorSetHFlip(state->player, 0);
    set_hero_anim(HERO_ANIM_IDLE);
    NGActorSetPos(state->player, state->player_x, state->player_y + PLAYER_HALF_H + FIX(1));

    for (u8 i = 0; i < MAX_BULLETS; i++) {
        retire_bullet(&state->bullets[i]);
    }
    retire_charge_shot();
    for (u8 i = 0; i < MAX_ENEMY_BOLTS; i++) {
        retire_enemy_bolt(&state->enemy_bolts[i]);
    }
    for (u8 i = 0; i < MAX_SPARKS; i++) {
        state->sparks[i].life = 0;
    }

    for (u8 i = 0; i < MAX_WALKERS; i++) {
        Walker *w = &state->walkers[i];
        w->home_x = FIX(WALKER_HOME_X[i]);
        w->x = w->home_x;
        w->y = FIX(GROUND_Y);
        w->dir = -1;
        w->alive = 1;
        w->hp = WALKER_HP;
        w->flash = 0;
        w->dying = 0;
        w->die_timer = 0;
        w->fire_cd = (u8)(60 + i * 25);
        w->telegraph = 0;
        w->lit = 1;
        if (!w->in_scene) {
            NGActorAddToScene(w->actor, w->x, w->y, 9);
            w->in_scene = 1;
        } else {
            NGActorSetPos(w->actor, w->x, w->y);
        }
        NGActorSetVisible(w->actor, 1);
        NGActorSetPalette(w->actor, w->pal);
        NGActorSetHFlip(w->actor, 1);
        NGActorSetAnimByName(w->actor, "walk");
    }

    /* Clear lower-band tilemap palettes to twilight ambient so prior zone glows vanish instantly */
    for (u8 c = 0; c < LIGHT_ZONE_COLS; c++) {
        NGPalQueueSet((u8)(NGPAL_TILES_CYBER + LIGHT_ZONE_COLS + c), state->tiles_amb);
    }
    NGPalQueueSet(NGPAL_TILEMAP_HERO, state->hero_amb);

    NGCameraSetPos(0, FIX(32));
    NGCameraSetScale(ZOOM_WIDE);
    NGCameraSetTargetScale(ZOOM_WIDE);
    NGCameraShakeStop();

    draw_hud();
    draw_charge_hud(1);
}

static void trigger_player_hit(void) {
    if (state->player_die_timer > 0)
        return;
    state->player_die_timer = PLAYER_DIE_TIME;
    state->charge_timer = 0;
    state->copper_wave = SKY_BANDS;
    state->copper_wave_color = 2; /* crimson alarm scanline wipe */
    state->copper_dirty = 1;
    NGPalQueueSet(NGPAL_TILEMAP_HERO, FLASH_RED_PAL);
    spawn_sparks(state->player_x, state->player_y, 6, NGPAL_BALL_RED, 0);
    trigger_impact_flash(state->player_x, state->player_y, 0);
    NGCameraShake(4, 12);
    NGSfxPlay(NGSFX_BALL_HIT);
}

/* Rifle muzzle world coordinates matching the 48x48 commando sprite */
static void get_muzzle_pos(fixed *mx, fixed *my) {
    *mx = state->player_x + (state->facing > 0 ? FIX(20) : FIX(-20));
    *my = state->player_y - FIX(4);
}

static void fire_bullet(void) {
    for (u8 i = 0; i < MAX_BULLETS; i++) {
        Bullet *b = &state->bullets[i];
        if (b->alive)
            continue;
        get_muzzle_pos(&b->x, &b->y);
        b->dir = state->facing;
        b->life = BULLET_LIFETIME;
        b->flash = MUZZLE_FLASH_FRAMES;
        b->alive = 1;
        NGActorSetVisible(b->actor, 1);
        NGActorSetHFlip(b->actor, b->dir < 0);
        NGActorSetPos(b->actor, b->x, b->y);
        NGCombatBeginAttack(b->actor);

        state->shoot_pose_timer = SHOOT_POSE_FRAMES;
        NGSfxPlay(NGSFX_BALL_HIT);
        return;
    }
}

static void fire_charge_shot(void) {
    ChargeShot *cs = &state->charge_shot;
    get_muzzle_pos(&cs->x, &cs->y);
    cs->dir = state->facing;
    cs->life = BULLET_LIFETIME;
    cs->alive = 1;
    NGActorSetVisible(cs->actor, 1);
    NGActorSetHFlip(cs->actor, cs->dir < 0);
    NGActorSetPos(cs->actor, cs->x, cs->y);
    NGCombatBeginAttack(cs->actor);

    state->shoot_pose_timer = (u8)(SHOOT_POSE_FRAMES + 4);
    state->copper_wave = SKY_BANDS;
    state->copper_wave_color = 0; /* electric-cyan sky shockwave */
    state->copper_dirty = 1;
    spawn_sparks(cs->x, cs->y, 4, NGPAL_CHARGE_FX, 1);
    NGCameraShake(3, 8);
    NGSfxPlay(NGSFX_BALL_HIT);
}

static void fire_enemy_bolt(Walker *w) {
    for (u8 i = 0; i < MAX_ENEMY_BOLTS; i++) {
        EnemyBolt *eb = &state->enemy_bolts[i];
        if (eb->alive)
            continue;
        eb->dir = w->dir;
        eb->x = w->x + (w->dir > 0 ? FIX(20) : FIX(-20));
        eb->y = w->y - FIX(20);
        eb->life = ENEMY_BOLT_LIFE;
        eb->alive = 1;
        NGActorSetVisible(eb->actor, 1);
        NGActorSetHFlip(eb->actor, eb->dir < 0);
        NGActorSetPos(eb->actor, eb->x, eb->y);
        NGCombatBeginAttack(eb->actor);
        NGSfxPlay(NGSFX_BALL_HIT);
        return;
    }
}

static void update_bullets(void) {
    for (u8 i = 0; i < MAX_BULLETS; i++) {
        Bullet *b = &state->bullets[i];
        if (!b->alive)
            continue;
        b->x += b->dir > 0 ? BULLET_SPEED : -BULLET_SPEED;
        if (--b->life == 0 || b->x < 0 || b->x > FIX(state->level_width)) {
            retire_bullet(b);
            continue;
        }
        if (NGTilemapGetCollision(state->tilemap, b->x, b->y) & NG_TILE_SOLID) {
            spawn_sparks(b->x, b->y, 4, NGPAL_BALL_YELLOW, 0);
            trigger_impact_flash(b->x, b->y, 0);
            retire_bullet(b);
            continue;
        }
        NGActorSetPos(b->actor, b->x, b->y);
    }

    if (state->charge_shot.alive) {
        ChargeShot *cs = &state->charge_shot;
        cs->x += cs->dir > 0 ? CHARGE_SHOT_SPEED : -CHARGE_SHOT_SPEED;
        if (--cs->life == 0 || cs->x < 0 || cs->x > FIX(state->level_width)) {
            retire_charge_shot();
        } else if (NGTilemapGetCollision(state->tilemap, cs->x, cs->y) & NG_TILE_SOLID) {
            spawn_sparks(cs->x, cs->y, 5, NGPAL_CHARGE_FX, 1);
            trigger_impact_flash(cs->x, cs->y, 1);
            NGCameraShake(4, 8);
            retire_charge_shot();
        } else {
            NGActorSetPos(cs->actor, cs->x, cs->y);
        }
    }

    for (u8 i = 0; i < MAX_ENEMY_BOLTS; i++) {
        EnemyBolt *eb = &state->enemy_bolts[i];
        if (!eb->alive)
            continue;
        eb->x += eb->dir > 0 ? ENEMY_BOLT_SPEED : -ENEMY_BOLT_SPEED;
        if (--eb->life == 0 || eb->x < 0 || eb->x > FIX(state->level_width)) {
            retire_enemy_bolt(eb);
            continue;
        }
        if (NGTilemapGetCollision(state->tilemap, eb->x, eb->y) & NG_TILE_SOLID) {
            spawn_sparks(eb->x, eb->y, 4, NGPAL_BALL_RED, 0);
            retire_enemy_bolt(eb);
            continue;
        }
        NGActorSetPos(eb->actor, eb->x, eb->y);
    }
}

static void walker_flash(Walker *w) {
    w->flash = HIT_FLASH_FRAMES;
    NGPalQueueSet(w->pal, FLASH_WHITE_PAL);
}

static void walker_update_death(Walker *w) {
    w->die_timer--;
    u8 period = (w->die_timer > DEATH_FRAMES / 2) ? 4 : 2;
    NGActorSetVisible(w->actor, (u8)((w->die_timer / period) & 1));
    if (w->die_timer == 0) {
        NGActorRemoveFromScene(w->actor);
        w->in_scene = 0;
        w->alive = 0;
    }
}

static void update_walkers(void) {
    s16 cam_x = FIX_INT(NGCameraGetX());
    for (u8 i = 0; i < MAX_WALKERS; i++) {
        Walker *w = &state->walkers[i];
        if (!w->alive)
            continue;

        if (w->dying) {
            walker_update_death(w);
            continue;
        }

        if (w->flash && --w->flash == 0) {
            NGPalQueueSet(w->pal, state->walker_amb);
            w->lit = 1;
        }

        s16 wx = FIX_INT(w->x);
        s16 px = FIX_INT(state->player_x);
        s16 dist_x = (s16)(px - wx);
        s16 abs_dx = (dist_x < 0) ? (s16)-dist_x : dist_x;
        u8 on_screen = (wx >= (s16)(cam_x - 32) && wx <= (s16)(cam_x + 368));

        /* Enemy plasma cannon telegraph -> fire crimson orb! */
        if (w->telegraph > 0) {
            w->telegraph--;
            /* Emit bright warning muzzle spark while telegraphing */
            s16 sx, sy;
            fixed mx = w->x + (w->dir > 0 ? FIX(20) : FIX(-20));
            fixed my = w->y - FIX(20);
            NGCameraWorldToScreen(mx, my, &sx, &sy);
            u8 sh = (u8)(6 + ((w->telegraph & 3u) << 1));
            NGSpriteBatchPushScaled((s16)(sx - 8), (s16)(sy - 8),
                                    NGVisualAsset_enemy_bolt.tilemap[0], NGPAL_ENEMY_BOLT, sh,
                                    (u8)(sh << 4));
            if (w->telegraph == 0 && state->player_die_timer == 0) {
                fire_enemy_bolt(w);
            }
        } else {
            w->x += w->dir > 0 ? WALKER_SPEED : -WALKER_SPEED;
            if (w->x > w->home_x + WALKER_RANGE) {
                w->dir = -1;
            } else if (w->x < w->home_x - WALKER_RANGE) {
                w->dir = 1;
            }

            if (on_screen && state->player_die_timer == 0 && abs_dx < 230 && abs_dx > 34) {
                if (w->fire_cd > 0) {
                    w->fire_cd--;
                } else {
                    w->dir = (dist_x >= 0) ? 1 : -1;
                    w->telegraph = 20;
                    w->fire_cd = (u8)(95 + (NGRand8() & 31u));
                }
            }
        }

        NGActorSetHFlip(w->actor, w->dir < 0);
        NGActorSetPos(w->actor, w->x, w->y);
    }
}

static void update_sparks(void) {
    u32 bullet_tile = NGVisualAsset_bullet.tilemap[0];
    u32 fx_tile = NGVisualAsset_charge_fx.tilemap[0];
    for (u8 i = 0; i < MAX_SPARKS; i++) {
        HitSpark *s = &state->sparks[i];
        if (s->life == 0)
            continue;
        s->x += s->vx;
        s->y += s->vy;
        s->vy += FIX(0.20);
        s->life--;
        if (s->life == 0)
            continue;

        s16 sx, sy;
        NGCameraWorldToScreen(s->x, s->y, &sx, &sy);
        u8 sh = (u8)(4 + s->life);
        if (sh > 15)
            sh = 15;
        u8 sv = (u8)(sh << 4);
        NGSpriteBatchPushScaled((s16)(sx - 8), (s16)(sy - 8), s->use_fx ? fx_tile : bullet_tile,
                                s->pal, sh, sv);
    }
}

/* Render swirling charge-up energy particles converging into rifle & full-charge aura! */
static void draw_charge_vfx(void) {
    if (state->charge_timer < CHARGE_START_FRAMES || state->player_die_timer > 0)
        return;

    fixed mx, my;
    get_muzzle_pos(&mx, &my);
    s16 sx, sy;
    NGCameraWorldToScreen(mx, my, &sx, &sy);

    u32 star_tile = NGVisualAsset_charge_fx.tilemap[0];
    u32 flare_tile = NGVisualAsset_charge_fx.tilemap[1];

    if (state->charge_timer >= CHARGE_FULL_FRAMES) {
        /* FULL CHARGE: crackling orbiting neon-cyan/violet halo + pulsing muzzle star! */
        u8 pulse = (u8)((state->frame >> 1) & 3u);
        u8 core_sh = (u8)(11 + pulse);
        NGSpriteBatchPushScaled((s16)(sx - 8), (s16)(sy - 8), flare_tile, NGPAL_CHARGE_FX, core_sh,
                                (u8)(core_sh << 4));

        /* 3 tightly orbiting energy flares spiraling around the commando & rifle */
        s16 hx = (s16)(sx - (state->facing > 0 ? 18 : -18));
        s16 hy = (s16)(sy + 2);
        for (u8 i = 0; i < 3; i++) {
            angle_t a = (angle_t)((state->frame * 9u) + (i * 85u));
            s16 ox = (s16)((NGCos(a) * 18) >> 16);
            s16 oy = (s16)((NGSin(a) * 20) >> 16);
            u8 sh = (u8)(7 + ((i + (state->frame >> 2)) & 3u));
            u32 t = ((i & 1u) == 0) ? star_tile : flare_tile;
            NGSpriteBatchPushScaled((s16)(hx + ox - 8), (s16)(hy + oy - 8), t, NGPAL_CHARGE_FX, sh,
                                    (u8)(sh << 4));
        }
    } else {
        /* CHARGING: 3 swirling electric-cyan energy orbs pulling inward into the barrel! */
        u8 prog = (u8)(state->charge_timer - CHARGE_START_FRAMES);
        u8 core_sh = (u8)(4 + (prog >> 2));
        if (core_sh > 11)
            core_sh = 11;
        NGSpriteBatchPushScaled((s16)(sx - 8), (s16)(sy - 8), star_tile, NGPAL_CHARGE_FX, core_sh,
                                (u8)(core_sh << 4));

        for (u8 i = 0; i < 3; i++) {
            u8 cycle = (u8)((state->frame * 3u + i * 21u) & 63u);
            s16 rad = (s16)(26 - ((cycle * 22) >> 6));
            angle_t a = (angle_t)(cycle * 4u + i * 85u);
            s16 ox = (s16)((NGCos(a) * rad) >> 16);
            s16 oy = (s16)((NGSin(a) * rad) >> 16);
            u8 sh = (u8)(5 + (cycle >> 4));
            NGSpriteBatchPushScaled((s16)(sx + ox - 8), (s16)(sy + oy - 8), star_tile,
                                    NGPAL_CHARGE_FX, sh, (u8)(sh << 4));
        }
    }
}

static void defeat_walker(Walker *w) {
    w->dying = 1;
    w->die_timer = DEATH_FRAMES;
    w->telegraph = 0;
    NGPalQueueSet(w->pal, FLASH_WHITE_PAL);
    spawn_sparks(w->x, w->y - FIX(22), 6, NGPAL_BALL_YELLOW, 0);
    trigger_impact_flash(w->x, w->y - FIX(22), 1);
    state->copper_wave = SKY_BANDS;
    state->copper_wave_color = 1; /* golden victory burst */
    state->copper_dirty = 1;
    NGCameraShake(4, 10);
    state->defeated++;
    if (state->defeated >= MAX_WALKERS) {
        state->stage_cleared = 1;
    }
    NGSfxPlay(NGSFX_BALL_HIT);
    draw_hud();
}

static void walker_take_hit(Walker *w, s8 dir, u8 dmg, u8 is_charge) {
    fixed kb = is_charge ? CHARGE_KNOCKBACK : HIT_KNOCKBACK;
    w->x += dir > 0 ? kb : -kb;
    if (w->x > w->home_x + WALKER_RANGE)
        w->x = w->home_x + WALKER_RANGE;
    else if (w->x < w->home_x - WALKER_RANGE)
        w->x = w->home_x - WALKER_RANGE;
    NGActorSetPos(w->actor, w->x, w->y);

    if (w->hp <= dmg) {
        w->hp = 0;
        defeat_walker(w);
        return;
    }
    w->hp = (u8)(w->hp - dmg);
    spawn_sparks(w->x, w->y - FIX(22), is_charge ? 5 : 3,
                 is_charge ? NGPAL_CHARGE_FX : NGPAL_BALL_WHITE, is_charge);
    trigger_impact_flash(w->x, w->y - FIX(22), is_charge);
    if (is_charge) {
        NGCameraShake(3, 8);
    }
    walker_flash(w);
    NGSfxPlay(NGSFX_BALL_HIT);
}

static void resolve_hits(void) {
    if (state->player_die_timer > 0)
        return;

    s16 px = FIX_INT(state->player_x);
    s16 py = FIX_INT(state->player_y);
    NGRect player_box = {(s16)(px - 9), (s16)(py - 18), 18, 36};

    /* 1. Enemy crimson plasma bolts hitting player -> 1-hit level restart! */
    for (u8 i = 0; i < MAX_ENEMY_BOLTS; i++) {
        EnemyBolt *eb = &state->enemy_bolts[i];
        if (!eb->alive)
            continue;
        s16 ex = FIX_INT(eb->x);
        s16 ey = FIX_INT(eb->y);
        if (ex < (s16)(px - 24) || ex > (s16)(px + 24))
            continue;
        NGRect ebox = {(s16)(ex - 5), (s16)(ey - 5), 10, 10};
        if (NGRectOverlap(&player_box, &ebox, 0)) {
            retire_enemy_bolt(eb);
            trigger_player_hit();
            return;
        }
    }

    /* 2. Player shots, mega charge blast, stomp, and 1-hit mech body contact */
    for (u8 i = 0; i < MAX_WALKERS; i++) {
        Walker *w = &state->walkers[i];
        if (!w->alive || w->dying)
            continue;

        /* Charged Mega Blast strike (4 dmg!) */
        if (state->charge_shot.alive) {
            fixed cdx = state->charge_shot.x - w->x;
            if (cdx >= FIX(-44) && cdx <= FIX(44)) {
                if (NGCombatStrike(state->charge_shot.actor, w->actor, 0) == NG_STRIKE_HIT) {
                    walker_take_hit(w, state->charge_shot.dir, CHARGE_SHOT_DMG, 1);
                    retire_charge_shot();
                    if (w->dying)
                        continue;
                }
            }
        }

        /* Standard plasma bolt strikes (1 dmg) */
        for (u8 j = 0; j < MAX_BULLETS; j++) {
            Bullet *b = &state->bullets[j];
            if (!b->alive)
                continue;
            fixed bdx = b->x - w->x;
            if (bdx < FIX(-36) || bdx > FIX(36))
                continue;
            if (NGCombatStrike(b->actor, w->actor, 0) == NG_STRIKE_HIT) {
                walker_take_hit(w, b->dir, 1, 0);
                retire_bullet(b);
                break;
            }
        }
        if (w->dying)
            continue;

        fixed pdx = state->player_x - w->x;
        if (pdx < FIX(-44) || pdx > FIX(44))
            continue;

        /* Stomp on hazard-striped top hatch while falling (3 dmg + bounce!) */
        NGRect stomp;
        if (state->player_vel_y > 0 && NGActorGetBox(w->actor, NG_BOX_USER1, 0, &stomp)) {
            NGRect feet = {(s16)(px - 8), (s16)(py + 12), 16, 12};
            if (NGRectOverlap(&feet, &stomp, 0)) {
                walker_take_hit(w, (pdx >= 0) ? -1 : 1, STOMP_DMG, 0);
                state->player_vel_y =
                    NGInputHeld(NG_PLAYER_1, NG_BTN_B) ? STOMP_BOUNCE_HELD : STOMP_BOUNCE;
                state->jumping = 1;
                continue;
            }
        }

        /* Touching enemy mech body -> 1-hit defeat & level restart! */
        NGRect body;
        if (NGActorGetBox(w->actor, NG_BOX_BODY, 0, &body) &&
            NGRectOverlap(&player_box, &body, 0)) {
            trigger_player_hit();
            return;
        }
    }
}

static u8 obj_in_light_range(const NGDynLightWorld *world, s16 ox, s16 oy) {
    for (u8 i = 0; i < NG_DYNLIGHT_MAX; i++) {
        const NGDynLight *l = &world->lights[i];
        if (!l->active)
            continue;
        if (l->radius == 0)
            return 1;
        u16 eff_rad = (u16)(l->radius - (l->radius >> 3));
        s16 dx = (s16)(l->x - ox);
        if (dx < 0)
            dx = (s16)-dx;
        s16 dy = (s16)(l->y - oy);
        if (dy < 0)
            dy = (s16)-dy;
        if ((u16)dx >= eff_rad || (u16)dy >= eff_rad)
            continue;
        s16 vz = (l->z < 0) ? (s16)-l->z : l->z;
        if ((u16)vz >= eff_rad)
            continue;
        u32 d2 =
            NGMulu16((u16)dx, (u16)dx) + NGMulu16((u16)dy, (u16)dy) + NGMulu16((u16)vz, (u16)vz);
        if (d2 < NGMulu16(eff_rad, eff_rad))
            return 1;
    }
    return 0;
}

/* Build NeoCopper per-scanline twilight sky gradient + interactive shockwave bands.
 * Skips rebuild entirely when sky is static so NeoCopper costs 0 scanlines of CPU! */
static void build_sky_copper(void) {
    u8 full_charge =
        (state->charge_timer >= CHARGE_FULL_FRAMES && state->player_die_timer == 0) ? 1u : 0u;
    if (state->copper_wave == 0) {
        if (!full_charge && !state->copper_dirty) {
            return;
        }
        /* Align full-charge horizon shimmer rebuilds with phase 3 (non-tilemap frame) */
        if (full_charge && !state->copper_dirty && state->light_phase != 0u) {
            return;
        }
    } else if (!state->copper_dirty && state->light_phase != 0u) {
        return;
    }
    /* Keep copper_dirty=1 when full_charge ends so static twilight restores cleanly once */
    state->copper_dirty = full_charge ? 1u : 0u;

    NGCopperBegin(&state->copper, 0, NG_COPPER_RESET_PALBANK | NG_COPPER_RESET_SHADOW);

    u8 wave_band = 0xFF;
    if (state->copper_wave > 0) {
        wave_band = (u8)(SKY_BANDS - state->copper_wave);
    }

    for (u8 b = 0; b < SKY_BANDS; b++) {
        u16 col = SKY_GRADIENT[b];

        /* Interactive shockwave sweep across sky on Mega-Blast / Kill / Player Hit */
        if (wave_band != 0xFF) {
            s16 dist = (s16)b - (s16)wave_band;
            if (dist < 0)
                dist = (s16)-dist;
            if (dist <= 1) {
                if (state->copper_wave_color == 0) {
                    /* Electric cyan-violet mega plasma shockwave */
                    col = (dist == 0) ? NG_RGB8(120, 245, 255) : NG_RGB8(70, 120, 220);
                } else if (state->copper_wave_color == 1) {
                    /* Golden-magenta mech kill flash */
                    col = (dist == 0) ? NG_RGB8(255, 215, 110) : NG_RGB8(190, 90, 140);
                } else {
                    /* Crimson hit alarm scanline wipe */
                    col = (dist == 0) ? NG_RGB8(255, 48, 64) : NG_RGB8(170, 24, 48);
                }
            }
        } else if (full_charge && b >= 8 && b <= 12) {
            /* Subtle electric-cyan horizon shimmer while holding full charge */
            if (((b + (state->frame >> 2)) & 3u) == 0) {
                col = NG_RGB8(72, 168, 224);
            }
        }

        NGCopperSetBackdrop(&state->copper, col);
        NGCopperAdvanceLines(&state->copper, SKY_BAND_LINES);
    }

    NGCopperCommit(&state->copper);
}

/* Priority-scheduled 3D dynamic lighting combining Mega Charge Shot, Charge Aura,
 * golden player shots, crimson enemy bolts, and diverse colored wall lamps/LEDs! */
static void update_dynamic_lighting(void) {
    NGDynLightWorld lworld;
    NGDynLightWorldInit(&lworld, AMB_R, AMB_G, AMB_B);

    u8 slot = 0;
    s16 cam_x = FIX_INT(NGCameraGetX());
    s16 cam_cx = (s16)(cam_x + 160);

    /* 1. Highest priority: Active Charged Mega-Blast (blazing electric cyan-violet!) */
    if (state->charge_shot.alive && slot < MAX_FRAME_LIGHTS) {
        u8 pulse = (u8)((state->frame & 4u) ? 31 : 22);
        NGDynLightSetPoint(&lworld, slot++, FIX_INT(state->charge_shot.x),
                           FIX_INT(state->charge_shot.y), 20, pulse, 31, 31, CHARGE_LIGHT_RADIUS);
    }

    /* 2. Transient impact flash (electric cyan for charged blast, fiery gold for normal) */
    if (state->impact_flash > 0 && slot < MAX_FRAME_LIGHTS) {
        u8 f = state->impact_flash;
        if (state->impact_is_charge) {
            NGDynLightSetPoint(&lworld, slot++, state->impact_x, state->impact_y, 22, 18, 31, 31,
                               (u16)(62 + f * 3));
        } else {
            NGDynLightSetPoint(&lworld, slot++, state->impact_x, state->impact_y, 24, 31, 22, 8,
                               (u16)(56 + f * 2));
        }
        state->impact_flash--;
    }

    /* 3. Rifle charge-up & FULL CHARGE aura light (distinct cyan-violet color & stronger!) */
    if (state->charge_timer >= CHARGE_START_FRAMES && state->player_die_timer == 0 &&
        slot < MAX_FRAME_LIGHTS) {
        fixed mx, my;
        get_muzzle_pos(&mx, &my);
        if (state->charge_timer >= CHARGE_FULL_FRAMES) {
            /* Alternate blazing electric-cyan and neon-violet at full charge */
            u8 alt = (u8)((state->frame >> 2) & 1u);
            NGDynLightSetPoint(&lworld, slot++, FIX_INT(mx), FIX_INT(my), 20, alt ? 28 : 14,
                               alt ? 18 : 31, 31, CHARGE_LIGHT_RADIUS);
        } else {
            u8 prog = (u8)(state->charge_timer - CHARGE_START_FRAMES);
            u8 lg = (u8)(12 + (prog >> 1));
            u8 lb = (u8)(18 + (prog >> 1));
            if (lg > 28)
                lg = 28;
            if (lb > 31)
                lb = 31;
            NGDynLightSetPoint(&lworld, slot++, FIX_INT(mx), FIX_INT(my), 24, 4, lg, lb,
                               (u16)(48 + (prog >> 1)));
        }
    }

    /* 4. Flying player golden plasma bolts */
    for (u8 i = 0; i < MAX_BULLETS && slot < MAX_FRAME_LIGHTS; i++) {
        Bullet *b = &state->bullets[i];
        if (!b->alive)
            continue;
        u8 lr = 31, lg = 23, lb = 8;
        if (b->flash > 0) {
            lg = 29;
            lb = 18;
            b->flash--;
        }
        NGDynLightSetPoint(&lworld, slot++, FIX_INT(b->x), FIX_INT(b->y), BULLET_LIGHT_Z, lr, lg,
                           lb, BULLET_LIGHT_RADIUS);
    }

    /* 5. Flying enemy crimson plasma bolts (cast menacing red light across walls!) */
    for (u8 i = 0; i < MAX_ENEMY_BOLTS && slot < MAX_FRAME_LIGHTS; i++) {
        EnemyBolt *eb = &state->enemy_bolts[i];
        if (!eb->alive)
            continue;
        NGDynLightSetPoint(&lworld, slot++, FIX_INT(eb->x), FIX_INT(eb->y), BULLET_LIGHT_Z, 31, 5,
                           14, ENEMY_LIGHT_RADIUS);
    }

    /* 6. Fill remaining light slots with nearest on-screen colored wall lamps & reactor LEDs! */
    u8 used_env = 0;
    while (slot < MAX_FRAME_LIGHTS) {
        u8 best_i = 0xFF;
        s16 best_dist = 240; /* viewport half-width + falloff margin */
        for (u8 i = 0; i < ENV_LIGHT_COUNT; i++) {
            if (used_env & (u8)(1u << i))
                continue;
            s16 d = (s16)(ENV_LIGHTS[i].x - cam_cx);
            if (d < 0)
                d = (s16)-d;
            if (d < best_dist) {
                best_dist = d;
                best_i = i;
            }
        }
        if (best_i == 0xFF)
            break;
        used_env |= (u8)(1u << best_i);
        const EnvLightDef *el = &ENV_LIGHTS[best_i];
        /* Gentle organic pulse using hardware LUT sine wave (75%..100% intensity) */
        angle_t ang = (angle_t)((state->frame * el->pulse_speed) + el->phase_off);
        s16 s = (s16)(NGSin(ang) >> 13);  /* -8..+8 */
        u16 scale = (u16)(28 + (s >> 1)); /* 24..32 */
        u8 r = (u8)((el->r * scale) >> 5);
        u8 g = (u8)((el->g * scale) >> 5);
        u8 b = (u8)((el->b * scale) >> 5);
        NGDynLightSetPoint(&lworld, slot++, el->x, el->y, 26, r, g, b, el->radius);
    }

    u8 force_refresh = state->lights_dirty;
    state->lights_dirty = 0;

    /* During hardware camera zoom transitions, impact screen shake, or restart
     * camera snaps, NGSceneDraw updates SCB registers across parallax + tilemap;
     * hold current lit palettes during those brief windows for locked 60 FPS! */
    u16 cur_scale = NGCameraGetScale();
    u8 zooming = (cur_scale != state->prev_cam_scale) ? 1u : 0u;
    state->prev_cam_scale = cur_scale;
    if (!force_refresh) {
        if (state->skip_light_frames > 0) {
            state->skip_light_frames--;
            return;
        }
        if (zooming || NGCameraIsShaking()) {
            return;
        }
    }

    /* Priority-scheduled 4-column interleaved lighting (at most 1 x 64px tilemap
     * span per frame, never overlapping actor lighting on the same frame!):
     * - Phases 0 & 2: prioritize the 4-col span containing the active Mega Blast,
     *   charge aura, or flying projectile (30 Hz tracking!), or advance round-robin.
     * - Phase 1: advance round-robin across all 6 x 4-col viewport spans (0..23).
     * - Phase 3: evaluate 48x48 hero & visible 48x48 assault mechs. */
    u8 phase = state->light_phase;
    state->light_phase = (u8)((phase + 1u) & 3u);

    if (force_refresh) {
        NGTilemapApplyDynLight2D(state->tilemap, &lworld, &NGDynLightMat_tiles_cyber,
                                 LIGHT_UPPER_REF_Y, LIGHT_LOWER_REF_Y);
    } else if (phase < 3u) {
        u8 start_col = 0;
        u8 use_prio = 0;
        if (phase != 1u) {
            s16 focus_x = -1;
            if (state->charge_shot.alive) {
                focus_x = FIX_INT(state->charge_shot.x);
            } else if (state->impact_flash > 0) {
                focus_x = state->impact_x;
            } else if (state->charge_timer >= CHARGE_START_FRAMES && state->player_die_timer == 0) {
                fixed mx, my;
                get_muzzle_pos(&mx, &my);
                focus_x = FIX_INT(mx);
            } else {
                for (u8 i = 0; i < MAX_BULLETS; i++) {
                    if (state->bullets[i].alive) {
                        focus_x = FIX_INT(state->bullets[i].x);
                        break;
                    }
                }
                if (focus_x < 0) {
                    for (u8 i = 0; i < MAX_ENEMY_BOLTS; i++) {
                        if (state->enemy_bolts[i].alive) {
                            focus_x = FIX_INT(state->enemy_bolts[i].x);
                            break;
                        }
                    }
                }
            }
            if (focus_x >= cam_x && focus_x < (s16)(cam_x + (LIGHT_ZONE_COLS * 16))) {
                u8 rel_col = (u8)((focus_x - cam_x) >> 4);
                start_col = (u8)(rel_col & (u8)~3u);
                if (start_col + 4u > LIGHT_ZONE_COLS) {
                    start_col = (u8)(LIGHT_ZONE_COLS - 4u);
                }
                use_prio = 1;
            }
        }
        if (!use_prio) {
            start_col = (u8)(state->light_rr * 4u);
            state->light_rr = (u8)((state->light_rr >= 5u) ? 0u : (state->light_rr + 1u));
        }
        NGTilemapApplyDynLight2DSlice(state->tilemap, &lworld, &NGDynLightMat_tiles_cyber,
                                      LIGHT_UPPER_REF_Y, LIGHT_LOWER_REF_Y, start_col, 4u);
    }

    if (force_refresh || phase == 3u) {
        if (state->player_die_timer == 0) {
            s16 px = FIX_INT(state->player_x);
            s16 py = FIX_INT(state->player_y);
            if (obj_in_light_range(&lworld, px, py)) {
                NGDynLightApplyPreppedFlipped(&lworld, &state->hero_prep, px, py,
                                              NGPAL_TILEMAP_HERO, state->facing < 0, 0);
                state->hero_lit = 1;
            } else if (state->hero_lit || force_refresh) {
                NGPalQueueSet(NGPAL_TILEMAP_HERO, state->hero_amb);
                state->hero_lit = 0;
            }
        }

        for (u8 i = 0; i < MAX_WALKERS; i++) {
            Walker *w = &state->walkers[i];
            if (!w->alive || w->dying || w->flash > 0)
                continue;
            s16 wx = FIX_INT(w->x);
            s16 wy = (s16)(FIX_INT(w->y) - 24);
            u8 on_screen = (wx >= (s16)(cam_x - 40) && wx <= (s16)(cam_x + 370));
            if (on_screen && obj_in_light_range(&lworld, wx, wy)) {
                NGDynLightApplyPreppedFlipped(&lworld, &state->walker_prep, wx, wy, w->pal,
                                              w->dir < 0, 0);
                w->lit = 1;
            } else if (w->lit || force_refresh) {
                NGPalQueueSet(w->pal, state->walker_amb);
                w->lit = 0;
            }
        }
    }
}

/* Smooth cinematic hardware zoom (wide scenic view outdoors, tight combat indoors!) */
static void update_camera_zoom(void) {
    u16 target_scale = ZOOM_CLOSE;
    if (state->zoom_kick_timer > 0) {
        state->zoom_kick_timer--;
        target_scale = ZOOM_CLOSE;
    } else if (state->zoom_mode == ZOOM_MODE_WIDE) {
        target_scale = ZOOM_WIDE;
    } else if (state->zoom_mode == ZOOM_MODE_CLOSE) {
        target_scale = ZOOM_CLOSE;
    } else {
        /* Auto cinematic zoom: pull back on open Neo-Tokyo plazas, zoom in inside hallways! */
        s16 px = FIX_INT(state->player_x);
        s16 py = FIX_INT(state->player_y);
        u8 outdoors = (px < 184) || (px > 568 && px < 800) || (py < 92);
        target_scale = outdoors ? ZOOM_WIDE : ZOOM_CLOSE;
    }
    NGCameraSetTargetScale(target_scale);
}

void TilemapDemoInit(void) {
    state = NG_ARENA_ALLOC(&ng_arena_state, TilemapDemoState);
    state->copper_buf0 = NG_ARENA_ALLOC_ARRAY(&ng_arena_state, NGCopperCmd, COPPER_BUF_CAP);
    state->copper_buf1 = NG_ARENA_ALLOC_ARRAY(&ng_arena_state, NGCopperCmd, COPPER_BUF_CAP);
    NGCopperListInit(&state->copper, state->copper_buf0, state->copper_buf1, COPPER_BUF_CAP);

    state->switch_target = 0;
    state->menu_open = 0;
    state->show_boxes = 0;
    state->zoom_mode = ZOOM_MODE_AUTO;
    state->frame = 0;
    state->boot_frames = 5;

    NGCameraSetPos(0, FIX(32));
    NGCameraSetScale(ZOOM_WIDE);
    NGCameraSetTargetScale(ZOOM_WIDE);

    /* Vibrant Neo-Tokyo neon skyline parallax behind the NeoCopper twilight sky gradient */
    state->city_bg = NGParallaxCreate(&NGVisualAsset_middle_layer, NG_PARALLAX_WIDTH_INFINITE, 0,
                                      FIX(0.30), FIX(0.14));
    NGParallaxAddToScene(state->city_bg, 0, 76, 0);

    /* Non-grid sculpted 64x16 cyberpunk tilemap with 24 x 16px x 2-band smooth dynamic lighting */
    state->tilemap = NGTilemapCreate(&NGTilemapAsset_tilemap_cyber_level);
    NGTilemapSetZonePalettes(state->tilemap, NGPAL_TILES_CYBER, LIGHT_ZONE_COLS,
                             LIGHT_ZONE_WIDTH_TILES);
    NGTilemapSetZoneSplit(state->tilemap, LIGHT_ZONE_SPLIT_ROW);
    NGTilemapAddToScene(state->tilemap, 0, 0, 2);
    NGTilemapGetDimensions(state->tilemap, &state->level_width, &state->level_height);

    /* 4 large decorative AAA landmark set-pieces across the stage (1 visible per zone) */
    state->prop_dropship = NGActorCreate(&NGVisualAsset_prop_dropship);
    NGActorSetAnchor(state->prop_dropship, NG_ANCHOR_BOTTOM);
    NGActorAddToScene(state->prop_dropship, FIX(96), FIX(GROUND_Y), 4);

    state->prop_statue = NGActorCreate(&NGVisualAsset_prop_statue);
    NGActorSetAnchor(state->prop_statue, NG_ANCHOR_BOTTOM);
    NGActorAddToScene(state->prop_statue, FIX(400), FIX(GROUND_Y), 4);

    state->prop_kiosk = NGActorCreate(&NGVisualAsset_prop_kiosk);
    NGActorSetAnchor(state->prop_kiosk, NG_ANCHOR_BOTTOM);
    NGActorAddToScene(state->prop_kiosk, FIX(712), FIX(GROUND_Y - 16), 4);

    state->prop_crystal = NGActorCreate(&NGVisualAsset_prop_crystal);
    NGActorSetAnchor(state->prop_crystal, NG_ANCHOR_CENTER);
    NGActorAddToScene(state->prop_crystal, FIX(956), FIX(168), 4);

    /* Pre-bake lively twilight ambient + normal-map LUTs for tileset, 48x48 hero & mechs */
    {
        NGDynLightWorld amb_world;
        NGDynLightWorldInit(&amb_world, AMB_R, AMB_G, AMB_B);
        NGDynLightComputeAmbient(&amb_world, &NGDynLightMat_tiles_cyber, state->tiles_amb);
        NGDynLightComputeAmbient(&amb_world, &NGDynLightMat_tilemap_hero, state->hero_amb);
        NGDynLightComputeAmbient(&amb_world, &NGDynLightMat_tilemap_walker, state->walker_amb);
        NGDynLightPrepMaterial(&NGDynLightMat_tilemap_hero, &state->hero_prep);
        NGDynLightPrepMaterial(&NGDynLightMat_tilemap_walker, &state->walker_prep);
    }

    /* 48x48 animated normal-mapped cyber-hunter hero */
    state->player = NGActorCreate(&NGVisualAsset_tilemap_hero);
    NGActorSetAnchor(state->player, NG_ANCHOR_BOTTOM);
    NGActorAddToScene(state->player, FIX(SPAWN_X), FIX(SPAWN_Y) + PLAYER_HALF_H + FIX(1), 10);

    NGCameraTrackActor(state->player);
    NGCameraSetDeadzone(64, 32);
    NGCameraSetFollowSpeed(FIX(0.16));
    NGCameraSetBounds(state->level_width, state->level_height);

    /* Pause menu */
    state->menu = NGMenuCreateDefault(&ng_arena_state, 10);
    NGSceneMenuInit(&state->scene_menu, state->menu, "CYBER SHOWCASE");
    NGSceneMenuAddAction(&state->scene_menu, ACT_RESUME, "Resume");
    NGSceneMenuAddAction(&state->scene_menu, ACT_RESTART, "Restart Level");
    NGSceneMenuBuild(&state->scene_menu);
    NGMenuSetDefaultSounds(state->menu);
    NGEngineSetActiveMenu(state->menu);

    /* Player golden plasma bolts */
    for (u8 i = 0; i < MAX_BULLETS; i++) {
        Bullet *b = &state->bullets[i];
        b->actor = NGActorCreate(&NGVisualAsset_bullet);
        NGActorSetAnchor(b->actor, NG_ANCHOR_CENTER);
        NGActorAddToScene(b->actor, FIX(-64), FIX(-64), 11);
        NGActorSetVisible(b->actor, 0);
        b->alive = 0;
    }

    /* Player 32x32 animated Mega Charge Blast */
    state->charge_shot.actor = NGActorCreate(&NGVisualAsset_charge_shot);
    NGActorSetAnchor(state->charge_shot.actor, NG_ANCHOR_CENTER);
    NGActorSetAnimByName(state->charge_shot.actor, "fly");
    NGActorAddToScene(state->charge_shot.actor, FIX(-64), FIX(-64), 12);
    NGActorSetVisible(state->charge_shot.actor, 0);
    state->charge_shot.alive = 0;

    /* Enemy 16x16 animated crimson plasma orbs */
    for (u8 i = 0; i < MAX_ENEMY_BOLTS; i++) {
        EnemyBolt *eb = &state->enemy_bolts[i];
        eb->actor = NGActorCreate(&NGVisualAsset_enemy_bolt);
        NGActorSetAnchor(eb->actor, NG_ANCHOR_CENTER);
        NGActorSetAnimByName(eb->actor, "pulse");
        NGActorAddToScene(eb->actor, FIX(-64), FIX(-64), 11);
        NGActorSetVisible(eb->actor, 0);
        eb->alive = 0;
    }

    /* Three 48x48 heavily armored shooting Assault Mechs */
    for (u8 i = 0; i < MAX_WALKERS; i++) {
        Walker *w = &state->walkers[i];
        w->pal = (u8)(NGPAL_TILEMAP_WALKER + i);
        w->actor = NGActorCreate(&NGVisualAsset_tilemap_walker);
        NGActorSetAnchor(w->actor, NG_ANCHOR_BOTTOM);
        w->in_scene = 0;
    }

    /* Distinct fix palettes for Charge MAX HUD + debug hitboxes */
    NGPalSetColor(1, 1, NG_COLOR_RED);
    NGPalSetColor(1, 2, NG_COLOR_BLACK);
    NGPalSetColor(2, 1, NG_COLOR_GREEN);
    NGPalSetColor(2, 2, NG_COLOR_BLACK);
    NGPalSetColor(3, 1, NG_COLOR_CYAN);
    NGPalSetColor(3, 2, NG_COLOR_BLACK);
    NGDebugSetBoxPalette(NG_BOX_HIT, 1);
    NGDebugSetBoxPalette(NG_BOX_HURT, 2);
    NGDebugSetBoxPalette(NG_BOX_USER1, 3);

    NGTextPrint(NGFixLayoutOffset(NG_ALIGN_LEFT, NG_ALIGN_TOP, 1, 1), 0, "NEO-TOKYO SHOWCASE");
    NGTextPrint(NGFixLayoutOffset(NG_ALIGN_LEFT, NG_ALIGN_BOTTOM, 1, 0), 0,
                "A:FIRE/HOLD CHG B:JUMP D:ZOOM");

    reset_level_state();
    state->lights_dirty = 1;
    update_dynamic_lighting();
    build_sky_copper();

    NGDebugSetEnabled(1);
    NGDebugResetPeaks();
    NGSongPlay(NGSONG_DOWNTOWN);
}

u8 TilemapDemoUpdate(void) {
    if (NGInputPressed(NG_PLAYER_1, NG_BTN_START)) {
        if (state->menu_open) {
            NGMenuHide(state->menu);
            set_menu_open(0);
        } else {
            NGSceneMenuReset(&state->scene_menu);
            NGMenuShow(state->menu);
            set_menu_open(1);
        }
    }

    NGMenuUpdate(state->menu);

    if (state->menu_open) {
        NGSceneMenuEvent ev = NGSceneMenuUpdate(&state->scene_menu);

        if (ev.kind == NG_SCENE_MENU_SWITCH) {
            NGMenuHide(state->menu);
            set_menu_open(0);
            state->switch_target = ev.scene;
        } else if (ev.kind == NG_SCENE_MENU_CLOSED) {
            NGMenuHide(state->menu);
            set_menu_open(0);
        } else if (ev.kind == NG_SCENE_MENU_ACTION) {
            if (ev.action == ACT_RESUME) {
                NGMenuHide(state->menu);
                set_menu_open(0);
            } else if (ev.action == ACT_RESTART) {
                NGMenuHide(state->menu);
                set_menu_open(0);
                reset_level_state();
            }
        }
        build_sky_copper();
        return state->switch_target;
    }

    state->frame++;
    if (state->copper_wave > 0 && state->light_phase == 3u) {
        state->copper_wave = (state->copper_wave > 2u) ? (u8)(state->copper_wave - 2u) : 0u;
        if (state->copper_wave == 0) {
            state->copper_dirty = 1;
        }
    }

    if (state->boot_frames > 0) {
        state->boot_frames--;
        if (state->boot_frames == 0) {
            NGDebugResetPeaks();
        }
    }
    if (state->show_boxes) {
        NGDebugDrawHUD(27);
    }

    /* Cull off-screen landmark props & gently float the giant arcane reactor crystal */
    s16 cam_x_now = FIX_INT(NGCameraGetX());
    NGActorSetVisible(state->prop_dropship, (cam_x_now < 200) ? 1 : 0);
    NGActorSetVisible(state->prop_statue, (cam_x_now > 16 && cam_x_now < 520) ? 1 : 0);
    NGActorSetVisible(state->prop_kiosk, (cam_x_now > 310 && cam_x_now < 840) ? 1 : 0);
    u8 crys_vis = (cam_x_now > 560) ? 1 : 0;
    NGActorSetVisible(state->prop_crystal, crys_vis);
    if (crys_vis) {
        s16 crystal_bob = (s16)((NGSin((angle_t)(state->frame * 3u)) * 5) >> 16);
        NGActorSetPos(state->prop_crystal, FIX(956), FIX((s16)(166 + crystal_bob)));
    }

    /* One-hit defeat freeze/flash -> clean instant level restart! */
    if (state->player_die_timer > 0) {
        state->player_die_timer--;
        NGActorSetVisible(state->player, (u8)((state->player_die_timer >> 1) & 1u));
        update_sparks();
        update_dynamic_lighting();
        build_sky_copper();
        if (state->player_die_timer == 0) {
            reset_level_state();
        }
        return state->switch_target;
    }

    if (NGInputPressed(NG_PLAYER_1, NG_BTN_C)) {
        state->show_boxes = !state->show_boxes;
        if (!state->show_boxes) {
            NGDebugClearBoxes();
            NGFixClear(0, 27, NG_FIX_WIDTH, 1);
        }
    }
    if (NGInputPressed(NG_PLAYER_1, NG_BTN_D)) {
        state->zoom_mode = (ZoomMode)((state->zoom_mode + 1) % ZOOM_MODE_COUNT);
    }

    /* Movement & facing */
    state->player_vel_x = 0;
    if (NGInputHeld(NG_PLAYER_1, NG_BTN_LEFT)) {
        state->player_vel_x = -PLAYER_SPEED;
        state->facing = -1;
    } else if (NGInputHeld(NG_PLAYER_1, NG_BTN_RIGHT)) {
        state->player_vel_x = PLAYER_SPEED;
        state->facing = 1;
    }

    /* Tap A: instant plasma shot. Hold A: charge Mega Plasma Buster -> release to blast! */
    if (NGInputPressed(NG_PLAYER_1, NG_BTN_A)) {
        fire_bullet();
        state->charge_timer = 1;
    } else if (NGInputHeld(NG_PLAYER_1, NG_BTN_A)) {
        if (state->charge_timer < 250) {
            state->charge_timer++;
        }
    } else {
        if (state->charge_timer >= CHARGE_FULL_FRAMES) {
            fire_charge_shot();
        }
        state->charge_timer = 0;
    }
    draw_charge_hud(0);

    /* Coyote time + 16-frame input buffer jump */
    if (state->on_ground) {
        state->coyote_timer = COYOTE_FRAMES;
    } else if (state->coyote_timer > 0) {
        state->coyote_timer--;
    }

    u8 can_jump = (state->on_ground || state->coyote_timer > 0);
    u8 want_jump = NGInputBufferedPress(NG_PLAYER_1, NG_BTN_B, JUMP_BUFFER_FRAMES);

    if (can_jump && want_jump) {
        state->player_vel_y = JUMP_FORCE;
        state->jumping = 1;
        state->coyote_timer = 0;
        NGInputConsumeBuffer(NG_PLAYER_1, NG_BTN_B);
        state->player_scale_x = 224;
        state->player_scale_y = NG_GRAPHIC_SCALE_ONE;
    }

    if (state->jumping && state->player_vel_y < 0 && !NGInputHeld(NG_PLAYER_1, NG_BTN_B)) {
        state->player_vel_y = FIX_MUL(state->player_vel_y, JUMP_CUT_MULT);
        state->jumping = 0;
    }
    if (state->player_vel_y >= 0) {
        state->jumping = 0;
    }

    state->player_vel_y += (state->player_vel_y < 0) ? GRAVITY_UP : GRAVITY_DOWN;
    if (state->player_vel_y > MAX_FALL_SPEED) {
        state->player_vel_y = MAX_FALL_SPEED;
    }

    u8 was_on_ground = state->on_ground;
    u8 col = NGTilemapResolveAABB(state->tilemap, &state->player_x, &state->player_y, PLAYER_HALF_W,
                                  PLAYER_HALF_H, &state->player_vel_x, &state->player_vel_y);
    state->on_ground = (col & NG_COLL_BOTTOM) ? 1 : 0;

    /* Pit safety restart */
    if (state->player_y > FIX(state->level_height + 24)) {
        trigger_player_hit();
    }

    if (!was_on_ground && state->on_ground) {
        state->player_scale_x = NG_GRAPHIC_SCALE_ONE;
        state->player_scale_y = 224;
    }

    if (state->player_scale_x < NG_GRAPHIC_SCALE_ONE) {
        state->player_scale_x += 6;
        if (state->player_scale_x > NG_GRAPHIC_SCALE_ONE)
            state->player_scale_x = NG_GRAPHIC_SCALE_ONE;
    }
    if (state->player_scale_y < NG_GRAPHIC_SCALE_ONE) {
        state->player_scale_y += 6;
        if (state->player_scale_y > NG_GRAPHIC_SCALE_ONE)
            state->player_scale_y = NG_GRAPHIC_SCALE_ONE;
    }

    if (state->player_x < PLAYER_HALF_W) {
        state->player_x = PLAYER_HALF_W;
    }
    fixed max_x = FIX(state->level_width) - PLAYER_HALF_W;
    if (state->player_x > max_x) {
        state->player_x = max_x;
    }

    if (state->shoot_pose_timer > 0) {
        state->shoot_pose_timer--;
    }
    if (!state->on_ground) {
        set_hero_anim(HERO_ANIM_JUMP);
    } else if (state->shoot_pose_timer > 0 || state->charge_timer >= CHARGE_FULL_FRAMES) {
        set_hero_anim(HERO_ANIM_SHOOT);
    } else if (state->player_vel_x != 0) {
        set_hero_anim(HERO_ANIM_WALK);
    } else {
        set_hero_anim(HERO_ANIM_IDLE);
    }

    NGActorSetHFlip(state->player, state->facing < 0);
    NGActorSetScale(state->player, state->player_scale_x, state->player_scale_y);
    NGActorSetPos(state->player, state->player_x, state->player_y + PLAYER_HALF_H + FIX(1));

    update_bullets();
    update_walkers();
    resolve_hits();
    update_sparks();
    draw_charge_vfx();
    update_camera_zoom();
    update_dynamic_lighting();
    build_sky_copper();

    if (state->show_boxes) {
        NGDebugClearBoxes();
        for (u8 i = 0; i < MAX_WALKERS; i++) {
            if (state->walkers[i].alive && !state->walkers[i].dying) {
                NGDebugDrawBoxes(state->walkers[i].actor, NG_BOX_HURT | NG_BOX_BODY | NG_BOX_USER1);
            }
        }
        for (u8 i = 0; i < MAX_BULLETS; i++) {
            if (state->bullets[i].alive) {
                NGDebugDrawBoxes(state->bullets[i].actor, NG_BOX_HIT);
            }
        }
        if (state->charge_shot.alive) {
            NGDebugDrawBoxes(state->charge_shot.actor, NG_BOX_HIT);
        }
        for (u8 i = 0; i < MAX_ENEMY_BOLTS; i++) {
            if (state->enemy_bolts[i].alive) {
                NGDebugDrawBoxes(state->enemy_bolts[i].actor, NG_BOX_HIT);
            }
        }
    }

    return state->switch_target;
}

void TilemapDemoCleanup(void) {
    NGCopperDisable();
    NGPalSetBank(0);
    NGPalSetShadow(0);
    NGMusicStop();
    NGDebugClearBoxes();
    NGDebugSetEnabled(0);
    NGFixClearAll();

    for (u8 i = 0; i < MAX_BULLETS; i++) {
        NGActorRemoveFromScene(state->bullets[i].actor);
        NGActorDestroy(state->bullets[i].actor);
    }
    NGActorRemoveFromScene(state->charge_shot.actor);
    NGActorDestroy(state->charge_shot.actor);

    for (u8 i = 0; i < MAX_ENEMY_BOLTS; i++) {
        NGActorRemoveFromScene(state->enemy_bolts[i].actor);
        NGActorDestroy(state->enemy_bolts[i].actor);
    }
    for (u8 i = 0; i < MAX_WALKERS; i++) {
        if (state->walkers[i].in_scene) {
            NGActorRemoveFromScene(state->walkers[i].actor);
        }
        NGActorDestroy(state->walkers[i].actor);
    }

    NGActorRemoveFromScene(state->prop_dropship);
    NGActorDestroy(state->prop_dropship);
    NGActorRemoveFromScene(state->prop_statue);
    NGActorDestroy(state->prop_statue);
    NGActorRemoveFromScene(state->prop_kiosk);
    NGActorDestroy(state->prop_kiosk);
    NGActorRemoveFromScene(state->prop_crystal);
    NGActorDestroy(state->prop_crystal);

    NGActorRemoveFromScene(state->player);
    NGActorDestroy(state->player);

    NGTilemapRemoveFromScene(state->tilemap);
    NGTilemapDestroy(state->tilemap);

    NGParallaxRemoveFromScene(state->city_bg);
    NGParallaxDestroy(state->city_bg);

    NGMenuDestroy(state->menu);
    NGCameraStopTracking();
    NGCameraSetBounds(0, 0);
    NGCameraSetPos(0, 0);
    NGCameraSetScale(NG_CAM_SCALE_100);
    NGCameraSetTargetScale(NG_CAM_SCALE_100);
    NGPalSetBackdrop(NG_COLOR_BLACK);
}
