/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* Ninth Avenue. The houses are far away and move at half the speed of the pavement, and
 * so does everything that belongs to them: trains, neon signs, people on the other side.
 * It is dark, and four lights move through the scene and change the colors of everybody, of what
 * stands and drives there, and of the pavement: a street lamp, a burning barrel, headlights, and
 * the shops behind them or the windows of a train. */

#include "world.h"
#include "foes.h"
#include "hero.h"
#include "shade.h"

NGDynLightWorld world_light;

enum { LIGHT_LAMP, LIGHT_FIRE, LIGHT_HOUSES, LIGHT_CAR };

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
#define ZOOM_EVERY 3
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
    [SKYLINE] = {&NGVisualAsset_skyline, NG_PARALLAX_WIDTH_INFINITE, 0, -6, Z_SKYLINE, FIX(0.1),
                 FIX(0.62), 0},
    [HOUSES] = {&NGVisualAsset_block, LOT_X, 0, 48, Z_HOUSES, FIX(0.5), FIX_ONE, FIX_ONE},
    [LOT] = {&NGVisualAsset_lot, 384, LOT_X - 1, 112, Z_HOUSES + 1, FIX(0.5), FIX_ONE, FIX_ONE},
    [TRAIN] = {&NGVisualAsset_train, 800, -2000, 80, Z_TRAIN, FIX(0.5), FIX_ONE, FIX_ONE},
};
static NGParallaxHandle layer[LAYERS];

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

    /* The skyline is as high as the picture. This is what one sees until it is there */
    NGPalSetBackdrop(NG_RGB(2, 1, 6));
}

/* === Light === */

/* For people. The street is darker than they are */
#define AMBIENT_R 13
#define AMBIENT_G 12
#define AMBIENT_B 20
#define GROUND_R  7
#define GROUND_G  6
#define GROUND_B  12

#define LAMP_R 30
#define LAMP_G 25
#define LAMP_B 14

static u8 train_shines; /* Its windows are above the pavement */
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

#define LAMPS    4
#define LAMP_Y   233
#define BARREL_Y 238
#define STEAM_Y  239
#define STEAMS   4
/* Of the lamp, from its foot */
#define BULB_X 52
#define BULB_Y 134
/* The top of the barrel */
#define FIRE_Y     62
#define NEAR_SPOTS 2

typedef struct {
    s16 x, y;
} Spot;

static const Spot lamps[LAMPS] = {{250, LAMP_Y}, {800, LAMP_Y}, {1370, LAMP_Y}, {1930, LAMP_Y}};
static const Spot barrels[2] = {{905, BARREL_Y}, {1660, BARREL_Y}};
/* Where the pavement has a grate, behind everybody */
static const Spot steams[STEAMS] = {
    {170, STEAM_Y}, {750, STEAM_Y}, {1162, STEAM_Y}, {1742, STEAM_Y}};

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
    post_actor = create_prop(&NGVisualAsset_post, 20, 108, lamps[0].x, lamps[0].y);
    lamp_actor = create_prop(&NGVisualAsset_lamp, 20, 156, lamps[0].x, lamps[0].y);
    barrel_actor = create_prop(&NGVisualAsset_barrel, 24, 77, barrels[0].x, barrels[0].y);
    fire_actor =
        create_prop(&NGVisualAsset_fire, 24, 61, barrels[0].x, (s16)(barrels[0].y - FIRE_Y));
    NGActorSetZ(fire_actor, DepthOf(BARREL_Y) - 1);
    steam_actor = create_prop(&NGVisualAsset_steam, 32, 95, steams[0].x, steams[0].y);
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
        NGActorSetPos(fire_actor, FIX(barrels[i].x), FIX(barrels[i].y - FIRE_Y));
    }
    i = closest(steams, STEAMS);
    if (i != steam_now) {
        steam_now = i;
        NGActorSetPos(steam_actor, FIX(steams[i].x), FIX(steams[i].y));
        NGActorSetZ(steam_actor, DepthOf(steams[i].y));
    }
}

