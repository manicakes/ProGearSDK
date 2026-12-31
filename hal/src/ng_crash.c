/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file ng_crash.c
 * @brief Crash screen of debug builds.
 *
 * Debug builds link this file, and hal/rom/link.ld then points the exception
 * vectors here. In other builds they lead to the system ROM, which starts over.
 */

#include <ng_log.h>
#include <ng_fix.h>
#include <ng_hardware.h>
#include <ng_interrupt.h>
#include <ng_sprite.h>

#include "log_internal.h"

#define STACK_TOP   0x10F300u
#define ROM_SIZE    0x100000u
#define MAX_CALLERS 8

/* Set by the code below: which vector, and D0-D7, A0-A7 */
u16 ng_crash_vector;
u32 ng_crash_registers[16];
void _ng_crash(void) __attribute__((noreturn, used));

#ifndef __CPPCHECK__
#define STUB(n)                                \
    "    .globl ng_crash_" #n "\n"             \
    "ng_crash_" #n ":\n"                       \
    "    move.w  #" #n ", ng_crash_vector.l\n" \
    "    bra.w   1f\n"
__asm__("    .section .text.ng_crash_stubs, \"ax\"\n"
        "    .even\n" STUB(2) STUB(3) STUB(4) STUB(5) STUB(6) STUB(7) STUB(8) STUB(9) STUB(10)
            STUB(11) STUB(15) STUB(24) "1:  movem.l %d0-%d7/%a0-%a7, ng_crash_registers.l\n"
                                       "    move.w  #0x2700, %sr\n"
                                       "    jmp     _ng_crash.l\n"
                                       "    .text\n");
#endif

static const char *const names[12] = {
    [2] = "BUS ERROR",
    [3] = "ADDRESS ERROR",
    [4] = "ILLEGAL INSTRUCTION",
    [5] = "DIVISION BY ZERO",
    [6] = "CHK INSTRUCTION",
    [7] = "TRAPV INSTRUCTION",
    [8] = "PRIVILEGE VIOLATION",
    [9] = "TRACE",
    [10] = "ILLEGAL INSTRUCTION (LINE A)",
    [11] = "ILLEGAL INSTRUCTION (LINE F)",
};

static u8 row;

static void print(const char *text) {
    NGTextPrint(NGFixLayoutXY(NG_FIX_SAFE_LEFT, row++), 0, text);
}

/* Whatever the game was doing: black, no shadow, and palette 0 as text needs it */
static void prepare_screen(void) {
    NGInterruptDisable();
    NGTimerDisable();
    NG_REG_NOSHADOW = 0;
    NG_REG_PALBANK0 = 0;
    *(vu16 *)0x400002 = 0x7FFF;
    *(vu16 *)0x400004 = 0x2004;
    *(vu16 *)0x401FFE = 0x2004;
    /* Sprites without height are not drawn */
    for (u16 i = 0; i < 381; i++) {
        NG_VRAM_DECLARE_BASE();
        NG_VRAM_SET_ADDR_FAST((u16)(NG_SCB3_BASE + i));
        NG_VRAM_WRITE_FAST(0);
    }
    ng_fix_layer = NG_FIX_VRAM;
    ng_fix_watched = 0;
    NGFixClearAll();
    NGTextSetFont(768);
    row = 3;
}

/* Does the code before an address call something, so that it may return there? */
static u8 follows_call(u32 address) {
    if (address < 0x200 || address >= ROM_SIZE || (address & 1))
        return 0;
    const u16 *code = (const u16 *)address;
    return code[-3] == 0x4EB9 ||                                  /* jsr address */
           code[-2] == 0x4EBA || (code[-2] & 0xFFF8) == 0x4EA8 || /* jsr d(pc), jsr d(an) */
           code[-2] == 0x6100 ||                                  /* bsr.w */
           (code[-1] & 0xFFF8) == 0x4E90 ||                       /* jsr (an) */
           ((code[-1] & 0xFF00) == 0x6100 && (code[-1] & 0xFF));  /* bsr.s */
}

