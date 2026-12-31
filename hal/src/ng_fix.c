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
u16 ng_fix_layer = NG_FIX_VRAM;
u8 ng_fix_watched;
u8 ng_fix_touched[NG_FIX_WIDTH];

void _NGFixTouch(u8 x, u8 width) {
    for (u8 *t = &ng_fix_touched[x]; width && t < &ng_fix_touched[NG_FIX_WIDTH]; width--)
        *t++ = 1;
}

void NGFixPut(u8 x, u8 y, u16 tile, u8 palette) {
    if (x >= NG_FIX_WIDTH || y >= NG_FIX_HEIGHT)
        return;

    _NGFixDrawsAt(x, 1);

    /* Use optimized indexed addressing for VRAM access.
     * "move.w X,d(An)" is faster than "move.w X,xxx.L" */
    u16 sr = NGInterruptDisable();
    NG_VRAM_DECLARE_BASE();

    /* Fix layer is column-major: address = base + (x * 32) + y */
    NG_VRAM_SET_ADDR_FAST(ng_fix_layer + (x << 5) + y);
    NG_VRAM_WRITE_FAST(((u16)palette << 12) | (tile & 0x0FFF));
    NGInterruptRestore(sr);
}

void NGFixClear(u8 x, u8 y, u8 w, u8 h) {
    NGFixFill(x, y, w, h, 0, 0);
}

void NGFixClearAll(void) {
    _NGFixDrawsAt(0, NG_FIX_WIDTH);
    /* Optimized full-screen clear using DBF loop.
     * Total tiles: 40 columns * 32 rows = 1280 words.
     * DBF loop is significantly faster than C for-loop. */
    u16 sr = NGInterruptDisable();
    NG_VRAM_DECLARE_BASE();
    NG_VRAM_SETUP_FAST(ng_fix_layer, 1);
    NG_VRAM_CLEAR_FAST(NG_FIX_WIDTH * NG_FIX_HEIGHT);
    NGInterruptRestore(sr);
}

