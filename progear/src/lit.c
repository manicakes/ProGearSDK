/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/*
 * What can not wait is done before the engine works out the picture: something new, the end of
 * a flash, and the part of a surface that comes into view. All the rest comes last in a frame,
 * when it is known how much time is left until the VBlank, and how much of the VBlank itself
 * the sprites need.
 *
 * Two kinds of work share this time: things, which are expensive, and zones of surfaces, which
 * are cheap and many. A surface is a floor made of tiles or a picture with bands. Each kind goes
 * around in a circle and stops where the time is over. What did not fit keeps its place at the
 * front. A kind that got nothing in a frame saves a little time instead, its credit, and when
 * that is enough it has its turn, even if the frame comes late because of it.
 *
 * The light of a surface may change in every frame, so it is never done with it. It gives its
 * place to the next one as soon as it got something. And nothing may pass what waits at the
 * front, even if it is cheaper and would still fit: it would spend the credit in every frame, and
 * what waits would keep its old light for good.
 */

#include <lit.h>
#include <camera.h>
#include <engine.h>
#include <lighting.h>
#include <parallax.h>
#include <ng_palette.h>
#include <ng_vramq.h>
#include "sdk_internal.h"

/* Lines that stay free, because the time that something takes is a guess */
#define SPARE_MARGIN 14
/* It takes some lines to find out that there is no time. So with less than this do not even
 * begin, but only so many frames after each other */
#define SPARE_MIN  8
#define SKIPS_MOST 3
/* Things that are looked at in a frame, if none of them needs light: with time, and without */
#define LOOKS     8
#define LOOKS_MIN 2
/* Light is there before something comes into the picture */
#define NEAR_PIXELS 64
/* Lines for something that was never lit */
#define FIRST_COST 40
/* Nobody saves more than this, which is enough for the most expensive thing */
#define CREDIT_MAX 96
/* Zones of a surface between two looks at the clock, and how often that is before others have
 * their turn */
#define SLICE  4
#define SLICES 2
/* So many palettes find room in every VBlank, however much sprites need, and one more for each
 * band of a picture, because a new column of it can not wait */
#define PALETTES_KEPT 4
/* Frames without time until a part of the light after a switch is worked out anyway */
#define PREPARE_WAITS 4
/* Copies of a palette for the other bank in a VBlank, at most, and what they take there */
#define COPIES_MOST 12
#define COPY_COST   (3 * NG_PALETTE_VBLANK_COST)

/* Why something gets no light */
#define PAUSED   1
#define NO_PLACE 2

#define NO_LEVEL      0xFFFF
#define NO_STEP       0xFF
#define FIRST_SURFACE 0x40 /* Index in handles */

/* What a thing is made of. Many cans are made of the same tin */
typedef struct {
    const NGDynLightMaterial *source;
    u8 users;
    u8 glow;
    NGDynLightPrepped prepped;
} Material;

typedef struct {
    u8 active, gen;
    u8 paused; /* PAUSED, NO_PLACE */
    u8 urgent;
    u8 palette;
    u8 rounds;   /* In which it has no turn, as a mask */
    u8 flip;     /* Its own */
    u8 flash;    /* Frames */
    u8 cost;     /* Lines */
    u8 is_ready; /* For a switch */
    NGActorHandle actor;
    s16 x, y; /* From the actor, if there is one */
    Material *material;
    const NGDynLightWorld *world;
    /* What the palette was made for */
    u8 is_lit, lit_flip;
    u8 lit_beam;
    u16 lit_version;
    u32 lit_mark;
    s16 lit_x, lit_y;
    NGColor colors[NG_PAL_SIZE]; /* To have them again after a flash */
} Thing;

/* A floor has two rows of zones at most, and all its zones have the same colors. A picture has
 * a row for each band, and its own colors in every place. */
typedef struct {
    u8 active, gen;
    u8 paused;
    u8 brightest;
    u8 cost; /* Lines for a slice */
    NGTilemapHandle tilemap;
    NGParallaxHandle layer;        /* Of a picture */
    const NGPictureZones *picture; /* NULL for a floor */
    u16 picture_columns;
    const NGDynLightWorld *world;
    u8 colors[NG_PICTURE_PLACE]; /* Of a floor */
    s16 y[NG_PICTURE_BANDS];
    u16 version, beams_version; /* Of the lights, when this last began to go around */
    u32 mark;
    u8 next, row; /* Zone, counted from the left of the screen */
    u8 left;      /* So many columns until it has gone around */
    u8 half;      /* The upper rows of these are too old to count */
    NGTilemapZones zones;
    u8 shown;
    u8 rows, columns, first_slot; /* On the screen */
    s16 first, last;
    u8 base_pal, count;
    /* What the palettes were made for: the light without beams, and the step of the beams */
    u16 levels[NG_PICTURE_BANDS][NG_TILEMAP_MAX_ZONES];
    u8 steps[NG_PICTURE_BANDS][NG_TILEMAP_MAX_ZONES];
    u16 beams[5]; /* The light of each step */
    u16 beams_look;
    u8 beam_row, beam_rows; /* The next one to look at, and how many are left */
    u8 beam_zone;           /* Where it goes on in this row, counted from the left of the screen */
    u8 beam_cost;           /* Lines to look at a row, and to light one zone */
    /* For a switch: zones with all their rows, and those that get them now */
    s16 ready_first, ready_last;
    s16 part;
    u8 part_size, part_row;
} Surface;

static Material materials[NG_LIT_MATERIALS];
static Thing things[NG_LIT_MAX];
static Surface surfaces[NG_LIT_SURFACES];

static struct {
    u8 used;         /* Things up to the last active one */
    u8 surfaces;     /* So many are active */
    u8 next;         /* The thing whose turn it is */
    u8 surface_turn; /* The same for surfaces, each of which has two: beams, and other light */
    u8 round;        /* Counts how often everybody had a turn */
    u8 flashing;     /* There are some */
    u8 urgent;
    u8 odd; /* Every other frame */
    u8 least, most;
    u8 thing_credit, surface_credit;
    u8 thing_waits, surface_waits; /* It got nothing in the last frame */
    u8 skips;                      /* Frames without time since the last one with */
    u8 borrowed;                   /* This frame has used a credit */
    u8 dearest;                    /* The highest cost of a thing lately */
    u8 kept;                       /* Palettes that find room in every VBlank */
    u8 room;                       /* For palettes in the next VBlank */
    u16 clock;
    u16 lines, last_lines;
    u16 deadline; /* What g.lines may be before the picture jerks */
} g = {.least = 16, .most = 160, .kept = PALETTES_KEPT};

/* Each change of a light changes the version of its world, but most of them are too far away
 * to matter for most things. So this has the area of each light, and how many versions ago it
 * last changed.
 *
 * The mark of a place says which lights reach it, a bit for each, and when the last one of
 * these changed. As long as it is the same, so is the light there. */
