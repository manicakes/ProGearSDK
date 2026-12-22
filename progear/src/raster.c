/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file raster.c
 * @brief Merges the raster effects into one command list.
 *
 * An effect is a register, a rest value, and the values that it has from line to
 * line. After its range the rest value is written again. When the range ends at
 * the bottom of the screen that happens on the first line of the next picture.
 */

#include <raster.h>
#include <engine.h>
#include <lighting.h>
#include <ng_copper.h>
#include <ng_palette.h>
#include <ng_vramq.h>

#include "sdk_internal.h"

typedef enum {
    KIND_VALUES, /* values[] as they are */
    KIND_SHIFT,  /* values[] are pixels to add to X */
    KIND_WAVE,   /* own table, added to X */
    KIND_LEAN,   /* position, which grows with each step, added to X */
    KIND_SWITCH, /* a system register: one address to turn it on, one for off */
} Kind;

#define TABLE_SIZE 64 /* A power of two */

typedef struct {
    u8 active;
    u8 gen;
    u8 kind;
    u8 step;
    s16 first;
    u16 count; /* Steps */
    u16 op;
    u16 address;
    u16 rest;         /* Value outside of the range. With a graphic, what is added to X */
    u16 rest_address; /* The same as address, but for KIND_SWITCH */
    const u16 *values;
    NGGraphic *graphic;
    NGGraphicRasterXInfo x; /* Its registers in the current list */
    u16 phase;              /* KIND_WAVE: 65536 = a whole wave */
    u16 phase_step;         /* per step */
    s16 phase_speed;        /* per frame */
    u32 position;           /* KIND_LEAN: X << 23, so that it wraps like the register */
    u32 position_step;
    fixed top, bottom;
    NGColor from, to; /* Gradient, if own table without a graphic */
    u8 is_gradient;
    u8 at_bottom; /* The current list leaves its last value in the register */
    u8 is_lit;    /* table[] has the colors as lighting adjusts them */
    u8 relight;
    u8 stale; /* Bit for each buffer that has its old values */
    u16 unlit_rest;
    const NGColor *unlit;
    u16 table[TABLE_SIZE];
} Effect;

/* An effect on its way down the screen */
typedef struct {
    u16 line; /* Of the next write */
    u16 left; /* Steps */
    u8 step;
    u8 kind;
    u8 registers; /* 1 or 2 */
    u8 no_rest;   /* Another effect goes on where this one ends */
    u16 op;
    u16 address[2];
    u16 base[2];
    const u16 *values;
    u32 position;
    u32 position_step;
    const Effect *effect;
} Stream;

static Effect effects[NG_RASTER_MAX];
static u8 effect_count;

/* What has happened since the last list */
enum { CHANGED_VALUES = 1, CHANGED_LINES = 2 /* The commands are others */ };
static u8 changed;

/* Where the values of an effect are in the list: when only values change, they are
 * replaced and the list is not built again. Two buffers take turns. */
typedef struct {
    u16 at; /* Command */
    u8 effect;
    u8 steps; /* 0 = the value outside of the range */
} Run;
#define RUN_MAX 48
static Run runs[RUN_MAX];
static u8 run_count; /* RUN_MAX + 1 = too many, always build */
static u8 layout;    /* Counts changes of the commands */
static u8 buffer_layout[2];

static u8 is_full;
static u8 lit_version;

enum { LIST_OFF, LIST_ENDING, LIST_ON };
static u8 list_state;
static NGCopperList list;

static inline u16 divide(u16 value, u16 by) {
    u16 quotient, remainder;
    NG_DIVU16((u32)value, by, quotient, remainder);
    (void)remainder;
    return quotient;
}

/* ---- Effects ---- */

static Effect *resolve(NGRasterHandle handle) {
    u8 index = NGHandleIndex(handle);
    if (handle == NG_RASTER_INVALID || index >= NG_RASTER_MAX)
        return NULL;
    Effect *e = &effects[index];
    return (e->active && e->gen == NGHandleGen(handle)) ? e : NULL;
}

