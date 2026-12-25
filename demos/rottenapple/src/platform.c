/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* 50th Street, downtown side. Two layers get their light place by place: the wall across the
 * tracks, and the platform. The wall is further away and moves more slowly, so it has lights of
 * its own, which count from its left edge.
 *
 * Expresses do not stop here. They push the air of the tunnel before them, their windows throw
 * light on everybody, and sparks jump at the third rail. Then comes a local, and opens its doors. */

#include "decor.h"
#include "effects.h"
#include "hero.h"
#include "place.h"
#include "subway_data.h"
#include "world.h"

#define LENGTH 1200
#define TOP    73  /* The first line of the picture, in the scene */
#define EDGE   225 /* Here the platform begins. The wall and the trains end on the line above */
#define LANE   248 /* From here on one walks. Everybody who waits stands behind that */

#define WALL_Y  (EDGE - 160)
#define TRAIN_Y (EDGE - 144)
#define CAR     448 /* With the gap behind it */
#define CARS    8   /* Of an express */

/* In the background, from the back to the front */
enum {
    Z_WALL = 0,
    Z_WALKERS = 10,
    Z_RATS = 20,
    Z_TRAIN = 30,
    Z_DOORS = 40,
    Z_PAPERS = 45,
    Z_ARC = 50,
    Z_FLOOR = 60
};

/* Lights of the scene, and of the wall. World.c has the last one */
enum { LIGHT_TUBES, LIGHT_BEACON = 3, LIGHT_WELDER, LIGHT_SMALL, LIGHT_TRAIN };
enum { WALL_TUBES, WALL_WELDER = 3, WALL_TRAIN };

static NGDynLightWorld wall_light;
static NGParallaxHandle wall, floor_layer, train_layer;

/* The wall moves this much with the camera */
static inline s16 with_wall(s16 left) {
    return (s16)(left - (left >> 2));
}

/* Where something is that belongs to the wall */
static inline s16 at_wall(s16 x) {
    return (s16)(x + view.left - with_wall(view.left));
}

static void create_layers(void) {
    wall = NGParallaxCreate(&NGVisualAsset_station, 1024, 160, FIX(0.75), FIX_ONE);
    NGParallaxAddToScene(wall, 0, WALL_Y, Z_WALL);
    train_layer = NGParallaxCreate(&NGVisualAsset_subway, CARS * CAR, 144, FIX_ONE, FIX_ONE);
    NGParallaxAddToScene(train_layer, -8000, TRAIN_Y, Z_TRAIN);
    floor_layer =
        NGParallaxCreate(&NGVisualAsset_platform, NG_PARALLAX_WIDTH_INFINITE, 80, FIX_ONE, FIX_ONE);
    NGParallaxAddToScene(floor_layer, 0, EDGE, Z_FLOOR);
    NGPalSetBackdrop(NG_RGB(1, 1, 2));

    NGDynLightWorldInit(&world_light, 6, 6, 8);
    NGDynLightWorldInit(&wall_light, 4, 5, 6);
    NGLitCreatePicture(&world_light, floor_layer); /* It is closer, so it comes first */
    NGLitCreatePicture(&wall_light, wall);
}

/* === Fluorescent tubes. One of them is broken === */

#define TUBES  5
#define BROKEN 2
/* Greenish, as they are when they get old */
#define TUBE(x) {x, TOP + 60, 60, 20, 25, 19, 215}
static const NGDynLamp tubes[TUBES] = {TUBE(200), TUBE(450), TUBE(690), TUBE(930), TUBE(1160)};
static u8 tube_bright[TUBES];
static NGActorHandle tube_actor[TUBES];

/* Those across the tracks are in the picture, see FAR_TUBES in art/subway.py */
#define FAR_TUBES 6
#define FAR(x)    {x, TOP + 34, 40, 21, 25, 21, 165}
static const NGDynLamp far_tubes[FAR_TUBES] = {FAR(40),  FAR(216), FAR(392),
                                               FAR(568), FAR(744), FAR(920)};
static u8 far_bright[FAR_TUBES];

static BrokenTube near_broken, far_broken;

