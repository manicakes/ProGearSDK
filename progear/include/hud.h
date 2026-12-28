/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file hud.h
 * @brief Gauges, counters, credits and text boxes.
 *
 * All of them are drawn on the fix layer, so they need no sprites, and write only
 * the tiles that change. They are plain structs that belong to the game. Call the
 * Update function of each once per frame.
 *
 * ```c
 * NGGauge life;
 * NGGaugeInit(&life, 2, 4, 14, 100, 0);
 * ...
 * NGGaugeSet(&life, player->health);
 * NGGaugeUpdate(&life);
 * ```
 *
 * Whatever clears the fix layer erases them too. Call the Redraw function then.
 */

#ifndef NG_HUD_H
#define NG_HUD_H

#include <ng_types.h>
#include <ng_color.h>
#include <ng_fix.h>

/**
 * @defgroup hud HUD
 * @ingroup sdk
 * @brief Gauges, counters and text boxes.
 * @{
 */

/** The engine's own art, see progear/assets/assets.yaml */
#define NG_HUD_GAUGE_TILES 0x400
#define NG_HUD_FRAME_TILES 0x45A

/** @name Gauges */
/** @{ */

/** A bar for health, power or time, exact to the pixel */
typedef struct {
    u16 max;
    u16 tiles;
    u8 x, y, width;
    u8 palette;
    u8 mirrored;
    u8 delay;
    u8 speed;
    u8 wait;        /* Frames until the lost part shrinks */
    u16 full;       /* In pixels */
    u16 lost;       /* Up to where the lost part goes */
    u16 drawn_full; /* What is on screen */
    u16 drawn_lost;
} NGGauge;

/**
 * Set up a gauge. It is full, and appears with the next NGGaugeUpdate().
 *
 * @param gauge   Gauge
 * @param x       Left column (0-39)
 * @param y       Row (0-31)
 * @param width   In tiles
 * @param max     Value of a full gauge
 * @param palette Fix palette (0-15), see NGGaugeSetColors()
 */
void NGGaugeInit(NGGauge *gauge, u8 x, u8 y, u8 width, u16 max, u8 palette);

/** Let the gauge shrink to the right instead, as for player 2 in a fighting game. */
void NGGaugeSetMirrored(NGGauge *gauge, u8 mirrored);

/**
 * What was just lost stays visible in another color and then follows.
 *
 * @param gauge Gauge
 * @param delay Frames before it starts to shrink (default 30)
 * @param speed Pixels per frame, or 0 for no such effect (default 1)
 */
void NGGaugeSetTrail(NGGauge *gauge, u8 delay, u8 speed);

/**
 * Use your own picture: an entry of fix_tiles with "gauge: true" in assets.yaml.
 *
 * @param gauge Gauge
 * @param tiles NGFIX_NAME from progear_assets.h
 */
void NGGaugeSetTiles(NGGauge *gauge, u16 tiles);

/** Set the value. It is limited to the maximum, and shows one pixel unless it is 0. */
void NGGaugeSet(NGGauge *gauge, u16 value);

/** Set the value without showing what was lost, for example when a new round starts. */
void NGGaugeJump(NGGauge *gauge, u16 value);

/** Draw what has changed. Call this once per frame. */
void NGGaugeUpdate(NGGauge *gauge);

/** Draw all of it, after something else was drawn there. */
void NGGaugeRedraw(NGGauge *gauge);

/**
 * Set the colors of a palette that the engine's gauges use: 12 to 15. It needs 1
 * (light) and 2 (dark) for the edges too. Palette 0 has them already, with yellow
 * for the full part.
 */
void NGGaugeSetColors(u8 palette, NGColor full, NGColor lost, NGColor empty);
/** @} */

/** @name Counters */
/** @{ */

/** A number that rolls up to its new value, like a score */
typedef struct {
    u32 value;
    u32 shown;
    u8 x, y, digits;
    u8 palette;
    u8 zeros;
    char drawn[10];
} NGCounter;

/**
 * Set up a counter at 0. It appears with the next NGCounterUpdate().
 *
 * @param counter Counter
 * @param x       Left column
 * @param y       Row
 * @param digits  Width (1-10). The number is aligned right
 * @param palette Fix palette (0-15)
 */
void NGCounterInit(NGCounter *counter, u8 x, u8 y, u8 digits, u8 palette);

/** Fill up with zeros (default: spaces). */
void NGCounterSetZeros(NGCounter *counter, u8 enabled);

/** Set a new value to roll to. Numbers that do not fit show as 99...9. */
void NGCounterSet(NGCounter *counter, u32 value);

/** Set a new value, and show it right away. */
void NGCounterJump(NGCounter *counter, u32 value);

/** Roll on, and draw the digits that changed. Call this once per frame. */
void NGCounterUpdate(NGCounter *counter);

