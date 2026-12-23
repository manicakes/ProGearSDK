/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file ng_vramq.h
 * @brief VRAM command queue: prepare writes at any time, upload them in VBlank.
 *
 * Writing sprite registers while the picture is drawn tears it, and VBlank is
 * too short to also work out what to write. The queue separates the two: game
 * code records writes in work RAM during the frame, and NGVramQFlush() copies
 * them to VRAM at 12 cycles per word when VBlank begins.
 *
 * Tiles need not pass through the queue: NGVramQTiles() records where they are
 * in ROM, and the flush copies them from there.
 *
 * The queue holds what one VBlank can absorb. When it is full, the next write
 * waits for VBlank and uploads what is there, so nothing is ever lost.
 *
 * @code
 * u16 *p = NGVramQRun(NG_SCB4_BASE + first, 1, 3);
 * p[0] = NGSpriteSCB4(x);
 * p[1] = NGSpriteSCB4(x + 16);
 * p[2] = NGSpriteSCB4(x + 32);
 *
 * NGWaitVBlank();
 * NGVramQFlush();
 * @endcode
 *
 * NGEngineFrameStart() flushes the queue. Do not use it in interrupt handlers.
 */

#ifndef NG_VRAMQ_H
#define NG_VRAMQ_H

#include <ng_types.h>
#include <ng_math.h>

/**
 * @defgroup vramq VRAM Command Queue
 * @ingroup hal
 * @brief Deferred VRAM writes that land in VBlank.
 * @{
 */

/** Queue size in words. A full queue takes about 36 of VBlank's 40 lines. */
#define NG_VRAMQ_WORDS 2048

/** Queue words used by a run or fill besides its data */
#define NG_VRAMQ_RUN_HEADER 3

/** @cond INTERNAL
 * Entries: [0][addr][value]                    one word
 *          [count][addr][mod][value...]        copy
 *          [0x8000 | count][addr][mod][value]  fill
 *          [0xC000 | rows][addr][columns - 1][skip][bank][tiles.l][keep][change]
 *          [0x8000]                            end
 *
 * The limit moves towards the head for work that is not in the queue itself.
 */
#define _NG_VRAMQ_TILES_HEADER 9
extern u16 *ng_vramq_head;
extern u16 *ng_vramq_limit;
extern u8 ng_vramq_tiles;    /* there are tile entries */
extern u16 *ng_vramq_buffer; /* where the queue begins */
u16 *_NGVramQMakeRoom(void);

/* For a program that works ahead: a finished queue is sealed, and waits for the VBlank
 * interrupt while the next one is filled. This is the memory for it, NG_VRAMQ_WORDS + 1 words. */
void _NGVramQSetSecond(u16 *buffer);
/* The one sealed before must have been uploaded */
void _NGVramQSeal(void);
void _NGVramQUploadSealed(void);
/* What to do when the queue is full, instead of waiting for VBlank and uploading it: seal it */
extern void (*ng_vramq_overflow)(void);

static inline u16 *_NGVramQReserve(u16 words) {
    u16 *p = ng_vramq_head;
    if (p + words > ng_vramq_limit)
        p = _NGVramQMakeRoom();
    ng_vramq_head = p + words;
    return p;
}
/** @endcond */

/** @return Words that can still be uploaded in the next VBlank */
static inline u16 NGVramQFree(void) {
    return (u16)(ng_vramq_limit - ng_vramq_head);
}

/** @return 1 if nothing is waiting to be uploaded */
static inline u8 NGVramQIsEmpty(void) {
    return (ng_vramq_head == ng_vramq_buffer) ? 1 : 0;
}

/**
 * Leave some of the next VBlank to other work, such as palettes.
 * @param words Time to leave, as the number of words that could be uploaded
 */
static inline void NGVramQReserve(u16 words) {
    u16 room = NGVramQFree();
    ng_vramq_limit -= (words < room) ? words : room;
}

/**
 * Queue one word.
 * @param addr  VRAM address
 * @param value Word to write
 */
static inline void NGVramQPut(u16 addr, u16 value) {
    u16 *p = _NGVramQReserve(3);
    p[0] = 0;
    p[1] = addr;
    p[2] = value;
}