static void create_tubes(void) {
    for (u8 i = 0; i < TUBES; i++) {
        tube_actor[i] = PlainCreate(&NGVisualAsset_tube, 0, Z_EFFECT);
        NGActorSetPos(tube_actor[i], FIX(tubes[i].x), FIX(TOP + 29));
        tube_bright[i] = 16;
    }
    for (u8 i = 0; i < FAR_TUBES; i++)
        far_bright[i] = 16;
    near_broken.wait = 60;
    far_broken.wait = 200;
}

static void update_tubes(void) {
    u8 bright = BrokenTubeUpdate(&near_broken, tube_bright[BROKEN]);
    if (bright != tube_bright[BROKEN]) {
        tube_bright[BROKEN] = bright;
        NGActorSetPalette(tube_actor[BROKEN], bright > TUBE_OFF ? NGPAL_TUBE : NGPAL_TUBE_OFF);
        if (bright > TUBE_OFF && WorldIsNear(tubes[BROKEN].x))
            NGSfxPlayPriority(NGSFX_TICK, WorldPan(FIX(tubes[BROKEN].x)), NG_SFX_PRIORITY_LOW);
    }
    far_bright[1] = BrokenTubeUpdate(&far_broken, far_bright[1]);
    s16 middle = (s16)((view.left + view.right) >> 1);
    NGDynLightSetLamps(&world_light, LIGHT_TUBES, 3, tubes, tube_bright, TUBES, middle);
    NGDynLightSetLamps(&wall_light, WALL_TUBES, 3, far_tubes, far_bright, FAR_TUBES,
                       (s16)(with_wall(view.left) + 160));
}

/* === Across the tracks === */

#define FAR_WALKERS 3
#define FAR_Y       (WALL_Y + 111)

static struct {
    NGActorHandle actor;
    s16 x;
} far_walkers[FAR_WALKERS];
static s16 open_from, open_to; /* What a train does not hide of the other side, on the screen */

static void create_far_walkers(void) {
    static const NGVisualAsset *const people[FAR_WALKERS] = {
        &NGVisualAsset_walker_a, &NGVisualAsset_walker_b, &NGVisualAsset_walker_c};
    for (u8 i = 0; i < FAR_WALKERS; i++) {
        far_walkers[i].actor = PlainCreate(people[i], 0, (u8)(Z_WALKERS + i));
        NGActorSetLayer(far_walkers[i].actor, NG_GRAPHIC_LAYER_BACKGROUND);
        NGActorSetHFlip(far_walkers[i].actor, i & 1);
        far_walkers[i].x = (s16)(60 + i * 150);
    }
    open_from = 0;
    open_to = SCREEN_WIDTH;
}

static void update_far_walkers(void) {
    u8 turn = game.frame & 3;
    s16 left = with_wall(view.left);
    if (turn < FAR_WALKERS) {
        s16 x = (s16)(far_walkers[turn].x + ((turn & 1) ? -2 : 1));
        if (x < left - 40)
            x = (s16)(x + 440);
        else if (x > left + 400)
            x = (s16)(x - 440);
        far_walkers[turn].x = x;
        NGActorSetFrame(far_walkers[turn].actor, (u8)(((game.frame >> 3) + turn * 3) & 7));
    }
    for (u8 i = 0; i < FAR_WALKERS; i++) {
        s16 x = at_wall(far_walkers[i].x);
        s16 on_screen = (s16)(x - view.left);
        NGActorSetPos(far_walkers[i].actor, FIX(x), FIX(FAR_Y));
        NGActorSetVisible(far_walkers[i].actor,
                          on_screen > open_from - 24 && on_screen < open_to + 24);
    }
}

/* === Who is there === */

enum {
    BEGGAR,
    BASKET,
    OFFICE,
    SODA,
    SAX,
    BENCH,
    GRANDDAD,
    BARRICADE,
    SPOOL,
    TOOLBOX,
    LANTERN,
    WELDER,
    DRUMMER,
    GIRL,
    POLICE,
    READER,
    BAGS,
    PHONE,
    COLUMNS, /* And the others */
};
#define THINGS (COLUMNS + 5)

