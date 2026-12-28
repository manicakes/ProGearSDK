/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file ng_audio.c
 * @brief NeoGeo YM2610 audio system implementation (68k side).
 *
 * Communicates with hal/z80/driver.s over NG_REG_SOUND. The Z80 needs about a
 * scanline to take a byte, so commands go into a queue and are sent whenever
 * there is time: NGAudioUpdate() is called while NGWaitVBlank() waits.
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
#define CMD_GET_STATUS_0 0x36
#define CMD_GET_STATUS_1 0x37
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
#define SFX_ALWAYS      0x10 /* Beside pan and priority */

static u8 current_music_index = 0xFF;
static u8 current_song_index = 0xFF;
static u8 music_paused = 0;
static u8 master_volume = 15;
static u8 music_volume = 255;
static u8 fm_filter_amount = 0;
static u8 last_beat_num = 0;
static u8 last_beat_valid = 0;

/* Reply bits of CMD_GET_STATUS */
#define STATUS_MUSIC 0x01 /* Streamed music plays */
#define STATUS_SONG  0x02 /* Sequenced song plays */
#define STATUS_SFX   0x04 /* A sound effect plays */
#define STATUS_BUSY  0x08 /* Commands are waiting to be done */

/* Replies to a byte: 0x80|n taken, 0xC0|n not taken, with another n every time */
#define REPLY_TO_BYTE 0x80
#define REPLY_FULL    0x40

/* Without a reply for this many frames, send the byte again, or give up */
#define RESEND_FRAMES 2
#define DEAD_FRAMES   12

#define QUEUE_SIZE 64 /* Power of 2 */
static u8 queue[QUEUE_SIZE];
static u8 queue_head = 0; /* Next free place */
static u8 queue_tail = 0; /* Next byte to send */
static u8 in_flight = 0;  /* That byte has been sent */
static u8 old_reply = 0;  /* What the port showed before that */
static u32 sent_frame = 0;
static u32 progress_frame = 0;

volatile u8 ng_audio_pending = 0;

/* Ducking */
static u8 duck_volume = 255;
static u8 duck_frames = 0;
static u32 duck_frame = 0;

static u8 status = 0;
static u32 status_frame = 0;

static void drop_queue(void) {
    queue_head = 0;
    queue_tail = 0;
    in_flight = 0;
    ng_audio_pending = 0;
}

static void send_queue(void) {
    for (;;) {
        if (in_flight) {
            u8 reply = NG_REG_SOUND;
            u32 frame = NGGetFrameCount();
            if (!(reply & REPLY_TO_BYTE) || reply == old_reply) {
                if (frame - progress_frame > DEAD_FRAMES) {
                    drop_queue(); /* No sound driver. The game goes on without. */
                } else if (frame - sent_frame > RESEND_FRAMES) {
                    in_flight = 0;
                }
                return;
            }
            in_flight = 0;
            if (reply & REPLY_FULL) {
                return; /* Again next time */
            }
            queue_tail++;
            progress_frame = frame;
        }
        if (queue_tail == queue_head) {
            ng_audio_pending = 0;
            return;
        }
        old_reply = NG_REG_SOUND;
        NG_REG_SOUND = queue[queue_tail & (QUEUE_SIZE - 1)];
        sent_frame = NGGetFrameCount();
        in_flight = 1;
    }
}

/* Send until this many bytes are left. The count ends it if interrupts are off. */
static void drain_queue(u8 left) {
    for (u32 tries = 200000; ng_audio_pending && (u8)(queue_head - queue_tail) > left; tries--) {
        if (tries == 0) {
            drop_queue();
        }
        send_queue();
    }
}

static void flush_queue(void) {
    drain_queue(0);
}

static void make_room(u8 bytes) {
    if (!ng_audio_pending) {
        progress_frame = NGGetFrameCount();
        ng_audio_pending = 1;
    }
    drain_queue((u8)(QUEUE_SIZE - bytes));
    ng_audio_pending = 1;
}

static inline void add_byte(u8 byte) {
    queue[queue_head & (QUEUE_SIZE - 1)] = byte;
    queue_head++;
}

static void audio_send_byte(u8 byte) {
    make_room(1);
    add_byte(byte);
    send_queue();
}

static void audio_send_2(u8 opcode, u8 arg1) {
    make_room(2);
    add_byte(opcode);
    add_byte(arg1);
    send_queue();
}

