/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file ng_bios.c
 * @brief NeoGeo BIOS call implementations
 */

#include <ng_bios.h>
#include <ng_hardware.h>
#include <ng_interrupt.h>
#include <ng_save.h>

#define BIOS_CREDIT_DEC ((vu8 *)0x10FDB0)           /* Credits to take, one byte per player */
#define BIOS_DEVMODE    (*(volatile u32 *)0x10FE80) /* "1streset" in developer mode */
#define DEVMODE_MARK    0x31737472u                 /* "1str" */

/* Shared with crt0.s */
volatile u8 ng_system_io_late = 0; /* The program calls NGBiosSystemIO() */
volatile u8 ng_system_io_due = 0;  /* The interrupt handler has left it to the program */

void NGBiosSystemReturn(void) {
    /* Leave nothing behind that would disturb the system ROM or another game */
    NGInterruptDisable();
    NG_REG_LSPCMODE = 0;
    NG_REG_IRQACK = 0x0007;
    NG_REG_NOSHADOW = 0;
    NG_REG_PALBANK0 = 0;
    NGSaveCommit();
    NG_BIOS_SYSTEM_MODE &= (u8)~0x80u; /* VBlank is the system ROM's again */

    __asm__ volatile("jmp 0xC00444.l" : : : "memory");
    __builtin_unreachable();
}

void NGBiosSoftReset(void) {
    __asm__ volatile("move.w #0x2700, %%sr\n\t"
                     "move.l 0.w, %%sp\n\t"
                     "move.l 4.w, %%a0\n\t"
                     "jmp (%%a0)"
                     :
                     :
                     : "a0", "memory");
    __builtin_unreachable();
}

void NGBiosSystemIO(void) {
    if (!ng_system_io_due)
        return;
    ng_system_io_due = 0;
    ng_bios_call(NG_BIOS_SYSTEM_IO);
}

u8 NGBiosUseCredit(void) {
    BIOS_CREDIT_DEC[0] = 1;
    BIOS_CREDIT_DEC[1] = 0;
    BIOS_CREDIT_DEC[2] = 0;
    BIOS_CREDIT_DEC[3] = 0;
    ng_bios_call(NG_BIOS_CREDIT_CHECK); /* Clears what cannot be paid */
    if (BIOS_CREDIT_DEC[0] == 0)
        return 0;
    ng_bios_call(NG_BIOS_CREDIT_DOWN);
    return 1;
}

u8 NGBiosIsDev(void) {
    return (BIOS_DEVMODE == DEVMODE_MARK) ? 1 : 0;
}

void NGBiosFixClear(void) {
    ng_bios_call(NG_BIOS_FIX_CLEAR);
}