/* Nobody stands in front of the doors at 220 and at 1116, see STOP */
static const Decor things[THINGS] = {
    [BEGGAR] = {&look_beggar, 148, 238},
    [BASKET] = {&look_basket, 292, 236},
    [OFFICE] = {&look_office, 266, 240},
    [SODA] = {&look_soda, 366, 236},
    [SAX] = {&look_sax, 452, 238},
    [BENCH] = {&look_bench, 560, 239},
    [GRANDDAD] = {&look_granddad, 545, 240},
    [BARRICADE] = {&look_barricade, 654, 246},
    [SPOOL] = {&look_tools, 700, 238, 0, 1},
    [TOOLBOX] = {&look_tools, 742, 247, NGPAL_TOOLBOX, 0},
    [LANTERN] = {&look_lantern, 716, 247},
    [WELDER] = {&look_welder, 764, 238},
    [DRUMMER] = {&look_drummer, 880, 240},
    [GIRL] = {&look_girl, 942, 238},
    [POLICE] = {&look_police, 24, 240},
    [READER] = {&look_reader, 1051, 238},
    [BAGS] = {&look_bags, 1168, 241},
    [PHONE] = {&look_phone, 60, 236},
    {&look_column, 96, 233, NGPAL_COLUMNS, 0},
    {&look_column, 324, 233, NGPAL_COLUMNS + 1, 0},
    {&look_column, 610, 233, NGPAL_COLUMNS, 0},
    {&look_column, 826, 233, NGPAL_COLUMNS + 1, 0},
    {&look_column, 1040, 233, NGPAL_COLUMNS, 0},
};

/* === Work in progress: a beacon that turns, and somebody who welds === */

#define BEACON_X (654 - 5)
#define ARC_X    (764 + 30)
#define ARC_Y    (238 - 32)

static NGActorHandle arc_actor;
static struct {
    u8 frames, burns;
} arc;

static void update_beacon(void) {
    /* 64 frames for a turn. The mirror throws a beam to where it points: at us, or at the wall */
    angle_t a = (angle_t)(game.frame << 2);
    s16 toward = (s16)(NGCos(a) >> 12), aside = (s16)(NGSin(a) >> 12); /* -16 to 16 */
    if ((game.frame & 3) == 0) {
        u8 bright = (u8)(toward > 0 ? 7 + toward : 7);
        NGDynLightSetPoint(&world_light, LIGHT_BEACON, (s16)(BEACON_X + aside * 2), 196, 50,
                           (u8)(bright + (bright >> 2)), (u8)(bright >> 1), 0, 170);
    }
    if (toward >= -3) {
        if (wall_light.beams.width)
            NGDynLightSetBeams(&wall_light, NULL);
        return;
    }
    /* It moves over the wall, faster at its ends */
    static const NGDynLightBeams beam = {
        .width = 56, .edge = 15, .lean = 0, .top = TOP, .bottom = EDGE, .r = 22, .g = 11, .b = 0};
    if (!wall_light.beams.width)
        NGDynLightSetBeams(&wall_light, &beam);
    s16 x = (s16)(BEACON_X - view.left + with_wall(view.left) - (aside * 90) / toward - 28);
    NGDynLightMoveBeams(&wall_light, (s16)(x & ~3));
}

static void switch_arc(u8 burns) {
    arc.burns = burns;
    arc.frames = (u8)RandomBetween(30, 120);
    if (burns && WorldIsNear(ARC_X))
        NGSfxPlayPan(NGSFX_ARC_BUZZ, WorldPan(FIX(ARC_X)));
    if (!burns) {
        NGActorSetVisible(arc_actor, 0);
        NGDynLightSetEnabled(&world_light, LIGHT_WELDER, 0);
        NGDynLightSetEnabled(&wall_light, WALL_WELDER, 0);
    }
}

/* The sparks are actors, so that whoever walks past is in front of them */
#define SPARKS 8

typedef struct {
    NGActorHandle actor;
    fixed x, h, vx, vh;
    u8 life;
} Spark;

static NGPool sparks;

static void create_sparks(void) {
    static const NGPoolConfig config = {.arena = &ng_arena_state,
                                        .stride = sizeof(Spark),
                                        .capacity = SPARKS,
                                        .asset = &NGVisualAsset_sparks,
                                        .anchor = NG_ANCHOR_CENTER};
    NGPoolInit(&sparks, &config);
}

