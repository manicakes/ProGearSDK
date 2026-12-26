/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 *
 * Optimizations applied per NeoGeo dev wiki:
 * - Post-increment (An)+ for memory traversal
 * - Loop unrolling for fixed-size palette operations
 * - Minimized loop overhead for 16-color palettes
 */

#include <ng_hardware.h>
#include <ng_interrupt.h>
#include <ng_palette.h>
#include <ng_log.h>

/* Palettes waiting for VBlank */
typedef struct {
    u16 set; /* Bit per color to write */
    u8 palette;
    u8 banks;              /* A bit for each that gets it */
    const NGColor *source; /* Usually the array below */
    NGColor colors[NG_PAL_SIZE];
} PalQueueEntry;

#define ALL_COLORS 0xFFFFu

#ifdef __m68k__
_Static_assert(sizeof(PalQueueEntry) * NG_PAL_QUEUE_MAX == _NG_PAL_SECOND_SIZE,
               "the header says how much memory a queue takes");
#endif

static PalQueueEntry queue_memory[NG_PAL_QUEUE_MAX];
static PalQueueEntry *pal_queue = queue_memory;
static PalQueueEntry *pal_queue_end = queue_memory;
static u8 pal_queue_count;
static u8 pal_backdrop_dirty;
static NGColor pal_backdrop_pending;

/* What else a VBlank does with the banks */
typedef struct {
    u8 both;   /* 0: nothing */
    u8 shows;  /* The one that shows from now on */
    u8 copies; /* So many palettes go from there to the other one */
    u8 first;  /* The first of them */
} BankWork;

#define BANK_0    1
#define BANK_1    2
#define ALL_BANKS (BANK_0 | BANK_1)

NGPalBanks ng_pal_banks;
static BankWork pal_work;     /* With the next queue */
static u8 pal_banks = BANK_0; /* That a write goes to */
static u8 pal_shown;          /* The bank that the hardware shows, and that a program can reach */
static u16 pal_copied;        /* So many palettes have their copy */
static u8 pal_hidden[NG_PAL_COUNT / 8]; /* A bit for each with other colors in the hidden bank */

/* A finished queue that waits for the VBlank interrupt, see ng_vramq.h */
static PalQueueEntry *pal_other;
static volatile u8 pal_sealed_count;
static u8 pal_sealed_backdrop_dirty;
static NGColor pal_sealed_backdrop;
static BankWork pal_sealed_work;

/* Palettes that NGPalAlloc() must not hand out, 32 to a word, the lowest first */
#define PAL_WORDS (NG_PAL_COUNT / 32)
static u32 pal_taken[PAL_WORDS] = {(1u << NG_PAL_BANK_SPR) - 1};

static inline u8 is_taken(u8 palette) {
    return (pal_taken[palette >> 5] & (1u << (palette & 31))) ? 1 : 0;
}

void NGPalReserve(u8 first, u8 count) {
    for (u16 p = first; count > 0 && p < NG_PAL_COUNT; p++, count--)
        pal_taken[p >> 5] |= 1u << (p & 31);
}

void NGPalFree(u8 first, u8 count) {
    for (u16 p = first; count > 0 && p < NG_PAL_COUNT; p++, count--) {
        if (p >= NG_PAL_BANK_SPR)
            pal_taken[p >> 5] &= ~(1u << (p & 31));
    }
}

u8 NGPalAlloc(u8 count) {
    if (count == 0)
        return 0;
    u8 run = 0;
    for (u16 p = NG_PAL_BANK_SPR; p < NG_PAL_COUNT; p++) {
        run = is_taken((u8)p) ? 0 : (u8)(run + 1);
        if (run == count) {
            u8 first = (u8)(p + 1 - count);
            NGPalReserve(first, count);
            return first;
        }
    }
    NG_LOG("no %d palettes in a row are free", count);
    return 0;
}

u8 NGPalFreeCount(void) {
    u8 count = 0;
    for (u16 p = NG_PAL_BANK_SPR; p < NG_PAL_COUNT; p++) {
        if (!is_taken((u8)p))
            count++;
    }
    return count;
}

/* Where the newest colors of a palette are: 0 = only in palette RAM, 1 and up =
 * queue entry + 1, NG_PAL_SHADOWED + n = shadow n */
