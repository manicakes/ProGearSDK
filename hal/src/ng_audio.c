/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file ng_audio.c
 * @brief NeoGeo YM2610 audio system implementation (68k side).
 *
 * Communicates with hal/z80/driver.s over NG_REG_SOUND using sequence-tagged
 * ACKs (0x81..0xFF) so consecutive identical bytes never falsely acknowledge.
 */

#include <ng_audio.h>

/* 1-byte commands */
#define CMD_NOP          0x00
#define CMD_SLOT_SWITCH  0x01
#define CMD_EYECATCHER   0x02
#define CMD_RESET        0x03
#define CMD_MUSIC_STOP   0x30
#define CMD_MUSIC_PAUSE  0x31
#define CMD_MUSIC_RESUME 0x32
#define CMD_SONG_STOP    0x33
#define CMD_GET_BEAT_0   0x34
#define CMD_GET_BEAT_1   0x35
#define CMD_SFX_STOP_CH  0x38 /* 0x38-0x3D: Stop SFX channel 0-5 */
#define CMD_SFX_STOP_ALL 0x3E
#define CMD_STOP_ALL     0x70
#define CMD_VOLUME_BASE  0x80 /* 0x80-0x8F: Master volume 0-15 */

/* 2-byte commands: [opcode, arg1] */
#define CMD_SFX_CENTER 0x40
#define CMD_SFX_LEFT   0x41
#define CMD_SFX_RIGHT  0x42
#define CMD_MUSIC_LOOP 0x44
#define CMD_MUSIC_ONCE 0x45
#define CMD_SONG_PLAY  0x46
#define CMD_MUSIC_VOL  0x48
#define CMD_MUSIC_FOUT 0x49
#define CMD_MUSIC_FIN  0x4A
#define CMD_FM_FILTER  0x4B

/* 3-byte commands: [opcode, arg1, arg2] */
#define CMD_SFX_CH_VOL  0x60
#define CMD_MUSIC_PITCH 0x61
#define CMD_SFX_PAN_EX  0x62

static u8 current_music_index = 0xFF;
static u8 current_song_index = 0xFF;
static u8 music_paused = 0;
static u8 master_volume = 15;
static u8 music_volume = 255;
static u8 fm_filter_amount = 0;
static u8 last_beat_num = 0;
static u8 last_beat_valid = 0;

/**
 * Send one byte to the Z80 and wait for a fresh sequence-tagged ACK (0x81..0xFF).
 * Reading prev before writing guarantees identical consecutive bytes cannot
 * falsely match the previous byte's reply, and stays self-synchronizing even
 * after async commands.
 */
static void audio_send_byte(u8 byte) {
    u8 prev = NG_REG_SOUND;
    u16 timeout = 0xFFFF;

    NG_REG_SOUND = byte;

    do {
        u8 reply = NG_REG_SOUND;
        if ((reply & 0x80u) && reply != prev) {
            return;
        }
        timeout--;
    } while (timeout > 0);
}

static void audio_send_2(u8 opcode, u8 arg1) {
    audio_send_byte(opcode);
    audio_send_byte(arg1);
}

static void audio_send_3(u8 opcode, u8 arg1, u8 arg2) {
    audio_send_byte(opcode);
    audio_send_byte(arg1);
    audio_send_byte(arg2);
}

void NGAudioSendCommand(u8 cmd) {
    if (cmd == CMD_RESET) {
        u16 timeout = 0xFFFF;
        NG_REG_SOUND = CMD_RESET;
        /* Z80 init_driver writes 0x00 when reset is complete */
        do {
            if (NG_REG_SOUND == 0x00) {
                return;
            }
            timeout--;
        } while (timeout > 0);
        return;
    }
    if (cmd == CMD_SLOT_SWITCH) {
        u16 timeout = 0xFFFF;
        NG_REG_SOUND = CMD_SLOT_SWITCH;
        do {
            if (NG_REG_SOUND == 0x01) {
                return;
            }
            timeout--;
        } while (timeout > 0);
        return;
    }
    if (cmd == CMD_EYECATCHER) {
        NG_REG_SOUND = CMD_EYECATCHER;
        return;
    }
    audio_send_byte(cmd);
}

void NGAudioSendCommandAsync(u8 cmd) {
    NG_REG_SOUND = cmd;
}

void NGAudioInit(void) {
    NGAudioSendCommand(CMD_RESET);
    master_volume = 15;
    music_volume = 255;
    current_music_index = 0xFF;
    current_song_index = 0xFF;
    music_paused = 0;
    fm_filter_amount = 0;
    last_beat_num = 0;
    last_beat_valid = 0;
    NGAudioSetVolume(master_volume);
}

void NGSfxPlay(u8 sfx_index) {
    audio_send_2(CMD_SFX_CENTER, sfx_index);
}

void NGSfxPlayPan(u8 sfx_index, NGPan pan) {
    u8 op;
    switch (pan) {
        case NG_PAN_LEFT:
            op = CMD_SFX_LEFT;
            break;
        case NG_PAN_RIGHT:
            op = CMD_SFX_RIGHT;
            break;
        default:
            op = CMD_SFX_CENTER;
            break;
    }
    audio_send_2(op, sfx_index);
}

void NGSfxStopChannel(u8 channel) {
    if (channel >= NG_AUDIO_MAX_CHANNELS)
        return;
    audio_send_byte((u8)(CMD_SFX_STOP_CH + channel));
}

void NGSfxStopAll(void) {
    audio_send_byte(CMD_SFX_STOP_ALL);
}

