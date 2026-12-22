/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* Ninth Avenue. The houses are far away and move at half the speed of the pavement, and
 * so does everything that belongs to them: trains, neon signs, people on the other side.
 * Four lights move through the scene and change the colors of everybody, and of the
 * pavement: a street lamp, a burning barrel, the windows of a train, and headlights. */

#include "world.h"
#include "foes.h"
#include "hero.h"

NGDynLightWorld world_light;

enum { LIGHT_LAMP, LIGHT_FIRE, LIGHT_TRAIN, LIGHT_CAR };

/* From the back to the front, in the background... */
enum {
    Z_CLOUDS = 0,
    Z_SKYLINE = 2,
    Z_SKY_BIRDS = 4,
    Z_HOUSES = 10,
    Z_HOTEL = 20,
    Z_TRAIN = 30,
};

/* ... and in the world layer. What comes and goes is in this one: when a car needs sprites next
 * to each other, others may have to move over, and those are small here. To move the houses and
 * the skyline takes more than one VBlank, and until then they are not there */
enum {
    Z_NEON = 20,
    Z_WALKERS = 50,
    Z_CARS = 60,
    Z_GROUND = 100,
};

/* === Camera === */

static fixed look_x, camera_x;
static s16 left_limit, right_limit;
static s16 view_left, view_right, view_top;

/* Every graphic gets another size when the camera zooms, which takes longer than a frame.
 * Larger steps in every third frame look the same, and leave time for the others */
#define ZOOM_EVERY  3
#define ZOOM_WIDEST 208
static u16 zoom, zoom_target;
static u8 zoom_step;

static void update_zoom(void) {
    static u8 wait;
    if (zoom == zoom_target || ++wait < ZOOM_EVERY)
        return;
    wait = 0;
    if (zoom < zoom_target)
        zoom = (u16)NG_MIN(zoom + zoom_step, zoom_target);
    else
        zoom = (u16)NG_MAX(zoom - zoom_step, zoom_target);
    NGCameraSetScale(zoom);
}

static void update_camera(void) {
    s16 width = (s16)NGCameraGetVisibleWidth(), height = (s16)NGCameraGetVisibleHeight();
    camera_x += (look_x - camera_x) >> 3;
    s16 left = (s16)(FIX_INT(camera_x) - (width >> 1));
    if (left > right_limit - width)
        left = (s16)(right_limit - width);
    if (left < left_limit)
        left = left_limit;
    if (left > STREET_LENGTH - width)
        left = (s16)(STREET_LENGTH - width);
    view_left = left;
    view_right = (s16)(left + width);
    view_top = (s16)(VIEW_BOTTOM - height);
    NGCameraSetPos((fixed)left << 16, (fixed)view_top << 16);
}

void WorldLookAt(s16 x, u8 at_once) {
    look_x = FIX(x);
    if (at_once)
        camera_x = look_x;
}

void WorldSetLimits(s16 left, s16 right) {
    left_limit = left;
    right_limit = right;
}

void WorldSetZoom(u16 scale, u8 speed) {
    zoom_target = scale;
    zoom_step = (u8)(speed * ZOOM_EVERY);
}

s16 WorldLeft(void) {
    return view_left;
}

s16 WorldRight(void) {
    return view_right;
}

NGPan WorldPan(fixed x) {
    s16 from_middle = (s16)(FIX_INT(x) - ((view_left + view_right) >> 1));
    if (from_middle < -90)
        return NG_PAN_LEFT;
    return from_middle > 90 ? NG_PAN_RIGHT : NG_PAN_CENTER;
}

/* Where something is that moves with the houses, in the coordinates of the street */
static fixed at_houses(s16 x) {
    return FIX(x) + FIX(view_left >> 1);
}

/* === Layers === */

enum { CLOUDS, SKYLINE, HOUSES, LOT, TRAIN, LAYERS };

typedef struct {
    const NGVisualAsset *asset;
    u16 width;
    s16 x, y;
    u8 z;
    fixed follow_x, follow_y; /* How much it moves with the camera */
    fixed zoom;               /* ... and with its zoom. What is far away does not */
} Layer;

#define LOT_X 928 /* Where the houses end, and the lot at the river begins */

static const Layer layers[LAYERS] = {
    [CLOUDS] = {&NGVisualAsset_clouds, NG_PARALLAX_WIDTH_INFINITE, 0, -6, Z_CLOUDS, FIX(0.05),
                FIX(0.23), 0},
    [SKYLINE] = {&NGVisualAsset_skyline, NG_PARALLAX_WIDTH_INFINITE, 0, 21, Z_SKYLINE, FIX(0.1),
                 FIX(0.35), 0},
    [HOUSES] = {&NGVisualAsset_block, LOT_X, 0, 48, Z_HOUSES, FIX(0.5), FIX_ONE, FIX_ONE},
    [LOT] = {&NGVisualAsset_lot, 384, LOT_X - 1, 112, Z_HOUSES + 1, FIX(0.5), FIX_ONE, FIX_ONE},
    [TRAIN] = {&NGVisualAsset_train, 800, -2000, 76, Z_TRAIN, FIX(0.5), FIX_ONE, FIX_ONE},
};
static NGParallaxHandle layer[LAYERS];

