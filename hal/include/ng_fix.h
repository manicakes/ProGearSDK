/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file ng_fix.h
 * @brief Fix layer (text) rendering.
 *
 * The fix layer is a 40x32 tile layer used primarily for text and HUD.
 * It overlays sprites and is not affected by scrolling.
 *
 * @section fixlayout Screen Layout
 * - Total: 40x32 tiles (640x512 virtual)
 * - Visible: 40x28 tiles (320x224 pixels)
 * - Safe area: 34x26 tiles that TVs do not cut off, see "Overscan" in ng_hardware.h
 */

#ifndef NG_FIX_H
#define NG_FIX_H

#include <stdarg.h>
#include <ng_hardware.h>

/**
 * @defgroup fix Fix Layer
 * @ingroup hal
 * @brief Text rendering on the 40x32 tile overlay layer.
 * @{
 */

/** @name Constants */
/** @{ */

#define NG_FIX_WIDTH  40     /**< Fix layer width in tiles */
#define NG_FIX_HEIGHT 32     /**< Fix layer height in tiles */
#define NG_FIX_VRAM   0x7000 /**< Fix layer VRAM address */

#define NG_FIX_VISIBLE_TOP    2  /**< First visible row (inclusive) */
#define NG_FIX_VISIBLE_BOTTOM 29 /**< Last visible row (inclusive) */
#define NG_FIX_VISIBLE_LEFT   0  /**< First visible column (inclusive) */
#define NG_FIX_VISIBLE_RIGHT  39 /**< Last visible column (inclusive) */

#define NG_FIX_SAFE_WIDTH  (NG_SAFE_WIDTH / 8)  /**< Safe area width in tiles: 34 */
#define NG_FIX_SAFE_HEIGHT (NG_SAFE_HEIGHT / 8) /**< Safe area height in tiles: 26 */
#define NG_FIX_SAFE_LEFT   (NG_SAFE_LEFT / 8)   /**< Safe area left column (inclusive): 3 */
/** Safe area right column (inclusive): 36 */
#define NG_FIX_SAFE_RIGHT (NG_FIX_SAFE_LEFT + NG_FIX_SAFE_WIDTH - 1)
/** Safe area top row (inclusive): 3 */
#define NG_FIX_SAFE_TOP (NG_FIX_VISIBLE_TOP + NG_SAFE_TOP / 8)
/** Safe area bottom row (inclusive): 28 */
#define NG_FIX_SAFE_BOTTOM (NG_FIX_SAFE_TOP + NG_FIX_SAFE_HEIGHT - 1)

#define NG_FIX_COLOR_TEXT   1 /**< Main text color index */
#define NG_FIX_COLOR_SHADOW 2 /**< Shadow/outline color index */
/** @} */

/** @cond INTERNAL
 * Where everything is drawn: NG_FIX_VRAM, or as long as a transition covers the layer, a
 * hidden copy of it. That is in a part of VRAM that only cartridges with a NEO-CMC use. */
#define _NG_FIX_HIDDEN 0x7600
extern u16 ng_fix_layer;
/* While a transition watches: columns in which something was drawn */
extern u8 ng_fix_watched;
extern u8 ng_fix_touched[NG_FIX_WIDTH];
void _NGFixTouch(u8 x, u8 width);
static inline void _NGFixDrawsAt(u8 x, u8 width) {
    if (ng_fix_watched)
        _NGFixTouch(x, width);
}
/** @endcond */

/** @name Text Layout System */
/** @{ */

/** Horizontal alignment */
typedef enum {
    NG_ALIGN_LEFT = 0,   /**< Align to left edge */
    NG_ALIGN_CENTER = 1, /**< Center horizontally */
    NG_ALIGN_RIGHT = 2   /**< Align to right edge */
} NGFixHAlign;

/** Vertical alignment */
typedef enum {
    NG_ALIGN_TOP = 0,    /**< Align to top edge */
    NG_ALIGN_MIDDLE = 1, /**< Center vertically */
    NG_ALIGN_BOTTOM = 2  /**< Align to bottom edge */
} NGFixVAlign;

/** Layout descriptor for text positioning. The edges are those of the safe area */
typedef struct {
    u8 h_align;  /**< Horizontal alignment */
    u8 v_align;  /**< Vertical alignment */
    s8 offset_x; /**< X offset from aligned position */
    s8 offset_y; /**< Y offset from aligned position */
} NGFixLayout;

/**
 * Create layout with alignment.
 * @param h Horizontal alignment
 * @param v Vertical alignment
 * @return Layout descriptor
 */
NGFixLayout NGFixLayoutAlign(NGFixHAlign h, NGFixVAlign v);

/**
 * Create layout with alignment and offset.
 * @param h Horizontal alignment
 * @param v Vertical alignment
 * @param offset_x X offset from aligned position
 * @param offset_y Y offset from aligned position
 * @return Layout descriptor
 */
NGFixLayout NGFixLayoutOffset(NGFixHAlign h, NGFixVAlign v, s8 offset_x, s8 offset_y);

/**
 * Create layout for exact position.
 * @param x Column (0-39); TVs show those from NG_FIX_SAFE_LEFT to NG_FIX_SAFE_RIGHT
 * @param y Row (0-31); the first one on screen is NG_FIX_VISIBLE_TOP
 * @return Layout descriptor
 */
static inline NGFixLayout NGFixLayoutXY(u8 x, u8 y) {
    NGFixLayout layout = {NG_ALIGN_LEFT, NG_ALIGN_TOP, (s8)(x - NG_FIX_SAFE_LEFT),
                          (s8)(y - NG_FIX_SAFE_TOP)};
    return layout;
}
/** @} */