void NGSfxSetChannelVolume(u8 channel, u8 volume) {
    if (channel >= NG_AUDIO_MAX_CHANNELS)
        return;
    if (volume > 31)
        volume = 31;
    audio_send_3(CMD_SFX_CH_VOL, channel, volume);
}

void NGSongPlay(u8 song_index) {
    if (song_index >= NG_AUDIO_MAX_SONGS)
        return;
    current_music_index = 0xFF;
    current_song_index = song_index;
    music_paused = 0;
    last_beat_num = 0;
    last_beat_valid = 0;
    audio_send_2(CMD_SONG_PLAY, song_index);
}

void NGSongStop(void) {
    audio_send_byte(CMD_SONG_STOP);
    current_song_index = 0xFF;
    if (current_music_index == 0xFF) {
        music_paused = 0;
    }
}

void NGMusicPlay(u8 music_index) {
    if (music_index >= NG_AUDIO_MAX_MUSIC)
        return;
    current_music_index = music_index;
    current_song_index = 0xFF;
    music_paused = 0;
    audio_send_2(CMD_MUSIC_LOOP, music_index);
}

void NGMusicPlayOneShot(u8 music_index) {
    if (music_index >= NG_AUDIO_MAX_MUSIC)
        return;
    current_music_index = music_index;
    current_song_index = 0xFF;
    music_paused = 0;
    audio_send_2(CMD_MUSIC_ONCE, music_index);
}

void NGMusicSetPitch(u16 delta_n) {
    audio_send_3(CMD_MUSIC_PITCH, (u8)(delta_n & 0xFFu), (u8)(delta_n >> 8));
}

void NGMusicStop(void) {
    audio_send_byte(CMD_MUSIC_STOP);
    current_music_index = 0xFF;
    current_song_index = 0xFF;
    music_paused = 0;
}

void NGMusicPause(void) {
    if ((current_music_index != 0xFF || current_song_index != 0xFF) && !music_paused) {
        audio_send_byte(CMD_MUSIC_PAUSE);
        music_paused = 1;
    }
}

void NGMusicResume(void) {
    if (music_paused) {
        audio_send_byte(CMD_MUSIC_RESUME);
        music_paused = 0;
    }
}

void NGMusicFadeOut(u8 frames) {
    if (frames == 0)
        frames = 1;
    audio_send_2(CMD_MUSIC_FOUT, frames);
}

void NGMusicFadeIn(u8 frames) {
    if (frames == 0)
        frames = 1;
    audio_send_2(CMD_MUSIC_FIN, frames);
}

u8 NGMusicIsPlaying(void) {
    return ((current_music_index != 0xFF || current_song_index != 0xFF) && !music_paused) ? 1 : 0;
}

u8 NGMusicIsPaused(void) {
    return music_paused;
}

void NGAudioSetVolume(u8 volume) {
    if (volume > 15)
        volume = 15;
    master_volume = volume;
    audio_send_byte((u8)(CMD_VOLUME_BASE + volume));
}

void NGMusicSetVolume(u8 volume) {
    music_volume = volume;
    audio_send_2(CMD_MUSIC_VOL, volume);
}

void NGAudioStopAll(void) {
    audio_send_byte(CMD_STOP_ALL);
    current_music_index = 0xFF;
    current_song_index = 0xFF;
    music_paused = 0;
}

u8 NGAudioGetCurrentMusic(void) {
    return current_music_index;
}

u8 NGAudioGetVolume(void) {
    return master_volume;
}

u8 NGAudioPollBeat(NGAudioBeat *out) {
    /* Pick command parity whose tag (bit 6, with bit 7=0) differs from current port state */
    u8 prev = NG_REG_SOUND;
    u8 use_odd = ((prev & 0xC0u) == 0x00u) ? 1u : 0u;
    u8 cmd = use_odd ? CMD_GET_BEAT_1 : CMD_GET_BEAT_0;
    u8 expected_tag = use_odd ? 0x40u : 0x00u;

    NG_REG_SOUND = cmd;

    u16 timeout = 0x4000u;
    u8 reply = 0xFFu;
    do {
        u8 r = NG_REG_SOUND;
        if ((r & 0xC0u) == expected_tag) {
            reply = r;
            break;
        }
        timeout--;
    } while (timeout > 0);

    if (reply == 0xFFu) {
        if (out) {
            out->beat = last_beat_num;
            out->beat_edge = 0;
            out->bar_edge = 0;
            out->fm_hit = 0;
            out->drum_hit = 0;
            out->ssg_hit = 0;
        }
        return 0;
    }

    u8 beat = (u8)((reply >> 3) & 0x07u);
    u8 beat_edge = (last_beat_valid && beat != last_beat_num) ? 1u : 0u;
    u8 bar_edge = (beat_edge && ((beat & 0x03u) == 0u)) ? 1u : 0u;
    last_beat_num = beat;
    last_beat_valid = 1u;

    if (out) {
        out->beat = beat;
        out->beat_edge = beat_edge;
        out->bar_edge = bar_edge;
        out->fm_hit = (u8)(reply & 0x01u);
        out->drum_hit = (u8)((reply >> 1) & 0x01u);
        out->ssg_hit = (u8)((reply >> 2) & 0x01u);
    }
    return 1;
}

void NGAudioSetFMFilter(u8 amount) {
    if (amount > 63) {
        amount = 63;
    }
    fm_filter_amount = amount;
    audio_send_2(CMD_FM_FILTER, amount);
}

u8 NGAudioGetFMFilter(void) {
    return fm_filter_amount;
}