/* === Furniture. It hops when a train goes by === */

/* Two of the same kind are never in the picture, so there is one palette for each kind */
enum { HYDRANT, MAILBOX, BOOTH, SACKS, FURNITURE_KINDS };

typedef struct {
    const NGVisualAsset *asset;
    const NGDynLightMaterial *material;
    s16 origin_x, origin_y;
    u8 palette;
} FurnitureKind;

static const FurnitureKind kinds[FURNITURE_KINDS] = {
    [HYDRANT] = {&NGVisualAsset_hydrant, &hydrant_material, 24, 61, NGPAL_HYDRANT},
    [MAILBOX] = {&NGVisualAsset_mailbox, &mailbox_material, 24, 77, NGPAL_MAILBOX},
    [BOOTH] = {&NGVisualAsset_booth, &booth_material, 40, 157, NGPAL_BOOTH},
    [SACKS] = {&NGVisualAsset_sacks, &sacks_material, 40, 61, NGPAL_SACKS},
};

typedef struct {
    u8 kind;
    s16 x;
} Furniture;

#define FURNITURE   9
#define FURNITURE_Y 234

static const Furniture furniture[FURNITURE] = {
    {HYDRANT, 132}, {MAILBOX, 372}, {BOOTH, 590},    {SACKS, 760},  {HYDRANT, 1090},
    {BOOTH, 1230},  {SACKS, 1310},  {MAILBOX, 1500}, {SACKS, 1860},
};
static Shade furniture_shade[FURNITURE_KINDS], barrel_shade;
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
static Shade car_shade[CAR_KINDS];

#define CARS 2
static Car cars[CARS];

static void send_car(Car *c) {
    /* One is enough while many people fight in front of it */
    if ((boss || FoesCount() > 1) &&
        (cars[0].actor != NG_ACTOR_INVALID || cars[1].actor != NG_ACTOR_INVALID)) {
        c->wait = 60;
        return;
    }
    /* The van has something written on it, which would be mirrored in the other lane */
    c->kind = (u8)(c->lane ? NGMulu16(Random(), CAR_KINDS) >> 16 : Random() & 1);
    /* Two of the same kind would have the same light */
    const Car *other = &cars[!c->lane];
    if (other->actor != NG_ACTOR_INVALID && other->kind == c->kind)
        c->kind = !c->kind;
    const NGVisualAsset *asset = car_assets[c->kind];
    c->actor = NGActorCreate(asset);
    NGActorSetLayer(c->actor, NG_GRAPHIC_LAYER_WORLD);
    NGActorSetAnchorPixels(c->actor, 80, (s16)(asset->height_pixels - 3));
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
    ShadeUpdate(&car_shade[c->kind], FIX_INT(c->x), 180, !c->lane);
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
        NGActorSetFrame(c->actor, (game.frame >> 1) & 3);
        if (x < view_left - 100 || x > view_right + 100) {
            NGActorDestroy(c->actor);
            c->actor = NG_ACTOR_INVALID;
            c->wait = (u16)RandomBetween(40, 260);
            continue;
        }
        if (c->lane) {
            NGDynLightSetPoint(&world_light, LIGHT_CAR, (s16)(x + 95), 200, 40, 31, 29, 18, 150);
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

#define WALKERS   3
#define WALKERS_Y 198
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
    NGActorSetFrame(w->actor, (u8)(((game.frame >> 3) + w->who * 3) & 7));
}

static void place_walkers(u8 moved) {
    for (u8 i = 0; i < WALKERS; i++) {
        if (!moved && i != (game.frame & 3))
            continue;
        Walker *w = &walkers[i];
        NGActorSetPos(w->actor, at_houses(FIX_INT(w->x)), FIX(WALKERS_Y));
    }
}

/* === Neon signs === */

#define SIGNS 4

static const Spot signs[SIGNS] = {{496, 56}, {255, 122}, {676, 122}, {772, 122}};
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
    NGActorSetPalette(sign_actor[i], (sign_dark[i] & 3) ? NGPAL_NEON_OFF : NGPAL_NEON);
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
        NGActorSetFrame(bird->actor, (u8)(3 + (((game.frame >> 1) + b * 3) & 7)));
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
        NGActorSetFrame(b->actor, (u8)(3 + (((game.frame >> 2) + i * 3) & 7)));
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
        NGActorSetFrame(paper.actor, (u8)(2 + (game.frame >> 3) % 7));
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
        NGActorSetFrame(rat.actor, (u8)((game.frame >> 2) & 1));
        if (FIX_INT(rat.x) > view_right + 20) {
            NGActorSetVisible(rat.actor, 0);
            rat.wait = (u16)RandomBetween(500, 1500);
        }
    }
}

