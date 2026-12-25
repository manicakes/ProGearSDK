/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#include <physics.h>
#include <stddef.h>

// Fast path for axis-aligned normals (AABB collisions produce ±1,0 or 0,±1)
static inline fixed mul_by_normal_component(fixed value, fixed normal_comp) {
    if (normal_comp == FIX_ONE)
        return value;
    if (normal_comp == -FIX_ONE)
        return -value;
    if (normal_comp == 0)
        return 0;
    return FIX_MUL(value, normal_comp);
}

static inline void scale_normal(fixed scalar, NGVec2 *normal, fixed *out_x, fixed *out_y) {
    *out_x = mul_by_normal_component(scalar, normal->x);
    *out_y = mul_by_normal_component(scalar, normal->y);
}

static inline fixed dot_with_normal(fixed vx, fixed vy, NGVec2 *normal) {
    return mul_by_normal_component(vx, normal->x) + mul_by_normal_component(vy, normal->y);
}

static NGPhysWorld g_world;

static void init_world(NGPhysWorldHandle world, u8 bodies) {
    world->active = 1;
    world->body_max = bodies;
    world->gravity.x = 0;
    world->gravity.y = 0;
    world->bounds_enabled = 0;
    world->tilemap = NG_TILEMAP_INVALID;

    for (u8 j = 0; j < bodies; j++) {
        world->bodies[j].active = 0;
        world->bodies[j].serial++;
        world->order[j] = j;
    }
    world->body_end = 0;
}

void NGPhysWorldInit(NGPhysWorldHandle world) {
    if (world)
        init_world(world, NG_PHYS_MAX_BODIES);
}

NGPhysWorldHandle NGPhysWorldCreateIn(NGArena *arena, u8 bodies) {
    if (bodies > NG_PHYS_MAX_BODIES)
        bodies = NG_PHYS_MAX_BODIES;
    /* It ends after the last body that it has room for */
    NGPhysWorldHandle world =
        NGArenaAlloc(arena, offsetof(NGPhysWorld, bodies) + NGMulu16(bodies, sizeof(NGBody)));
    if (world)
        init_world(world, bodies);
    return world;
}

NGPhysWorldHandle NGPhysWorldCreate(void) {
    if (g_world.active)
        return 0;

    NGPhysWorldInit(&g_world);
    return &g_world;
}

void _NGPhysReset(void) {
    g_world.active = 0;
}

void NGPhysWorldDestroy(NGPhysWorldHandle world) {
    if (world) {
        world->active = 0;
    }
}

void NGPhysWorldSetGravity(NGPhysWorldHandle world, fixed gx, fixed gy) {
    if (!world)
        return;
    world->gravity.x = gx;
    world->gravity.y = gy;
}

void NGPhysWorldSetBounds(NGPhysWorldHandle world, fixed left, fixed right, fixed top,
                          fixed bottom) {
    if (!world)
        return;
    world->bounds_left = left;
    world->bounds_right = right;
    world->bounds_top = top;
    world->bounds_bottom = bottom;
    world->bounds_enabled = 1;
    for (u8 i = 0; i < world->body_end; i++)
        world->bodies[i].awake = 1;
}

void NGPhysWorldDisableBounds(NGPhysWorldHandle world) {
    if (!world)
        return;
    world->bounds_enabled = 0;
}

void NGPhysWorldSetTilemap(NGPhysWorldHandle world, NGTilemapHandle tilemap) {
    if (!world)
        return;
    world->tilemap = tilemap;
}

void NGPhysWorldReset(NGPhysWorldHandle world) {
    if (!world)
        return;

    for (u8 i = 0; i < world->body_max; i++) {
        world->bodies[i].active = 0;
    }
    world->body_end = 0;
}

static u8 test_circle_circle(NGBody *a, NGBody *b, NGCollision *out) {
    NGVec2 delta = NGVec2Sub(b->pos, a->pos);
    fixed radii = a->shape.circle.radius + b->shape.circle.radius;

    if (!NGVec2IsWithin(delta, radii))
        return 0;

    fixed dist = NGVec2Split(delta, &out->normal);
    if (dist == 0)
        out->normal.x = FIX_ONE;

    out->penetration = radii - dist;
    out->body_a = a;
    out->body_b = b;
    out->contact_point = (NGVec2){a->pos.x + FIX_MUL(out->normal.x, a->shape.circle.radius),
                                  a->pos.y + FIX_MUL(out->normal.y, a->shape.circle.radius)};

    return 1;
}