#define WORLDS 4
typedef struct {
    s16 left, right, top, bottom;
    u16 bit;
    u16 age;
} Reach;
static struct {
    const NGDynLightWorld *world;
    u16 version;
    u16 bits, age; /* Of what reaches everything */
    u8 count;
    Reach lights[NG_DYNLIGHT_MAX];
} reach[WORLDS];

/* The light after a switch, or no worlds */
static struct {
    NGDynLightWorld *world;
    const NGDynLightWorld *next;
    u16 beams[5];
    u8 begins; /* As soon as the bank of the last switch is free */
    u8 waits;  /* Frames without time for it */
} change;

/* What the camera shows, and a little more */
static NGSceneArea view;

static void light_first(void);
static void light_rest(void);
static void clear(void);

static void link_engine(void) {
    _ng_lit_first = light_first;
    _ng_lit_rest = light_rest;
    _ng_lit_clear = clear;
    _ng_lit_active = 1;
}

static Thing *resolve(NGLitHandle handle) {
    u8 i = NGHandleIndex(handle);
    if (i >= NG_LIT_MAX || !things[i].active || things[i].gen != NGHandleGen(handle))
        return NULL;
    return &things[i];
}

static Surface *resolve_surface(NGLitHandle handle) {
    u8 i = (u8)(NGHandleIndex(handle) - FIRST_SURFACE);
    if (i >= NG_LIT_SURFACES || !surfaces[i].active || surfaces[i].gen != NGHandleGen(handle))
        return NULL;
    return &surfaces[i];
}

/* === Materials === */

static Material *take_material(const NGDynLightMaterial *source, u8 glow) {
    u8 colors = (u8)NG_MIN(source->bucket_count, NG_DYNLIGHT_BUCKETS);
    if (glow > colors)
        glow = colors;
    Material *m = NULL;
    for (u8 i = 0; i < NG_LIT_MATERIALS; i++) {
        if (!materials[i].users) {
            if (!m)
                m = &materials[i];
        } else if (materials[i].source == source && materials[i].glow == glow) {
            m = &materials[i];
            break;
        }
    }
    if (!m) {
        NG_LOG("no light: there are %d different materials already", NG_LIT_MATERIALS);
        return NULL;
    }
    m->users++;
    m->source = source;
    m->glow = glow;
    /* Also if somebody has it already: one in RAM may have changed */
    NGDynLightPrepMaterial(source, &m->prepped);
    m->prepped.bucket_count = (u8)(colors - glow);
    return m;
}

/* The new one first, so that the thing never has none */
static u8 change_material(Thing *t, const NGDynLightMaterial *source, u8 glow) {
    Material *m = take_material(source, glow);
    if (!m)
        return 0;
    if (t->material)
        t->material->users--;
    t->material = m;
    return 1;
}

static void forget_levels(Surface *f) {
    for (u8 row = 0; row < NG_PICTURE_BANDS; row++) {
        for (u8 i = 0; i < NG_TILEMAP_MAX_ZONES; i++)
            f->levels[row][i] = NO_LEVEL;
    }
    f->first = 0; /* All of it will come into the picture */
    f->last = -1;
}

/* === Which lights matter === */

static void find_reach(u8 i, const NGDynLightWorld *world) {
    u16 bits = 0, bit = 1;
    u16 version = world->version;
    u16 age = (u16)(version - world->amb_version);
    Reach *out = reach[i].lights;
    const NGDynLight *l = world->lights;
    for (u8 n = NG_DYNLIGHT_MAX; n; n--, l++, bit = (u16)(bit << 1)) {
        if (!l->active)
            continue;
        u16 its_age = (u16)(version - l->version);
        if (!l->radius) {
            bits |= bit;
            if (its_age < age)
                age = its_age;
            continue;
        }
        /* Floors have a least radius, and a pixel more or less is no change for a thing */
        s16 far = (s16)(l->radius < 34 ? 36 : l->radius > 2000 ? 2000 : l->radius + 2);
        out->left = (s16)(l->x - far);
        out->right = (s16)(l->x + far);
        out->top = (s16)(l->y - far);
        out->bottom = (s16)(l->y + far);
        out->bit = bit;
        out->age = its_age;
        out++;
    }
    reach[i].count = (u8)(out - reach[i].lights);
    reach[i].bits = bits;
    reach[i].age = age;
    reach[i].world = world;
    reach[i].version = version;
}

static u32 mark_of(const NGDynLightWorld *world, s16 left, s16 right, s16 top, s16 bottom) {
    static u8 replace;
    u8 i = 0;
    while (reach[i].world != world && ++i < WORLDS) {}
    if (i == WORLDS) {
        replace = (u8)(replace + 1 < WORLDS ? replace + 1 : 0);
        i = replace;
        find_reach(i, world);
    } else if (reach[i].version != world->version) {
        find_reach(i, world);
    }
    u16 bits = reach[i].bits, age = reach[i].age;
    const Reach *l = reach[i].lights;
    for (u8 n = reach[i].count; n; n--, l++) {
        if (right > l->left && left < l->right && bottom > l->top && top < l->bottom) {
            bits |= l->bit;
            if (l->age < age)
                age = l->age;
        }
    }
    return ((u32)bits << 16) | (u16)(world->version - age);
}

/* === Things === */

static void hurry(Thing *t) {
    t->urgent = 1;
    t->is_ready = 0;
    g.urgent = 1;
}

NGLitHandle NGLitCreate(const NGDynLightWorld *world, const NGDynLightMaterial *material,
                        u8 palette) {
    if (!world || !material)
        return NG_LIT_INVALID;
    u8 i = 0;
    while (i < NG_LIT_MAX && things[i].active)
        i++;
    if (i == NG_LIT_MAX) {
        NG_LOG("no light: there are %d things already", NG_LIT_MAX);
        return NG_LIT_INVALID;
    }
    Thing *t = &things[i];
    u8 gen = t->gen ? t->gen : 1;
    *t = (Thing){.active = 1,
                 .gen = gen,
                 .paused = NO_PLACE,
                 .palette = palette,
                 .rounds = 1,
                 .cost = FIRST_COST,
                 .actor = NG_ACTOR_INVALID,
                 .world = world};
    if (!change_material(t, material, 0)) {
        t->active = 0;
        return NG_LIT_INVALID;
    }
    if (i >= g.used)
        g.used = (u8)(i + 1);
    hurry(t);
    link_engine();
    return NGHandleMake(i, gen);
}

static void destroy_thing(Thing *t) {
    t->material->users--;
    t->active = 0;
    t->gen = NGHandleNextGen(t->gen);
    while (g.used && !things[g.used - 1].active)
        g.used--;
}

static void destroy_surface(Surface *f) {
    if (f->picture)
        g.kept = (u8)(g.kept - f->rows);
    f->active = 0;
    f->gen = NGHandleNextGen(f->gen);
    g.surfaces--;
}

