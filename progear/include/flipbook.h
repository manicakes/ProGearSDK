/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file flipbook.h
 * @brief Zero-decompression C-ROM flipbook streamer for high-framerate FMV/VFX.
 *
 * Exploits NeoGeo's huge direct-mapped C-ROM address space: streams multi-frame
 * full-size animations at up to 60 FPS by switching pre-packed SCB1 tile frames
 * on an NGGraphic only when the active frame advances — zero CPU decompression,
 * zero RAM framebuffers.
 */

#ifndef NG_FLIPBOOK_H
#define NG_FLIPBOOK_H

#include <ng_types.h>
#include <visual.h>

struct NGGraphic;

/**
 * @defgroup flipbook C-ROM Flipbook Streamer
 * @ingroup sdk
 * @brief High-framerate multi-frame C-ROM animation streaming.
 * @{
 */

/** Flipbook playback wrap modes */
typedef enum NGFlipbookMode {
    NG_FLIPBOOK_LOOP = 0,    /**< Loop seamlessly from last frame back to 0 */
    NG_FLIPBOOK_ONCE = 1,    /**< Play once and clamp on final frame */
    NG_FLIPBOOK_PINGPONG = 2 /**< Reverse direction cleanly at both endpoints */
} NGFlipbookMode;

/** C-ROM flipbook streamer state */
typedef struct NGFlipbook {
    struct NGGraphic *graphic; /**< Optional bound NGGraphic (auto-updates SCB1) */
    const NGVisualAsset *asset;
    u16 frame_count;   /**< Total frames in asset (>= 1) */
    u16 current_frame; /**< Current integer frame index */
    u16 accum_8_8;     /**< Fractional frame accumulator (8.8 fixed) */
    u16 speed_8_8;     /**< Frames per tick in 8.8 fixed (256 = 60 FPS, 128 = 30 FPS) */
    s8 direction;      /**< +1 forward, -1 reverse (ping-pong) */
    u8 mode;           /**< NGFlipbookMode */
    u8 playing;        /**< 1 = playing, 0 = paused */
    u8 finished;       /**< 1 = reached end in NG_FLIPBOOK_ONCE mode */
} NGFlipbook;

/**
 * Initialize a C-ROM flipbook streamer.
 * @param fb        Flipbook instance
 * @param graphic   Target NGGraphic (or NULL for standalone frame tracking)
 * @param asset     Multi-frame visual asset in C-ROM (frame_count >= 1)
 * @param speed_8_8 Playback speed in 8.8 fixed frames/tick (256 = 60 FPS, 128 = 30 FPS)
 * @param mode      NG_FLIPBOOK_LOOP, NG_FLIPBOOK_ONCE, or NG_FLIPBOOK_PINGPONG
 */
void NGFlipbookInit(NGFlipbook *fb, struct NGGraphic *graphic, const NGVisualAsset *asset,
                    u16 speed_8_8, NGFlipbookMode mode);

/** Set playback speed in 8.8 fixed frames per tick (256 = 1 frame/tick = 60 FPS). */
void NGFlipbookSetSpeed(NGFlipbook *fb, u16 speed_8_8);

/** Pause or resume flipbook streaming. */
void NGFlipbookSetPlaying(NGFlipbook *fb, u8 playing);

/** Jump immediately to a specific frame index (clamped to valid range). */
void NGFlipbookSeek(NGFlipbook *fb, u16 frame);

/**
 * Advance flipbook by one game tick. Updates bound NGGraphic SCB1 only when
 * the integer frame changes.
 * @return 1 if the integer frame changed this tick, 0 otherwise
 */
u8 NGFlipbookUpdate(NGFlipbook *fb);

/** Get the current integer frame index. */
static inline u16 NGFlipbookGetFrame(const NGFlipbook *fb) {
    return fb ? fb->current_frame : 0;
}

/** Return 1 if an NG_FLIPBOOK_ONCE stream has reached its final frame. */
static inline u8 NGFlipbookIsFinished(const NGFlipbook *fb) {
    return fb ? fb->finished : 1;
}

/** @} */

#endif /* NG_FLIPBOOK_H */