/* === Light === */

/* The pavement is flat, and so the light is the same for all colors of a place. Each column of
 * tiles has two palettes, one above the other. The engine could do this as well, for any shape
 * and four lights, but this way a place costs a tenth. Some of them are looked at in each frame,
 * and only those that have changed get new colors */
#define ZONES       28
#define ZONE_ROWS   2
#define LEVELS      32
#define BRIGHTEST   26 /* Brighter than this one does not see the cracks */
#define UPPER_ROW_Y 236
#define LOWER_ROW_Y 266

static NGTilemapHandle ground;
static u8 ground_palettes;
/* Each color of the pavement in each brightness, ready to be put together */
static NGColor reds[15][LEVELS], greens[15][LEVELS], blues[15][LEVELS];
/* How much of a light is left, by the square of the distance */
static u8 falloff[64];
/* The levels that a palette was made for */
static u16 zone_levels[ZONES * ZONE_ROWS];

static void create_ground(void) {
    ground = NGTilemapCreate(&NGTilemapAsset_ground);
    ground_palettes = NGPalAlloc(ZONES * ZONE_ROWS);
    NGTilemapSetZonePalettes(ground, ground_palettes, ZONES, 1);
    NGTilemapSetZoneSplit(ground, 3);
    NGTilemapAddToScene(ground, 0, FIX(208), Z_GROUND);

    for (u8 i = 0; i < 15; i++) {
        NGColor c = NGPal_ground[i + 1];
        u8 r = NGColorGetRed(c), g = NGColorGetGreen(c), b = NGColorGetBlue(c);
        for (u8 level = 0; level < LEVELS; level++) {
            reds[i][level] = NG_RGB((r * level) >> 5, 0, 0);
            greens[i][level] = NG_RGB(0, (g * level) >> 5, 0);
            blues[i][level] = NG_RGB(0, 0, (b * level) >> 5);
        }
    }
    for (u8 i = 0; i < 64; i++) {
        u16 rest = (u16)(63 - i);
        falloff[i] = (u8)((rest * rest) >> 6);
    }
}

/* The lights as the pavement has them. It takes a few frames to get to all places, so nothing may
 * change faster than that: when the lamp fails, or one window of the train comes after the other,
 * one sees it on people */
typedef struct {
    s16 x, y;
    u8 r, g, b;
} GroundLight;

static GroundLight ground_lights[NG_DYNLIGHT_MAX];
static u8 ground_light_count;

static void collect_ground_lights(void) {
    GroundLight *out = ground_lights;
    for (u8 i = 0; i < NG_DYNLIGHT_MAX; i++) {
        const NGDynLight *l = &world_light.lights[i];
        if (!l->active)
            continue;
        out->x = l->x;
        out->y = l->y;
        out->r = l->r;
        out->g = l->g;
        out->b = l->b;
        if (i == LIGHT_LAMP) {
            out->r = LAMP_R - 6;
            out->g = LAMP_G - 5;
            out->b = LAMP_B - 2;
        } else if (i == LIGHT_HOUSES) {
            if (train_shines) {
                out->x = (s16)((view_left + view_right) >> 1);
                out->r = 13;
                out->g = 12;
                out->b = 8;
            } else { /* Colors are stronger when they are not bright */
                out->r >>= 1;
                out->g >>= 1;
                out->b >>= 1;
            }
        }
        out++;
    }
    ground_light_count = (u8)(out - ground_lights);
}

