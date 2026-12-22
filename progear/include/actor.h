/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file actor.h
 * @brief Scene actor management with generational handles, scaling, and animation events.
 */

#ifndef NG_ACTOR_H
#define NG_ACTOR_H

#include <ng_types.h>
#include <ng_math.h>
#include <visual.h>
#include <graphic.h>

/**
 * @defgroup actor Actor System
 * @ingroup sdk
 * @brief Game objects with position, anchor, scale, animation, and appearance.
 * @{
 */

/** @name Constants */
/** @{ */

#define NG_ACTOR_MAX            64     /**< Actors, unless NGEngineInitWith() says more */
#define NG_ACTOR_WIDTH_INFINITE 0xFFFF /**< Infinite width value */
#define NG_ACTOR_INVALID        NG_INVALID_HANDLE /**< Invalid actor handle */
/** @} */

/** @name Types */
/** @{ */

/** Generational actor handle (index + non-zero generation) */
typedef NGHandle NGActorHandle;

/**
 * Callback invoked when an actor's animation advances to a new step.
 * @param actor     Actor handle
 * @param anim_idx  Active animation index
 * @param step      Step index within the animation (0..frame_count-1)
 * @param abs_frame Resolved visual frame index in the asset
 * @param user_data Caller-provided context pointer
 */
typedef void (*NGActorFrameCallback)(NGActorHandle actor, u8 anim_idx, u16 step, u16 abs_frame,
                                     void *user_data);

/**
 * The point within an actor's frame that its position refers to.
 */
typedef enum {
    NG_ANCHOR_TOP_LEFT = 0,
    NG_ANCHOR_TOP = 1,
    NG_ANCHOR_TOP_RIGHT = 2,
    NG_ANCHOR_LEFT = 3,
    NG_ANCHOR_CENTER = 4,
    NG_ANCHOR_RIGHT = 5,
    NG_ANCHOR_BOTTOM_LEFT = 6,
    NG_ANCHOR_BOTTOM = 7,
    NG_ANCHOR_BOTTOM_RIGHT = 8
} NGAnchor;
/** @} */

/** @name Lifecycle */
/** @{ */

/**
 * Create an actor from a visual asset at its native dimensions.
 * @param asset Visual asset to use
 * @return Actor handle, or NG_ACTOR_INVALID if no slots available
 */
NGActorHandle NGActorCreate(const NGVisualAsset *asset);

/**
 * Create an actor with explicit tiled/clipped display dimensions.
 * @param asset  Visual asset to use
 * @param width  Display width in pixels (0 = asset width)
 * @param height Display height in pixels (0 = asset height, max 512)
 * @return Actor handle, or NG_ACTOR_INVALID if no slots available
 */
NGActorHandle NGActorCreateSized(const NGVisualAsset *asset, u16 width, u16 height);

/** Add actor to the scene at (x, y) with render order z. */
void NGActorAddToScene(NGActorHandle actor, fixed x, fixed y, u8 z);

/** Remove actor from scene (can re-add later). */
void NGActorRemoveFromScene(NGActorHandle actor);

/** Destroy actor and invalidate its generational handle. */
void NGActorDestroy(NGActorHandle actor);

/** Check whether an actor handle is still live (not destroyed or invalid). */
u8 NGActorIsValid(NGActorHandle actor);
/** @} */

/** @name Anchor & Depth */
/** @{ */

void NGActorSetAnchor(NGActorHandle actor, NGAnchor anchor);
void NGActorSetAnchorPixels(NGActorHandle actor, s16 x, s16 y);
NGPoint NGActorGetAnchorPixels(NGActorHandle actor);

/**
 * Derive the actor's z-order each frame from its anchor's screen Y coordinate
 * (quantized into bands for stable overlap). Pairs cleanly with NG_ANCHOR_BOTTOM
 * so actors of any height sort accurately by their feet.
 */
void NGActorSetDepthFromY(NGActorHandle actor, u8 enabled);
/** @} */

/** @name Position & Scale */
/** @{ */

void NGActorSetPos(NGActorHandle actor, fixed x, fixed y);
void NGActorSetPosAnchored(NGActorHandle actor, fixed x, fixed y, NGAnchor anchor);
void NGActorMove(NGActorHandle actor, fixed dx, fixed dy);
void NGActorSetZ(NGActorHandle actor, u8 z);

/**
 * Set per-actor hardware squash & stretch scale (256 = 1.0x, 128 = 0.5x).
 * Combines multiplicatively with camera zoom and scales around the actor's anchor.
 */
void NGActorSetScale(NGActorHandle actor, u16 scale_x, u16 scale_y);

/** Set which render priority band this actor renders in. */
void NGActorSetLayer(NGActorHandle actor, NGGraphicLayer layer);