/* From the night above to the glow of the city, 5 lines each. The horizon is lower when the
 * camera steps back, so the last color goes on for a while */
#define SKY_BLEND 14
#define SKY_STEPS (SKY_BLEND + 4)
static NGColor sky[SKY_STEPS];

static void create_layers(void) {
    for (u8 i = 0; i < LAYERS; i++) {
        const Layer *l = &layers[i];
        layer[i] =
            NGParallaxCreate(l->asset, l->width, l->asset->height_pixels, l->follow_x, l->follow_y);
        NGParallaxAddToScene(layer[i], l->x, l->y, l->z);
        NGParallaxSetZoomScale(layer[i], l->zoom);
        NGParallaxSetShakeScale(layer[i], l->zoom ? FIX_ONE : 0);
    }
    NGParallaxSetAutoScroll(layer[CLOUDS], FIX(0.22), 0);

    static const u8 stops[3][3] = {{2, 1, 7}, {12, 5, 14}, {27, 12, 13}};
    for (u8 i = 0; i < SKY_BLEND; i++) {
        const u8 *a = stops[i / (SKY_BLEND / 2)], *b = a + 3;
        s16 t = i % (SKY_BLEND / 2);
        sky[i] = NG_RGB(a[0] + (b[0] - a[0]) * t / (SKY_BLEND / 2),
                        a[1] + (b[1] - a[1]) * t / (SKY_BLEND / 2),
                        a[2] + (b[2] - a[2]) * t / (SKY_BLEND / 2));
    }
    for (u8 i = SKY_BLEND; i < SKY_STEPS; i++)
        sky[i] = sky[SKY_BLEND - 1];
    NGRasterInit(&ng_arena_state, SKY_STEPS + 8);
    /* Below the horizon there is no gap in the picture, so the last step can be the first
     * one of the next picture already. It shows when an upload runs into the top lines */
    NGPalSetBackdrop(sky[0]);
    NGRasterAddBackdrop(0, 5, sky, SKY_STEPS);
}

/* === Light === */

/* For people. The street is darker than they are */
#define AMBIENT_R 24
#define AMBIENT_G 22
#define AMBIENT_B 27
#define GROUND_R  15
#define GROUND_G  13
#define GROUND_B  20

#define LAMP_R 22
#define LAMP_G 18
#define LAMP_B 11

static u8 flash_frames, flash_r, flash_g, flash_b;
static s16 flash_x, flash_y;

void WorldFlash(fixed x, fixed y, u8 r, u8 g, u8 b) {
    flash_x = FIX_INT(x);
    flash_y = FIX_INT(y);
    flash_r = r;
    flash_g = g;
    flash_b = b;
    flash_frames = 8;
}

/* === Street lamps, the barrel, steam: a few actors that wait where the camera is === */

#define LAMPS      4
#define LAMP_Y     233
#define BARREL_Y   238
#define STEAM_Y    239
#define MANHOLE_Y  279
#define NEAR_SPOTS 2

typedef struct {
    s16 x, y;
} Spot;

static const Spot lamps[LAMPS] = {{250, LAMP_Y}, {800, LAMP_Y}, {1370, LAMP_Y}, {1930, LAMP_Y}};
static const Spot barrels[2] = {{905, BARREL_Y}, {1742, BARREL_Y}};
static const Spot steams[4] = {
    {470, MANHOLE_Y}, {686, STEAM_Y}, {1238, MANHOLE_Y}, {1710, STEAM_Y}};

static NGActorHandle post_actor, lamp_actor, barrel_actor, fire_actor, steam_actor;
static u8 lamp_now, barrel_now, steam_now;

/* The one that is closest to the middle of the picture */
static u8 closest(const Spot *spots, u8 count) {
    s16 middle = (s16)((view_left + view_right) >> 1);
    u8 best = 0;
    s16 distance = 0x7FFF;
    for (u8 i = 0; i < count; i++) {
        s16 d = Distance(spots[i].x, middle);
        if (d < distance) {
            distance = d;
            best = i;
        }
    }
    return best;
}

static NGActorHandle create_prop(const NGVisualAsset *asset, s16 origin_x, s16 origin_y, s16 x,
                                 s16 y) {
    NGActorHandle a = NGActorCreate(asset);
    NGActorSetAnchorPixels(a, origin_x, origin_y);
    NGActorAddToScene(a, FIX(x), FIX(y), DepthOf(y));
    return a;
}

