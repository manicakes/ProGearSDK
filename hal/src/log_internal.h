/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* What the crash screen shows of the log */

#ifndef NG_LOG_INTERNAL_H
#define NG_LOG_INTERNAL_H

#include <ng_types.h>

#define NG_LOG_LENGTH 39 /* With the end of the string */
#define NG_LOG_KEPT   4  /* A power of two */

/* The last messages. The oldest is at _ng_log_next. */
extern char _ng_log_lines[NG_LOG_KEPT][NG_LOG_LENGTH];
extern u8 _ng_log_next;

#endif /* NG_LOG_INTERNAL_H */