void NGLitDestroy(NGLitHandle lit) {
    Thing *t = resolve(lit);
    Surface *f = resolve_surface(lit);
    if (t) {
        destroy_thing(t);
    } else if (f) {
        destroy_surface(f);
    }
}

static void clear(void) {
    if (ng_pal_banks != NG_PAL_ONE_BANK) {
        _NGEngineWaitShown();
        _NGPalUseOne();
    }
    change.world = NULL;
    for (u8 i = 0; i < NG_LIT_MAX; i++) {
        if (things[i].active)
            destroy_thing(&things[i]);
    }
    for (u8 i = 0; i < NG_LIT_SURFACES; i++) {
        if (surfaces[i].active)
            destroy_surface(&surfaces[i]);
    }
}

void NGLitFollow(NGLitHandle lit, NGActorHandle actor, s16 dx, s16 dy) {
    Thing *t = resolve(lit);
    if (!t)
        return;
    t->actor = actor;
    t->x = dx;
    t->y = dy;
    if (actor == NG_ACTOR_INVALID) {
        t->paused |= NO_PLACE;
        return;
    }
    t->paused &= PAUSED;
    hurry(t);
}

void NGLitSetPos(NGLitHandle lit, s16 x, s16 y) {
    Thing *t = resolve(lit);
    if (!t)
        return;
    if (t->actor != NG_ACTOR_INVALID || (t->paused & NO_PLACE)) {
        t->actor = NG_ACTOR_INVALID;
        t->paused &= PAUSED;
        hurry(t);
    }
    t->x = x;
    t->y = y;
}

void NGLitSetFlip(NGLitHandle lit, u8 flip_h, u8 flip_v) {
    Thing *t = resolve(lit);
    if (t)
        t->flip = (u8)((flip_h ? 1 : 0) | (flip_v ? 2 : 0));
}

void NGLitSetMaterial(NGLitHandle lit, const NGDynLightMaterial *material) {
    Thing *t = resolve(lit);
    if (t && material && change_material(t, material, t->material->glow))
        hurry(t);
}

void NGLitSetGlow(NGLitHandle lit, u8 colors) {
    Thing *t = resolve(lit);
    if (t && change_material(t, t->material->source, colors))
        hurry(t);
}

void NGLitSetPriority(NGLitHandle lit, NGLitPriority priority) {
    Thing *t = resolve(lit);
    if (t)
        t->rounds = (priority == NG_LIT_HIGH) ? 0 : (priority == NG_LIT_NORMAL) ? 1 : 3;
}

void NGLitSetActive(NGLitHandle lit, u8 active) {
    Thing *t = resolve(lit);
    Surface *f = resolve_surface(lit);
    if (t)
        t->paused = (u8)((t->paused & NO_PLACE) | (active ? 0 : PAUSED));
    else if (f)
        f->paused = active ? 0 : 1;
}

void NGLitRefresh(NGLitHandle lit) {
    Thing *t = resolve(lit);
    Surface *f = resolve_surface(lit);
    if (t)
        hurry(t);
    else if (f)
        forget_levels(f);
}

void NGLitFlash(NGLitHandle lit, const NGColor colors[NG_PAL_SIZE], u8 frames) {
    Thing *t = resolve(lit);
    if (!t || !colors || !frames)
        return;
    NGPalQueueSet(t->palette, colors);
    t->flash = (u8)NG_MIN(frames, 254);
    t->flash++; /* One counts for the frame in which it begins */
    g.flashing = 1;
}

/* Where the light meets it. Returns 0 if nobody sees that */
static u8 get_place(const Thing *t, s16 *x, s16 *y, u8 *flip) {
    if (t->actor == NG_ACTOR_INVALID) {
        *x = t->x;
        *y = t->y;
        *flip = t->flip;
        return 1;
    }
    NGActorPlace p;
    if (!_NGActorGetPlace(t->actor, t->x, t->y, &view, &p)) {
        *x = *y = 0;
        *flip = 0;
        return 0;
    }
    *x = p.x;
    *y = p.y;
    *flip = (u8)(p.flip_h | (p.flip_v << 1));
    return p.seen;
}

typedef u32 __attribute__((may_alias, aligned(2))) TwoColors;

static void copy_palette(NGColor *to, const NGColor *from) {
    TwoColors *out = (TwoColors *)to;
    const TwoColors *in = (const TwoColors *)from;
    for (u8 i = NG_PAL_SIZE / 2; i; i--)
        *out++ = *in++;
}

static NGColor *take_palette(u8 palette) {
    NGColor *colors = g.room ? NGPalQueueAlloc(palette) : NULL;
    g.room = (u8)(colors ? g.room - 1 : 0); /* The queue may be full before the VBlank is */
    return colors;
}

static u8 needs_light(Thing *t, s16 x, s16 y, u8 flip) {
    /* One pixel changes nothing that one sees */
    if (!t->is_lit || t->lit_flip != flip || (u16)(x - t->lit_x + 1) > 2 ||
        (u16)(y - t->lit_y + 1) > 2)
        return 1;
    if (t->world->beams.width && t->lit_beam != NGDynLightBeamAt(t->world, x, y))
        return 1;
    if (t->lit_version == t->world->version)
        return 0;
    if (t->lit_mark != mark_of(t->world, t->lit_x, t->lit_x, t->lit_y, t->lit_y))
        return 1;
    t->lit_version = t->world->version;
    return 0;
}

static void shade(const Thing *t, const NGDynLightWorld *world, s16 x, s16 y, u8 flip,
                  NGColor *colors) {
    const Material *m = t->material;
    u8 i = m->prepped.bucket_count;
    NGDynLightComputePreppedFlipped(world, &m->prepped, x, y, flip & 1, flip >> 1, colors);
    const NGDynLightBucket *c = &m->source->buckets[i];
    for (u8 glow = m->glow; glow; glow--, c++)
        colors[++i] = NG_RGB(c->r, c->g, c->b);
    while (i < NG_PAL_SIZE - 1)
        colors[++i] = NG_COLOR_BLACK;
}

/* Returns 0 if there is no room for more colors in this frame */
static u8 light(Thing *t, s16 x, s16 y, u8 flip) {
    NGColor *colors = take_palette(t->palette);
    if (!colors)
        return 0;
    shade(t, t->world, x, y, flip, colors);
    copy_palette(t->colors, colors);
    t->is_lit = 1;
    t->lit_x = x;
    t->lit_y = y;
    t->lit_flip = flip;
    t->lit_beam = NGDynLightBeamAt(t->world, x, y);
    t->lit_version = t->world->version;
    t->lit_mark = mark_of(t->world, x, x, y, y);
    return 1;
}

/* === Time === */

/* Lines since the last time that this was asked */
static u16 time_passed(void) {
    u16 now = _NGEngineLine();
    u16 lines = _NGLinesSince(g.clock, now);
    g.clock = now;
    g.lines = (u16)(g.lines + lines);
    return lines;
}