static void create_spots(void) {
    post_actor = create_prop(&NGVisualAsset_post, 8, 168, lamps[0].x, lamps[0].y);
    lamp_actor = create_prop(&NGVisualAsset_lamp, 16, 232, lamps[0].x, lamps[0].y);
    barrel_actor = create_prop(&NGVisualAsset_barrel, 24, 58, barrels[0].x, barrels[0].y);
    fire_actor = create_prop(&NGVisualAsset_fire, 16, 48, barrels[0].x, barrels[0].y - 45);
    NGActorSetZ(fire_actor, DepthOf(BARREL_Y) - 1);
    steam_actor = create_prop(&NGVisualAsset_steam, 24, 95, steams[0].x, steams[0].y);
    lamp_now = barrel_now = steam_now = 0;
}

static void update_spots(void) {
    u8 i = closest(lamps, LAMPS);
    if (i != lamp_now) {
        lamp_now = i;
        NGActorSetPos(post_actor, FIX(lamps[i].x), FIX(lamps[i].y));
        NGActorSetPos(lamp_actor, FIX(lamps[i].x), FIX(lamps[i].y));
    }
    i = closest(barrels, 2);
    if (i != barrel_now) {
        barrel_now = i;
        NGActorSetPos(barrel_actor, FIX(barrels[i].x), FIX(barrels[i].y));
        NGActorSetPos(fire_actor, FIX(barrels[i].x), FIX(barrels[i].y - 45));
    }
    i = closest(steams, 4);
    if (i != steam_now) {
        steam_now = i;
        NGActorSetPos(steam_actor, FIX(steams[i].x), FIX(steams[i].y));
        NGActorSetZ(steam_actor, DepthOf(steams[i].y));
    }
}

/* === Furniture. It hops when a train goes by === */

typedef struct {
    const NGVisualAsset *asset;
    s16 origin_x, origin_y, x;
} Furniture;

#define FURNITURE   9
#define FURNITURE_Y 234

static const Furniture furniture[FURNITURE] = {
    {&NGVisualAsset_hydrant, 16, 44, 132},  {&NGVisualAsset_mailbox, 24, 58, 372},
    {&NGVisualAsset_booth, 24, 120, 590},   {&NGVisualAsset_sacks, 32, 42, 760},
    {&NGVisualAsset_hydrant, 16, 44, 1090}, {&NGVisualAsset_booth, 24, 120, 1180},
    {&NGVisualAsset_sacks, 32, 42, 1300},   {&NGVisualAsset_mailbox, 24, 58, 1500},
    {&NGVisualAsset_sacks, 32, 42, 1860},
};
static NGActorHandle furniture_actor[FURNITURE];

/* What is out of the picture for long does not have to follow the camera */
u8 WorldIsNear(s16 x) {
    return x > view_left - 100 && x < view_right + 100;
}

static void update_furniture(void) {
    u8 next = game.frame & 15;
    if (next < FURNITURE)
        NGActorSetVisible(furniture_actor[next], WorldIsNear(furniture[next].x));
    static u8 was_rumbling;
    u8 rumbling = WorldIsRumbling();
    if (!rumbling && !was_rumbling)
        return;
    was_rumbling = rumbling;
    /* Those with an even number go up when the others come down */
    for (u8 i = 0; i < FURNITURE; i++) {
        if (!WorldIsNear(furniture[i].x))
            continue;
        s16 up = rumbling && ((game.frame + i * 3) & 3) == 0;
        NGActorSetPos(furniture_actor[i], FIX(furniture[i].x), FIX(FURNITURE_Y - up));
    }
}

/* === The train === */

#define TRAIN_LENGTH 800
#define TRAIN_SPEED  FIX(9)

enum { TRAIN_AWAY, TRAIN_COMES, TRAIN_PASSES, TRAIN_BRAKES, TRAIN_WAITS };

static struct {
    u8 state;
    u8 stops;
    fixed x, speed;
    u16 wait;
} train;

void WorldSendTrain(u8 stops) {
    if (train.state != TRAIN_AWAY && !stops)
        return;
    train.state = TRAIN_COMES;
    train.stops = stops;
    train.wait = 50;
    NGSfxPlayPriority(NGSFX_TRAIN, NG_PAN_CENTER, NG_SFX_PRIORITY_HIGH);
}

u8 WorldTrainHasStopped(void) {
    return train.state == TRAIN_WAITS;
}

void WorldTrainLeave(void) {
    train.state = TRAIN_PASSES;
    train.speed = 0;
    NGSfxPlayPriority(NGSFX_TRAIN, NG_PAN_CENTER, NG_SFX_PRIORITY_HIGH);
}

u8 WorldIsBusy(void) {
    return WorldIsRumbling() || zoom != zoom_target || boss || FoesCount() > 2;
}

u8 WorldIsRumbling(void) {
    return train.state == TRAIN_PASSES || train.state == TRAIN_BRAKES ||
           (train.state == TRAIN_COMES && train.wait < 30);
}

