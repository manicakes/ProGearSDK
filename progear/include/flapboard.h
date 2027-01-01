/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file flapboard.h
 * @brief Boards of split flaps, as in old stations and airports.
 *
 * Every character is a drum with flaps that turns only one way. So on its way to the next letter
 * it passes all those between, and a board that changes is a wave of them. Made for departures,
 * scores, clocks and anything else that should be read with suspense.
 *
 * The flaps are a visual asset, one tile wide. For each character of the drum it has `steps`
 * pictures one after the other: the first one at rest, and then the next one falling over it. After
 * the last character come `steps` more, of which the first one is not used: the first digit falls
 * over the blank. Numbers do not go through the letters.
 *
 * The board is one graphic with one hardware sprite for each column, whatever its height. The chip
 * can pull these closer together than 16 pixels, by leaving out some of their columns of pixels.
 */

#ifndef NG_FLAPBOARD_H
#define NG_FLAPBOARD_H

#include <ng_types.h>
#include <ng_arena.h>
#include <graphic.h>
#include <visual.h>

/**
 * @defgroup flapboard Split-Flap Boards
 * @ingroup sdk
 * @brief Boards whose letters flip through the alphabet until the right one is there.
 * @{
 */

/** How a board is made */
typedef struct {
    const NGVisualAsset *flaps; /**< See above. 16 pixels wide, not trimmed */
    const char *drum;           /**< The characters in their order. The first one is the blank, and
                                     if there are digits, the last ten are "0123456789" */
    u8 steps;                   /**< Pictures for each character */
    u8 speed;                   /**< Frames for each picture. 0 = 2 */
    u8 columns, rows;
    u8 pitch; /**< Pixels from one column to the next, up to 16. 0 = 16 */
    NGGraphicLayer layer;
} NGFlapBoardConfig;

/** One character on the board. Its pictures are counted in bytes of the tile map */
typedef struct {
    u16 at, goal;
    u8 step; /* So many pictures until the next character has fallen */
    u8 wait; /* Frames until it begins */
} NGFlap;

/** A board */
typedef struct {
    NGVisualAsset picture; /* What is on it now, in RAM */
    NGFlapBoardConfig config;
    u32 *tiles;
    NGFlap *flaps;
    u8 *turning; /* For each row, see NGFlapBoardUpdate() */
    NGGraphic *graphic;
    u16 size;      /* Of a picture, in bytes of the tile map */
    u16 character; /* Of all pictures of a character */
    u16 digits;    /* Where the 0 is. Without digits, nothing is that far */
    u16 end;       /* The 0 that falls over the blank */
    u8 changed;
    u8 clock;
} NGFlapBoard;

/**
 * Create a board. It is blank, at the upper left corner of the screen.
 *
 * @param arena  Where to take the memory from: 6 bytes for each flap and 4 for each of its tiles
 * @param config How it is made
 * @return Board, or NULL if the arena is full or there are no graphics left
 */
NGFlapBoard *NGFlapBoardCreate(NGArena *arena, const NGFlapBoardConfig *config);

/** Give the graphic back. */
void NGFlapBoardDestroy(NGFlapBoard *board);

/** Its upper left corner on the screen. */
void NGFlapBoardSetPos(NGFlapBoard *board, s16 x, s16 y);

/**
 * Let the flaps turn until they show a text.
 *
 * Those that show the right letter already stay as they are, and others can be told to go
 * somewhere else on their way. Small letters turn into capitals, and what is not on the drum is blank.
 *
 * @param board  Board
 * @param column Where the text begins
 * @param row    Row
 * @param text   Text. What does not fit is cut off
 * @param wave   So many frames later than the flap to its left each one begins. 0 = all at once
 */
void NGFlapBoardPrint(NGFlapBoard *board, u8 column, u8 row, const char *text, u8 wave);

/** Show a text at once. Nothing turns. */
void NGFlapBoardSet(NGFlapBoard *board, u8 column, u8 row, const char *text);

/** Whatever turns in a row gets there now: only the last flaps are seen, twice as fast. */
void NGFlapBoardHurry(NGFlapBoard *board, u8 row);

/** Does anything turn in a row? */
static inline u8 NGFlapBoardIsTurning(const NGFlapBoard *board, u8 row) {
    return board->turning[row];
}

/**
 * Give flaps other colors. They keep them while they turn.
 *
 * @param board   Board
 * @param column  First flap
 * @param row     Row
 * @param count   Number of flaps
 * @param palette Hardware palette
 */
void NGFlapBoardSetPalette(NGFlapBoard *board, u8 column, u8 row, u8 count, u8 palette);

/** Show any picture of the asset in place of a flap: a lamp, a sign. It counts as blank. */
void NGFlapBoardSetPicture(NGFlapBoard *board, u8 column, u8 row, u16 frame);

/**
 * Turn. Call this in every frame.
 *
 * @return How many flaps have fallen in this frame, for the clatter
 */
u16 NGFlapBoardUpdate(NGFlapBoard *board);

/** The graphic, for its visibility and z-order. */
static inline NGGraphic *NGFlapBoardGetGraphic(const NGFlapBoard *board) {
    return board->graphic;
}

/** @} */ /* end of flapboard group */

#endif /* NG_FLAPBOARD_H */
