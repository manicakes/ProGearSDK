/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* In the downtown train. What moves is outside: the tunnel, another train and a station run past
 * the windows, and their light moves through the car as beams of dynlight.h. As long as the tubes
 * shine one hardly sees it. Then they go out. */

#include "decor.h"
#include "effects.h"
#include "hero.h"
#include "place.h"
#include "subway_data.h"
#include "world.h"

#define LENGTH   768
#define TOP      73 /* The first line of the picture, in the scene */
#define FLOOR    (TOP + 160)
#define WINDOWS  (TOP + 48)
#define SEAT_Y   (TOP + 143) /* Feet of who sits */
#define BAR_Y    (TOP + 43)
#define STANDING (TOP + 159)

enum { Z_TUNNEL, Z_OUTSIDE = 5, Z_ARC = 8, Z_CAR = 10, Z_FLOOR = 20 };
enum { LIGHT_TUBES, LIGHT_TUBES_END = 4 };

static NGParallaxHandle tunnel;

/* === Who is there === */

enum { SLEEPER = 5 };

static const Decor riders[] = {
    {&look_granddad, 27, SEAT_Y, 0, 0},    {&look_shopper, 71, SEAT_Y, 0, 0},
    {&look_student, 181, SEAT_Y, 0, 0},    {&look_nun, 231, SEAT_Y, 0, 0},
    {&look_holder_a, 256, STANDING, 0, 0}, [SLEEPER] = {&look_sleeper, 281, SEAT_Y, 0, 0},
    {&look_kid, 330, SEAT_Y, 0, 0},        {&look_veteran, 384, STANDING, 0, 0},
    {&look_punk, 441, SEAT_Y, 0, 0},       {&look_clerk, 486, SEAT_Y, 0, 0},
    {&look_holder_b, 520, STANDING, 0, 0}, {&look_skater, 561, SEAT_Y, 0, 0},
    {&look_student, 694, SEAT_Y, 0, 0},    {&look_holder_c, 736, STANDING, 0, 0},
};
#define RIDERS ((u8)(sizeof(riders) / sizeof(riders[0])))

#define STRAPS 10
static const s16 strap_x[STRAPS] = {186, 212, 298, 322, 450, 474, 544, 572, 700, 724};
static NGActorHandle straps[STRAPS];
/* Two that hang next to each other have the same colors, and three pairs fit into the picture */
#define STRAP_COLORS 3
static NGLitHandle strap_light[STRAP_COLORS];

/* A can that rolls over the floor when the train rocks */
static struct {
    NGActorHandle actor;
    fixed y, speed;
} can;

static const Look *const passengers[2] = {&look_walk_boy, &look_walk_coat};
static Passer passer;
static NGActorHandle rat;
#define CAN_X 480
#define RAT_Y 262
static fixed rat_x;
static u8 rat_runs;

/* The train rocks from side to side, and whoever is in it a bit later. -2 to 2 */
static u8 rocks, jolt;

static s8 lean_of(u8 later) {
    s16 far = (s16)(NGSin((angle_t)(rocks - later)) >> 7); /* -512 to 512 */
    if (jolt)
        far = (s16)(far + (far >> 1));
    return (s8)((far + 128 + 2 * 256) / 256 - 2);
}

static void roll_can(void) {
    can.speed += NGMuls16(lean_of(20), 700);
    can.speed -= can.speed >> 6;
    can.y += can.speed;
    if (can.y < FIX(242) || can.y > FIX(286)) { /* A seat, or somebody who is not in the picture */
        can.y = can.y < FIX(242) ? FIX(242) : FIX(286);
        can.speed = -can.speed >> 1;
    }
    NGActorSetPos(can.actor, FIX(CAN_X) + (can.y >> 1), can.y);
    NGActorSetFrame(can.actor, (u8)((can.y >> 17) & 3));
}