/* Returns whether it has changed */
static u8 light_zone(s16 x, s16 y, u8 zone) {
    u16 r = GROUND_R << 6, g = GROUND_G << 6, b = GROUND_B << 6;
    const GroundLight *l = ground_lights;
    for (u8 i = ground_light_count; i; i--, l++) {
        s16 dx = (s16)(l->x - x), dy = (s16)(l->y - y);
        if (dx < -255 || dx > 255 || dy < -255 || dy > 255)
            continue;
        u16 d = (u16)((NGMuls16(dx, dx) + NGMuls16(dy, dy)) >> 10);
        if (d > 63)
            continue;
        u8 rest = falloff[d];
        r = (u16)(r + rest * l->r);
        g = (u16)(g + rest * l->g);
        b = (u16)(b + rest * l->b);
    }
    r = (u16)NG_MIN(r >> 6, BRIGHTEST);
    g = (u16)NG_MIN(g >> 6, BRIGHTEST);
    b = (u16)NG_MIN(b >> 6, BRIGHTEST);
    u16 levels = (u16)((r << 10) | (g << 5) | b);
    if (levels == zone_levels[zone])
        return 0;
    NGColor *colors = NGPalQueueAlloc((u8)(ground_palettes + zone));
    if (!colors)
        return 1;
    zone_levels[zone] = levels;
    const NGColor *red = &reds[0][r], *green = &greens[0][g], *blue = &blues[0][b];
    *colors++ = NG_COLOR_REFERENCE;
    for (u8 i = 0; i < 15; i++) {
        *colors++ = (NGColor)(*red | *green | *blue);
        red += LEVELS;
        green += LEVELS;
        blue += LEVELS;
    }
    return 1;
}

static u8 light_place(s16 column, u8 row) {
    u8 zone = (u8)((u16)column % ZONES);
    return light_zone((s16)((column << 4) + 8), row ? LOWER_ROW_Y : UPPER_ROW_Y,
                      (u8)(row ? ZONES + zone : zone));
}

/* All places in the picture after each other, until the time for this frame is over */
static void light_ground(void) {
    static u8 next;
    static s16 lit_first, lit_last;
    s16 first = (s16)(view_left >> 4), last = (s16)(view_right >> 4);
    u8 visible = (u8)(last - first + 1);

    /* What comes into the picture has the colors of what left it at the other side */
    if (first < lit_first) {
        light_place(first, 0);
        light_place(first, 1);
    }
    if (last > lit_last) {
        light_place(last, 0);
        light_place(last, 1);
    }
    lit_first = first;
    lit_last = last;

    u8 looks = 10, changes = 6;
    if (WorldIsBusy()) {
        looks = 5;
        changes = 2;
    }
    while (looks--) {
        if (next >= visible * ZONE_ROWS)
            next = 0;
        u8 changed = light_place((s16)(first + (next >> 1)), next & 1);
        next++;
        if (changed && !--changes)
            break;
    }
}

/* Behind everybody there is always a shop, and its signs have a color. On the way from one to the
 * next this changes slowly */
typedef struct {
    s16 x;
    u8 r, g, b;
} Shop;

#define SHOPS 14

static const Shop shops[SHOPS] = {
    {-100, 10, 26, 14}, {40, 10, 26, 14},  {157, 28, 21, 8},   {239, 30, 8, 20},  {320, 6, 23, 30},
    {448, 9, 9, 14},    {549, 31, 7, 10},  {652, 30, 18, 8},   {747, 8, 15, 31},  {837, 26, 13, 7},
    {925, 31, 14, 7},   {1040, 28, 13, 5}, {1150, 16, 10, 26}, {2000, 6, 20, 26},
};