static u8 test_aabb_aabb(NGBody *a, NGBody *b, NGCollision *out) {
    fixed dx = b->pos.x - a->pos.x;
    fixed dy = b->pos.y - a->pos.y;

    fixed overlap_x = a->shape.aabb.half_width + b->shape.aabb.half_width - FIX_ABS(dx);
    if (overlap_x <= 0)
        return 0;

    fixed overlap_y = a->shape.aabb.half_height + b->shape.aabb.half_height - FIX_ABS(dy);
    if (overlap_y <= 0)
        return 0;

    out->body_a = a;
    out->body_b = b;

    if (overlap_x < overlap_y) {
        out->penetration = overlap_x;
        if (dx > 0) {
            out->normal = (NGVec2){FIX_ONE, 0};
        } else {
            out->normal = (NGVec2){-FIX_ONE, 0};
        }
    } else {
        out->penetration = overlap_y;
        if (dy > 0) {
            out->normal = (NGVec2){0, FIX_ONE};
        } else {
            out->normal = (NGVec2){0, -FIX_ONE};
        }
    }

    out->contact_point = (NGVec2){(a->pos.x + b->pos.x) >> 1, (a->pos.y + b->pos.y) >> 1};

    return 1;
}

static void body_half_size(const NGBody *body, fixed *half_w, fixed *half_h) {
    if (body->shape.type == NG_SHAPE_CIRCLE) {
        *half_w = body->shape.circle.radius;
        *half_h = body->shape.circle.radius;
    } else {
        *half_w = body->shape.aabb.half_width;
        *half_h = body->shape.aabb.half_height;
    }
}

static u8 test_circle_aabb(NGBody *circle, NGBody *box, NGCollision *out, u8 swap_normal) {
    fixed dx = box->pos.x - circle->pos.x;
    fixed dy = box->pos.y - circle->pos.y;
    fixed hw = box->shape.aabb.half_width;
    fixed hh = box->shape.aabb.half_height;
    fixed r = circle->shape.circle.radius;

    /* Closest point on AABB to circle center (relative to box center) */
    fixed rel_x = NGClamp(-dx, -hw, hw);
    fixed rel_y = NGClamp(-dy, -hh, hh);

    fixed closest_x = box->pos.x + rel_x;
    fixed closest_y = box->pos.y + rel_y;

    /* Vector from circle center to closest point on AABB */
    NGVec2 diff = {closest_x - circle->pos.x, closest_y - circle->pos.y};
    if (!NGVec2IsWithin(diff, r))
        return 0;

    NGVec2 normal;
    fixed penetration;
    if (diff.x == 0 && diff.y == 0) {
        /* Circle center is inside the AABB: push out along minimum penetration axis */
        fixed pen_x = hw - FIX_ABS(dx) + r;
        fixed pen_y = hh - FIX_ABS(dy) + r;
        if (pen_x < pen_y) {
            normal = (NGVec2){(dx >= 0) ? FIX_ONE : -FIX_ONE, 0};
            penetration = pen_x;
        } else {
            normal = (NGVec2){0, (dy >= 0) ? FIX_ONE : -FIX_ONE};
            penetration = pen_y;
        }
    } else {
        penetration = r - NGVec2Split(diff, &normal);
    }

    if (swap_normal) {
        out->body_a = box;
        out->body_b = circle;
        out->normal = (NGVec2){-normal.x, -normal.y};
    } else {
        out->body_a = circle;
        out->body_b = box;
        out->normal = normal;
    }
    out->penetration = penetration;
    out->contact_point = (NGVec2){closest_x, closest_y};
    return 1;
}

u8 NGPhysTestCollision(NGBodyHandle a, NGBodyHandle b, NGCollision *out) {
    if (!a || !b)
        return 0;
    if (!a->active || !b->active)
        return 0;

    if (!(a->collision_mask & b->collision_layer) && !(b->collision_mask & a->collision_layer)) {
        return 0;
    }

    NGCollision local_out;
    NGCollision *target = out ? out : &local_out;

    if (a->shape.type == NG_SHAPE_CIRCLE && b->shape.type == NG_SHAPE_CIRCLE) {
        return test_circle_circle(a, b, target);
    }
    if (a->shape.type == NG_SHAPE_AABB && b->shape.type == NG_SHAPE_AABB) {
        return test_aabb_aabb(a, b, target);
    }
    if (a->shape.type == NG_SHAPE_CIRCLE && b->shape.type == NG_SHAPE_AABB) {
        return test_circle_aabb(a, b, target, 0);
    }
    if (a->shape.type == NG_SHAPE_AABB && b->shape.type == NG_SHAPE_CIRCLE) {
        return test_circle_aabb(b, a, target, 1);
    }

    return 0;
}