static void update_train(void) {
    s16 near_edge = (s16)(view_left >> 1); /* The left edge of the picture, at the houses */
    switch (train.state) {
        case TRAIN_AWAY:
            /* Not behind the logo, there would be too many sprites next to each other */
            if (game.act != ACT_TITLE && !--train.wait)
                WorldSendTrain(0);
            return;
        case TRAIN_COMES:
            if (train.wait == 30)
                NGCameraShake(1, 40);
            if (--train.wait)
                return;
            train.state = train.stops ? TRAIN_BRAKES : TRAIN_PASSES;
            train.speed = TRAIN_SPEED;
            train.x = FIX(near_edge - TRAIN_LENGTH);
            break;
        case TRAIN_PASSES:
            if (train.speed < TRAIN_SPEED)
                train.speed += FIX(0.08);
            break;
        case TRAIN_BRAKES: {
            /* The head stops at the right edge of the picture */
            fixed rest = FIX(near_edge + 330 - TRAIN_LENGTH) - train.x;
            train.speed = rest >> 4;
            if (train.speed > TRAIN_SPEED)
                train.speed = TRAIN_SPEED;
            if (train.speed < FIX(0.15)) {
                train.state = TRAIN_WAITS;
                train.speed = 0;
            }
            break;
        }
        default:
            break;
    }
    /* Two axles over a joint of the rails, and then the next two */
    static u8 beat;
    if (train.speed > FIX(5)) {
        beat = (u8)(beat < 35 ? beat + 1 : 0);
        if ((beat == 0 || beat == 10) && !NGCameraIsShaking())
            NGCameraShake(2, beat ? 5 : 6);
    }
    train.x += train.speed;
    s16 x = FIX_INT(train.x);
    if (x > near_edge + 420) {
        train.state = TRAIN_AWAY;
        train.wait = (u16)RandomBetween(700, 1100);
        x = -2000;
    }
    NGParallaxSetOffset(layer[TRAIN], x, layers[TRAIN].y);
}

/* === Cars === */

typedef struct {
    NGActorHandle actor;
    fixed x, speed;
    u8 kind;
    u8 lane; /* 0 is far away and goes to the left */
    u16 wait;
} Car;

enum { CAR_CAB, CAR_SEDAN, CAR_VAN, CAR_KINDS };

static const NGVisualAsset *const car_assets[CAR_KINDS] = {&NGVisualAsset_cab, &NGVisualAsset_sedan,
                                                           &NGVisualAsset_van};

#define CARS 2
static Car cars[CARS];

static void send_car(Car *c) {
    /* One is enough while many people fight in front of it */
    if ((boss || FoesCount() > 2) &&
        (cars[0].actor != NG_ACTOR_INVALID || cars[1].actor != NG_ACTOR_INVALID)) {
        c->wait = 60;
        return;
    }
    /* The van has something written on it, which would be mirrored in the other lane */
    c->kind = (u8)(c->lane ? NGMulu16(Random(), CAR_KINDS) >> 16 : Random() & 1);
    const NGVisualAsset *asset = car_assets[c->kind];
    c->actor = NGActorCreate(asset);
    NGActorSetLayer(c->actor, NG_GRAPHIC_LAYER_WORLD);
    NGActorSetAnchorPixels(c->actor, 80, (s16)(asset->height_pixels - 6));
    NGActorSetHFlip(c->actor, !c->lane);
    fixed speed = FIX(3) + ((fixed)Random() << 1);
    if (c->lane) {
        c->x = FIX(view_left - 90);
        c->speed = speed;
    } else {
        c->x = FIX(view_right + 90);
        c->speed = -speed;
    }
    NGActorAddToScene(c->actor, c->x, FIX(c->lane ? 213 : 203), (u8)(Z_CARS + c->lane));
    if ((Random() & 7) == 0)
        NGSfxPlayPriority(NGSFX_HONK, NG_PAN_CENTER, NG_SFX_PRIORITY_LOW);
}

static void update_cars(s16 moved) {
    u8 headlights = 0;
    for (u8 i = 0; i < CARS; i++) {
        Car *c = &cars[i];
        if (c->actor == NG_ACTOR_INVALID) {
            if (!--c->wait)
                send_car(c);
            continue;
        }
        /* The road is further away than the pavement, the other lane even more */
        c->x += c->speed + (FIX(moved) >> (c->lane ? 2 : 1));
        s16 x = FIX_INT(c->x);
        NGActorSetPos(c->actor, c->x, FIX(c->lane ? 213 : 203));
        NGActorSetFrame(c->actor, (game.frame >> 1) & 1);
        if (x < view_left - 100 || x > view_right + 100) {
            NGActorDestroy(c->actor);
            c->actor = NG_ACTOR_INVALID;
            c->wait = (u16)RandomBetween(40, 260);
            continue;
        }
        if (c->lane) {
            NGDynLightSetPoint(&world_light, LIGHT_CAR, (s16)(x + 85), 205, 34, 24, 23, 15, 120);
            headlights = 1;
        }
    }
    NGDynLightSetEnabled(&world_light, LIGHT_CAR, headlights);
}