static Effect *add(Kind kind, u16 op, u16 address, s16 first, u8 step, u16 count) {
    if (!list.capacity || !step || !count) {
        NG_LOG("raster effect without lines, or without NGRasterInit()");
        return NULL;
    }
    for (u8 i = 0; i < NG_RASTER_MAX; i++) {
        Effect *e = &effects[i];
        if (e->active)
            continue;
        u8 gen = e->gen ? e->gen : 1;
        e->active = 1;
        e->gen = gen;
        e->kind = (u8)kind;
        e->step = step;
        e->first = first;
        e->count = count;
        e->op = op;
        e->address = address;
        e->rest_address = address;
        e->rest = 0;
        e->values = e->table;
        e->graphic = NULL;
        e->x.count = 0;
        e->is_gradient = 0;
        e->is_lit = 0;
        e->at_bottom = 0;
        effect_count++;
        changed |= CHANGED_LINES;
        return e;
    }
    NG_LOG("no raster effect: all %d are in use", NG_RASTER_MAX);
    return NULL;
}

static NGRasterHandle handle_of(const Effect *e) {
    return e ? NGHandleMake((u8)(e - effects), e->gen) : NG_RASTER_INVALID;
}

/* Other values, but the same commands */
static void change_values(Effect *e) {
    e->stale = 3;
    changed |= CHANGED_VALUES;
}

static u16 steps_of(u16 lines, u8 step) {
    return step ? (u16)((lines + step - 1) / step) : 0;
}

static u8 blend_channel(u8 from, u8 to, u16 i, u16 last) {
    s16 change = (s16)(((s16)to - (s16)from) * (s16)i);
    s16 half = (s16)(last >> 1);
    return (u8)(from + (change + ((change < 0) ? -half : half)) / (s16)last);
}

static void mix_gradient(Effect *e) {
    u16 last = (e->count > 1) ? (u16)(e->count - 1) : 1;
    for (u16 i = 0; i < e->count; i++) {
        e->table[i] =
            NG_RGB(blend_channel(NGColorGetRed(e->from), NGColorGetRed(e->to), i, last),
                   blend_channel(NGColorGetGreen(e->from), NGColorGetGreen(e->to), i, last),
                   blend_channel(NGColorGetBlue(e->from), NGColorGetBlue(e->to), i, last));
    }
}

static void make_gradient(Effect *e, u16 lines) {
    e->step = (u8)((lines + TABLE_SIZE - 1) / TABLE_SIZE);
    if (e->step == 0)
        e->step = 1;
    e->count = steps_of(lines, e->step);
    e->relight = 1;
    mix_gradient(e);
}

NGRasterHandle NGRasterAddGradient(s16 first, u16 lines, NGColor top, NGColor bottom) {
    if (lines > SCREEN_HEIGHT)
        lines = SCREEN_HEIGHT;
    Effect *e = add(KIND_VALUES, NG_COPPER_OP_PAL, 0x1FFE, first, 1, lines);
    if (e) {
        e->rest = NGPalGetBackdrop();
        e->from = top;
        e->to = bottom;
        e->is_gradient = 1;
        make_gradient(e, lines);
    }
    return handle_of(e);
}

NGRasterHandle NGRasterAddBackdrop(s16 first, u8 step, const NGColor *colors, u8 count) {
    Effect *e = add(KIND_VALUES, NG_COPPER_OP_PAL, 0x1FFE, first, step, colors ? count : 0);
    if (e) {
        e->rest = NGPalGetBackdrop();
        e->values = colors;
    }
    return handle_of(e);
}

NGRasterHandle NGRasterAddColors(u8 palette, u8 index, s16 first, u8 step, const NGColor *colors,
                                 u8 count) {
    u16 address = (u16)((((u16)palette << 4) | (index & 15)) << 1);
    Effect *e = add(KIND_VALUES, NG_COPPER_OP_PAL, address, first, step, colors ? count : 0);
    if (e) {
        e->rest = NGPalGetColor(palette, index);
        e->values = colors;
    }
    return handle_of(e);
}

