/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/*
 * Entity pools, depth sorting, and the wave loop a beat-em-up is paced by.
 *
 * The level is a long strip of ground. While a wave is alive the camera is
 * locked to an arena and the player cannot leave it; clear the wave and an
 * arrow appears, the lock releases, and walking right scrolls to the next
 * arena, where the camera locks again and the next group walks on.
 *
 * The bookkeeping a game would normally carry is gone: entities come from
 * pools rather than hand-managed arrays, and depth is derived from position
 * rather than maintained by hand.
 */

#include "brawler.h"
#include "../demo_ids.h"
#include "../scenemenu.h"
#include <parallax.h>
#include <camera.h>
#include <debug.h>
#include <engine.h>
#include <graphic.h>
#include <hitbox.h>
#include <ng_arena.h>
#include <ng_audio.h>
#include <ng_color.h>
#include <ng_fix.h>
#include <ng_input.h>
#include <ng_palette.h>
#include <ng_rand.h>
#include <pool.h>
#include <scene.h>
#include <ui.h>
#include <progear_assets.h>

/* The world is several screens wide; the floor is the band fighters stand on */
#define LEVEL_WIDTH  1200
#define FLOOR_TOP    FIX(140)
#define FLOOR_BOTTOM FIX(196)
#define GROUND_Y     132 /* top edge of the paving, in screen pixels */

/*
 * Distances that follow from the fighter's proportions rather than from taste.
 * The sprite is 64x128 anchored at the feet, about 28px of it solid body, with
 * the chest a little over half way up - see the 'fighter' boxes in assets.yaml.
 */
#define FIGHTER_HALF_W FIX(32) /* to the frame edge, for off-screen spawns */
#define STANDOFF       FIX(52) /* where a closing enemy stops: bodies + reach */
#define CHEST_Y        FIX(64) /* above the feet; where impacts read from */
#define HIT_PUSHBACK   FIX(12)
#define PUNCH_DEPTH    12 /* floor depth in pixels two fighters must share to trade */

#define WALK_SPEED   FIX(1.6)
#define ENEMY_SPEED  FIX(0.45)
#define PUNCH_FRAMES 10
#define SPARK_LIFE   12
#define MAX_ENEMIES  4
#define MAX_SPARKS   4
#define MAX_BURST_FX 12
#define ENEMY_HP     2

/* Arenas: where the camera locks and a wave is fought */
#define ARENA_COUNT  3
#define ARENA_MARGIN 40 /* how close to the screen edge the player may get */

#define WAVE_CLEAR_PAUSE 45
#define WAVE_ENTER_STEP  20
#define ARROW_BLINK      20

typedef enum {
    WAVE_FIGHTING, /* camera locked, group alive */
    WAVE_CLEARED,  /* beat after the last enemy falls */
    WAVE_ADVANCE,  /* lock released; walk right to the next arena */
    STAGE_CLEAR    /* final arena beaten; the stage is over */
} WavePhase;

/* Pool entities begin with their actor handle - the pool fills it in. */
typedef struct {
    NGActorHandle actor;
    fixed x, y;
    s8 dir;
    u8 hp;
    u8 flash;
} Enemy;

typedef struct {
    NGActorHandle actor;
    u8 life;
} Spark;

typedef struct {
    fixed x, y;
    fixed vx, vy;
    u8 life;
} BurstParticle;

typedef struct BrawlerState {
    NGMenuHandle menu;
    NGSceneMenu scene_menu;
    NGActorHandle player;
    NGParallaxHandle sky_far, sky_near, ground;

    fixed player_x, player_y;
    s8 facing;
    u8 punch_timer;
    u8 walking;

    u8 menu_open;
    u8 switch_target;
    u8 defeated;

    u8 arena;
    WavePhase phase;
    u16 phase_timer;
    u8 pending; /* enemies still to walk on */
    u8 enter_timer;
    u8 arrow_timer;

    NGPool enemies;
    NGPool sparks;
    BurstParticle burst[MAX_BURST_FX];
} BrawlerState;

static BrawlerState *state;

#define ACT_RESUME 0

/* Left edge of an arena's camera lock */
static fixed arena_camera_x(u8 arena) {
    return FIX((s16)arena * 320);
}