static void light_from_shops(void) {
    static u8 next = 1;
    s16 middle = (s16)((view_left + view_right) >> 1);
    s16 x = (s16)(middle - (view_left - (view_left >> 1))); /* At the houses */
    while (next < SHOPS - 1 && shops[next].x < x)
        next++;
    while (next > 1 && shops[next - 1].x > x)
        next--;
    const Shop *a = &shops[next - 1], *b = &shops[next];
    s16 t = (s16)((s16)((x - a->x) << 5) / (s16)(b->x - a->x));
    NGDynLightSetPoint(&world_light, LIGHT_HOUSES, middle, 170, 46,
                       (u8)(a->r + ((NGMuls16((s16)(b->r - a->r), t)) >> 5)),
                       (u8)(a->g + ((NGMuls16((s16)(b->g - a->g), t)) >> 5)),
                       (u8)(a->b + ((NGMuls16((s16)(b->b - a->b), t)) >> 5)), 220);
}

static void update_light(void) {
    /* The lamp has seen better days */
    const Spot *l = &lamps[lamp_now];
    u8 weak = (game.frame & 0x1C0) == 0x40 && (Random() & 3) == 0;
    NGDynLightSetPoint(&world_light, LIGHT_LAMP, (s16)(l->x + BULB_X), LAMP_Y - BULB_Y, 60,
                       weak ? 8 : LAMP_R, weak ? 6 : LAMP_G, weak ? 4 : LAMP_B, 240);

    /* A heavy blow is brighter than the fire */
    if (flash_frames) {
        flash_frames--;
        NGDynLightSetPoint(&world_light, LIGHT_FIRE, flash_x, flash_y, 50,
                           (u8)(flash_r * flash_frames >> 3), (u8)(flash_g * flash_frames >> 3),
                           (u8)(flash_b * flash_frames >> 3), 230);
    } else {
        s16 flicker =
            (s16)((NGSin((angle_t)(game.frame * 11)) + NGSin((angle_t)(game.frame * 29))) >> 14);
        NGDynLightSetPoint(&world_light, LIGHT_FIRE, barrels[barrel_now].x, BARREL_Y - 70, 44,
                           (u8)(28 + (flicker >> 1)), (u8)(15 + (flicker >> 1)), 4, 200);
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
            u8 bright = ((FIX_INT(train.x) & 63) < 40) ? 30 : 8;
            s16 x = (s16)(middle - 60 + (FIX_INT(train.x) & 127));
            NGDynLightSetPoint(&world_light, LIGHT_HOUSES, x, 130, 50, bright, (u8)(bright - 3),
                               (u8)(bright >> 1), 260);
        }
    }
    train_shines = passing;
    if (!passing)
        light_from_shops();
    collect_ground_lights();

    light_ground();
}

/* One after the other. Cars are fast, so they have every other turn */
void WorldLightThings(void) {
    static u8 turn, car;
    turn++;
    if (turn & 1) {
        car = !car;
        const Car *c = &cars[car];
        if (c->actor != NG_ACTOR_INVALID) {
            ShadeUpdate(&car_shade[c->kind], FIX_INT(c->x), 180, !c->lane);
            return;
        }
    }
    u8 i = (u8)((turn >> 1) % (FURNITURE + 1));
    if (i == FURNITURE) {
        ShadeUpdate(&barrel_shade, barrels[barrel_now].x, BARREL_Y - 30, 0);
    } else if (WorldIsNear(furniture[i].x)) {
        ShadeUpdate(&furniture_shade[furniture[i].kind], furniture[i].x, FURNITURE_Y - 40, 0);
    }
}

/* === All of it === */

