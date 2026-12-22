/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#include "graphic_slots.h"

#define NONE 0xFF

/* Graphics without a range count as absent: cols is 0 for those that were
 * dropped, first is 0 for those still to be placed. */
static inline u16 slot_end(const NGSlot *s) {
    return (u16)(s->first + s->cols);
}

/**
 * Decide which graphics keep their sprites; clear first for the others.
 *
 * Graphics whose sprites fit the order with all others stay. Among the rest,
 * keep the ones in order that have the most sprites (a heaviest increasing
 * subsequence). Usually one graphic passed another, and the rest is just two.
 */
static void keep_in_order(NGSlot *slots, u8 count) {
    u8 tangled[NG_SLOTS_MAX];
    u8 n = 0;

    /* In order with everything before: starts after the furthest end so far.
     * In order with everything after: ends before the lowest start to come. */
    u16 furthest = 0;
    u8 in_order[NG_SLOTS_MAX];
    u8 all = 1;
    const NGSlot *s = slots;
    for (u8 i = 0; i < count; i++, s++) {
        if (!s->first)
            continue;
        in_order[i] = 1;
        if (s->first < furthest)
            in_order[i] = all = 0;
        u16 end = slot_end(s);
        if (end > furthest)
            furthest = end;
    }
    if (all)
        return;
    u16 lowest = 0xFFFF;
    for (u8 i = count; i-- > 0;) {
        s--;
        if (!s->first)
            continue;
        if (!in_order[i] || slot_end(s) > lowest)
            tangled[n++] = i;
        if (s->first < lowest)
            lowest = s->first;
    }
    if (n == 0)
        return;

    /* tangled[] runs from the front to the back, so the chains do too */
    u16 weight[NG_SLOTS_MAX];
    u8 next[NG_SLOTS_MAX];
    u8 best = 0;
    for (u8 i = 0; i < n; i++) {
        s = &slots[tangled[i]];
        u16 end = slot_end(s);
        u16 top = 0;
        u8 link = NONE;
        for (u8 j = 0; j < i; j++) {
            if (weight[j] > top && slots[tangled[j]].first >= end) {
                top = weight[j];
                link = j;
            }
        }
        weight[i] = (u16)(top + s->cols);
        next[i] = link;
        if (weight[i] > weight[best])
            best = i;
    }

    u8 keep = best;
    for (u8 i = best + 1; i < n; i++)
        slots[tangled[i]].first = 0;
    for (u8 i = best; i-- > 0;) {
        if (i == next[keep])
            keep = i;
        else
            slots[tangled[i]].first = 0;
    }
}

/* Push the graphics in slots[0..at) to the left until they end at limit */
static void push_left(NGSlot *slots, u8 at, u16 limit) {
    while (at-- > 0) {
        NGSlot *s = &slots[at];
        if (!s->first)
            continue;
        if (slot_end(s) <= limit)
            return;
        s->first = (u16)(limit - s->cols);
        limit = s->first;
    }
}

/* Push the graphics in slots[at..count) to the right until they start at limit */
static void push_right(NGSlot *slots, u8 at, u8 count, u16 limit) {
    for (; at < count; at++) {
        NGSlot *s = &slots[at];
        if (!s->first)
            continue;
        if (s->first >= limit)
            return;
        s->first = limit;
        limit = slot_end(s);
    }
}

/**
 * Open a gap of width sprites between slots[from - 1] and slots[to], moving
 * the side where that takes the fewest sprites with it. Updates lo and hi, the
 * bounds of the gap.
 */
static void open_gap(NGSlot *slots, u8 count, u8 from, u8 to, u16 begin, u16 end, u16 width,
                     u16 *lo, u16 *hi) {
    u16 missing = (u16)(width - (*hi - *lo));

    /* Sprites to move, and free sprites found, on the way left and right */
    u16 left_cost = 0, left_room = 0, bound = *lo;
    for (u8 i = from; i-- > 0 && left_room < missing;) {
        if (!slots[i].first)
            continue;
        left_room = (u16)(left_room + bound - slot_end(&slots[i]));
        left_cost = (u16)(left_cost + slots[i].cols);
        bound = slots[i].first;
        if (left_room >= missing) {
            left_cost = (u16)(left_cost - slots[i].cols);
        }
    }
    if (left_room < missing)
        left_room = (u16)(left_room + bound - begin);

    u16 right_cost = 0, right_room = 0;
    bound = *hi;
    for (u8 i = to; i < count && right_room < missing; i++) {
        if (!slots[i].first)
            continue;
        right_room = (u16)(right_room + slots[i].first - bound);
        right_cost = (u16)(right_cost + slots[i].cols);
        bound = slot_end(&slots[i]);
        if (right_room >= missing) {
            right_cost = (u16)(right_cost - slots[i].cols);
        }
    }
    if (right_room < missing)
        right_room = (u16)(right_room + end - bound);

    u16 by_left;
    if (left_room >= missing && (right_room < missing || left_cost <= right_cost))
        by_left = missing;
    else if (right_room >= missing)
        by_left = 0;
    else
        by_left = left_room; /* all the way, and the other side does the rest */

    *lo = (u16)(*lo - by_left);
    *hi = (u16)(*hi + missing - by_left);
    push_left(slots, from, *lo);
    push_right(slots, to, count, *hi);
}

u8 _NGSlotsAssign(NGSlot *slots, u8 count, u16 begin, u16 end, u8 at_start) {
    u16 capacity = (u16)(end - begin);
    u16 total = 0;
    u8 dropped = 0;

    NGSlot *last = slots + count;
    for (NGSlot *s = slots; s != last; s++) {
        u16 cols = s->cols;
        total = (u16)(total + cols);
        if (s->first && (s->first < begin || s->first + cols > end))
            s->first = 0; /* the band was moved */
    }
    for (u8 has_sprites = 0; has_sprites < 2 && total > capacity; has_sprites++) {
        for (u8 i = 0; i < count && total > capacity; i++) {
            NGSlot *s = &slots[i];
            if (s->cols == 0 || (s->first != 0) != has_sprites)
                continue;
            total = (u16)(total - s->cols);
            s->cols = 0;
            s->first = 0;
            dropped++;
        }
    }

    keep_in_order(slots, count);

    /* Place each group of neighbours that need sprites */
    const NGSlot *next = slots;
    for (u8 i = 0; i < count; i++) {
        if (next->first || !next->cols) {
            next++;
            continue;
        }

        u16 width = 0;
        u8 to = i;
        for (; to < count && !slots[to].first; to++)
            width = (u16)(width + slots[to].cols);

        u8 has_left = 0;
        u16 lo = begin;
        for (u8 j = i; j-- > 0;) {
            if (slots[j].first) {
                lo = slot_end(&slots[j]);
                has_left = 1;
                break;
            }
        }
        u8 has_right = (to < count) ? 1 : 0;
        u16 hi = has_right ? slots[to].first : end;

        if ((u16)(hi - lo) < width)
            open_gap(slots, count, i, to, begin, end, width, &lo, &hi);

        /* Stay close to a neighbour at the edges of the band, and otherwise
         * leave room on both sides for what comes next */
        u16 spare = (u16)(hi - lo - width);
        u16 at = lo;
        if (has_left == has_right)
            at = (at_start && !has_left) ? lo : (u16)(lo + (spare >> 1));
        else if (has_right)
            at = (u16)(lo + spare);

        for (; i < to; i++) {
            if (!slots[i].cols)
                continue;
            slots[i].first = at;
            at = (u16)(at + slots[i].cols);
        }
        next = &slots[i + 1];
    }
    return dropped;
}