static void resolve_collision(NGCollision *col) {
    NGBody *a = col->body_a;
    NGBody *b = col->body_b;

    u8 a_movable = !(a->flags & (NG_BODY_STATIC | NG_BODY_TRIGGER));
    u8 b_movable = !(b->flags & (NG_BODY_STATIC | NG_BODY_TRIGGER));

    if (!a_movable && !b_movable)
        return;
    if ((a->flags & NG_BODY_TRIGGER) || (b->flags & NG_BODY_TRIGGER))
        return;

    // Fast path: equal mass, both movable (avoids FIX_DIV)
    if (a_movable && b_movable && a->mass == b->mass) {
        fixed slop = FIX(1) / 16;
        fixed correction = NG_MAX(col->penetration - slop, 0);
        fixed half_corr = correction >> 1;

        fixed corr_x, corr_y;
        scale_normal(half_corr, &col->normal, &corr_x, &corr_y);
        a->pos.x -= corr_x;
        a->pos.y -= corr_y;
        b->pos.x += corr_x;
        b->pos.y += corr_y;

        fixed rel_vx = b->vel.x - a->vel.x;
        fixed rel_vy = b->vel.y - a->vel.y;
        fixed vel_along_normal = dot_with_normal(rel_vx, rel_vy, &col->normal);

        if (vel_along_normal >= 0)
            return;

        fixed e = NG_MIN(a->restitution, b->restitution);
        fixed j = FIX_MUL(-(FIX_ONE + e), vel_along_normal) >> 1;

        fixed scaled_j = FIX_MUL(j, a->inv_mass);
        fixed impulse_x, impulse_y;
        scale_normal(scaled_j, &col->normal, &impulse_x, &impulse_y);

        a->vel.x -= impulse_x;
        a->vel.y -= impulse_y;
        b->vel.x += impulse_x;
        b->vel.y += impulse_y;
        return;
    }

    fixed total_mass = a->mass + b->mass;
    if (total_mass == 0)
        total_mass = FIX_ONE;

    fixed a_ratio = a_movable ? FIX_DIV(b->mass, total_mass) : 0;
    fixed b_ratio = b_movable ? FIX_DIV(a->mass, total_mass) : 0;

    if (!a_movable)
        b_ratio = FIX_ONE;
    if (!b_movable)
        a_ratio = FIX_ONE;

    fixed slop = FIX(1) / 16;
    fixed correction = NG_MAX(col->penetration - slop, 0);

    if (a_movable) {
        fixed a_corr = FIX_MUL(correction, a_ratio);
        fixed cx, cy;
        scale_normal(a_corr, &col->normal, &cx, &cy);
        a->pos.x -= cx;
        a->pos.y -= cy;
    }
    if (b_movable) {
        fixed b_corr = FIX_MUL(correction, b_ratio);
        fixed cx, cy;
        scale_normal(b_corr, &col->normal, &cx, &cy);
        b->pos.x += cx;
        b->pos.y += cy;
    }

    fixed rel_vx = b->vel.x - a->vel.x;
    fixed rel_vy = b->vel.y - a->vel.y;
    fixed vel_along_normal = dot_with_normal(rel_vx, rel_vy, &col->normal);

    if (vel_along_normal > 0)
        return;

    fixed e = NG_MIN(a->restitution, b->restitution);
    fixed j = FIX_MUL(-(FIX_ONE + e), vel_along_normal);

    fixed inv_mass_a = a_movable ? a->inv_mass : 0;
    fixed inv_mass_b = b_movable ? b->inv_mass : 0;
    fixed inv_mass_sum = inv_mass_a + inv_mass_b;

    if (inv_mass_sum > 0) {
        j = FIX_DIV(j, inv_mass_sum);
    }

    if (a_movable) {
        fixed imp_a = FIX_MUL(inv_mass_a, j);
        fixed ix, iy;
        scale_normal(imp_a, &col->normal, &ix, &iy);
        a->vel.x -= ix;
        a->vel.y -= iy;
    }
    if (b_movable) {
        fixed imp_b = FIX_MUL(inv_mass_b, j);
        fixed ix, iy;
        scale_normal(imp_b, &col->normal, &ix, &iy);
        b->vel.x += ix;
        b->vel.y += iy;
    }
}

