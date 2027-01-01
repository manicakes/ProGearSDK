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

/** Reserve the tables, or none if the game wants no lighting */
void _NGLightingSystemReserve(u8 wanted);

/** Read palettes that came into use. Call in VBlank, after the palette flush. */
void _NGLightingCapture(void);

/** Upload of a palette, as the number of VRAM words that take the same time */
#define NG_PALETTE_VBLANK_COST 26

/** Time that palettes will take in the next VBlank, for NGVramQReserve() */
u16 _NGLightingVBlankCost(void);

/** Palettes have the colors of another level: the active preset needs those made for it */
void _NGLightingLevelChanged(void);

/** Set the bits of all palettes that graphics of the scene use */
void _NGGraphicCollectPalettes(u8 *palette_mask);

/* ------------------------------------------------------------------------ */
/* Level internals                                                          */
/* ------------------------------------------------------------------------ */

/** Say so if something appears whose colors are not loaded */
#if NG_DEBUG
void _NGLevelCheck(const char *name, const u8 *levels);
#else
#define _NGLevelCheck(name, levels) ((void)0)
#endif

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
/* Zooms on towards the target. Called before the game works on a frame */
void _NGCameraZoom(void);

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

/** Set by the first transition. It is called as long as one runs or covers the screen */
extern void (*_ng_transition_update)(void);
extern u8 _ng_transition_active;

/** The same for lit.c: before the graphics, and at the very end of a frame */
extern void (*_ng_lit_first)(void);
extern void (*_ng_lit_rest)(void);
extern void (*_ng_lit_clear)(void);
extern u8 _ng_lit_active;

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

/** Wait until no finished frame waits for VBlank any more, if the engine works ahead */
void _NGEngineWaitShown(void);

/** Finished frames that were shown */
extern volatile u32 _ng_frames_shown;

/** VBlanks since the current engine frame began (0 while it is on time). */
u16 _NGEngineElapsedVBlanks(void);

/** Lines of the picture and VBlank in a frame. One is 768 cycles of the 68000 */
#define NG_FRAME_LINES 264

/** Lines since the last VBlank began, 0..263 */
u16 _NGEngineLine(void);

/** Lines from this one until the VBlank that the engine frame has to be ready for. If it is
 * late, that is the next one. Ask for the line first. When the engine works ahead, these are the
 * lines that it can lose without having less time for the next frame than usual */
u16 _NGEngineLinesLeft(u16 line);

/**
 * Lines until this frame has to be finished, or the last picture stays for another frame.
 * That is more than _NGEngineLinesLeft() when the engine works one frame ahead.
 * @return 0xFFFF if it does not
 */
u16 _NGEngineLinesToDeadline(u16 line);

/** Lines since _NGEngineLine() was `start`, if it is less than a frame ago */
static inline u16 _NGLinesSince(u16 start, u16 now) {
    return (u16)(now >= start ? now - start : now + NG_FRAME_LINES - start);
}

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

/** The place of an actor in a scene with a ground, in whole pixels */
typedef struct {
    s16 x;
    s16 lane;      /**< Y on the ground, of the one that it is attached to */
    s16 elevation; /**< Above its own Y */
    u8 h_flip;
} NGActorStand;

/** Returns 0 if there is no such actor */
u8 _NGActorGetStand(NGActorHandle actor, NGActorStand *out);

/** See NGSceneSetGround() */
typedef struct {
    s16 top;
    u8 z;
    u8 per_pixel; /**< 0 if there is none */
} NGSceneGround;
extern NGSceneGround _ng_ground;

static inline u8 _NGGroundZ(s16 y) {
    s16 pixels = (s16)(y - _ng_ground.top);
    if (pixels <= 0)
        return _ng_ground.z;
    s32 z = _ng_ground.z + NGMuls16(pixels, _ng_ground.per_pixel);
    return (u8)(z > 255 ? 255 : z);
}

/** Work out the depth of all actors again */
void _NGActorGroundChanged(void);

/** A part of the scene, in whole pixels */
typedef struct {
    s16 left, right, top, bottom;
} NGSceneArea;

typedef struct {
    s16 x, y;
    u8 flip_h, flip_v;
    u8 seen; /**< It is shown, and at least partly in the area */
} NGActorPlace;

/** Where a point of an actor's picture is: dx and dy from its position, before it is mirrored.
 * Returns 0 if there is no such actor. */
u8 _NGActorGetPlace(NGActorHandle actor, s16 dx, s16 dy, const NGSceneArea *area,
                    NGActorPlace *out);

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

/** The picture of a layer, and the part of it that shows */
typedef struct {
    const NGVisualAsset *asset;
    s16 world_x, world_y; /* Of its upper left corner, if the camera is at 0 */
    s16 left, right;      /* Pixels of the picture at the edges of the screen */
    u8 endless;           /* It repeats */
} NGLayerView;

/** Returns 0 if the layer is not in the scene or hidden */
u8 _NGParallaxGetView(NGParallaxHandle layer, NGLayerView *out);

/** Destroy all active parallax layers (called by NGSceneReset) */
void _NGParallaxDestroyAll(void);

/* ------------------------------------------------------------------------ */
/* Tilemap internals                                                        */
/* ------------------------------------------------------------------------ */

/** Initialize the tilemap subsystem (called by scene init) */
void _NGTilemapSystemInit(void);

/** Sync tilemap state to graphics hardware */
void _NGTilemapSyncGraphics(void);

/** The zones that a tilemap was given with NGTilemapSetZonePalettes() */
typedef struct {
    s16 world_x;
    u8 base_pal;
    u8 count;
    u8 width_tiles;
    u8 split_row;
} NGTilemapZones;

/** Returns 0 if the tilemap is not in the scene or has no zones */
u8 _NGTilemapGetZones(NGTilemapHandle tilemap, NGTilemapZones *out);

/** Destroy all active tilemaps (called by NGSceneReset) */
void _NGTilemapDestroyAll(void);

#endif /* NG_SDK_INTERNAL_H */