/* === People on the other side === */

typedef struct {
    NGActorHandle actor;
    fixed x; /* At the houses */
    u8 who;
} Walker;

#define WALKERS 3
static Walker walkers[WALKERS];

static void update_walkers(void) {
    /* One of them in each frame */
    Walker *w = &walkers[game.frame & 3];
    if ((game.frame & 3) >= WALKERS)
        return;
    u8 left = w->who & 1;
    w->x += left ? FIX(-1.6) : FIX(1.4);
    s16 on_screen = (s16)(FIX_INT(w->x) - (view_left >> 1));
    if (on_screen < -40)
        w->x += FIX(480);
    else if (on_screen > 440)
        w->x -= FIX(480);
    NGActorSetFrame(w->actor, (u8)(left * 6 + ((game.frame >> 3) + w->who) % 6));
}

static void place_walkers(u8 moved) {
    for (u8 i = 0; i < WALKERS; i++) {
        if (!moved && i != (game.frame & 3))
            continue;
        Walker *w = &walkers[i];
        NGActorSetPos(w->actor, at_houses(FIX_INT(w->x)), FIX(190));
    }
}

/* === Neon signs === */

#define SIGNS 4

static const Spot signs[SIGNS] = {{496, 56}, {202, 122}, {612, 122}, {704, 122}};
static NGActorHandle sign_actor[SIGNS];
static u8 sign_dark[SIGNS];

static void update_signs(u8 moved) {
    for (u8 i = 0; moved && i < SIGNS; i++)
        NGActorSetPos(sign_actor[i], at_houses(signs[i].x), FIX(signs[i].y));
    u8 i = game.frame & 3;
    if (sign_dark[i]) {
        sign_dark[i]--;
    } else if ((Random() & 63) == 0) {
        sign_dark[i] = (u8)RandomBetween(1, 8);
    }
    NGActorSetFrame(sign_actor[i], (u8)(i * 2 + ((sign_dark[i] & 3) != 0)));
}

/* === Birds === */

#define BIRDS     3
#define SPOTS     6
#define SKY_BIRDS 3

typedef struct {
    NGActorHandle actor;
    fixed x, y, h, vx, vh;
    u8 phase;
} Bird;

static Bird birds[BIRDS], sky_birds[SKY_BIRDS];
static u8 flock_flies;
static u16 flock_wait, sky_wait;
static const Spot flocks[SPOTS] = {{215, 262},  {560, 286},  {980, 250},
                                   {1330, 284}, {1600, 262}, {1950, 250}};

static void land_flock(void) {
    /* On the next spot that is out of sight, to the right */
    for (u8 i = 0; i < SPOTS; i++) {
        if (flocks[i].x < view_right + 40)
            continue;
        for (u8 b = 0; b < BIRDS; b++) {
            Bird *bird = &birds[b];
            bird->x = FIX(flocks[i].x + b * 22 - 22);
            bird->y = FIX(flocks[i].y + (b & 1) * 9 - 4);
            bird->h = 0;
            NGActorSetHFlip(bird->actor, b == 1);
            NGActorSetPos(bird->actor, bird->x, bird->y);
            NGActorSetZ(bird->actor, DepthOf(FIX_INT(bird->y)));
            NGActorSetVisible(bird->actor, 1);
        }
        flock_flies = 0;
        return;
    }
    flock_wait = 60;
}

static void scare_flock(void) {
    flock_flies = 1;
    NGSfxPlayPan(NGSFX_FLUTTER, WorldPan(birds[0].x));
    for (u8 b = 0; b < BIRDS; b++) {
        Bird *bird = &birds[b];
        bird->vx = (fixed)RandomBetween(-190, 190) << 10;
        bird->vh = FIX(1.4) + ((fixed)Random() << 0);
        NGActorSetHFlip(bird->actor, bird->vx < 0);
        NGActorSetZ(bird->actor, Z_EFFECT - 4);
    }
}

static void update_flock(void) {
    if (flock_wait) {
        if (!--flock_wait)
            land_flock();
        return;
    }
    s16 x = FIX_INT(birds[0].x), y = FIX_INT(birds[0].y);
    if (!flock_flies) {
        /* Dinner */
        Bird *bird = &birds[game.frame % BIRDS];
        u8 frame = (u8)(((game.frame >> 3) + bird->phase) & 7);
        NGActorSetFrame(bird->actor, frame == 2 || frame == 4 ? 1 : (frame == 6) << 1);
        if (Distance(x, FighterX(&hero.f)) < 74 && Distance(y, FighterY(&hero.f)) < 40)
            scare_flock();
        else if (FoesFrighten(x))
            scare_flock();
        else if (x < view_left - 60)
            flock_wait = 30;
        return;
    }
    u8 gone = 1;
    for (u8 b = 0; b < BIRDS; b++) {
        Bird *bird = &birds[b];
        bird->x += bird->vx;
        bird->h += bird->vh;
        bird->vh += FIX(0.04);
        NGActorSetPos(bird->actor, bird->x, bird->y - bird->h);
        NGActorSetFrame(bird->actor, (u8)(3 + ((game.frame >> 1) + b * 2) % 6));
        if (FIX_INT(bird->y - bird->h) > view_top - 20)
            gone = 0;
    }
    if (gone) {
        for (u8 b = 0; b < BIRDS; b++)
            NGActorSetVisible(birds[b].actor, 0);
        flock_wait = 200;
    }
}