static void draw_hud(void) {
    NGTextPrintf(NGFixLayoutOffset(NG_ALIGN_RIGHT, NG_ALIGN_TOP, -1, 1), 0, "AREA %d  KO %d",
                 state->arena + 1, state->defeated);
}

/* ---------------------------------------------------------------- spawning */

static void spawn_enemy(u16 seed) {
    Enemy *e = NGPoolSpawn(&state->enemies);
    if (!e) {
        return;
    }
    /* Walk on from one side of the current arena */
    fixed cam = arena_camera_x(state->arena);
    u8 from_left = (u8)(seed & 1);
    e->x = cam + (from_left ? -FIGHTER_HALF_W : FIX(320) + FIGHTER_HALF_W);
    e->y = FLOOR_TOP + FIX(NGRandRange(0, 52));
    e->dir = from_left ? 1 : -1;
    e->hp = ENEMY_HP;
    e->flash = 0;

    NGActorSetPalette(e->actor, NGPAL_FIGHTER_ENEMY);
    NGActorSetAnimByName(e->actor, "walk");
    NGActorSetPos(e->actor, e->x, e->y);
}

static void spawn_spark(fixed x, fixed y) {
    Spark *s = NGPoolSpawn(&state->sparks);
    if (s) {
        s->life = SPARK_LIFE;
        NGActorSetPos(s->actor, x, y);
    }

    /* Fast immediate-mode impact particles via NGSpriteBatch */
    u8 spawned = 0;
    for (u8 i = 0; i < MAX_BURST_FX && spawned < 3; i++) {
        BurstParticle *p = &state->burst[i];
        if (p->life > 0)
            continue;
        p->x = x;
        p->y = y;
        p->vx = NGRandRangeFix(FIX(-2.5), FIX(2.5));
        p->vy = NGRandRangeFix(FIX(-3.0), FIX(-0.5));
        p->life = (u8)NGRandRange(8, 13);
        spawned++;
    }
}

/* Nothing is alive between waves, so the pools can simply be emptied. */
static void begin_wave(u8 arena) {
    NGPoolRetireAll(&state->enemies);
    NGPoolRetireAll(&state->sparks);

    state->arena = arena;
    state->phase = WAVE_FIGHTING;
    state->pending = (u8)(2 + (arena < 2 ? arena : 2));
    if (state->pending > MAX_ENEMIES) {
        state->pending = MAX_ENEMIES;
    }
    state->enter_timer = 0;
    draw_hud();
}

/* ---------------------------------------------------------------- updates  */

static void update_enemies(void) {
    NG_POOL_FOREACH(Enemy, e, &state->enemies) {
        if (e->flash && --e->flash == 0) {
            NGActorSetPalette(e->actor, NGPAL_FIGHTER_ENEMY);
        }

        /* Close on the player rather than patrolling blindly */
        e->dir = (e->x < state->player_x) ? 1 : -1;
        fixed gap = (e->x > state->player_x) ? e->x - state->player_x : state->player_x - e->x;
        if (gap > STANDOFF) {
            e->x += e->dir > 0 ? ENEMY_SPEED : -ENEMY_SPEED;
        }
        if (e->y < state->player_y - FIX(2)) {
            e->y += FIX(0.25);
        } else if (e->y > state->player_y + FIX(2)) {
            e->y -= FIX(0.25);
        }

        NGActorSetHFlip(e->actor, e->dir < 0);
        NGActorSetPos(e->actor, e->x, e->y);
    }
}

static void update_sparks(void) {
    NG_POOL_FOREACH(Spark, s, &state->sparks) {
        if (--s->life == 0) {
            NGPoolRetire(&state->sparks, s);
        }
    }

    u32 tile = NGVisualAsset_bullet.tilemap[0];
    for (u8 i = 0; i < MAX_BURST_FX; i++) {
        BurstParticle *p = &state->burst[i];
        if (p->life == 0)
            continue;
        p->x += p->vx;
        p->y += p->vy;
        p->vy += FIX(0.2);
        p->life--;
        if (p->life == 0)
            continue;

        s16 sx, sy;
        NGCameraWorldToScreen(p->x, p->y, &sx, &sy);
        u8 sh = (u8)(4 + p->life);
        if (sh > 15)
            sh = 15;
        NGSpriteBatchPushScaled((s16)(sx - 8), (s16)(sy - 8), tile, NGPAL_BALL_YELLOW, sh,
                                (u8)(sh << 4));
    }
}

