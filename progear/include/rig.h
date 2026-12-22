/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file rig.h
 * @brief Articulated skeletal FK/IK solver and Verlet physics chain engine.
 *
 * Enables multi-jointed Treasure / Alien Soldier-style bosses, articulated
 * mecha limbs, and fluid Verlet tails/capes/whips at locked 60 FPS on 68000:
 * - Hierarchical forward kinematics (NGRig) with per-part SCB2 squash/stretch
 * - Analytical 2-bone inverse kinematics (NGRigSolveIK2) with zero floats
 * - Fixed-point 12.4 Verlet rope/tail simulation (NGVerletChain)
 * - Direct zero-overhead batch rendering via NGSpriteBatchPushScaled
 */

#ifndef NG_RIG_H
#define NG_RIG_H

#include <ng_math.h>
#include <ng_types.h>

/**
 * @defgroup rig Skeletal Rig & Verlet Physics
 * @ingroup sdk
 * @brief Articulated FK/IK multi-part sprites and Verlet chains.
 * @{
 */

#define NG_RIG_MAX_PARTS     24   /**< Max articulated parts in one NGRig */
#define NG_RIG_NO_PARENT     -1   /**< Parent index for root-attached parts */
#define NG_VERLET_MAX_NODES  16   /**< Max nodes in one NGVerletChain */
#define NG_VERLET_MAX_LENGTH 1000 /**< Max length of a chain at rest (pixels) */
#define NG_VERLET_SHIFT      4    /**< 12.4 fixed-point subpixel shift (16 units/px) */

/** Single articulated sprite part in a hierarchical rig */
typedef struct NGRigPart {
    s8 parent;           /**< Parent part index, or NG_RIG_NO_PARENT (-1) */
    u8 visible;          /**< Non-zero to draw in NGRigDrawBatch */
    angle_t angle;       /**< Local angle (0..255 = 0..360 deg) */
    u8 inherit_rot;      /**< 1: add parent's world_angle, 0: world-space angle */
    s16 length;          /**< Distance offset along world_angle from parent pivot (px) */
    s16 local_x;         /**< Fixed X offset from parent pivot (px) */
    s16 local_y;         /**< Fixed Y offset from parent pivot (px) */
    u32 scb1_entry;      /**< Pre-packed 32-bit SCB1 entry for 16x16 sprite */
    u8 palette;          /**< Palette index (0-255) */
    u8 shrink_h;         /**< Horizontal shrink (0..15, 15 = full 16px) */
    u8 shrink_v;         /**< Vertical shrink (0..255, 255 = full 16px) */
    u8 _pad;             /**< Alignment padding */
    s16 world_x;         /**< Computed world X center (pixels) */
    s16 world_y;         /**< Computed world Y center (pixels) */
    angle_t world_angle; /**< Computed world angle */
    u8 _pad2;            /**< Alignment padding */
} NGRigPart;

/** Hierarchical multi-part sprite skeleton */
typedef struct NGRig {
    NGRigPart parts[NG_RIG_MAX_PARTS];
    u8 count;
} NGRig;

/** Single Verlet integration node (12.4 fixed-point, relative to the chain's origin) */
typedef struct NGVerletNode {
    s16 x;     /**< Current X (px << 4) */
    s16 y;     /**< Current Y (px << 4) */
    s16 old_x; /**< Previous X (px << 4) */
    s16 old_y; /**< Previous Y (px << 4) */
} NGVerletNode;

/** Verlet rope / tail / cape chain */
typedef struct NGVerletChain {
    NGVerletNode nodes[NG_VERLET_MAX_NODES];
    s16 origin_x;  /**< World position (pixels) that nodes are relative to. It moves */
    s16 origin_y;  /**< with the head, see NGVerletGetNode() */
    u8 count;      /**< Active node count (2..NG_VERLET_MAX_NODES) */
    u8 iterations; /**< Constraint relaxation iterations per update (default 2) */
    s16 seg_len;   /**< Rest distance between adjacent nodes (px << 4) */
    s16 gravity_y; /**< Downward acceleration per frame (12.4 fixed) */
    s16 wind_x;    /**< Horizontal force per frame (12.4 fixed) */
    u8 damping;    /**< Velocity retention numerator out of 16 (default 15) */
    u8 _pad;       /**< Alignment padding */
} NGVerletChain;

/** @name Forward Kinematics (NGRig) */
/** @{ */

/** Initialize an empty skeletal rig. */
void NGRigInit(NGRig *rig);

/**
 * Append a new part to the rig (parent must already exist with lower index).
 * @param rig        Rig to modify
 * @param parent     Parent part index, or NG_RIG_NO_PARENT (-1) for root
 * @param length     Offset distance along world_angle from parent (pixels)
 * @param scb1_entry Pre-packed 32-bit SCB1 tile entry (e.g. asset->tilemap[0])
 * @param palette    Palette index (0-255)
 * @return New part index (0..NG_RIG_MAX_PARTS-1), or -1 if full
 */
s8 NGRigAddPart(NGRig *rig, s8 parent, s16 length, u32 scb1_entry, u8 palette);

/** Set a part's fixed local pixel offset from its parent pivot. */
void NGRigSetPartOffset(NGRig *rig, u8 part, s16 local_x, s16 local_y);