NGVec2 NGActorGetPos(NGActorHandle actor);
fixed NGActorGetX(NGActorHandle actor);
fixed NGActorGetY(NGActorHandle actor);
u8 NGActorGetZ(NGActorHandle actor);
struct NGGraphic *NGActorGetGraphic(NGActorHandle actor);
/** @} */

/** @name Attachments */
/** @{ */

/**
 * Make an actor follow another one: a weapon in a hand, a shadow, a rider.
 *
 * The child takes over the parent's position, flips, scale, layer, visibility and
 * place in the scene. Its own flips, scale and visibility add to those of the
 * parent, and a flip mirrors it around its anchor. Give the child the anchor by
 * which it is held, for example the handle of a sword.
 *
 * Until NGActorDetach() the functions that set position, z, layer or depth of the
 * child and those that add it to the scene or remove it have no effect. Destroying the parent also destroys the child. To move the
 * child with the frames of an animation, call this again with other offsets, for
 * example from the parent's frame callback.
 *
 * @param child  Actor that follows. It does not have to be in the scene yet
 * @param parent Actor to follow, which may itself be attached to another one
 * @param dx     Offset from the parent's position in pixels, for a parent at full
 *               scale that is not flipped
 * @param dy     Same for Y
 * @param dz     Added to the parent's z, for example 1 for in front of it
 * @return 1, or 0 if a handle is invalid or the parent follows the child
 */
u8 NGActorAttach(NGActorHandle child, NGActorHandle parent, s16 dx, s16 dy, s8 dz);

struct NGBody;

/**
 * Make an actor follow a physics body.
 *
 * The body's position is its center, which fits actors with NG_ANCHOR_CENTER.
 * When the body is destroyed the actor stays where it is. Detach the actor
 * before you give back the memory of a world that you allocated yourself.
 *
 * @param actor Actor to move
 * @param body  Body from NGPhysBodyCreate...()
 * @param dx    Offset from the body's position in pixels
 * @param dy    Same for Y
 * @return 1, or 0 if the actor or the body is invalid
 */
u8 NGActorAttachBody(NGActorHandle actor, const struct NGBody *body, s16 dx, s16 dy);

/**
 * Stop following. The actor stays where it is and as it looks: flips and scale that
 * it had from its parent are its own now.
 */
void NGActorDetach(NGActorHandle actor);

/** The actor that this one follows, or NG_ACTOR_INVALID. */
NGActorHandle NGActorGetParent(NGActorHandle actor);
/** @} */

/** @name Animation */
/** @{ */

/** Switch to animation by index (resumes playback; no-op if already active). */
void NGActorSetAnim(NGActorHandle actor, u8 anim_index);

/** Switch to animation by name. Returns 1 if found, 0 otherwise. */
u8 NGActorSetAnimByName(NGActorHandle actor, const char *name);

/** Restart the current animation from step 0 and resume playback. */
void NGActorAnimRestart(NGActorHandle actor);

/** Resume automatic animation playback. */
void NGActorAnimPlay(NGActorHandle actor);

/** Pause automatic animation playback on the current frame. */
void NGActorAnimPause(NGActorHandle actor);

/**
 * Scale animation playback speed (256 = 1.0x, 512 = 2.0x, 128 = 0.5x).
 * @param actor       Actor handle
 * @param speed_scale Fixed 8.8 speed multiplier (0 = paused)
 */
void NGActorSetAnimSpeed(NGActorHandle actor, u16 speed_scale);

/** Register a callback fired whenever an animation advances to a new frame. */
void NGActorSetFrameCallback(NGActorHandle actor, NGActorFrameCallback cb, void *user_data);

/** Set a specific visual frame directly and pause automatic animation playback. */
void NGActorSetFrame(NGActorHandle actor, u16 frame);

/** Check if a non-looping animation has been shown to the end of its last frame. */
u8 NGActorAnimDone(NGActorHandle actor);
/** @} */

/** @name Appearance */
/** @{ */

/**
 * Show or hide an actor. It stays where it is, and its boxes still count. While it is hidden,
 * an animation that loops stands still, unless there is a frame callback.
 */
void NGActorSetVisible(NGActorHandle actor, u8 visible);
void NGActorSetPalette(NGActorHandle actor, u8 palette);
void NGActorSetHFlip(NGActorHandle actor, u8 flip);
void NGActorSetVFlip(NGActorHandle actor, u8 flip);
void NGActorSetScreenSpace(NGActorHandle actor, u8 enabled);

/**
 * Let the actor flicker, in turn with others, while a line has more than the 96
 * sprites that the hardware draws. Otherwise those in front disappear, whatever
 * they are. See NGGraphicSetFlicker().
 */
void NGActorSetFlicker(NGActorHandle actor, u8 enabled);
/** @} */

/** @name Audio */
/** @{ */

void NGActorPlaySfx(NGActorHandle actor, u8 sfx_index);
/** @} */

/** @} */ /* end of actor group */

#endif /* NG_ACTOR_H */
