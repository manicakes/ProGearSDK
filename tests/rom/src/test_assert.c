/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* Assertions and messages, as in a debug build */

#define NG_DEBUG 1
#include "rt.h"
#include <ng_log.h>

int main(void) {
    NGEngineInit();
    rt_case("messages");
    for (u8 i = 0; i < 3; i++)
        NG_LOG_ONCE("only once, %d", i);
    u8 evaluated = 0;
    NG_ASSERT(++evaluated == 1);
    RT_CHECK_EQ(evaluated, 1);

    rt_case("assertion");
    rt_print("@expect ASSERTION FAILED evaluated == 7, test_assert.c line ");
    rt_print_int(__LINE__ + 2);
    rt_print("\n");
    NG_ASSERT(evaluated == 7);
    RT_CHECK(!"it went on");
    rt_done();
}