/* A few cross the sky now and then */
static void update_sky_birds(void) {
    if (sky_wait) {
        if (--sky_wait == 0) {
            for (u8 i = 0; i < SKY_BIRDS; i++) {
                sky_birds[i].x = FIX(330 + i * 17);
                sky_birds[i].y = FIX(14 + ((i * 11) & 15));
                NGActorSetVisible(sky_birds[i].actor, 1);
            }
        }
        return;
    }
    for (u8 i = 0; i < SKY_BIRDS; i++) {
        Bird *b = &sky_birds[i];
        b->x -= FIX(1.1);
        NGActorSetPos(b->actor, b->x, b->y + (NGSin((angle_t)(game.frame + i * 60)) << 2));
        NGActorSetFrame(b->actor, (u8)(3 + ((game.frame >> 2) + i) % 6));
    }
    if (sky_birds[SKY_BIRDS - 1].x < FIX(-20)) {
        sky_wait = (u16)RandomBetween(200, 500);
        for (u8 i = 0; i < SKY_BIRDS; i++)
            NGActorSetVisible(sky_birds[i].actor, 0);
    }
}

/* === A newspaper in the wind, and somebody small who is in a hurry === */

static struct {
    NGActorHandle actor;
    fixed x;
    s16 y;
    u16 wait;
} paper, rat;

static void update_litter(void) {
    if (paper.wait) {
        if (--paper.wait == 0) {
            paper.x = FIX(view_right + 20);
            paper.y = RandomBetween(WALK_TOP + 4, WALK_BOTTOM - 8);
            NGActorSetZ(paper.actor, DepthOf(paper.y));
            NGActorSetVisible(paper.actor, 1);
        }
    } else {
        paper.x -= FIX(1.7);
        fixed jump = NGSin((angle_t)(game.frame * 3));
        if (jump < 0)
            jump = -jump;
        NGActorSetPos(paper.actor, paper.x, FIX(paper.y) - (jump << 4) - FIX(12));
        NGActorSetFrame(paper.actor, (u8)(11 + (game.frame >> 3) % 6));
        if (FIX_INT(paper.x) < view_left - 20) {
            NGActorSetVisible(paper.actor, 0);
            paper.wait = (u16)RandomBetween(100, 500);
        }
    }

    if (rat.wait) {
        if (--rat.wait == 0) {
            rat.x = FIX(view_left - 16);
            NGActorSetVisible(rat.actor, 1);
        }
    } else {
        rat.x += FIX(2.6);
        NGActorSetPos(rat.actor, rat.x, FIX(WALK_TOP));
        NGActorSetFrame(rat.actor, (u8)(9 + ((game.frame >> 2) & 1)));
        if (FIX_INT(rat.x) > view_right + 20) {
            NGActorSetVisible(rat.actor, 0);
            rat.wait = (u16)RandomBetween(500, 1500);
        }
    }
}

/* === Light === */

/* The pavement is flat, and so the light is the same for all colors of a place. Zones of two
 * tiles, in two rows, have a palette each. The engine could do this as well, for any shape
 * and four lights, but this way a zone costs a tenth */
#define ZONES           14
#define ZONE_WIDTH      32
#define ZONE_ROWS       2
#define ZONES_PER_FRAME 4
#define LEVELS          32

static NGTilemapHandle ground;
static u8 ground_palettes;
/* Each color of the pavement in each brightness, ready to be put together */
static NGColor reds[15][LEVELS], greens[15][LEVELS], blues[15][LEVELS];
/* How much of a light is left, by the square of the distance */
static u8 falloff[64];

static void create_ground(void) {
    ground = NGTilemapCreate(&NGTilemapAsset_ground);
    ground_palettes = NGPalAlloc(ZONES * ZONE_ROWS);
    NGTilemapSetZonePalettes(ground, ground_palettes, ZONES, ZONE_WIDTH / 16);
    NGTilemapSetZoneSplit(ground, 3);
    NGTilemapAddToScene(ground, 0, FIX(208), Z_GROUND);

    for (u8 i = 0; i < 15; i++) {
        const NGDynLightBucket *c = &ground_material.buckets[i];
        for (u8 level = 0; level < LEVELS; level++) {
            reds[i][level] = NG_RGB((c->r * level) >> 5, 0, 0);
            greens[i][level] = NG_RGB(0, (c->g * level) >> 5, 0);
            blues[i][level] = NG_RGB(0, 0, (c->b * level) >> 5);
        }
    }
    for (u8 i = 0; i < 64; i++) {
        u16 rest = (u16)(63 - i);
        falloff[i] = (u8)((rest * rest) >> 6);
    }
}

