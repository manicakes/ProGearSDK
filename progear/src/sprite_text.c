/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file sprite_text.c
 * @brief Puts the frames of a font together to one picture.
 *
 * Tile maps are stored column by column, so the map of a text is the maps of its
 * characters one after the other.
 */

#include <sprite_text.h>
#include <ng_bank.h>
#include <ng_hardware.h>
#include <ng_math.h>

#define FIRST_CHARACTER ' '
#define MAX_COLUMNS     32

NGSpriteText *NGSpriteTextCreate(NGArena *arena, const NGVisualAsset *font, u8 max_length,
                                 NGGraphicLayer layer) {
    if (!font || !font->tilemap || font->shapes || !font->width_tiles || !max_length)
        return NULL;
    u16 longest = 1;
    while (longest < max_length && (longest + 1) * font->width_tiles <= MAX_COLUMNS)
        longest++;

    NGArenaMark mark = NGArenaSave(arena);
    NGSpriteText *text = NG_ARENA_ALLOC(arena, NGSpriteText);
    u32 *tiles = NGArenaAlloc(arena, NGMulu16(longest, font->tiles_per_frame) * sizeof(u32));
    char *characters = NGArenaAlloc(arena, longest);
    NGGraphicConfig config = {.width = 16,
                              .height = font->height_pixels,
                              .tile_mode = NG_GRAPHIC_TILE_CLIP,
                              .layer = layer};
    NGGraphic *graphic = (text && tiles && characters) ? NGGraphicCreate(&config) : NULL;
    if (!graphic) {
        NGArenaRestore(arena, mark);
        return NULL;
    }

    text->picture = *font;
    text->picture.tilemap = tiles;
    text->picture.bank = 0;
    text->picture.frame_count = 1;
    text->font = font;
    text->tiles = tiles;
    text->graphic = graphic;
    text->x = SCREEN_WIDTH / 2;
    text->y = SCREEN_HEIGHT / 2;
    text->scale = NG_GRAPHIC_SCALE_ONE;
    text->max_length = (u8)longest;
    text->length = 0;
    text->text = characters;
    NGGraphicSetVisible(graphic, 0);
    return text;
}

void NGSpriteTextDestroy(NGSpriteText *text) {
    if (!text)
        return;
    NGGraphicDestroy(text->graphic);
    text->graphic = NULL;
}

static void place(NGSpriteText *text) {
    NGGraphicSetScale(text->graphic, text->scale);
    s16 width = (s16)((NGMulu16(text->picture.width_pixels, text->scale)) >> 8);
    s16 height = (s16)((NGMulu16(text->picture.height_pixels, text->scale)) >> 8);
    NGGraphicSetPosition(text->graphic, (s16)(text->x - (width >> 1)),
                         (s16)(text->y - (height >> 1)));
}

static void copy_character(NGSpriteText *text, u8 index, char c) {
    const NGVisualAsset *font = text->font;
    u16 count = font->tiles_per_frame;
    if (c >= 'a' && c <= 'z' && (u8)(c - FIRST_CHARACTER) >= font->frame_count)
        c = (char)(c - 'a' + 'A');
    u8 frame = (u8)(c - FIRST_CHARACTER);
    if (frame >= font->frame_count)
        frame = 0;
    const u32 *from = font->tilemap + NGMulu16(frame, count);
    u32 *to = text->tiles + NGMulu16(index, count);
    u8 previous = NGBankOpen(from, font->bank);
    while (count--)
        *to++ = *from++;
    NGBankClose(previous);
}

void NGSpriteTextSet(NGSpriteText *text, const char *string) {
    if (!text || !text->graphic || !string)
        return;
    u8 length = 0;
    u8 changed = 0;
    for (; length < text->max_length && string[length]; length++) {
        if (length < text->length && text->text[length] == string[length])
            continue;
        text->text[length] = string[length];
        copy_character(text, length, string[length]);
        changed = 1;
    }

    if (length == text->length) {
        if (changed)
            NGGraphicInvalidateSource(text->graphic);
        return;
    }
    text->length = length;
    if (!length) {
        NGGraphicSetVisible(text->graphic, 0);
        return;
    }
    NGVisualAsset *picture = &text->picture;
    picture->width_tiles = (u8)(length * text->font->width_tiles);
    picture->width_pixels = (u16)(picture->width_tiles << 4);
    picture->tiles_per_frame = (u16)NGMulu16(length, text->font->tiles_per_frame);
    NGGraphicSetSize(text->graphic, picture->width_pixels, picture->height_pixels);
    NGGraphicSetSource(text->graphic, picture, picture->palette);
    place(text);
    NGGraphicSetVisible(text->graphic, 1);
}

void NGSpriteTextPlace(NGSpriteText *text, s16 x, s16 y, u16 scale) {
    if (!text || !text->graphic)
        return;
    text->x = x;
    text->y = y;
    text->scale = scale;
    place(text);
}