static void audio_send_3(u8 opcode, u8 arg1, u8 arg2) {
    make_room(3);
    add_byte(opcode);
    add_byte(arg1);
    add_byte(arg2);
    send_queue();
}

/* Wait until the port shows this value, for a second at most */
static void wait_for_reply(u8 value) {
    u32 start = NGGetFrameCount();
    while (NG_REG_SOUND != value && NGGetFrameCount() - start < 60) {
        NGWatchdogKick();
    }
}

void NGAudioSendCommand(u8 cmd) {
    if (cmd == CMD_RESET) {
        /* The driver replies 0 when it is ready. Make sure that the port shows
         * something else before. */
        drop_queue();
        audio_send_byte(CMD_NOP);
        flush_queue();
        NG_REG_SOUND = CMD_RESET;
        wait_for_reply(0x00);
        return;
    }
    if (cmd == CMD_SLOT_SWITCH) {
        drop_queue();
        NG_REG_SOUND = CMD_SLOT_SWITCH;
        wait_for_reply(0x01);
        return;
    }
    if (cmd == CMD_EYECATCHER) {
        flush_queue();
        NG_REG_SOUND = CMD_EYECATCHER;
        return;
    }
    audio_send_byte(cmd);
    flush_queue();
}

void NGAudioSendCommandAsync(u8 cmd) {
    audio_send_byte(cmd);
}

/* Ask the driver something. Returns 0xFF if it does not answer. */
static u8 ask(u8 question) {
    flush_queue();

    /* Ask in the way that gives another reply than the last one */
    u8 old = NG_REG_SOUND;
    u8 tag = ((old & 0xC0u) == 0x00u) ? 0x40u : 0x00u;
    NG_REG_SOUND = (u8)(question + (tag >> 6));

    for (u16 tries = 0x400; tries > 0; tries--) {
        u8 reply = NG_REG_SOUND;
        if ((reply & 0xC0u) == tag) {
            return (u8)(reply & 0x3Fu);
        }
    }
    return 0xFF;
}

static void send_music_volume(void) {
    u8 volume = music_volume;
    if (duck_frames && duck_volume < volume)
        volume = duck_volume;
    audio_send_2(CMD_MUSIC_VOL, volume);
}

void NGAudioUpdate(void) {
    if (ng_audio_pending)
        send_queue();
}

void NGAudioFrame(void) {
    if (duck_frames) {
        u32 passed = NGGetFrameCount() - duck_frame;
        if (passed >= duck_frames) {
            duck_frames = 0;
            send_music_volume();
        }
    }
    NGAudioUpdate();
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
    duck_frames = 0;
    status = 0;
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

void NGSfxPlayPriority(u8 sfx_index, NGPan pan, u8 priority) {
    if (priority > NG_SFX_PRIORITY_MAX)
        priority = NG_SFX_PRIORITY_MAX;
    audio_send_3(CMD_SFX_PAN_EX, sfx_index, (u8)((u8)pan | priority));
}

/* For ng_arcade.c: also at volume 0 */
void ng_sfx_play_always(u8 sfx_index) {
    audio_send_3(CMD_SFX_PAN_EX, sfx_index, (u8)(NG_PAN_CENTER | SFX_ALWAYS | NG_SFX_PRIORITY_MAX));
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

/* What the driver is doing, asked once per frame at most */
static u8 get_status(void) {
    u32 frame = NGGetFrameCount();
    if (frame != status_frame || (status & STATUS_BUSY) || ng_audio_pending) {
        u8 reply = ask(CMD_GET_STATUS_0);
        if (reply == 0xFF)
            return 0;
        status = reply;
        status_frame = frame;
    }
    return status;
}

u8 NGMusicIsPlaying(void) {
    if ((current_music_index == 0xFF && current_song_index == 0xFF) || music_paused)
        return 0;

    u8 now = get_status();
    if (now & (STATUS_MUSIC | STATUS_SONG | STATUS_BUSY))
        return 1;

    /* It has come to its end, or has been faded out */
    current_music_index = 0xFF;
    current_song_index = 0xFF;
    return 0;
}

u8 NGSfxIsPlaying(void) {
    return (get_status() & (STATUS_SFX | STATUS_BUSY)) ? 1 : 0;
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
    send_music_volume();
}

void NGMusicDuck(u8 volume, u8 frames) {
    duck_volume = volume;
    duck_frames = frames;
    duck_frame = NGGetFrameCount();
    send_music_volume();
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
    u8 reply = ask(CMD_GET_BEAT_0);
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