static void throw_spark(void) {
    Spark *s = NGPoolSpawn(&sparks);
    if (!s)
        return;
    s->x = FIX(ARC_X);
    s->h = FIX(240 - ARC_Y);
    s->vx = (s16)Random() * 4; /* Up to two pixels to each side, and up */
    s->vh = Random() * 2;
    s->life = (u8)RandomBetween(14, 34);
    NGActorSetZ(s->actor, (u8)(NGSceneGroundZ(240) + 3));
}

static void update_sparks(void) {
    NG_POOL_FOREACH(Spark, s, &sparks) {
        if (--s->life == 0) {
            NGPoolRetire(&sparks, s);
            continue;
        }
        s->x += s->vx;
        s->h += s->vh;
        s->vh -= FIX(0.15);
        if (s->h < 0) { /* They jump on the floor */
            s->h = 0;
            s->vh = -s->vh / 2;
        }
        NGActorSetFrame(s->actor, (u8)(BIT_HOT + (s->life < 5 ? 2 : s->life < 10)));
        NGActorSetPos(s->actor, s->x, FIX(240) - s->h);
    }
}

static void update_welder(void) {
    if (--arc.frames == 0)
        switch_arc(!arc.burns);
    if (!arc.burns || !WorldIsNear(ARC_X))
        return;
    u8 frame = Random() & 3;
    NGActorSetFrame(arc_actor, frame);
    NGActorSetVisible(arc_actor, frame != 0);
    if (arc.frames % 6)
        return;
    /* Its light changes less often: the floor needs two frames to follow */
    u8 bright = (Random() & 1) ? 26 : 16;
    NGDynLightSetPoint(&world_light, LIGHT_WELDER, ARC_X, ARC_Y, 26, (u8)(bright >> 1),
                       (u8)(bright - (bright >> 2)), (u8)(bright + 5), 170);
    NGDynLightSetPoint(&wall_light, WALL_WELDER, (s16)(ARC_X - view.left + with_wall(view.left)),
                       ARC_Y, 60, (u8)(bright >> 2), (u8)(bright >> 1), bright, 150);
    throw_spark();
    throw_spark();
}

/* === Wind: 0 to 16 === */

#define PAPERS 5
#define PIT    (EDGE + 26) /* Down there the platform hides them */

static u8 wind;
static struct {
    NGActorHandle actor;
    fixed x, h, vx, vh;
    u8 flies;
} papers[PAPERS];

static void create_papers(void) {
    for (u8 i = 0; i < PAPERS; i++) {
        papers[i].actor = PlainCreate(&NGVisualAsset_litter, 0, Z_PAPERS);
        papers[i].flies = 0;
        NGActorSetLayer(papers[i].actor, NG_GRAPHIC_LAYER_BACKGROUND);
        NGActorSetPalette(papers[i].actor, NGPAL_PAPER);
        NGActorSetVisible(papers[i].actor, 0);
    }
}

/* They lie between the rails, where one does not see them, until a train pushes the air through
 * the station. Then they fly over the tracks, and fall down there again */
static void update_papers(u8 most) {
    for (u8 i = 0; i < PAPERS; i++) {
        if (!papers[i].flies) {
            if (wind < 6 || i >= most || (Random() & 15))
                continue;
            papers[i].flies = 1;
            papers[i].x = FIX(RandomBetween((s16)(view.left - 40), (s16)(view.right - 60)));
            papers[i].h = 0;
            papers[i].vx = FIX(2) + ((fixed)(Random() & 127) << 9);
            papers[i].vh = FIX(2.1) + ((fixed)(Random() & 63) << 9);
            NGActorSetVisible(papers[i].actor, 1);
        }
        if (wind > 4) {
            papers[i].vx += FIX(0.03);
            if (papers[i].vh < FIX(-0.6) && papers[i].h < FIX(60 + i * 13))
                papers[i].vh = FIX(0.8) + ((fixed)(Random() & 63) << 9);
        } else {
            papers[i].vx -= papers[i].vx >> 5;
        }
        papers[i].vh -= FIX(0.045);
        if (papers[i].vh < FIX(-1.2))
            papers[i].vh = FIX(-1.2);
        papers[i].x += papers[i].vx;
        papers[i].h += papers[i].vh;
        if (papers[i].h <= 0) {
            papers[i].flies = 0;
            NGActorSetVisible(papers[i].actor, 0);
            continue;
        }
        if (FIX_INT(papers[i].x) > view.right + 30) /* The next one comes from the tunnel */
            papers[i].x = FIX(view.left - 30);
        NGActorSetPos(papers[i].actor, papers[i].x, FIX(PIT) - papers[i].h);
        NGActorSetFrame(papers[i].actor, (u8)(2 + ((game.frame >> 3) + i * 3) % 7));
    }
}