static void update_riders(void) {
    if (game.frame & 1)
        rocks++;
    if (jolt) {
        jolt--;
    } else if ((Random() & 255) == 0) {
        jolt = 40;
        NGCameraShake(1, 14);
    }
    /* One in each frame */
    u8 i = (u8)(game.frame & 15);
    if (i < RIDERS) {
        s8 lean = lean_of((u8)(i << 2));
        u8 frame;
        if (NGMuls16(riders[i].look->asset->frame_count, 1) == 5 && i != SLEEPER)
            frame = (u8)(lean + 2);
        else
            frame = lean > 0 ? 2 : lean < 0 ? 0 : 1;
        /* His head sinks, until something shakes him */
        if (i == SLEEPER && !jolt && (game.frame & 0x180))
            frame = (game.frame & 0x100) ? 4 : 3;
        NGActorSetFrame(DecorActor(i), frame);
    }
    u8 swing = (u8)(lean_of(0) + 2);
    i = (u8)(game.frame % STRAPS);
    NGActorSetFrame(straps[i], swing);
    NGActorSetVisible(straps[i], WorldIsNear(strap_x[i]));
    if (WorldIsNear(strap_x[i]))
        NGLitSetPos(strap_light[(i >> 1) % STRAP_COLORS], strap_x[i & ~1], BAR_Y + 20);
    PasserUpdate(&passer, passer.who, 200, 700);
    roll_can();
}

/* It has the floor for itself when the light is off, and sits still while a lamp goes by */
static void update_rat(void) {
    if (!rat_runs)
        return;
    u8 seen = NGDynLightBeamAt(&world_light, FIX_INT(rat_x), RAT_Y) != 0;
    if (!seen)
        rat_x -= FIX(2.2);
    NGActorSetFrame(rat, seen);
    NGActorSetPos(rat, rat_x, FIX(RAT_Y - (!seen && (game.frame & 4))));
    if (FIX_INT(rat_x) < view.left - 30)
        rat_runs = 0;
}

static void send_rat(void) {
    NGSfxPlayPan(NGSFX_SQUEAK, NG_PAN_RIGHT);
    rat_runs = 1;
    rat_x = FIX(view.right + 24);
}

static void create_riders(void) {
    DecorCreate(riders, RIDERS);
    for (u8 i = 0; i < STRAPS; i++) {
        straps[i] = PlainCreate(&NGVisualAsset_strap, 0, (u8)(NGSceneGroundZ(STANDING) + 1));
        u8 pair = (u8)((i >> 1) % STRAP_COLORS);
        if (pair)
            NGActorSetPalette(straps[i], (u8)(NGPAL_STRAP_COLORS + pair - 1));
        NGActorSetAnchorPixels(straps[i], 16, 1);
        NGActorSetPos(straps[i], FIX(strap_x[i]), FIX(BAR_Y));
    }
    for (u8 i = 0; i < STRAP_COLORS; i++)
        strap_light[i] = NGLitCreate(&world_light, look_strap.material,
                                     (u8)(i ? NGPAL_STRAP_COLORS + i - 1 : NGPAL_STRAP));
    NGLitHandle light;
    can.actor = LookCreate(&look_soda_can, CAN_X, 250, 0, &light);
    NGActorSetDepthFromY(can.actor, 1);
    can.y = FIX(250);
    can.speed = 0;
    rat = LookCreate(&look_rats, -100, RAT_Y, 0, &light);
    NGActorSetHFlip(rat, 1);
    rat_runs = 0;
    PasserInit(&passer, passengers, 2, 247, 300);
    rocks = jolt = 0;
}

/* === Outside === */

#define TUNNEL 512 /* It repeats, with a lamp in the middle */
#define LAMP   256
#define SPEED  FIX(13)

/* Something that passes by, in front of the wall of the tunnel */
static struct {
    NGParallaxHandle layer; /* Or NG_PARALLAX_INVALID */
    fixed x, speed;
    s16 length;
} outside;
static fixed tunnel_x, speed;
static NGActorHandle arc_actor;
static u8 arc_frames;

static void send_outside(const NGVisualAsset *asset, u8 times, s16 x, fixed its_speed) {
    if (outside.layer != NG_PARALLAX_INVALID)
        NGParallaxDestroy(outside.layer);
    outside.length = (s16)(asset->width_pixels * times);
    outside.x = FIX(x);
    outside.speed = its_speed;
    outside.layer = NGParallaxCreate(asset, (u16)outside.length, 48, FIX_ONE, FIX_ONE);
    NGParallaxAddToScene(outside.layer, x, WINDOWS, Z_OUTSIDE);
}