u8 ng_pal_where[NG_PAL_COUNT];

static NGPalShadow *pal_shadows;
u8 ng_pal_shadow_changed;

static NGPalShadow *shadow_of(u8 where) {
    return &pal_shadows[where & (u8)~NG_PAL_SHADOWED];
}

/* The shadow of a palette, marked as changed, or NULL */
static NGColor *change_shadow(u8 palette) {
    u8 where = ng_pal_where[palette];
    if (!(where & NG_PAL_SHADOWED))
        return NULL;
    NGPalShadow *shadow = shadow_of(where);
    shadow->changed = 1;
    ng_pal_shadow_changed = 1;
    return shadow->colors;
}

/**
 * Copy 32 bytes (16 colors) using 8 unrolled 32-bit post-increment moves.
 * Takes ~160 cycles on 68000 with zero callee-saved register spills (half the
 * time of 16 indexed word moves).
 */
static inline void pal_copy32(volatile void *dst, const volatile void *src) {
#if defined(__m68k__) && !defined(__CPPCHECK__)
    volatile void *d = dst;
    const volatile void *s = src;
    __asm__ volatile("move.l (%[s])+, (%[d])+\n\t"
                     "move.l (%[s])+, (%[d])+\n\t"
                     "move.l (%[s])+, (%[d])+\n\t"
                     "move.l (%[s])+, (%[d])+\n\t"
                     "move.l (%[s])+, (%[d])+\n\t"
                     "move.l (%[s])+, (%[d])+\n\t"
                     "move.l (%[s])+, (%[d])+\n\t"
                     "move.l (%[s])+, (%[d])+"
                     : [d] "+a"(d), [s] "+a"(s)
                     :
                     : "memory");
#else
    volatile u16 *d16 = (volatile u16 *)dst;
    const volatile u16 *s16 = (const volatile u16 *)src;
    for (u8 i = 0; i < NG_PAL_SIZE; i++) {
        d16[i] = s16[i];
    }
#endif
}

static u8 banks_of(u8 palette) {
    if (ng_pal_banks == NG_PAL_READY && (pal_hidden[palette >> 3] & (1 << (palette & 7))))
        return BANK_0;
    return pal_banks;
}

static void select_bank(u8 bank) {
    if (bank)
        NG_REG_PALBANK1 = 0;
    else
        NG_REG_PALBANK0 = 0;
}

/* Writes that do not wait for VBlank. The other bank is on the screen for a moment */
static void write_now(volatile u16 *to, const NGColor *from, u8 all, u8 banks) {
    if (ng_pal_banks == NG_PAL_ONE_BANK) {
        if (all)
            pal_copy32(to, from);
        else
            *to = *from;
        return;
    }
    u16 sr = NGInterruptDisable();
    for (u8 i = 2; i; i--) {
        u8 bank = (u8)(pal_shown ^ (i - 1)); /* The one that shows comes last */
        select_bank(bank);
        if (!(banks & (1 << bank)))
            continue;
        if (all)
            pal_copy32(to, from);
        else
            *to = *from;
    }
    NGInterruptRestore(sr);
}

/* What VBlank has still to write to a palette, or NULL */
static PalQueueEntry *find_sealed(u8 palette) {
    for (u8 i = pal_sealed_count; i-- > 0;) {
        if (pal_other[i].palette == palette && (pal_other[i].banks & (1 << pal_shown)))
            return &pal_other[i];
    }
    return NULL;
}

static NGColor read_color(u8 palette, u8 index) {
    u8 where = ng_pal_where[palette];
    if (where & NG_PAL_SHADOWED)
        return shadow_of(where)->colors[index];
    if (where && (pal_queue[where - 1].set & (1u << index)))
        return pal_queue[where - 1].colors[index];
    if (pal_sealed_count) {
        const PalQueueEntry *entry = find_sealed(palette);
        if (entry && (entry->set & (1u << index)))
            return entry->colors[index];
    }
    return *NGPalGetColorPtr(palette, index);
}