static NGRasterHandle add_switch(s16 first, u16 lines, u16 on, u16 off) {
    Effect *e = add(KIND_SWITCH, NG_COPPER_OP_REG, on, first, 1, lines ? 1 : 0);
    if (e) {
        e->rest_address = off;
        NGRasterSetLines(handle_of(e), first, lines);
    }
    return handle_of(e);
}

NGRasterHandle NGRasterAddShadow(s16 first, u16 lines) {
    return add_switch(first, lines, 0x0010, 0x0000);
}

static void attach(Effect *e, NGGraphic *graphic) {
    e->graphic = graphic;
    _NGGraphicSetLineEffect(graphic, 1);
}

static void detach(const Effect *e) {
    if (!e->graphic)
        return;
    for (u8 i = 0; i < NG_RASTER_MAX; i++) {
        if (effects[i].active && effects[i].graphic == e->graphic)
            return;
    }
    _NGGraphicSetLineEffect(e->graphic, 0);
}

NGRasterHandle NGRasterAddPalBank(s16 first, u16 lines) {
    return add_switch(first, lines, 0x000E, 0x001E);
}

NGRasterHandle NGRasterAddWave(NGGraphic *graphic, s16 first, u16 lines, u8 step, u8 amplitude,
                               u8 length, s8 speed) {
    if (!graphic || !length)
        return NG_RASTER_INVALID;
    Effect *e = add(KIND_WAVE, NG_COPPER_OP_VRAM, 0, first, step, steps_of(lines, step));
    if (e) {
        attach(e, graphic);
        e->phase = 0;
        u32 per_line = 65536u / length;
        e->phase_step = (u16)(per_line * step);
        e->phase_speed = (s16)((s32)per_line * speed / 4);
        for (u8 i = 0; i < TABLE_SIZE; i++) {
            fixed shift = NGSin((angle_t)(i * (256 / TABLE_SIZE))) * amplitude + FIX_HALF;
            e->table[i] = NGSpriteSCB4((s16)(shift >> FIX_SHIFT));
        }
    }
    return handle_of(e);
}

NGRasterHandle NGRasterAddShift(NGGraphic *graphic, s16 first, u8 step, const s16 *offsets,
                                u8 count) {
    if (!graphic || !offsets)
        return NG_RASTER_INVALID;
    Effect *e = add(KIND_SHIFT, NG_COPPER_OP_VRAM, 0, first, step, count);
    if (e) {
        attach(e, graphic);
        e->values = (const u16 *)offsets;
    }
    return handle_of(e);
}

NGRasterHandle NGRasterAddLean(NGGraphic *graphic, s16 first, u16 lines, u8 step) {
    if (!graphic)
        return NG_RASTER_INVALID;
    Effect *e = add(KIND_LEAN, NG_COPPER_OP_VRAM, 0, first, step, steps_of(lines, step));
    if (e) {
        attach(e, graphic);
        e->position = 0;
        e->position_step = 0;
        e->top = 0;
        e->bottom = 0;
    }
    return handle_of(e);
}

NGRasterHandle NGRasterAddVram(u16 address, s16 first, u8 step, const u16 *values, u8 count,
                               u16 rest) {
    Effect *e = add(KIND_VALUES, NG_COPPER_OP_VRAM, address, first, step, values ? count : 0);
    if (e) {
        e->rest = rest;
        e->values = values;
    }
    return handle_of(e);
}

static void update_lean(Effect *e) {
    s32 steps = (e->count > 1) ? e->count - 1 : 1;
    /* 16.16 pixels to X << 23 */
    e->position = ((u32)e->top + FIX_HALF) << 7;
    e->position_step = (u32)((e->bottom - e->top) / steps) << 7;
}

void NGRasterSetLean(NGRasterHandle handle, fixed top, fixed bottom) {
    Effect *e = resolve(handle);
    if (!e || e->kind != KIND_LEAN || (e->top == top && e->bottom == bottom))
        return;
    e->top = top;
    e->bottom = bottom;
    update_lean(e);
    change_values(e);
}

