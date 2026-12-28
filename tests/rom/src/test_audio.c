/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/* Sound driver: commands, channels, and what the YM2610 is told. */

#include "rt.h"

#define PORT_A 0
#define PORT_B 1
#define STARTS 2

#define ADPCM_B_CONTROL 0x10
#define ADPCM_B_VOLUME  0x1B

static u16 starts(void) {
    u16 sum = 0;
    for (u8 c = 0; c < 6; c++) {
        u16 n = rt_ym(STARTS, c);
        if (n != 0xFFFF)
            sum = (u16)(sum + n);
    }
    return sum;
}

/* Channel that plays this sound's sample, as seen from its start address */
static u8 pan_of(u8 channel) {
    return (u8)(rt_ym(PORT_B, (u8)(8 + channel)) & 0xC0);
}

static u8 starts_on(u8 channel) {
    u16 n = rt_ym(STARTS, channel);
    return n == 0xFFFF ? 0 : (u8)n;
}

static void quiet(void) {
    NGAudioStopAll();
    rt_frames(2);
}

static void test_queue(void) {
    rt_case("commands do not hold up the game");
    rt_frames(2);
    u16 before = starts();
    RT_TIME("play a sound", 1500, NGSfxPlay(NGSFX_KICK));
    rt_frames(2);
    RT_CHECK_EQ(starts(), before + 1);
    RT_CHECK_EQ(ng_audio_pending, 0);

    rt_case("many commands at once all arrive");
    for (u8 i = 0; i < 100; i++) {
        NGMusicSetVolume(i);
        NGSfxSetChannelVolume((u8)(i % 6), (u8)(i & 31));
    }
    rt_frames(4);
    RT_CHECK_EQ(rt_ym(PORT_B, 8 + 3) & 31, 99 & 31);
    RT_CHECK_EQ(rt_ym(PORT_B, 8 + 2) & 31, 98 & 31);
    before = starts();
    NGSfxPlay(NGSFX_KICK);
    rt_frames(2);
    RT_CHECK_EQ(starts(), before + 1);
    for (u8 c = 0; c < 6; c++)
        NGSfxSetChannelVolume(c, 31);
    NGMusicSetVolume(255);
    quiet();
}

static void test_channels(void) {
    rt_case("silent channels are taken first");
    for (u8 i = 0; i < 6; i++)
        NGSfxPlay(NGSFX_HIT);
    rt_frames(2);
    RT_CHECK_EQ(NGSfxIsPlaying(), 1);
    NGSfxStopChannel(4);
    u8 before = starts_on(4);
    NGSfxPlay(NGSFX_HIT);
    rt_frames(2);
    RT_CHECK_EQ(starts_on(4), before + 1);

    rt_case("samples that have ended make room");
    rt_frames(30); /* The sound takes 19 */
    RT_CHECK_EQ(NGSfxIsPlaying(), 0);
    NGSfxPlayPan(NGSFX_HIT, NG_PAN_LEFT);
    NGSfxPlayPan(NGSFX_HIT, NG_PAN_RIGHT);
    rt_frames(2);
    RT_CHECK_EQ(pan_of(5), 0x80); /* From the last one on */
    RT_CHECK_EQ(pan_of(4), 0x40);
    quiet();

    rt_case("important sounds are kept");
    NGSfxPlayPriority(NGSFX_HIT, NG_PAN_LEFT, NG_SFX_PRIORITY_HIGH);
    for (u8 i = 0; i < 5; i++)
        NGSfxPlay(NGSFX_HIT);
    rt_frames(1);
    for (u8 i = 0; i < 7; i++) /* Goes round over the five others */
        NGSfxPlay(NGSFX_HIT);
    rt_frames(2);
    RT_CHECK_EQ(pan_of(5), 0x80);

    before = (u8)starts();
    NGSfxPlayPriority(NGSFX_KICK, NG_PAN_CENTER, NG_SFX_PRIORITY_LOW);
    rt_frames(2);
    RT_CHECK_EQ((u8)starts(), before); /* Not important enough */

    u8 on_two = starts_on(2);
    NGSfxPlay(NGSFX_HIT); /* 4 and 3 were restarted last, so 2 is the oldest */
    rt_frames(2);
    RT_CHECK_EQ(starts_on(2), on_two + 1);
    quiet();
}

static u16 frames_until_silent(u16 max) {
    u16 n = 0;
    while (NGMusicIsPlaying() && n < max) {
        rt_frames(1);
        n++;
    }
    return n;
}

