/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#include <ng_vramq.h>
#include <ng_bank.h>
#include <ng_hardware.h>
#include <ng_interrupt.h>

static u16 buffer[NG_VRAMQ_WORDS + 1]; /* one more for the end marker */
u16 *ng_vramq_buffer = buffer;
u16 *ng_vramq_head = buffer;
u16 *ng_vramq_limit = buffer + NG_VRAMQ_WORDS;
u8 ng_vramq_tiles;
void (*ng_vramq_overflow)(void);

#define END 0x8000

/* The buffer that is not being filled, and what is in it */
static u16 *other;
static volatile u8 sealed;
static u8 sealed_tiles;

void NGVramQClear(void) {
    ng_vramq_head = ng_vramq_buffer;
    ng_vramq_limit = ng_vramq_buffer + NG_VRAMQ_WORDS;
    ng_vramq_tiles = 0;
}

void NGVramQTiles(const NGVramQTileBlock *b) {
    if (b->columns == 0 || b->rows == 0)
        return;
    u8 changed = (b->keep != 0xFFFF || b->change != 0) ? 1 : 0;
    _NGVramQPutTiles(b, changed, NGVramQTilesCost(b->columns, b->rows, changed));
}

/* Call with interrupts disabled: a raster handler moves VRAMADDR, which would send the rest of
 * a run to the wrong place */
static void upload(const u16 *src, u8 tiles) {
#ifdef __CPPCHECK__
    volatile u16 *vram = (volatile u16 *)NG_VRAM_BASE;
    for (;;) {
        u16 control = *src++;
        u16 count = control & 0x7FFF;
        if (control == END)
            break;
        if ((control & 0xC000) == 0xC000) {
            src += _NG_VRAMQ_TILES_HEADER - 1;
            continue;
        }
        vram[0] = *src++;
        if (control == 0) {
            vram[1] = *src++;
            continue;
        }
        vram[2] = *src++;
        while (count--)
            vram[1] = (control & 0x8000) ? *src : *src++;
        if (control & 0x8000)
            src++;
    }
#else
    /* Data writes are 12 cycles apart or more, as in the NG_VRAM_*_FAST macros.
     * a1 points at VRAMRW, with VRAMADDR below and VRAMMOD above it.
     *
     * Tiles: d1 keep, d2 address, d3 columns, d4 skip, d5 change, d6 blocks of
     * 16 rows, a2 tiles, a3 where to enter the unrolled loop */
    __asm__ volatile("    lea     0x3C0002, %%a1\n"
                     "1:  move.w  (%[src])+, %%d0\n"
                     "    beq.s   5f\n"
                     "    bmi.s   6f\n"
                     /* copy: the odd words first, then blocks of 16 */
                     "    move.w  (%[src])+, -2(%%a1)\n"
                     "    move.w  (%[src])+, 2(%%a1)\n"
                     "    moveq   #15, %%d1\n"
                     "    and.w   %%d0, %%d1\n"
                     "    lsr.w   #4, %%d0\n"
                     "    add.w   %%d1, %%d1\n"
                     "    neg.w   %%d1\n"
                     "    jmp     3f(%%pc, %%d1.w)\n"
                     "2:\n"
                     "    .rept   16\n"
                     "    move.w  (%[src])+, (%%a1)\n"
                     "    .endr\n"
                     "3:  dbf     %%d0, 2b\n"
                     "    bra.s   1b\n"
                     /* one word: address and data with one long write */
                     "5:  move.l  (%[src])+, -2(%%a1)\n"
                     "    bra.s   1b\n"
                     /* fill, or the end */
                     "6:  add.w   %%d0, %%d0\n"
                     "    beq     9f\n"
                     "    bmi.s   10f\n"
                     "    lsr.w   #1, %%d0\n"
                     "    subq.w  #1, %%d0\n"
                     "    move.w  (%[src])+, -2(%%a1)\n"
                     "    move.w  (%[src])+, 2(%%a1)\n"
                     "    move.w  (%[src])+, %%d1\n"
                     "7:  move.w  %%d1, (%%a1)\n"
                     "    dbf     %%d0, 7b\n"
                     "    bra     1b\n"
                     /* tiles from ROM */
                     "10: move.w  (%[src])+, %%d2\n"
                     "    move.w  (%[src])+, %%d3\n"
                     "    move.w  (%[src])+, %%d4\n"
                     "    move.w  (%[src])+, 0x2FFFF0\n"
                     "    move.l  (%[src])+, %%a2\n"
                     "    move.w  (%[src])+, %%d1\n"
                     "    move.w  (%[src])+, %%d5\n"
                     "    move.w  #1, 2(%%a1)\n"
                     "    moveq   #15, %%d6\n"
                     "    lsr.w   #1, %%d0\n"
                     "    and.w   %%d0, %%d6\n"
                     "    move.w  %%d6, %%d7\n"
                     "    btst    #13, %%d0\n"
                     "    bne.s   20f\n"
                     /* as they are: 4 bytes of code per tile */
                     "    lsl.w   #2, %%d7\n"
                     "    neg.w   %%d7\n"
                     "    lea     13f(%%pc, %%d7.w), %%a3\n"
                     "    moveq   #0x30, %%d6\n"
                     "    and.w   %%d0, %%d6\n"
                     "    lsr.w   #4, %%d6\n"
                     "    moveq   #64, %%d1\n"
                     "11: move.w  %%d2, -2(%%a1)\n"
                     "    move.w  %%d6, %%d7\n"
                     "    jmp     (%%a3)\n"
                     "12:\n"
                     "    .rept   16\n"
                     "    move.w  (%%a2)+, (%%a1)\n"
                     "    move.w  (%%a2)+, (%%a1)\n"
                     "    .endr\n"
                     "13: dbf     %%d7, 12b\n"
                     "    add.w   %%d4, %%a2\n"
                     "    add.w   %%d1, %%d2\n"
                     "    dbf     %%d3, 11b\n"
                     "    bra     1b\n"
                     /* with other attributes: 10 bytes of code per tile */
                     "20: add.w   %%d7, %%d7\n"
                     "    move.w  %%d7, %%d6\n"
                     "    lsl.w   #2, %%d7\n"
                     "    add.w   %%d6, %%d7\n"
                     "    neg.w   %%d7\n"
                     "    lea     23f(%%pc), %%a3\n"
                     "    add.w   %%d7, %%a3\n"
                     "    moveq   #0x30, %%d6\n"
                     "    and.w   %%d0, %%d6\n"
                     "    lsr.w   #4, %%d6\n"
                     "21: move.w  %%d2, -2(%%a1)\n"
                     "    move.w  %%d6, %%d7\n"
                     "    jmp     (%%a3)\n"
                     "22:\n"
                     "    .rept   16\n"
                     "    move.w  (%%a2)+, (%%a1)\n"
                     "    move.w  (%%a2)+, %%d0\n"
                     "    and.w   %%d1, %%d0\n"
                     "    eor.w   %%d5, %%d0\n"
                     "    move.w  %%d0, (%%a1)\n"
                     "    .endr\n"
                     "23: dbf     %%d7, 22b\n"
                     "    add.w   %%d4, %%a2\n"
                     "    add.w   #64, %%d2\n"
                     "    dbf     %%d3, 21b\n"
                     "    bra     1b\n"
                     "9:\n"
                     : [src] "+a"(src)
                     :
                     : "d0", "d1", "d2", "d3", "d4", "d5", "d6", "d7", "a1", "a2", "a3", "cc",
                       "memory");
#endif

    ((vu16 *)NG_VRAM_BASE)[2] = 1; /* what most code expects */
    if (tiles)
        NGBankSelectForce(NGBankGetCurrent());
}

