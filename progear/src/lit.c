/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/*
 * What can not wait is done before the engine works out the picture: something new, the end of
 * a flash, and the part of a floor that comes into view. All the rest comes last in a frame,
 * when it is known how much time is left until the VBlank, and how much of the VBlank itself
 * the sprites need.
 *
 * Two kinds of work share this time: things, which are expensive, and zones of floors, which
 * are cheap and many. Each kind goes around in a circle and stops where the time is over. What
 * did not fit keeps its place at the front. A kind that got nothing in a frame saves a little
 * time instead, its credit, and when that is enough it has its turn, even if the frame comes
 * late because of it.
 */

#include <lit.h>
#include <camera.h>
#include <engine.h>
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
/* Zones of a floor between two looks at the clock, and how often that is before things have
 * their turn */
#define SLICE  4
#define SLICES 2
/* So many palettes find room in every VBlank, however much sprites need */
#define PALETTES_KEPT 4

/* Why something gets no light */
#define PAUSED   1
#define NO_PLACE 2

#define NO_LEVEL    0xFFFF
#define FIRST_FLOOR 0x40 /* Index in handles */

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
    u8 rounds; /* In which it has no turn, as a mask */
    u8 flip;   /* Its own */
    u8 flash;  /* Frames */
    u8 cost;   /* Lines */
    NGActorHandle actor;
    s16 x, y; /* From the actor, if there is one */
    Material *material;
    const NGDynLightWorld *world;
    /* What the palette was made for */
    u8 is_lit, lit_flip;
    u16 lit_version;
    u32 lit_mark;
    s16 lit_x, lit_y;
    NGColor colors[NG_PAL_SIZE]; /* To have them again after a flash */
} Thing;

typedef struct {
    u8 active, gen;
    u8 paused;
    u8 brightest;
    u8 cost; /* Lines for a slice */
    NGTilemapHandle tilemap;
    const NGDynLightWorld *world;
    NGDynLightPrepped material;
    s16 y[2];
    u16 version; /* Of the lights, when this last began to go around */
    u32 mark;
    u8 next, row; /* Zone, counted from the left of the picture */
    u8 left;      /* So many columns until it has gone around */
    u8 half;      /* The upper row of these is too old to count */
    NGTilemapZones zones;
    u8 shown;
    u8 rows, columns, first_slot; /* In the picture */
    s16 first, last;
    u8 base_pal, count;
    u16 levels[2][NG_TILEMAP_MAX_ZONES]; /* That the palettes were made for */
} Floor;

static Material materials[NG_LIT_MATERIALS];
static Thing things[NG_LIT_MAX];
static Floor floors[NG_LIT_FLOORS];

static struct {
    u8 used;     /* Things up to the last active one */
    u8 floors;   /* So many are active */
    u8 next;     /* The thing whose turn it is */
    u8 round;    /* Counts how often everybody had a turn */
    u8 flashing; /* There are some */
    u8 urgent;
    u8 odd; /* Every other frame */
    u8 least, most;
    u8 thing_credit, floor_credit;
    u8 thing_waits, floor_waits; /* It got nothing in the last frame */
    u8 skips;                    /* Frames without time since the last one with */
    u8 borrowed;                 /* This frame has used a credit */
    u8 dearest;                  /* The highest cost of a thing lately */
    u8 room;                     /* For palettes in the next VBlank */
    u16 clock;
    u16 lines, last_lines;
    u16 deadline; /* What g.lines may be before the picture jerks */
} g = {.least = 16, .most = 160};

/* Each change of a light changes the version of its world, but most of them are too far away
 * to matter for most things. So this has the area of each light, and how many versions ago it
 * last changed.
 *
 * The mark of a place says which lights reach it, a bit for each, and when the last one of
 * these changed. As long as it is the same, so is the light there. */
#define WORLDS 2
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

/* What the camera shows, and a little more */
static NGSceneArea view;

static void light_first(void);
static void light_rest(void);
static void clear(void);

static void link_engine(void) {
    _ng_lit_first = light_first;
    _ng_lit_rest = light_rest;
    _ng_lit_clear = clear;
}