/* === Trains === */

#define DOOR      52 /* The middle of the first door of a car */
#define NEXT_DOOR 330
#define STOP      160 /* Its end when it stands. Then nobody blocks the doors in DOORWAYS */
#define EXPRESS   FIX(16)
#define DOORS     3 /* So many are in the picture at most */

enum { AWAY, COMES, PASSES, BRAKES, OPENS, STANDS, CLOSES, LEAVES };

static struct {
    u8 state;
    u8 local;
    u8 light; /* NO_LIGHT, WINDOWS, BLUR */
    u8 doors; /* 0 is closed, 4 is open */
    u8 spark;
    u16 heard; /* In this frame its sound began */
    s16 length;
    fixed x, speed;
    u16 wait;
} train;
static NGActorHandle door_actor[DOORS], spark_actor;

/* What falls out of its windows. When the train is slow they pass one by one. When it is fast that
 * would be a flicker, up to four times in a second and everywhere. So then they are a blur: one
 * long light that comes with its head and goes with its end. */
#define SHINES(distance, wide, soft, red, green, blue) \
    {.every = distance,                                \
     .width = wide,                                    \
     .edge = soft,                                     \
     .lean = 5,                                        \
     .top = 100,                                       \
     .bottom = 320,                                    \
     .r = red,                                         \
     .g = green,                                       \
     .b = blue,                                        \
     .from_x = -20,                                    \
     .from_y = -30,                                    \
     .from_z = 70}
enum { NO_LIGHT, WINDOWS, BLUR };
static const NGDynLightBeams windows = SHINES(CAR / 2, 128, 15, 14, 11, 6);
static const NGDynLightBeams blur[2] = {SHINES(0, CARS *CAR, 47, 9, 7, 4),
                                        SHINES(0, 3 * CAR, 47, 9, 7, 4)};

static void update_train_light(s16 x) {
    u8 light = train.speed > FIX(5) ? BLUR : WINDOWS;
    if (train.light != light) {
        train.light = light;
        NGDynLightSetBeams(&world_light, light == BLUR ? &blur[train.local] : &windows);
    }
    NGDynLightMoveBeams(&world_light, light == BLUR ? x : (s16)(x + 60));
}

static u8 is_rumbling(void) {
    return train.state == PASSES || (train.state == COMES && train.wait < 50);
}

static void send_train(u8 local) {
    train.state = COMES;
    train.local = local;
    train.wait = local ? 60 : 110;
    train.length = (s16)((local ? 3 : CARS) * CAR);
    NGSfxPlayPriority(NGSFX_WIND, NG_PAN_LEFT, NG_SFX_PRIORITY_HIGH);
}

/* What one hears of it while it moves */
static void train_sounds(void) {
    if (train.speed > FIX(5) && (u16)(game.frame - train.heard) > 150) {
        train.heard = (u16)game.frame;
        NGSfxPlayPriority(NGSFX_TRAIN, NG_PAN_CENTER, NG_SFX_PRIORITY_HIGH);
    }
}

/* Its doors, as far as they are in the picture */
static void place_doors(void) {
    s16 from = (s16)(FIX_INT(train.x) + DOOR);
    u8 used = 0;
    for (u8 car = 0; car < 3; car++) {
        for (u8 second = 0; second < 2; second++) {
            s16 x = (s16)(from + car * CAR + (second ? NEXT_DOOR : 0));
            if (used == DOORS || x < view.left - 50 || x > view.right + 50)
                continue;
            NGActorSetPos(door_actor[used], FIX(x), FIX(TRAIN_Y + 26));
            NGActorSetFrame(door_actor[used], train.doors);
            NGActorSetVisible(door_actor[used++], train.doors != 0);
        }
    }
    while (used < DOORS)
        NGActorSetVisible(door_actor[used++], 0);
}

/* Those where one gets in, from the end of the train. A bench and a barricade are in front of the
 * other two */