void NGRasterSetLines(NGRasterHandle handle, s16 first, u16 lines) {
    Effect *e = resolve(handle);
    if (!e)
        return;
    changed |= CHANGED_LINES;
    e->first = first;
    if (e->kind == KIND_SWITCH) {
        /* One step, as high as the range: that has to be on screen */
        if (first < 0) {
            lines = ((s16)lines > -first) ? (u16)(lines + first) : 0;
            e->first = 0;
        }
        e->step = (lines > SCREEN_HEIGHT) ? SCREEN_HEIGHT : (u8)lines;
        e->count = lines ? 1 : 0;
    } else if (e->is_gradient) {
        make_gradient(e, (lines > SCREEN_HEIGHT) ? SCREEN_HEIGHT : lines);
    } else {
        e->count = steps_of(lines, e->step);
        if (e->kind == KIND_LEAN)
            update_lean(e);
    }
}

void NGRasterChanged(NGRasterHandle handle) {
    Effect *e = resolve(handle);
    if (!e)
        return;
    change_values(e);
    e->relight = 1;
}

/* Put back what the last write of an effect left behind */
static void restore(const Effect *e) {
    if (e->graphic) {
        NGGraphicRasterXInfo now;
        if (!NGGraphicGetRasterXInfo(e->graphic, &now))
            return;
        for (u8 i = 0; i < now.count; i++)
            NGVramQPut((u16)(NG_SCB4_BASE + now.sprite[i]), NGSpriteSCB4(now.x[i]));
    } else if (e->op == NG_COPPER_OP_VRAM) {
        NGVramQPut(e->address, e->rest);
    } else if (e->op == NG_COPPER_OP_PAL) {
        if (e->address == 0x1FFE)
            NGPalQueueBackdrop(e->rest);
        else
            NGPalQueueColor((u8)(e->address >> 5), (u8)((e->address >> 1) & 15), e->rest);
    }
}

static void remove_effect(Effect *e) {
    if (e->is_lit)
        e->rest = e->unlit_rest;
    restore(e);
    e->active = 0;
    detach(e);
    e->gen = NGHandleNextGen(e->gen);
    effect_count--;
    changed |= CHANGED_LINES;
}

void NGRasterRemove(NGRasterHandle handle) {
    Effect *e = resolve(handle);
    if (e)
        remove_effect(e);
}

void NGRasterClear(void) {
    for (u8 i = 0; i < NG_RASTER_MAX; i++) {
        if (effects[i].active)
            remove_effect(&effects[i]);
    }
}

u8 NGRasterIsFull(void) {
    return is_full;
}

/* ---- The list ---- */

static inline u16 end_line(const Effect *e) {
    s16 end = (s16)(e->first + (s16)(e->count * e->step));
    return (end < 0) ? 0 : (u16)end;
}

/* Does another effect set the same register on the line where this one ends? */
static u8 is_continued(const Effect *e) {
    u16 end = end_line(e);
    for (u8 i = 0; i < NG_RASTER_MAX; i++) {
        const Effect *other = &effects[i];
        if (other == e || !other->active || !other->count || other->op != e->op ||
            other->graphic != e->graphic || (!e->graphic && other->rest_address != e->rest_address))
            continue;
        if (other->first <= (s16)end && end < end_line(other))
            return 1;
    }
    return 0;
}

