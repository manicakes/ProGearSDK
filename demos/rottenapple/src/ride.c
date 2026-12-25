/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* In the downtown train. What moves is outside: the tunnel, another train and a station run past
 * the windows, and their light moves through the car as beams of dynlight.h. As long as the tubes
 * shine one hardly sees it. Then they go out.
 *
 * We go to the right. So everything outside goes to the left, or it would look as if we turned
 * around. */

#include "decor.h"
#include "effects.h"
#include "loose.h"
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

enum { Z_TUNNEL, Z_OUTSIDE = 5, Z_CAR = 10, Z_FLOOR = 20 };
enum { LIGHT_TUBES, LIGHT_TUBES_END = 4 };

static NGParallaxHandle tunnel;

static fixed speed, wanted_speed; /* Of the train, in pixels per frame */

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

static const Look *const passengers[2] = {&look_walk_boy, &look_walk_coat};
static Passer passer;
static NGActorHandle rat;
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

static void make_jolt(void) {
    jolt = 40;
    NGCameraShake(1, 14);
}

/* It rocks slowly, and at each joint of the rails it hops twice, for the wheels at both ends */
#define JOINTS  FIX(700)
#define WHEELS  140
#define ONE_HOP 40
static fixed rail;

static void sway(void) {
    rail += speed;
    if (rail >= JOINTS)
        rail -= JOINTS;
    s16 at = FIX_INT(rail);
    u8 hops = at < ONE_HOP || (u16)(at - WHEELS) < ONE_HOP;
    NGCameraSetSway((s8)((NGSin(rocks) + FIX(0.5)) >> 16), (s8)-hops);
}