static void write_color(u8 palette, u8 index, NGColor color) {
    NGColor *shadow = change_shadow(palette);
    if (shadow) {
        shadow[index] = color;
        return;
    }
    u8 where = ng_pal_where[palette];
    if (where)
        pal_queue[where - 1].colors[index] = color; /* or the flush brings the old one back */
    if (pal_sealed_count) {
        PalQueueEntry *entry = find_sealed(palette);
        if (entry)
            entry->colors[index] = color;
    }
    write_now(NGPalGetColorPtr(palette, index), &color, 0, banks_of(palette));
}

void NGPalSetColor(u8 palette, u8 index, NGColor color) {
    if (index < NG_PAL_SIZE)
        write_color(palette, index, color);
}

NGColor NGPalGetColor(u8 palette, u8 index) {
    return (index < NG_PAL_SIZE) ? read_color(palette, index) : 0;
}

void NGPalSet(u8 palette, const NGColor colors[NG_PAL_SIZE]) {
    NGColor *shadow = change_shadow(palette);
    if (shadow) {
        pal_copy32(shadow, colors);
        return;
    }
    u8 where = ng_pal_where[palette];
    if (where)
        pal_queue[where - 1].set = 0;
    if (pal_sealed_count) {
        PalQueueEntry *entry = find_sealed(palette);
        if (entry)
            entry->set = 0;
    }
    write_now(NGPalGetPtr(palette), colors, 1, banks_of(palette));
}

void NGPalBackup(u8 palette, NGColor buffer[NG_PAL_SIZE]) {
    u8 where = ng_pal_where[palette];
    if (where & NG_PAL_SHADOWED) {
        pal_copy32(buffer, shadow_of(where)->colors);
    } else if (where && pal_queue[where - 1].set == ALL_COLORS) {
        pal_copy32(buffer, pal_queue[where - 1].colors);
    } else {
        for (u8 i = 0; i < NG_PAL_SIZE; i++)
            buffer[i] = read_color(palette, i);
    }
}

void NGPalRestore(u8 palette, const NGColor buffer[NG_PAL_SIZE]) {
    NGPalSet(palette, buffer);
}

void NGPalCopy(u8 dst_palette, u8 src_palette) {
    NGColor colors[NG_PAL_SIZE];
    NGPalBackup(src_palette, colors);
    NGPalSet(dst_palette, colors);
}

void NGPalFill(u8 palette, u8 start_idx, u8 count, NGColor color) {
    for (; count > 0 && start_idx < NG_PAL_SIZE; count--, start_idx++)
        write_color(palette, start_idx, color);
}

void NGPalClear(u8 palette) {
    write_color(palette, 0, NG_COLOR_REFERENCE);
    NGPalFill(palette, 1, NG_PAL_SIZE - 1, NG_COLOR_BLACK);
}

void NGPalGradient(u8 palette, u8 start_idx, u8 end_idx, NGColor start_color, NGColor end_color) {
    if (start_idx >= NG_PAL_SIZE || end_idx >= NG_PAL_SIZE)
        return;
    if (start_idx > end_idx) {
        u8 tmp = start_idx;
        start_idx = end_idx;
        end_idx = tmp;
        NGColor tc = start_color;
        start_color = end_color;
        end_color = tc;
    }

    u8 steps = end_idx - start_idx;
    write_color(palette, start_idx, start_color);
    for (u8 i = 1; i <= steps; i++) {
        u8 ratio = (u8)(NGMulu16(i, 255) / steps);
        write_color(palette, (u8)(start_idx + i), NGColorBlend(start_color, end_color, ratio));
    }
}

void NGPalFadeToColor(u8 palette, NGColor target, u8 amount) {
    u8 ratio = (amount >= 31) ? 255 : (u8)(amount * 8);
    for (u8 i = 1; i < NG_PAL_SIZE; i++)
        write_color(palette, i, NGColorBlend(read_color(palette, i), target, ratio));
}

/* A new entry at the end of the queue, or NULL */
static PalQueueEntry *add_entry(u8 palette) {
    if (pal_queue_count >= NG_PAL_QUEUE_MAX)
        return NULL;
    PalQueueEntry *entry = pal_queue_end++;
    pal_queue_count++;
    entry->palette = palette;
    entry->banks = banks_of(palette);
    entry->set = ALL_COLORS;
    entry->source = entry->colors;
    return entry;
}