/* Returns 0 if nothing of the effect is on screen */
static u8 start_stream(Stream *s, const Effect *e) {
    if (e->count == 0 || e->first >= (s16)SCREEN_HEIGHT || (e->graphic && !e->x.count))
        return 0;

    u16 skipped = 0;
    s16 line = e->first;
    if (line < 0) {
        /* The step that is on the first line of the screen */
        skipped = (u16)((u16)-line / e->step);
        if (skipped >= e->count)
            return 0;
        line = (s16)(line + (s16)(skipped * e->step));
    }

    s->line = (u16)line;
    s->left = (u16)(e->count - skipped);
    s->step = e->step;
    s->kind = e->kind;
    s->op = e->op;
    s->registers = 1;
    s->address[0] = e->address;
    s->base[0] = 0;
    s->no_rest = is_continued(e);
    s->effect = e;
    if (e->graphic) {
        s->registers = e->x.count;
        for (u8 i = 0; i < e->x.count; i++) {
            s->address[i] = (u16)(NG_SCB4_BASE + e->x.sprite[i]);
            s->base[i] = NGSpriteSCB4(e->x.x[i]);
        }
    }
    if (e->kind == KIND_WAVE) {
        s->values = e->table;
        s->position = (u16)(e->phase + skipped * e->phase_step);
        s->position_step = e->phase_step;
    } else if (e->kind == KIND_LEAN) {
        s->position = e->position + (u32)skipped * e->position_step;
        s->position_step = e->position_step;
    } else {
        s->values = e->values + skipped;
    }
    return 1;
}

static inline NGCopperCmd *emit(NGCopperCmd *out, u32 target, u16 value, u16 wait) {
    *(u32 *)(void *)out = target;
    out->val = value;
    out->wait = wait;
    return out + 1;
}

static inline u32 target_of(u16 op, u16 address) {
    return ((u32)op << 16) | address;
}

/* What the steps of an effect need, in registers */
typedef struct {
    const u16 *values;
    u32 position;
    u32 position_step;
} Steps;

static inline __attribute__((always_inline)) u16 next_value(Steps *at, Kind kind) {
    if (kind == KIND_WAVE) {
        u16 value = at->values[(u16)at->position / (65536u / TABLE_SIZE)];
        at->position = (u16)((u16)at->position + (u16)at->position_step);
        return value;
    }
    if (kind == KIND_LEAN) {
        u16 value = (u16)((at->position >> 16) & 0xFF80);
        at->position += at->position_step;
        return value;
    }
    u16 value = *at->values++;
    return (kind == KIND_SHIFT) ? (u16)(value << 7) : value;
}

/* Write count steps, each to a line of its own unless count is 1. wait goes into
 * the last command of each. */
static inline __attribute__((always_inline)) NGCopperCmd *
write_kind(NGCopperCmd *out, Stream *s, u16 count, u16 wait, Kind kind, u8 registers) {
    Steps at = {s->values, s->position, s->position_step};
    u16 base = s->base[0], base2 = s->base[1];
    u32 target = target_of(s->op, s->address[0]);
    u32 target2 = target_of(s->op, s->address[1]);
    do {
        u16 value = next_value(&at, kind);
        if (registers > 1) {
            out = emit(out, target, (u16)(value + base), 0);
            out = emit(out, target2, (u16)(value + base2), wait);
        } else {
            out = emit(out, target, (u16)(value + base), wait);
        }
    } while (--count);
    s->values = at.values;
    s->position = at.position;
    return out;
}

/* The same steps again, in a list that has them already */
static inline __attribute__((always_inline)) void replace_kind(NGCopperCmd *cmd, Stream *s,
                                                               u16 count, Kind kind, u8 registers) {
    Steps at = {s->values, s->position, s->position_step};
    u16 base = s->base[0], base2 = s->base[1];
    do {
        u16 value = next_value(&at, kind);
        cmd++->val = (u16)(value + base);
        if (registers > 1)
            cmd++->val = (u16)(value + base2);
    } while (--count);
    s->values = at.values;
    s->position = at.position;
}

static void add_run(const NGCopperCmd *out, const Stream *s, u8 steps) {
    if (run_count >= RUN_MAX) {
        run_count = RUN_MAX + 1;
        return;
    }
    Run *run = &runs[run_count++];
    run->at = (u16)(out - list.buf[list.back_buf]);
    run->effect = (u8)(s->effect - effects);
    run->steps = steps;
}

