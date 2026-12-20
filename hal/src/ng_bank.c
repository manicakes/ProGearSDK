/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#include <ng_bank.h>
#include <ng_interrupt.h>

static volatile u8 g_current_bank = 0;

void NGBankSelectForce(u8 bank) {
    u16 sr = NGInterruptDisable();
    NG_REG_BANKSELECT = (u16)bank;
    g_current_bank = bank;
    NGInterruptRestore(sr);
}

void NGBankSelect(u8 bank) {
    if (bank == g_current_bank) {
        return;
    }
    NGBankSelectForce(bank);
}

u8 NGBankGetCurrent(void) {
    return g_current_bank;
}

u8 NGBankPush(u8 bank) {
    u16 sr = NGInterruptDisable();
    u8 prev = g_current_bank;
    if (bank != prev) {
        NG_REG_BANKSELECT = (u16)bank;
        g_current_bank = bank;
    }
    NGInterruptRestore(sr);
    return prev;
}

void NGBankPop(u8 prev_bank) {
    NGBankSelect(prev_bank);
}