NGColor *NGPalQueueAlloc(u8 palette) {
    u8 where = ng_pal_where[palette];
    if (where) {
        NGColor *shadow = change_shadow(palette);
        if (shadow)
            return shadow;
        pal_queue[where - 1].set = ALL_COLORS;
        pal_queue[where - 1].banks = banks_of(palette);
        return pal_queue[where - 1].colors;
    }
    PalQueueEntry *entry = add_entry(palette);
    if (!entry)
        return NULL;
    ng_pal_where[palette] = pal_queue_count;
    return entry->colors;
}

void NGPalQueueSet(u8 palette, const NGColor colors[NG_PAL_SIZE]) {
    NGColor *dst = NGPalQueueAlloc(palette);
    if (dst) {
        pal_copy32(dst, colors);
    } else {
        /* Queue full: fall back to immediate write so no update is dropped */
        NGPalSet(palette, colors);
    }
}

void NGPalQueueColor(u8 palette, u8 index, NGColor color) {
    if (index >= NG_PAL_SIZE)
        return;
    u8 where = ng_pal_where[palette];
    if (where & NG_PAL_SHADOWED) {
        write_color(palette, index, color);
        return;
    }
    if (!where) {
        PalQueueEntry *entry = add_entry(palette);
        if (!entry) {
            write_color(palette, index, color);
            return;
        }
        entry->set = 0;
        where = pal_queue_count;
        ng_pal_where[palette] = where;
    }
    pal_queue[where - 1].set |= (u16)(1u << index);
    pal_queue[where - 1].colors[index] = color;
}

void NGPalQueueBackdrop(NGColor color) {
    pal_backdrop_pending = color;
    pal_backdrop_dirty = 1;
}

u8 NGPalQueueCount(void) {
    return pal_queue_count;
}

static void forget_queue(void) {
    for (const PalQueueEntry *entry = pal_queue; entry != pal_queue_end; entry++) {
        u8 *where = &ng_pal_where[entry->palette];
        if (!(*where & NG_PAL_SHADOWED))
            *where = 0;
    }
    pal_queue_count = 0;
    pal_queue_end = pal_queue;
    pal_backdrop_dirty = 0;
}

static inline void upload(const PalQueueEntry *entry) {
    volatile u16 *pal = NGPalGetPtr(entry->palette);
    if (entry->set == ALL_COLORS) {
        pal_copy32(pal, entry->source);
    } else {
        for (u8 c = 0; c < NG_PAL_SIZE; c++) {
            if (entry->set & (1u << c))
                pal[c] = entry->colors[c];
        }
    }
}

static void copy_to_other_bank(u8 first, u8 count) {
    NGColor colors[NG_PAL_SIZE];
    for (volatile u16 *pal = NGPalGetPtr(first); count > 0; count--, pal += NG_PAL_SIZE) {
        select_bank(pal_shown);
        pal_copy32(colors, pal);
        select_bank(!pal_shown);
        pal_copy32(pal, colors);
    }
}

static void upload_banks(const PalQueueEntry *entry, u8 count, const NGColor *backdrop,
                         const BankWork *work) {
    /* First, so that the queue has the last word */
    copy_to_other_bank(work->first, work->copies);
    for (u8 bank = 0; bank < 2; bank++) {
        select_bank(bank);
        for (u8 i = 0; i < count; i++) {
            if (entry[i].banks & (1 << bank))
                upload(&entry[i]);
        }
        if (backdrop)
            NG_REG_BACKDROP = *backdrop;
    }
    select_bank(work->shows);
    pal_shown = work->shows;
}

static void upload_frame(const PalQueueEntry *entry, u8 count, const NGColor *backdrop,
                         const BankWork *work) {
    if (work->both) {
        upload_banks(entry, count, backdrop, work);
        return;
    }
    for (; count > 0; count--, entry++)
        upload(entry);
    if (backdrop)
        NG_REG_BACKDROP = *backdrop;
}