/*
 * The punch frame carries the hitbox, so contact is a box test rather than a
 * distance check. Depth still has to agree, or a punch would land on someone
 * standing well behind - that check is what makes the floor read as a floor.
 */
static void resolve_punch(void) {
    NG_POOL_FOREACH(Enemy, e, &state->enemies) {
        if (NGCombatStrikeEx(state->player, e->actor, PUNCH_DEPTH, 0) != NG_STRIKE_HIT) {
            continue;
        }

        spawn_spark(e->x, e->y - CHEST_Y);
        NGSfxPlay(NGSFX_BALL_HIT);
        e->flash = 4;
        NGActorSetPalette(e->actor, NGPAL_BALL_WHITE);
        e->x += (state->facing > 0) ? HIT_PUSHBACK : -HIT_PUSHBACK;

        if (--e->hp == 0) {
            NGPoolRetire(&state->enemies, e);
            state->defeated++;
            draw_hud();
        }
    }
}

static void update_wave(void) {
    switch (state->phase) {
        case WAVE_FIGHTING:
            if (state->pending > 0) {
                if (state->enter_timer > 0) {
                    state->enter_timer--;
                } else {
                    spawn_enemy((u16)(state->arena * 13 + state->pending));
                    state->pending--;
                    state->enter_timer = WAVE_ENTER_STEP;
                }
            } else if (NGPoolCount(&state->enemies) == 0) {
                state->phase = WAVE_CLEARED;
                state->phase_timer = WAVE_CLEAR_PAUSE;
            }
            break;

        case WAVE_CLEARED:
            if (--state->phase_timer == 0) {
                if (state->arena + 1 < ARENA_COUNT) {
                    state->phase = WAVE_ADVANCE;
                    state->arrow_timer = 0;
                } else {
                    /* Beating the final arena ends the stage. A run that never
                     * finishes is not a demo of pacing, it is a treadmill. */
                    state->phase = STAGE_CLEAR;
                    NGSfxPlay(NGSFX_PROGEARSDK_UI_SELECT);
                }
            }
            break;

        case WAVE_ADVANCE:
            /* Reaching the next arena re-locks the camera and starts its wave */
            if (NGCameraGetX() >= arena_camera_x((u8)(state->arena + 1))) {
                begin_wave((u8)(state->arena + 1));
            }
            break;

        case STAGE_CLEAR:
            break;
    }
}

/* ---------------------------------------------------------------- lifecycle */

