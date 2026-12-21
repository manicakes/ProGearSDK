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
#include <scene.h>
#include <tilemap.h>
#include <camera.h>
#include <ng_palette.h>
#include <ng_color.h>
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

#define PLAYER_HALF_W FIX(6)
#define PLAYER_HALF_H FIX(12)
#define PLAYER_SPEED  FIX(2.2)

/* Tuned jump physics (inspired by Celeste/Hollow Knight) */
#define JUMP_FORCE         FIX(-6.5) /* Initial jump velocity */
#define GRAVITY_UP         FIX(0.35) /* Gravity while rising */
#define GRAVITY_DOWN       FIX(0.55) /* Gravity while falling (faster) */
#define JUMP_CUT_MULT      FIX(0.4)  /* Velocity multiplier when releasing jump early */
#define MAX_FALL_SPEED     FIX(10)   /* Terminal velocity */
#define COYOTE_FRAMES      6         /* Frames after leaving ground you can still jump */
#define JUMP_BUFFER_FRAMES 6         /* Frames before landing a jump press is remembered */

/* --- Hitbox & Dynamic Bullet Lighting Showcase -------------------------
 * A shoots glowing plasma bolts that act as real-time 3D point lights via
 * NGDynLight + NGTilemapSetZonePalettes (8 x 48px cycling hardware palettes).
 * Walk right into the dark riveted hallway and fire to watch shots illuminate
 * the pillars, pipes, riveted walls, ceiling girders, floor, hero, and droids.
 * B jumps (stomp a droid from above via its user1 box). C toggles hitboxes.
 */
#define MAX_BULLETS     4
#define MAX_WALKERS     3
#define MAX_SPARKS      14
#define BULLET_SPEED    FIX(4.5)
#define BULLET_LIFETIME 90
#define WALKER_SPEED    FIX(0.45)
#define WALKER_RANGE    FIX(36)

#define STOMP_BOUNCE      FIX(-6.0)
#define STOMP_BOUNCE_HELD FIX(-8.5)

#define WALKER_HP        3 /* bullets needed to finish one off */
#define HIT_KNOCKBACK    FIX(7)
#define HIT_FLASH_FRAMES 5  /* white frames on impact */
#define DEATH_FRAMES     30 /* blink-out on defeat */

#define PUSHBACK_SPEED  FIX(3.0)
#define PUSHBACK_LIFT   FIX(-1.75)
#define PUSHBACK_FRAMES 10

#define SHOOT_POSE_FRAMES   10 /* hold braced shoot animation briefly on shot */
#define MUZZLE_FLASH_FRAMES 6  /* intense muzzle point light pulse duration */
#define IMPACT_FLASH_FRAMES 7  /* bright wall/enemy hit flash light duration */

/* 2D smooth tilemap dynamic lighting:
 * 22 cycling 16px (1-tile) columns x 2 vertical bands (rows 0..4 rooftop cap
 * at y=60, rows 5..13 ceiling girder + hallway interior + floor at y=152). */
#define LIGHT_ZONE_COLS        22
#define LIGHT_ZONE_WIDTH_TILES 1
#define LIGHT_ZONE_SPLIT_ROW   5
#define LIGHT_UPPER_REF_Y      60
#define LIGHT_LOWER_REF_Y      152
#define BULLET_LIGHT_RADIUS    74
#define BULLET_LIGHT_Z         24

/* Spawn on opening outdoor rooftop facing right toward the indoor hallway entrance */
#define SPAWN_X 48
#define SPAWN_Y 156

enum {
    HERO_ANIM_NONE = 0xFF,
    HERO_ANIM_IDLE = NG_ANIM_TILEMAP_HERO_IDLE,
    HERO_ANIM_WALK = NG_ANIM_TILEMAP_HERO_WALK,
    HERO_ANIM_JUMP = NG_ANIM_TILEMAP_HERO_JUMP,
    HERO_ANIM_SHOOT = NG_ANIM_TILEMAP_HERO_SHOOT,
};

typedef struct {
    NGActorHandle actor;
    fixed x, y;
    s8 dir;
    u8 alive;
    u8 life;
    u8 flash; /* initial muzzle-burst brightness pulse on the bullet light */
} Bullet;

