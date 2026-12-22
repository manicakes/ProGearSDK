/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* What passes by. The sky is the backdrop, in another color every 8 lines. The sea is
 * one picture whose lines move at the speed of their distance. Lighting presets give
 * all other colors the time of day. */

#include "world.h"

/* === Sky === */

#define SKY_LINES 8
#define SKY_STEPS 15
#define SKY_STOPS 4

static const u8 stop_at[SKY_STOPS] = {0, 7, 11, 14};
static const u8 sky_stops[SKY_COUNT][SKY_STOPS][3] = {
    [SKY_SUNSET] = {{3, 3, 13}, {17, 7, 17}, {30, 15, 12}, {31, 25, 15}},
    [SKY_DUSK] = {{1, 1, 8}, {6, 3, 14}, {17, 7, 16}, {27, 13, 14}},
    [SKY_STORM] = {{1, 1, 3}, {2, 3, 7}, {4, 6, 11}, {8, 10, 15}},
    [SKY_DAWN] = {{6, 11, 21}, {14, 19, 27}, {27, 23, 25}, {31, 28, 21}},
};
static const NGColor deep_water[SKY_COUNT] = {
    [SKY_SUNSET] = NG_RGB(3, 2, 8),
    [SKY_DUSK] = NG_RGB(2, 2, 7),
    [SKY_STORM] = NG_RGB(1, 1, 4),
    [SKY_DAWN] = NG_RGB(4, 7, 14),
};
/* DAWN, DUSK, STORM are pre-baked. The sunset is how the pictures were drawn */
static const u8 light_of[SKY_COUNT] = {
    [SKY_DUSK] = NG_LIGHTING_PREBAKED_DUSK,
    [SKY_STORM] = NG_LIGHTING_PREBAKED_STORM,
    [SKY_DAWN] = NG_LIGHTING_PREBAKED_DAWN,
};

typedef struct {
    u8 r, g, b;
} Rgb;

static Rgb sky_from[SKY_STEPS], sky_to[SKY_STEPS];
static NGColor sky_now[SKY_STEPS];   /* What it is */
static NGColor sky_shown[SKY_STEPS]; /* What the raster effect shows. Lighting adjusts it */
static NGRasterHandle sky_effect;
static u8 sky, sky_step;
static u16 sky_frames, sky_length;
static NGLightingLayerHandle light;

static void fill_sky(Rgb *out, u8 which) {
    for (u8 s = 0; s < SKY_STOPS - 1; s++) {
        const u8 *a = sky_stops[which][s], *b = sky_stops[which][s + 1];
        u8 first = stop_at[s], count = (u8)(stop_at[s + 1] - first);
        for (u8 i = 0; i <= count; i++) {
            Rgb *c = &out[first + i];
            c->r = (u8)(a[0] + (b[0] - a[0]) * i / count);
            c->g = (u8)(a[1] + (b[1] - a[1]) * i / count);
            c->b = (u8)(a[2] + (b[2] - a[2]) * i / count);
        }
    }
}

static void mix_sky(u8 step, u8 amount) {
    const Rgb *a = &sky_from[step], *b = &sky_to[step];
    u8 r = (u8)(a->r + ((s16)(b->r - a->r) * amount >> 6));
    u8 g = (u8)(a->g + ((s16)(b->g - a->g) * amount >> 6));
    u8 blue = (u8)(a->b + ((s16)(b->b - a->b) * amount >> 6));
    sky_now[step] = NG_RGB(r, g, blue);
}

static void show_sky(void) {
    for (u8 i = 0; i < SKY_STEPS; i++)
        sky_shown[i] = sky_now[i];
    NGRasterChanged(sky_effect);
}