static void light_zone(s16 x, s16 y, u8 palette) {
    NGColor *colors = NGPalQueueAlloc(palette);
    if (!colors)
        return;
    u16 r = GROUND_R << 6, g = GROUND_G << 6, b = GROUND_B << 6;
    for (u8 i = 0; i < NG_DYNLIGHT_MAX; i++) {
        const NGDynLight *l = &world_light.lights[i];
        if (!l->active)
            continue;
        s16 dx = (s16)(l->x - x), dy = (s16)(l->y - y);
        if (dx < -255 || dx > 255 || dy < -255 || dy > 255)
            continue;
        u16 d = (u16)((NGMuls16(dx, dx) + NGMuls16(dy, dy)) >> 10);
        if (d > 63)
            continue;
        u16 rest = falloff[d];
        if (i == LIGHT_LAMP) { /* When the lamp fails, one sees it on people. Zones would jump */
            r = (u16)(r + rest * LAMP_R);
            g = (u16)(g + rest * LAMP_G);
            b = (u16)(b + rest * LAMP_B);
            continue;
        }
        r = (u16)(r + rest * l->r);
        g = (u16)(g + rest * l->g);
        b = (u16)(b + rest * l->b);
    }
    r = (u16)NG_MIN(r >> 6, LEVELS - 1);
    g = (u16)NG_MIN(g >> 6, LEVELS - 1);
    b = (u16)NG_MIN(b >> 6, LEVELS - 1);
    const NGColor *red = &reds[0][r], *green = &greens[0][g], *blue = &blues[0][b];
    *colors++ = NG_COLOR_REFERENCE;
    for (u8 i = 0; i < 15; i++) {
        *colors++ = (NGColor)(*red | *green | *blue);
        red += LEVELS;
        green += LEVELS;
        blue += LEVELS;
    }
}

static void light_column(s16 zone, u8 row) {
    light_zone((s16)(zone * ZONE_WIDTH + ZONE_WIDTH / 2), row ? 275 : 225,
               (u8)(ground_palettes + (row ? ZONES : 0) + zone % ZONES));
}

/* Some zones in each frame, all of those in the picture after each other */
static void light_ground(void) {
    static u8 next;
    static s16 lit_first, lit_last;
    s16 first = (s16)(view_left >> 5), last = (s16)(view_right >> 5);
    u8 visible = (u8)(last - first + 1);

    /* What comes into the picture has the colors of what left it at the other side */
    if (first < lit_first) {
        light_column(first, 0);
        light_column(first, 1);
    }
    if (last > lit_last) {
        light_column(last, 0);
        light_column(last, 1);
    }
    lit_first = first;
    lit_last = last;

    u8 count = WorldIsBusy() && !(game.frame & 1) ? 1 : ZONES_PER_FRAME;
    for (u8 i = 0; i < count; i++) {
        if (next >= visible * ZONE_ROWS)
            next = 0;
        light_column((s16)(first + (next >> 1)), next & 1);
        next++;
    }
}

static void update_light(void) {
    /* The lamp has seen better days */
    const Spot *l = &lamps[lamp_now];
    u8 weak = (game.frame & 0x1C0) == 0x40 && (Random() & 3) == 0;
    NGDynLightSetPoint(&world_light, LIGHT_LAMP, (s16)(l->x + 44), 130, 60, weak ? 8 : LAMP_R,
                       weak ? 6 : LAMP_G, weak ? 4 : LAMP_B, 210);

    /* A heavy blow is brighter than the fire */
    if (flash_frames) {
        flash_frames--;
        NGDynLightSetPoint(&world_light, LIGHT_FIRE, flash_x, flash_y, 50,
                           (u8)(flash_r * flash_frames >> 3), (u8)(flash_g * flash_frames >> 3),
                           (u8)(flash_b * flash_frames >> 3), 230);
    } else {
        s16 flicker =
            (s16)((NGSin((angle_t)(game.frame * 11)) + NGSin((angle_t)(game.frame * 29))) >> 14);
        NGDynLightSetPoint(&world_light, LIGHT_FIRE, barrels[barrel_now].x, BARREL_Y - 44, 34,
                           (u8)(26 + (flicker >> 1)), (u8)(14 + (flicker >> 1)), 4, 170);
    }

    /* The windows of the train throw one patch of light after the other */
    u8 passing =
        train.state == TRAIN_PASSES || train.state == TRAIN_BRAKES || train.state == TRAIN_WAITS;
    if (passing) {
        s16 head = (s16)(FIX_INT(train.x) + (view_left - (view_left >> 1)));
        s16 middle = (s16)((view_left + view_right) >> 1);
        if (head > middle + 60 || head + TRAIN_LENGTH < middle - 60) {
            passing = 0;
        } else {
            u8 bright = ((FIX_INT(train.x) & 63) < 40) ? 26 : 9;
            s16 x = (s16)(middle - 60 + (FIX_INT(train.x) & 127));
            NGDynLightSetPoint(&world_light, LIGHT_TRAIN, x, 130, 50, bright, (u8)(bright - 3),
                               (u8)(bright >> 1), 260);
        }
    }
    NGDynLightSetEnabled(&world_light, LIGHT_TRAIN, passing);

    light_ground();
}

