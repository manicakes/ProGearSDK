/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file hud.c
 * @brief Gauges, counters and text boxes on the fix layer.
 */

#include <hud.h>
#include <ng_arcade.h>
#include <ng_audio.h>
#include <ng_math.h>
#include <ng_palette.h>
#include <ng_system.h>

#define NOT_DRAWN 0xFFFF

/* ---- Gauges ---- */

/* Tiles for each direction, see gauge_tiles() in progear_assets.py */
#define GAUGE_TILES 45

void NGGaugeInit(NGGauge *gauge, u8 x, u8 y, u8 width, u16 max, u8 palette) {
    if (!gauge)
        return;
    gauge->max = max ? max : 1;
    gauge->tiles = NG_HUD_GAUGE_TILES;
    gauge->x = x;
    gauge->y = y;
    gauge->width = width;
    gauge->palette = palette;
    gauge->mirrored = 0;
    gauge->delay = 30;
    gauge->speed = 1;
    gauge->wait = 0;
    gauge->full = (u16)(width << 3);
    gauge->lost = gauge->full;
    NGGaugeRedraw(gauge);
}

void NGGaugeSetMirrored(NGGauge *gauge, u8 mirrored) {
    gauge->mirrored = mirrored ? 1 : 0;
    NGGaugeRedraw(gauge);
}

void NGGaugeSetTrail(NGGauge *gauge, u8 delay, u8 speed) {
    gauge->delay = delay;
    gauge->speed = speed;
}

void NGGaugeSetTiles(NGGauge *gauge, u16 tiles) {
    gauge->tiles = tiles;
    NGGaugeRedraw(gauge);
}

void NGGaugeSet(NGGauge *gauge, u16 value) {
    u16 pixels = (u16)(gauge->width << 3);
    if (value < gauge->max) {
        u16 rest;
        NG_DIVU16(NGMulu16(value, pixels), gauge->max, pixels, rest);
        (void)rest;
        if (pixels == 0 && value)
            pixels = 1;
    }
    if (pixels == gauge->full)
        return;
    if (pixels < gauge->full)
        gauge->wait = gauge->delay; /* Another hit: what was lost stays a bit longer */
    gauge->full = pixels;
}

void NGGaugeRedraw(NGGauge *gauge) {
    gauge->drawn_full = NOT_DRAWN;
}

/* How much of a tile that starts at some pixel is before a position */
static inline u16 part(u16 position, u16 start) {
    if (position <= start)
        return 0;
    position = (u16)(position - start);
    return (position > 8) ? 8 : position;
}

static inline void widen(u16 *from, u16 *to, u16 a, u16 b) {
    if (a == b)
        return;
    u16 low = (a < b) ? a : b;
    u16 high = (a < b) ? b : a;
    if (low < *from)
        *from = low;
    if (high > *to)
        *to = high;
}

void NGGaugeJump(NGGauge *gauge, u16 value) {
    NGGaugeSet(gauge, value);
    gauge->lost = gauge->full;
}

void NGGaugeUpdate(NGGauge *gauge) {
    if (gauge->lost <= gauge->full || !gauge->speed) {
        gauge->lost = gauge->full;
    } else if (gauge->wait) {
        gauge->wait--;
    } else {
        u16 lost = (u16)(gauge->lost - gauge->full);
        gauge->lost = (u16)(gauge->lost - ((lost < gauge->speed) ? lost : gauge->speed));
    }

    /* The part between the old and the new ends has to be drawn */
    u16 full = gauge->full;
    u16 lost = gauge->lost;
    u16 from = 0;
    u16 to = (u16)(gauge->width << 3);
    if (gauge->drawn_full != NOT_DRAWN) {
        from = to;
        to = 0;
        widen(&from, &to, full, gauge->drawn_full);
        widen(&from, &to, lost, gauge->drawn_lost);
        if (from >= to)
            return;
    }
    gauge->drawn_full = full;
    gauge->drawn_lost = lost;

    u16 tiles = gauge->tiles;
    s8 step = 1;
    u8 x = gauge->x;
    if (gauge->mirrored) {
        tiles = (u16)(tiles + GAUGE_TILES);
        step = -1;
        x = (u8)(x + gauge->width - 1);
    }
    x = (u8)(x + step * (s8)(from >> 3));
    for (u16 start = (u16)(from & ~7u); start < to; start = (u16)(start + 8)) {
        u16 l = part(lost, start);
        u16 tile = (u16)(tiles + (NGMulu16(l, (u16)(l + 1)) >> 1) + part(full, start));
        NGFixPut(x, gauge->y, tile, gauge->palette);
        x = (u8)(x + step);
    }
}

