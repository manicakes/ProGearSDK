/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file ng_palette.h
 * @brief NeoGeo palette management.
 *
 * The NeoGeo has 256 palettes of 16 colors each (8KB total).
 * - Palettes 0-15: Typically for fix layer (text)
 * - Palettes 16-255: Typically for sprites
 *
 * NGPalSet() and the other direct functions write to palette RAM at once. Every
 * access while the picture is drawn, reading too, shows as dots on the screen:
 * use them in VBlank or while loading. The NGPalQueue functions can be used at
 * any time and take effect in the next VBlank.
 *
 * Under NGEngine this makes no difference for palettes that the scene uses. The
 * lighting system keeps their colors in work RAM, and all functions here work on
 * that copy. You always read back the color that you set, not the lit one.
 */

#ifndef NG_PALETTE_H
#define NG_PALETTE_H

#include <ng_types.h>
#include <ng_color.h>

/**
 * @defgroup palette Palette Management
 * @ingroup hal
 * @brief NeoGeo palette RAM operations.
 * @{
 */

/** @name Constants */
/** @{ */

#define NG_PAL_COUNT    256      /**< Total number of palettes */
#define NG_PAL_SIZE     16       /**< Colors per palette */
#define NG_PAL_RAM_BASE 0x400000 /**< Palette RAM start address */

#define NG_PAL_BANK_FIX 0  /**< Fix layer palette bank (0-15) */
#define NG_PAL_BANK_SPR 16 /**< Sprite palette bank (16-255) */
#define NG_PAL_FIX      0  /**< Default fix layer palette */
/** @} */

/** @name Free Palettes */
/** @{ */

/**
 * Take palettes that nothing uses, for colors that the game makes at run time: a
 * second player, one enemy that flashes, lighting zones.
 *
 * ```c
 * u8 mine = NGPalAlloc(1);
 * if (mine) {
 *     NGPalCopy(mine, NGPAL_SOLDIER);
 *     NGActorSetPalette(soldier, mine);
 * }
 * ```
 *
 * Palettes 0-15, which text can use, and those of the assets are never handed out
 * (NGPalInitAssets() reserves the latter). They keep their old colors until you
 * set new ones.
 *
 * @param count How many, one after the other
 * @return The first one, or 0 if there are not enough
 */
u8 NGPalAlloc(u8 count);

/**
 * Give back palettes from NGPalAlloc().
 * @param first First palette. 0 does nothing
 * @param count How many
 */
void NGPalFree(u8 first, u8 count);

/**
 * Keep NGPalAlloc() from handing out palettes that the game uses by number.
 * @param first First palette
 * @param count How many
 */
void NGPalReserve(u8 first, u8 count);

/** @return Palettes that NGPalAlloc() still has */
u8 NGPalFreeCount(void);
/** @} */

/** @name Single Color Operations */
/** @{ */

/**
 * Set a single color in a palette.
 * @param palette Palette index (0-255)
 * @param index Color index within palette (0-15)
 * @param color Color value
 */
void NGPalSetColor(u8 palette, u8 index, NGColor color);

/**
 * Get a color from a palette.
 * @param palette Palette index (0-255)
 * @param index Color index within palette (0-15)
 * @return Color value
 */
NGColor NGPalGetColor(u8 palette, u8 index);
/** @} */

/** @name Bulk Operations */
/** @{ */

/**
 * Set an entire palette (16 colors).
 * @param palette Palette index (0-255)
 * @param colors Array of 16 colors
 */
void NGPalSet(u8 palette, const NGColor colors[NG_PAL_SIZE]);

/**
 * Copy one palette to another.
 * @param dst_palette Destination palette index
 * @param src_palette Source palette index
 */
void NGPalCopy(u8 dst_palette, u8 src_palette);

/**
 * Fill a range of colors with a single color.
 * @param palette Palette index
 * @param start_idx Starting color index
 * @param count Number of colors to fill
 * @param color Color to fill with
 */
void NGPalFill(u8 palette, u8 start_idx, u8 count, NGColor color);

/**
 * Clear a palette (set all to black, preserve reference).
 * @param palette Palette index
 */
void NGPalClear(u8 palette);
/** @} */

/** @name Gradient Generation */
/** @{ */

