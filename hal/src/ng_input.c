/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#include <ng_input.h>
#include <ng_hardware.h>

#define NUM_BUTTONS  10
#define HISTORY_MASK (NG_INPUT_HISTORY_LEN - 1u)

/* Canonical facing-relative direction bits for motion matching */
#define CANON_U 0x01u
#define CANON_D 0x02u
#define CANON_B 0x04u
#define CANON_F 0x08u

typedef struct {
    u16 state;
    u16 pressed;
} InputHistoryEntry;

typedef struct {
    u16 current;
    u16 previous;
    u16 pressed;
    u16 released;
    u16 hold_frames[NUM_BUTTONS];
    u16 release_frames[NUM_BUTTONS];
    InputHistoryEntry history[NG_INPUT_HISTORY_LEN];
    u8 hist_head;
    u8 hist_count;
    u8 motion_count; /* Frames that belong to motions not used yet */
    u8 timers_dirty;
} InputState;

static InputState g_input[2];

typedef struct {
    u16 current;
    u16 previous;
    u16 pressed;
    u16 released;
} SystemState;

static SystemState g_system;

static const u16 BUTTON_BITS[NUM_BUTTONS] = {
    NG_BTN_UP, NG_BTN_DOWN, NG_BTN_LEFT, NG_BTN_RIGHT, NG_BTN_A,
    NG_BTN_B,  NG_BTN_C,    NG_BTN_D,    NG_BTN_START, NG_BTN_SELECT,
};

static u8 button_to_index(u16 button) {
    for (u8 i = 0; i < NUM_BUTTONS; i++) {
        if (button == BUTTON_BITS[i]) {
            return i;
        }
    }
    return 0;
}

static u16 read_player_input(u8 player) {
    /* P1CNT/P2CNT are active-low (0 = pressed) with bit order UDLRABCD, which is
     * exactly the NG_BTN_UP..NG_BTN_D layout, so the inverted low byte maps
     * straight onto the button bitmask. */
    u8 joy = (player == 0) ? NG_REG_P1CNT : NG_REG_P2CNT;
    u16 result = (u8)~joy;

    /* STATUS_B bits 0-3: Start P1, Select P1, Start P2, Select P2 (active-low) */
    u8 status = (u8)~NG_REG_STATUS_B;

    if (player == 0) {
        if (status & 0x01)
            result |= NG_BTN_START;
        if (status & 0x02)
            result |= NG_BTN_SELECT;
    } else {
        if (status & 0x04)
            result |= NG_BTN_START;
        if (status & 0x08)
            result |= NG_BTN_SELECT;
    }

    return result;
}

static u16 read_system_input(void) {
    u16 result = 0;

    /* STATUS_A: active-low, bits 0-2 = Coin1, Coin2, Service */
    u8 status_a = (u8)~NG_REG_STATUS_A;

    if (status_a & 0x01)
        result |= NG_SYS_COIN1;
    if (status_a & 0x02)
        result |= NG_SYS_COIN2;
    if (status_a & 0x04)
        result |= NG_SYS_SERVICE;

    return result;
}

static void update_player_state(u8 player, u16 raw) {
    InputState *state = &g_input[player];

    state->previous = state->current;
    state->current = raw;
    state->pressed = (u16)(raw & (u16)~state->previous);
    state->released = (u16)((u16)~raw & state->previous);

    /* Push into circular input history */
    state->hist_head = (u8)((state->hist_head + 1u) & HISTORY_MASK);
    state->history[state->hist_head].state = state->current;
    state->history[state->hist_head].pressed = state->pressed;
    if (state->hist_count < NG_INPUT_HISTORY_LEN) {
        state->hist_count++;
    }
    if (state->motion_count < NG_INPUT_HISTORY_LEN) {
        state->motion_count++;
    }

    /* Fast path: idle controller with clean timers skips the 10-button loop */
    if ((state->current | state->previous) != 0) {
        for (int i = 0; i < NUM_BUTTONS; i++) {
            u16 btn = BUTTON_BITS[i];

            if (state->current & btn) {
                if (state->hold_frames[i] < 0xFFFFu) {
                    state->hold_frames[i]++;
                }
                state->release_frames[i] = 0;
            } else {
                if (state->released & btn) {
                    state->release_frames[i] = state->hold_frames[i];
                } else {
                    state->release_frames[i] = 0;
                }
                state->hold_frames[i] = 0;
            }
        }
        state->timers_dirty = 1;
    } else if (state->timers_dirty) {
        for (int i = 0; i < NUM_BUTTONS; i++) {
            state->release_frames[i] = 0;
        }
        state->timers_dirty = 0;
    }
}