void NGGaugeSetColors(u8 palette, NGColor full, NGColor lost, NGColor empty) {
    NGPalSetColor(palette, 12, full);
    NGPalSetColor(palette, 13, NGColorBlend(full, NG_COLOR_BLACK, 90));
    NGPalSetColor(palette, 14, lost);
    NGPalSetColor(palette, 15, empty);
}

/* ---- Counters ---- */

#define MAX_DIGITS 10

static const u32 powers_of_ten[MAX_DIGITS] = {1,      10,      100,      1000,      10000,
                                              100000, 1000000, 10000000, 100000000, 1000000000};

void NGCounterInit(NGCounter *counter, u8 x, u8 y, u8 digits, u8 palette) {
    if (!counter)
        return;
    counter->value = 0;
    counter->shown = 0;
    counter->x = x;
    counter->y = y;
    counter->digits = (digits > MAX_DIGITS) ? MAX_DIGITS : digits;
    counter->palette = palette;
    counter->zeros = 0;
    NGCounterRedraw(counter);
}

void NGCounterSetZeros(NGCounter *counter, u8 enabled) {
    counter->zeros = enabled ? 1 : 0;
    NGCounterRedraw(counter);
}

void NGCounterSet(NGCounter *counter, u32 value) {
    if (counter->digits < MAX_DIGITS && value >= powers_of_ten[counter->digits])
        value = powers_of_ten[counter->digits] - 1;
    counter->value = value;
}

void NGCounterJump(NGCounter *counter, u32 value) {
    NGCounterSet(counter, value);
    if (counter->shown != counter->value) {
        counter->shown = counter->value;
        NGCounterRedraw(counter);
    }
}

void NGCounterRedraw(NGCounter *counter) {
    for (u8 i = 0; i < MAX_DIGITS; i++)
        counter->drawn[i] = 0;
}

void NGCounterUpdate(NGCounter *counter) {
    u8 digits = counter->digits;
    if (!digits)
        return;
    u32 shown = counter->shown;
    if (shown != counter->value) {
        /* An eighth of the way, so that it slows down */
        if (shown < counter->value)
            shown += ((counter->value - shown) >> 3) + 1;
        else
            shown -= ((shown - counter->value) >> 3) + 1;
        counter->shown = shown;
    } else if (counter->drawn[0]) {
        return;
    }

    u16 font = NGTextGetFont();
    char fill = counter->zeros ? '0' : ' ';
    for (u8 i = 0; i < digits; i++) {
        u32 power = powers_of_ten[digits - 1 - i];
        char c = '0';
        while (shown >= power) {
            shown -= power;
            c++;
        }
        if (c != '0' || i == digits - 1)
            fill = '0';
        else
            c = fill;
        if (c != counter->drawn[i]) {
            counter->drawn[i] = c;
            NGFixPut((u8)(counter->x + i), counter->y, (u16)(font + (u8)c), counter->palette);
        }
    }
}

/* ---- Credits ---- */

#define FREE_PLAY         0xFE
#define CREDITS_NOT_DRAWN 0xFF

void NGCreditsInit(NGCredits *credits, u8 players, NGFixLayout layout, u8 palette) {
    credits->layout = layout;
    credits->players = players;
    credits->palette = palette;
    NGCreditsRedraw(credits);
}