void NGFixFill(u8 x, u8 y, u8 w, u8 h, u16 tile, u8 palette) {
    if (w == 0 || h == 0 || x >= NG_FIX_WIDTH || y >= NG_FIX_HEIGHT)
        return;

    _NGFixDrawsAt(x, w);
    u8 cols = w;
    if ((u16)x + cols > NG_FIX_WIDTH)
        cols = (u8)(NG_FIX_WIDTH - x);

    u16 entry = (u16)(((u16)(palette & 0x0Fu) << 12) | (tile & 0x0FFFu));
    NG_VRAM_DECLARE_BASE();

    for (u8 row = 0; row < h && (u16)y + row < NG_FIX_HEIGHT; row++) {
        u16 sr = NGInterruptDisable();
        NG_VRAM_SETUP_FAST(ng_fix_layer + (x << 5) + (y + row), 32);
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

    _NGFixDrawsAt(x, w);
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
        NG_VRAM_SETUP_FAST(ng_fix_layer + (x << 5) + row, 32);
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

void NGFixDrawImage(u8 x, u8 y, const NGFixImage *image) {
    if (!image || x >= NG_FIX_WIDTH || y >= NG_FIX_HEIGHT)
        return;
    _NGFixDrawsAt(x, image->width);
    u16 entry = (u16)(((u16)image->palette << 12) | image->tile);
    NG_VRAM_DECLARE_BASE();

    for (u8 col = 0; col < image->width && x + col < NG_FIX_WIDTH; col++) {
        u16 e = (u16)(entry + col);
        u16 sr = NGInterruptDisable();
        NG_VRAM_SETUP_FAST(ng_fix_layer + ((x + col) << 5) + y, 1);
        for (u8 row = 0; row < image->height && y + row < NG_FIX_HEIGHT; row++) {
            NG_VRAM_WRITE_FAST(e);
            e = (u16)(e + image->width);
        }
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

static u8 str_len(const char *str) {
    u8 len = 0;
    while (*str++ && len < 0xFF)
        len++;
    return len;
}

void NGTextPrint(NGFixLayout layout, u8 palette, const char *str) {
    u8 text_len = str_len(str);
    u8 x = calc_x(layout, text_len);
    u8 y = calc_y(layout);

    _NGFixDrawsAt(x, text_len);
    u16 pal = (u16)palette << 12;

    /* Use optimized indexed addressing for faster VRAM writes.
     * Guarded against raster timer ISRs modifying VRAMADDR/VRAMMOD. */
    u16 sr = NGInterruptDisable();
    NG_VRAM_DECLARE_BASE();
    NG_VRAM_SETUP_FAST(ng_fix_layer + (x << 5) + y, 32);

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

/* Where formatted text goes. Counts on when the buffer is full. */
typedef struct {
    char *out;
    char *end;
} Output;

static void emit(Output *o, char c) {
    if (o->out < o->end)
        *o->out++ = c;
}

static void emit_field(Output *o, const char *str, u8 width, u8 zeros, u8 left) {
    u8 len = str_len(str);
    if (zeros && !left) {
        if (*str == '-') {
            emit(o, *str++); /* the sign comes before the zeros */
            len--;
            if (width)
                width--;
        }
        for (; width > len; width--)
            emit(o, '0');
    }
    if (!left) {
        for (; width > len; width--)
            emit(o, ' ');
    }
    while (*str)
        emit(o, *str++);
    for (; width > len; width--)
        emit(o, ' ');
}

u16 NGTextFormatV(char *buf, u16 size, const char *fmt, va_list args) {
    if (size == 0)
        return 0;
    Output o = {buf, buf + size - 1};

    while (*fmt) {
        if (*fmt != '%') {
            emit(&o, *fmt++);
            continue;
        }
        fmt++;

        u8 zeros = 0, left = 0;
        for (;; fmt++) {
            if (*fmt == '0')
                zeros = 1;
            else if (*fmt == '-')
                left = 1;
            else
                break;
        }
        u8 width = 0;
        while (*fmt >= '0' && *fmt <= '9')
            width = (u8)(width * 10 + (*fmt++ - '0'));
        while (*fmt == 'l' || *fmt == 'h')
            fmt++; /* int and long are the same size, and short is passed as int */

        char tmp[12];
        const char *text = tmp;
        switch (*fmt) {
            case 'd':
            case 'i':
                int_to_str(va_arg(args, s32), tmp, 10, 1);
                break;
            case 'u':
                int_to_str(va_arg(args, s32), tmp, 10, 0);
                break;
            case 'x':
            case 'X':
                int_to_str(va_arg(args, s32), tmp, 16, 0);
                break;
            case 's':
                text = va_arg(args, const char *);
                if (!text)
                    text = "";
                zeros = 0;
                break;
            case 'c':
                tmp[0] = (char)va_arg(args, int);
                tmp[1] = '\0';
                zeros = 0;
                break;
            case '\0':
                continue; /* a lone % at the end */
            default:
                tmp[0] = *fmt;
                tmp[1] = '\0';
                break;
        }
        fmt++;
        emit_field(&o, text, width, zeros, left);
    }

    *o.out = '\0';
    return (u16)(o.out - buf);
}

u16 NGTextFormat(char *buf, u16 size, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    u16 length = NGTextFormatV(buf, size, fmt, args);
    va_end(args);
    return length;
}

void NGTextPrintf(NGFixLayout layout, u8 palette, const char *fmt, ...) {
    char buf[NG_FIX_WIDTH * 2];
    va_list args;
    va_start(args, fmt);
    NGTextFormatV(buf, sizeof(buf), fmt, args);
    va_end(args);

    NGTextPrint(layout, palette, buf);
}

void NGFixPrintU16(u8 x, u8 y, u8 palette, u16 value, u8 min_digits) {
    if (x >= NG_FIX_WIDTH || y >= NG_FIX_HEIGHT)
        return;

    _NGFixDrawsAt(x, 5);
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
    u16 sr = NGInterruptDisable();
    NG_VRAM_DECLARE_BASE();
    NG_VRAM_SETUP_FAST(ng_fix_layer + (x << 5) + y, 32);

    while (n > 0 && x < NG_FIX_WIDTH) {
        NG_VRAM_WRITE_FAST(pal | (u16)(font_base + (u8)digits[--n]));
        x++;
    }

    NG_VRAM_SET_MOD_FAST(1);
    NGInterruptRestore(sr);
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
