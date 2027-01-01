/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file flapboard.c
 * @brief Drums of flaps, and a tile map in RAM that shows them.
 *
 * The map is stored column by column, like all tile maps of visual assets, so VBlank can copy it.
 */

#include <flapboard.h>
#include <ng_bank.h>
#include <ng_math.h>

#define MAX_COLUMNS 32

enum { STANDS, TURNS, HURRIES };

NGFlapBoard *NGFlapBoardCreate(NGArena *arena, const NGFlapBoardConfig *config) {
    const NGVisualAsset *flaps = config->flaps;
    if (!flaps || !flaps->tilemap || flaps->shapes || flaps->width_tiles != 1 || !config->steps ||
        !config->columns || config->columns > MAX_COLUMNS || !config->rows)
        return NULL;
    u16 count = (u16)NGMulu16(config->columns, config->rows);
    u16 high = flaps->tiles_per_frame;

    NGArenaMark mark = NGArenaSave(arena);
    NGFlapBoard *board = NG_ARENA_ALLOC(arena, NGFlapBoard);
    u32 *tiles = NGArenaAlloc(arena, NGMulu16(count, high) * sizeof(u32));
    NGFlap *cells = NGArenaAlloc(arena, count * sizeof(NGFlap));
    u8 *turning = NGArenaAlloc(arena, config->rows);
    u8 pitch = config->pitch ? config->pitch : 16;
    NGGraphicConfig shape = {.width = (u16)(config->columns << 4),
                             .height = (u16)NGMulu16(config->rows, flaps->height_pixels),
                             .tile_mode = NG_GRAPHIC_TILE_CLIP,
                             .layer = config->layer};
    NGGraphic *graphic = (board && tiles && cells && turning) ? NGGraphicCreate(&shape) : NULL;
    if (!graphic) {
        NGArenaRestore(arena, mark);
        return NULL;
    }

    board->picture = *flaps;
    board->picture.tilemap = tiles;
    board->picture.bank = 0;
    board->picture.frame_count = 1;
    board->picture.palette = NG_PAL_PER_TILE;
    board->picture.palette_data = NULL; /* Each tile has a palette of the game */
    board->picture.width_tiles = config->columns;
    board->picture.width_pixels = shape.width;
    board->picture.height_pixels = shape.height;
    board->picture.tiles_per_frame = (u16)NGMulu16(count, high);
    board->picture.height_tiles = (u8)NGMulu16(config->rows, high);
    board->config = *config;
    if (!config->speed)
        board->config.speed = 2;
    board->tiles = tiles;
    board->flaps = cells;
    board->turning = turning;
    board->graphic = graphic;
    board->changed = 1;
    board->clock = 0;
    board->size = (u16)(high << 2);
    board->character = (u16)NGMulu16(board->size, config->steps);
    u16 characters = 0;
    while (config->drum[characters])
        characters++;
    board->end = (u16)NGMulu16(characters, board->character);
    board->digits = 0xFFFF;
    if (characters > 10 && config->drum[characters - 1] == '9')
        board->digits = (u16)(board->end - NGMulu16(10, board->character));

    for (u8 row = 0; row < config->rows; row++) {
        turning[row] = STANDS;
        for (u8 column = 0; column < config->columns; column++)
            NGFlapBoardSetPicture(board, column, row, 0);
        NGFlapBoardSetPalette(board, 0, row, config->columns, flaps->palette);
    }
    NGGraphicSetSource(graphic, &board->picture, NG_PAL_PER_TILE);
    NGGraphicSetScaleXY(graphic, (u16)(pitch << 4), NG_GRAPHIC_SCALE_ONE);
    return board;
}

void NGFlapBoardDestroy(NGFlapBoard *board) {
    if (!board)
        return;
    NGGraphicDestroy(board->graphic);
    board->graphic = NULL;
}

void NGFlapBoardSetPos(NGFlapBoard *board, s16 x, s16 y) {
    NGGraphicSetPosition(board->graphic, x, y);
}

static u32 *tiles_at(const NGFlapBoard *board, u8 column, u8 row) {
    u16 high = board->config.flaps->tiles_per_frame;
    return board->tiles + NGMulu16((u16)(NGMulu16(column, board->config.rows) + row), high);
}

/* A picture, in bytes of the tile map of the asset. It has to be in the ROM bank that is open. The
 * third byte of each tile is its palette, which stays */
static inline void show(const u32 *pictures, u16 picture, u32 *to, u16 high) {
    const u16 *from = (const u16 *)(const void *)((const u8 *)pictures + picture);
    u16 *tile = (u16 *)(void *)to;
    do {
        *tile++ = *from++;
        ((u8 *)tile)[1] = ((const u8 *)from)[1];
        tile++, from++;
    } while (--high);
}

/* === Texts === */

/* Where the picture of a character at rest is */
static u16 find(const NGFlapBoard *board, char c) {
    if (c >= 'a' && c <= 'z')
        c = (char)(c - 'a' + 'A');
    if (c >= '0' && c <= '9' && board->digits != 0xFFFF)
        return (u16)(board->digits + NGMulu16((u16)(c - '0'), board->character));
    u16 at = 0;
    for (const char *drum = board->config.drum; *drum; drum++) {
        if (*drum == c)
            return at;
        at = (u16)(at + board->character);
    }
    return 0;
}