/* === All of it === */

static NGActorHandle create_far(const NGVisualAsset *asset, u8 z) {
    NGActorHandle a = NGActorCreate(asset);
    NGActorSetLayer(a, NG_GRAPHIC_LAYER_WORLD);
    NGActorAddToScene(a, FIX(-300), 0, z);
    return a;
}

static NGActorHandle create_small(void) {
    NGActorHandle a = NGActorCreate(&NGVisualAsset_birds);
    NGActorSetAnchorPixels(a, 16, 30);
    NGActorAddToScene(a, FIX(-300), 0, 0);
    NGActorSetVisible(a, 0);
    return a;
}

void WorldInit(void) {
    zoom = zoom_target = NG_CAM_SCALE_100;
    NGCameraSetScale(zoom);
    /* All layers have the sprites for the widest view from the beginning. To load all of them
     * again in the middle of a fight takes more than one VBlank */
    NGCameraPlanScale(ZOOM_WIDEST);
    WorldSetLimits(0, STREET_LENGTH);
    WorldLookAt(160, 1);
    update_camera();
    create_layers();

    create_ground();
    NGDynLightWorldInit(&world_light, AMBIENT_R, AMBIENT_G, AMBIENT_B);

    create_spots();
    for (u8 i = 0; i < FURNITURE; i++) {
        const Furniture *f = &furniture[i];
        furniture_actor[i] = create_prop(f->asset, f->origin_x, f->origin_y, f->x, FURNITURE_Y);
    }
    for (u8 i = 0; i < CARS; i++) {
        cars[i].actor = NG_ACTOR_INVALID;
        cars[i].lane = i;
        cars[i].wait = (u16)(30 + i * 70);
    }
    for (u8 i = 0; i < WALKERS; i++) {
        Walker *w = &walkers[i];
        w->actor = create_far(&NGVisualAsset_walkers, (u8)(Z_WALKERS + i));
        NGActorSetAnchorPixels(w->actor, 15, 44);
        w->who = i;
        if (i == 2)
            NGActorSetPalette(w->actor, NGPAL_WALKERS2);
        NGActorSetHFlip(w->actor, i & 1);
        w->x = FIX(60 + i * 150);
    }
    for (u8 i = 0; i < SIGNS; i++) {
        sign_actor[i] = create_far(&NGVisualAsset_neon, Z_NEON);
        NGActorSetFrame(sign_actor[i], (u8)(i * 2));
        sign_dark[i] = 0;
    }
    /* The one of the hotel is higher up, behind the train */
    NGActorSetLayer(sign_actor[0], NG_GRAPHIC_LAYER_BACKGROUND);
    NGActorSetZ(sign_actor[0], Z_HOTEL);
    for (u8 i = 0; i < BIRDS; i++) {
        birds[i].actor = create_small();
        birds[i].phase = (u8)(i * 3);
    }
    for (u8 i = 0; i < SKY_BIRDS; i++) {
        NGActorHandle a = sky_birds[i].actor = create_small();
        NGActorSetLayer(a, NG_GRAPHIC_LAYER_BACKGROUND);
        NGActorSetZ(a, Z_SKY_BIRDS);
        NGActorSetScreenSpace(a, 1);
        NGActorSetScale(a, 144, 144);
        NGActorSetHFlip(a, 1);
    }
    paper.actor = create_small();
    rat.actor = create_small();
    NGActorSetZ(rat.actor, DepthOf(WALK_TOP));
    paper.wait = 90;
    rat.wait = 700;
    flock_flies = 0;
    flock_wait = 1;
    sky_wait = 200;
    train.state = TRAIN_AWAY;
    train.wait = 400;
    flash_frames = 0;

    update_light();
    for (s16 zone = 0; zone < ZONES; zone++) {
        light_column(zone, 0);
        light_column(zone, 1);
    }
}

void WorldShake(u8 pixels, u8 frames) {
    NGCameraShake(pixels, frames);
    if (pixels >= 3 && !flock_flies && !flock_wait && FIX_INT(birds[0].x) < view_right)
        scare_flock();
}

void WorldUpdate(void) {
    s16 last = view_left;
    update_zoom();
    update_camera();
    update_train();
    update_cars((s16)(view_left - last));
    update_spots();
    update_furniture();
    update_walkers();
    place_walkers(view_left != last);
    update_signs(view_left != last || game.act_frames < 2);
    update_flock();
    update_sky_birds();
    update_litter();
    update_light();
}
