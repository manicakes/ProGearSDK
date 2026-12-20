/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file ng_types.h
 * @brief Basic type definitions for NeoGeo HAL.
 *
 * Provides fixed-width integer types and volatile variants for hardware access.
 */

#ifndef NG_TYPES_H
#define NG_TYPES_H

#include <stdint.h>

/**
 * @defgroup types Basic Types
 * @ingroup hal
 * @brief Fixed-width integer types and volatile variants.
 * @{
 */

/** @name Integer Types */
/** @{ */
typedef uint8_t u8;   /**< Unsigned 8-bit integer */
typedef uint16_t u16; /**< Unsigned 16-bit integer */
typedef uint32_t u32; /**< Unsigned 32-bit integer */
typedef int8_t s8;    /**< Signed 8-bit integer */
typedef int16_t s16;  /**< Signed 16-bit integer */
typedef int32_t s32;  /**< Signed 32-bit integer */
/** @} */

/** @name Volatile Types (for hardware registers) */
/** @{ */
typedef volatile u8 vu8;   /**< Volatile unsigned 8-bit */
typedef volatile u16 vu16; /**< Volatile unsigned 16-bit */
typedef volatile u32 vu32; /**< Volatile unsigned 32-bit */
/** @} */

/** @name Geometry & Generational Handles */
/** @{ */

/** 2D integer pixel point */
typedef struct {
    s16 x; /**< X coordinate in pixels */
    s16 y; /**< Y coordinate in pixels */
} NGPoint;

/**
 * Unified 16-bit generational handle.
 * Lower 8 bits = slot index (0-255), upper 8 bits = non-zero generation (1-255).
 * Value 0 (NG_INVALID_HANDLE) is guaranteed invalid, so zero-initialized structs
 * are safely invalid and reused slots reject stale handles.
 */
typedef u16 NGHandle;

/** Universal invalid handle sentinel */
#define NG_INVALID_HANDLE ((NGHandle)0)

static inline NGHandle NGHandleMake(u8 index, u8 gen) {
    return (NGHandle)(((u16)gen << 8) | index);
}

static inline u8 NGHandleIndex(NGHandle h) {
    return (u8)(h & 0xFFu);
}

static inline u8 NGHandleGen(NGHandle h) {
    return (u8)(h >> 8);
}

static inline u8 NGHandleIsValid(NGHandle h) {
    return (h != NG_INVALID_HANDLE) ? 1 : 0;
}

static inline u8 NGHandleNextGen(u8 gen) {
    gen++;
    return gen ? gen : 1;
}
/** @} */

/** @} */

#ifndef NULL
#define NULL ((void *)0)
#endif

#endif /* NG_TYPES_H */
