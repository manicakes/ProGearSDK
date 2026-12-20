/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file scaler3d.h
 * @brief 60 FPS division-free 3D Super-Scaler engine & 360-degree turntable helper.
 *
 * Brings Space Harrier / After Burner-style 3D sprite projection to NeoGeo
 * using a 256-entry ROM 1/z reciprocal LUT (zero runtime divisions), camera
 * banking/roll shear, back-to-front Z-sorting, and direct hardware SCB2 shrink
 * rendering via NGSpriteBatchPushScaled.
 */

#ifndef NG_SCALER3D_H
#define NG_SCALER3D_H

#include <ng_math.h>
#include <ng_types.h>

/**
 * @defgroup scaler3d 3D Super-Scaler Engine
 * @ingroup sdk
 * @brief Division-free perspective projection, Z-sorting, and 360-deg sprite turntables.
 * @{
 */

#define NG_3D_Z_MIN       8   /**< Near clip depth ahead of camera */
#define NG_3D_Z_MAX       255 /**< Far clip depth ahead of camera */
#define NG_3D_MAX_SPRITES 32  /**< Max Z-sorted 3D sprites per frame */

/** 3D Super-Scaler perspective camera */
typedef struct NG3DCamera {
    s16 x;         /**< Camera world X */
    s16 y;         /**< Camera world Y (+Y is UP in 3D space) */
    s32 z;         /**< Camera world Z (forward travel, 32-bit endless track) */
    s16 horizon_y; /**< Screen Y of vanishing point (e.g. 92) */
    s16 center_x;  /**< Screen X of vanishing point (default 160) */
    u16 focal;     /**< Focal length multiplier in 8.8 fixed (256 = standard FOV) */
    s8 roll;       /**< Camera roll/bank shear (-32..+32 tilts horizon & objects) */
    u8 _pad;       /**< Alignment padding */
} NG3DCamera;

/** Projected screen-space result for a single 3D point */
typedef struct NG3DProjected {
    s16 screen_x; /**< Projected center screen X (pixels) */
    s16 screen_y; /**< Projected center screen Y (pixels) */
    u8 shrink_h;  /**< NeoGeo 4-bit H-shrink (0..15) */
    u8 shrink_v;  /**< NeoGeo 8-bit V-shrink (0..255) */
    u16 depth;    /**< Depth dz = wz - cam->z (used for Z-sorting) */
} NG3DProjected;

/** Queued projected sprite inside an NG3DScene */
typedef struct NG3DItem {
    s16 screen_x;   /**< Top-left screen X ready for NGSpriteBatchPushScaled */
    s16 screen_y;   /**< Top-left screen Y ready for NGSpriteBatchPushScaled */
    u32 scb1_entry; /**< Pre-packed 32-bit SCB1 tile entry (with optional H-flip) */
    u16 depth;      /**< Camera-space depth dz (larger = farther) */
    u8 palette;     /**< Palette index (0-255) */
    u8 shrink_h;    /**< 4-bit horizontal shrink (0..15) */
    u8 shrink_v;    /**< 8-bit vertical shrink (0..255) */
    u8 _pad[3];     /**< Power-of-two 16-byte stride padding for fast 68000 indexing */
} NG3DItem;

/** Per-frame back-to-front Z-sorted 3D sprite scene */
typedef struct NG3DScene {
    const NG3DCamera *cam;
    NG3DItem items[NG_3D_MAX_SPRITES];
    u8 order[NG_3D_MAX_SPRITES];
    u8 count;
    u8 _pad;
} NG3DScene;

/** Initialize a 3D camera with sensible defaults (center 160, horizon 92, focal 256). */
void NG3DCameraInit(NG3DCamera *cam, s16 horizon_y);

/**
 * Project a 3D world point using the 256-entry 1/z ROM LUT (zero divisions).
 * @param cam       Active 3D camera
 * @param wx        World X
 * @param wy        World Y (+Y = up above ground)
 * @param wz        World Z (depth)
 * @param scale_256 Object scale multiplier in 8.8 fixed (256 = 1.0x at dz=32)
 * @param out       Output projected coordinates & NeoGeo hardware shrink values
 * @return 1 if visible inside frustum, 0 if clipped/culled
 */
u8 NG3DProject(const NG3DCamera *cam, s16 wx, s16 wy, s32 wz, u16 scale_256, NG3DProjected *out);

/** Begin collecting 3D sprites for the current frame. */
void NG3DSceneBegin(NG3DScene *scene, const NG3DCamera *cam);

/**
 * Project and queue a center-anchored 3D sprite into the scene (auto-culls clipped sprites).
 * @return 1 if queued, 0 if culled or scene full
 */
u8 NG3DScenePush(NG3DScene *scene, s16 wx, s16 wy, s32 wz, u32 scb1_entry, u8 palette,
                 u16 scale_256);

/**
 * Project and queue a ground-anchored (bottom-aligned) 3D sprite such as a pillar,
 * tree, or roadside sign so its base rests firmly at world Y = wy_base and grows
 * smoothly upward as it approaches the camera.
 * @return 1 if queued, 0 if culled or scene full
 */
u8 NG3DScenePushGrounded(NG3DScene *scene, s16 wx, s16 wy_base, s32 wz, u32 scb1_entry, u8 palette,
                         u16 scale_256);

/**
 * Sort queued 3D sprites far-to-near (insertion sort on index table) and
 * submit them to NGSpriteBatchPushScaled so near objects overlap far objects.
 */
void NG3DSceneFlush(NG3DScene *scene);

/**
 * Select frame index and H-flip flag for a 360-degree symmetrical turntable sprite
 * stored as `half_frames` views spanning 0..180 degrees (halves C-ROM tile usage).
 *
 * @param yaw         Object yaw angle (0..255 = 0..360 deg)
 * @param half_frames Number of authored frames covering 0..180 deg (>= 2, e.g. 5 for 8 angles)
 * @param out_frame   Output frame index (0..half_frames-1)
 * @param out_hflip   Output: 1 if hardware H-flip (SCB1 bit 0) should be toggled, 0 otherwise
 */
void NG3DSelectYawFrame(angle_t yaw, u8 half_frames, u8 *out_frame, u8 *out_hflip);

/** @} */

#endif /* NG_SCALER3D_H */
