/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file graphic.h
 * @brief Sprite-group manager for NeoGeo hardware sprites.
 *
 * NGGraphic owns a rectangular group of NeoGeo hardware sprites and presents it
 * in pixel terms instead of tiles and Sprite Control Block indices. It handles
 * allocating the hardware sprites, uploading tiles, and scaling with the
 * hardware shrink registers. Only what changed is written.
 *
 * Actors, backdrops, terrain, and UI panels are all built on top of NGGraphic,
 * so sprite allocation and the SCB write patterns live in one place.
 *
 * Design notes:
 * - Dimensions are in pixels; the tile/SCB layout is internal.
 * - Hardware sprites are assigned automatically, and only to graphics that are
 *   visible and on screen. Each layer has its own share, see NGSpriteBands.
 * - The columns are chained in hardware, so moving a graphic of any width costs
 *   two register writes.
 * - Graphics wider than 512 pixels only use sprites for the part on screen.
 * - A graphic that does not change costs no time.
 *
 * @section usage Basic Usage
 * @code
 * // Create a graphic
 * NGGraphicConfig cfg = {
 *     .width = 64,
 *     .height = 64,
 *     .tile_mode = NG_GRAPHIC_TILE_REPEAT,
 *     .layer = NG_GRAPHIC_LAYER_ENTITY
 * };
 * NGGraphic *g = NGGraphicCreate(&cfg);
 *
 * // Set source from visual asset
 * NGGraphicSetSource(g, &NGVisualAsset_Player, palette);
 *
 * // Position and the system handles rendering
 * NGGraphicSetPosition(g, screen_x, screen_y);
 * @endcode
 *
 * NGEngineFrameEnd() works out what changed and queues it (see ng_vramq.h). The
 * next NGEngineFrameStart() uploads it in VBlank.
 */

#ifndef NG_GRAPHIC_H
#define NG_GRAPHIC_H

#include <ng_types.h>
#include <visual.h>

/**
 * @defgroup graphic Graphics API
 * @ingroup sdk
 * @brief NeoGeo sprite-group management.
 * @{
 */

/** @name Types and Enums */
/** @{ */

/** Graphics that can be active at the same time, unless NGEngineInitWith() says more */
#define NG_GRAPHIC_MAX 64

/** Scale value representing 1.0x (no scaling) */
#define NG_GRAPHIC_SCALE_ONE 256

/** Opaque graphic handle */
typedef struct NGGraphic NGGraphic;

/**
 * Tile mapping mode.
 * Determines how source pixels map to display dimensions.
 */
typedef enum {
    /** Clip at source bounds (no repeat) */
    NG_GRAPHIC_TILE_CLIP,
    /** Repeat/tile source when display exceeds source size */
    NG_GRAPHIC_TILE_REPEAT,
    /** 9-slice stretching for resizable UI panels */
    NG_GRAPHIC_TILE_9SLICE,
    /** Infinite horizontal scroll with circular buffer (backdrops) */
    NG_GRAPHIC_TILE_INFINITE
} NGGraphicTileMode;

/**
 * Flip flags for rendering.
 */
typedef enum {
    NG_GRAPHIC_FLIP_NONE = 0,
    NG_GRAPHIC_FLIP_H = 1,
    NG_GRAPHIC_FLIP_V = 2
} NGGraphicFlip;

/**
 * Render layer. Lower layers are behind higher layers.
 */
typedef enum {
    /** Background layer - renders first */
    NG_GRAPHIC_LAYER_BACKGROUND = 0,
    /** World layer - game terrain and objects */
    NG_GRAPHIC_LAYER_WORLD = 1,
    /** Entity layer - game actors */
    NG_GRAPHIC_LAYER_ENTITY = 2,
    /** Foreground layer - overlays, effects */
    NG_GRAPHIC_LAYER_FOREGROUND = 3,
    /** UI layer - screen-space, renders last */
    NG_GRAPHIC_LAYER_UI = 4
} NGGraphicLayer;

/**
 * What happens to a graphic while the engine is paused.
 * @see NGEnginePause
 */
typedef enum {
    /** Keep drawing the graphic while paused (default) */
    NG_PAUSE_KEEP = 0,
    /** Hide the graphic while paused, restoring it on resume */
    NG_PAUSE_HIDE = 1
} NGGraphicPauseBehavior;