#define DOORWAYS 3
static const s16 doorways[DOORWAYS] = {DOOR, CAR + NEXT_DOOR + DOOR, 2 * CAR + DOOR};
static s16 entrance;

/* Does he want to go through an open door? */
static u8 finds_entrance(void) {
    if (train.state != STANDS || !hero.controlled || hero.f.state != ST_WALK ||
        FighterY(&hero.f) > LANE || HeroStick().y >= 0)
        return 0;
    s16 best = 80; /* Further away he does not mean the door */
    for (u8 i = 0; i < DOORWAYS; i++) {
        s16 x = (s16)(FIX_INT(train.x) + doorways[i]), far = Distance(FighterX(&hero.f), x);
        if (far < best) {
            best = far;
            entrance = x;
        }
    }
    return best < 80;
}

/* He finds the way alone: in front of everybody to the middle of the door, and then through it */
static void update_entrance(void) {
    if (!hero.is_led) {
        if (!finds_entrance())
            return;
        hero.is_led = 1;
    }
    train.wait = 30; /* The doors stay open for him */
    s16 x = FighterX(&hero.f);
    u8 is_there = Distance(x, entrance) < 2;
    hero.stick.x = (s8)(is_there ? 0 : x < entrance ? 1 : -1);
    hero.stick.y = (s8)(is_there ? -1 : 0);
    if (is_there)
        walk_top = EDGE - 6;
    if (FighterY(&hero.f) < EDGE)
        GameGoTo(PLACE_RIDE);
}

/* Now and then the third rail makes a spark. It takes the light of the small lamps for that */
static void update_spark(void) {
    if (train.spark) {
        train.spark--;
        NGActorSetFrame(spark_actor, train.spark & 3);
        NGActorSetVisible(spark_actor, train.spark != 0);
        return;
    }
    if (train.speed < FIX(5) || (Random() & 127))
        return;
    s16 x = RandomBetween((s16)(view.left + 20), (s16)(view.right - 20));
    train.spark = (u8)RandomBetween(4, 9);
    NGActorSetPos(spark_actor, FIX(x), FIX(EDGE - 4));
    NGActorSetVisible(spark_actor, 1);
    NGDynLightSetPoint(&world_light, LIGHT_SMALL, x, EDGE - 4, 40, 14, 22, 31, 150);
}

/* A train hides the wall and who is there. Without them there is room for more people in front of
 * it: the hardware shows 96 sprites on a line. A camera that shakes may move them by some pixels */
static void hide_wall(s16 tail, s16 head) {
    open_from = 0;
    open_to = SCREEN_WIDTH;
    if (tail > view.left)
        open_to = (s16)(tail - view.left + 6);
    else
        open_from = (s16)NG_MAX(head - view.left - 6, 0);
    NGParallaxSetWindow(wall, open_from, open_to);
}

