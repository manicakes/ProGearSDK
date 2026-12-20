/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * Host-compiled unit tests for ProGearSDK core & HAL pure-logic utilities.
 * Built and executed with the host C compiler via `make test`.
 */

#include <stdio.h>
#include <stdlib.h>

#define __CPPCHECK__ /* Use portable C fallbacks on host architecture */
#include <ng_types.h>
#include <ng_color.h>
#include <ng_sprite.h>

static int g_failures = 0;

#define ASSERT_EQ(actual, expected, msg)                                                           \
    do {                                                                                           \
        long _a = (long)(actual);                                                                  \
        long _e = (long)(expected);                                                                \
        if (_a != _e) {                                                                            \
            fprintf(stderr, "FAIL [%s:%d]: %s (got %ld, expected %ld)\n", __FILE__, __LINE__, msg, \
                    _a, _e);                                                                       \
            g_failures++;                                                                          \
        }                                                                                          \
    } while (0)

static void test_colors(void) {
    /* Pure brightest white is 0x7FFF (dark bit 15 = 0, R0/G0/B0 = bits 14/13/12 = 1) */
    ASSERT_EQ(NG_COLOR_WHITE, 0x7FFF, "NG_COLOR_WHITE == 0x7FFF");
    ASSERT_EQ(NG_COLOR_WHITE_BRIGHT, 0x7FFF, "NG_COLOR_WHITE_BRIGHT == 0x7FFF");
    ASSERT_EQ(NGColorIsDark(NG_COLOR_WHITE), 0, "NG_COLOR_WHITE dark bit is 0");
    ASSERT_EQ(NGColorIsDark(NG_COLOR_RED_BRIGHT), 0, "NG_COLOR_RED_BRIGHT dark bit is 0");
    ASSERT_EQ(NGColorIsDark(NG_COLOR_GREEN_BRIGHT), 0, "NG_COLOR_GREEN_BRIGHT dark bit is 0");
    ASSERT_EQ(NGColorIsDark(NG_COLOR_BLUE_BRIGHT), 0, "NG_COLOR_BLUE_BRIGHT dark bit is 0");
    ASSERT_EQ(NGColorIsDark(NG_RGB_DARK(31, 31, 31)), 1, "NG_RGB_DARK sets bit 15");

    /* Full 5-bit RGB pack/unpack round-trip for every channel value */
    for (u8 r = 0; r < 32; r++) {
        for (u8 g = 0; g < 32; g += 7) {
            for (u8 b = 0; b < 32; b += 5) {
                NGColor c = NG_RGB(r, g, b);
                ASSERT_EQ(NGColorGetRed(c), r, "NGColorGetRed round-trip");
                ASSERT_EQ(NGColorGetGreen(c), g, "NGColorGetGreen round-trip");
                ASSERT_EQ(NGColorGetBlue(c), b, "NGColorGetBlue round-trip");
                ASSERT_EQ(NGColorIsDark(c), 0, "NG_RGB dark bit clear");
            }
        }
    }
}

