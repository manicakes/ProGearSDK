/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file neogeo_core.h
 * @brief Master header for NeoGeo Core Foundation Library.
 *
 * Include this single header to access all core functionality:
 * - Fixed-width integer types
 * - Fixed-point math and trigonometry
 * - Arena memory allocator
 *
 * This library contains foundational utilities with no hardware dependencies.
 * It can be used by both the HAL and SDK layers.
 */

/**
 * @defgroup core Core - Foundation Library
 * @brief Foundational types, math, and memory utilities.
 *
 * The Core library provides platform-independent foundations used throughout
 * the SDK. These modules have no hardware dependencies.
 *
 * Modules:
 * - @ref types - Fixed-width integer types (u8, u16, u32, etc.)
 * - @ref math - Fixed-point math, vectors, and trigonometry
 * - @ref arena - Bump-pointer arena memory allocator
 * - @ref log - Messages and assertions for debug builds
 */

#ifndef NG_NEOGEO_CORE_H
#define NG_NEOGEO_CORE_H

/* Foundation types */
#include <ng_types.h>

/* Fixed-point math */
#include <ng_math.h>

/* Memory management */
#include <ng_arena.h>

/* Messages and assertions for debug builds */
#include <ng_log.h>

/* String/memory functions (for compiler-generated calls) */
#include <ng_string.h>

/* Pseudo-random number generator */
#include <ng_rand.h>

#endif /* NG_NEOGEO_CORE_H */