void WorldSetSky(u8 which, u16 frames) {
    if (which == sky && frames)
        return;
    for (u8 i = 0; i < SKY_STEPS; i++) {
        sky_from[i].r = NGColorGetRed(sky_now[i]);
        sky_from[i].g = NGColorGetGreen(sky_now[i]);
        sky_from[i].b = NGColorGetBlue(sky_now[i]);
    }
    fill_sky(sky_to, which);
    sky = which;
    sky_length = frames;
    sky_frames = frames;
    sky_step = 0;
    if (!frames) {
        for (u8 i = 0; i < SKY_STEPS; i++)
            mix_sky(i, 64);
        show_sky();
    }

    if (light != NG_LIGHTING_INVALID) {
        NGLightingPopPreset(light, (which == SKY_SUNSET) ? frames : 0);
        light = NG_LIGHTING_INVALID;
    }
    if (which != SKY_SUNSET)
        light = NGLightingPushPreset(light_of[which], frames);
    NGPalSetBackdrop(deep_water[which]);
}

u8 WorldGetSky(void) {
    return sky;
}

/* A few steps per frame, so that it costs little */
static void update_sky(void) {
    if (!sky_frames)
        return;
    sky_frames--;
    u8 amount = (u8)(64 - ((u32)sky_frames << 6) / sky_length);
    if (!sky_frames) {
        for (u8 i = 0; i < SKY_STEPS; i++)
            mix_sky(i, 64);
        show_sky();
        return;
    }
    for (u8 i = 0; i < 4; i++) {
        mix_sky(sky_step, amount);
        if (++sky_step == SKY_STEPS) {
            sky_step = 0;
            show_sky();
            return;
        }
    }
}

/* === Sea === */

#define SEA_LINES 4
#define SEA_STEPS 20

/* How far each line has moved. 7 bits of fraction: 512 pixels, the width of the
 * picture, are exactly 16 bits, and so it repeats by itself */
static u16 sea_moved[SEA_STEPS];
static s16 sea_offset[SEA_STEPS];
static NGRasterHandle sea_effect;
static s16 last_camera_x;

static void update_sea(void) {
    /* 0.8 pixels per frame at the horizon, 11 in front. Two of the camera's 8 there */
    s16 camera = (s16)(world_camera_x - last_camera_x);
    last_camera_x = world_camera_x;
    s16 speed = (s16)(100 + camera * 4);
    s16 more = (s16)(66 + camera * 2);
    u16 *moved = sea_moved;
    s16 *offset = sea_offset;
    for (u16 i = SEA_STEPS; i; i--) {
        *moved = (u16)(*moved - speed);
        *offset++ = (s16)(*moved++ >> 7);
        speed = (s16)(speed + more);
    }
    NGRasterChanged(sea_effect);
}

/* === Scenery === */

enum { SUN, MOON, CLOUD_FAR, CLOUD_NEAR, CITY_FAR, CITY, SEA, BEAM, LAYERS };

/* The upper edge on screen, how fast it goes by, how much it follows the camera */
typedef struct {
    const NGVisualAsset *asset;
    u16 width;
    s16 x, y;
    fixed speed, depth;
} Layer;

static const Layer layers[LAYERS] = {
    [SUN] = {&NGVisualAsset_sun, 80, 196, 34, 0, 0},
    [MOON] = {&NGVisualAsset_moon, 48, 60, 24, 0, 0},
    [CLOUD_FAR] = {&NGVisualAsset_cloud_far, NG_PARALLAX_WIDTH_INFINITE, 0, 64, FIX(-0.2),
                   FIX(0.02)},
    [CLOUD_NEAR] = {&NGVisualAsset_cloud_near, NG_PARALLAX_WIDTH_INFINITE, 0, -16, FIX(-0.5),
                    FIX(0.05)},
    [CITY_FAR] = {&NGVisualAsset_city_far, NG_PARALLAX_WIDTH_INFINITE, 0, HORIZON - 62, FIX(-0.7),
                  FIX(0.07)},
    [CITY] = {&NGVisualAsset_city, NG_PARALLAX_WIDTH_INFINITE, 0, HORIZON - 108, FIX(-1.6),
              FIX(0.15)},
    [SEA] = {&NGVisualAsset_sea, 512, 0, HORIZON, 0, 0},
    [BEAM] = {&NGVisualAsset_beam, NG_PARALLAX_WIDTH_INFINITE, 0, HORIZON + 80, FIX(-12), FIX(1)},
};
static NGParallaxHandle layer[LAYERS];

