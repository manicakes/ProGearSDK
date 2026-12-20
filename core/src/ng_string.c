/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file ng_string.c
 * @brief Minimal string/memory functions for embedded environment
 *
 * GCC may generate implicit calls to these functions for struct copies,
 * array initialization, etc. We provide minimal implementations.
 */

#include <ng_types.h>

/**
 * Copy memory from source to destination
 *
 * @param dest Destination buffer
 * @param src Source buffer
 * @param n Number of bytes to copy
 * @return dest
 */
void *memcpy(void *dest, const void *src, u32 n) {
    u8 *d = (u8 *)dest;
    const u8 *s = (const u8 *)src;

    /* The 68000 can only do word/long access on even addresses, so the fast
     * long-word path is available only when src and dest share parity. */
    if ((((u32)d ^ (u32)s) & 1) == 0 && n >= 4) {
        if ((u32)d & 1) { /* step to an even boundary */
            *d++ = *s++;
            n--;
        }
        u32 *dl = (u32 *)d;
        const u32 *sl = (const u32 *)s;
        /* 4x unrolled 16-byte chunks (uses 16-bit DBF under -O2 when < 64K) */
        u32 chunks = n >> 4;
        while (chunks--) {
            *dl++ = *sl++;
            *dl++ = *sl++;
            *dl++ = *sl++;
            *dl++ = *sl++;
        }
        u8 rem_longs = (u8)((n >> 2) & 3);
        while (rem_longs--) {
            *dl++ = *sl++;
        }
        d = (u8 *)dl;
        s = (const u8 *)sl;
        n &= 3;
    }

    while (n--) {
        *d++ = *s++;
    }

    return dest;
}

void *memset(void *s, int c, u32 n) {
    u8 *p = (u8 *)s;
    u8 byte = (u8)c;

    /* For larger fills, write 32 bits at a time (the 68000 needs even
     * alignment for long access). */
    if (n >= 8) {
        if ((u32)p & 1) { /* step to an even boundary */
            *p++ = byte;
            n--;
        }
        u32 word = byte;
        word |= word << 8;
        word |= word << 16; /* replicate the byte across all four lanes */
        u32 *pl = (u32 *)p;
        u32 chunks = n >> 4;
        while (chunks--) {
            *pl++ = word;
            *pl++ = word;
            *pl++ = word;
            *pl++ = word;
        }
        u8 rem_longs = (u8)((n >> 2) & 3);
        while (rem_longs--) {
            *pl++ = word;
        }
        p = (u8 *)pl;
        n &= 3;
    }

    while (n--) {
        *p++ = byte;
    }

    return s;
}

void *memmove(void *dest, const void *src, u32 n) {
    u8 *d = (u8 *)dest;
    const u8 *s = (const u8 *)src;

    if (d < s) {
        return memcpy(dest, src, n);
    } else if (d > s) {
        /* Copy backward; use longwords when end addresses share parity */
        d += n;
        s += n;
        if ((((u32)d ^ (u32)s) & 1) == 0 && n >= 4) {
            if ((u32)d & 1) {
                *--d = *--s;
                n--;
            }
            u32 *dl = (u32 *)d;
            const u32 *sl = (const u32 *)s;
            u32 longs = n >> 2;
            while (longs--) {
                *--dl = *--sl;
            }
            d = (u8 *)dl;
            s = (const u8 *)sl;
            n &= 3;
        }
        while (n--) {
            *--d = *--s;
        }
    }

    return dest;
}