void NGCreditsRedraw(NGCredits *credits) {
    credits->drawn = CREDITS_NOT_DRAWN;
}

void NGCreditsUpdate(NGCredits *credits) {
    if (!NGSystemIsMVS())
        return;
    u8 now = FREE_PLAY;
    if (!NGDipFreePlay()) {
        now = (credits->players & NG_ARCADE_P1) ? NGArcadeGetCredits(0) : 0;
        if (credits->players & NG_ARCADE_P2)
            now = (u8)(now + NGArcadeGetCredits(1));
        if (now > 99)
            now = 99;
    }
    if (now == credits->drawn)
        return;
    credits->drawn = now;
    if (now == FREE_PLAY)
        NGTextPrint(credits->layout, credits->palette, "FREE PLAY");
    else
        NGTextPrintf(credits->layout, credits->palette, "CREDIT %02u", now);
}

/* ---- Text boxes ---- */

enum { TOP_LEFT, TOP, TOP_RIGHT, LEFT, MIDDLE, RIGHT, BOTTOM_LEFT, BOTTOM, BOTTOM_RIGHT, MORE };

#define SYSTEM_FONT    0    /* Thin letters with a background */
#define PALETTE_CODES  0x10 /* and the 15 after it */
#define BLINK_FRAMES   32   /* A power of two */
#define SOUND_INTERVAL 1    /* Every other character */

void NGTextBoxInit(NGTextBox *box, u8 x, u8 y, u8 width, u8 height, u8 palette) {
    if (!box)
        return;
    box->next = "";
    box->font = SYSTEM_FONT;
    box->frame = NG_HUD_FRAME_TILES;
    box->x = x;
    box->y = y;
    box->width = (width < 3) ? 3 : width;
    box->height = (height < 3) ? 3 : height;
    box->palette = palette;
    box->text_palette = palette;
    box->state = NG_TEXT_CLOSED;
    box->delay = 2;
    box->has_sound = 0;
}

void NGTextBoxSetSpeed(NGTextBox *box, u8 frames) {
    box->delay = frames;
}

void NGTextBoxSetSound(NGTextBox *box, u8 sfx) {
    box->sound = sfx;
    box->has_sound = 1;
}

void NGTextBoxSetFont(NGTextBox *box, u16 font) {
    box->font = font;
}

void NGTextBoxSetFrame(NGTextBox *box, u16 tiles) {
    box->frame = tiles;
}

static void start_page(NGTextBox *box) {
    NGFixFill((u8)(box->x + 1), (u8)(box->y + 1), (u8)(box->width - 2), (u8)(box->height - 2),
              (u16)(box->frame + MIDDLE), box->palette);
    box->column = 0;
    box->row = 0;
    box->wait = 0;
    box->blink = 0;
    box->state = NG_TEXT_TYPING;
}

void NGTextBoxOpen(NGTextBox *box, const char *text) {
    if (!box || !text)
        return;
    u16 frame = box->frame;
    box->next = text;
    box->text_palette = box->palette;
    NGFixDrawBoxTiles(box->x, box->y, box->width, box->height, box->palette, frame,
                      (u16)(frame + TOP_RIGHT), (u16)(frame + BOTTOM_LEFT),
                      (u16)(frame + BOTTOM_RIGHT), (u16)(frame + TOP), (u16)(frame + LEFT),
                      (u16)(frame + MIDDLE));
    /* The left and the right side, and top and bottom, are not the same */
    NGFixFill((u8)(box->x + box->width - 1), (u8)(box->y + 1), 1, (u8)(box->height - 2),
              (u16)(frame + RIGHT), box->palette);
    NGFixFill((u8)(box->x + 1), (u8)(box->y + box->height - 1), (u8)(box->width - 2), 1,
              (u16)(frame + BOTTOM), box->palette);
    start_page(box);
}