#define CITY_DEPTH 116 /* This far down, the horizon hides all of it */

static u8 open_sea;
static s16 city_sunk;
static s16 sun_y, sun_goal;

static void place_layer(u8 i, s16 down) {
    NGParallaxSetOffset(layer[i], layers[i].x, (s16)(layers[i].y + down));
    s16 above = (s16)(HORIZON - layers[i].y - down);
    NGParallaxSetVisible(layer[i], above > 0);
    /* What the sea hides needs no sprites. Many layers share these lines */
    if (above > 0 && layers[i].width == NG_PARALLAX_WIDTH_INFINITE) {
        u16 height = (u16)((above + 16 + 15) & ~15);
        if (height > layers[i].asset->height_pixels)
            height = layers[i].asset->height_pixels;
        NGParallaxSetHeight(layer[i], height);
    }
}

void WorldSetOpenSea(u8 on, u8 at_once) {
    open_sea = on;
    if (at_once) {
        city_sunk = on ? CITY_DEPTH : 0;
        place_layer(CITY, city_sunk);
        place_layer(CITY_FAR, (s16)(city_sunk >> 1));
    }
}

static void update_scenery(void) {
    if ((game.frame & 1) && city_sunk != (open_sea ? CITY_DEPTH : 0)) {
        city_sunk = (s16)(city_sunk + (open_sea ? 1 : -1));
        place_layer(CITY, city_sunk);
        place_layer(CITY_FAR, (s16)((city_sunk * 5) >> 3));
    }

    /* The sun goes down, the moon stands in the storm's place, and the sun returns */
    if ((game.frame & 7) == 0) {
        static const s16 goals[SKY_COUNT] = {8, 58, 96, -6};
        sun_goal = goals[sky];
        if (sun_y != sun_goal) {
            sun_y = (s16)(sun_y + (sun_y < sun_goal ? 1 : -1));
            place_layer(SUN, sun_y);
        }
        NGParallaxSetVisible(layer[MOON], sky == SKY_DUSK);
    }
}

/* === What stands next to the track === */

#define MAST_SPEED 21

static NGActorHandle mast;
static s16 mast_x;

static void update_mast(void) {
    mast_x = (s16)(mast_x - MAST_SPEED);
    /* The next one with the music, or without after a while */
    if (mast_x < -40 && ((game.beat.bar_edge && game.beat.drum_hit) || mast_x < -1400))
        mast_x = 340;
    u8 shown = mast_x >= -32;
    NGActorSetVisible(mast, shown);
    if (shown)
        NGActorSetPos(mast, FIX(mast_x), 0);
}

/* === Rain === */

#define RAIN_COLUMNS 8
#define RAIN_SPREAD  352
#define RAIN_SPEED   15

typedef struct {
    NGGraphic *graphic;
    s16 x;
    u8 y;
} RainColumn;

static RainColumn rain[RAIN_COLUMNS];
static u8 raining;

static void create_rain(void) {
    NGGraphicConfig config = {
        .width = 16,
        .height = 288,
        .tile_mode = NG_GRAPHIC_TILE_REPEAT,
        .layer = NG_GRAPHIC_LAYER_FOREGROUND,
        .z_order = 200,
    };
    for (u8 i = 0; i < RAIN_COLUMNS; i++) {
        RainColumn *r = &rain[i];
        r->graphic = NGGraphicCreate(&config);
        NGGraphicSetSource(r->graphic, &NGVisualAsset_rain, NGPAL_RAIN);
        NGGraphicSetSourceOffset(r->graphic, (s16)((i & 3) * 16), 0);
        NGGraphicSetVisible(r->graphic, 0);
        r->x = (s16)(i * (RAIN_SPREAD / RAIN_COLUMNS));
        r->y = (u8)Random();
    }
}

