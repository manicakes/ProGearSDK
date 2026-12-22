/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* The crash screen of debug builds: it names the error and the place */

#include "rt.h"
#include <ng_log.h>

/* Links the crash screen without NG_DEBUG=1 */
extern char ng_crash_2[];
const void *volatile linked = ng_crash_2;

static __attribute__((noinline)) void stop(void) {
    __asm__ volatile("illegal");
}

int main(void) {
    NGEngineInit();
    rt_case("illegal instruction");
    RT_CHECK_EQ(*(const u32 *)(3 * 4), (u32)linked + 12); /* The vector */
    NGLog("logged %d", 1);
    NGLog("logged %s", "before the crash");
    char expected[64];
    NGTextFormat(expected, sizeof(expected), "@expect CRASH ILLEGAL INSTRUCTION pc=%06lx\n",
                 (u32)&stop);
    rt_print(expected);
    stop();
    RT_CHECK(!"it went on");
    rt_done();
}