void NGInputReset(void) {
    for (int p = 0; p < 2; p++) {
        InputState *state = &g_input[p];
        state->current = 0;
        state->previous = 0;
        state->pressed = 0;
        state->released = 0;
        state->hist_head = (u8)(NG_INPUT_HISTORY_LEN - 1u);
        state->hist_count = 0;
        state->motion_count = 0;
        state->timers_dirty = 0;
        for (int i = 0; i < NUM_BUTTONS; i++) {
            state->hold_frames[i] = 0;
            state->release_frames[i] = 0;
        }
        for (int i = 0; i < NG_INPUT_HISTORY_LEN; i++) {
            state->history[i].state = 0;
            state->history[i].pressed = 0;
        }
    }

    g_system.current = 0;
    g_system.previous = 0;
    g_system.pressed = 0;
    g_system.released = 0;
}

void NGInputInit(void) {
    NGInputReset();

    for (int p = 0; p < 2; p++) {
        u16 initial = read_player_input((u8)p);
        g_input[p].current = initial;
        g_input[p].previous = initial;
    }

    u16 sys_initial = read_system_input();
    g_system.current = sys_initial;
    g_system.previous = sys_initial;
}

void NGInputUpdate(void) {
    for (u8 p = 0; p < 2; p++) {
        update_player_state(p, read_player_input(p));
    }

    g_system.previous = g_system.current;
    g_system.current = read_system_input();
    g_system.pressed = (u16)(g_system.current & (u16)~g_system.previous);
    g_system.released = (u16)((u16)~g_system.current & g_system.previous);
}

void NGInputInject(u8 player, u16 raw) {
    if (player > 1) {
        return;
    }
    update_player_state(player, raw);
}

u8 NGInputHeld(u8 player, u16 buttons) {
    if (player > 1)
        return 0;
    return (g_input[player].current & buttons) == buttons;
}

u8 NGInputHeldAny(u8 player, u16 buttons) {
    if (player > 1)
        return 0;
    return (g_input[player].current & buttons) != 0;
}

u8 NGInputPressed(u8 player, u16 buttons) {
    if (player > 1)
        return 0;
    return (g_input[player].pressed & buttons) == buttons;
}

u8 NGInputPressedAny(u8 player, u16 buttons) {
    if (player > 1)
        return 0;
    return (g_input[player].pressed & buttons) != 0;
}

u8 NGInputReleased(u8 player, u16 buttons) {
    if (player > 1)
        return 0;
    return (g_input[player].released & buttons) == buttons;
}

u8 NGInputReleasedAny(u8 player, u16 buttons) {
    if (player > 1)
        return 0;
    return (g_input[player].released & buttons) != 0;
}

u16 NGInputGetRaw(u8 player) {
    if (player > 1)
        return 0;
    return g_input[player].current;
}

u8 NGInputBufferedPress(u8 player, u16 button, u8 window_frames) {
    if (player > 1 || button == 0 || window_frames == 0) {
        return 0;
    }

    const InputState *state = &g_input[player];
    u8 limit = window_frames;
    if (limit > state->hist_count) {
        limit = state->hist_count;
    }

    for (u8 t = 0; t < limit; t++) {
        u8 idx = (u8)((state->hist_head - t) & HISTORY_MASK);
        if ((state->history[idx].pressed & button) == button) {
            return 1;
        }
    }
    return 0;
}

void NGInputConsumeBuffer(u8 player, u16 button) {
    if (player > 1 || button == 0) {
        return;
    }

    InputState *state = &g_input[player];
    u16 mask = (u16)~button;
    for (u8 i = 0; i < NG_INPUT_HISTORY_LEN; i++) {
        state->history[i].pressed &= mask;
    }
}

static u8 canonical_dir(u16 raw, u8 facing_right) {
    u16 ud = raw & (NG_BTN_UP | NG_BTN_DOWN);
    if (ud == (NG_BTN_UP | NG_BTN_DOWN)) {
        ud = 0;
    }
    u16 lr = raw & (NG_BTN_LEFT | NG_BTN_RIGHT);
    if (lr == (NG_BTN_LEFT | NG_BTN_RIGHT)) {
        lr = 0;
    }

    u8 c = 0;
    if (ud & NG_BTN_UP)
        c |= CANON_U;
    if (ud & NG_BTN_DOWN)
        c |= CANON_D;
    if (facing_right) {
        if (lr & NG_BTN_RIGHT)
            c |= CANON_F;
        if (lr & NG_BTN_LEFT)
            c |= CANON_B;
    } else {
        if (lr & NG_BTN_LEFT)
            c |= CANON_F;
        if (lr & NG_BTN_RIGHT)
            c |= CANON_B;
    }
    return c;
}