static void print_callers(u32 stack) {
    char line[NG_FIX_WIDTH];
    u8 found = 0;
    u16 length = 0;
    if (stack & 1)
        return;
    print("CALLED FROM");
    for (; stack + 4 <= STACK_TOP && stack >= 0x100000u && found < MAX_CALLERS; stack += 2) {
        u32 address = *(const u32 *)stack;
        if (!follows_call(address))
            continue;
        length = (u16)(length + NGTextFormat(line + length, (u16)(sizeof(line) - length), "%06lx ",
                                             address));
        stack += 2;
        found++;
        if ((found & 3) == 0) {
            print(line);
            NGLog("  %s", line);
            length = 0;
        }
    }
    if (found & 3) {
        print(line);
        NGLog("  %s", line);
    }
    row++;
}

static void __attribute__((noreturn)) finish(void) {
    print("LOG");
    for (u8 i = 0; i < NG_LOG_KEPT; i++) {
        const char *line = _ng_log_lines[(_ng_log_next + i) & (NG_LOG_KEPT - 1)];
        if (*line)
            print(line);
    }
    for (;;)
        NGWatchdogKick();
}

/* Keep what the program logged on screen, not what is logged below */
static void keep_log(char copy[NG_LOG_KEPT][NG_LOG_LENGTH]) {
    for (u8 i = 0; i < NG_LOG_KEPT; i++) {
        for (u8 j = 0; j < NG_LOG_LENGTH; j++)
            copy[i][j] = _ng_log_lines[(_ng_log_next + i) & (NG_LOG_KEPT - 1)][j];
    }
}

static void restore_log(char copy[NG_LOG_KEPT][NG_LOG_LENGTH]) {
    _ng_log_next = 0;
    for (u8 i = 0; i < NG_LOG_KEPT; i++) {
        for (u8 j = 0; j < NG_LOG_LENGTH; j++)
            _ng_log_lines[i][j] = copy[i][j];
    }
}

void _ng_crash(void) {
    char log[NG_LOG_KEPT][NG_LOG_LENGTH];
    char line[NG_FIX_WIDTH];
    const u32 *r = ng_crash_registers;
    u32 stack = r[15];
    keep_log(log);
    prepare_screen();

    const char *name = (ng_crash_vector < 12) ? names[ng_crash_vector] : NULL;
    print(name ? name : "UNEXPECTED INTERRUPT");
    row++;

    /* Bus and address errors put more on the stack: what was accessed */
    const u16 *frame = (const u16 *)stack;
    u32 address = 0;
    if (ng_crash_vector == 2 || ng_crash_vector == 3) {
        address = ((u32)frame[1] << 16) | frame[2];
        frame += 4;
    }
    u32 pc = ((u32)frame[1] << 16) | frame[2];
    NGLog("CRASH %s pc=%06lx address=%06lx", name ? name : "?", pc, address);
    NGTextFormat(line, sizeof(line), "PC %06lx  SR %04x  ADDRESS %06lx", pc, frame[0], address);
    print(line);
    row++;
    for (u8 i = 0; i < 16; i += 4) {
        NGTextFormat(line, sizeof(line), "%c%d %08lx %08lx %08lx %08lx", (i < 8) ? 'D' : 'A', i & 7,
                     r[i], r[i + 1], r[i + 2], r[i + 3]);
        print(line);
    }
    row++;
    print_callers((u32)(frame + 3));
    restore_log(log);
    finish();
}

void NGAssertFailed(const char *condition, const char *file, u16 line_number) {
    char log[NG_LOG_KEPT][NG_LOG_LENGTH];
    char line[NG_FIX_WIDTH];
    keep_log(log);
    prepare_screen();
    const char *base = file;
    for (const char *c = file; *c; c++) {
        if (*c == '/')
            base = c + 1;
    }
    NGLog("ASSERTION FAILED %s, %s line %u", condition, base, line_number);
    print("ASSERTION FAILED");
    row++;
    NGTextFormat(line, sizeof(line), "%s", condition);
    print(line);
    NGTextFormat(line, sizeof(line), "%s LINE %u", base, line_number);
    print(line);
    row++;
    print_callers((u32)(line) & ~1u);
    restore_log(log);
    finish();
}