static u16 less(u16 lines, u16 gone) {
    return (u16)(lines > gone ? lines - gone : 0);
}

static u8 as_cost(u16 lines) {
    return (u8)NG_MIN(lines + 1, CREDIT_MAX);
}

/* Nobody saves who does not have to wait */
static u8 save(u8 credit, u8 waits, u8 more) {
    return (u8)(waits ? NG_MIN(credit + more, CREDIT_MAX) : 0);
}

static u8 has_time(u16 cost, u16 spare, u8 credit) {
    if (cost <= spare)
        return 1;
    if (g.borrowed || cost > credit || cost + g.lines > g.deadline)
        return 0;
    g.borrowed = 1;
    return 1;
}

static u8 pay(u8 credit, u16 lines) {
    return (u8)(credit > lines ? credit - lines : 0);
}

/* === What can not wait === */

/* What it looked like before a flash is still right, or as good as anything that waits for its turn.
 * Several often flash at once, and lighting them all again would take half of a frame. */
static void end_flash(Thing *t) {
    NGColor *colors = t->is_lit && !t->urgent ? take_palette(t->palette) : NULL;
    if (colors)
        copy_palette(colors, t->colors);
    else
        hurry(t);
}

static void end_flashes(void) {
    g.flashing = 0;
    for (u8 i = 0; i < g.used; i++) {
        Thing *t = &things[i];
        if (!t->active || !t->flash)
            continue;
        if (--t->flash)
            g.flashing = 1;
        else
            end_flash(t);
    }
}

static void light_urgent(void) {
    g.urgent = 0;
    for (u8 i = 0; i < g.used; i++) {
        Thing *t = &things[i];
        if (!t->active || !t->urgent || t->flash || t->paused)
            continue;
        s16 x, y;
        u8 flip;
        /* Also what is hidden: it may be there in the next frame */
        get_place(t, &x, &y, &flip);
        time_passed();
        if (light(t, x, y, flip)) {
            t->urgent = 0;
            t->cost = as_cost(time_passed());
        } else {
            g.urgent = 1;
        }
    }
}

/* === Things in turn === */

/* Whether it can have its turn now */
static u8 waits(const Thing *t, u8 turn) {
    return !t->active || t->paused || t->flash || (turn & t->rounds);
}

static void light_things(u16 spare) {
    g.odd ^= 1;
    if (g.odd && g.dearest)
        g.dearest--;
    u8 used = g.used, next = g.next, round = g.round, lit = 0;
    if (next >= used)
        next = 0;
    Thing *t = &things[next];
    const u8 most_looks = spare >= g.dearest ? LOOKS : LOOKS_MIN;
    u8 looks = most_looks;
    for (u8 n = used; n && looks; n--) {
        if (!waits(t, (u8)(next + round))) {
            s16 x, y;
            u8 flip;
            looks--;
            if (!get_place(t, &x, &y, &flip)) {
                t->is_lit = 0;
            } else if (needs_light(t, x, y, flip)) {
                spare = less(spare, time_passed()); /* For looking */
                /* The lights may have come closer since the last time, so expect as much as for
                 * the most expensive one lately. Too much is better than a late frame */
                u16 expect = spare >= t->cost && spare < g.dearest ? g.dearest : t->cost;
                if (!has_time(expect, spare, g.thing_credit) || !light(t, x, y, flip)) {
                    g.thing_waits = !lit;
                    break;
                }
                u16 lines = time_passed();
                u8 cost = as_cost(lines);
                t->cost = cost;
                if (cost > g.dearest)
                    g.dearest = cost;
                g.thing_credit = pay(g.thing_credit, lines);
                spare = less(spare, lines);
                lit = 1;
                looks = most_looks;
            }
        }
        t++;
        if (++next == used) {
            next = 0;
            t = things;
            round++;
        }
    }
    g.next = next;
    g.round = round;
}

/* === Surfaces === */

static Surface *take_surface(const NGDynLightWorld *world) {
    for (u8 i = 0; i < NG_LIT_SURFACES; i++) {
        Surface *f = &surfaces[i];
        if (f->active)
            continue;
        if (!f->gen)
            f->gen = 1;
        f->active = 1;
        f->paused = 0;
        f->brightest = 31;
        f->cost = SLICE;
        f->tilemap = NG_TILEMAP_INVALID;
        f->layer = NG_PARALLAX_INVALID;
        f->picture = NULL;
        f->world = world;
        f->count = 0;
        f->version = (u16)(world->version - 1);
        f->beams_look = (u16)(world->beams_look - 1);
        f->beam_row = f->beam_rows = f->beam_zone = 0;
        f->beam_cost = SLICE;
        f->next = f->row = f->left = f->half = 0;
        g.surfaces++;
        link_engine();
        return f;
    }
    NG_LOG("no light: there are %d floors and pictures already", NG_LIT_SURFACES);
    return NULL;
}

static NGLitHandle handle_of(const Surface *f) {
    return NGHandleMake((u8)(FIRST_SURFACE + (f - surfaces)), f->gen);
}

NGLitHandle NGLitCreateFloor(const NGDynLightWorld *world, NGTilemapHandle tilemap,
                             const NGColor colors[NG_PAL_SIZE], s16 upper_y, s16 lower_y) {
    Surface *f = world && colors ? take_surface(world) : NULL;
    if (!f)
        return NG_LIT_INVALID;
    f->tilemap = tilemap;
    u8 *c = f->colors;
    for (u8 i = 1; i < NG_PAL_SIZE; i++) {
        *c++ = (u8)(NGColorGetRed(colors[i]) << 1);
        *c++ = (u8)(NGColorGetGreen(colors[i]) << 1);
        *c++ = (u8)(NGColorGetBlue(colors[i]) << 1);
    }
    f->y[0] = upper_y;
    f->y[1] = lower_y;
    return handle_of(f);
}

NGLitHandle NGLitCreatePicture(const NGDynLightWorld *world, NGParallaxHandle layer) {
    NGLayerView v;
    if (!world || !_NGParallaxGetView(layer, &v))
        return NG_LIT_INVALID;
    const NGPictureZones *picture = v.asset->zones;
    NG_ASSERT(picture && "the picture needs `mode: lit` in assets.yaml");
    if (!picture)
        return NG_LIT_INVALID;
    if (v.endless && v.asset->width_tiles % picture->zones)
        NG_LOG("%s repeats, so its width has to be a multiple of %d columns", v.asset->name,
               picture->zones);
    Surface *f = take_surface(world);
    if (!f)
        return NG_LIT_INVALID;
    f->layer = layer;
    f->picture = picture;
    f->rows = picture->bands;
    s16 top = v.world_y;
    for (u8 i = 0; i < picture->bands; i++) {
        s16 height = (s16)(picture->rows[i] << 4);
        f->y[i] = (s16)(top + (height >> 1));
        top = (s16)(top + height);
    }
    g.kept = (u8)(g.kept + f->rows);
    /* Dark until it has light */
    for (u16 i = (u16)NGMulu16(picture->bands, picture->zones); i; i--)
        NGPalClear((u8)(picture->palette + i - 1));
    return handle_of(f);
}