static void test_music(void) {
    rt_case("the end of music is noticed");
    RT_CHECK_EQ(NGMusicIsPlaying(), 0);
    NGMusicPlayOneShot(NGMUSIC_JINGLE);
    RT_CHECK_EQ(NGMusicIsPlaying(), 1); /* Even before the driver has begun */
    u16 frames = frames_until_silent(200);
    RT_CHECK(frames >= 15 && frames <= 25);
    RT_CHECK_EQ(NGAudioGetCurrentMusic(), 0xFF);

    NGMusicPlay(NGMUSIC_JINGLE); /* Loops */
    rt_frames(60);
    RT_CHECK_EQ(NGMusicIsPlaying(), 1);
    NGMusicPause();
    RT_CHECK_EQ(NGMusicIsPlaying(), 0);
    NGMusicResume();
    RT_CHECK_EQ(NGMusicIsPlaying(), 1);

    rt_case("a fade-out ends the music");
    NGMusicFadeOut(30);
    frames = frames_until_silent(200);
    RT_CHECK(frames >= 28 && frames <= 34);

    rt_case("the drums of a song that starts leave sounds alone");
    NGSfxPlay(NGSFX_HIT);
    rt_frames(2);
    u8 sound = starts_on(5);
    u16 all = starts();
    NGSongPlay(0);
    rt_frames(15); /* The sound takes 19 */
    RT_CHECK(starts() > all);
    RT_CHECK_EQ(starts_on(5), sound);
    quiet();

    rt_case("songs");
    NGSongPlay(0);
    rt_frames(40);
    RT_CHECK_EQ(NGMusicIsPlaying(), 1);
    u8 beats = 0;
    u8 drums = 0;
    for (u8 i = 0; i < 100; i++) {
        NGAudioBeat beat;
        RT_CHECK_EQ(NGAudioPollBeat(&beat), 1);
        beats = (u8)(beats + beat.beat_edge);
        drums |= beat.drum_hit;
        NGSfxPlay(NGSFX_HIHAT_CLOSED); /* Mixed with other commands */
        rt_frames(1);
    }
    RT_CHECK_EQ(beats, 4); /* 148 per minute: 4.1 in 100 frames */
    RT_CHECK_EQ(drums, 1);
    NGSongPlay(1);
    rt_frames(2);
    RT_CHECK_EQ(NGMusicIsPlaying(), 1);
    NGSongPlay(2); /* There is no such song */
    rt_frames(2);
    RT_CHECK_EQ(NGMusicIsPlaying(), 0);
    NGSongPlay(0);
    NGSongStop();
    RT_CHECK_EQ(frames_until_silent(200) < 5, 1);
}

static void test_duck(void) {
    rt_case("ducking");
    NGMusicSetVolume(200);
    NGMusicPlay(NGMUSIC_JINGLE);
    rt_frames(2);
    RT_CHECK_EQ(rt_ym(PORT_A, ADPCM_B_VOLUME), 200);
    NGMusicDuck(80, 20);
    rt_frames(3);
    RT_CHECK_EQ(rt_ym(PORT_A, ADPCM_B_VOLUME), 80);
    NGMusicSetVolume(180); /* Holds after the duck */
    rt_frames(14);
    RT_CHECK_EQ(rt_ym(PORT_A, ADPCM_B_VOLUME), 80);
    rt_frames(8);
    RT_CHECK_EQ(rt_ym(PORT_A, ADPCM_B_VOLUME), 180);
    NGMusicSetVolume(255);
    quiet();
    RT_CHECK_EQ(NGMusicIsPlaying(), 0);
}

static void test_silence(void) {
    rt_case("at volume 0 no sample starts, but songs go on");
    NGAudioSetVolume(0);
    rt_frames(2);
    u16 before = starts();
    NGSfxPlay(NGSFX_HIT);
    NGSongPlay(0);
    u8 drums = 0;
    for (u8 i = 0; i < 60; i++) {
        NGAudioBeat beat;
        NGAudioPollBeat(&beat);
        drums |= beat.drum_hit;
        rt_frames(1);
    }
    RT_CHECK_EQ(starts(), before);
    RT_CHECK_EQ(drums, 1);
    RT_CHECK_EQ(rt_ym(PORT_B, 1), 0);
    NGAudioSetVolume(15);
    rt_frames(40);
    RT_CHECK(starts() > before);
    quiet();
}

static void test_reset(void) {
    rt_case("reset at any time");
    for (u8 i = 0; i < 8; i++) {
        NGSfxPlay(NGSFX_HIT);
        NGMusicPlay(NGMUSIC_JINGLE);
        NGAudioInit();
        u16 before = starts();
        NGSfxPlay(NGSFX_KICK);
        rt_frames(2);
        RT_CHECK_EQ(starts(), before + 1);
        RT_CHECK_EQ(NGMusicIsPlaying(), 0);
    }
}

int main(void) {
    NGEngineInit();
    test_queue();
    test_channels();
    test_music();
    test_duck();
    test_silence();
    test_reset();
    rt_done();
}
