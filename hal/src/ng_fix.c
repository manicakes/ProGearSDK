/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#include <ng_fix.h>
#include <ng_hardware.h>
#include <ng_interrupt.h>
#include <stdarg.h>

static u16 font_base = 0;

void NGFixPut(u8 x, u8 y, u16 tile, u8 palette) {
    if (x >= NG_FIX_WIDTH || y >= NG_FIX_HEIGHT)
        return;

    /* Use optimized indexed addressing for VRAM access.
     * "move.w X,d(An)" is faster than "move.w X,xxx.L" */
    u16 sr = NGInterruptDisable();
    NG_VRAM_DECLARE_BASE();

    /* Fix layer is column-major: address = base + (x * 32) + y */
    NG_VRAM_SET_ADDR_FAST(NG_FIX_VRAM + (x << 5) + y);
    NG_VRAM_WRITE_FAST(((u16)palette << 12) | (tile & 0x0FFF));
    NGInterruptRestore(sr);
}

void NGFixClear(u8 x, u8 y, u8 w, u8 h) {
    NG_VRAM_DECLARE_BASE();

    for (u8 row = 0; row < h && (y + row) < NG_FIX_HEIGHT; row++) {
        u16 sr = NGInterruptDisable();
        NG_VRAM_SETUP_FAST(NG_FIX_VRAM + (x << 5) + (y + row), 32);
        /* Use optimized DBF loop for clearing columns */
        if (w > 0) {
            u8 count = w;
            if ((x + w) > NG_FIX_WIDTH)
                count = NG_FIX_WIDTH - x;
            NG_VRAM_CLEAR_FAST(count);
        }
        NG_VRAM_SET_MOD_FAST(1);
        NGInterruptRestore(sr);
    }
}

void NGFixClearAll(void) {
    /* Optimized full-screen clear using DBF loop.
     * Total tiles: 40 columns * 32 rows = 1280 words.
     * DBF loop is significantly faster than C for-loop. */
    u16 sr = NGInterruptDisable();
    NG_VRAM_DECLARE_BASE();
    NG_VRAM_SETUP_FAST(NG_FIX_VRAM, 1);
    NG_VRAM_CLEAR_FAST(NG_FIX_WIDTH * NG_FIX_HEIGHT);
    NGInterruptRestore(sr);
}

void NGFixFill(u8 x, u8 y, u8 w, u8 h, u16 tile, u8 palette) {
    if (w == 0 || h == 0 || x >= NG_FIX_WIDTH || y >= NG_FIX_HEIGHT)
        return;

    u8 cols = w;
    if ((u16)x + cols > NG_FIX_WIDTH)
        cols = (u8)(NG_FIX_WIDTH - x);

    u16 entry = (u16)(((u16)(palette & 0x0Fu) << 12) | (tile & 0x0FFFu));
    NG_VRAM_DECLARE_BASE();

    for (u8 row = 0; row < h && (u16)y + row < NG_FIX_HEIGHT; row++) {
        u16 sr = NGInterruptDisable();
        NG_VRAM_SETUP_FAST(NG_FIX_VRAM + (x << 5) + (y + row), 32);
        for (u8 col = 0; col < cols; col++) {
            NG_VRAM_WRITE_FAST(entry);
        }
        NG_VRAM_SET_MOD_FAST(1);
        NGInterruptRestore(sr);
    }
}

void NGFixDrawBoxTiles(u8 x, u8 y, u8 w, u8 h, u8 palette, u16 tl, u16 tr, u16 bl, u16 br,
                       u16 horiz, u16 vert, u16 fill) {
    if (w < 2 || h < 2 || x >= NG_FIX_WIDTH || y >= NG_FIX_HEIGHT)
        return;

    u16 pal = (u16)((u16)(palette & 0x0Fu) << 12);
    u16 e_tl = (u16)(pal | (tl & 0x0FFFu));
    u16 e_tr = (u16)(pal | (tr & 0x0FFFu));
    u16 e_bl = (u16)(pal | (bl & 0x0FFFu));
    u16 e_br = (u16)(pal | (br & 0x0FFFu));
    u16 e_h = (u16)(pal | (horiz & 0x0FFFu));
    u16 e_v = (u16)(pal | (vert & 0x0FFFu));
    u16 e_fill = fill ? (u16)(pal | (fill & 0x0FFFu)) : 0;

    u8 right = (u8)(x + w - 1);
    u8 bottom = (u8)(y + h - 1);

    NG_VRAM_DECLARE_BASE();

    for (u8 row = y; row <= bottom && row < NG_FIX_HEIGHT; row++) {
        u16 sr = NGInterruptDisable();
        NG_VRAM_SETUP_FAST(NG_FIX_VRAM + (x << 5) + row, 32);
        for (u8 col = x; col <= right && col < NG_FIX_WIDTH; col++) {
            u16 val;
            if (row == y) {
                if (col == x)
                    val = e_tl;
                else if (col == right)
                    val = e_tr;
                else
                    val = e_h;
            } else if (row == bottom) {
                if (col == x)
                    val = e_bl;
                else if (col == right)
                    val = e_br;
                else
                    val = e_h;
            } else {
                if (col == x || col == right)
                    val = e_v;
                else
                    val = e_fill;
            }
            NG_VRAM_WRITE_FAST(val);
        }
        NG_VRAM_SET_MOD_FAST(1);
        NGInterruptRestore(sr);
    }
}