void WorldSetRain(u8 on) {
    raining = on;
    for (u8 i = 0; i < RAIN_COLUMNS; i++)
        NGGraphicSetVisible(rain[i].graphic, on);
}

static void update_rain(void) {
    if (!raining)
        return;
    /* Half of them in each frame, twice as far: nobody can tell */
    for (u8 i = game.frame & 1; i < RAIN_COLUMNS; i += 2) {
        RainColumn *r = &rain[i];
        /* The streaks in the picture move half as far to the left as down */
        r->y = (u8)(r->y + 2 * RAIN_SPEED);
        r->x = (s16)(r->x - RAIN_SPEED - 8);
        if (r->x < -16)
            r->x = (s16)(r->x + RAIN_SPREAD);
        NGGraphicSetPosition(r->graphic, r->x, (s16)((r->y & 63) - 64));
    }
}

/* === Lightning === */

static NGActorHandle bolt;
static u8 bolt_frames;

void WorldFlash(s8 r, s8 g, s8 b, u16 frames) {
    NGLightingFlash(r, g, b, frames);
}

void WorldLightning(s16 x) {
    NGActorSetFrame(bolt, Random() & 1);
    NGActorSetHFlip(bolt, (Random() >> 1) & 1);
    NGActorSetPos(bolt, FIX(x), FIX(-6));
    NGActorSetVisible(bolt, 1);
    bolt_frames = 14;
    WorldFlash(10, 11, 16, 6);
    NGSfxPlayPriority(NGSFX_THUNDER, NG_PAN_CENTER, NG_SFX_PRIORITY_LOW);
}

static void update_lightning(void) {
    if (bolt_frames) {
        bolt_frames--;
        NGActorSetVisible(bolt, bolt_frames > 8 || (bolt_frames & 2));
        if (!bolt_frames)
            NGActorSetVisible(bolt, 0);
    }
}

/* === Camera === */

s16 world_camera_x, world_camera_y;
u16 world_scale;
static fixed look_x, camera_x;

void WorldSetZoom(u16 scale) {
    NGCameraSetTargetScale(scale);
}

void WorldShake(u8 pixels, u8 frames) {
    NGCameraShake(pixels, frames);
}

void WorldLookAt(fixed x, u8 at_once) {
    look_x = x;
    if (at_once)
        camera_x = x;
}

static void update_camera(void) {
    world_scale = NGCameraGetScale();
    u16 width = NGCameraGetVisibleWidth(), height = NGCameraGetVisibleHeight();
    camera_x += (look_x - camera_x) >> 4;
    s16 left = (s16)(FIX_INT(camera_x) - (width >> 1));
    if (left < 0)
        left = 0;
    if (left > TRAIN_LENGTH - width)
        left = (s16)(TRAIN_LENGTH - width);
    world_camera_x = left;
    world_camera_y = (s16)(VIEW_BOTTOM - height);
    NGCameraSetPos((fixed)left << 16, (fixed)world_camera_y << 16);
}

s16 WorldLeft(void) {
    return world_camera_x;
}

s16 WorldRight(void) {
    return (s16)(world_camera_x + (s16)NGCameraGetVisibleWidth());
}

s16 WorldTop(void) {
    return world_camera_y;
}

/* === The neon signs of the city blink with the music === */

static void update_neon(void) {
    if (game.beat.beat_edge && !open_sea) {
        u8 swap = (u8)((game.frame >> 4) & 1);
        NGPalQueueColor(NGPAL_CITY, 11, swap ? NG_RGB(31, 7, 15) : NG_RGB(9, 29, 27));
        NGPalQueueColor(NGPAL_CITY, 12, swap ? NG_RGB(9, 29, 27) : NG_RGB(31, 7, 15));
    }
}

