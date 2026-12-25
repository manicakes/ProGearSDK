/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#ifndef STREET_H
#define STREET_H

#include <ng_types.h>

/* === The elevated train === */

/** Send a train, which may stop over the street and wait. */
void StreetSendTrain(u8 stops);
u8 StreetTrainHasStopped(void);
void StreetTrainLeave(void);

#endif
