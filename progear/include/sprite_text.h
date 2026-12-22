/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file sprite_text.h
 * @brief Large text made of sprites: titles, "ROUND 1", combo counters.
 *
 * It can be anywhere on screen, be in front of or behind other sprites, and grow
 * out of a point. The font is a visual asset with one frame per character, in ASCII
 * order from the space on:
 *
 * ```yaml
 * visual_assets:
 *   - name: big_font
 *     source: assets/big_font.png
 *     frame_size: [16, 16]
 * ```
 *
 * A text is one graphic with a hardware sprite per 16 pixels of its width. For small
 * text the fix layer costs less, see ng_fix.h and hud.h.
 */

#ifndef NG_SPRITE_TEXT_H
#define NG_SPRITE_TEXT_H

#include <ng_types.h>
#include <ng_arena.h>
#include <graphic.h>
#include <visual.h>

/**
 * @defgroup sprite_text Sprite Text
 * @ingroup sdk
 * @brief Large text made of sprites.
 * @{
 */

/** A line of text */
typedef struct {
    NGVisualAsset picture; /* The text put together, in RAM */
    const NGVisualAsset *font;
    u32 *tiles;
    NGGraphic *graphic;
    s16 x, y;
    u16 scale;
    u8 max_length;
    u8 length;
    char *text;
} NGSpriteText;

/**
 * Create a line of text. It is empty and centered on the screen.
 *
 * @param arena      Where to take the memory from: 4 bytes for each tile of the
 *                   longest text
 * @param font       Font: frames whose width is a multiple of 16, not trimmed
 * @param max_length Most characters. The text can be up to 512 pixels wide
 * @param layer      Layer
 * @return Text, or NULL if the arena is full or there are no graphics left
 */
NGSpriteText *NGSpriteTextCreate(NGArena *arena, const NGVisualAsset *font, u8 max_length,
                                 NGGraphicLayer layer);

/** Give the graphic back. */
void NGSpriteTextDestroy(NGSpriteText *text);

/**
 * Set the text. Only a change costs time.
 *
 * Small letters turn into capitals if the font has none. Characters that it does
 * not have are left blank.
 */
void NGSpriteTextSet(NGSpriteText *text, const char *string);

/**
 * Set the position and size.
 *
 * @param text  Text
 * @param x     Center on screen
 * @param y     Center on screen
 * @param scale NG_GRAPHIC_SCALE_ONE (256) = natural size, less = smaller
 */
void NGSpriteTextPlace(NGSpriteText *text, s16 x, s16 y, u16 scale);

/** The graphic, for its palette, visibility and z-order. */
static inline NGGraphic *NGSpriteTextGetGraphic(const NGSpriteText *text) {
    return text->graphic;
}

/** @} */ /* end of sprite_text group */

#endif /* NG_SPRITE_TEXT_H */