/** Draw all digits, after something else was drawn there. */
void NGCounterRedraw(NGCounter *counter);
/** @} */

/** @name Credits */
/** @{ */

/** "CREDIT 02" or "FREE PLAY". Showing it is the game's duty on an arcade board */
typedef struct {
    NGFixLayout layout;
    u8 players;
    u8 palette;
    u8 drawn;
} NGCredits;

/** Letters in both texts */
#define NG_CREDITS_WIDTH 9

/**
 * Set up the credits. They appear with the next NGCreditsUpdate(), and never on a home console,
 * which has none.
 *
 * @param credits Credits
 * @param players NG_ARCADE_P1, NG_ARCADE_P2, or both of them for the sum
 * @param layout  Where, for example NGFixLayoutAlign(NG_ALIGN_RIGHT, NG_ALIGN_BOTTOM)
 * @param palette Fix palette (0-15)
 */
void NGCreditsInit(NGCredits *credits, u8 players, NGFixLayout layout, u8 palette);

/** Draw them if they have changed. Call this once per frame. */
void NGCreditsUpdate(NGCredits *credits);

/** Draw them again, after something else was drawn there. */
void NGCreditsRedraw(NGCredits *credits);
/** @} */

/** @name Text Boxes */
/** @{ */

/** @name Control codes in the text of a text box
 * `\n` starts a new line and `\f` a new page. These change the palette:
 * `"Take the " NG_TEXT_PAL_1 "red key" NG_TEXT_PAL_0 "."`
 * @{ */
#define NG_TEXT_PAL_0 "\020"
#define NG_TEXT_PAL_1 "\021"
#define NG_TEXT_PAL_2 "\022"
#define NG_TEXT_PAL_3 "\023"
#define NG_TEXT_PAL_4 "\024"
#define NG_TEXT_PAL_5 "\025"
#define NG_TEXT_PAL_6 "\026"
#define NG_TEXT_PAL_7 "\027"
/** @} */

/** What a text box is doing */
typedef enum {
    NG_TEXT_CLOSED,  /**< Not on screen */
    NG_TEXT_TYPING,  /**< Characters appear */
    NG_TEXT_WAITING, /**< The page is full, and there is more */
    NG_TEXT_DONE,    /**< All of the text was shown */
} NGTextBoxState;

/** A frame with text that appears letter by letter */
typedef struct {
    const char *next; /* Character to come */
    u16 font;
    u16 frame;
    u8 x, y, width, height;
    u8 palette;
    u8 text_palette;
    u8 state;
    u8 delay; /* Frames per character */
    u8 sound;
    u8 has_sound;
    u8 wait;
    u8 column, row; /* Of the next character, inside of the frame */
    u8 blink;
} NGTextBox;

/**
 * Set up a text box. It opens with NGTextBoxOpen().
 *
 * Lines wrap between words.
 *
 * @param box     Text box
 * @param x       Left column of the frame
 * @param y       Top row of the frame
 * @param width   Width with the frame in tiles, at least 3
 * @param height  Height with the frame in tiles, at least 3
 * @param palette Fix palette (0-15): 1 is the text, 2 the background, 3 the shade of
 *                the frame
 */
void NGTextBoxInit(NGTextBox *box, u8 x, u8 y, u8 width, u8 height, u8 palette);

/** Set the number of frames for each character. The default is 2, 0 shows a page at once. */
void NGTextBoxSetSpeed(NGTextBox *box, u8 frames);

/** Play a sound effect with every other character. */
void NGTextBoxSetSound(NGTextBox *box, u8 sfx);

/**
 * Use another font than that of the system.
 *
 * Its letters should have a background in the color of the frame. The font that the
 * engine uses for other text has none, so the game would show between the letters.
 *
 * @param box  Text box
 * @param font As for NGTextSetFont(), for example NGFIX_NAME for a font in fix_tiles
 */
void NGTextBoxSetFont(NGTextBox *box, u16 font);

/**
 * Use your own frame: a picture of 80x8 pixels in fix_tiles, with the nine parts of
 * the frame from the top left to the bottom right, and the sign for more pages.
 */
void NGTextBoxSetFrame(NGTextBox *box, u16 tiles);

/**
 * Draw the frame and start with a text.
 *
 * @param box  Text box
 * @param text Text. It has to stay in place
 */
void NGTextBoxOpen(NGTextBox *box, const char *text);

/** Show the next characters. Call this once per frame. */
NGTextBoxState NGTextBoxUpdate(NGTextBox *box);

/**
 * For the button: complete the page if characters still appear, else go to the next
 * page, or close the box after the last one.
 *
 * @return 1 while the box is open
 */
u8 NGTextBoxNext(NGTextBox *box);

/** Clear the area of the box. */
void NGTextBoxClose(NGTextBox *box);
/** @} */

/** @} */ /* end of hud group */

#endif /* NG_HUD_H */
