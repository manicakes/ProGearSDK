/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file graphic_slots.h
 * @brief Assigns hardware sprites to graphics (internal).
 *
 * The LSPC draws sprites in index order, so the sprites of one band have to
 * follow the draw order of its graphics. A graphic that moves to other sprites
 * must upload all of its tiles again, so the assignment moves as few as it can
 * and leaves everything else where it is.
 */

#ifndef GRAPHIC_SLOTS_H
#define GRAPHIC_SLOTS_H

#include <ng_types.h>

/** One graphic, in draw order */
typedef struct {
    u16 first; /**< In: its first sprite, 0 = none. Out: assigned, 0 = no room */
    u8 cols;   /**< Sprites needed */
} NGSlot;

/** Most graphics that can share a band */
#define NG_SLOTS_MAX 128

/**
 * Give each graphic a range of sprites in [begin, end), in order.
 *
 * If they do not all fit, those without sprites go without first, starting at
 * the back.
 * @param at_start The first graphics in an empty band get its first sprites, for a background:
 *                 its farthest layers stay, and everything else appears in front of them.
 *                 0 = those in the middle, as others may appear on both sides
 * @return Number of graphics that got no sprites
 */
u8 _NGSlotsAssign(NGSlot *slots, u8 count, u16 begin, u16 end, u8 at_start);

#endif /* GRAPHIC_SLOTS_H */