void NGFixDrawBox(u8 x, u8 y, u8 w, u8 h, u8 palette) {
    /* Use ':' for vertical edges (ASCII '|' 0x7C maps to 'v' in NeoGeo sfix.bin) */
    NGFixDrawBoxTiles(x, y, w, h, palette, (u16)(font_base + '+'), (u16)(font_base + '+'),
                      (u16)(font_base + '+'), (u16)(font_base + '+'), (u16)(font_base + '-'),
                      (u16)(font_base + ':'), 0);
}

NGFixLayout NGFixLayoutAlign(NGFixHAlign h, NGFixVAlign v) {
    NGFixLayout layout = {h, v, 0, 0};
    return layout;
}

NGFixLayout NGFixLayoutOffset(NGFixHAlign h, NGFixVAlign v, s8 offset_x, s8 offset_y) {
    NGFixLayout layout = {h, v, offset_x, offset_y};
    return layout;
}

void NGTextSetFont(u16 font_base_tile) {
    font_base = font_base_tile;
}

u16 NGTextGetFont(void) {
    return font_base;
}

static u8 str_len(const char *str) {
    u8 len = 0;
    while (*str++)
        len++;
    return len;
}

static u8 calc_x(NGFixLayout layout, u8 text_len) {
    s16 x;
    switch (layout.h_align) {
        case NG_ALIGN_CENTER:
            x = (s16)((NG_FIX_SAFE_LEFT + NG_FIX_SAFE_RIGHT + 1 - text_len) / 2);
            break;
        case NG_ALIGN_RIGHT:
            x = NG_FIX_SAFE_RIGHT + 1 - text_len;
            break;
        case NG_ALIGN_LEFT:
        default:
            x = NG_FIX_SAFE_LEFT;
            break;
    }
    x += layout.offset_x;
    if (x < 0)
        x = 0;
    if (x >= NG_FIX_WIDTH)
        x = NG_FIX_WIDTH - 1;
    return (u8)x;
}

static u8 calc_y(NGFixLayout layout) {
    s16 y;
    switch (layout.v_align) {
        case NG_ALIGN_MIDDLE:
            y = (NG_FIX_SAFE_TOP + NG_FIX_SAFE_BOTTOM) / 2;
            break;
        case NG_ALIGN_BOTTOM:
            y = NG_FIX_SAFE_BOTTOM;
            break;
        case NG_ALIGN_TOP:
        default:
            y = NG_FIX_SAFE_TOP;
            break;
    }
    y += layout.offset_y;
    if (y < 0)
        y = 0;
    if (y >= NG_FIX_HEIGHT)
        y = NG_FIX_HEIGHT - 1;
    return (u8)y;
}

void NGTextPrint(NGFixLayout layout, u8 palette, const char *str) {
    u8 text_len = str_len(str);
    u8 x = calc_x(layout, text_len);
    u8 y = calc_y(layout);

    u16 pal = (u16)palette << 12;

    /* Use optimized indexed addressing for faster VRAM writes.
     * Guarded against raster timer ISRs modifying VRAMADDR/VRAMMOD. */
    u16 sr = NGInterruptDisable();
    NG_VRAM_DECLARE_BASE();
    NG_VRAM_SETUP_FAST(NG_FIX_VRAM + (x << 5) + y, 32);

    while (*str && x < NG_FIX_WIDTH) {
        u8 c = (u8)*str++;
        u16 tile = font_base + c;
        NG_VRAM_WRITE_FAST(pal | tile);
        x++;
    }

    NG_VRAM_SET_MOD_FAST(1);
    NGInterruptRestore(sr);
}