static NGCopperCmd *write_steps(NGCopperCmd *out, Stream *s, u16 count, u16 wait) {
    s->left = (u16)(s->left - count);
    s->line = (u16)(s->line + NGMulu16(count, s->step));
    add_run(out, s, (u8)count);
    switch (s->kind) {
        case KIND_WAVE:
            return (s->registers > 1) ? write_kind(out, s, count, wait, KIND_WAVE, 2)
                                      : write_kind(out, s, count, wait, KIND_WAVE, 1);
        case KIND_LEAN:
            return (s->registers > 1) ? write_kind(out, s, count, wait, KIND_LEAN, 2)
                                      : write_kind(out, s, count, wait, KIND_LEAN, 1);
        case KIND_SHIFT:
            return (s->registers > 1) ? write_kind(out, s, count, wait, KIND_SHIFT, 2)
                                      : write_kind(out, s, count, wait, KIND_SHIFT, 1);
        default:
            return write_kind(out, s, count, wait, KIND_VALUES, 1);
    }
}

static void replace_steps(NGCopperCmd *cmd, Stream *s, u16 count) {
    switch (s->kind) {
        case KIND_WAVE:
            if (s->registers > 1)
                replace_kind(cmd, s, count, KIND_WAVE, 2);
            else
                replace_kind(cmd, s, count, KIND_WAVE, 1);
            break;
        case KIND_LEAN:
            if (s->registers > 1)
                replace_kind(cmd, s, count, KIND_LEAN, 2);
            else
                replace_kind(cmd, s, count, KIND_LEAN, 1);
            break;
        case KIND_SHIFT:
            if (s->registers > 1)
                replace_kind(cmd, s, count, KIND_SHIFT, 2);
            else
                replace_kind(cmd, s, count, KIND_SHIFT, 1);
            break;
        default:
            replace_kind(cmd, s, count, KIND_VALUES, 1);
            break;
    }
}

static NGCopperCmd *write_rest(NGCopperCmd *out, const Stream *s) {
    const Effect *e = s->effect;
    if (s->no_rest)
        return out;
    add_run(out, s, 0);
    if (!e->graphic)
        return emit(out, target_of(s->op, e->rest_address), e->rest, 0);
    for (u8 i = 0; i < s->registers; i++)
        out = emit(out, target_of(s->op, s->address[i]), s->base[i], 0);
    return out;
}

static void replace_rest(NGCopperCmd *cmd, const Stream *s) {
    const Effect *e = s->effect;
    if (e->graphic) {
        for (u8 i = 0; i < s->registers; i++)
            cmd[i].val = s->base[i];
    } else {
        cmd->val = e->rest;
    }
}

/* How often one effect can write from its line on before another one does */
static u16 steps_alone(const Stream *s, u16 others, u16 room) {
    if (others > SCREEN_HEIGHT)
        others = SCREEN_HEIGHT;
    u16 steps = divide((u16)(others - s->line - 1), s->step);
    steps++;
    if (steps > s->left)
        steps = s->left;
    if (s->registers > 1)
        room >>= 1;
    return (steps > room) ? room : steps;
}

/**
 * Go down the screen and write what the effects do.
 *
 * A group is what belongs to one line. The wait after it is in the last command of
 * the group before (see ng_copper.h).
 */