static inline void bounce_velocity(fixed *vel, fixed restitution) {
    if (restitution == FIX_ONE) {
        *vel = -*vel;
    } else {
        *vel = FIX_MUL(-*vel, restitution);
    }
}

static void handle_bounds(NGPhysWorld *world, NGBody *body) {
    if (!world->bounds_enabled)
        return;
    if (body->flags & NG_BODY_STATIC)
        return;

    fixed half_w, half_h;
    body_half_size(body, &half_w, &half_h);

    fixed left = body->pos.x - half_w;
    fixed right = body->pos.x + half_w;
    fixed top = body->pos.y - half_h;
    fixed bottom = body->pos.y + half_h;

    if (left < world->bounds_left) {
        body->pos.x += world->bounds_left - left;
        body->awake = 1;
        if (body->vel.x < 0)
            bounce_velocity(&body->vel.x, body->restitution);
    }
    if (right > world->bounds_right) {
        body->pos.x -= right - world->bounds_right;
        body->awake = 1;
        if (body->vel.x > 0)
            bounce_velocity(&body->vel.x, body->restitution);
    }
    if (top < world->bounds_top) {
        body->pos.y += world->bounds_top - top;
        body->awake = 1;
        if (body->vel.y < 0)
            bounce_velocity(&body->vel.y, body->restitution);
    }
    if (bottom > world->bounds_bottom) {
        body->pos.y -= bottom - world->bounds_bottom;
        body->awake = 1;
        if (body->vel.y > 0)
            bounce_velocity(&body->vel.y, body->restitution);
    }
}

/* A body's extent in whole pixels, for discarding pairs with 16-bit compares */
typedef struct {
    NGBody *body;
    s16 left, right, top, bottom;
    u8 index;
    u8 layer, mask;
    u8 at_rest; /* static and not a trigger: ignores others like it */
} Extent;

/**
 * List the active bodies from left to right.
 *
 * Bodies move little from one frame to the next, so the order of the previous
 * frame is nearly right and the insertion sort hardly has to move anything.
 */
static u8 collect_extents(NGPhysWorld *world, u8 active, Extent *extents) {
    u8 count = 0;
    u8 idle = 0;
    u8 idle_order[NG_PHYS_MAX_BODIES];

    /* What follows the last active body stays as it is */
    for (u8 i = 0; count < active; i++) {
        u8 index = world->order[i];
        NGBody *body = &world->bodies[index];
        if (!body->active) {
            idle_order[idle++] = index;
            continue;
        }

        fixed half_w, half_h;
        body_half_size(body, &half_w, &half_h);
        s16 left = FIX_INT(body->pos.x - half_w);

        u8 at = count++;
        while (at > 0 && extents[at - 1].left > left) {
            extents[at] = extents[at - 1];
            at--;
        }
        Extent *e = &extents[at];
        e->body = body;
        e->left = left;
        e->right = FIX_INT(body->pos.x + half_w);
        e->top = FIX_INT(body->pos.y - half_h);
        e->bottom = FIX_INT(body->pos.y + half_h);
        e->index = index;
        e->layer = body->collision_layer;
        e->mask = body->collision_mask;
        e->at_rest = ((body->flags & (NG_BODY_STATIC | NG_BODY_TRIGGER)) == NG_BODY_STATIC) ? 1 : 0;
    }

    for (u8 i = 0; i < count; i++)
        world->order[i] = extents[i].index;
    for (u8 i = 0; i < idle; i++)
        world->order[count + i] = idle_order[i];
    return count;
}