void NGLitSetBrightest(NGLitHandle surface, u8 level) {
    Surface *f = resolve_surface(surface);
    if (!f)
        return;
    f->brightest = (u8)NG_MIN(level, 31);
    forget_levels(f);
}

/* Rounds down, also below 0 */
static s16 zone_at(s16 pixels, u8 width_tiles) {
    s16 column = (s16)(pixels >> 4);
    if (width_tiles == 1)
        return column;
    if (column < 0)
        column = (s16)(column - width_tiles + 1);
    return (s16)(column / (s16)width_tiles);
}

/* From 0 on, also for what is below 0. `%` would divide 32 bits by 32 bits */
static u16 remainder_of(s16 value, u16 by) {
    u16 parts, rest;
    NG_DIVU16((u32)(u16)(value < 0 ? ~value : value), by, parts, rest);
    (void)parts;
    return value < 0 ? (u16)(by - 1 - rest) : rest;
}

static u8 slot_of(s16 zone, u8 count) {
    return (u8)remainder_of(zone, count);
}

static u16 not_brighter(u16 level, u8 most) {
    u16 r = level >> 10, green = (level >> 5) & 31, b = level & 31;
    u16 strongest = r > green ? r : green;
    if (b > strongest)
        strongest = b;
    if (strongest <= most)
        return level;
    u16 part, rest;
    NG_DIVU16(((u32)most << 16) + strongest - 1, strongest, part, rest);
    (void)rest;
    return NG_DYNLIGHT_LEVEL((u16)(NGMulu16(r, part) >> 16), (u16)(NGMulu16(green, part) >> 16),
                             (u16)(NGMulu16(b, part) >> 16));
}

/* A walk over zones beside each other, with all that is needed to give them colors */
typedef struct {
    const u8 *colors, *end; /* In a picture each zone has its own */
    u16 to_next, back;
    u8 slot, palette;
} Walk;

static Walk walk_from(const Surface *f, s16 zone, u8 slot, u8 row) {
    Walk w = {.colors = f->colors,
              .slot = slot,
              .palette = (u8)(f->zones.base_pal + NGMulu16(row, f->zones.count))};
    if (f->picture) {
        u16 across = f->picture_columns;
        u16 band = (u16)NGMulu16(row, across);
        u16 at = remainder_of(zone, across); /* It may repeat, also to the left */
        w.colors = f->picture->colors[band + at];
        w.end = f->picture->colors[band + across];
        w.to_next = NG_PICTURE_PLACE;
        w.back = (u16)NGMulu16(across, NG_PICTURE_PLACE);
    }
    return w;
}

static inline void walk_on(Walk *w, const Surface *f) {
    w->colors += w->to_next;
    if (w->colors == w->end) /* The picture repeats */
        w->colors -= w->back;
    if (++w->slot == f->zones.count)
        w->slot = 0;
}

/* The same, over several */
static inline void walk_far(Walk *w, const Surface *f, u16 zones) {
    w->colors += NGMulu16(zones, w->to_next);
    if (f->picture && w->colors >= w->end)
        w->colors -= w->back;
    u16 slot = (u16)(w->slot + zones);
    w->slot = (u8)(slot >= f->zones.count ? slot - f->zones.count : slot);
}

static u16 level_of(const Surface *f, u16 plain, const u16 *beams, u8 step) {
    u16 level = step ? _NGDynLightAddLevels(plain, beams[step]) : plain;
    return f->brightest < 31 ? not_brighter(level, f->brightest) : level;
}

/* Returns 0 if there is no room for more colors in this frame */
static u8 light_zone(Surface *f, const Walk *w, u8 row, u16 plain, u8 step) {
    /* The old ones are what the palette shows, or brighter */
    NGColor *out = take_palette((u8)(w->palette + w->slot));
    if (!out)
        return 0;
    _NGDynLightShadePlace(w->colors, level_of(f, plain, f->beams, step), out);
    f->levels[row][w->slot] = plain;
    f->steps[row][w->slot] = step;
    return 1;
}

static s16 middle_of(const Surface *f, s16 zone) {
    s16 width = (s16)(f->zones.width_tiles << 4);
    return (s16)(f->zones.world_x + (s16)NGMuls16(zone, width) + (width >> 1));
}

/* Zones beside each other. Returns 0 if there is no room for more colors in this frame */
static u8 light_zones(Surface *f, s16 zone, u8 slot, u8 count, u8 row) {
    u16 levels[NG_TILEMAP_MAX_ZONES];
    u8 steps[NG_TILEMAP_MAX_ZONES];
    s16 x = middle_of(f, zone), width = (s16)(f->zones.width_tiles << 4);
    _NGDynLightPlainRow(f->world, x, f->y[row], width, count, levels);
    _NGDynLightBeamRow(f->world, x, f->y[row], width, count, steps);
    Walk w = walk_from(f, zone, slot, row);
    for (u8 i = 0; i < count; i++) {
        if ((levels[i] != f->levels[row][w.slot] || steps[i] != f->steps[row][w.slot]) &&
            !light_zone(f, &w, row, levels[i], steps[i]))
            return 0;
        walk_on(&w, f);
    }
    return 1;
}

static void pay_beams(Surface *f, u16 *allowed) {
    u16 lines = time_passed();
    u8 cost = as_cost(lines);
    f->beam_cost = (u8)NG_MAX(cost, f->beam_cost - 1);
    g.surface_credit = pay(g.surface_credit, lines);
    *allowed = less(*allowed, lines);
}

/* Beams move in most frames, but then only the zones at their edges change. So this looks at
 * all zones of a row, and only at the steps of the beams. All of them change when the beams get
 * another color, so it stops where the time is over, and returns 0 */
static u8 move_beams(Surface *f, u16 *allowed) {
    _NGBeamChange changes[NG_TILEMAP_MAX_ZONES];
    const u8 row = f->beam_row, begin = f->beam_zone;
    s16 first = (s16)(f->first + begin);
    u8 slot = (u8)(f->first_slot + begin);
    if (slot >= f->zones.count)
        slot = (u8)(slot - f->zones.count);
    u8 count = _NGDynLightBeamChanges(f->world, middle_of(f, first), f->y[row],
                                      (s16)(f->zones.width_tiles << 4), (u8)(f->columns - begin),
                                      f->steps[row], slot, f->zones.count, changes);
    if (!count)
        return 1;
    u8 at = 0;
    Walk w = walk_from(f, first, slot, row);
    for (const _NGBeamChange *c = changes; count; count--, c++) {
        f->beam_zone = (u8)(begin + c->at);
        if (c != changes) {
            pay_beams(f, allowed);
            if (!has_time(f->beam_cost, *allowed, g.surface_credit))
                return 0;
        }
        if (c->at != at)
            walk_far(&w, f, (u16)(c->at - at));
        at = c->at;
        u16 plain = f->levels[row][w.slot];
        if (plain != NO_LEVEL && !light_zone(f, &w, row, plain, c->step))
            return 0;
    }
    return 1;
}