/**
 * Generate a gradient between two colors.
 * @param palette Palette index
 * @param start_idx First color index
 * @param end_idx Last color index (inclusive)
 * @param start_color Starting color
 * @param end_color Ending color
 */
void NGPalGradient(u8 palette, u8 start_idx, u8 end_idx, NGColor start_color, NGColor end_color);
/** @} */

/** @name Fade Effects */
/** @{ */

/**
 * Fade palette toward a specific color.
 * @param palette Palette index
 * @param target Target color
 * @param amount Fade amount (0=no change, 31=target)
 */
void NGPalFadeToColor(u8 palette, NGColor target, u8 amount);
/** @} */

/** @name Backup/Restore */
/** @{ */

/**
 * Backup a palette to a buffer.
 * @param palette Palette index
 * @param buffer Buffer to store 16 colors
 */
void NGPalBackup(u8 palette, NGColor buffer[NG_PAL_SIZE]);

/**
 * Restore a palette from a buffer.
 * @param palette Palette index
 * @param buffer Buffer containing 16 colors
 */
void NGPalRestore(u8 palette, const NGColor buffer[NG_PAL_SIZE]);
/** @} */

/** @name Utilities */
/** @{ */

/**
 * Set up a palette with base color and darker shades.
 * @param palette Palette index
 * @param base_color Base color for the palette
 */
void NGPalSetupShaded(u8 palette, NGColor base_color);

/**
 * Set up a grayscale palette.
 * @param palette Palette index
 */
void NGPalSetupGrayscale(u8 palette);

/**
 * Initialize palette 0 with default settings.
 * Sets reference color and white for text.
 */
void NGPalInitDefault(void);
/** @} */

/** @name Backdrop Color */
/** @{ */

/**
 * Set the backdrop/background color.
 * @param color Backdrop color
 */
void NGPalSetBackdrop(NGColor color);

/**
 * Get the current backdrop color.
 * @return Current backdrop color
 */
NGColor NGPalGetBackdrop(void);
/** @} */

/** @name VBlank-Committed Shadow Palette Queue */
/** @{ */

/** Maximum palettes staged for atomic VBlank commit per frame */
#define NG_PAL_QUEUE_MAX 64

/**
 * Queue a full 16-color palette write for the next VBlank commit.
 * Safe to call during active display (prevents Palette RAM snow/sparkle).
 * Multiple updates to the same palette in one frame coalesce in place.
 *
 * @param palette Palette index (0-255)
 * @param colors  Array of 16 colors to commit during VBlank
 */
void NGPalQueueSet(u8 palette, const NGColor colors[NG_PAL_SIZE]);

/**
 * Reserve or retrieve a direct 16-color VBlank staging slot for @p palette.
 * Lets callers (e.g. NGDynLight / NGTilemap) write computed colors straight
 * into the VBlank staging buffer without an intermediate stack copy.
 *
 * @param palette Palette index (0-255)
 * @return Pointer to 16-color staging buffer, or NULL if the queue is full
 */
NGColor *NGPalQueueAlloc(u8 palette);

/**
 * Queue a single color write for the next VBlank commit.
 * The other colors of the palette stay as they are.
 *
 * @param palette Palette index (0-255)
 * @param index   Color index within palette (0-15)
 * @param color   Color value
 */
void NGPalQueueColor(u8 palette, u8 index, NGColor color);

/**
 * Queue a backdrop color change for the next VBlank commit.
 * @param color Backdrop color
 */
void NGPalQueueBackdrop(NGColor color);

/**
 * Flush all queued palette and backdrop updates to Palette RAM.
 * Call during VBlank (called automatically at the start of NGEngineFrameStart).
 */
void NGPalFlushVBlank(void);

/**
 * Discard any pending queued palette updates without writing to hardware.
 */
void NGPalQueueClear(void);

/** @return Palettes waiting to be written, NG_PAL_QUEUE_MAX at most */
u8 NGPalQueueCount(void);

/** @cond INTERNAL */
/* The same as in ng_vramq.h, for a program that works ahead */
#define _NG_PAL_SECOND_SIZE (NG_PAL_QUEUE_MAX * 40u)
void _NGPalSetSecond(void *memory);
void _NGPalSeal(void);
void _NGPalUploadSealed(void);
/** @endcond */

/** @cond INTERNAL
 * NGLighting shows palettes in other colors than the game sets. While it looks
 * after a palette, the game's colors are in a shadow, which everything above
 * reads and writes.
 */