static u8 int_to_str(s32 value, char *buf, u8 base, u8 is_signed) {
    char tmp[12];
    u8 i = 0;
    u8 neg = 0;
    u32 uval;

    if (is_signed && value < 0) {
        neg = 1;
        uval = (u32)(-(u32)value);
    } else {
        uval = (u32)value;
    }

    if (uval == 0) {
        tmp[i++] = '0';
    } else if (base == 16) {
        /* Hex conversion: pure bit shifts, zero divisions */
        while (uval > 0) {
            u8 digit = (u8)(uval & 0x0Fu);
            tmp[i++] = (char)((digit < 10) ? ('0' + digit) : ('A' + digit - 10));
            uval >>= 4;
        }
    } else {
        /* Decimal conversion without 32-bit libgcc __udivsi3/__umodsi3:
         * reduce values >= 65536 by subtracting powers of 10, then use 16-bit DIVU.W. */
        if (uval >= 65536u) {
            static const u32 pow10[] = {1000000000u, 100000000u, 10000000u,
                                        1000000u,    100000u,    10000u};
            u8 started = 0;
            u8 len = 0;
            if (neg)
                buf[len++] = '-';
            for (u8 p = 0; p < 6; p++) {
                u8 d = 0;
                u32 pv = pow10[p];
                while (uval >= pv) {
                    uval -= pv;
                    d++;
                }
                if (d || started) {
                    buf[len++] = (char)('0' + d);
                    started = 1;
                }
            }
            /* Emit remaining 4 digits (0..9999) via 16-bit hardware DIVU.W */
            u16 rem16 = (u16)uval;
            char tail[4];
            for (u8 k = 0; k < 4; k++) {
                u16 q, r;
                NG_DIVU16(rem16, 10, q, r);
                tail[k] = (char)('0' + r);
                rem16 = q;
            }
            for (s8 k = 3; k >= 0; k--) {
                buf[len++] = tail[k];
            }
            buf[len] = '\0';
            return len;
        }

        u16 val16 = (u16)uval;
        while (val16 > 0) {
            u16 q, r;
            NG_DIVU16(val16, (u16)base, q, r);
            tmp[i++] = (char)((r < 10) ? ('0' + r) : ('A' + r - 10));
            val16 = q;
        }
    }

    u8 len = 0;
    if (neg)
        buf[len++] = '-';
    while (i > 0)
        buf[len++] = tmp[--i];
    buf[len] = '\0';

    return len;
}

static char *emit_padded_str(char *out, char *end, const char *str, u8 len, char pad_char,
                             u8 width) {
    while (len < width && out < end) {
        *out++ = pad_char;
        width--;
    }
    while (*str && out < end)
        *out++ = *str++;
    return out;
}

void NGTextPrintf(NGFixLayout layout, u8 palette, const char *fmt, ...) {
    char buf[128];
    char *out = buf;
    char *end = buf + sizeof(buf) - 1;

    va_list args;
    va_start(args, fmt);

    while (*fmt && out < end) {
        if (*fmt != '%') {
            *out++ = *fmt++;
            continue;
        }

        fmt++;

        char pad_char = ' ';
        u8 width = 0;

        if (*fmt == '0') {
            pad_char = '0';
            fmt++;
        }
        while (*fmt >= '0' && *fmt <= '9') {
            width = (u8)(width * 10 + (*fmt - '0'));
            fmt++;
        }

        switch (*fmt) {
            case 'd':
            case 'i': {
                char tmp[12];
                u8 len = int_to_str(va_arg(args, s32), tmp, 10, 1);
                out = emit_padded_str(out, end, tmp, len, pad_char, width);
                break;
            }
            case 'u': {
                char tmp[12];
                u8 len = int_to_str(va_arg(args, u32), tmp, 10, 0);
                out = emit_padded_str(out, end, tmp, len, pad_char, width);
                break;
            }
            case 'x':
            case 'X': {
                char tmp[12];
                u8 len = int_to_str(va_arg(args, u32), tmp, 16, 0);
                out = emit_padded_str(out, end, tmp, len, pad_char, width);
                break;
            }
            case 's': {
                const char *s = va_arg(args, const char *);
                if (s)
                    while (*s && out < end)
                        *out++ = *s++;
                break;
            }
            case 'c':
                *out++ = (char)va_arg(args, int);
                break;
            case '%':
                *out++ = '%';
                break;
            default:
                break;
        }
        fmt++;
    }

    va_end(args);
    *out = '\0';

    NGTextPrint(layout, palette, buf);
}

void NGFixPrintU16(u8 x, u8 y, u8 palette, u16 value, u8 min_digits) {
    if (x >= NG_FIX_WIDTH || y >= NG_FIX_HEIGHT)
        return;

    char digits[5];
    u8 n = 0;
    do {
        u16 q, r;
        NG_DIVU16(value, 10, q, r);
        digits[n++] = (char)('0' + r);
        value = q;
    } while (value > 0);

    if (min_digits > 5)
        min_digits = 5;
    while (n < min_digits) {
        digits[n++] = '0';
    }

    u16 pal = (u16)palette << 12;
    NG_VRAM_DECLARE_BASE();
    NG_VRAM_SETUP_FAST(NG_FIX_VRAM + (x << 5) + y, 32);

    while (n > 0 && x < NG_FIX_WIDTH) {
        NG_VRAM_WRITE_FAST(pal | (u16)(font_base + (u8)digits[--n]));
        x++;
    }

    NG_VRAM_SET_MOD_FAST(1);
}

void NGFixPrintS16(u8 x, u8 y, u8 palette, s16 value) {
    if (x >= NG_FIX_WIDTH || y >= NG_FIX_HEIGHT)
        return;

    u16 uval;
    if (value < 0) {
        NGFixPut(x, y, (u16)(font_base + '-'), palette);
        x++;
        uval = (u16)(-(s32)value);
    } else {
        uval = (u16)value;
    }
    NGFixPrintU16(x, y, palette, uval, 1);
}