/* Which lights reach the part that shows, and how */
static u32 mark_of_surface(const Surface *f) {
    const NGTilemapZones *z = &f->zones;
    s16 width = (s16)(z->width_tiles << 4);
    s16 left = (s16)(z->world_x + (s16)NGMuls16(f->first, width));
    s16 right = (s16)(z->world_x + (s16)NGMuls16((s16)(f->last + 1), width));
    s16 upper = f->y[0], lower = f->y[f->rows - 1];
    return mark_of(f->world, left, right, (s16)NG_MIN(upper, lower), (s16)NG_MAX(upper, lower));
}

/* Light all of it again, from the place on where it is now */
static void begin_again(Surface *f) {
    f->left = f->columns;
    f->half = f->row;
}

/* The zones of a surface, and the pixels of it at the edges of the screen. Returns 0 if it is
 * not in the scene */
static u8 find_zones(Surface *f, s16 *left, s16 *right) {
    NGTilemapZones *z = &f->zones;
    if (!f->picture) {
        if (!_NGTilemapGetZones(f->tilemap, z))
            return 0;
        *left = (s16)(view.left + NEAR_PIXELS - z->world_x);
        *right = (s16)(view.right - NEAR_PIXELS - 1 - z->world_x);
        return 1;
    }
    NGLayerView v;
    if (!_NGParallaxGetView(f->layer, &v))
        return 0;
    if (!v.endless) {
        s16 end = (s16)(v.asset->width_pixels - 1);
        if (v.left > end || v.right < 0)
            return 0;
        v.left = (s16)NG_MAX(v.left, 0);
        v.right = (s16)NG_MIN(v.right, end);
    }
    f->picture_columns = v.asset->width_tiles;
    *z = (NGTilemapZones){.world_x = v.world_x,
                          .base_pal = f->picture->palette,
                          .count = f->picture->zones,
                          .width_tiles = 1};
    *left = v.left;
    *right = v.right;
    return 1;
}

/* The zones of a picture that enter have other colors than those that left it, so their old
 * light says nothing */
static u8 light_new(Surface *f, s16 zone, u8 count, u8 row) {
    u8 slot = slot_of(zone, f->count);
    if (f->picture) {
        u8 at = slot;
        for (u8 i = count; i; i--) {
            f->levels[row][at] = NO_LEVEL;
            if (++at == f->count)
                at = 0;
        }
    }
    return light_zones(f, zone, slot, count, row);
}

static void see_beams(Surface *f) {
    const NGDynLightWorld *world = f->world;
    if (f->beams_look != world->beams_look) {
        f->beams_look = world->beams_look;
        _NGDynLightBeamLevels(world, f->beams);
        /* Zones that they reach have to change even if their step does not */
        for (u8 row = 0; row < NG_PICTURE_BANDS; row++) {
            for (u8 i = 0; i < NG_TILEMAP_MAX_ZONES; i++) {
                if (f->steps[row][i])
                    f->steps[row][i] = NO_STEP;
            }
        }
    }
    if (f->beams_version != world->beams_version) {
        f->beams_version = world->beams_version;
        /* Also the begin of a row in which it is in the middle now */
        f->beam_rows = (u8)(f->rows + (f->beam_zone != 0));
    }
}

static u8 keep_place(const Surface *f, s16 zone) {
    return (u8)(zone > 0 && zone < f->columns ? zone : 0);
}

/* Find the zones on the screen, and light those that were not there before. They have the colors
 * of what left it at the other side */
static void move_surface(Surface *f) {
    const NGTilemapZones *z = &f->zones;
    see_beams(f);
    s16 left, right;
    f->shown = find_zones(f, &left, &right);
    if (!f->shown)
        return;
    u8 rows = f->picture ? f->picture->bands : z->split_row ? 2 : 1;
    if (z->base_pal != f->base_pal || z->count != f->count || rows != f->rows) {
        f->rows = rows;
        f->base_pal = z->base_pal;
        f->count = z->count;
        forget_levels(f);
    }

    s16 first = zone_at(left, z->width_tiles);
    s16 last = zone_at(right, z->width_tiles);
    if (last - first >= z->count)
        last = (s16)(first + z->count - 1);
    if (first == f->first && last == f->last)
        return;

    f->columns = (u8)(last - first + 1);
    f->first_slot = slot_of(first, z->count);
    u8 done = 1;
    for (u8 row = 0; row < f->rows; row++) {
        if (first > f->last || last < f->first) {
            done &= light_new(f, first, f->columns, row);
            continue;
        }
        if (first < f->first)
            done &= light_new(f, first, (u8)(f->first - first), row);
        if (last > f->last)
            done &= light_new(f, (s16)(f->last + 1), (u8)(last - f->last), row);
    }
    /* Zones are counted from the left. Stay with the same one, so that none is left out while
     * the camera moves */
    s16 moved = (s16)(f->first - first);
    f->next = keep_place(f, (s16)(f->next + moved));
    if (f->beam_zone)
        f->beam_zone = keep_place(f, (s16)(f->beam_zone + moved));
    f->first = first;
    f->last = last;
    if (f->left || !done)
        begin_again(f);
    if (f->version == f->world->version)
        f->mark = mark_of_surface(f);
}

/* Do the lights that reach it still have the same values? */
static void check_surface(Surface *f) {
    if (!f->shown || f->version == f->world->version)
        return;
    f->version = f->world->version;
    u32 mark = mark_of_surface(f);
    if (mark != f->mark)
        begin_again(f);
    f->mark = mark;
}

/* These two return 0 if there is no time for any of it */

/* Rows of zones that beams move over. Every frame goes on where the last one had to stop */
static u8 light_beams(Surface *f, u16 *allowed) {
    u8 lit = 0;
    while (f->beam_rows) {
        if (!has_time(f->beam_cost, *allowed, g.surface_credit)) {
            g.surface_waits = !lit;
            return lit;
        }
        time_passed();
        if (f->beam_row >= f->rows)
            f->beam_row = 0;
        if (!move_beams(f, allowed))
            return 1;
        lit = 1;
        f->beam_zone = 0;
        f->beam_row++;
        f->beam_rows--;
        pay_beams(f, allowed);
    }
    return 1;
}