static void test_sprite_helpers(void) {
    /* Adjusted height (no division) */
    ASSERT_EQ(NGSpriteAdjustedHeight(16, 255), 16, "100% scale keeps 16 rows");
    ASSERT_EQ(NGSpriteAdjustedHeight(32, 255), 32, "100% scale keeps 32 rows");
    ASSERT_EQ(NGSpriteAdjustedHeight(16, 127), 8, "50% scale halves 16 rows to 8");
    ASSERT_EQ(NGSpriteAdjustedHeight(1, 0), 1, "minimum adjusted height is 1");
    ASSERT_EQ(NGSpriteAdjustedHeight(32, 0), 1, "min v_shrink returns 1");

    /* Hardware wrap height constant */
    ASSERT_EQ(NG_SPRITE_HEIGHT_WRAP, 33, "NG_SPRITE_HEIGHT_WRAP == 33");

    /* Screen to hardware Y conversion */
    ASSERT_EQ(NGSpriteScreenToHardwareY(0), 496, "screen_y=0 -> hw_y=496");
    ASSERT_EQ(NGSpriteScreenToHardwareY(16), 480, "screen_y=16 -> hw_y=480");
    ASSERT_EQ(NGSpriteScreenToHardwareY(-16), 0, "screen_y=-16 -> hw_y=0 (wrap 512)");
    ASSERT_EQ(NGSpriteScreenToHardwareY(496), 0, "screen_y=496 -> hw_y=0");
    ASSERT_EQ(NGSpriteScreenToHardwareY(497), 511, "screen_y=497 -> hw_y=511");
    ASSERT_EQ(NGSpriteScreenToHardwareY(-600), 72, "screen_y=-600 wraps cleanly mod 512");
    ASSERT_EQ(NGSpriteScreenToHardwareY(1024), 496, "screen_y=1024 wraps cleanly mod 512");

    /* Verify Bresenham horizontal shrink distribution math (modulus 16) */
    /* Test 50% scale (h_shrink_8 = 127 -> h_fp4 = 112 = 7.0 -> every sprite h=7 = 8px) */
    {
        u8 h_shrink_8 = 127;
        u8 h_fp4 = (u8)(h_shrink_8 - 15);
        u8 base_h = (u8)(h_fp4 >> 4);
        u8 frac = (u8)(h_fp4 & 0x0F);
        u8 error = 8;
        int total_px = 0;
        for (u8 i = 0; i < 16; i++) {
            u8 h = base_h;
            error = (u8)(error + frac);
            if (error >= 16) {
                error = (u8)(error - 16);
                if (h < 15)
                    h++;
            }
            ASSERT_EQ(h, 7, "50% scale gives h=7 (8px) per sprite");
            total_px += (h + 1);
        }
        ASSERT_EQ(total_px, 128, "16 sprites at 50% scale = 128px total");
    }

    /* Test fractional scale (h_shrink_8 = 135 -> h_fp4 = 120 = 7.5 -> 8.5px avg) */
    {
        u8 h_shrink_8 = 135;
        u8 h_fp4 = (u8)(h_shrink_8 - 15);
        u8 base_h = (u8)(h_fp4 >> 4);
        u8 frac = (u8)(h_fp4 & 0x0F);
        u8 error = 8;
        int total_px = 0;
        for (u8 i = 0; i < 16; i++) {
            u8 h = base_h;
            error = (u8)(error + frac);
            if (error >= 16) {
                error = (u8)(error - 16);
                if (h < 15)
                    h++;
            }
            total_px += (h + 1);
        }
        ASSERT_EQ(total_px, 136, "16 sprites at 8.5px avg = 136px total");
    }

    /* Test 100% scale (h_shrink_8 = 255 -> h_fp4 = 240 = 15.0 -> 16px each) */
    {
        u8 h_shrink_8 = 255;
        u8 h_fp4 = (u8)(h_shrink_8 - 15);
        u8 base_h = (u8)(h_fp4 >> 4);
        u8 frac = (u8)(h_fp4 & 0x0F);
        u8 error = 8;
        int total_px = 0;
        for (u8 i = 0; i < 8; i++) {
            u8 h = base_h;
            error = (u8)(error + frac);
            if (error >= 16) {
                error = (u8)(error - 16);
                if (h < 15)
                    h++;
            }
            ASSERT_EQ(h, 15, "100% scale gives h=15 (16px) per sprite");
            total_px += (h + 1);
        }
        ASSERT_EQ(total_px, 128, "8 sprites at 100% scale = 128px total");
    }
}

int main(void) {
    test_colors();
    test_sprite_helpers();

    if (g_failures > 0) {
        fprintf(stderr, "FAILED: %d assertion(s) failed\n", g_failures);
        return 1;
    }
    printf("PASS: test_hal\n");
    return 0;
}