static void write_streams(Stream *streams, u8 count) {
    const Stream *end = &streams[count];
    NGCopperCmd *out = list.next;
    NGCopperCmd *group_end = list.group_end;
    /* Room for one line with everything on it */
    const NGCopperCmd *limit = list.limit - 2 * NG_RASTER_MAX;
    u16 line = 0;

    for (;;) {
        /* What is due, and which effect is next */
        u16 next = 0xFFFF;
        u16 others = 0xFFFF;
        Stream *first = NULL;
        for (Stream *s = streams; s != end; s++) {
            if (s->line == line) {
                if (s->left) {
                    out = write_steps(out, s, 1, 0);
                } else {
                    out = write_rest(out, s);
                    s->line = 0xFFFF;
                }
            }
            if (s->line < next) {
                others = next;
                next = s->line;
                first = s;
            } else if (s->line < others) {
                others = s->line;
            }
        }
        if (next >= SCREEN_HEIGHT)
            break;
        if (out >= limit) {
            is_full = 1;
            NG_LOG_ONCE("raster effects need more commands: see NGRasterInit()");
            break;
        }

        /* On to that line. Lists have a wait of 160 lines at most. */
        u16 lines = (u16)(next - line);
        for (;;) {
            u16 hop = (lines > NG_COPPER_MAX_WAIT_LINES) ? NG_COPPER_MAX_WAIT_LINES : lines;
            if (out[-1].wait != 0) /* Nothing on this line */
                out = emit(out, target_of(NG_COPPER_OP_WAIT, 0), 0, 0);
            group_end->wait = (u16)(NGMulu16(hop, NG_COPPER_TICKS_PER_LINE) - 1u);
            group_end = out - 1;
            group_end->wait = 0xFFFF;
            lines = (u16)(lines - hop);
            if (!lines)
                break;
        }
        line = next;

        if (first->left < 3 || others <= (u16)(line + first->step))
            continue;
        u16 steps = steps_alone(first, others, (u16)(limit - out));
        if (steps < 2)
            continue;
        u16 wait = (u16)(NGMulu16(first->step, NG_COPPER_TICKS_PER_LINE) - 1u);
        group_end->wait = wait;
        out = write_steps(out, first, steps, wait);
        line = (u16)(first->line - first->step);
        out[-1].wait = 0;
        group_end = out - 1 - first->registers;
        group_end->wait = 0xFFFF;
        /* The last group is still open, as if it had been written above */
    }
    list.next = out;
    list.group_end = group_end;
}

static void build(void) {
    Stream streams[NG_RASTER_MAX];
    u8 count = 0;
    run_count = 0;
    for (u8 i = 0; i < NG_RASTER_MAX; i++) {
        Effect *e = &effects[i];
        if (!e->active)
            continue;
        u8 on_screen = start_stream(&streams[count], e);
        u8 at_bottom = (on_screen && end_line(e) >= SCREEN_HEIGHT) ? 1 : 0;
        if (e->at_bottom && !at_bottom)
            restore(e);
        e->at_bottom = at_bottom;
        count = (u8)(count + on_screen);
    }

    is_full = 0;
    NGCopperBegin(&list, 0, NG_COPPER_RESET_PALBANK | NG_COPPER_RESET_SHADOW);

    /* What reaches the bottom of the screen could not be put back there */
    for (u8 i = 0; i < count; i++) {
        const Stream *s = &streams[i];
        if (s->line > 0 && s->op != NG_COPPER_OP_REG && s->effect->at_bottom)
            list.next = write_rest(list.next, s);
    }
    write_streams(streams, count);
    NGCopperCommit(&list);
}

/* Put new values into the list that was built for the same commands, return 0 if there is
 * none */
static u8 replace(void) {
    NGCopperCmd *commands = NGCopperReopen(&list);
    if (!commands || run_count > RUN_MAX || buffer_layout[list.back_buf] != layout)
        return 0;

    Stream streams[NG_RASTER_MAX];
    u8 mask = (u8)(1u << list.back_buf);
    u8 replaced = 0; /* Bit for each effect */
    for (u8 i = 0; i < NG_RASTER_MAX; i++) {
        Effect *e = &effects[i];
        if (!e->active || !(e->stale & mask))
            continue;
        e->stale &= (u8)~mask;
        if (start_stream(&streams[i], e))
            replaced |= (u8)(1u << i);
    }
    const Run *run = runs;
    for (u8 left = run_count; left > 0; left--, run++) {
        if (!(replaced & (1u << run->effect)))
            continue;
        Stream *s = &streams[run->effect];
        if (run->steps)
            replace_steps(&commands[run->at], s, run->steps);
        else
            replace_rest(&commands[run->at], s);
    }
    NGCopperRecommit(&list);
    return 1;
}

static void show_effects(void) {
    if (changed & CHANGED_LINES)
        layout++;
    else if (replace())
        return;
    build();
    u8 built = list.back_buf ^ 1u;
    buffer_layout[built] = layout;
    for (u8 i = 0; i < NG_RASTER_MAX; i++)
        effects[i].stale &= (u8) ~(1u << built);
}