/* Go on with the others */
static u8 light_surface(Surface *f, u16 *allowed) {
    u8 lit = 0;
    for (u8 slices = SLICES; slices && f->left; slices--) {
        if (!has_time(f->cost, *allowed, g.surface_credit)) {
            g.surface_waits = !lit;
            return lit;
        }
        time_passed();
        if (f->next >= f->columns)
            f->next = f->row = 0;
        if (f->row >= f->rows)
            f->row = 0;
        u8 count = (u8)(f->columns - f->next);
        if (count > SLICE)
            count = SLICE;
        if (count > f->left)
            count = f->left;
        u8 slot = (u8)(f->first_slot + f->next);
        if (slot >= f->zones.count)
            slot = (u8)(slot - f->zones.count);
        if (!light_zones(f, (s16)(f->first + f->next), slot, count, f->row))
            return 1;
        /* Both rows after each other, so that they look the same while a light changes */
        if (++f->row >= f->rows) {
            f->row = 0;
            f->next = (u8)(f->next + count);
            if (!f->half)
                f->left = (u8)(f->left - count);
            f->half = 0;
        }
        lit = 1;
        u16 lines = time_passed();
        u8 cost = as_cost(lines);
        f->cost = (u8)NG_MAX(cost, f->cost - 1);
        g.surface_credit = pay(g.surface_credit, lines);
        *allowed = less(*allowed, lines);
    }
    return 1;
}

/* Once around, or again and again for as long as there is something to do */
static void light_surfaces(u16 allowed, u8 again) {
    u8 turn = g.surface_turn;
    Surface *f = &surfaces[turn >> 1];
    for (u8 n = 2 * NG_LIT_SURFACES; n && g.room; n--) {
        const u8 beams = !(turn & 1);
        if ((beams ? f->beam_rows : f->left) && f->active && !f->paused && f->shown) {
            if (!(beams ? light_beams(f, &allowed) : light_surface(f, &allowed)))
                break;
            if (again)
                n = 2 * NG_LIT_SURFACES + 1;
        }
        if (!beams)
            f++;
        if (++turn == 2 * NG_LIT_SURFACES) {
            turn = 0;
            f = surfaces;
        }
    }
    g.surface_turn = turn;
}

/* === A switch === */

/* Colors for the hidden bank do not pass lighting.h any more */
static void adjust(u8 palette, NGColor *colors) {
    if (_NGPalIsShadowed(palette))
        NGLightingAdjustColors(colors + 1, colors + 1, NG_PAL_SIZE - 1);
}

/* Nothing of it is there */
static void forget_ready(Surface *f) {
    f->ready_first = f->first;
    f->ready_last = (s16)(f->first - 1);
    f->part_size = 0;
}

static u8 is_in_change(const Surface *f) {
    return f->active && f->world == change.world && !f->paused && f->shown;
}

/* Which zones are the next ones. Returns 0 if there are none */
static u8 find_part(Surface *f) {
    if (f->part_size)
        return 1;
    if (f->ready_first > f->last + 1 || f->ready_last < f->first - 1)
        forget_ready(f);
    s16 right = (s16)(f->last - f->ready_last), left = (s16)(f->ready_first - f->first);
    if (right <= 0 && left <= 0)
        return 0;
    f->part_size = (u8)NG_MIN(right > 0 ? right : left, SLICE);
    f->part = (s16)(right > 0 ? f->ready_last + 1 : f->ready_first - f->part_size);
    f->part_row = 0;
    return 1;
}

/* The next zones of a surface for the hidden bank. Returns 0 if the queue is full */
static u8 prepare_zones(Surface *f) {
    const NGDynLightWorld *next = change.next;
    const u8 row = f->part_row, count = f->part_size;
    u16 levels[SLICE];
    u8 steps[SLICE];
    s16 x = middle_of(f, f->part), width = (s16)(f->zones.width_tiles << 4);
    _NGDynLightPlainRow(next, x, f->y[row], width, count, levels);
    _NGDynLightBeamRow(next, x, f->y[row], width, count, steps);
    Walk w = walk_from(f, f->part, slot_of(f->part, f->count), row);
    for (u8 i = 0; i < count; i++) {
        u8 palette = (u8)(w.palette + w.slot);
        NGColor *out = _NGPalQueueHidden(palette);
        if (!out)
            return 0;
        _NGDynLightShadePlace(w.colors, level_of(f, levels[i], change.beams, steps[i]), out);
        adjust(palette, out);
        walk_on(&w, f);
    }
    if (++f->part_row < f->rows)
        return 1;
    /* Zones that are too far from these have lost their palettes to them */
    if (f->part > f->ready_last) {
        f->ready_last = (s16)(f->part + count - 1);
        f->ready_first = (s16)NG_MAX(f->ready_first, f->ready_last - f->count + 1);
    } else {
        f->ready_first = f->part;
        f->ready_last = (s16)NG_MIN(f->ready_last, f->part + f->count - 1);
    }
    f->part_size = 0;
    return 1;
}

static u8 may_prepare(u16 cost, u16 allowed) {
    return cost <= allowed || change.waits >= PREPARE_WAITS;
}

static u16 prepared(u16 allowed) {
    change.waits = 0;
    return less(allowed, time_passed());
}

/* As much as there is time and room for */
static void prepare(u16 allowed) {
    change.waits++;
    time_passed();
    for (u8 i = 0; i < NG_LIT_SURFACES; i++) {
        Surface *f = &surfaces[i];
        while (is_in_change(f) && find_part(f)) {
            if (!g.room || !may_prepare((u16)(f->cost + 2), allowed) || !prepare_zones(f))
                return;
            g.room = (u8)less(g.room, SLICE);
            allowed = prepared(allowed);
        }
    }
    for (u8 i = 0; i < g.used; i++) {
        Thing *t = &things[i];
        s16 x, y;
        u8 flip;
        if (!t->active || t->is_ready || t->world != change.world || t->paused ||
            !get_place(t, &x, &y, &flip))
            continue;
        NGColor *out = NULL;
        if (g.room && may_prepare(t->cost, allowed))
            out = _NGPalQueueHidden(t->palette);
        if (!out)
            return;
        shade(t, change.next, x, y, flip, out);
        adjust(t->palette, out);
        t->is_ready = 1;
        g.room--;
        allowed = prepared(allowed);
    }
    change.waits = 0;
}

static void begin_change(void) {
    if (ng_pal_banks == NG_PAL_COPIES_BACK)
        return;
    _NGPalUseBoth();
    change.begins = 0;
    change.waits = 0;
    _NGDynLightBeamLevels(change.next, change.beams);
    for (u8 i = 0; i < NG_LIT_SURFACES; i++)
        forget_ready(&surfaces[i]);
    for (u8 i = 0; i < NG_LIT_MAX; i++)
        things[i].is_ready = 0;
}

/* Copies of palettes need no time but that of the VBlank */
static void copy_banks(void) {
    if (change.begins)
        begin_change();
    if (ng_pal_banks != NG_PAL_COPIES && ng_pal_banks != NG_PAL_COPIES_BACK)
        return;
    u16 copies = (u16)(NGVramQFree() / COPY_COST);
    if (!copies)
        copies = 1; /* So that it ends in any case */
    else if (copies > COPIES_MOST)
        copies = COPIES_MOST;
    _NGPalCopy((u8)copies);
    NGVramQReserve((u16)(copies * COPY_COST));
}