/** Queue two single words, which is faster than one after the other. */
static inline void NGVramQPut2(u16 addr, u16 value, u16 addr2, u16 value2) {
    u16 *p = _NGVramQReserve(6);
    p[0] = 0;
    p[1] = addr;
    p[2] = value;
    p[3] = 0;
    p[4] = addr2;
    p[5] = value2;
}

/**
 * Queue a run of words. The caller must fill in all of them before queueing
 * anything else.
 * @param addr  VRAM address of the first word
 * @param mod   Address step after each word
 * @param count Number of words (1 to NG_VRAMQ_WORDS - NG_VRAMQ_RUN_HEADER)
 * @return Where to store the words
 */
static inline u16 *NGVramQRun(u16 addr, u16 mod, u16 count) {
    u16 *p = _NGVramQReserve((u16)(count + NG_VRAMQ_RUN_HEADER));
    p[0] = count;
    p[1] = addr;
    p[2] = mod;
    return p + NG_VRAMQ_RUN_HEADER;
}

/**
 * Queue the same word many times.
 * @param addr  VRAM address of the first word
 * @param mod   Address step after each word
 * @param value Word to write
 * @param count Number of words (1 to 16383)
 */
static inline void NGVramQFill(u16 addr, u16 mod, u16 value, u16 count) {
    u16 *p = _NGVramQReserve(NG_VRAMQ_RUN_HEADER + 1);
    p[0] = (u16)(0x8000u | count);
    p[1] = addr;
    p[2] = mod;
    p[3] = value;
}

/** Tiles for NGVramQTiles() */
typedef struct {
    u16 addr;         /**< VRAM address of the first tile (NG_SCB1_BASE + sprite * 64) */
    const u32 *tiles; /**< SCB1 entries of the first column, from the top down */
    s16 stride;       /**< Entries from one column to the next, may be negative */
    u8 columns;       /**< Consecutive sprites to fill */
    u8 rows;          /**< Tiles in each: 1 to 32 */
    u8 bank;          /**< P-ROM bank of the tiles if they are in the banked window */
    u16 keep;         /**< Attribute bits to keep: 0xFFFF, or 0x00FF to replace the palette */
    u16 change;       /**< Attribute bits to invert after that: flip bits, new palette */
} NGVramQTileBlock;

/**
 * Queue a block of tiles to be copied straight from ROM.
 *
 * This takes no time during the frame however large the block is, and 24 cycles
 * per tile in VBlank (36 when attributes change). The entries must stay as they
 * are until the flush.
 */
void NGVramQTiles(const NGVramQTileBlock *block);

/** Words of the queue's capacity that a block takes */
static inline u16 NGVramQTilesCost(u8 columns, u8 rows, u8 changed) {
    u16 column = (u16)(rows * 2u + (changed ? rows : 0u) + 6u);
    return (u16)(NGMulu16(columns, column) + _NG_VRAMQ_TILES_HEADER + 5u);
}

/** @cond INTERNAL */
static inline void _NGVramQPutTiles(const NGVramQTileBlock *b, u8 changed, u16 cost) {
    u16 *p = ng_vramq_head;
    if (cost > NGVramQFree() && p != ng_vramq_buffer)
        p = _NGVramQMakeRoom();
    u16 *out = p;
    *out++ = (u16)(0xC000u | (changed ? 0x2000u : 0u) | b->rows);
    *out++ = b->addr;
    *out++ = (u16)(b->columns - 1);
    *out++ = (u16)((b->stride - (s16)b->rows) * 4);
    *out++ = b->bank;
    *out++ = (u16)((u32)b->tiles >> 16);
    *out++ = (u16)(u32)b->tiles;
    *out++ = b->keep;
    *out++ = b->change;
    ng_vramq_head = out;
    ng_vramq_tiles = 1;
    u16 beyond = (u16)(cost - _NG_VRAMQ_TILES_HEADER);
    ng_vramq_limit = (beyond < NGVramQFree()) ? ng_vramq_limit - beyond : out;
}
/** @endcond */

/** Write everything queued to VRAM now. Call at the start of VBlank. */
void NGVramQFlush(void);

/** Forget everything queued. */
void NGVramQClear(void);

/** @} */ /* end of vramq group */

#endif /* NG_VRAMQ_H */