void BrawlerInit(void) {
    state = NG_ARENA_ALLOC(&ng_arena_state, BrawlerState);
    state->switch_target = 0;
    state->menu_open = 0;
    state->defeated = 0;
    state->facing = 1;
    state->punch_timer = 0;
    state->walking = 0;
    state->arrow_timer = 0;
    state->phase_timer = 0;
    for (u8 i = 0; i < MAX_BURST_FX; i++) {
        state->burst[i].life = 0;
    }
    NGRandSeed(0xB4A1E2u);

    NGCameraSetPos(0, 0);
    NGCameraSetZoom(NG_CAM_ZOOM_100);
    NGCameraSetBounds(LEVEL_WIDTH, 224);
    NGPalSetBackdrop(NG_RGB8(72, 132, 196));

    /* Sky: two cloud bands at different parallax rates, reused from the
     * tilemap demo. The paving is a third layer tracking the camera one to
     * one, so it reads as the plane the fighters stand on. */
    state->sky_far =
        NGParallaxCreate(&NGVisualAsset_cloud_far, NG_PARALLAX_WIDTH_INFINITE, 0, FIX(0.15), 0);
    NGParallaxAddToScene(state->sky_far, 0, 16, 0);

    state->sky_near =
        NGParallaxCreate(&NGVisualAsset_cloud_near, NG_PARALLAX_WIDTH_INFINITE, 0, FIX(0.45), 0);
    NGParallaxAddToScene(state->sky_near, 0, 70, 1);

    state->ground = NGParallaxCreate(&NGVisualAsset_ground, NG_PARALLAX_WIDTH_INFINITE,
                                     224 - GROUND_Y, FIX(1.0), 0);
    NGParallaxAddToScene(state->ground, 0, GROUND_Y, 2);

    /* Player: anchored at the feet, so one coordinate both places it and
     * sorts its depth against the enemies. */
    state->player_x = FIX(120);
    state->player_y = FIX(176);
    state->player = NGActorCreate(&NGVisualAsset_fighter);
    NGActorSetAnchor(state->player, NG_ANCHOR_BOTTOM);
    NGActorSetDepthFromY(state->player, 1);
    NGActorAddToScene(state->player, state->player_x, state->player_y, 0);

    NGPoolConfig enemies = {
        .arena = &ng_arena_state,
        .stride = sizeof(Enemy),
        .capacity = MAX_ENEMIES,
        .asset = &NGVisualAsset_fighter,
        .anchor = NG_ANCHOR_BOTTOM,
        .depth_from_y = 1,
    };
    NGPoolInit(&state->enemies, &enemies);

    NGPoolConfig sparks = {
        .arena = &ng_arena_state,
        .stride = sizeof(Spark),
        .capacity = MAX_SPARKS,
        .asset = &NGVisualAsset_bullet,
        .anchor = NG_ANCHOR_CENTER,
    };
    NGPoolInit(&state->sparks, &sparks);

    begin_wave(0);

    state->menu = NGMenuCreateDefault(&ng_arena_state, 10);
    NGSceneMenuInit(&state->scene_menu, state->menu, "BRAWLER");
    NGSceneMenuAddAction(&state->scene_menu, ACT_RESUME, "Resume");
    NGSceneMenuBuild(&state->scene_menu);
    NGMenuSetDefaultSounds(state->menu);
    NGEngineSetActiveMenu(state->menu);

    NGTextPrint(NGFixLayoutAlign(NG_ALIGN_CENTER, NG_ALIGN_TOP), 0, "BRAWLER");
    NGTextPrint(NGFixLayoutOffset(NG_ALIGN_LEFT, NG_ALIGN_BOTTOM, 1, -1), 0, "DPAD:WALK  A:PUNCH");

    NGDebugSetEnabled(1);
    NGDebugResetPeaks();
}