void NGLitPrepare(NGDynLightWorld *world, const NGDynLightWorld *next) {
    if (!world || !next)
        return;
    change.world = world;
    change.next = next;
    change.begins = 1;
}

/* The other bank has the new colors already. What this worked with was as old as they are, so
 * all of it gets its light again, a little in every frame. One sees nothing of that */
static void follow_change(Surface *f) {
    for (u8 row = 0; row < NG_PICTURE_BANDS; row++) {
        for (u8 i = 0; i < NG_TILEMAP_MAX_ZONES; i++)
            f->levels[row][i] = NO_LEVEL;
    }
    f->beams_look = (u16)(f->world->beams_look - 1);
    f->beams_version = (u16)(f->world->beams_version - 1);
    f->version = f->world->version;
    f->mark = mark_of_surface(f);
    begin_again(f);
}

u8 NGLitSwitch(void) {
    if (!change.world || change.begins || ng_pal_banks != NG_PAL_READY)
        return 0;
    for (u8 i = 0; i < NG_LIT_SURFACES; i++) {
        if (is_in_change(&surfaces[i]) && find_part(&surfaces[i]))
            return 0;
    }
    for (u8 i = 0; i < g.used; i++) {
        const Thing *t = &things[i];
        s16 x, y;
        u8 flip;
        if (t->active && !t->is_ready && t->world == change.world && !t->paused &&
            get_place(t, &x, &y, &flip))
            return 0;
    }
    _NGPalShowHidden();
    const NGDynLightWorld *world = change.world;
    *change.world = *change.next;
    change.world = NULL;
    for (u8 i = 0; i < g.used; i++) {
        if (things[i].world == world)
            things[i].is_lit = 0;
    }
    for (u8 i = 0; i < NG_LIT_SURFACES; i++) {
        if (surfaces[i].active && surfaces[i].world == world)
            follow_change(&surfaces[i]);
    }
    return 1;
}

/* === Every frame === */

static void light_first(void) {
    g.lines = 0;
    if (!g.used && !g.surfaces)
        return;
    g.clock = _NGEngineLine();
    NGCameraView camera;
    _NGCameraGetView(&camera);
    view.left = (s16)(camera.x - NEAR_PIXELS);
    view.right = (s16)(camera.x + (s16)NGCameraGetVisibleWidth() + NEAR_PIXELS);
    view.top = (s16)(camera.y - NEAR_PIXELS);
    view.bottom = (s16)(camera.y + (s16)NGCameraGetVisibleHeight() + NEAR_PIXELS);

    /* The engine leaves enough of the VBlank for these */
    g.room = 0xFF;
    if (g.flashing)
        end_flashes();
    if (g.urgent)
        light_urgent();
    for (u8 i = 0; i < NG_LIT_SURFACES; i++) {
        if (surfaces[i].active && !surfaces[i].paused)
            move_surface(&surfaces[i]);
    }
    NGVramQReserve((u16)(g.kept * NG_PALETTE_VBLANK_COST));
    time_passed();
}

static void light_rest(void) {
    copy_banks();
    if (!g.used && !g.surfaces) {
        g.last_lines = 0;
        return;
    }
    g.clock = _NGEngineLine();
    u16 spare = less(_NGEngineLinesLeft(g.clock), SPARE_MARGIN);
    if (spare > g.most)
        spare = g.most;
    u8 for_surfaces = (u8)(g.least >> 2), for_things = (u8)(g.least - for_surfaces);
    u8 enough = g.thing_credit + for_things >= g.dearest && g.dearest;
    u16 deadline = less(_NGEngineLinesToDeadline(g.clock), SPARE_MARGIN);
    g.deadline = (u16)NG_MIN((u32)deadline + g.lines, 0xFFFFu);
    if (deadline < SPARE_MIN || (spare < SPARE_MIN && !enough && g.skips < SKIPS_MOST)) {
        if (g.skips < 0xFF)
            g.skips++;
        g.surface_credit = save(g.surface_credit, 1, for_surfaces);
        g.thing_credit = save(g.thing_credit, 1, for_things);
        g.last_lines = g.lines;
        return;
    }
    if (g.skips)
        g.surface_waits = g.thing_waits = 1;
    g.skips = 0;
    g.surface_credit = save(g.surface_credit, g.surface_waits, for_surfaces);
    g.thing_credit = save(g.thing_credit, g.thing_waits, for_things);
    g.surface_waits = g.thing_waits = 0;

    u16 room = (u16)(NGVramQFree() / NG_PALETTE_VBLANK_COST + g.kept);
    g.room = (u8)NG_MIN(room, 0xFF);
    g.borrowed = 0;

    /* Floors get no more than half. What they leave goes to things, and the other way around */
    u16 before = g.lines;
    if (g.surfaces) {
        for (u8 i = 0; i < NG_LIT_SURFACES; i++) {
            if (surfaces[i].active && !surfaces[i].paused)
                check_surface(&surfaces[i]);
        }
        light_surfaces(spare >> 1, 0);
    }
    time_passed();
    if (g.used) {
        light_things(less(spare, (u16)(g.lines - before)));
        time_passed();
    }
    if (g.surfaces) {
        light_surfaces(less(spare, (u16)(g.lines - before)), 1);
        time_passed();
    }
    if (change.world && !change.begins && ng_pal_banks == NG_PAL_READY)
        prepare(less(spare, (u16)(g.lines - before)));
    g.last_lines = g.lines;
}

/* Everything in lit.c gives up when the queue of palettes is full */
static void show_now(void) {
    NGPalFlushVBlank();
    g.room = 0xFF;
}

void NGLitLightAll(void) {
    if (!g.used && !g.surfaces)
        return;
    _NGEngineWaitShown();
    light_first();
    show_now();
    for (u8 i = 0; i < NG_LIT_SURFACES; i++) {
        Surface *f = &surfaces[i];
        if (!f->active || f->paused || !f->shown)
            continue;
        check_surface(f);
        while (f->beam_rows || f->left) {
            u16 allowed = 0xFFFF;
            light_beams(f, &allowed);
            light_surface(f, &allowed);
            show_now();
        }
    }
    for (u8 i = 0; i < g.used; i++) {
        Thing *t = &things[i];
        s16 x, y;
        u8 flip;
        if (t->active && !t->paused && !t->flash && get_place(t, &x, &y, &flip) &&
            needs_light(t, x, y, flip)) {
            if (!light(t, x, y, flip)) {
                show_now();
                light(t, x, y, flip);
            }
            t->urgent = 0;
        }
    }
    show_now();
    g.surface_waits = g.thing_waits = 0;
}

void NGLitSetBudget(u8 least, u8 most) {
    g.least = least;
    g.most = most;
}

u16 NGLitGetLines(void) {
    return g.last_lines;
}