/* The next queue begins without copies, and bank 0 alone goes on once it has all of them */
static void next_work(void) {
    pal_work.copies = 0;
    if (pal_copied < NG_PAL_COUNT)
        return;
    if (ng_pal_banks == NG_PAL_COPIES) {
        ng_pal_banks = NG_PAL_READY;
    } else if (ng_pal_banks == NG_PAL_COPIES_BACK) {
        if (pal_work.shows) {
            pal_work.shows = 0;
        } else {
            pal_work.both = 0;
            pal_banks = BANK_0;
            ng_pal_banks = NG_PAL_ONE_BANK;
        }
    }
}

void NGPalFlushVBlank(void) {
    _NGPalUploadSealed();
    upload_frame(pal_queue, pal_queue_count, pal_backdrop_dirty ? &pal_backdrop_pending : NULL,
                 &pal_work);
    forget_queue();
    next_work();
}

void _NGPalSetSecond(void *memory) {
    pal_other = memory;
}

void _NGPalSeal(void) {
    PalQueueEntry *full = pal_queue;
    u8 count = pal_queue_count;
    /* Colors that stay somewhere else until VBlank may change before this one */
    for (PalQueueEntry *entry = full; entry != pal_queue_end; entry++) {
        if (entry->source != entry->colors) {
            pal_copy32(entry->colors, entry->source);
            entry->source = entry->colors;
        }
    }
    pal_sealed_backdrop_dirty = pal_backdrop_dirty;
    pal_sealed_backdrop = pal_backdrop_pending;
    pal_sealed_work = pal_work;
    forget_queue();
    pal_queue = pal_other;
    pal_queue_end = pal_other;
    pal_other = full;
    pal_sealed_count = count;
    next_work();
}

void _NGPalUploadSealed(void) {
    upload_frame(pal_other, pal_sealed_count,
                 pal_sealed_backdrop_dirty ? &pal_sealed_backdrop : NULL, &pal_sealed_work);
    pal_sealed_count = 0;
    pal_sealed_backdrop_dirty = 0;
    pal_sealed_work.both = 0;
}

/* === Two banks === */

static void forget_hidden(void) {
    for (u8 i = 0; i < NG_PAL_COUNT / 8; i++)
        pal_hidden[i] = 0;
}

void _NGPalUseBoth(void) {
    forget_hidden();
    if (ng_pal_banks != NG_PAL_ONE_BANK)
        return;
    ng_pal_banks = NG_PAL_COPIES;
    pal_banks = ALL_BANKS;
    pal_work = (BankWork){.both = 1};
    pal_copied = 0;
}

void _NGPalCopy(u8 count) {
    if (ng_pal_banks == NG_PAL_ONE_BANK || pal_work.copies || pal_copied >= NG_PAL_COUNT)
        return;
    /* What was hidden shows with the next queue. Only then it can be copied */
    if (pal_work.shows != pal_shown && ng_pal_banks == NG_PAL_COPIES_BACK)
        return;
    if (count > NG_PAL_COUNT - pal_copied)
        count = (u8)(NG_PAL_COUNT - pal_copied);
    pal_work.first = (u8)pal_copied;
    pal_work.copies = count;
    pal_copied = (u16)(pal_copied + count);
}

NGColor *_NGPalQueueHidden(u8 palette) {
    PalQueueEntry *entry = ng_pal_banks == NG_PAL_READY ? add_entry(palette) : NULL;
    if (!entry)
        return NULL;
    entry->banks = BANK_1;
    pal_hidden[palette >> 3] |= (u8)(1 << (palette & 7));
    return entry->colors;
}

void _NGPalShowHidden(void) {
    if (ng_pal_banks != NG_PAL_READY)
        return;
    pal_work.shows = 1;
    pal_copied = 0;
    ng_pal_banks = NG_PAL_COPIES_BACK;
}

void _NGPalUseOne(void) {
    if (ng_pal_banks == NG_PAL_ONE_BANK)
        return;
    if (pal_shown) {
        for (u16 i = 0; i < NG_PAL_COUNT; i += 16) {
            u16 sr = NGInterruptDisable();
            copy_to_other_bank((u8)i, 16);
            NGInterruptRestore(sr);
        }
    }
    select_bank(0);
    /* Colors that are not to be seen any more */
    for (PalQueueEntry *entry = pal_queue; entry != pal_queue_end; entry++) {
        if (!(entry->banks & BANK_0))
            entry->set = 0;
    }
    pal_shown = 0;
    pal_work = (BankWork){0};
    pal_banks = BANK_0;
    ng_pal_banks = NG_PAL_ONE_BANK;
}

