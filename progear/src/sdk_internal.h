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

#include <ng_log.h>
#include <ng_types.h>
#include <ng_math.h>
#include "actor.h"
#include "graphic.h"
#include "hitbox.h"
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
/* Lighting internals                                                       */
/* ------------------------------------------------------------------------ */

/** Palettes that came into use, a bit each, and a flag that there are some */
extern u8 _ng_lighting_new_palettes[32];
extern u8 _ng_lighting_new;

/** Read palettes that came into use. Call in VBlank, after the palette flush. */
void _NGLightingCapture(void);

/** Time that palettes will take in the next VBlank, for NGVramQReserve() */
u16 _NGLightingVBlankCost(void);

/** Set the bits of all palettes that graphics of the scene use */
void _NGGraphicCollectPalettes(u8 *palette_mask);

/* ------------------------------------------------------------------------ */
/* Camera internals                                                         */
/* ------------------------------------------------------------------------ */

/**
 * What the camera shows, in whole pixels and with shake applied.
 *
 * Everything in the scene is placed relative to this. Rounding the camera once
 * keeps actors, terrain and backdrops from moving against each other by a pixel.
 */
typedef struct {
    s16 x;
    s16 y;
    s16 shake_x;
    s16 shake_y;
    u16 scale;
    u16 plan_scale; /**< Lowest scale until the current zoom ends */
} NGCameraView;

void _NGCameraGetView(NGCameraView *view);

static inline u8 _NGCameraViewEqual(const NGCameraView *a, const NGCameraView *b) {
    return a->x == b->x && a->y == b->y && a->shake_x == b->shake_x && a->shake_y == b->shake_y &&
           a->scale == b->scale && a->plan_scale == b->plan_scale;
}

/** A distance in the scene as a distance on screen */
static inline s16 _NGScalePixels(s16 pixels, u16 scale) {
    return (scale == 256) ? pixels : (s16)(NGMuls16(pixels, (s16)scale) >> 8);
}

/** The same for a scale of 192, which is NG_CAM_SCALE_75 */
static inline s16 _NGScalePixels75(s16 pixels) {
    return (s16)(pixels - ((s16)(pixels + 3) >> 2));
}

/* ------------------------------------------------------------------------ */
/* Graphic system internals                                                 */
/* ------------------------------------------------------------------------ */

/** Take RAM for this many graphics */
void _NGGraphicSystemReserve(u8 count);

/** Initialize graphics system (called by scene init) */
void NGGraphicSystemInit(void);

/**
 * Tell a graphic that a raster effect moves its lines. If it is 512 pixels wide, it
 * keeps all of its columns on screen then, wherever it is: each line is a loop.
 */
void _NGGraphicSetLineEffect(NGGraphic *g, u8 on);

/** Queue the VRAM writes for all graphics that changed */
void NGGraphicSystemDraw(void);

/** Counts how often the adjustment of colors has changed */
extern u8 _ng_lighting_version;

/** Set by NGRasterInit(), so that games without raster effects do not link them */
extern void (*_ng_raster_update)(void);
extern void (*_ng_raster_clear)(void);
/** The command list that runs is that of the raster effects */
extern u8 _ng_raster_active;

/** Expect the graphic to be scaled down this far, so it gets enough sprites at once */
void _NGGraphicPlanScale(NGGraphic *g, u16 scale);

/** Reset graphics system, destroying all graphics (called on scene reset) */
void NGGraphicSystemReset(void);

/** Peak sprites on any scanline, and which scanline (for NGDebug) */
void _NGGraphicPeakSpriteLoad(u16 *out_peak, u16 *out_line);

/** Frame-budget sampling hooks, called by the engine each frame */
void _NGDebugFrameStart(void);
void _NGDebugFrameEnd(void);
void _NGDebugUploaded(void);
void _NGDebugEngineStart(void);

/** VBlanks since the current engine frame began (0 while it is on time). */
u16 _NGEngineElapsedVBlanks(void);

/** Hide (paused=1) or restore (paused=0) graphics marked NG_PAUSE_HIDE */
void _NGGraphicApplyPause(u8 paused);

/* ------------------------------------------------------------------------ */
/* Actor internals                                                          */
/* ------------------------------------------------------------------------ */

/** Take RAM for this many actors */
void _NGActorSystemReserve(u8 count);

/** The same for what NGCombatStrike() remembers */
void _NGHitSystemReserve(u8 actors);

/** Initialize the actor subsystem (called by scene init) */
void _NGActorSystemInit(void);

/** Update all actors (animation, etc.) */
void _NGActorSystemUpdate(void);

/** Sync actor state to graphics hardware */
void _NGActorSyncGraphics(void);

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
    s16 width_px; /* At full scale */
    s16 height_px;
    u16 scale_x;
    u16 scale_y;
    u8 h_flip;
    u8 v_flip;
} NGActorBoxSnap;

/** World rectangle of a box. Its edges are scaled, so that boxes that touch still do. */
static inline void _NGResolveBox(const NGActorBoxSnap *snap, const NGBox *b, NGRect *out) {
    s16 left = snap->h_flip ? (s16)(snap->width_px - b->x - (s16)b->w) : b->x;
    s16 top = snap->v_flip ? (s16)(snap->height_px - b->y - (s16)b->h) : b->y;
    s16 right = (s16)(left + (s16)b->w);
    s16 bottom = (s16)(top + (s16)b->h);
    if ((snap->scale_x & snap->scale_y) != 256) {
        left = _NGScalePixels(left, snap->scale_x);
        right = _NGScalePixels(right, snap->scale_x);
        top = _NGScalePixels(top, snap->scale_y);
        bottom = _NGScalePixels(bottom, snap->scale_y);
    }
    out->x = (s16)(snap->origin_x + left);
    out->y = (s16)(snap->origin_y + top);
    out->w = (u16)(right - left);
    out->h = (u16)(bottom - top);
}

/** Resolve actor handle once and populate box snapshot if any requested kind is present */
u8 _NGActorGetBoxSnap(NGActorHandle actor, u8 kinds, NGActorBoxSnap *out);

/** Destroy all active actors (called by NGSceneReset) */
void _NGActorDestroyAll(void);

/* ------------------------------------------------------------------------ */
/* Physics internals                                                        */
/* ------------------------------------------------------------------------ */

/** Free the built-in world. Weak: NULL in a game without physics */
void _NGPhysReset(void) __attribute__((weak));

/* ------------------------------------------------------------------------ */
/* Parallax internals                                                       */
/* ------------------------------------------------------------------------ */

/** Initialize the parallax subsystem (called by scene init) */
void _NGParallaxSystemInit(void);

/** Sync parallax state to graphics hardware */
void _NGParallaxSyncGraphics(void);

/** Destroy all active parallax layers (called by NGSceneReset) */
void _NGParallaxDestroyAll(void);

/* ------------------------------------------------------------------------ */
/* Tilemap internals                                                        */
/* ------------------------------------------------------------------------ */

/** Initialize the tilemap subsystem (called by scene init) */
void _NGTilemapSystemInit(void);

/** Sync tilemap state to graphics hardware */
void _NGTilemapSyncGraphics(void);

/** Destroy all active tilemaps (called by NGSceneReset) */
void _NGTilemapDestroyAll(void);

#endif /* NG_SDK_INTERNAL_H */
