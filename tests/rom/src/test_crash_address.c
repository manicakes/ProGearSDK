/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* The crash screen of debug builds: what was accessed after an address error.
 * MAME does not raise them, so this makes the stack frame that a 68000 leaves. */

#include "rt.h"
#include <ng_log.h>

/* Links the crash screen without NG_DEBUG=1 */
extern char ng_crash_2[];
const void *volatile linked = ng_crash_2;

static __attribute__((noinline)) void stop(void) {
    __asm__ volatile("move.l  #0x001234, -(%sp)\n" /* PC */
                     "move.w  #0x2000, -(%sp)\n"   /* SR */
                     "move.w  #0x3080, -(%sp)\n"   /* Instruction */
                     "move.l  #0x100001, -(%sp)\n" /* Address */
                     "move.w  #0x0005, -(%sp)\n"   /* What kind of access */
                     "jmp     ng_crash_3");
}

int main(void) {
    NGEngineInit();
    rt_case("address error");
    RT_CHECK_EQ(*(const u32 *)(3 * 4), (u32)linked + 12); /* The vector */
    NGLog("logged %d", 1);
    NGLog("logged %s", "before the crash");
    rt_print("@expect CRASH ADDRESS ERROR pc=001234 address=100001\n");
    stop();
    RT_CHECK(!"it went on");
    rt_done();
}