static void update_riders(void) {
    if (game.frame & 1)
        rocks++;
    if (jolt) {
        jolt--;
    } else if ((Random() & 255) == 0) {
        make_jolt();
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
}

/* It has the floor for itself when the light is off, and sits still while a lamp goes by */
static void update_rat(void) {
    if (!rat_runs)
        return;
    u8 seen = NGDynLightBeamAt(&world_light, FIX_INT(rat_x), RAT_Y) != 0;
    if (!seen)
        rat_x -= FIX(2.2);
    NGActorSetFrame(rat, seen ? RAT_SITS : RAT_RUNS + RatStep(FIX_INT(rat_x), 1));
    NGActorSetPos(rat, rat_x, FIX(RAT_Y));
    if (FIX_INT(rat_x) < view.left - 30) {
        rat_runs = 0;
        NGActorSetVisible(rat, 0);
    }
}

static void send_rat(void) {
    NGSfxPlayPan(NGSFX_SQUEAK, NG_PAN_RIGHT);
    rat_runs = 1;
    NGActorSetVisible(rat, 1);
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
    rat = LookCreate(&look_rats, -100, RAT_Y, 0, &light);
    NGActorSetHFlip(rat, 1);
    rat_runs = 0;
    PasserInit(&passer, passengers, 2, 247, 300);
    rocks = jolt = 0;
    rail = 0;
}

/* === Outside === */

#define TUNNEL 512 /* It repeats, with a lamp in the middle */
#define LAMP   256
/* Lou has 100 pixels, so 13 in a frame are about 30 miles per hour. What comes toward us goes as
 * fast, so it passes at twice that */
#define SPEED  FIX(13)
#define COMING FIX(26)
#define SLOW   FIX(8) /* Without power */

/* Something that passes by, in front of the wall of the tunnel */
static struct {
    NGParallaxHandle layer; /* Or NG_PARALLAX_INVALID */
    fixed x, speed;
    s16 length;
    u8 shines;
    const NGDynLightBeams *light;
} outside;
static fixed tunnel_x;

static void send_outside(const NGVisualAsset *asset, u8 times, s16 x, fixed its_speed,
                         const NGDynLightBeams *light) {
    if (outside.layer != NG_PARALLAX_INVALID)
        NGParallaxDestroy(outside.layer);
    outside.length = (s16)(asset->width_pixels * times);
    outside.x = FIX(x);
    outside.speed = its_speed;
    outside.light = light;
    outside.layer = NGParallaxCreate(asset, (u16)outside.length, 48, FIX_ONE, FIX_ONE);
    NGParallaxAddToScene(outside.layer, x, WINDOWS, Z_OUTSIDE);
}

static void update_outside(void) {
    tunnel_x -= speed;
    if (tunnel_x < FIX(-TUNNEL * 40))
        tunnel_x += FIX(TUNNEL * 40);
    NGParallaxSetOffset(tunnel, FIX_INT(tunnel_x), WINDOWS);
    if (outside.layer == NG_PARALLAX_INVALID)
        return;
    outside.x -= outside.speed;
    s16 x = FIX_INT(outside.x), end = (s16)(x + outside.length);
    NGParallaxSetOffset(outside.layer, x, WINDOWS);
    /* A line has room for 96 sprites, and who sits there needs most of them. So there is no wall
     * where something is in front of it */
    if (x > view.left)
        NGParallaxSetWindow(tunnel, 0, (s16)(x - view.left + 2));
    else
        NGParallaxSetWindow(tunnel, (s16)NG_MAX(end - view.left - 2, 0), SCREEN_WIDTH);
    if (end < view.left - 60) { /* Its light leans to the right */
        NGParallaxDestroy(outside.layer);
        outside.layer = NG_PARALLAX_INVALID;
        NGParallaxSetWindow(tunnel, 0, SCREEN_WIDTH);
    }
}

/* === Light === */

#define TUBES   7
#define TUBE(x) {x, TOP + 12, 60, 14, 15, 13, 230}
static const NGDynLamp tubes[TUBES] = {TUBE(10),  TUBE(120), TUBE(255), TUBE(391),
                                       TUBE(511), TUBE(633), TUBE(760)};
/* Without power a battery keeps two of them on a little */
static const u8 without_power[TUBES] = {0, 5, 0, 0, 0, 5, 0};
static u8 tube_bright[TUBES];
static BrokenTube broken;
#define BROKEN 4

/* What moves through the car */
#define BEAMS(distance, wide, slope, to, red, green, blue) \
    {.every = distance,                                    \
     .width = wide,                                        \
     .edge = 15,                                           \
     .lean = slope,                                        \
     .top = TOP,                                           \
     .bottom = to,                                         \
     .r = red,                                             \
     .g = green,                                           \
     .b = blue,                                            \
     .from_x = 60,                                         \
     .from_y = -30,                                        \
     .from_z = 40}
/* The lamps of the tunnel. As long as the tubes shine, the floor stays as it is: there one would
 * only see that something flickers */
static const NGDynLightBeams lamps_calm = BEAMS(TUNNEL, 90, 4, FLOOR, 8, 6, 4);
static const NGDynLightBeams lamps_faint = BEAMS(TUNNEL, 90, 4, 320, 8, 6, 4);
static const NGDynLightBeams lamps_bright = BEAMS(TUNNEL, 130, 4, 320, 18, 11, 3);
static const NGDynLightBeams *lamps;
/* One window after the other would flicker many times in a second, and everywhere. So what rushes
 * past has one long light */
static const NGDynLightBeams other_train = BEAMS(0, 10 * 448, 3, 320, 9, 8, 4);
static const NGDynLightBeams station = BEAMS(0, 6 * 352, 3, 320, 8, 9, 8);

static void set_lamps(const NGDynLightBeams *beams) {
    lamps = beams;
    if (!outside.shines)
        NGDynLightSetBeams(&world_light, lamps);
}

/* The light moves with what makes it. Returns 1 when something outside arrives */
static u8 move_beams(void) {
    s16 x = FIX_INT(outside.x);
    u8 shines = outside.layer != NG_PARALLAX_INVALID && x < view.right + 40;
    u8 changes = shines != outside.shines;
    if (changes) {
        outside.shines = shines;
        NGDynLightSetBeams(&world_light, shines ? outside.light : lamps);
    }
    NGDynLightMoveBeams(&world_light, shines ? x : (s16)(FIX_INT(tunnel_x) + LAMP - 45));
    return changes && shines;
}

enum { CALM, OTHER_TRAIN, TROUBLE, DARK, RETURN, STATION, PHASES };
static const u16 phase_frames[PHASES] = {420, 330, 190, 620, 190, 260};
static u8 phase;
static u16 frames; /* In this phase */
static u8 start[TUBES];

/* Not brighter than it has to be, so that one sees where the lamps are */
#define AMBIENT      11, 11, 12
#define AMBIENT_HALF 10, 10, 12
#define AMBIENT_DARK 8, 8, 13

static void set_phase(u8 new_phase) {
    phase = new_phase;
    frames = 0;
    switch (phase) {
        case OTHER_TRAIN:
            send_outside(&NGVisualAsset_alongside, 10, (s16)(view.right + 500), COMING,
                         &other_train);
            NGSfxPlayPriority(NGSFX_TRAIN_HORN, NG_PAN_RIGHT, NG_SFX_PRIORITY_HIGH);
            break;
        case TROUBLE:
            set_lamps(&lamps_faint);
            // fall through
        case RETURN: /* Each tube when it wants to */
            for (u8 i = 0; i < TUBES; i++)
                start[i] = (u8)RandomBetween(12, 150);
            break;
        case DARK:
            NGDynLightSetAmbient(&world_light, AMBIENT_DARK);
            set_lamps(&lamps_bright);
            wanted_speed = SLOW;
            break;
        case STATION:
            send_outside(&NGVisualAsset_passing, 6, (s16)(view.right + 100), SPEED, &station);
            NGSfxPlayPriority(NGSFX_TRAIN_HORN, NG_PAN_CENTER, NG_SFX_PRIORITY_HIGH);
            set_lamps(&lamps_calm);
            break;
        default:
            NGDynLightSetAmbient(&world_light, AMBIENT);
            set_lamps(&lamps_calm);
            break;
    }
}

/* One tube after the other stutters, and goes out or comes back */
static void switch_tubes(u8 on) {
    for (u8 i = 0; i < TUBES; i++) {
        u16 at = start[i];
        if (frames == at || frames == at + 9)
            tube_bright[i] = 9;
        else if (frames == at + 3 || frames == at + 13)
            tube_bright[i] = on ? without_power[i] : 4;
        else if (frames == at + 22)
            tube_bright[i] = on ? 16 : without_power[i];
        if (frames == at || frames == at + 22)
            NGSfxPlayPan(NGSFX_TINK, WorldPan(FIX(tubes[i].x)));
    }
    if (frames == 100)
        NGDynLightSetAmbient(&world_light, AMBIENT_HALF);
}

static void update_phase(void) {
    if (++frames >= phase_frames[phase])
        set_phase((u8)(phase + 1 == PHASES ? CALM : phase + 1));
    if (frames == 2) /* Like the ceiling: one sees a line of it above that when the train hops */
        NGPalSetBackdrop(phase == DARK ? NG_RGB(3, 3, 4) : NG_RGB(9, 9, 7));
    u8 arrives = move_beams();
    switch (phase) {
        case OTHER_TRAIN:
            if (arrives) { /* The air between the two trains hits us like a wall */
                NGSfxPlayPriority(NGSFX_TRAIN, NG_PAN_CENTER, NG_SFX_PRIORITY_HIGH);
                make_jolt();
            }
            break;
        case TROUBLE:
            switch_tubes(0);
            break;
        case DARK:
            if (frames == 90)
                send_rat();
            break;
        case RETURN:
            switch_tubes(1);
            if (frames == 60)
                wanted_speed = SPEED;
            break;
        case STATION: /* This is enough light that changes */
            break;
        default:
            tube_bright[BROKEN] = BrokenTubeUpdate(&broken, tube_bright[BROKEN]);
            break;
    }
    NGDynLightSetLamps(&world_light, LIGHT_TUBES, LIGHT_TUBES_END, tubes, tube_bright, TUBES,
                       (s16)((view.left + view.right) >> 1));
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

    NGDynLightWorldInit(&world_light, AMBIENT);
    NGLitCreatePicture(&world_light, floor_layer);
    NGLitCreatePicture(&world_light, car);
    create_riders();
    static const Loose loose[3] = {
        {LOOSE_CAN, {{470, 262}}}, {LOOSE_BOTTLE, {{250, 276}}}, {LOOSE_BLUE_CAN, {{610, 254}}}};
    LooseCreate(loose, 3, LENGTH, 0);
    for (u8 i = 0; i < TUBES; i++)
        tube_bright[i] = 16;
    broken.wait = 100;
    broken.tries = 0;

    /* It leaves the station */
    tunnel_x = 0;
    speed = FIX(3);
    wanted_speed = SPEED;
    outside.layer = NG_PARALLAX_INVALID;
    outside.shines = 0;
    send_outside(&NGVisualAsset_passing, 6, -600, speed, &station);
    set_phase(CALM);
    move_beams();
}

static void update(void) {
    fixed push = speed; /* What the train does is felt the other way around */
    if (speed < wanted_speed) {
        speed += FIX(0.05);
        if (phase == CALM)
            outside.speed = speed; /* The station that it leaves */
    } else if (speed > wanted_speed + FIX(0.05)) {
        speed -= FIX(0.05);
    }
    push = (push - speed) >> 2;
    update_phase();
    update_outside();
    update_riders();
    LooseUpdate(push + NGMuls16(lean_of(60), 500), NGMuls16(lean_of(20), 700), &passer);
    sway();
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
