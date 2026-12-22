/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file physics.h
 * @brief Simple 2D physics engine.
 *
 * Provides basic physics simulation using fixed-point math:
 * - Rigid bodies with position, velocity, acceleration
 * - Circle and AABB collision shapes
 * - Collision detection and response
 * - Automatic screen bounds handling
 *
 * @section physusage Usage
 * 1. Create a world with NGPhysWorldCreate()
 * 2. Set bounds with NGPhysWorldSetBounds()
 * 3. Create bodies with NGPhysBodyCreateCircle() or NGPhysBodyCreateAABB()
 * 4. Call NGPhysWorldUpdate() each frame
 */

#ifndef NG_PHYSICS_H
#define NG_PHYSICS_H

#include <ng_types.h>
#include <ng_math.h>
#include <tilemap.h>

/**
 * @defgroup physics Physics Engine
 * @ingroup sdk
 * @brief 2D rigid body physics simulation.
 * @{
 */

/** @name Configuration */
/** @{ */

#define NG_PHYS_MAX_BODIES 32 /**< Maximum bodies per world */
/** @} */

/** @name Collision Shapes */
/** @{ */

/** Shape type enumeration */
typedef enum {
    NG_SHAPE_CIRCLE, /**< Circle shape */
    NG_SHAPE_AABB,   /**< Axis-aligned bounding box */
} NGShapeType;

/** Collision shape */
typedef struct {
    NGShapeType type; /**< Shape type */
    union {
        struct {
            fixed radius; /**< Circle radius */
        } circle;
        struct {
            fixed half_width;  /**< AABB half-width */
            fixed half_height; /**< AABB half-height */
        } aabb;
    };
} NGShape;
/** @} */

/** @name Physics Body */
/** @{ */

/** Physics body */
typedef struct NGBody {
    u8 active; /**< Body is active */
    u8 flags;  /**< Body flags */
    u8 serial; /**< Changes when the body is destroyed (internal) */

    NGVec2 pos;   /**< Center position */
    NGVec2 vel;   /**< Velocity */
    NGVec2 accel; /**< Acceleration */

    fixed mass;        /**< Mass (FIX_ONE = 1.0) */
    fixed inv_mass;    /**< Cached 1/mass */
    fixed restitution; /**< Bounciness (FIX_ONE = perfect) */

    NGShape shape;      /**< Collision shape */
    u8 collision_mask;  /**< Layers this body collides with */
    u8 collision_layer; /**< Layer this body is on */

    void *user_data; /**< User-defined data */
} NGBody;

/** Body does not move */
#define NG_BODY_STATIC 0x01

/** Body ignores world gravity */
#define NG_BODY_NO_GRAVITY 0x02

/** Body detects collision but doesn't respond */
#define NG_BODY_TRIGGER 0x04

/** Body handle */
typedef NGBody *NGBodyHandle;
/** @} */

/** @name Physics World */
/** @{ */

/** Physics world */
typedef struct NGPhysWorld {
    u8 active;      /**< World is active */
    NGVec2 gravity; /**< World gravity */

    fixed bounds_left;   /**< Left boundary */
    fixed bounds_right;  /**< Right boundary */
    fixed bounds_top;    /**< Top boundary */
    fixed bounds_bottom; /**< Bottom boundary */
    u8 bounds_enabled;   /**< Bounds checking enabled */

    NGTilemapHandle tilemap; /**< Optional tilemap for automatic body-vs-tile collision */

    NGBody bodies[NG_PHYS_MAX_BODIES]; /**< Body pool */
    u8 order[NG_PHYS_MAX_BODIES];      /**< Body indices from left to right (internal) */
    u8 body_end;                       /**< No body from this index on is in use (internal) */
} NGPhysWorld;

/** World handle */
typedef NGPhysWorld *NGPhysWorldHandle;
/** @} */

/** @name Collision Info */
/** @{ */

/** Collision information */
typedef struct {
    NGBodyHandle body_a;  /**< First body */
    NGBodyHandle body_b;  /**< Second body */
    NGVec2 normal;        /**< Collision normal (A to B) */
    fixed penetration;    /**< Overlap depth */
    NGVec2 contact_point; /**< Point of contact */
} NGCollision;

/**
 * Collision callback type.
 * @param collision Collision info
 * @param user_data User-provided data
 */
typedef void (*NGCollisionCallback)(NGCollision *collision, void *user_data);
/** @} */

/** @name World Management */
/** @{ */

/**
 * Get the built-in physics world, initialized and ready to use.
 *
 * This returns a single engine-owned world; calling it again before
 * NGPhysWorldDestroy() returns NULL. For additional independent worlds,
 * allocate an NGPhysWorld yourself (e.g. from an arena) and call
 * NGPhysWorldInit() on it.
 *
 * @return The built-in world handle, or NULL if it is already in use
 */
NGPhysWorldHandle NGPhysWorldCreate(void);

/**
 * Initialize a caller-allocated physics world.
 *
 * Use this when you want more than the single built-in world from
 * NGPhysWorldCreate(): allocate an NGPhysWorld and initialize it here. All
 * other world and body functions take a world handle, so any number of
 * independently-allocated worlds can coexist.
 *
 * @param world World to initialize (clears gravity, bounds, and all bodies)
 */
void NGPhysWorldInit(NGPhysWorldHandle world);

/**
 * Destroy a physics world.
 * @param world World handle
 */
void NGPhysWorldDestroy(NGPhysWorldHandle world);

/**
 * Set world gravity.
 * @param world World handle
 * @param gx X gravity (fixed)
 * @param gy Y gravity (fixed)
 */
void NGPhysWorldSetGravity(NGPhysWorldHandle world, fixed gx, fixed gy);