static void collide_bodies(NGPhysWorld *world, u8 active, NGCollisionCallback callback,
                           void *callback_data) {
    Extent extents[NG_PHYS_MAX_BODIES];
    const Extent *end = &extents[collect_extents(world, active, extents)];

    for (const Extent *a = extents; a < end; a++) {
        s16 right = a->right, top = a->top, bottom = a->bottom;
        for (const Extent *b = a + 1; b < end; b++) {
            if (b->left > right)
                break; /* everything after b is further right still */
            if (b->top > bottom || b->bottom < top)
                continue;
            if (!(a->mask & b->layer) && !(b->mask & a->layer))
                continue;
            if (a->at_rest && b->at_rest)
                continue;

            /* body_a is always the one created first, whichever is on the left */
            u8 swap = (a->index > b->index) ? 1 : 0;
            NGCollision col;
            if (!NGPhysTestCollision(swap ? b->body : a->body, swap ? a->body : b->body, &col))
                continue;
            col.body_a->awake = col.body_b->awake = 1;
            resolve_collision(&col);
            if (callback)
                callback(&col, callback_data);
        }
    }
}

/* Nothing moves, and the last step found nothing that touches: the next one would find the same */
static u8 is_still(const NGPhysWorld *world) {
    if ((world->gravity.x | world->gravity.y) || world->tilemap != NG_TILEMAP_INVALID)
        return 0;
    const NGBody *end = &world->bodies[world->body_end];
    for (const NGBody *body = world->bodies; body != end; body++) {
        if (body->active &&
            (body->awake || (body->vel.x | body->vel.y | body->accel.x | body->accel.y)))
            return 0;
    }
    return 1;
}

/* A body with damping that nothing pushes stops at this speed */
#define REST_SPEED (FIX_ONE >> 6)

static u8 is_slow(fixed speed) {
    return speed < REST_SPEED && speed > -REST_SPEED;
}

void NGPhysWorldUpdate(NGPhysWorldHandle world, NGCollisionCallback callback, void *callback_data) {
    if (!world)
        return;

    while (world->body_end && !world->bodies[world->body_end - 1].active)
        world->body_end--;
    if (is_still(world))
        return;

    u8 active = 0;
    NGBody *end = &world->bodies[world->body_end];
    for (NGBody *body = world->bodies; body != end; body++) {
        if (!body->active)
            continue;
        active++;
        body->awake = 0;
        if (body->flags & NG_BODY_STATIC)
            continue;

        NGVec2 push = body->accel;
        if (!(body->flags & NG_BODY_NO_GRAVITY)) {
            push.x += world->gravity.x;
            push.y += world->gravity.y;
        }
        body->vel.x += push.x;
        body->vel.y += push.y;
        if (body->damping) {
            body->vel.x -= FIX_MUL(body->vel.x, body->damping);
            body->vel.y -= FIX_MUL(body->vel.y, body->damping);
            if (!(push.x | push.y) && is_slow(body->vel.x) && is_slow(body->vel.y))
                body->vel.x = body->vel.y = 0;
        }

        if (world->tilemap != NG_TILEMAP_INVALID && !(body->flags & NG_BODY_TRIGGER)) {
            fixed half_w, half_h;
            body_half_size(body, &half_w, &half_h);
            fixed pre_vx = body->vel.x;
            fixed pre_vy = body->vel.y;
            u8 coll = NGTilemapResolveAABB(world->tilemap, &body->pos.x, &body->pos.y, half_w,
                                           half_h, &body->vel.x, &body->vel.y);
            if (body->restitution > 0) {
                if ((coll & (NG_COLL_LEFT | NG_COLL_RIGHT)) && pre_vx != 0) {
                    body->vel.x = pre_vx;
                    bounce_velocity(&body->vel.x, body->restitution);
                }
                if ((coll & (NG_COLL_TOP | NG_COLL_BOTTOM)) && pre_vy != 0) {
                    body->vel.y = pre_vy;
                    bounce_velocity(&body->vel.y, body->restitution);
                }
            }
        } else {
            body->pos.x += body->vel.x;
            body->pos.y += body->vel.y;
        }
    }

    if (active > 1)
        collide_bodies(world, active, callback, callback_data);

    if (!world->bounds_enabled)
        return;
    for (NGBody *body = world->bodies; body != end; body++) {
        if (body->active)
            handle_bounds(world, body);
    }
}

static NGBody *alloc_body(NGPhysWorldHandle world) {
    if (!world)
        return 0;

    for (int i = 0; i < world->body_max; i++) {
        if (!world->bodies[i].active) {
            NGBody *body = &world->bodies[i];
            body->active = 1;
            body->awake = 1;
            if (i >= world->body_end)
                world->body_end = (u8)(i + 1);
            body->flags = 0;
            body->pos = (NGVec2){0, 0};
            body->vel = (NGVec2){0, 0};
            body->accel = (NGVec2){0, 0};
            body->mass = FIX_ONE;
            body->inv_mass = FIX_ONE;
            body->restitution = FIX_ONE;
            body->damping = 0;
            body->collision_layer = 0x01;
            body->collision_mask = 0xFF;
            body->user_data = 0;
            return body;
        }
    }
    return 0;
}