static u8 is_end_of_word(char c) {
    return c == '\0' || c == ' ' || c == '\n' || c == '\f';
}

static u8 is_palette_code(char c) {
    return ((u8)c & 0xF0) == PALETTE_CODES;
}

/* Letters up to the next space */
static u16 word_length(const char *text) {
    u16 length = 0;
    for (; !is_end_of_word(*text); text++) {
        if (!is_palette_code(*text))
            length++;
    }
    return length;
}

/* Show one character, and do what comes before it. Changes the state at the end of
 * the page. */
static void show_character(NGTextBox *box) {
    u8 columns = (u8)(box->width - 2);
    u8 rows = (u8)(box->height - 2);
    u8 starts_word = (box->column == 0) ? 1 : 0;

    for (;;) {
        char c = *box->next;
        if (c == '\0') {
            box->state = NG_TEXT_DONE;
            return;
        }
        if (is_palette_code(c)) {
            box->text_palette = (u8)(c & 0x0F);
            box->next++;
            continue;
        }
        if (c == '\f') {
            box->next++;
            box->state = *box->next ? NG_TEXT_WAITING : NG_TEXT_DONE;
            return;
        }
        if (c == '\n') {
            box->next++;
            box->column = 0;
            box->row++;
            starts_word = 1;
            continue;
        }
        if (c == ' ') {
            box->next++;
            if (box->column) /* Not at the start of a line */
                box->column++;
            starts_word = 1;
            continue;
        }
        if (box->column && starts_word) {
            u16 end = (u16)(box->column + word_length(box->next));
            if (end > columns) {
                box->column = 0;
                box->row++;
            }
        }
        if (box->column >= columns) { /* A word longer than a line */
            box->column = 0;
            box->row++;
        }
        if (box->row >= rows) {
            box->state = NG_TEXT_WAITING;
            return;
        }
        NGFixPut((u8)(box->x + 1 + box->column), (u8)(box->y + 1 + box->row),
                 (u16)(box->font + (u8)c), box->text_palette);
        box->next++;
        box->column++;
        return;
    }
}

static void show_more_sign(NGTextBox *box, u8 visible) {
    NGFixPut((u8)(box->x + box->width - 2), (u8)(box->y + box->height - 1),
             (u16)(box->frame + (visible ? MORE : BOTTOM)), box->palette);
}

NGTextBoxState NGTextBoxUpdate(NGTextBox *box) {
    switch (box->state) {
        case NG_TEXT_TYPING:
            if (box->wait) {
                box->wait--;
                break;
            }
            do {
                show_character(box);
            } while (!box->delay && box->state == NG_TEXT_TYPING);
            box->wait = box->delay ? (u8)(box->delay - 1) : 0;
            if (box->has_sound && box->state == NG_TEXT_TYPING && !(box->column & SOUND_INTERVAL))
                NGSfxPlay(box->sound);
            break;
        case NG_TEXT_WAITING:
            if ((box->blink & (BLINK_FRAMES / 2 - 1)) == 0)
                show_more_sign(box, !(box->blink & (BLINK_FRAMES / 2)));
            box->blink++;
            break;
        default:
            break;
    }
    return (NGTextBoxState)box->state;
}

u8 NGTextBoxNext(NGTextBox *box) {
    switch (box->state) {
        case NG_TEXT_TYPING:
            while (box->state == NG_TEXT_TYPING)
                show_character(box);
            break;
        case NG_TEXT_WAITING:
            show_more_sign(box, 0);
            start_page(box);
            break;
        case NG_TEXT_DONE:
            NGTextBoxClose(box);
            break;
        default:
            break;
    }
    return (box->state != NG_TEXT_CLOSED) ? 1 : 0;
}

void NGTextBoxClose(NGTextBox *box) {
    if (box->state == NG_TEXT_CLOSED)
        return;
    NGFixClear(box->x, box->y, box->width, box->height);
    box->state = NG_TEXT_CLOSED;
}