/**
 * @deprecated The columns of every graphic are chained. This has no effect.
 */
typedef enum {
    NG_GRAPHIC_CHAIN_AUTO = 0,
    NG_GRAPHIC_CHAIN_ON = 1,
    NG_GRAPHIC_CHAIN_OFF = 2
} NGGraphicChainMode;

/**
 * Configuration for creating a graphic.
 * All dimensions are in pixels.
 */
typedef struct {
    u16 width;                     /**< Display width in pixels */
    u16 height;                    /**< Display height in pixels */
    NGGraphicTileMode tile_mode;   /**< How to handle source vs display size */
    NGGraphicLayer layer;          /**< Render layer */
    u8 z_order;                    /**< Sort order within layer (0=back, 255=front) */
    NGGraphicChainMode chain_mode; /**< Deprecated, has no effect */
} NGGraphicConfig;
/** @} */

/** @name Sprite Bands
 *
 * The hardware draws sprites in order of their number, so each layer has a band
 * of sprites to itself. Together they can have 380. When the graphics of a
 * layer need more than its band has, the ones that came last are not drawn.
 */
/** @{ */

/** Hardware sprites of each layer. A 64 pixel wide actor needs 4. */
typedef struct {
    u16 background; /**< Default 116: five parallax layers */
    u16 world;      /**< Default 64: three tilemaps */
    u16 entity;     /**< Default 116 */
    u16 batch;      /**< Default 36: particles, at most NG_SPRITE_BATCH_MAX are used */
    u16 foreground; /**< Default 26 */
    u16 ui;         /**< Default 22 */
} NGSpriteBands;

/**
 * Divide the hardware sprites between the layers. Uploads everything on screen
 * again, so call it while a scene is being set up. Stays in effect until
 * changed, also across NGSceneReset().
 *
 * @param bands Sprites per layer, or NULL for the defaults
 * @return 1 if set, 0 if they add up to more than 380
 */
u8 NGGraphicSetBands(const NGSpriteBands *bands);

/** Get the current division. */
void NGGraphicGetBands(NGSpriteBands *bands);

/**
 * Graphics that are visible and on screen but not drawn, because the band of
 * their layer is full. The debug HUD shows this too.
 */
u8 NGGraphicGetDropped(void);
/** @} */

/** @name Lifecycle */
/** @{ */

/**
 * Create a graphic with given configuration.
 * The graphic is automatically registered with the system for rendering.
 *
 * @param config Configuration parameters
 * @return New graphic, or NULL if allocation fails or limit reached
 */
NGGraphic *NGGraphicCreate(const NGGraphicConfig *config);

/**
 * Destroy a graphic and release all resources.
 *
 * @param g Graphic to destroy (NULL safe)
 */
void NGGraphicDestroy(NGGraphic *g);
/** @} */

/** @name Source Configuration */
/** @{ */

/**
 * Set source from a visual asset.
 *
 * @param g Graphic
 * @param asset Visual asset (provides tile data and dimensions)
 * @param palette Palette index (0-255)
 */
void NGGraphicSetSource(NGGraphic *g, const NGVisualAsset *asset, u8 palette);

/**
 * Set source from raw tile data.
 * For procedural content or when not using NGVisualAsset.
 *
 * @param g Graphic
 * @param base_tile First tile index in tile ROM
 * @param src_width Source width in pixels
 * @param src_height Source height in pixels
 * @param palette Palette index (0-255)
 */
void NGGraphicSetSourceRaw(NGGraphic *g, u32 base_tile, u16 src_width, u16 src_height, u8 palette);

/**
 * Set source from a 16-bit tilemap (row-major layout, supports flips & auto-anim).
 * Used for terrain, UI panels, and other tilemap-based content.
 * If the map is in a switchable ROM bank, select that bank before the call.
 *
 * @param g Graphic
 * @param base_tile Base 20-bit tile index (added to tilemap offsets)
 * @param tilemap Tilemap data (row-major, NG_TILE_MASK | HFLIP | VFLIP | AUTOANIM)
 * @param map_width Map width in tiles
 * @param map_height Map height in tiles
 * @param tile_to_palette Per-tile palette lookup (NULL for uniform palette)
 * @param tile_to_palette_count Number of entries in tile_to_palette (0 = ignore bounds)
 * @param palette Uniform palette (used if tile_to_palette is NULL or out of range)
 */