static Thing *resolve(NGLitHandle handle) {
    u8 i = NGHandleIndex(handle);
    if (i >= NG_LIT_MAX || !things[i].active || things[i].gen != NGHandleGen(handle))
        return NULL;
    return &things[i];
}

static Floor *resolve_floor(NGLitHandle handle) {
    u8 i = (u8)(NGHandleIndex(handle) - FIRST_FLOOR);
    if (i >= NG_LIT_FLOORS || !floors[i].active || floors[i].gen != NGHandleGen(handle))
        return NULL;
    return &floors[i];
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

static void forget_levels(Floor *f) {
    for (u8 i = 0; i < NG_TILEMAP_MAX_ZONES; i++)
        f->levels[0][i] = f->levels[1][i] = NO_LEVEL;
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

static void destroy_floor(Floor *f) {
    f->active = 0;
    f->gen = NGHandleNextGen(f->gen);
    g.floors--;
}

void NGLitDestroy(NGLitHandle lit) {
    Thing *t = resolve(lit);
    Floor *f = resolve_floor(lit);
    if (t) {
        destroy_thing(t);
    } else if (f) {
        destroy_floor(f);
    }
}

static void clear(void) {
    for (u8 i = 0; i < NG_LIT_MAX; i++) {
        if (things[i].active)
            destroy_thing(&things[i]);
    }
    for (u8 i = 0; i < NG_LIT_FLOORS; i++) {
        if (floors[i].active)
            destroy_floor(&floors[i]);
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
    Floor *f = resolve_floor(lit);
    if (t)
        t->paused = (u8)((t->paused & NO_PLACE) | (active ? 0 : PAUSED));
    else if (f)
        f->paused = active ? 0 : 1;
}

void NGLitRefresh(NGLitHandle lit) {
    Thing *t = resolve(lit);
    Floor *f = resolve_floor(lit);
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
    if (colors)
        g.room--;
    return colors;
}

static u8 needs_light(Thing *t, s16 x, s16 y, u8 flip) {
    /* One pixel changes nothing that one sees */
    if (!t->is_lit || t->lit_flip != flip || (u16)(x - t->lit_x + 1) > 2 ||
        (u16)(y - t->lit_y + 1) > 2)
        return 1;
    if (t->lit_version == t->world->version)
        return 0;
    if (t->lit_mark != mark_of(t->world, t->lit_x, t->lit_x, t->lit_y, t->lit_y))
        return 1;
    t->lit_version = t->world->version;
    return 0;
}

/* Returns 0 if there is no room for more colors in this frame */
static u8 light(Thing *t, s16 x, s16 y, u8 flip) {
    NGColor *colors = take_palette(t->palette);
    if (!colors)
        return 0;
    const Material *m = t->material;
    u8 i = m->prepped.bucket_count;
    NGDynLightComputePreppedFlipped(t->world, &m->prepped, x, y, flip & 1, flip >> 1, colors);
    const NGDynLightBucket *c = &m->source->buckets[i];
    for (u8 glow = m->glow; glow; glow--, c++)
        colors[++i] = NG_RGB(c->r, c->g, c->b);
    while (i < NG_PAL_SIZE - 1)
        colors[++i] = NG_COLOR_BLACK;
    copy_palette(t->colors, colors);
    t->is_lit = 1;
    t->lit_x = x;
    t->lit_y = y;
    t->lit_flip = flip;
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

/* === Floors === */

NGLitHandle NGLitCreateFloor(const NGDynLightWorld *world, NGTilemapHandle tilemap,
                             const NGColor colors[NG_PAL_SIZE], s16 upper_y, s16 lower_y) {
    if (!world || !colors)
        return NG_LIT_INVALID;
    for (u8 i = 0; i < NG_LIT_FLOORS; i++) {
        Floor *f = &floors[i];
        if (f->active)
            continue;
        if (!f->gen)
            f->gen = 1;
        f->active = 1;
        f->paused = 0;
        f->brightest = 31;
        f->cost = SLICE;
        f->tilemap = tilemap;
        f->world = world;
        NGDynLightPrepPalette(colors, &f->material);
        f->y[0] = upper_y;
        f->y[1] = lower_y;
        f->count = 0;
        f->version = (u16)(world->version - 1);
        f->next = f->row = f->left = f->half = 0;
        g.floors++;
        link_engine();
        return NGHandleMake((u8)(FIRST_FLOOR + i), f->gen);
    }
    NG_LOG("no light: there are %d floors already", NG_LIT_FLOORS);
    return NG_LIT_INVALID;
}

void NGLitSetBrightest(NGLitHandle floor, u8 level) {
    Floor *f = resolve_floor(floor);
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

static u8 slot_of(s16 zone, u8 count) {
    s16 slot = (s16)(zone % (s16)count);
    return (u8)(slot < 0 ? slot + count : slot);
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

/* Zones beside each other. Returns 0 if there is no room for more colors in this frame */
static u8 light_zones(Floor *f, s16 zone, u8 slot, u8 count, u8 row) {
    const NGTilemapZones *z = &f->zones;
    s16 width = (s16)(z->width_tiles << 4);
    s16 x = (s16)(z->world_x + (s16)NGMuls16(zone, width) + (width >> 1));
    u16 levels[NG_TILEMAP_MAX_ZONES];
    NGDynLightLevelRow(f->world, x, f->y[row], width, count, levels);

    u8 base_pal = (u8)(z->base_pal + (row ? z->count : 0));
    u16 *old = &f->levels[row][slot];
    for (const u16 *level = levels; count; count--, level++) {
        if (*level != *old) {
            /* The old one is what the palette shows, or brighter */
            NGColor *colors = take_palette((u8)(base_pal + slot));
            if (!colors)
                return 0;
            u16 shown = (f->brightest < 31) ? not_brighter(*level, f->brightest) : *level;
            NGDynLightComputeLevel(&f->material, shown, colors);
            *old = *level;
        }
        old++;
        if (++slot == z->count) {
            slot = 0;
            old = f->levels[row];
        }
    }
    return 1;
}

/* Which lights reach the part that shows, and how */
static u32 mark_of_floor(const Floor *f) {
    const NGTilemapZones *z = &f->zones;
    s16 width = (s16)(z->width_tiles << 4);
    s16 left = (s16)(z->world_x + (s16)NGMuls16(f->first, width));
    s16 right = (s16)(z->world_x + (s16)NGMuls16((s16)(f->last + 1), width));
    s16 lower = f->rows > 1 ? f->y[1] : f->y[0];
    return mark_of(f->world, left, right, (s16)NG_MIN(f->y[0], lower), (s16)NG_MAX(f->y[0], lower));
}

/* Light all of it again, from the place on where it is now */
static void begin_again(Floor *f) {
    f->left = f->columns;
    f->half = f->row;
}

/* Find the zones in the picture, and light those that were not in it before. They have the colors
 * of what left it at the other side */
static void move_floor(Floor *f) {
    NGTilemapZones *z = &f->zones;
    f->shown = _NGTilemapGetZones(f->tilemap, z);
    if (!f->shown)
        return;
    u8 rows = z->split_row ? 2 : 1;
    if (z->base_pal != f->base_pal || z->count != f->count || rows != f->rows) {
        f->rows = rows;
        f->base_pal = z->base_pal;
        f->count = z->count;
        forget_levels(f);
    }

    s16 first = zone_at((s16)(view.left + NEAR_PIXELS - z->world_x), z->width_tiles);
    s16 last = zone_at((s16)(view.right - NEAR_PIXELS - 1 - z->world_x), z->width_tiles);
    if (last - first >= z->count)
        last = (s16)(first + z->count - 1);
    if (first == f->first && last == f->last)
        return;

    f->columns = (u8)(last - first + 1);
    f->first_slot = slot_of(first, z->count);
    u8 done = 1;
    for (u8 row = 0; row < f->rows; row++) {
        if (first > f->last || last < f->first) {
            done &= light_zones(f, first, f->first_slot, f->columns, row);
            continue;
        }
        if (first < f->first)
            done &= light_zones(f, first, f->first_slot, (u8)(f->first - first), row);
        if (last > f->last) {
            s16 zone = (s16)(f->last + 1);
            done &= light_zones(f, zone, slot_of(zone, z->count), (u8)(last - f->last), row);
        }
    }
    /* Zones are counted from the left. Stay with the same one, so that none is left out while
     * the camera moves */
    s16 next = (s16)(f->next + f->first - first);
    f->next = (u8)(next > 0 && next < f->columns ? next : 0);
    f->first = first;
    f->last = last;
    if (f->left || !done)
        begin_again(f);
    if (f->version == f->world->version)
        f->mark = mark_of_floor(f);
}

/* Do the lights that reach it still have the same values? */
static void check_floor(Floor *f) {
    if (!f->shown || f->version == f->world->version)
        return;
    f->version = f->world->version;
    u32 mark = mark_of_floor(f);
    if (mark != f->mark)
        begin_again(f);
    f->mark = mark;
}

/* Go on with the others */
static void light_floor(Floor *f, u16 *allowed, u8 slices) {
    if (!f->shown)
        return;
    u8 lit = 0;
    for (; slices && f->left; slices--) {
        if (!has_time(f->cost, *allowed, g.floor_credit)) {
            g.floor_waits = !lit;
            return;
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
            return;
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
        g.floor_credit = pay(g.floor_credit, lines);
        *allowed = less(*allowed, lines);
    }
}

static void light_floors(u16 allowed, u8 slices) {
    for (u8 i = 0; i < NG_LIT_FLOORS; i++) {
        if (floors[i].active && !floors[i].paused)
            light_floor(&floors[i], &allowed, slices);
    }
}

/* === Every frame === */

static void light_first(void) {
    g.lines = 0;
    if (!g.used && !g.floors)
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
    for (u8 i = 0; i < NG_LIT_FLOORS; i++) {
        if (floors[i].active && !floors[i].paused)
            move_floor(&floors[i]);
    }
    NGVramQReserve(PALETTES_KEPT * NG_PALETTE_VBLANK_COST);
    time_passed();
}

static void light_rest(void) {
    if (!g.used && !g.floors) {
        g.last_lines = 0;
        return;
    }
    g.clock = _NGEngineLine();
    u16 spare = less(_NGEngineLinesLeft(g.clock), SPARE_MARGIN);
    if (spare > g.most)
        spare = g.most;
    u8 for_floors = (u8)(g.least >> 2), for_things = (u8)(g.least - for_floors);
    u8 enough = g.thing_credit + for_things >= g.dearest && g.dearest;
    u16 deadline = less(_NGEngineLinesToDeadline(g.clock), SPARE_MARGIN);
    g.deadline = (u16)NG_MIN((u32)deadline + g.lines, 0xFFFFu);
    if (deadline < SPARE_MIN || (spare < SPARE_MIN && !enough && g.skips < SKIPS_MOST)) {
        if (g.skips < 0xFF)
            g.skips++;
        g.floor_credit = save(g.floor_credit, 1, for_floors);
        g.thing_credit = save(g.thing_credit, 1, for_things);
        g.last_lines = g.lines;
        return;
    }
    if (g.skips)
        g.floor_waits = g.thing_waits = 1;
    g.skips = 0;
    g.floor_credit = save(g.floor_credit, g.floor_waits, for_floors);
    g.thing_credit = save(g.thing_credit, g.thing_waits, for_things);
    g.floor_waits = g.thing_waits = 0;

    u16 room = (u16)(NGVramQFree() / NG_PALETTE_VBLANK_COST + PALETTES_KEPT);
    g.room = (u8)NG_MIN(room, 0xFF);
    g.borrowed = 0;

    /* Floors get no more than half. What they leave goes to things, and the other way around */
    u16 before = g.lines;
    if (g.floors) {
        for (u8 i = 0; i < NG_LIT_FLOORS; i++) {
            if (floors[i].active && !floors[i].paused)
                check_floor(&floors[i]);
        }
        light_floors(spare >> 1, SLICES);
    }
    time_passed();
    if (g.used) {
        light_things(less(spare, (u16)(g.lines - before)));
        time_passed();
    }
    if (g.floors && !g.thing_waits) {
        light_floors(less(spare, (u16)(g.lines - before)), 0xFF);
        time_passed();
    }
    g.last_lines = g.lines;
}

void NGLitSetBudget(u8 least, u8 most) {
    g.least = least;
    g.most = most;
}

u16 NGLitGetLines(void) {
    return g.last_lines;
}