/**
 * Set screen bounds for edge collision.
 * @param world World handle
 * @param left Left edge (fixed)
 * @param right Right edge (fixed)
 * @param top Top edge (fixed)
 * @param bottom Bottom edge (fixed)
 */
void NGPhysWorldSetBounds(NGPhysWorldHandle world, fixed left, fixed right, fixed top,
                          fixed bottom);

/**
 * Disable bounds checking.
 * @param world World handle
 */
void NGPhysWorldDisableBounds(NGPhysWorldHandle world);

/**
 * Bind a tilemap to the physics world so NGPhysWorldUpdate() automatically
 * resolves movable non-trigger bodies against solid tiles, platforms, and slopes.
 * Pass NG_TILEMAP_INVALID to detach.
 *
 * @param world   World handle
 * @param tilemap Tilemap handle, or NG_TILEMAP_INVALID
 */
void NGPhysWorldSetTilemap(NGPhysWorldHandle world, NGTilemapHandle tilemap);

/**
 * Reset world to empty state.
 * Destroys all bodies but keeps world settings (gravity, bounds).
 * Call when transitioning between levels/screens.
 * @param world World handle
 */
void NGPhysWorldReset(NGPhysWorldHandle world);

/**
 * Update physics simulation.
 * Call once per frame.
 *
 * Two static bodies are not tested against each other unless one is a trigger.
 * @param world World handle
 * @param callback Collision callback (can be NULL)
 * @param callback_data User data for callback
 */
void NGPhysWorldUpdate(NGPhysWorldHandle world, NGCollisionCallback callback, void *callback_data);
/** @} */

/** @name Body Management */
/** @{ */

/**
 * Create a circle body.
 * @param world World handle
 * @param x Initial X position (fixed)
 * @param y Initial Y position (fixed)
 * @param radius Circle radius (fixed)
 * @return Body handle, or NULL if failed
 */
NGBodyHandle NGPhysBodyCreateCircle(NGPhysWorldHandle world, fixed x, fixed y, fixed radius);

/**
 * Create an AABB body.
 * @param world World handle
 * @param x Initial X position (fixed)
 * @param y Initial Y position (fixed)
 * @param half_width Half-width (fixed)
 * @param half_height Half-height (fixed)
 * @return Body handle, or NULL if failed
 */
NGBodyHandle NGPhysBodyCreateAABB(NGPhysWorldHandle world, fixed x, fixed y, fixed half_width,
                                  fixed half_height);

/**
 * Destroy a body.
 * @param body Body handle
 */
void NGPhysBodyDestroy(NGBodyHandle body);
/** @} */

/** @name Body Properties */
/** @{ */

/**
 * Set body position.
 * @param body Body handle
 * @param x X position (fixed)
 * @param y Y position (fixed)
 */
void NGPhysBodySetPos(NGBodyHandle body, fixed x, fixed y);

/**
 * Get body position.
 * @param body Body handle
 * @return Position vector
 */
NGVec2 NGPhysBodyGetPos(NGBodyHandle body);

/**
 * Set body velocity.
 * @param body Body handle
 * @param vx X velocity (fixed)
 * @param vy Y velocity (fixed)
 */
void NGPhysBodySetVel(NGBodyHandle body, fixed vx, fixed vy);

/**
 * Get body velocity.
 * @param body Body handle
 * @return Velocity vector
 */
NGVec2 NGPhysBodyGetVel(NGBodyHandle body);

/**
 * Set body acceleration.
 * @param body Body handle
 * @param ax X acceleration (fixed)
 * @param ay Y acceleration (fixed)
 */
void NGPhysBodySetAccel(NGBodyHandle body, fixed ax, fixed ay);

/**
 * Set body mass.
 * @param body Body handle
 * @param mass Mass value (fixed, FIX_ONE = 1.0)
 */
void NGPhysBodySetMass(NGBodyHandle body, fixed mass);

/**
 * Set body restitution (bounciness).
 * @param body Body handle
 * @param restitution Restitution (0 to FIX_ONE)
 */
void NGPhysBodySetRestitution(NGBodyHandle body, fixed restitution);

/**
 * Set body flags.
 * @param body Body handle
 * @param flags Flag bitmask
 */
void NGPhysBodySetFlags(NGBodyHandle body, u8 flags);

/**
 * Set body static state.
 * @param body Body handle
 * @param is_static 1 for static, 0 for dynamic
 */
void NGPhysBodySetStatic(NGBodyHandle body, u8 is_static);

/**
 * Set collision layer and mask.
 * @param body Body handle
 * @param layer Layer this body is on
 * @param mask Layers this body collides with
 */
void NGPhysBodySetLayer(NGBodyHandle body, u8 layer, u8 mask);

/**
 * Set user data pointer.
 * @param body Body handle
 * @param data User data pointer
 */
void NGPhysBodySetUserData(NGBodyHandle body, void *data);

/**
 * Get user data pointer.
 * @param body Body handle
 * @return User data pointer
 */
void *NGPhysBodyGetUserData(NGBodyHandle body);
/** @} */

/** @name Utilities */
/** @{ */

/**
 * Apply impulse to body.
 * @param body Body handle
 * @param ix X impulse (fixed)
 * @param iy Y impulse (fixed)
 */
void NGPhysBodyApplyImpulse(NGBodyHandle body, fixed ix, fixed iy);

/**
 * Test if two bodies are colliding.
 * @param a First body handle
 * @param b Second body handle
 * @param[out] out Collision info (can be NULL)
 * @return 1 if colliding, 0 otherwise
 */
u8 NGPhysTestCollision(NGBodyHandle a, NGBodyHandle b, NGCollision *out);
/** @} */

/** @} */ /* end of physics group */

#endif /* NG_PHYSICS_H */