void NGGraphicSetSourceTilemap(NGGraphic *g, u32 base_tile, const u16 *tilemap, u16 map_width,
                               u16 map_height, const u8 *tile_to_palette, u16 tile_to_palette_count,
                               u8 palette);

/**
 * Assign a cycling pool of hardware palettes across horizontal tile columns of
 * a scrolling tilemap graphic (for spatially localized dynamic lighting with
 * zero extra C-ROM tiles).
 *
 * Each band of `zone_width_tiles` columns substitutes `base_pal + (floor(col /
 * zone_width_tiles) mod zone_count)` for tiles using the tilemap's default
 * palette. Tiles explicitly mapped to another palette keep their own palette.
 *
 * @param g                Tilemap graphic
 * @param base_pal         First hardware palette index (16..255)
 * @param zone_count       Number of cycling zone palettes (0 disables zones)
 * @param zone_width_tiles Width of each horizontal zone in 16px tiles
 */
void NGGraphicSetZonePalettes(NGGraphic *g, u8 base_pal, u8 zone_count, u8 zone_width_tiles);

/**
 * Split tilemap horizontal lighting zones into two vertical bands at split_row.
 * Rows `< split_row` use `[base_pal .. base_pal + zone_count - 1]` and rows
 * `>= split_row` use `[base_pal + zone_count .. base_pal + 2*zone_count - 1]`.
 * Pass `split_row = 0` for a single full-height vertical band (default).
 *
 * @param g         Tilemap graphic
 * @param split_row Tile row index separating upper and lower lighting bands (0 = disabled)
 */
void NGGraphicSetZoneSplitRow(NGGraphic *g, u8 split_row);

/**
 * Set viewport offset into source.
 * For scrolling large tilemaps - only the region starting at (x, y) is rendered.
 *
 * @param g Graphic
 * @param x Source X offset in pixels
 * @param y Source Y offset in pixels
 */
void NGGraphicSetSourceOffset(NGGraphic *g, s16 x, s16 y);

/**
 * Change the palette. The animation frame stays the same.
 *
 * @param g       Graphic
 * @param palette Palette index, or NG_PAL_PER_TILE for the ones in the asset
 */
void NGGraphicSetPalette(NGGraphic *g, u8 palette);

/**
 * Set animation frame.
 *
 * When many graphics change frame at once, some show the new one a frame later
 * so that all uploads fit in VBlank.
 *
 * @param g Graphic
 * @param frame Frame index (0-based)
 */
void NGGraphicSetFrame(NGGraphic *g, u16 frame);

/**
 * Mark source as changed, forcing reload on next commit.
 */
void NGGraphicInvalidateSource(NGGraphic *g);
/** @} */

/** @name Transform */
/** @{ */

/**
 * Set screen position (top-left corner).
 *
 * @param g Graphic
 * @param x Screen X coordinate
 * @param y Screen Y coordinate
 */
void NGGraphicSetPosition(NGGraphic *g, s16 x, s16 y);

/**
 * Set display size.
 * May differ from source size for scaling or dynamic resizing.
 *
 * @param g Graphic
 * @param width Display width in pixels
 * @param height Display height in pixels
 */
void NGGraphicSetSize(NGGraphic *g, u16 width, u16 height);

/**
 * Set uniform scale factor.
 *
 * @param g Graphic
 * @param scale Scale factor (256 = 1.0x, 128 = 0.5x)
 */
void NGGraphicSetScale(NGGraphic *g, u16 scale);

/**
 * Set independent horizontal and vertical scale factors (hardware squash & stretch).
 * NeoGeo SCB2 natively supports independent H and V shrinking with zero extra cost.
 *
 * @param g       Graphic
 * @param scale_x Horizontal scale (256 = 1.0x, 128 = 0.5x)
 * @param scale_y Vertical scale (256 = 1.0x, 128 = 0.5x)
 */
void NGGraphicSetScaleXY(NGGraphic *g, u16 scale_x, u16 scale_y);

/**
 * Set flip flags.
 *
 * @param g Graphic
 * @param flip Flip flags (can be OR'd together)
 */