static NGActorHandle create_far(const NGVisualAsset *asset, u8 z) {
    NGActorHandle a = NGActorCreate(asset);
    NGActorSetLayer(a, NG_GRAPHIC_LAYER_WORLD);
    NGActorAddToScene(a, FIX(-300), 0, z);
    return a;
}

static NGActorHandle create_small(const NGVisualAsset *asset) {
    NGActorHandle a = NGActorCreate(asset);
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
    NGCameraPlanScale(ZOOM_FAR);
    WorldSetLimits(0, STREET_LENGTH);
    WorldLookAt(160, 1);
    update_camera();
    create_layers();

    create_ground();
    NGDynLightWorldInit(&world_light, AMBIENT_R, AMBIENT_G, AMBIENT_B);

    create_spots();
    for (u8 i = 0; i < FURNITURE; i++) {
        const FurnitureKind *k = &kinds[furniture[i].kind];
        furniture_actor[i] =
            create_prop(k->asset, k->origin_x, k->origin_y, furniture[i].x, FURNITURE_Y);
    }
    for (u8 i = 0; i < FURNITURE_KINDS; i++)
        ShadeInit(&furniture_shade[i], kinds[i].material, kinds[i].palette, 0);
    ShadeInit(&barrel_shade, &barrel_material, NGPAL_BARREL, BARREL_SHINES);
    ShadeInit(&car_shade[CAR_CAB], &cab_material, NGPAL_CAB, CAB_SHINES);
    ShadeInit(&car_shade[CAR_SEDAN], &sedan_material, NGPAL_SEDAN, SEDAN_SHINES);
    ShadeInit(&car_shade[CAR_VAN], &van_material, NGPAL_VAN, VAN_SHINES);
    for (u8 i = 0; i < CARS; i++) {
        cars[i].actor = NG_ACTOR_INVALID;
        cars[i].lane = i;
        cars[i].wait = (u16)(30 + i * 70);
    }
    static const NGVisualAsset *const people[WALKERS] = {
        &NGVisualAsset_walker_a, &NGVisualAsset_walker_b, &NGVisualAsset_walker_c};
    for (u8 i = 0; i < WALKERS; i++) {
        Walker *w = &walkers[i];
        w->actor = create_far(people[i], (u8)(Z_WALKERS + i));
        NGActorSetAnchorPixels(w->actor, 24, 62);
        w->who = i;
        NGActorSetHFlip(w->actor, i & 1);
        w->x = FIX(60 + i * 150);
    }
    for (u8 i = 0; i < SIGNS; i++) {
        sign_actor[i] = create_far(&NGVisualAsset_neon, Z_NEON);
        NGActorSetFrame(sign_actor[i], i);
        sign_dark[i] = 0;
    }
    /* The one of the hotel is higher up, behind the train */
    NGActorSetLayer(sign_actor[0], NG_GRAPHIC_LAYER_BACKGROUND);
    NGActorSetZ(sign_actor[0], Z_HOTEL);
    for (u8 i = 0; i < BIRDS; i++) {
        birds[i].actor = create_small(&NGVisualAsset_birds);
        birds[i].phase = (u8)(i * 3);
    }
    for (u8 i = 0; i < SKY_BIRDS; i++) {
        NGActorHandle a = sky_birds[i].actor = create_small(&NGVisualAsset_birds);
        NGActorSetLayer(a, NG_GRAPHIC_LAYER_BACKGROUND);
        NGActorSetZ(a, Z_SKY_BIRDS);
        NGActorSetScreenSpace(a, 1);
        NGActorSetScale(a, 144, 144);
        NGActorSetHFlip(a, 1);
    }
    paper.actor = create_small(&NGVisualAsset_litter);
    rat.actor = create_small(&NGVisualAsset_litter);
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
    for (u8 zone = 0; zone < ZONES; zone++) {
        light_place(zone, 0);
        light_place(zone, 1);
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