void NGVramQFlush(void) {
    if (ng_vramq_head == ng_vramq_buffer && !sealed) {
        NGVramQClear(); /* What was reserved in the VBlank is free again */
        return;
    }
    u16 sr = NGInterruptDisable();
    _NGVramQUploadSealed();
    *ng_vramq_head = END;
    upload(ng_vramq_buffer, ng_vramq_tiles);
    NGVramQClear();
    NGInterruptRestore(sr);
}

void _NGVramQSetSecond(u16 *memory) {
    other = memory;
}

void _NGVramQSeal(void) {
    u16 *full = ng_vramq_buffer;
    *ng_vramq_head = END;
    sealed_tiles = ng_vramq_tiles;
    ng_vramq_buffer = other;
    other = full;
    NGVramQClear();
    sealed = 1;
}

void _NGVramQUploadSealed(void) {
    if (!sealed)
        return;
    u16 sr = NGInterruptDisable();
    upload(other, sealed_tiles);
    sealed = 0;
    NGInterruptRestore(sr);
}

/* The queue is full: wait for the first lines of VBlank and upload it. This
 * asks the beam position, not the interrupt flag, so it also works with
 * interrupts disabled and does not hide the lost frame from NGWaitVBlank(). */
u16 *_NGVramQMakeRoom(void) {
    if (ng_vramq_overflow) {
        ng_vramq_overflow();
        return ng_vramq_buffer;
    }
    const u16 vblank_line = 0x1F0;
    while ((u16)(((NG_REG_LSPCMODE >> 7) & 0x1FF) - vblank_line) >= 8)
        NGWatchdogKick();
    NGVramQFlush();
    return ng_vramq_buffer;
}
