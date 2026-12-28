/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file ng_save.c
 * @brief Save data implementation
 *
 * The cartridge header gives the system ROM one block of work RAM to keep, which
 * link.ld puts at the start of RAM. It begins with this header.
 */

#include <ng_save.h>
#include <ng_hardware.h>

typedef struct {
    u16 debug_dips; /* Belong to the system ROM's developer mode */
    char title[NG_CARD_TITLE_LEN];
    u16 size; /* From here on, this is what the checksum covers */
    u16 version;
    u16 checksum;
} SaveHeader;

/* First in the block, see link.ld */
__attribute__((section(".save.header"), used)) SaveHeader ng_save_header;

extern u8 __save_end[]; /* link.ld */

__attribute__((weak)) const u16 ng_save_version = 1;

__attribute__((weak)) void NGSaveDefaults(void) {}

#define DATA_START ((u8 *)(&ng_save_header + 1))

/* In the size, which is far smaller: the program gave control back while there were credits. The
 * header is the only thing that the system ROM keeps from one start to the next */
#define ENDED_WITH_CREDITS 0x8000u

u8 ng_save_ended = 0; /* That is how it was before this start, see ng_arcade.c */

static u16 data_size(void) {
    return (u16)((u32)__save_end - (u32)DATA_START);
}

/* Fletcher's checksum over words: unlike a sum it notices exchanged values. The
 * first number is not 0, so that cleared memory is not taken for a save. */
static u16 checksum(void) {
    u16 a = (u16)(0x5A17u + data_size());
    u16 b = ng_save_version;
    const u16 *p = (const u16 *)DATA_START;
    for (u16 n = (u16)(data_size() >> 1); n; n--) {
        a = (u16)(a + *p++);
        b = (u16)(b + a);
    }
    return (u16)(a ^ (u16)((b << 7) | (b >> 9)));
}

static u8 is_valid(void) {
    return ng_save_header.size == data_size() && ng_save_header.version == ng_save_version &&
           ng_save_header.checksum == checksum();
}

void NGSaveCommit(void) {
    ng_save_header.size = (u16)(data_size() | (ng_save_header.size & ENDED_WITH_CREDITS));
    ng_save_header.version = ng_save_version;
    ng_save_header.checksum = checksum();
}

/* Called by NGArcadeEnd() */
void ng_save_end(u8 with_credits) {
    ng_save_header.size &= (u16)~ENDED_WITH_CREDITS;
    if (with_credits)
        ng_save_header.size |= ENDED_WITH_CREDITS;
}

void NGSaveReset(void) {
    u16 *p = (u16 *)DATA_START;
    for (u16 n = (u16)(data_size() >> 1); n; n--)
        *p++ = 0;
    NGSaveDefaults();
    NGSaveCommit();
}

/* Called by crt0.s before main(): fresh is set for the system ROM's request to
 * set up new data */
void ng_save_start(u8 fresh) {
    if (!fresh)
        ng_save_ended = (ng_save_header.size & ENDED_WITH_CREDITS) ? 1 : 0;
    ng_save_end(0);
    if (fresh) {
        ng_save_header.debug_dips = 0;
        for (u8 i = 0; i < NG_CARD_TITLE_LEN; i++)
            ng_save_header.title[i] = ' ';
    }
    if (fresh || !is_valid())
        NGSaveReset();
}

/* The card gets everything from the title on */
#define CARD_DATA ((void *)ng_save_header.title)

static u16 card_size(void) {
    return (u16)((u32)__save_end - (u32)CARD_DATA);
}

NGCardResult NGSaveToCard(u8 slot, const char *title) {
    for (u8 i = 0; i < NG_CARD_TITLE_LEN; i++)
        ng_save_header.title[i] = (title && *title) ? *title++ : ' ';
    NGSaveCommit();
    return NGMemcardSave(slot, CARD_DATA, card_size());
}

NGCardResult NGSaveFromCard(u8 slot) {
    /* There may be no memory for a second copy, so check the save's first block
     * before anything is overwritten */
    union {
        u16 align;
        u8 bytes[NG_CARD_BLOCK_SIZE];
    } first;
    NGCardResult result = NGMemcardLoad(slot, first.bytes, sizeof(first));
    if (result != NG_CARD_OK)
        return result;
    const u16 *head = (const u16 *)&first.bytes[NG_CARD_TITLE_LEN];
    if (head[0] != data_size() || head[1] != ng_save_version)
        return NG_CARD_NOT_FOUND;

    result = NGMemcardLoad(slot, CARD_DATA, card_size());
    if (result == NG_CARD_OK && is_valid())
        return NG_CARD_OK;
    NGSaveReset();
    return (result == NG_CARD_OK) ? NG_CARD_DAMAGED : result;
}
