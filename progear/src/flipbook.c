/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

#include <flipbook.h>
#include <graphic.h>

void NGFlipbookInit(NGFlipbook *fb, NGGraphic *graphic, const NGVisualAsset *asset, u16 speed_8_8,
                    NGFlipbookMode mode) {
    if (!fb) {
        return;
    }
    fb->graphic = graphic;
    fb->asset = asset;
    fb->frame_count = (asset && asset->frame_count > 0) ? asset->frame_count : 1;
    fb->current_frame = 0;
    fb->accum_8_8 = 0;
    fb->speed_8_8 = speed_8_8;
    fb->direction = 1;
    fb->mode = (u8)mode;
    fb->playing = 1;
    fb->finished = 0;

    if (fb->graphic) {
        NGGraphicSetFrame(fb->graphic, 0);
    }
}

void NGFlipbookSetSpeed(NGFlipbook *fb, u16 speed_8_8) {
    if (!fb) {
        return;
    }
    fb->speed_8_8 = speed_8_8;
}

void NGFlipbookSetPlaying(NGFlipbook *fb, u8 playing) {
    if (!fb) {
        return;
    }
    fb->playing = playing ? 1 : 0;
}

void NGFlipbookSeek(NGFlipbook *fb, u16 frame) {
    if (!fb) {
        return;
    }
    if (frame >= fb->frame_count) {
        frame = (u16)(fb->frame_count - 1u);
    }
    fb->current_frame = frame;
    fb->accum_8_8 = 0;
    fb->finished = 0;
    if (fb->graphic) {
        NGGraphicSetFrame(fb->graphic, frame);
    }
}

u8 NGFlipbookUpdate(NGFlipbook *fb) {
    if (!fb || !fb->playing || fb->finished || fb->frame_count <= 1 || fb->speed_8_8 == 0) {
        return 0;
    }

    fb->accum_8_8 = (u16)(fb->accum_8_8 + fb->speed_8_8);
    u16 steps = (u16)(fb->accum_8_8 >> 8);
    if (steps == 0) {
        return 0;
    }
    fb->accum_8_8 &= 0x00FFu;

    u16 prev_frame = fb->current_frame;
    u16 last = (u16)(fb->frame_count - 1u);

    while (steps > 0) {
        steps--;
        if (fb->mode == NG_FLIPBOOK_LOOP) {
            fb->current_frame++;
            if (fb->current_frame >= fb->frame_count) {
                fb->current_frame = 0;
            }
        } else if (fb->mode == NG_FLIPBOOK_ONCE) {
            if (fb->current_frame < last) {
                fb->current_frame++;
            }
            if (fb->current_frame >= last) {
                fb->finished = 1;
                break;
            }
        } else {
            /* NG_FLIPBOOK_PINGPONG */
            if (fb->direction >= 0) {
                if (fb->current_frame < last) {
                    fb->current_frame++;
                }
                if (fb->current_frame >= last) {
                    fb->direction = -1;
                }
            } else {
                if (fb->current_frame > 0) {
                    fb->current_frame--;
                }
                if (fb->current_frame == 0) {
                    fb->direction = 1;
                }
            }
        }
    }

    if (fb->current_frame != prev_frame) {
        if (fb->graphic) {
            NGGraphicSetFrame(fb->graphic, fb->current_frame);
        }
        return 1;
    }
    return 0;
}