static void update_train(void) {
    s16 head = (s16)(FIX_INT(train.x) + train.length);
    switch (train.state) {
        case AWAY:
            if (--train.wait == 0)
                send_train(!train.local);
            return;
        case COMES:
            if (!train.local && train.wait < 90 && wind < 16 && (game.frame & 3) == 0)
                wind++;
            if (train.wait == 50)
                NGCameraShake(1, 50);
            if (--train.wait == 0) {
                train.state = train.local ? BRAKES : PASSES;
                train.speed = train.local ? FIX(9) : EXPRESS;
                train.x = FIX(view.left - 60 - train.length);
                train.heard = (u16)(game.frame - 200);
                if (!train.local)
                    NGSfxPlayPriority(NGSFX_TRAIN_HORN, NG_PAN_LEFT, NG_SFX_PRIORITY_HIGH);
            }
            /* Its headlights shine out of the tunnel */
            u8 bright = (u8)(train.wait < 60 ? (60 - train.wait) >> 1 : 0);
            NGDynLightSetPoint(&world_light, LIGHT_TRAIN, (s16)(view.left - 60), 190, 60, bright,
                               bright, (u8)(bright - (bright >> 2)), 260);
            return;
        case PASSES:
            if ((game.frame & 31) == 0)
                NGCameraShake(2, 12);
            break;
        case BRAKES: {
            fixed rest = FIX(STOP) - train.x;
            fixed speed = NG_MIN(rest >> 5, FIX(9));
            if (speed < FIX(7) && train.speed >= FIX(7))
                NGSfxPlayPriority(NGSFX_BRAKES, NG_PAN_CENTER, NG_SFX_PRIORITY_HIGH);
            train.speed = speed;
            if (train.speed < FIX(0.2)) {
                train.speed = 0;
                train.state = OPENS;
                train.wait = 30;
            }
            break;
        }
        case OPENS:
        case CLOSES:
            if (train.wait) {
                if (--train.wait == 0)
                    NGSfxPlayPriority(NGSFX_DOORS, NG_PAN_CENTER, NG_SFX_PRIORITY_HIGH);
            } else if ((game.frame & 3) == 0) {
                train.doors = (u8)(train.state == OPENS ? train.doors + 1 : train.doors - 1);
                if (train.doors == 4) {
                    train.state = STANDS;
                    train.wait = 600;
                } else if (train.doors == 0) {
                    train.state = LEAVES;
                }
            }
            break;
        case STANDS:
            if (--train.wait == 0) {
                train.state = CLOSES;
                train.wait = 60; /* Time for whoever wants to get in */
                NGSfxPlayPriority(NGSFX_CHIME, NG_PAN_CENTER, NG_SFX_PRIORITY_HIGH);
            }
            break;
        default:
            if (train.speed < EXPRESS)
                train.speed += FIX(0.07);
            break;
    }
    train_sounds();
    train.x += train.speed;
    s16 x = FIX_INT(train.x);
    if (x > view.right + 60) {
        train.state = AWAY;
        train.wait = train.local ? 900 : 420;
        x = -8000;
        train.x = FIX(x);
        NGDynLightSetBeams(&world_light, NULL);
        train.light = NO_LIGHT;
    }
    head = (s16)(x + train.length);
    /* The layer has as many cars as an express. Those that a local does not have are out of sight:
     * behind it when it comes, and before it when it leaves */
    NGParallaxSetOffset(train_layer, head < view.right + CAR ? (s16)(head - CARS * CAR) : x,
                        TRAIN_Y);
    hide_wall(x, head);
    if (train.state != AWAY)
        update_train_light(x);
    /* White lights at its head, and red ones at its end */
    if (head < view.right + 200)
        NGDynLightSetPoint(&world_light, LIGHT_TRAIN, (s16)(head + 60), 190, 60, 31, 30, 24, 260);
    else if (x > view.left - 200)
        NGDynLightSetPoint(&world_light, LIGHT_TRAIN, (s16)(x - 30), 200, 50, 26, 2, 2, 170);
    else
        NGDynLightSetEnabled(&world_light, LIGHT_TRAIN, 0);
    if (train.local)
        place_doors();
}

static void update_wind(void) {
    if (train.state == PASSES)
        wind = 16;
    else if (train.state != COMES && wind && (game.frame & 15) == 0)
        wind--;
    static u8 blows;
    if (blows != (wind > 5)) {
        blows = !blows;
        NGActorSetAnim(DecorActor(READER), blows);
    }
    /* As long as the wall is there, a line has no room for more */
    update_papers(train.state == PASSES ? PAPERS : 2);
}

/* === On the way === */

#define WALKERS 2

static const Look *const commuters[4] = {&look_walk_suit, &look_walk_coat, &look_walk_boy,
                                         &look_walk_nurse};
static Passer walkers[WALKERS];

static void create_commuters(void) {
    for (u8 i = 0; i < WALKERS; i++)
        PasserInit(&walkers[i], commuters, 4, i ? 284 : 247, (u16)(20 + i * 200));
}

static void update_commuters(void) {
    for (u8 i = 0; i < WALKERS; i++) /* The other one is somebody else */
        PasserUpdate(&walkers[i], walkers[!i].who, 80, 400);
}

/* === Rats === */

static struct {
    NGActorHandle actor;
    fixed x, speed;
    u16 wait;
    u8 stands;
} rats[2];

static void create_rats(void) {
    for (u8 i = 0; i < 2; i++) {
        rats[i].actor = PlainCreate(&NGVisualAsset_rats, 0, Z_RATS);
        rats[i].wait = (u16)(100 + i * 260);
    }
    NGActorSetLayer(rats[0].actor, NG_GRAPHIC_LAYER_BACKGROUND);
    NGActorSetZ(rats[1].actor, NGSceneGroundZ(235));
}