static void update_outside(void) {
    tunnel_x -= speed;
    if (tunnel_x < FIX(-TUNNEL * 40))
        tunnel_x += FIX(TUNNEL * 40);
    NGParallaxSetOffset(tunnel, FIX_INT(tunnel_x), WINDOWS);
    /* A line has room for 96 sprites, and who sits there needs most of them. It is so dark
     * between a train and the wall that nobody misses the wall */
    u8 covered = 0;
    if (outside.layer != NG_PARALLAX_INVALID) {
        outside.x += outside.speed;
        s16 x = FIX_INT(outside.x), end = (s16)(x + outside.length);
        NGParallaxSetOffset(outside.layer, x, WINDOWS);
        covered = x < view.right && end > view.left;
        if ((outside.speed < 0 && end < -40) || (outside.speed > 0 && x > LENGTH + 40)) {
            NGParallaxDestroy(outside.layer);
            outside.layer = NG_PARALLAX_INVALID;
        }
    }
    NGParallaxSetVisible(tunnel, !covered);

    if (arc_frames && --arc_frames == 0)
        NGActorSetVisible(arc_actor, 0);
    else if (arc_frames)
        NGActorSetFrame(arc_actor, (arc_frames >> 1) & 3);
}

/* A spark at the third rail: for a moment everything is blue */
static void make_arc(void) {
    static const s16 window_x[4] = {24, 246, 505, 744};
    u8 i = Random() & 3;
    if (arc_frames || !WorldIsNear(window_x[i]))
        return;
    arc_frames = (u8)RandomBetween(7, 11);
    NGActorSetPos(arc_actor, FIX(window_x[i] + RandomBetween(-20, 20)), FIX(WINDOWS + 34));
    NGActorSetVisible(arc_actor, 1);
    NGSfxPlayPan(NGSFX_ARC_BUZZ, WorldPan(FIX(window_x[i])));
    WorldFlash(FIX(window_x[i]), FIX(WINDOWS + 60), 12, 21, 31);
}

/* === Light === */

#define TUBES   7
#define TUBE(x) {x, TOP + 12, 60, 13, 13, 13, 240}
static const NGDynLamp tubes[TUBES] = {TUBE(10),  TUBE(120), TUBE(255), TUBE(391),
                                       TUBE(511), TUBE(633), TUBE(760)};
static u8 tube_bright[TUBES];
static BrokenTube broken;
#define BROKEN 4

/* What moves through the car */
#define BEAMS(distance, wide, slope, red, green, blue) \
    {.every = distance,                                \
     .width = wide,                                    \
     .edge = 15,                                       \
     .lean = slope,                                    \
     .top = TOP,                                       \
     .bottom = 320,                                    \
     .r = red,                                         \
     .g = green,                                       \
     .b = blue,                                        \
     .from_x = 60,                                     \
     .from_y = -30,                                    \
     .from_z = 40}
static const NGDynLightBeams lamps_faint = BEAMS(TUNNEL, 90, 4, 8, 6, 4);
static const NGDynLightBeams lamps_bright = BEAMS(TUNNEL, 110, 4, 27, 16, 4);
static const NGDynLightBeams other_train = BEAMS(224, 100, 3, 8, 7, 4);
static const NGDynLightBeams station = BEAMS(176, 100, 4, 13, 14, 12);

enum { CALM, OTHER_TRAIN, TROUBLE, DARK, RETURN, STATION, PHASES };
static const u16 phase_frames[PHASES] = {420, 400, 150, 620, 190, 260};
static u8 phase;
static u16 frames; /* In this phase */
static u8 start[TUBES];

static void set_phase(u8 new_phase) {
    phase = new_phase;
    frames = 0;
    switch (phase) {
        case OTHER_TRAIN: /* It overtakes */
            send_outside(&NGVisualAsset_alongside, 3, -3 * 448 - 20, FIX(6));
            NGSfxPlayPriority(NGSFX_TRAIN, NG_PAN_LEFT, NG_SFX_PRIORITY_HIGH);
            NGDynLightSetBeams(&world_light, &other_train);
            break;
        case DARK:
            for (u8 i = 0; i < TUBES; i++)
                tube_bright[i] = 0;
            NGPalSetShadow(0);
            NGDynLightSetAmbient(&world_light, 3, 3, 6);
            NGDynLightSetBeams(&world_light, &lamps_bright);
            break;
        case RETURN: /* Each tube when it wants to */
            for (u8 i = 0; i < TUBES; i++)
                start[i] = (u8)RandomBetween(12, 150);
            break;
        case STATION:
            send_outside(&NGVisualAsset_passing, 6, LENGTH + 20, -SPEED);
            NGSfxPlayPriority(NGSFX_TRAIN_HORN, NG_PAN_CENTER, NG_SFX_PRIORITY_HIGH);
            NGDynLightSetBeams(&world_light, &station);
            break;
        default:
            NGDynLightSetAmbient(&world_light, 18, 18, 18);
            NGDynLightSetBeams(&world_light, &lamps_faint);
            break;
    }
}

