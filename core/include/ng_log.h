/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file ng_log.h
 * @brief Messages and assertions for debug builds.
 *
 * Build with `make NG_DEBUG=1` to turn them on. In other builds they compile to
 * nothing. A debug build also
 *
 * - tells when memory, actors, sprites or palettes run out,
 * - shows a crash screen with the registers and the callers when the 68000 stops at
 *   an error, or an assertion fails. `m68k-elf-addr2line -f -e build/game.elf 1A2C`
 *   turns an address into a function and a line.
 *
 * `make mame NG_DEBUG=1` prints the messages in the terminal. On a console only the
 * last ones can be seen, on the crash screen.
 */

#ifndef NG_LOG_H
#define NG_LOG_H

#include <ng_types.h>

/**
 * @defgroup log Log
 * @ingroup core
 * @brief Messages and assertions for debug builds.
 * @{
 */

#ifndef NG_DEBUG
#define NG_DEBUG 0
#endif

/** Write a message. Use NG_LOG(), which release builds leave out. */
void NGLog(const char *format, ...) __attribute__((format(printf, 1, 2)));

/** Show the crash screen. Use NG_ASSERT(), which release builds leave out. */
void NGAssertFailed(const char *condition, const char *file, u16 line) __attribute__((noreturn));

#if NG_DEBUG

/** Write a message, with the format of NGTextFormat(). */
#define NG_LOG(...) NGLog(__VA_ARGS__)

/** Write a message only the first time. */
#define NG_LOG_ONCE(...)        \
    do {                        \
        static u8 _logged;      \
        if (!_logged) {         \
            _logged = 1;        \
            NGLog(__VA_ARGS__); \
        }                       \
    } while (0)

/** Stop with the crash screen if a condition is false. */
#define NG_ASSERT(condition) \
    ((condition) ? (void)0 : NGAssertFailed(#condition, __FILE__, __LINE__))

#else

#define NG_LOG(...)          ((void)0)
#define NG_LOG_ONCE(...)     ((void)0)
#define NG_ASSERT(condition) ((void)0)

#endif

/** @} */ /* end of log group */

#endif /* NG_LOG_H */