/* One lives between the rails. The other one has found a slice of pizza */
static void update_rats(void) {
    for (u8 i = 0; i < 2; i++) {
        if (rats[i].wait) {
            if (--rats[i].wait || (is_rumbling() && !i))
                continue;
            u8 left = Random() & 1;
            rats[i].x = FIX(left ? view.right + 24 : view.left - 24);
            rats[i].speed = left ? FIX(-1.7) : FIX(1.7);
            rats[i].stands = 0;
            NGActorSetHFlip(rats[i].actor, left);
        }
        /* It stops, sits up and listens. When a train comes it is in a hurry */
        if (rats[i].stands) {
            rats[i].stands = is_rumbling() ? 0 : (u8)(rats[i].stands - 1);
        } else {
            rats[i].x += is_rumbling() ? rats[i].speed * 2 : rats[i].speed;
            if (!i && (Random() & 127) == 0)
                rats[i].stands = (u8)RandomBetween(30, 100);
        }
        s16 x = FIX_INT(rats[i].x);
        u8 runs = (u8)((i ? RAT_CARRIES : RAT_RUNS) + RatStep(x, rats[i].speed < 0));
        NGActorSetFrame(rats[i].actor, rats[i].stands ? RAT_SITS : runs);
        NGActorSetPos(rats[i].actor, rats[i].x, FIX(i ? 235 : EDGE - 3));
        if (x < view.left - 30 || x > view.right + 30)
            rats[i].wait = (u16)RandomBetween(200, 700);
    }
}

/* === All of it === */

static void init(void) {
    create_layers();
    create_tubes();
    DecorCreate(things, THINGS);
    NGActorSetZ(DecorActor(GRANDDAD), (u8)(NGSceneGroundZ(240) + 1));
    arc_actor = PlainCreate(&NGVisualAsset_arc, 1, (u8)(NGSceneGroundZ(240) + 2));
    NGActorSetPos(arc_actor, FIX(ARC_X), FIX(ARC_Y));
    NGActorSetVisible(arc_actor, 0);
    create_sparks();
    arc.burns = 0;
    arc.frames = 60;
    spark_actor = PlainCreate(&NGVisualAsset_arc, 1, Z_ARC);
    NGActorSetLayer(spark_actor, NG_GRAPHIC_LAYER_BACKGROUND);
    NGActorSetVisible(spark_actor, 0);
    for (u8 i = 0; i < DOORS; i++) {
        door_actor[i] = PlainCreate(&NGVisualAsset_doorway, 0, Z_DOORS);
        NGActorSetAnchorPixels(door_actor[i], 40, 0);
        NGActorSetLayer(door_actor[i], NG_GRAPHIC_LAYER_BACKGROUND);
        NGActorSetVisible(door_actor[i], 0);
    }
    NGLitHandle sign_light;
    NGActorSetZ(LookCreate(&look_sign, 1062, TOP + 45, 0, &sign_light), Z_EFFECT);
    create_papers();
    create_far_walkers();
    create_rats();
    create_commuters();
    wind = 0;
    train.state = AWAY;
    train.local = 1;
    train.light = NO_LIGHT;
    train.doors = train.spark = 0;
    train.speed = 0;
    train.wait = 420;
}

static void update(void) {
    update_train();
    update_spark();
    update_wind();
    update_tubes();
    /* A soda machine shines a little, and a lantern */
    static const NGDynLamp small[2] = {{366, 190, 50, 20, 18, 14, 110},
                                       {716, 236, 40, 24, 15, 5, 100}};
    if (!train.spark)
        NGDynLightSetLamps(&world_light, LIGHT_SMALL, 1, small, 0, 2,
                           (s16)((view.left + view.right) >> 1));
    update_beacon();
    if (train.state != PASSES)
        update_welder();
    else if (arc.burns) /* He waits until the express has passed */
        switch_arc(0);
    update_sparks();
    update_commuters();
    update_far_walkers();
    update_rats();
    DecorUpdate();
    update_entrance();
}

const Place place_platform = {
    .level = NGLEVEL_PLATFORM,
    .song = NGSONG_BUCKETS,
    .length = LENGTH,
    .walk_top = LANE,
    .init = init,
    .update = update,
    .is_rumbling = is_rumbling,
};