static void update_phase(void) {
    if (++frames >= phase_frames[phase])
        set_phase((u8)(phase + 1 == PHASES ? CALM : phase + 1));
    switch (phase) {
        case TROUBLE: {
            /* The whole car flickers: the hardware can show all colors darker at once */
            u8 off = (Random() & 7) < 2 && frames > 20;
            if ((frames & 3) == 0)
                NGPalSetShadow(off);
            if ((Random() & 31) == 0)
                make_arc();
            break;
        }
        case DARK:
            if (frames == 90)
                send_rat();
            if ((Random() & 127) == 0)
                make_arc();
            break;
        case RETURN:
            for (u8 i = 0; i < TUBES; i++) {
                u16 at = start[i];
                if (frames == at || frames == at + 9)
                    tube_bright[i] = 9;
                else if (frames == at + 3 || frames == at + 11)
                    tube_bright[i] = 1;
                else if (frames == at + 22)
                    tube_bright[i] = 16;
                if (frames == at || frames == at + 22)
                    NGSfxPlayPan(NGSFX_TINK, WorldPan(FIX(tubes[i].x)));
            }
            if (frames == 60)
                NGDynLightSetAmbient(&world_light, 9, 9, 10);
            if (frames == 120) {
                NGDynLightSetAmbient(&world_light, 18, 18, 18);
                NGDynLightSetBeams(&world_light, &lamps_faint);
            }
            break;
        default:
            tube_bright[BROKEN] = BrokenTubeUpdate(&broken, tube_bright[BROKEN]);
            break;
    }
    NGDynLightSetLamps(&world_light, LIGHT_TUBES, LIGHT_TUBES_END, tubes, tube_bright, TUBES,
                       (s16)((view.left + view.right) >> 1));

    /* The beams move with what makes them */
    s16 x = (s16)(FIX_INT(tunnel_x) + LAMP - 45);
    if ((phase == OTHER_TRAIN || phase == STATION) && outside.layer != NG_PARALLAX_INVALID)
        x = FIX_INT(outside.x);
    NGDynLightMoveBeams(&world_light, x);
}

/* === All of it === */

static void init(void) {
    NGPalSetBackdrop(NG_COLOR_BLACK);
    tunnel =
        NGParallaxCreate(&NGVisualAsset_tunnel, NG_PARALLAX_WIDTH_INFINITE, 48, FIX_ONE, FIX_ONE);
    NGParallaxAddToScene(tunnel, 0, WINDOWS, Z_TUNNEL);
    NGParallaxHandle car = NGParallaxCreate(&NGVisualAsset_car, LENGTH, 160, FIX_ONE, FIX_ONE);
    NGParallaxAddToScene(car, 0, TOP, Z_CAR);
    NGParallaxHandle floor_layer =
        NGParallaxCreate(&NGVisualAsset_car_floor, LENGTH, 64, FIX_ONE, FIX_ONE);
    NGParallaxAddToScene(floor_layer, 0, FLOOR, Z_FLOOR);

    NGDynLightWorldInit(&world_light, 18, 18, 18);
    NGLitCreatePicture(&world_light, floor_layer);
    NGLitCreatePicture(&world_light, car);
    create_riders();
    arc_actor = PlainCreate(&NGVisualAsset_arc, 1, Z_ARC);
    NGActorSetLayer(arc_actor, NG_GRAPHIC_LAYER_BACKGROUND);
    NGActorSetVisible(arc_actor, 0);
    arc_frames = 0;
    for (u8 i = 0; i < TUBES; i++)
        tube_bright[i] = 16;
    broken.wait = 100;
    broken.tries = 0;

    /* It leaves the station */
    tunnel_x = 0;
    speed = FIX(3);
    outside.layer = NG_PARALLAX_INVALID;
    send_outside(&NGVisualAsset_passing, 6, -600, -speed);
    set_phase(CALM);
}

static void update(void) {
    if (speed < SPEED) {
        speed += FIX(0.05);
        outside.speed = -speed;
    }
    update_phase();
    update_outside();
    update_riders();
    update_rat();
    DecorUpdate();
}

const Place place_ride = {
    .level = NGLEVEL_RIDE,
    .song = NGSONG_DOWNTOWN,
    .length = LENGTH,
    .init = init,
    .update = update,
};