u8 NGInputCheckMotion(u8 player, NGInputMotion motion, u8 facing_right, u8 window_frames) {
    if (player > 1 || window_frames == 0 || motion >= NG_MOTION_COUNT) {
        return 0;
    }

    const InputState *state = &g_input[player];
    u8 count = window_frames;
    if (count > state->motion_count) {
        count = state->motion_count;
    }
    if (count < 3) {
        return 0;
    }

    if (motion == NG_MOTION_DASH_FWD || motion == NG_MOTION_DASH_BACK) {
        u8 target_dir = (motion == NG_MOTION_DASH_FWD) ? CANON_F : CANON_B;
        u16 target_btn;
        if (motion == NG_MOTION_DASH_FWD) {
            target_btn = facing_right ? NG_BTN_RIGHT : NG_BTN_LEFT;
        } else {
            target_btn = facing_right ? NG_BTN_LEFT : NG_BTN_RIGHT;
        }

        /* Double-tap dashes trigger strictly on the frame of the second tap */
        const InputHistoryEntry *cur = &state->history[state->hist_head];
        if (canonical_dir(cur->state, facing_right) != target_dir ||
            (cur->pressed & target_btn) == 0) {
            return 0;
        }

        u8 step = 0;
        for (s16 t = (s16)count - 1; t >= 1; t--) {
            u8 idx = (u8)((state->hist_head - (u8)t) & HISTORY_MASK);
            u8 d = canonical_dir(state->history[idx].state, facing_right);
            if (step == 0) {
                if (d == target_dir) {
                    step = 1;
                }
            } else {
                if (d == 0) {
                    return 1;
                }
            }
        }
        return 0;
    }

    static const u8 MOTION_STEPS[5][3] = {
        {CANON_D, CANON_D | CANON_F, CANON_F}, /* NG_MOTION_QCF */
        {CANON_D, CANON_D | CANON_B, CANON_B}, /* NG_MOTION_QCB */
        {CANON_F, CANON_D, CANON_D | CANON_F}, /* NG_MOTION_DP  */
        {CANON_B, CANON_D, CANON_F},           /* NG_MOTION_HCF */
        {CANON_F, CANON_D, CANON_B},           /* NG_MOTION_HCB */
    };

    const u8 *steps = MOTION_STEPS[motion];
    u8 step = 0;
    for (s16 t = (s16)count - 1; t >= 0; t--) {
        u8 idx = (u8)((state->hist_head - (u8)t) & HISTORY_MASK);
        u8 d = canonical_dir(state->history[idx].state, facing_right);
        if (d == steps[step]) {
            step++;
            if (step == 3) {
                return 1;
            }
        }
    }
    return 0;
}

void NGInputConsumeMotion(u8 player) {
    if (player > 1) {
        return;
    }
    g_input[player].motion_count = 0;
}

u16 NGInputGetHistory(u8 player, u8 frames_ago) {
    if (player > 1) {
        return 0;
    }
    const InputState *state = &g_input[player];
    if (frames_ago >= state->hist_count) {
        return 0;
    }
    u8 idx = (u8)((state->hist_head - frames_ago) & HISTORY_MASK);
    return state->history[idx].state;
}

void NGInputClearHistory(u8 player) {
    if (player > 1) {
        return;
    }
    InputState *state = &g_input[player];
    state->hist_head = (u8)(NG_INPUT_HISTORY_LEN - 1u);
    state->hist_count = 0;
    state->motion_count = 0;
    for (u8 i = 0; i < NG_INPUT_HISTORY_LEN; i++) {
        state->history[i].state = 0;
        state->history[i].pressed = 0;
    }
}

s8 NGInputGetX(u8 player) {
    if (player > 1)
        return 0;
    u16 state = g_input[player].current;
    s8 x = 0;
    if (state & NG_BTN_LEFT)
        x -= 1;
    if (state & NG_BTN_RIGHT)
        x += 1;
    return x;
}

s8 NGInputGetY(u8 player) {
    if (player > 1)
        return 0;
    u16 state = g_input[player].current;
    s8 y = 0;
    if (state & NG_BTN_UP)
        y -= 1;
    if (state & NG_BTN_DOWN)
        y += 1;
    return y;
}

u16 NGInputHeldFrames(u8 player, u16 button) {
    if (player > 1)
        return 0;
    u8 idx = button_to_index(button);
    return g_input[player].hold_frames[idx];
}

u16 NGInputReleasedFrames(u8 player, u16 button) {
    if (player > 1)
        return 0;
    u8 idx = button_to_index(button);
    return g_input[player].release_frames[idx];
}

u8 NGSystemHeld(u16 buttons) {
    return (g_system.current & buttons) == buttons;
}

u8 NGSystemPressed(u16 buttons) {
    return (g_system.pressed & buttons) == buttons;
}

u8 NGSystemReleased(u16 buttons) {
    return (g_system.released & buttons) == buttons;
}

u16 NGSystemGetRaw(void) {
    return g_system.current;
}