u8 BrawlerUpdate(void) {
    if (NGInputPressed(NG_PLAYER_1, NG_BTN_START)) {
        if (state->menu_open) {
            NGMenuHide(state->menu);
            state->menu_open = 0;
        } else {
            NGSceneMenuReset(&state->scene_menu);
            NGMenuShow(state->menu);
            state->menu_open = 1;
        }
    }

    NGMenuUpdate(state->menu);

    if (state->menu_open) {
        NGSceneMenuEvent ev = NGSceneMenuUpdate(&state->scene_menu);

        if (ev.kind == NG_SCENE_MENU_SWITCH) {
            NGMenuHide(state->menu);
            state->menu_open = 0;
            state->switch_target = ev.scene;
        } else if (ev.kind == NG_SCENE_MENU_CLOSED) {
            NGMenuHide(state->menu);
            state->menu_open = 0;
        } else if (ev.kind == NG_SCENE_MENU_ACTION) {
            switch (ev.action) {
                case ACT_RESUME:
                    NGMenuHide(state->menu);
                    state->menu_open = 0;
                    break;
            }
        }
        return state->switch_target;
    }

    /* --- movement ------------------------------------------------------ */
    u8 was_walking = state->walking;
    state->walking = 0;

    if (state->punch_timer == 0) {
        if (NGInputHeld(NG_PLAYER_1, NG_BTN_LEFT)) {
            state->player_x -= WALK_SPEED;
            state->facing = -1;
            state->walking = 1;
        }
        if (NGInputHeld(NG_PLAYER_1, NG_BTN_RIGHT)) {
            state->player_x += WALK_SPEED;
            state->facing = 1;
            state->walking = 1;
        }
        if (NGInputHeld(NG_PLAYER_1, NG_BTN_UP)) {
            state->player_y -= WALK_SPEED;
            state->walking = 1;
        }
        if (NGInputHeld(NG_PLAYER_1, NG_BTN_DOWN)) {
            state->player_y += WALK_SPEED;
            state->walking = 1;
        }
    }

    if (state->player_y < FLOOR_TOP)
        state->player_y = FLOOR_TOP;
    if (state->player_y > FLOOR_BOTTOM)
        state->player_y = FLOOR_BOTTOM;

    /* While a wave is alive the arena holds the player; once it is cleared
     * the right-hand wall opens and the camera follows them onward. */
    fixed cam_left = arena_camera_x(state->arena);
    fixed min_x = cam_left + FIX(ARENA_MARGIN);
    fixed max_x = (state->phase == WAVE_ADVANCE) ? FIX(LEVEL_WIDTH - ARENA_MARGIN)
                                                 : cam_left + FIX(320 - ARENA_MARGIN);
    if (state->player_x < min_x)
        state->player_x = min_x;
    if (state->player_x > max_x)
        state->player_x = max_x;

    if (state->phase == WAVE_ADVANCE) {
        /* Camera trails the player and never scrolls back */
        fixed want = state->player_x - FIX(160);
        if (want > NGCameraGetX()) {
            NGCameraSetPos(want, 0);
        }
    } else {
        NGCameraSetPos(cam_left, 0);
    }

    /* --- punch --------------------------------------------------------- */
    if (state->punch_timer > 0) {
        state->punch_timer--;
        resolve_punch();
        if (state->punch_timer == 0) {
            NGActorSetAnimByName(state->player, "idle");
        }
    } else if (state->phase != STAGE_CLEAR && NGInputPressed(NG_PLAYER_1, NG_BTN_A)) {
        state->punch_timer = PUNCH_FRAMES;
        NGActorSetAnimByName(state->player, "punch");
        NGCombatBeginAttack(state->player);
        NGSfxPlay(NGSFX_PROGEARSDK_UI_CLICK);
    } else if (state->walking != was_walking) {
        NGActorSetAnimByName(state->player, state->walking ? "walk" : "idle");
    }

    NGActorSetHFlip(state->player, state->facing < 0);
    NGActorSetPos(state->player, state->player_x, state->player_y);

    update_enemies();
    update_sparks();
    update_wave();

    /* --- forward prompt ------------------------------------------------ */
    /* Written every frame either way: the fix layer keeps whatever was last
     * put there, so a prompt drawn once would never clear itself. */
    state->arrow_timer++;
    u8 show_arrow = (state->phase == WAVE_ADVANCE) && (u8)((state->arrow_timer / ARROW_BLINK) & 1);
    NGTextPrint(NGFixLayoutOffset(NG_ALIGN_RIGHT, NG_ALIGN_MIDDLE, -2, 0), 0,
                show_arrow ? ">>>" : "   ");

    if (state->phase == STAGE_CLEAR) {
        NGTextPrint(NGFixLayoutAlign(NG_ALIGN_CENTER, NG_ALIGN_MIDDLE), 0, "STAGE CLEAR");
        NGTextPrint(NGFixLayoutOffset(NG_ALIGN_CENTER, NG_ALIGN_MIDDLE, 0, 2), 0, "START FOR MENU");
    }

    NGDebugDrawHUD(26);
    return state->switch_target;
}

void BrawlerCleanup(void) {
    /* The fix layer is not part of the scene and survives NGSceneReset, so
     * everything this demo wrote has to be cleared by hand. */
    NGFixClear(0, 3, 40, 1);
    NGFixClear(0, 4, 40, 1);
    NGFixClear(0, 15, 40, 1);
    NGFixClear(0, 26, 40, 1);
    NGFixClear(0, 27, 40, 1);

    NGPoolRetireAll(&state->enemies);
    NGPoolRetireAll(&state->sparks);

    NGActorRemoveFromScene(state->player);
    NGActorDestroy(state->player);

    NGParallaxRemoveFromScene(state->ground);
    NGParallaxDestroy(state->ground);
    NGParallaxRemoveFromScene(state->sky_near);
    NGParallaxDestroy(state->sky_near);
    NGParallaxRemoveFromScene(state->sky_far);
    NGParallaxDestroy(state->sky_far);

    NGMenuDestroy(state->menu);
    NGSceneReset();
    NGCameraSetPos(0, 0);
    NGPalSetBackdrop(NG_COLOR_BLACK);
}
