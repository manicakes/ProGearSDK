/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#include <ng_log.h>
#include <ng_fix.h>

#include "log_internal.h"

/* Writes to this ROM address do nothing on a console. In MAME, tools/log.lua
 * picks them up. */
#define LOG_PORT (*(vu16 *)0x0FFFF0)

char _ng_log_lines[NG_LOG_KEPT][NG_LOG_LENGTH];
u8 _ng_log_next;

void NGLog(const char *format, ...) {
    char buffer[96];
    va_list args;
    va_start(args, format);
    NGTextFormatV(buffer, sizeof(buffer), format, args);
    va_end(args);

    char *kept = _ng_log_lines[_ng_log_next];
    _ng_log_next = (u8)((_ng_log_next + 1) & (NG_LOG_KEPT - 1));
    for (u8 i = 0; i < NG_LOG_LENGTH - 1 && buffer[i]; i++)
        *kept++ = buffer[i];
    *kept = '\0';

    for (const char *c = buffer; *c; c++)
        LOG_PORT = (u8)*c;
    LOG_PORT = '\n';
}