typedef struct {
    u8 changed;
    u8 palette;
    NGColor colors[NG_PAL_SIZE];
} NGPalShadow;

#define NG_PAL_SHADOWED 0x80
extern u8 ng_pal_where[NG_PAL_COUNT];
extern u8 ng_pal_shadow_changed; /* a shadow was changed */

static inline u8 _NGPalIsShadowed(u8 palette) {
    return (ng_pal_where[palette] & NG_PAL_SHADOWED) ? 1 : 0;
}
/* All colors wait in the queue: no need to read palette RAM */
u8 _NGPalIsQueued(u8 palette);
void _NGPalSetShadows(NGPalShadow *shadows);
/* Start one with the current colors */
void _NGPalShadow(u8 palette, u8 index);
void _NGPalUnshadow(u8 palette);
/* Where to put the colors to show for a shadowed palette, NULL if full */
NGColor *_NGPalQueueShown(u8 palette);
/* The same for colors that stay in place until the flush. Returns 0 if full. */
u8 _NGPalQueueShownFrom(u8 palette, const NGColor *colors);
/** @endcond */

/** @cond INTERNAL
 * All colors of a scene can change from one picture to the next. The bank that nobody sees gets
 * them first, palette by palette, in as many frames as that takes. Then a single write shows it.
 * As long as both banks are in use, everything else that is written goes to both of them.
 *
 * _NGPalUseBoth()       The other bank gets copies of all palettes: NG_PAL_COPIES
 * NG_PAL_READY          It has them. _NGPalQueueHidden() writes only there, and everything else
 *                       that is written to such a palette only to the bank that shows
 * _NGPalShowHidden()    The next picture shows it. Then bank 0 gets copies: NG_PAL_COPIES_BACK
 * NG_PAL_ONE_BANK       Bank 0 is the one that shows again, and the only one
 */
typedef enum { NG_PAL_ONE_BANK, NG_PAL_COPIES, NG_PAL_READY, NG_PAL_COPIES_BACK } NGPalBanks;
extern NGPalBanks ng_pal_banks;
void _NGPalUseBoth(void);
/* So many palettes find time in the next VBlank */
void _NGPalCopy(u8 count);
/* Where to put the colors for the hidden bank, NULL if the queue is full */
NGColor *_NGPalQueueHidden(u8 palette);
void _NGPalShowHidden(void);
/* At once, and back to bank 0. Nothing may be sealed */
void _NGPalUseOne(void);
/** @endcond */
/** @} */

/** @name Hardware Palette Bank & Global Shadow */
/** @{ */

/**
 * Select active hardware Palette RAM bank (0 or 1).
 * The NeoGeo has two independent 8KB Palette RAM banks (256 palettes each).
 * Switching banks is a single write and takes effect immediately (zero CPU copy).
 * Not while NGLitPrepare() uses both.
 * @param bank 0 for default bank (REG_PALBANK0), non-zero for bank 1 (REG_PALBANK1)
 */
void NGPalSetBank(u8 bank);

/**
 * Enable or disable hardware global screen shadow (REG_SHADOW / REG_NOSHADOW).
 * Darkens the entire display (sprites + fix + backdrop) in hardware at zero CPU cost.
 * Ideal for pause screens, menus, and dramatic hit-stop/super flashes.
 * @param enabled 1 to enable global shadow darkening, 0 for normal brightness
 */
void NGPalSetShadow(u8 enabled);
/** @} */

/** @name Direct Access */
/** @{ */

/**
 * Get pointer to palette RAM.
 * @param palette Palette index
 * @return Pointer to first color in palette
 */
static inline volatile u16 *NGPalGetPtr(u8 palette) {
    return (volatile u16 *)(NG_PAL_RAM_BASE + (palette * NG_PAL_SIZE * 2));
}

/**
 * Get pointer to specific color in palette RAM.
 * @param palette Palette index
 * @param index Color index
 * @return Pointer to color
 */
static inline volatile u16 *NGPalGetColorPtr(u8 palette, u8 index) {
    return (volatile u16 *)(NG_PAL_RAM_BASE + (palette * NG_PAL_SIZE * 2) + (index * 2));
}
/** @} */

/** @} */ /* end of palette group */

#endif /* NG_PALETTE_H */