NGBodyHandle NGPhysBodyCreateCircle(NGPhysWorldHandle world, fixed x, fixed y, fixed radius) {
    NGBody *body = alloc_body(world);
    if (!body)
        return 0;

    body->pos.x = x;
    body->pos.y = y;
    body->shape.type = NG_SHAPE_CIRCLE;
    body->shape.circle.radius = radius;

    return body;
}

NGBodyHandle NGPhysBodyCreateAABB(NGPhysWorldHandle world, fixed x, fixed y, fixed half_width,
                                  fixed half_height) {
    NGBody *body = alloc_body(world);
    if (!body)
        return 0;

    body->pos.x = x;
    body->pos.y = y;
    body->shape.type = NG_SHAPE_AABB;
    body->shape.aabb.half_width = half_width;
    body->shape.aabb.half_height = half_height;

    return body;
}

void NGPhysBodyDestroy(NGBodyHandle body) {
    if (body) {
        body->active = 0;
        body->serial++;
    }
}

void NGPhysBodySetPos(NGBodyHandle body, fixed x, fixed y) {
    if (!body || (body->pos.x == x && body->pos.y == y))
        return;
    body->pos.x = x;
    body->pos.y = y;
    body->awake = 1;
}

void NGPhysBodyMoveTo(NGBodyHandle body, fixed x, fixed y) {
    if (!body)
        return;
    body->vel.x = x - body->pos.x;
    body->vel.y = y - body->pos.y;
    NGPhysBodySetPos(body, x, y);
}

NGVec2 NGPhysBodyGetPos(NGBodyHandle body) {
    if (!body)
        return (NGVec2){0, 0};
    return body->pos;
}

void NGPhysBodySetVel(NGBodyHandle body, fixed vx, fixed vy) {
    if (!body)
        return;
    body->vel.x = vx;
    body->vel.y = vy;
}

NGVec2 NGPhysBodyGetVel(NGBodyHandle body) {
    if (!body)
        return (NGVec2){0, 0};
    return body->vel;
}

void NGPhysBodySetAccel(NGBodyHandle body, fixed ax, fixed ay) {
    if (!body)
        return;
    body->accel.x = ax;
    body->accel.y = ay;
}

void NGPhysBodySetMass(NGBodyHandle body, fixed mass) {
    if (!body)
        return;
    body->mass = mass;
    body->inv_mass = (mass > 0) ? FIX_DIV(FIX_ONE, mass) : 0;
}

void NGPhysBodySetRestitution(NGBodyHandle body, fixed restitution) {
    if (!body)
        return;
    body->restitution = restitution;
}

void NGPhysBodySetDamping(NGBodyHandle body, fixed damping) {
    if (!body)
        return;
    body->damping = damping;
}

void NGPhysBodySetFlags(NGBodyHandle body, u8 flags) {
    if (!body)
        return;
    body->flags = flags;
    body->awake = 1;
}

void NGPhysBodySetStatic(NGBodyHandle body, u8 is_static) {
    if (!body)
        return;
    if (is_static) {
        body->flags |= NG_BODY_STATIC;
    } else {
        body->flags &= ~NG_BODY_STATIC;
    }
}

void NGPhysBodySetLayer(NGBodyHandle body, u8 layer, u8 mask) {
    if (!body)
        return;
    body->collision_layer = layer;
    body->collision_mask = mask;
    body->awake = 1;
}

void NGPhysBodySetUserData(NGBodyHandle body, void *data) {
    if (!body)
        return;
    body->user_data = data;
}

void *NGPhysBodyGetUserData(NGBodyHandle body) {
    if (!body)
        return 0;
    return body->user_data;
}

void NGPhysBodyApplyImpulse(NGBodyHandle body, fixed ix, fixed iy) {
    if (!body)
        return;
    if (body->flags & NG_BODY_STATIC)
        return;

    body->vel.x += FIX_MUL(ix, body->inv_mass);
    body->vel.y += FIX_MUL(iy, body->inv_mass);
}