typedef struct {
    NGActorHandle actor;
    fixed x, y;
    fixed home_x;
    s8 dir;
    u8 alive; /* slot in use (includes the death animation) */
    u8 hp;
    u8 flash; /* frames left of the white impact flash */
    u8 dying; /* death animation running; no longer collidable */
    u8 die_timer;
    u8 pal; /* dedicated normal-lit hardware palette for this instance */
    u8 lit; /* 1 if palette currently holds dynamic lighting instead of ambient */
} Walker;

typedef struct {
    fixed x, y;
    fixed vx, vy;
    u8 life;
    u8 pal;
} HitSpark;

typedef struct TilemapDemoState {
    NGMenuHandle menu;
    NGSceneMenu scene_menu;
    NGActorHandle player;
    NGTilemapHandle tilemap;
    NGParallaxHandle clouds_far;
    NGParallaxHandle clouds_mid;
    u16 level_width;
    u16 level_height;
    fixed player_x;
    fixed player_y;
    fixed player_vel_x;
    fixed player_vel_y;
    u16 player_scale_x;
    u16 player_scale_y;
    u8 menu_open;
    u8 switch_target;
    u8 on_ground;
    u8 coyote_timer;
    u8 jumping;
    s8 facing;
    u8 hero_anim;
    u8 shoot_pose_timer;
    u8 pushback; /* frames of shove remaining */
    s8 pushback_dir;
    u8 show_boxes;
    /* Real-time dynamic bullet / muzzle / impact lighting state */
    u8 impact_flash;
    s16 impact_x, impact_y;
    u8 lights_dirty;
    u8 prev_had_lights;
    u8 hero_lit;
    s16 prev_cam_zone;
    u8 boot_frames;
    NGColor hero_amb[NG_PAL_SIZE];
    NGColor walker_amb[NG_PAL_SIZE];
    NGDynLightPrepped hero_prep;
    NGDynLightPrepped walker_prep;
    Bullet bullets[MAX_BULLETS];
    Walker walkers[MAX_WALKERS];
    HitSpark sparks[MAX_SPARKS];
    u8 defeated;
} TilemapDemoState;

static TilemapDemoState *state;

#define ACT_RESUME 0

static void set_menu_open(u8 open) {
    state->menu_open = open;
    if (!open) {
        state->lights_dirty = 1;
    }
}

static void set_hero_anim(u8 anim) {
    if (state->hero_anim != anim) {
        state->hero_anim = anim;
        NGActorSetAnim(state->player, anim);
    }
}

static void spawn_sparks(fixed x, fixed y, u8 count, u8 pal) {
    u8 spawned = 0;
    for (u8 i = 0; i < MAX_SPARKS && spawned < count; i++) {
        HitSpark *s = &state->sparks[i];
        if (s->life > 0)
            continue;
        s->x = x;
        s->y = y;
        s->vx = NGRandRangeFix(FIX(-2.5), FIX(2.5));
        s->vy = NGRandRangeFix(FIX(-3.5), FIX(-0.5));
        s->life = (u8)NGRandRange(8, 14);
        s->pal = pal;
        spawned++;
    }
}

static void trigger_impact_flash(fixed x, fixed y) {
    state->impact_flash = IMPACT_FLASH_FRAMES;
    state->impact_x = FIX_INT(x);
    state->impact_y = FIX_INT(y);
}