/** Set a part's rotation angle and whether it inherits its parent's rotation. */
void NGRigSetPartAngle(NGRig *rig, u8 part, angle_t angle, u8 inherit_rot);

/** Set a part's independent hardware SCB2 shrink (squash & stretch). */
void NGRigSetPartScale(NGRig *rig, u8 part, u8 shrink_h, u8 shrink_v);

/** Set a part's tile entry and palette. */
void NGRigSetPartTile(NGRig *rig, u8 part, u32 scb1_entry, u8 palette);

/**
 * Compute world positions and angles for all parts in one O(N) pass.
 * @param rig    Rig to solve
 * @param root_x World X origin of root pivot (pixels)
 * @param root_y World Y origin of root pivot (pixels)
 */
void NGRigUpdate(NGRig *rig, s16 root_x, s16 root_y);

/**
 * Render all visible parts via NGSpriteBatchPushScaled (centered on world_x/y).
 * @param rig   Updated rig
 * @param cam_x Camera left X offset (pixels, 0 for screen space)
 * @param cam_y Camera top Y offset (pixels, 0 for screen space)
 */
void NGRigDrawBatch(const NGRig *rig, s16 cam_x, s16 cam_y);

/** @} */

/** @name Inverse Kinematics */
/** @{ */

/**
 * Analytical 2-bone inverse kinematics solver (zero floats, single DIVU.W).
 * Computes world-space angles for an upper limb (len1) and lower limb (len2)
 * so the tip reaches as close as possible to (target_x, target_y).
 *
 * @param root_x   Shoulder/base world X (pixels)
 * @param root_y   Shoulder/base world Y (pixels)
 * @param target_x Goal world X (pixels)
 * @param target_y Goal world Y (pixels)
 * @param len1     Upper segment length (pixels, > 0)
 * @param len2     Lower segment length (pixels, > 0)
 * @param bend_dir Elbow bend direction (+1 clockwise, -1 counter-clockwise)
 * @param out_a1   Output: world angle of upper segment (root -> elbow)
 * @param out_a2   Output: world angle of lower segment (elbow -> target)
 */
void NGRigSolveIK2(s16 root_x, s16 root_y, s16 target_x, s16 target_y, s16 len1, s16 len2,
                   s8 bend_dir, angle_t *out_a1, angle_t *out_a2);

/** @} */

/** @name Verlet Physics Chain */
/** @{ */

/**
 * Initialize a Verlet chain hanging downward from (start_x, start_y).
 * @param chain       Chain to initialize
 * @param count       Number of nodes (clamped to 2..NG_VERLET_MAX_NODES)
 * @param start_x     Initial head X (pixels)
 * @param start_y     Initial head Y (pixels)
 * @param seg_len_px  Rest distance between consecutive nodes (pixels). The whole chain can be
 *                    up to NG_VERLET_MAX_LENGTH long, longer segments are shortened.
 * @param gravity_12_4 Downward gravity per frame in 12.4 fixed (e.g. 4 = 0.25 px/f^2)
 */
void NGVerletInit(NGVerletChain *chain, u8 count, s16 start_x, s16 start_y, u8 seg_len_px,
                  s16 gravity_12_4);

/**
 * Pin node 0 (the head) to a world pixel position.
 * The rest of the chain follows with the next updates. If the head jumps further
 * than NG_VERLET_MAX_LENGTH, the whole chain moves with it.
 */
void NGVerletPinHead(NGVerletChain *chain, s16 x_px, s16 y_px);

/**
 * Get the world position of a node, to attach something to it.
 * @param chain Verlet chain
 * @param node  Node (0 = head)
 * @param x_px  Receives X (pixels)
 * @param y_px  Receives Y (pixels)
 */
void NGVerletGetNode(const NGVerletChain *chain, u8 node, s16 *x_px, s16 *y_px);

/** Apply an instantaneous velocity impulse to all free nodes (12.4 fixed). */
void NGVerletImpulse(NGVerletChain *chain, s16 vx_12_4, s16 vy_12_4);

/** Advance Verlet integration and relax distance constraints for one frame. */
void NGVerletUpdate(NGVerletChain *chain);

/**
 * Render chain nodes 1..count-1 via NGSpriteBatchPushScaled with smooth taper.
 * @param chain         Simulated Verlet chain
 * @param cam_x         Camera left X offset (pixels)
 * @param cam_y         Camera top Y offset (pixels)
 * @param body_tile     Pre-packed SCB1 entry for body segments
 * @param body_pal      Palette index for body segments
 * @param tip_tile      Pre-packed SCB1 entry for the terminal tip node
 * @param tip_pal       Palette index for the terminal tip node
 * @param head_shrink_h Horizontal shrink (0..15) near head (node 1)
 * @param tail_shrink_h Horizontal shrink (0..15) near tail (final node)
 */
void NGVerletDrawBatch(const NGVerletChain *chain, s16 cam_x, s16 cam_y, u32 body_tile, u8 body_pal,
                       u32 tip_tile, u8 tip_pal, u8 head_shrink_h, u8 tail_shrink_h);

/** @} */
/** @} */

#endif /* NG_RIG_H */
