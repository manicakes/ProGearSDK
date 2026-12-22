/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file sdk_internal.h
 * @brief Internal declarations shared between SDK modules.
 *
 * This header is NOT part of the public API. It contains declarations for
 * functions that need to be called across module boundaries within the SDK
 * implementation, but should not be exposed to users.
 *
 * All functions here use the _NG prefix to indicate internal use.
 */

#ifndef NG_SDK_INTERNAL_H
#define NG_SDK_INTERNAL_H

#include <ng_types.h>
#include "actor.h"
#include "parallax.h"
#include "tilemap.h"

/* ------------------------------------------------------------------------ */
/* Shared utilities                                                         */
/* ------------------------------------------------------------------------ */

/** Set a bit in a 256-bit palette bitmask (32 bytes, indexed by palette ID) */
static inline void _NGPaletteMaskSet(u8 *mask, u8 palette) {
    mask[palette >> 3] |= (u8)(1 << (palette & 7));
}

/* ------------------------------------------------------------------------ */
/* Camera internals                                                         */
/* ------------------------------------------------------------------------ */

/** Get camera X position with shake offset applied (for rendering) */
fixed NGCameraGetRenderX(void);

/** Get camera Y position with shake offset applied (for rendering) */
fixed NGCameraGetRenderY(void);

/* ------------------------------------------------------------------------ */
/* Graphic system internals                                                 */
/* ------------------------------------------------------------------------ */

/** Initialize graphics system (called by scene init) */
void NGGraphicSystemInit(void);

/** Draw all active graphics in layer/z-order (called by scene draw) */
void NGGraphicSystemDraw(void);

/** Reset graphics system, destroying all graphics (called on scene reset) */
void NGGraphicSystemReset(void);

/** Peak sprites on any scanline, and which scanline (for NGDebug) */
void _NGGraphicPeakSpriteLoad(u16 *out_peak, u16 *out_line);

/** Frame-budget sampling hooks, called by the engine each frame */
void _NGDebugFrameStart(void);
void _NGDebugFrameEnd(void);

/** VBlanks since the current engine frame began (0 while it is on time). */
u16 _NGEngineElapsedVBlanks(void);

/** Hide (paused=1) or restore (paused=0) graphics marked NG_PAUSE_HIDE */
void _NGGraphicApplyPause(u8 paused);

/* ------------------------------------------------------------------------ */
/* Actor internals                                                          */
/* ------------------------------------------------------------------------ */

/** Initialize the actor subsystem (called by scene init) */
void _NGActorSystemInit(void);

/** Update all actors (animation, etc.) */
void _NGActorSystemUpdate(void);

/** Sync actor state to graphics hardware */
void _NGActorSyncGraphics(void);

/** Collect palette indices used by actors into a bitmask */
void _NGActorCollectPalettes(u8 *palette_mask);

/** Visual asset backing an actor, or NULL */
const NGVisualAsset *_NGActorGetAsset(NGActorHandle actor);

/** Frame index within the actor's current animation */
u16 _NGActorGetAnimFrame(NGActorHandle actor);

/** Absolute frame index into the asset's frame list */
u16 _NGActorGetAbsoluteFrame(NGActorHandle actor);

/** Horizontal flip state (1 = mirrored) */
u8 _NGActorGetHFlip(NGActorHandle actor);

/** Vertical flip state (1 = mirrored) */
u8 _NGActorGetVFlip(NGActorHandle actor);

/** Snapshot of actor fields needed for hitbox / debug box resolution in one lookup */
typedef struct {
    const NGVisualAsset *asset;
    const NGFrameBoxes *fb;
    s16 origin_x;
    s16 origin_y;
    s16 width_px;
    s16 height_px;
    u8 h_flip;
    u8 v_flip;
} NGActorBoxSnap;

/** Resolve actor handle once and populate box snapshot if any requested kind is present */
u8 _NGActorGetBoxSnap(NGActorHandle actor, u8 kinds, NGActorBoxSnap *out);

/** Destroy all active actors (called by NGSceneReset) */
void _NGActorDestroyAll(void);

/* ------------------------------------------------------------------------ */
/* Parallax internals                                                       */
/* ------------------------------------------------------------------------ */

/** Initialize the parallax subsystem (called by scene init) */
void _NGParallaxSystemInit(void);

/** Sync parallax state to graphics hardware */
void _NGParallaxSyncGraphics(void);

/** Collect palette indices used by parallax layers into a bitmask */
void _NGParallaxCollectPalettes(u8 *palette_mask);

/** Destroy all active parallax layers (called by NGSceneReset) */
void _NGParallaxDestroyAll(void);

/* ------------------------------------------------------------------------ */
/* Tilemap internals                                                        */
/* ------------------------------------------------------------------------ */

/** Initialize the tilemap subsystem (called by scene init) */
void _NGTilemapSystemInit(void);

/** Sync tilemap state to graphics hardware */
void _NGTilemapSyncGraphics(void);

/** Collect palette indices used by tilemaps into a bitmask */
void _NGTilemapCollectPalettes(u8 *palette_mask);

/** Destroy all active tilemaps (called by NGSceneReset) */
void _NGTilemapDestroyAll(void);

#endif /* NG_SDK_INTERNAL_H */