void NGFlapBoardPrint(NGFlapBoard *board, u8 column, u8 row, const char *text, u8 wave) {
    u8 delay = 0;
    if (row >= board->config.rows)
        return;
    NGFlap *flap = board->flaps + NGMulu16(row, board->config.columns) + column;
    for (; *text && column < board->config.columns; column++, flap++) {
        u8 stood = flap->at == flap->goal;
        flap->goal = find(board, *text++);
        if (flap->at != flap->goal) {
            if (stood)
                flap->wait = delay;
            board->turning[row] = TURNS;
        }
        delay = (u8)NG_MIN(delay + wave, 255);
    }
}

static void place(NGFlapBoard *board, u8 column, u8 row, u16 picture, u16 at) {
    if (row >= board->config.rows || column >= board->config.columns)
        return;
    const NGVisualAsset *asset = board->config.flaps;
    NGFlap *flap = board->flaps + NGMulu16(row, board->config.columns) + column;
    flap->at = flap->goal = at;
    flap->step = board->config.steps;
    flap->wait = 0;
    u8 previous = NGBankOpen(asset->tilemap, asset->bank);
    show(asset->tilemap, picture, tiles_at(board, column, row), asset->tiles_per_frame);
    NGBankClose(previous);
    board->changed = 1;
}

void NGFlapBoardSet(NGFlapBoard *board, u8 column, u8 row, const char *text) {
    for (; *text && column < board->config.columns; column++) {
        u16 at = find(board, *text++);
        place(board, column, row, at, at);
    }
}

void NGFlapBoardSetPicture(NGFlapBoard *board, u8 column, u8 row, u16 frame) {
    place(board, column, row, (u16)NGMulu16(frame, board->size), 0);
}

void NGFlapBoardSetPalette(NGFlapBoard *board, u8 column, u8 row, u8 count, u8 palette) {
    for (; count-- && column < board->config.columns && row < board->config.rows; column++) {
        u8 *tile = (u8 *)tiles_at(board, column, row);
        for (u16 high = board->config.flaps->tiles_per_frame; high--; tile += 4)
            tile[2] = palette;
    }
    board->changed = 1;
}

/* === Turning === */

#define LAST 2 /* So many flaps are still seen of one that hurries */

void NGFlapBoardHurry(NGFlapBoard *board, u8 row) {
    if (row >= board->config.rows || !board->turning[row])
        return;
    board->turning[row] = HURRIES;
    u16 character = board->character;
    NGFlap *flap = board->flaps + NGMulu16(row, board->config.columns);
    for (u8 column = 0; column < board->config.columns; column++, flap++) {
        flap->wait = 0;
        if (flap->at == flap->goal)
            continue;
        /* Back from the goal, on the drum that it is on */
        u8 numbers = !flap->at || flap->at >= board->digits;
        u16 at = flap->goal;
        u16 from = flap->at < board->end ? flap->at : (u16)(flap->at - board->end); /* The blank */
        for (u8 i = 0; i < LAST; i++) {
            if (at)
                at = numbers && at == board->digits ? 0 : (u16)(at - character);
            else
                at = (u16)(board->end - character);
            if ((u16)(from - at) < character)
                break; /* It is not further from there */
        }
        if ((u16)(from - at) >= character) {
            flap->at = at;
            flap->step = board->config.steps;
        }
    }
}

/* Up to 32 flaps turn in many rows at once, so this is where the time goes */
static u16 turn_row(NGFlapBoard *board, u8 row, u8 pause) {
    const u32 *pictures = board->config.flaps->tilemap;
    u16 high = board->config.flaps->tiles_per_frame, size = board->size;
    u16 stride = (u16)NGMulu16(board->config.rows, size);
    u16 digits = board->digits, end = board->end;
    u8 steps = board->config.steps;
    u8 left = 0;
    u16 fallen = 0;

    NGFlap *flap = board->flaps + NGMulu16(row, board->config.columns);
    u8 *to = (u8 *)(board->tiles + NGMulu16(row, high));
    for (u16 columns = board->config.columns; columns--; flap++, to += stride) {
        u16 at = flap->at, goal = flap->goal;
        if (at == goal)
            continue;
        if (flap->wait) {
            left = 1;
            flap->wait = flap->wait > pause ? (u8)(flap->wait - pause) : 0;
            continue;
        }
        if (!at && goal >= digits)
            at = end;
        at = (u16)(at + size);
        if (!--flap->step) { /* It has fallen */
            fallen++;
            if (at == end)
                at = 0;
            else if (at > end)
                at = digits;
            flap->step = steps;
            if (at != goal && steps > 1) { /* No rest on the way */
                if (!at && goal >= digits)
                    at = end;
                at = (u16)(at + size);
                flap->step--;
            }
        }
        flap->at = at;
        if (at != goal)
            left = 1;
        show(pictures, at, (u32 *)(void *)to, high);
    }
    if (!left)
        board->turning[row] = STANDS;
    return fallen;
}

u16 NGFlapBoardUpdate(NGFlapBoard *board) {
    const NGFlapBoardConfig *c = &board->config;
    u16 fallen = 0;
    u8 previous = NGBankOpen(c->flaps->tilemap, c->flaps->bank);

    /* Not all rows in the same frame */
    if (++board->clock >= c->speed)
        board->clock = 0;
    u8 clock = board->clock;
    for (u8 row = 0; row < c->rows; row++) {
        u8 turns = board->turning[row];
        if (turns == HURRIES || (turns && !clock)) {
            fallen = (u16)(fallen + turn_row(board, row, turns == HURRIES ? 1 : c->speed));
            board->changed = 1;
        }
        if (++clock >= c->speed)
            clock = 0;
    }
    NGBankClose(previous);
    if (board->changed) {
        board->changed = 0;
        NGGraphicInvalidateSource(board->graphic);
    }
    return fallen;
}