u8 NGRasterSetLit(NGRasterHandle handle, u8 lit) {
    Effect *e = resolve(handle);
    if (!e || e->op != NG_COPPER_OP_PAL || e->count > TABLE_SIZE)
        return 0;
    if (lit && !e->is_lit) {
        e->unlit = e->values;
        e->unlit_rest = e->rest;
        e->values = e->table;
        e->relight = 1;
    } else if (!lit && e->is_lit) {
        e->values = e->unlit;
        e->rest = e->unlit_rest;
        if (e->is_gradient)
            mix_gradient(e);
        change_values(e);
    }
    e->is_lit = lit ? 1 : 0;
    return 1;
}

static void light(Effect *e) {
    if (e->is_gradient)
        mix_gradient(e); /* Lighting replaced its colors */
    NGLightingAdjustColors(e->table, e->is_gradient ? e->table : e->unlit, e->count);
    NGLightingAdjustColors(&e->rest, &e->unlit_rest, 1);
    e->relight = 0;
    change_values(e);
}

static void light_effects(void) {
    u8 all = lit_version != _ng_lighting_version;
    lit_version = _ng_lighting_version;
    for (u8 i = 0; i < NG_RASTER_MAX; i++) {
        Effect *e = &effects[i];
        if (e->active && e->is_lit && (all || e->relight))
            light(e);
    }
}

/* Move the waves, and find out where the graphics are now */
static void advance(void) {
    u8 paused = NGEngineIsPaused();
    for (u8 i = 0; i < NG_RASTER_MAX; i++) {
        Effect *e = &effects[i];
        if (!e->active || !e->graphic)
            continue;
        if (e->kind == KIND_WAVE && e->phase_speed && !paused) {
            e->phase = (u16)(e->phase + (u16)e->phase_speed);
            change_values(e);
        }
        NGGraphicRasterXInfo now;
        if (!NGGraphicGetRasterXInfo(e->graphic, &now))
            now.count = 0;
        const NGGraphicRasterXInfo *old = &e->x;
        if (now.count != old->count || (now.count && now.sprite[0] != old->sprite[0]) ||
            (now.count > 1 && now.sprite[1] != old->sprite[1]))
            changed |= CHANGED_LINES;
        else if ((now.count && now.x[0] != old->x[0]) || (now.count > 1 && now.x[1] != old->x[1]))
            change_values(e);
        else
            continue;
        e->x = now;
    }
}

static void update(void) {
    if (effect_count == 0) {
        /* An empty list first: stopping in the middle of a picture would show */
        if (list_state == LIST_ON) {
            NGCopperBegin(&list, 0, NG_COPPER_RESET_PALBANK | NG_COPPER_RESET_SHADOW);
            NGCopperCommit(&list);
            list_state = LIST_ENDING;
        } else if (list_state == LIST_ENDING) {
            NGCopperDisable();
            list_state = LIST_OFF;
            _ng_raster_active = 0;
        }
        changed = 0;
        return;
    }

    light_effects();
    advance();
    if (changed || !NGCopperIsActive()) {
        show_effects();
        list_state = LIST_ON;
        _ng_raster_active = 1;
        changed = 0;
    }
}

u8 NGRasterInit(NGArena *arena, u16 commands) {
    NGRasterClear();
    if (list_state != LIST_OFF) {
        NGCopperDisable();
        list_state = LIST_OFF;
        _ng_raster_active = 0;
    }
    commands = (u16)(commands + NG_COPPER_OVERHEAD + 2 * NG_RASTER_MAX);
    NGCopperCmd *buffers = NGArenaAlloc(arena, (u32)commands * 2 * sizeof(NGCopperCmd));
    NGCopperListInit(&list, buffers, buffers ? buffers + commands : NULL, commands);
    is_full = 0;
    buffer_layout[0] = buffer_layout[1] = (u8)(layout - 1);
    _ng_raster_update = update;
    _ng_raster_clear = NGRasterClear;
    return buffers ? 1 : 0;
}