/* === All of it === */

NGTilemapHandle world_solid;

void WorldInit(void) {
    look_x = camera_x = FIX(160);
    NGCameraSetScale(NG_CAM_SCALE_100);
    update_camera();
    last_camera_x = world_camera_x;

    for (u8 i = 0; i < LAYERS; i++) {
        const Layer *l = &layers[i];
        layer[i] = NGParallaxCreate(l->asset, l->width, l->asset->height_pixels, l->depth, FIX(0));
        NGParallaxAddToScene(layer[i], l->x, l->y, i);
        NGParallaxSetAutoScroll(layer[i], l->speed, 0);
        NGParallaxSetZoomScale(layer[i], 0);
        NGParallaxSetShakeScale(layer[i], (i >= SEA) ? FIX(0.5) : 0);
    }
    NGParallaxSetVisible(layer[MOON], 0);
    sun_y = 0;
    open_sea = 0;
    city_sunk = 0;

    NGTilemapHandle train = NGTilemapCreate(&NGTilemapAsset_train);
    NGTilemapAddToScene(train, 0, FIX(ROOF_Y - 8), Z_TRAIN);
    world_solid = NGTilemapCreate(&NGTilemapAsset_train_solid);
    /* The roof is in the middle of a tile in the picture, but at the edge of one here */
    NGTilemapAddToScene(world_solid, 0, FIX(ROOF_Y - 64), 0);
    NGTilemapSetVisible(world_solid, 0);

    static const s16 container_x[3] = {416, 512, 832};
    for (u8 i = 0; i < 3; i++) {
        NGActorHandle a = NGActorCreate(&NGVisualAsset_containers);
        NGActorSetFrame(a, i);
        NGActorSetLayer(a, NG_GRAPHIC_LAYER_WORLD);
        NGActorAddToScene(a, FIX(container_x[i] - 16), FIX(ROOF_Y - 72), Z_CONTAINERS);
    }

    mast = NGActorCreate(&NGVisualAsset_mast);
    NGActorSetLayer(mast, NG_GRAPHIC_LAYER_FOREGROUND);
    NGActorSetScreenSpace(mast, 1);
    NGActorAddToScene(mast, FIX(-40), 0, 10);
    NGActorSetVisible(mast, 0);
    mast_x = -40;

    bolt = NGActorCreate(&NGVisualAsset_bolt);
    NGActorSetLayer(bolt, NG_GRAPHIC_LAYER_BACKGROUND);
    NGActorSetScreenSpace(bolt, 1);
    NGActorAddToScene(bolt, 0, 0, CLOUD_FAR);
    NGActorSetVisible(bolt, 0);
    bolt_frames = 0;

    create_rain();
    raining = 0;

    light = NG_LIGHTING_INVALID;
    static const u8 bright[] = {NGPAL_FIRE, NGPAL_LETTERS, NGPAL_TITLE, NGPAL_RAIN,
                                NGPAL_BOLT, NGPAL_MOON,    NGPAL_BOSS};
    for (u8 i = 0; i < sizeof(bright); i++)
        NGLightingExcludePalette(bright[i]);

    NGRasterInit(&ng_arena_state, 160);
    sky_effect = NGRasterAddBackdrop(0, SKY_LINES, sky_shown, SKY_STEPS);
    NGRasterSetLit(sky_effect, 1);
    sea_effect = NGRasterAddShift(NGParallaxGetGraphic(layer[SEA]), HORIZON, SEA_LINES, sea_offset,
                                  SEA_STEPS);
    sky = SKY_COUNT;
    WorldSetSky(SKY_SUNSET, 0);
}

void WorldUpdate(void) {
    update_camera();
    update_sky();
    update_scenery();
    update_mast();
    update_rain();
    update_lightning();
    update_neon();
    update_sea();
}