void NGGraphicSetFlip(NGGraphic *g, NGGraphicFlip flip);

/**
 * Set Z-order within layer.
 *
 * @param g Graphic
 * @param z Z-order (0 = back, 255 = front within layer)
 */
void NGGraphicSetZOrder(NGGraphic *g, u8 z);

/**
 * Set render layer.
 *
 * @param g Graphic
 * @param layer New layer
 */
void NGGraphicSetLayer(NGGraphic *g, NGGraphicLayer layer);

/**
 * Let a graphic be left out of some frames when a line has too many sprites.
 *
 * The hardware draws 96 sprites on a line and drops the rest, which are those in
 * front: UI, foreground, then the actors closest to the player. While a line has
 * more, graphics with this setting take turns at being hidden, so that everything
 * else is safe. They flicker, but all of them can be seen. Set it for enemies,
 * bullets or debris, not for the player.
 *
 * Without any such graphic this costs nothing. Otherwise the engine counts the
 * sprites in every frame, which takes about half a scanline for each graphic. It
 * has no effect on graphics that repeat endlessly or
 * are more than 32 tiles wide.
 *
 * @param g Graphic
 * @param enabled 1 = may be left out
 */
void NGGraphicSetFlicker(NGGraphic *g, u8 enabled);

/** @deprecated The columns of every graphic are chained. Does nothing. */
void NGGraphicSetChainMode(NGGraphic *g, NGGraphicChainMode chain_mode);
/** @} */

/** @name 9-Slice Configuration */
/** @{ */

/**
 * Configure 9-slice border sizes in pixels.
 * Only used when tile_mode is NG_GRAPHIC_TILE_9SLICE.
 *
 * @param g Graphic
 * @param top Top border height in pixels
 * @param bottom Bottom border height in pixels
 * @param left Left border width in pixels
 * @param right Right border width in pixels
 */
void NGGraphicSet9SliceBorders(NGGraphic *g, u8 top, u8 bottom, u8 left, u8 right);
/** @} */

/** @name Visibility */
/** @{ */

/**
 * Set visibility.
 *
 * @param g Graphic
 * @param visible 1 = visible, 0 = hidden
 */
void NGGraphicSetVisible(NGGraphic *g, u8 visible);

/**
 * Check if visible.
 *
 * @param g Graphic
 * @return 1 if visible, 0 if hidden
 */
u8 NGGraphicIsVisible(const NGGraphic *g);

/**
 * Set what happens to this graphic while the engine is paused.
 *
 * Effect overlays that cost sprite budget - rain, fog, particle sheets - should
 * be marked NG_PAUSE_HIDE. Freezing such an overlay is not enough on its own:
 * its sprites still count against the hardware's 96-per-scanline limit, and the
 * LSPC drops the highest-numbered sprites on an overloaded line, which is
 * exactly where the UI sprite pool lives. Hiding it while paused keeps a menu
 * from rendering with holes.
 *
 * The graphic's own visibility is restored on resume, so a graphic hidden by
 * the game before pausing stays hidden after.
 *
 * @param g        Graphic
 * @param behavior NG_PAUSE_KEEP (default) or NG_PAUSE_HIDE
 */
void NGGraphicSetPauseBehavior(NGGraphic *g, u8 behavior);
/** @} */

/** @name Rendering */
/** @{ */

/**
 * Queue the pending changes of a graphic now instead of at the end of the frame.
 * Normally not needed.
 *
 * @param g Graphic
 */
void NGGraphicCommit(NGGraphic *g);

/**
 * Force full redraw on next commit.
 */
void NGGraphicInvalidate(NGGraphic *g);

/**
 * Upload a single tile of a scrolling tilemap graphic that was modified.
 *
 * @param g      Tilemap graphic
 * @param tile_x Tile column in map coordinates
 * @param tile_y Tile row in map coordinates
 */
void NGGraphicDirtyTile(NGGraphic *g, u16 tile_x, u16 tile_y);
/** @} */

/** @name Queries */
/** @{ */

/**
 * Get current display width.
 *
 * @param g Graphic
 * @return Width in pixels
 */
u16 NGGraphicGetWidth(const NGGraphic *g);

/**
 * Get current display height.
 *
 * @param g Graphic
 * @return Height in pixels
 */
u16 NGGraphicGetHeight(const NGGraphic *g);