/** @name Fix Layer Functions */
/** @{ */

/**
 * Put a single tile on the fix layer.
 * @param x X position (0-39)
 * @param y Y position (0-31)
 * @param tile Tile index
 * @param palette Palette index (0-15)
 */
void NGFixPut(u8 x, u8 y, u16 tile, u8 palette);

/**
 * Clear a rectangular region.
 * @param x X position
 * @param y Y position
 * @param w Width in tiles
 * @param h Height in tiles
 */
void NGFixClear(u8 x, u8 y, u8 w, u8 h);

/**
 * Clear the entire fix layer.
 */
void NGFixClearAll(void);

/**
 * Fill a rectangular region of the fix layer with a single tile and palette.
 * @param x Left column (0-39)
 * @param y Top row (0-31)
 * @param w Width in tiles
 * @param h Height in tiles
 * @param tile 12-bit fix tile index
 * @param palette Fix palette index (0-15)
 */
void NGFixFill(u8 x, u8 y, u8 w, u8 h, u16 tile, u8 palette);

/**
 * Draw a bordered panel box on the fix layer using ASCII box glyphs (+, -, |).
 * Consumes zero hardware sprites and is immune to the 96 sprites/scanline limit.
 * @param x Left column (0-39)
 * @param y Top row (0-31)
 * @param w Box width in tiles (must be >= 2)
 * @param h Box height in tiles (must be >= 2)
 * @param palette Fix palette index (0-15)
 */
void NGFixDrawBox(u8 x, u8 y, u8 w, u8 h, u8 palette);

/**
 * Draw a bordered panel box on the fix layer with custom S1 ROM tiles.
 * @param x Left column (0-39)
 * @param y Top row (0-31)
 * @param w Box width in tiles (must be >= 2)
 * @param h Box height in tiles (must be >= 2)
 * @param palette Fix palette index (0-15)
 * @param tl Top-left corner tile
 * @param tr Top-right corner tile
 * @param bl Bottom-left corner tile
 * @param br Bottom-right corner tile
 * @param horiz Top/bottom edge tile
 * @param vert Left/right edge tile
 * @param fill Interior fill tile (0 for transparent/blank)
 */
void NGFixDrawBoxTiles(u8 x, u8 y, u8 w, u8 h, u8 palette, u16 tl, u16 tr, u16 bl, u16 br,
                       u16 horiz, u16 vert, u16 fill);

/** A picture made of fix tiles, from the fix_tiles section of assets.yaml */
typedef struct {
    u16 tile;   /**< First tile. The others follow from left to right, top to bottom */
    u8 width;   /**< In tiles */
    u8 height;  /**< In tiles */
    u8 palette; /**< Fix palette (0-15) */
} NGFixImage;

/**
 * Draw a picture on the fix layer.
 * @param x Left column (0-39)
 * @param y Top row (0-31)
 * @param image Picture
 */
void NGFixDrawImage(u8 x, u8 y, const NGFixImage *image);
/** @} */

/** @name Text Rendering */
/** @{ */

/**
 * Set font base tile (optional).
 * A character's glyph is drawn from tile (font_base + char), so glyphs are laid
 * out by ASCII code and the first 0x20 tiles (control codes) go unused.
 * @param font_base_tile Tile index that character code 0 maps to
 */
void NGTextSetFont(u16 font_base_tile);

/**
 * Get current font base tile set by NGTextSetFont().
 * @return Current font base tile index
 */
u16 NGTextGetFont(void);

/**
 * Print a string.
 * @param layout Layout descriptor
 * @param palette Palette index
 * @param str String to print
 */
void NGTextPrint(NGFixLayout layout, u8 palette, const char *str);

/**
 * Print formatted text, at most two lines' worth.
 * See NGTextFormat() for what the format can contain.
 * @param layout Layout descriptor
 * @param palette Palette index
 * @param fmt Format string
 * @param ... Format arguments
 */
void NGTextPrintf(NGFixLayout layout, u8 palette, const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));

/**
 * Format text into a buffer.
 *
 * Supports %d %i %u %x %X %s %c %%, a minimum width, '0' to fill numbers with
 * zeros and '-' to align left. The l and h modifiers are accepted.
 *
 * @param buf  Receives the text, always terminated
 * @param size Size of the buffer in bytes. Text that does not fit is cut off.
 * @param fmt  Format string
 * @param ...  Format arguments
 * @return Length of the text in the buffer
 */
u16 NGTextFormat(char *buf, u16 size, const char *fmt, ...) __attribute__((format(printf, 3, 4)));

/** The same with a va_list. */
u16 NGTextFormatV(char *buf, u16 size, const char *fmt, va_list args);

/**
 * Fast unsigned 16-bit integer HUD printer (avoids printf format parsing and
 * 32-bit division; writes directly to Fix VRAM using hardware DIVU.W).
 * @param x Column (0-39)
 * @param y Row (0-31)
 * @param palette Palette index (0-15)
 * @param value Value to print (0-65535)
 * @param min_digits Minimum width with leading zeros (1-5; 0 = natural width)
 */
void NGFixPrintU16(u8 x, u8 y, u8 palette, u16 value, u8 min_digits);

/**
 * Fast signed 16-bit integer HUD printer (zero printf overhead).
 * @param x Column (0-39)
 * @param y Row (0-31)
 * @param palette Palette index (0-15)
 * @param value Value to print (-32768 to 32767)
 */
void NGFixPrintS16(u8 x, u8 y, u8 palette, s16 value);
/** @} */

/** @} */ /* end of fix group */

#endif /* NG_FIX_H */