void NGPalQueueClear(void) {
    /* What lighting wanted to show has to be worked out again */
    for (u8 i = 0; i < pal_queue_count; i++)
        change_shadow(pal_queue[i].palette);
    forget_queue();
}

void _NGPalSetShadows(NGPalShadow *shadows) {
    for (u16 i = 0; i < NG_PAL_COUNT; i++) {
        if (ng_pal_where[i] & NG_PAL_SHADOWED)
            ng_pal_where[i] = 0;
    }
    pal_shadows = shadows;
    ng_pal_shadow_changed = 0;
}

u8 _NGPalIsQueued(u8 palette) {
    u8 where = ng_pal_where[palette];
    return (where && !(where & NG_PAL_SHADOWED) && pal_queue[where - 1].set == ALL_COLORS) ? 1 : 0;
}

void _NGPalShadow(u8 palette, u8 index) {
    NGPalShadow *shadow = &pal_shadows[index];
    u8 where = ng_pal_where[palette];
    NGPalBackup(palette, shadow->colors);
    if (where)
        pal_queue[where - 1].set = 0;
    shadow->palette = palette;
    shadow->changed = 1;
    ng_pal_shadow_changed = 1;
    ng_pal_where[palette] = (u8)(NG_PAL_SHADOWED + index);
}

void _NGPalUnshadow(u8 palette) {
    u8 where = ng_pal_where[palette];
    if (!(where & NG_PAL_SHADOWED))
        return;
    ng_pal_where[palette] = 0;
    NGPalQueueSet(palette, shadow_of(where)->colors);
}

NGColor *_NGPalQueueShown(u8 palette) {
    PalQueueEntry *entry = add_entry(palette);
    return entry ? entry->colors : NULL;
}

u8 _NGPalQueueShownFrom(u8 palette, const NGColor *colors) {
    PalQueueEntry *entry = add_entry(palette);
    if (!entry)
        return 0;
    entry->source = colors;
    return 1;
}

void NGPalSetupShaded(u8 palette, NGColor base_color) {
    write_color(palette, 0, NG_COLOR_REFERENCE);
    write_color(palette, 1, base_color);
    for (u8 i = 2; i < NG_PAL_SIZE; i++) {
        s8 darken_amount = (s8)(-((i - 1) * 2));
        write_color(palette, i, NGColorAdjustBrightness(base_color, darken_amount));
    }
}

void NGPalSetupGrayscale(u8 palette) {
    write_color(palette, 0, NG_COLOR_REFERENCE);
    for (u8 i = 1; i < NG_PAL_SIZE; i++)
        write_color(palette, i, NGColorGray((u8)(31 - ((i - 1) * 2))));
}

void NGPalSetBackdrop(NGColor color) {
    write_now(&NG_REG_BACKDROP, &color, 0, ALL_BANKS);
}

NGColor NGPalGetBackdrop(void) {
    return NG_REG_BACKDROP;
}

void NGPalSetBank(u8 bank) {
    select_bank(bank);
}

void NGPalSetShadow(u8 enabled) {
    if (enabled) {
        NG_REG_SHADOW = 0;
    } else {
        NG_REG_NOSHADOW = 0;
    }
}

void NGPalInitDefault(void) {
    static const NGColor colors[NG_PAL_SIZE] = {
        NG_COLOR_REFERENCE,
        NG_COLOR_WHITE,
        NG_COLOR_BLACK,
        NG_COLOR_GRAY,
        NG_COLOR_GRAY_LIGHT,
        NG_COLOR_RED,
        NG_COLOR_GREEN,
        NG_COLOR_BLUE,
        NG_COLOR_YELLOW,
        NG_COLOR_CYAN,
        NG_COLOR_MAGENTA,
        NG_COLOR_ORANGE,
        /* For gauges: full, its shade, lost, empty */
        NG_RGB(30, 26, 4),
        NG_RGB(27, 14, 2),
        NG_RGB(28, 4, 4),
        NG_RGB(6, 6, 9),
    };
    NGPalSet(0, colors);
}