/**
 * Get current screen X position.
 *
 * @param g Graphic
 * @return Screen X coordinate
 */
s16 NGGraphicGetX(const NGGraphic *g);

/**
 * Get current screen Y position.
 *
 * @param g Graphic
 * @return Screen Y coordinate
 */
s16 NGGraphicGetY(const NGGraphic *g);

/**
 * Get the hardware sprite range currently backing a graphic.
 *
 * Advanced accessor for raster effects: a timer interrupt handler can
 * rewrite the SCB registers of these sprites mid-frame (e.g. per-scanline
 * X displacement for heat-haze or water effects).
 *
 * The columns are chained: the first sprite positions all of them, unless the
 * graphic scrolls through a map (see NGGraphicGetRasterXInfo()).
 *
 * The range changes when the graphic leaves the screen or others in its layer
 * need room, so query it every frame rather than caching it.
 *
 * @param g Graphic
 * @param first_sprite Out: first hardware sprite index (may be NULL)
 * @param count Out: number of consecutive sprites (may be NULL)
 * @return 1 if the graphic has sprites allocated, 0 otherwise
 */
u8 NGGraphicGetSpriteRange(const NGGraphic *g, u16 *first_sprite, u8 *count);

/**
 * The X registers that position a graphic, for raster effects.
 *
 * Writing x[i] + offset to each sprite[i] moves the graphic by offset. An actor
 * has one, a scrolling layer or tilemap has up to two.
 */
typedef struct {
    u8 count;      /**< Registers to write: 1 or 2 */
    u16 sprite[2]; /**< Hardware sprites */
    s16 x[2];      /**< Their screen X */
} NGGraphicRasterXInfo;

/**
 * Get the registers to write to displace a graphic mid-frame.
 *
 * The values are those of the last NGEngineFrameEnd(). Query them every frame.
 *
 * @param g Graphic
 * @param info Out: raster displacement info
 * @return 1 if the graphic has sprites allocated, 0 otherwise
 */
u8 NGGraphicGetRasterXInfo(const NGGraphic *g, NGGraphicRasterXInfo *info);
/** @} */

/** @name Fast Sprite Batch (Particles & Projectiles) */
/** @{ */

/** Most batch sprites per frame. The band has 36 unless NGGraphicSetBands() gave it more. */
#define NG_SPRITE_BATCH_MAX 96

/**
 * Clear all queued batch sprites.
 * Normally unnecessary because NGGraphicSystemDraw() auto-clears the batch
 * after each non-paused frame.
 */
void NGSpriteBatchClear(void);

/**
 * Push a full-size 16x16 particle or projectile into the fast sprite batch.
 * Renders in the dedicated Batch priority band (above entities, below foreground)
 * with zero NGGraphic overhead. Automatically culled when off-screen.
 *
 * @param screen_x   Screen X coordinate in pixels
 * @param screen_y   Screen Y coordinate in pixels
 * @param scb1_entry Pre-packed 32-bit SCB1 entry (e.g. asset->tilemap[0] or NG_SCB1_PACK)
 * @param palette    Palette index (0-255)
 * @return 1 if pushed, 0 if off-screen or batch full
 */
u8 NGSpriteBatchPush(s16 screen_x, s16 screen_y, u32 scb1_entry, u8 palette);

/**
 * Push a scaled 16x16 particle or projectile into the fast sprite batch.
 *
 * @param screen_x   Screen X coordinate in pixels
 * @param screen_y   Screen Y coordinate in pixels
 * @param scb1_entry Pre-packed 32-bit SCB1 entry
 * @param palette    Palette index (0-255)
 * @param shrink_h   4-bit horizontal shrink (0=1px .. 15=16px full width)
 * @param shrink_v   8-bit vertical shrink (0=1px .. 255=16px full height)
 * @return 1 if pushed, 0 if off-screen or batch full
 */
u8 NGSpriteBatchPushScaled(s16 screen_x, s16 screen_y, u32 scb1_entry, u8 palette, u8 shrink_h,
                           u8 shrink_v);

/**
 * Get number of sprites currently queued in the fast batch.
 * @return Count
 */
u8 NGSpriteBatchCount(void);
/** @} */

/** @} */ /* end of graphic group */

#endif /* NG_GRAPHIC_H */