/* Fire from the hero's plasma rifle barrel and trigger a bright muzzle flash light. */
static void fire_bullet(void) {
    for (u8 i = 0; i < MAX_BULLETS; i++) {
        Bullet *b = &state->bullets[i];
        if (b->alive)
            continue;
        b->x = state->player_x + (state->facing > 0 ? FIX(13) : FIX(-13));
        b->y = state->player_y - FIX(6);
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

static void retire_bullet(Bullet *b) {
    b->alive = 0;
    NGActorSetVisible(b->actor, 0);
    NGActorSetPos(b->actor, FIX(-64), FIX(-64));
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
        /* Stop bullets on solid walls/bulkheads with sparks + impact flash light */
        if (NGTilemapGetCollision(state->tilemap, b->x, b->y) & NG_TILE_SOLID) {
            spawn_sparks(b->x, b->y, 4, NGPAL_BALL_YELLOW);
            trigger_impact_flash(b->x, b->y);
            retire_bullet(b);
            continue;
        }
        NGActorSetPos(b->actor, b->x, b->y);
    }
}

static void walker_flash(Walker *w) {
    w->flash = HIT_FLASH_FRAMES;
    NGActorSetPalette(w->actor, NGPAL_BALL_WHITE);
}

static void walker_update_death(Walker *w) {
    w->die_timer--;
    u8 period = (w->die_timer > DEATH_FRAMES / 2) ? 4 : 2;
    NGActorSetVisible(w->actor, (u8)((w->die_timer / period) & 1));
    if (w->die_timer == 0) {
        NGActorRemoveFromScene(w->actor);
        w->alive = 0;
    }
}

static void update_walkers(void) {
    for (u8 i = 0; i < MAX_WALKERS; i++) {
        Walker *w = &state->walkers[i];
        if (!w->alive)
            continue;

        if (w->dying) {
            walker_update_death(w);
            continue;
        }

        if (w->flash && --w->flash == 0) {
            NGActorSetPalette(w->actor, w->pal);
            w->lit = 1; /* refresh palette cleanly after white impact flash */
        }

        w->x += w->dir > 0 ? WALKER_SPEED : -WALKER_SPEED;
        if (w->x > w->home_x + WALKER_RANGE) {
            w->dir = -1;
        } else if (w->x < w->home_x - WALKER_RANGE) {
            w->dir = 1;
        }
        NGActorSetHFlip(w->actor, w->dir < 0);
        NGActorSetPos(w->actor, w->x, w->y);
    }
}

static void draw_hud(void) {
    NGTextPrintf(NGFixLayoutOffset(NG_ALIGN_RIGHT, NG_ALIGN_TOP, -1, 1), 0, "DROIDS %d/%d",
                 state->defeated, MAX_WALKERS);
}

static void update_sparks(void) {
    u32 tile = NGVisualAsset_bullet.tilemap[0];
    for (u8 i = 0; i < MAX_SPARKS; i++) {
        HitSpark *s = &state->sparks[i];
        if (s->life == 0)
            continue;
        s->x += s->vx;
        s->y += s->vy;
        s->vy += FIX(0.22);
        s->life--;
        if (s->life == 0)
            continue;

        s16 sx, sy;
        NGCameraWorldToScreen(s->x, s->y, &sx, &sy);
        u8 sh = (u8)(4 + s->life);
        if (sh > 15)
            sh = 15;
        u8 sv = (u8)(sh << 4);
        NGSpriteBatchPushScaled((s16)(sx - 8), (s16)(sy - 8), tile, s->pal, sh, sv);
    }
}

static void defeat_walker(Walker *w) {
    w->dying = 1;
    w->die_timer = DEATH_FRAMES;
    NGActorSetPalette(w->actor, NGPAL_BALL_WHITE);
    spawn_sparks(w->x, w->y - FIX(16), 7, NGPAL_BALL_YELLOW);
    trigger_impact_flash(w->x, w->y - FIX(16));
    state->defeated++;
    NGSfxPlay(NGSFX_BALL_HIT);
    draw_hud();
}

static void walker_take_hit(Walker *w, s8 dir) {
    w->x += dir > 0 ? HIT_KNOCKBACK : -HIT_KNOCKBACK;
    if (w->x > w->home_x + WALKER_RANGE)
        w->x = w->home_x + WALKER_RANGE;
    else if (w->x < w->home_x - WALKER_RANGE)
        w->x = w->home_x - WALKER_RANGE;
    NGActorSetPos(w->actor, w->x, w->y);

    if (--w->hp == 0) {
        defeat_walker(w);
        return;
    }
    spawn_sparks(w->x, w->y - FIX(16), 5, NGPAL_BALL_WHITE);
    trigger_impact_flash(w->x, w->y - FIX(16));
    walker_flash(w);
    NGSfxPlay(NGSFX_BALL_HIT);
}

static void resolve_hits(void) {
    for (u8 i = 0; i < MAX_WALKERS; i++) {
        Walker *w = &state->walkers[i];
        if (!w->alive || w->dying)
            continue;

        for (u8 j = 0; j < MAX_BULLETS; j++) {
            Bullet *b = &state->bullets[j];
            if (!b->alive)
                continue;
            fixed bdx = b->x - w->x;
            if (bdx < FIX(-32) || bdx > FIX(32))
                continue;
            if (NGCombatStrike(b->actor, w->actor, 0) == NG_STRIKE_HIT) {
                walker_take_hit(w, b->dir);
                retire_bullet(b);
                break;
            }
        }
        if (w->dying)
            continue;

        fixed pdx = state->player_x - w->x;
        if (pdx < FIX(-40) || pdx > FIX(40))
            continue;

        /* Stomp, only while falling */
        NGRect stomp;
        if (state->player_vel_y > 0 && NGActorGetBox(w->actor, NG_BOX_USER1, 0, &stomp)) {
            NGRect feet;
            feet.x = (s16)(FIX_INT(state->player_x) - 6);
            feet.y = (s16)(FIX_INT(state->player_y) + 4);
            feet.w = 12;
            feet.h = 10;

            if (NGRectOverlap(&feet, &stomp, 0)) {
                defeat_walker(w);
                state->player_vel_y =
                    NGInputHeld(NG_PLAYER_1, NG_BTN_B) ? STOMP_BOUNCE_HELD : STOMP_BOUNCE;
                state->jumping = 1;
                continue;
            }
        }

        /* Body contact shove */
        NGRect body;
        if (!NGActorGetBox(w->actor, NG_BOX_BODY, 0, &body))
            continue;

        NGRect player;
        player.x = (s16)(FIX_INT(state->player_x) - 6);
        player.y = (s16)(FIX_INT(state->player_y) - 12);
        player.w = 12;
        player.h = 24;

        if (NGRectOverlap(&player, &body, 0)) {
            s16 body_centre = (s16)(body.x + (s16)(body.w >> 1));
            state->pushback_dir = (FIX_INT(state->player_x) < body_centre) ? -1 : 1;
            state->pushback = PUSHBACK_FRAMES;
            if (state->on_ground) {
                state->player_vel_y = PUSHBACK_LIFT;
            }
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

/* Evaluate 3D Blinn-Phong dynamic lighting across the 6 spatial tilemap hallway
 * zones, the hero, and visible patrol droids from active bullets + flash pulses. */
static void update_dynamic_lighting(void) {
    NGDynLightWorld lworld;
    /* Moody nocturnal ambient so hallway details stay readable while gunfire pops */
    NGDynLightWorldInit(&lworld, 7, 8, 13);

    u8 slot = 0;

    /* High-priority transient wall/droid impact flash */
    if (state->impact_flash > 0 && slot < NG_DYNLIGHT_MAX) {
        u8 f = state->impact_flash;
        u8 lr = (u8)(12 + (f * 3));
        u8 lg = (u8)(8 + (f * 2));
        u8 lb = (u8)(3 + f);
        if (lr > 30)
            lr = 30;
        if (lg > 22)
            lg = 22;
        if (lb > 10)
            lb = 10;
        NGDynLightSetPoint(&lworld, slot++, state->impact_x, state->impact_y, 26, lr, lg, lb,
                           (u16)(58 + f * 3));
        state->impact_flash--;
    }

    /* All active flying plasma bolts cast warm focused point lights, pulsing
     * brighter on their opening frames for an atomic single-light muzzle burst. */
    for (u8 i = 0; i < MAX_BULLETS && slot < NG_DYNLIGHT_MAX; i++) {
        Bullet *b = &state->bullets[i];
        if (!b->alive)
            continue;
        u8 lr = 31, lg = 26, lb = 14;
        u16 rad = BULLET_LIGHT_RADIUS;
        if (b->flash > 0) {
            u8 f = b->flash;
            lr = 31;
            lg = (u8)(24 + f);
            if (lg > 31)
                lg = 31;
            lb = (u8)(14 + f * 2);
            if (lb > 24)
                lb = 24;
            b->flash--;
        }
        NGDynLightSetPoint(&lworld, slot++, FIX_INT(b->x), FIX_INT(b->y), BULLET_LIGHT_Z, lr, lg,
                           lb, rad);
    }

    s16 cam_x_px = FIX_INT(NGCameraGetX());
    s16 cam_zone = (s16)(cam_x_px / (LIGHT_ZONE_WIDTH_TILES * NG_TILE_SIZE));
    u8 has_lights = (slot > 0) ? 1 : 0;
    u8 force_refresh = state->lights_dirty;

    /* Skip recomputation when scene is purely ambient and no zone scrolled */
    if (!has_lights && !state->prev_had_lights && !force_refresh &&
        cam_zone == state->prev_cam_zone) {
        return;
    }

    state->prev_had_lights = has_lights;
    state->prev_cam_zone = cam_zone;
    state->lights_dirty = 0;

    /* 1. Light all 22 x 16px cycling columns across upper (roof/ceiling) & lower (hallway) bands */
    NGTilemapApplyDynLight2D(state->tilemap, &lworld, &NGDynLightMat_tiles_cyber, LIGHT_UPPER_REF_Y,
                             LIGHT_LOWER_REF_Y);

    /* 2. Light hero with H-flip normal awareness only when within a light radius */
    s16 px = FIX_INT(state->player_x);
    s16 py = FIX_INT(state->player_y);
    if (has_lights && obj_in_light_range(&lworld, px, py)) {
        NGDynLightApplyPreppedFlipped(&lworld, &state->hero_prep, px, py, NGPAL_TILEMAP_HERO,
                                      state->facing < 0, 0);
        state->hero_lit = 1;
    } else if (state->hero_lit || force_refresh) {
        NGPalQueueSet(NGPAL_TILEMAP_HERO, state->hero_amb);
        state->hero_lit = 0;
    }

    /* 3. Light on-screen living sentry droids independently when in light range */
    for (u8 i = 0; i < MAX_WALKERS; i++) {
        Walker *w = &state->walkers[i];
        if (!w->alive || w->dying || w->flash > 0)
            continue;
        s16 wx = FIX_INT(w->x);
        s16 wy = (s16)(FIX_INT(w->y) - 16);
        u8 on_screen = (wx >= (s16)(cam_x_px - 32) && wx <= (s16)(cam_x_px + 352));
        if (has_lights && on_screen && obj_in_light_range(&lworld, wx, wy)) {
            NGDynLightApplyPreppedFlipped(&lworld, &state->walker_prep, wx, wy, w->pal, w->dir < 0,
                                          0);
            w->lit = 1;
        } else if (w->lit || force_refresh) {
            NGPalQueueSet(w->pal, state->walker_amb);
            w->lit = 0;
        }
    }
}

/* Darken shared daytime cloud palettes via VBlank queue (runs after NGParallaxCreate) */
static void tint_night_cloud_palette(u8 pal_idx, const u16 src[NG_PAL_SIZE], u8 scale_r, u8 scale_g,
                                     u8 scale_b) {
    NGColor out[NG_PAL_SIZE];
    out[0] = NG_COLOR_REFERENCE;
    for (u8 i = 1; i < NG_PAL_SIZE; i++) {
        u8 r = (u8)((NGColorGetRed(src[i]) * scale_r) >> 5);
        u8 g = (u8)((NGColorGetGreen(src[i]) * scale_g) >> 5);
        u8 b = (u8)((NGColorGetBlue(src[i]) * scale_b) >> 5);
        out[i] = NG_RGB(r, g, b);
    }
    NGPalQueueSet(pal_idx, out);
}

void TilemapDemoInit(void) {
    state = NG_ARENA_ALLOC(&ng_arena_state, TilemapDemoState);
    state->switch_target = 0;
    state->menu_open = 0;
    state->show_boxes = 0;

    NGCameraSetPos(0, 0);
    NGCameraSetZoom(NG_CAM_ZOOM_100);

    /* Deep midnight Neo-Tokyo sky so hallway gunfire pops dramatically */
    NGPalSetBackdrop(NG_RGB8(8, 12, 26));

    /* Two nocturnal cloud layers in the upper sky (keeps sprite load well below 96/line) */
    state->clouds_far = NGParallaxCreate(&NGVisualAsset_cloud_far, NG_PARALLAX_WIDTH_INFINITE, 0,
                                         FIX(0.12), FIX(0.05));
    NGParallaxSetAutoScroll(state->clouds_far, FIX(0.08), 0);
    NGParallaxAddToScene(state->clouds_far, 0, 2, 0);

    state->clouds_mid = NGParallaxCreate(&NGVisualAsset_cloud_mid, NG_PARALLAX_WIDTH_INFINITE, 0,
                                         FIX(0.30), FIX(0.12));
    NGParallaxSetAutoScroll(state->clouds_mid, FIX(0.20), 0);
    NGParallaxAddToScene(state->clouds_mid, 0, 26, 1);

    /* Queue dark midnight tint AFTER NGParallaxCreate so it overrides default daytime palette */
    tint_night_cloud_palette(NGPAL_CLOUD_FAR, NGPal_cloud_far, 4, 6, 12);
    tint_night_cloud_palette(NGPAL_CLOUD_MID, NGPal_cloud_mid, 3, 4, 9);

    /* Create normal-mapped rooftop + indoor hallway tilemap with 22 x 16px 2-band smooth zones */
    state->tilemap = NGTilemapCreate(&NGTilemapAsset_tilemap_cyber_level);
    NGTilemapSetZonePalettes(state->tilemap, NGPAL_TILES_CYBER, LIGHT_ZONE_COLS,
                             LIGHT_ZONE_WIDTH_TILES);
    NGTilemapSetZoneSplit(state->tilemap, LIGHT_ZONE_SPLIT_ROW);
    NGTilemapAddToScene(state->tilemap, 0, 0, 0);
    NGTilemapGetDimensions(state->tilemap, &state->level_width, &state->level_height);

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
    state->pushback = 0;
    state->pushback_dir = 1;
    state->impact_flash = 0;
    state->lights_dirty = 1;
    state->prev_had_lights = 0;
    state->hero_lit = 1;
    state->prev_cam_zone = -1;
    state->boot_frames = 3;
    {
        NGDynLightWorld amb_world;
        NGDynLightWorldInit(&amb_world, 7, 8, 13);
        NGDynLightComputeAmbient(&amb_world, &NGDynLightMat_tilemap_hero, state->hero_amb);
        NGDynLightComputeAmbient(&amb_world, &NGDynLightMat_tilemap_walker, state->walker_amb);
        NGDynLightPrepMaterial(&NGDynLightMat_tilemap_hero, &state->hero_prep);
        NGDynLightPrepMaterial(&NGDynLightMat_tilemap_walker, &state->walker_prep);
    }
    for (u8 i = 0; i < MAX_SPARKS; i++) {
        state->sparks[i].life = 0;
    }

    /* Animated normal-mapped cyber-commando hero, bottom-anchored to floor */
    state->player = NGActorCreate(&NGVisualAsset_tilemap_hero);
    NGActorSetAnchor(state->player, NG_ANCHOR_BOTTOM);
    set_hero_anim(HERO_ANIM_IDLE);
    NGActorAddToScene(state->player, state->player_x, state->player_y + PLAYER_HALF_H + FIX(1), 10);

    NGCameraTrackActor(state->player);
    NGCameraSetDeadzone(72, 40);
    NGCameraSetFollowSpeed(FIX(0.14));
    NGCameraSetBounds(state->level_width, state->level_height);

    state->menu = NGMenuCreateDefault(&ng_arena_state, 10);
    NGSceneMenuInit(&state->scene_menu, state->menu, "TILEMAP DEMO");
    NGSceneMenuAddAction(&state->scene_menu, ACT_RESUME, "Resume");
    NGSceneMenuBuild(&state->scene_menu);
    NGMenuSetDefaultSounds(state->menu);
    NGEngineSetActiveMenu(state->menu);

    /* Glowing emissive plasma bullets */
    for (u8 i = 0; i < MAX_BULLETS; i++) {
        Bullet *b = &state->bullets[i];
        b->actor = NGActorCreate(&NGVisualAsset_bullet);
        NGActorSetAnchor(b->actor, NG_ANCHOR_CENTER);
        NGActorAddToScene(b->actor, FIX(-64), FIX(-64), 11);
        NGActorSetVisible(b->actor, 0);
        b->alive = 0;
    }

    /* Three armored sentry droids patrolling inside the dark indoor corridors */
    static const s16 walker_x[MAX_WALKERS] = {272, 464, 848};
    state->defeated = 0;
    for (u8 i = 0; i < MAX_WALKERS; i++) {
        Walker *w = &state->walkers[i];
        w->pal = (u8)(NGPAL_TILEMAP_WALKER + i);
        w->actor = NGActorCreate(&NGVisualAsset_tilemap_walker);
        NGActorSetPalette(w->actor, w->pal);
        NGActorSetAnchor(w->actor, NG_ANCHOR_BOTTOM);
        NGActorSetAnimByName(w->actor, "walk");
        w->home_x = FIX(walker_x[i]);
        w->x = w->home_x;
        w->y = FIX(192); /* ground line, row 12 */
        w->dir = (i & 1) ? 1 : -1;
        w->alive = 1;
        w->hp = WALKER_HP;
        w->flash = 0;
        w->dying = 0;
        w->die_timer = 0;
        w->lit = 1;
        NGActorAddToScene(w->actor, w->x, w->y, 9);
    }

    /* Prime ambient nocturnal lighting before first rendered frame */
    update_dynamic_lighting();

    NGTextPrint(NGFixLayoutOffset(NG_ALIGN_LEFT, NG_ALIGN_TOP, 1, 1), 0, "TILEMAP + DYNLIGHT");
    NGTextPrint(NGFixLayoutOffset(NG_ALIGN_LEFT, NG_ALIGN_BOTTOM, 1, -1), 0,
                "A:SHOOT  B:JUMP  C:BOXES");

    draw_hud();

    NGDebugSetEnabled(1);
    NGDebugResetPeaks();

    /* Distinct fix palettes (1..3) when debug hitbox overlay is toggled with C */
    NGPalSetColor(1, 1, NG_COLOR_RED);
    NGPalSetColor(1, 2, NG_COLOR_BLACK);
    NGPalSetColor(2, 1, NG_COLOR_GREEN);
    NGPalSetColor(2, 2, NG_COLOR_BLACK);
    NGPalSetColor(3, 1, NG_COLOR_YELLOW);
    NGPalSetColor(3, 2, NG_COLOR_BLACK);
    NGDebugSetBoxPalette(NG_BOX_HIT, 1);
    NGDebugSetBoxPalette(NG_BOX_HURT, 2);
    NGDebugSetBoxPalette(NG_BOX_USER1, 3);

    /* Sequenced FM stage theme */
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
            switch (ev.action) {
                case ACT_RESUME:
                    NGMenuHide(state->menu);
                    set_menu_open(0);
                    break;
            }
        }
    } else {
        if (state->boot_frames > 0) {
            state->boot_frames--;
            if (state->boot_frames == 0) {
                NGDebugResetPeaks();
            }
        }
        NGDebugDrawHUD(26);

        if (NGInputPressed(NG_PLAYER_1, NG_BTN_C)) {
            state->show_boxes = !state->show_boxes;
            if (!state->show_boxes) {
                NGDebugClearBoxes();
            }
        }

        state->player_vel_x = 0;

        if (state->pushback > 0) {
            state->pushback--;
            state->player_vel_x = state->pushback_dir > 0 ? PUSHBACK_SPEED : -PUSHBACK_SPEED;
        } else {
            if (NGInputHeld(NG_PLAYER_1, NG_BTN_LEFT)) {
                state->player_vel_x = -PLAYER_SPEED;
            }
            if (NGInputHeld(NG_PLAYER_1, NG_BTN_RIGHT)) {
                state->player_vel_x = PLAYER_SPEED;
            }
        }

        if (state->player_vel_x < 0)
            state->facing = -1;
        else if (state->player_vel_x > 0)
            state->facing = 1;

        if (NGInputPressed(NG_PLAYER_1, NG_BTN_A)) {
            fire_bullet();
        }

        /* Coyote time: allow jumping briefly after leaving ground */
        if (state->on_ground) {
            state->coyote_timer = COYOTE_FRAMES;
        } else if (state->coyote_timer > 0) {
            state->coyote_timer--;
        }

        /* Jump buffering powered by HAL 16-frame input ring buffer */
        u8 can_jump = (state->on_ground || state->coyote_timer > 0);
        u8 want_jump = NGInputBufferedPress(NG_PLAYER_1, NG_BTN_B, JUMP_BUFFER_FRAMES);

        if (can_jump && want_jump) {
            state->player_vel_y = JUMP_FORCE;
            state->jumping = 1;
            state->coyote_timer = 0;
            NGInputConsumeBuffer(NG_PLAYER_1, NG_BTN_B);
            state->player_scale_x = 216;
            state->player_scale_y = NG_GRAPHIC_SCALE_ONE;
        }

        if (state->jumping && state->player_vel_y < 0 && !NGInputHeld(NG_PLAYER_1, NG_BTN_B)) {
            state->player_vel_y = FIX_MUL(state->player_vel_y, JUMP_CUT_MULT);
            state->jumping = 0;
        }

        if (state->player_vel_y >= 0) {
            state->jumping = 0;
        }

        if (state->player_vel_y < 0) {
            state->player_vel_y += GRAVITY_UP;
        } else {
            state->player_vel_y += GRAVITY_DOWN;
        }

        if (state->player_vel_y > MAX_FALL_SPEED) {
            state->player_vel_y = MAX_FALL_SPEED;
        }

        u8 was_on_ground = state->on_ground;
        u8 coll =
            NGTilemapResolveAABB(state->tilemap, &state->player_x, &state->player_y, PLAYER_HALF_W,
                                 PLAYER_HALF_H, &state->player_vel_x, &state->player_vel_y);
        state->on_ground = (coll & NG_COLL_BOTTOM) ? 1 : 0;

        /* Squash wide on landing, then ease both axes back to 1.0x */
        if (!was_on_ground && state->on_ground) {
            state->player_scale_x = NG_GRAPHIC_SCALE_ONE;
            state->player_scale_y = 204;
        }
        if (state->player_scale_x < NG_GRAPHIC_SCALE_ONE) {
            state->player_scale_x = (u16)(state->player_scale_x + 8);
            if (state->player_scale_x > NG_GRAPHIC_SCALE_ONE)
                state->player_scale_x = NG_GRAPHIC_SCALE_ONE;
        }
        if (state->player_scale_y < NG_GRAPHIC_SCALE_ONE) {
            state->player_scale_y = (u16)(state->player_scale_y + 10);
            if (state->player_scale_y > NG_GRAPHIC_SCALE_ONE)
                state->player_scale_y = NG_GRAPHIC_SCALE_ONE;
        }

        if (state->player_x < PLAYER_HALF_W) {
            state->player_x = PLAYER_HALF_W;
            state->player_vel_x = 0;
        }
        if (state->player_x > FIX(state->level_width) - PLAYER_HALF_W) {
            state->player_x = FIX(state->level_width) - PLAYER_HALF_W;
            state->player_vel_x = 0;
        }

        if (state->player_y > FIX(250)) {
            state->player_x = FIX(SPAWN_X);
            state->player_y = FIX(SPAWN_Y);
            state->player_vel_y = 0;
        }

        /* Hero animation state machine */
        if (state->shoot_pose_timer > 0) {
            state->shoot_pose_timer--;
        }
        if (!state->on_ground) {
            set_hero_anim(HERO_ANIM_JUMP);
        } else if (state->shoot_pose_timer > 0) {
            set_hero_anim(HERO_ANIM_SHOOT);
        } else if (state->player_vel_x != 0) {
            set_hero_anim(HERO_ANIM_WALK);
        } else {
            set_hero_anim(HERO_ANIM_IDLE);
        }

        NGActorSetHFlip(state->player, state->facing < 0);
        NGActorSetPos(state->player, state->player_x, state->player_y + PLAYER_HALF_H + FIX(1));
        NGActorSetScale(state->player, state->player_scale_x, state->player_scale_y);

        update_bullets();
        update_walkers();
        resolve_hits();
        update_sparks();
        update_dynamic_lighting();

        if (state->show_boxes) {
            NGDebugClearBoxes();
            for (u8 i = 0; i < MAX_WALKERS; i++) {
                if (state->walkers[i].alive && !state->walkers[i].dying) {
                    NGDebugDrawBoxes(state->walkers[i].actor, NG_BOX_HURT | NG_BOX_USER1);
                }
            }
            for (u8 i = 0; i < MAX_BULLETS; i++) {
                if (state->bullets[i].alive) {
                    NGDebugDrawBoxes(state->bullets[i].actor, NG_BOX_HIT);
                }
            }
        }
    }

    return state->switch_target;
}

void TilemapDemoCleanup(void) {
    NGSongStop();

    NGDebugClearBoxes();
    NGFixClear(0, 3, 40, 1);
    NGFixClear(0, 4, 40, 1);
    NGFixClear(0, 26, 40, 1);
    NGFixClear(0, 27, 40, 1);

    NGCameraStopTracking();

    NGParallaxRemoveFromScene(state->clouds_mid);
    NGParallaxDestroy(state->clouds_mid);
    NGParallaxRemoveFromScene(state->clouds_far);
    NGParallaxDestroy(state->clouds_far);

    NGActorRemoveFromScene(state->player);
    NGActorDestroy(state->player);

    for (u8 i = 0; i < MAX_BULLETS; i++) {
        NGActorRemoveFromScene(state->bullets[i].actor);
        NGActorDestroy(state->bullets[i].actor);
    }
    for (u8 i = 0; i < MAX_WALKERS; i++) {
        NGActorRemoveFromScene(state->walkers[i].actor);
        NGActorDestroy(state->walkers[i].actor);
    }

    NGTilemapRemoveFromScene(state->tilemap);
    NGTilemapDestroy(state->tilemap);

    NGMenuDestroy(state->menu);

    /* Restore shared cloud palettes for other scenes */
    NGPalSet(NGPAL_CLOUD_FAR, NGPal_cloud_far);
    NGPalSet(NGPAL_CLOUD_MID, NGPal_cloud_mid);
    NGPalSetBackdrop(NG_COLOR_BLACK);

    NGCameraSetPos(0, 0);
    NGCameraSetZoom(NG_CAM_ZOOM_100);
}
