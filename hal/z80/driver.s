;;;
;;; This file is part of ProGearSDK.
;;; Copyright (c) 2024-2025 ProGearSDK contributors
;;; SPDX-License-Identifier: MIT
;;;

;;;
;;; NeoGeo ProGearSDK YM2610 Audio Driver (Z80)
;;;
;;; Full YM2610 sound engine:
;;; - 6-channel ADPCM-A SFX with auto-channel allocation & drum reservation
;;; - 1-channel ADPCM-B music (looping or one-shot) with live pitch & volume
;;; - 4-channel FM + 3-channel SSG + ADPCM-A drum sequenced song engine
;;; - Hardware Timer A (60Hz) smooth music fade-out & fade-in across all engines
;;; - NMI ring buffer (zero YM2610 I/O inside NMI)
;;; - A reply for every byte: 0x80|n taken, 0xC0|n buffer full, send it again.
;;;   n changes every time, so the 68k can tell a new reply from an old one
;;;
;;; Memory Map (M1 ROM):
;;;   0x0000 - 0x00FF  Vectors, NMI handler, driver signature
;;;   0x0100 - 0x0CFF  Core driver, command parser, ADPCM-A/B, SSG, fade, FM boot
;;;   0x0D00 - 0x0FFF  FM eyecatcher boot jingle data
;;;   0x1000 - 0x17FF  Sequenced song engine (FM + SSG + Drums) & note tables
;;;   0x1800 - 0x1BFF  sfx_table   (256 entries x 4 bytes = 1024 bytes)
;;;   0x1C00 - 0x1EFF  music_table (128 entries x 6 bytes =  768 bytes)
;;;   0x2000 - 0xFFFF  SONG_BASE   (compiled sequenced songs via ngsong.py)
;;;
;;; Mandatory BIOS Commands (SNK spec):
;;; - $01: Slot switch - mute, enable NMI, reply $01, wait in RAM (0xFFF0)
;;; - $02: Eyecatcher  - trigger FM boot jingle in main loop (no reply)
;;; - $03: Soft reset  - reinitialize driver within 100ms (replies $00 on ready)
;;;

    .module driver
    .area   CODE (ABS)

;;; === Constants ===

    ;; Z80 Stack (kept strictly below SLOT_WAIT_RAM at 0xFFF0)
    .equ    STACK_TOP,          0xFFEC
    .equ    SLOT_WAIT_RAM,      0xFFF0

    ;; Z80 Ports
    .equ    PORT_FROM_68K,      0x00    ; Read command from 68k
    .equ    PORT_YM2610_A_ADDR, 0x04    ; YM2610 Port A address / status 0
    .equ    PORT_YM2610_A_VAL,  0x05    ; YM2610 Port A data
    .equ    PORT_YM2610_B_ADDR, 0x06    ; YM2610 Port B address / ADPCM end flags
    .equ    PORT_YM2610_B_VAL,  0x07    ; YM2610 Port B data
    .equ    PORT_ENABLE_NMI,    0x08    ; Enable NMI from 68k
    .equ    PORT_BANK_F000,     0x08    ; Reads select the ROM bank in the high byte
    .equ    PORT_BANK_E000,     0x09
    .equ    PORT_BANK_C000,     0x0A
    .equ    PORT_BANK_8000,     0x0B
    .equ    PORT_TO_68K,        0x0C    ; Write reply to 68k
    .equ    PORT_DISABLE_NMI,   0x18    ; Disable NMI from 68k

    ;; YM2610 SSG Registers (Port A: 0x04/0x05)
    .equ    REG_SSG_A_FINE,     0x00    ; Ch A tone fine (8-bit)
    .equ    REG_SSG_A_COARSE,   0x01    ; Ch A tone coarse (4-bit)
    .equ    REG_SSG_B_FINE,     0x02    ; Ch B tone fine
    .equ    REG_SSG_B_COARSE,   0x03    ; Ch B tone coarse
    .equ    REG_SSG_C_FINE,     0x04    ; Ch C tone fine
    .equ    REG_SSG_C_COARSE,   0x05    ; Ch C tone coarse
    .equ    REG_SSG_NOISE,      0x06    ; Noise period (5-bit, 0-31)
    .equ    REG_SSG_MIXER,      0x07    ; Active-low enable (bits 0-2 tone, 3-5 noise)
    .equ    REG_SSG_A_VOL,      0x08    ; Ch A volume (0-15, bit 4 = env)
    .equ    REG_SSG_B_VOL,      0x09    ; Ch B volume
    .equ    REG_SSG_C_VOL,      0x0A    ; Ch C volume
    .equ    REG_SSG_ENV_FINE,   0x0B    ; Envelope period fine
    .equ    REG_SSG_ENV_COARSE, 0x0C    ; Envelope period coarse
    .equ    REG_SSG_ENV_SHAPE,  0x0D    ; Envelope shape

    ;; YM2610 ADPCM-A Registers (Port B: 0x06/0x07)
    .equ    REG_ADPCM_A_CTRL,       0x00    ; Start/Stop control
    .equ    REG_ADPCM_A_MASTER_VOL, 0x01    ; Master volume (0-3F)
    .equ    REG_ADPCM_A1_PAN_VOL,   0x08    ; Ch1 pan + volume
    .equ    REG_ADPCM_A1_START_L,   0x10    ; Ch1 start addr LSB
    .equ    REG_ADPCM_A1_START_H,   0x18    ; Ch1 start addr MSB
    .equ    REG_ADPCM_A1_STOP_L,    0x20    ; Ch1 stop addr LSB
    .equ    REG_ADPCM_A1_STOP_H,    0x28    ; Ch1 stop addr MSB

    ;; YM2610 ADPCM-B Registers (Port A: 0x04/0x05)
    .equ    REG_ADPCM_B_CTRL,       0x10    ; Start/Stop/Repeat
    .equ    REG_ADPCM_B_PAN,        0x11    ; L/R output
    .equ    REG_ADPCM_B_START_L,    0x12    ; Start addr LSB
    .equ    REG_ADPCM_B_START_H,    0x13    ; Start addr MSB
    .equ    REG_ADPCM_B_STOP_L,     0x14    ; Stop addr LSB
    .equ    REG_ADPCM_B_STOP_H,     0x15    ; Stop addr MSB
    .equ    REG_ADPCM_B_DELTA_L,    0x19    ; Delta-N LSB
    .equ    REG_ADPCM_B_DELTA_H,    0x1A    ; Delta-N MSB
    .equ    REG_ADPCM_B_VOL,        0x1B    ; Volume (0-FF)
    .equ    REG_ADPCM_FLAG,         0x1C    ; Playback finished flags

    ;; Timer Registers (Port A)
    ;; Timer A: T = 18us * (1024 - N). N = 98 -> 16.668ms (~60Hz fade tick)
    .equ    REG_TIMER_A_HI,         0x24    ; Timer A bits 9..2
    .equ    REG_TIMER_A_LO,         0x25    ; Timer A bits 1..0
    .equ    REG_TIMER_B_LOAD,       0x26    ; Timer B load value (288us * (256-N))
    .equ    REG_TIMER_FLAGS,        0x27    ; Timer control (A: 0x05/0x10, B: 0x0A/0x20)
    .equ    TIMER_A_60HZ_HI,        0x18    ; 98 >> 2 = 24
    .equ    TIMER_A_60HZ_LO,        0x02    ; 98 & 3  = 2

    ;; FM Registers
    .equ    REG_FM_LFO,             0x22    ; LFO enable/rate (Port A)
    .equ    REG_FM_KEYON,           0x28    ; Key on/off (Port A, all channels)
    .equ    REG_FM_FNUM_LO,         0xA0    ; F-number LSB (+channel offset)
    .equ    REG_FM_FNUM_HI,         0xA4    ; Block + F-number MSB (write first!)
    .equ    REG_FM_FB_ALGO,         0xB0    ; Feedback/algorithm
    .equ    REG_FM_LR_AMS_PMS,      0xB4    ; Stereo output + LFO sensitivity

    ;; Boot jingle tempo: (256 - 64) * 288us = 55.30ms (1/32 note @ ~136 BPM)
    .equ    TIMER_B_32ND,           64

    ;; Ring buffer size (power of 2)
    .equ    CMD_BUF_SIZE,           32
    .equ    CMD_BUF_MASK,           0x1F

;;; === Entry Point (0x0000) ===
    .org    0x0000
_start:
    di
    jp      init_driver

;;; === RST handlers (unused) ===
    .org    0x0008
    ret
    .org    0x0010
    ret
    .org    0x0018
    ret
    .org    0x0020
    ret
    .org    0x0028
    ret
    .org    0x0030
    ret

;;; === INT handler (0x0038) ===
    .org    0x0038
int_handler:
    reti

;;; === NMI handler (0x0066) - 68k command enqueue ===
    .org    0x0066
nmi_handler:
    jp      nmi_body

;;; === Driver ID (0x00C0) ===
    .org    0x00C0
    .ascii  "PROGEARSDK"

;;; === Main Code (0x0100) ===
    .org    0x0100

;;; NMI handler body: performs ZERO YM2610 I/O, so main_loop owns the YM2610.
;;; The 68k only sends the next byte after the reply to this one.
nmi_body:
    push    af
    push    bc
    push    de
    push    hl

    ;; Read byte from 68k
    in      a, (PORT_FROM_68K)
    ld      c, a

    ;; Argument bytes of a multi-byte command have their place in the buffer
    ld      a, (nmi_expect_args)
    or      a
    jr      z, _nmi_opcode
    dec     a
    ld      (nmi_expect_args), a
    jr      _nmi_enqueue

_nmi_opcode:
    ld      a, c
    cp      #0x04
    jr      nc, _nmi_game_cmd
    cp      #0x01
    jp      z, cmd_slot_switch
    cp      #0x02
    jp      z, cmd_eyecatcher
    cp      #0x03
    jp      z, cmd_reset

_nmi_game_cmd:
    ;; 0x34..0x37: questions that are answered at once
    and     #0xFC
    cp      #0x34
    jr      z, _nmi_question

    ;; Arguments: 0x40..0x5F have one, 0x60..0x6F two
    ld      b, #0
    ld      a, c
    cp      #0x40
    jr      c, _nmi_have_args
    cp      #0x70
    jr      nc, _nmi_have_args
    inc     b
    cp      #0x60
    jr      c, _nmi_have_args
    inc     b
_nmi_have_args:
    ;; Take the command only if all of it fits
    ld      a, (cmd_tail)
    ld      hl, #cmd_head
    sub     a, (hl)
    add     a, #CMD_BUF_SIZE    ; Free bytes
    ld      d, a
    ld      a, b
    cp      d
    ld      b, #0xC0
    jr      nc, _nmi_reply
    ld      (nmi_expect_args), a

_nmi_enqueue:
    ld      a, (cmd_head)
    ld      b, a
    and     #CMD_BUF_MASK
    ld      e, a
    ld      d, #0
    ld      hl, #cmd_buf
    add     hl, de
    ld      (hl), c
    ld      a, b
    inc     a
    ld      (cmd_head), a
    ld      b, #0x80

_nmi_reply:
    ld      a, (ack_seq)
    inc     a
    and     #0x3F
    ld      (ack_seq), a
    or      b
_nmi_send:
    out     (PORT_TO_68K), a
nmi_exit:
    pop     hl
    pop     de
    pop     bc
    pop     af
    retn

;;; Questions come in pairs, and the reply has bit 7 = 0 and the parity in bit 6,
;;; so that every reply differs from the one before.
_nmi_question:
    ld      a, c
    rrca
    rrca
    and     #0x40
    ld      b, a
    bit     1, c
    jr      nz, _nmi_status

    ;; 0x34 / 0x35: (seq_beat_num & 7) << 3 | (seq_hit_flags & 7)
    ld      a, (seq_beat_num)
    and     #0x07
    rlca
    rlca
    rlca
    or      b
    ld      b, a
    ld      hl, #seq_hit_flags
    ld      a, (hl)
    and     #0x07
    ld      (hl), #0
    or      b
    jr      _nmi_send

    ;; 0x36 / 0x37: bit 0 streamed music, 1 song, 2 SFX, 3 commands not done yet
_nmi_status:
    ld      a, (current_music)
    or      a
    jr      z, _nst_no_music
    set     0, b
_nst_no_music:
    ld      a, (seq_active)
    or      a
    jr      z, _nst_no_song
    set     1, b
_nst_no_song:
    ld      a, (adpcm_a_busy)
    or      a
    jr      z, _nst_no_sfx
    set     2, b
_nst_no_sfx:
    ld      a, (cmd_tail)
    ld      hl, #cmd_head
    cp      (hl)
    ld      a, b
    jr      z, _nmi_send
    or      #0x08
    jr      _nmi_send

;;; Command 0x02: Play eyecatcher jingle (no reply, zero YM I/O in NMI)
cmd_eyecatcher:
    ld      a, #1
    ld      (fm_request), a
    jr      nmi_exit

;;; Initialize the sound driver
init_driver:
    out     (PORT_DISABLE_NMI), a   ; No commands until there is a stack and a state
    ld      sp, #STACK_TOP
    im      1

    ;; Show the first 64 KB of the ROM without gaps
    ld      bc, #0x0200 + PORT_BANK_8000
    in      a, (c)
    ld      bc, #0x0600 + PORT_BANK_C000
    in      a, (c)
    ld      bc, #0x0E00 + PORT_BANK_E000
    in      a, (c)
    ld      bc, #0x1E00 + PORT_BANK_F000
    in      a, (c)

    ;; Clear driver state first
    xor     a
    ld      (cmd_head), a
    ld      (cmd_tail), a
    ld      (cmd_state), a
    ld      (nmi_expect_args), a
    ld      (ack_seq), a
    ld      (adpcm_a_busy), a
    ld      (seq_drum_mask), a
    ld      (current_music), a
    ld      (music_loop), a
    ld      (music_paused), a
    ld      (sfx_age), a
    ld      (fm_active), a
    ld      (fm_request), a
    ld      (seq_active), a
    ld      (seq_paused), a
    ld      (seq_ntracks), a
    ld      (seq_atten), a
    ld      (seq_fm_filter), a
    ld      (seq_beat_tick), a
    ld      (seq_beat_num), a
    ld      (seq_hit_flags), a
    ld      (fade_active), a
    ld      (timer_ctrl), a

    ld      a, #15
    ld      (master_vol_15), a
    ld      (seq_ssg_scale), a
    ld      a, #0x3F
    ld      (master_volume), a
    ld      (ssg_mixer), a
    ld      a, #0xFF
    ld      (music_vol), a
    ld      (fade_vol), a
    ld      (eff_music_vol), a

    ;; Initialize per-channel ADPCM-A pan (center) and volume (31)
    ld      ix, #sfx_channels
    ld      de, #SFX_SIZE
    ld      b, #6
_init_channel_loop:
    ld      SFX_PAN (ix), #0xC0
    ld      SFX_VOL (ix), #31
    add     ix, de
    djnz    _init_channel_loop

    ;; Reset YM2610 hardware
    call    ym2610_reset

    ;; Enable NMI from 68k
    xor     a
    out     (PORT_ENABLE_NMI), a

    ;; Signal ready (0x00)
    xor     a
    out     (PORT_TO_68K), a

main_loop:
    ;; 1. Drain any queued 68k commands (all YM2610 writes happen here!)
    call    drain_commands

    ;; 2. See which samples have ended
    call    check_adpcm_end

    ;; 3. Check 60Hz Timer A fade tick
    ld      a, (fade_active)
    or      a
    call    nz, fade_poll

    ;; 4. Boot eyecatcher jingle (started from BIOS cmd $02)
    ld      a, (fm_request)
    or      a
    call    nz, fm_boot_start
    ld      a, (fm_active)
    or      a
    call    nz, fm_poll

    ;; 5. Sequenced FM + SSG + Drum song tick
    ld      a, (seq_active)
    or      a
    jr      z, _ml_delay
    ld      a, (seq_paused)
    or      a
    call    z, seq_poll

_ml_delay:
    ld      b, #0x18
_delay_loop:
    djnz    _delay_loop
    jr      main_loop

;;; === BIOS Commands ===

;;; Command 0x01: Prepare for slot switch (SNK mandatory)
cmd_slot_switch:
    di
    out     (PORT_DISABLE_NMI), a
    call    ym2610_reset

    ;; Copy wait loop to RAM at 0xFFF0
    ld      hl, #slot_wait_code
    ld      de, #SLOT_WAIT_RAM
    ld      bc, #slot_wait_end - slot_wait_code
    ldir

    ;; Enable NMI before signaling ready
    xor     a
    out     (PORT_ENABLE_NMI), a

    ;; Reply $01 per SNK spec
    ld      a, #0x01
    out     (PORT_TO_68K), a

    jp      SLOT_WAIT_RAM

slot_wait_code:
    jr      slot_wait_code
slot_wait_end:

;;; Command 0x03: Soft reset driver (no reply until init_driver outputs $00)
cmd_reset:
    di
    jp      init_driver

;;; === Command Ring Buffer Drain & Parser (main_loop context) ===

drain_commands:
    ld      a, (cmd_head)
    ld      b, a
    ld      a, (cmd_tail)
    cp      b
    ret     z                   ; Empty

    and     #CMD_BUF_MASK
    ld      e, a
    ld      d, #0
    ld      hl, #cmd_buf
    add     hl, de
    ld      a, (hl)
    call    feed_cmd_byte

    ;; Give the place back when the command is done, not before: the 68k asks
    ;; with 0x36 whether there is still something to do
    ld      hl, #cmd_tail
    inc     (hl)
    jr      drain_commands

;;; State machine for 1-, 2-, and 3-byte commands (A = next byte)
feed_cmd_byte:
    ld      c, a
    ld      a, (cmd_state)
    or      a
    jr      z, _fcb_opcode
    cp      #1
    jr      z, _fcb_2byte_arg1
    cp      #2
    jr      z, _fcb_3byte_arg1

    ;; cmd_state == 3: got arg2 of 3-byte command
    xor     a
    ld      (cmd_state), a
    ld      a, (cmd_op)
    ld      b, a                ; B = opcode
    ld      a, (cmd_arg1)
    ld      d, a                ; D = arg1
    ld      a, c                ; A = arg2
    jp      dispatch_3byte

_fcb_2byte_arg1:
    xor     a
    ld      (cmd_state), a
    ld      a, (cmd_op)
    ld      b, a                ; B = opcode
    ld      a, c                ; A = arg1
    jp      dispatch_2byte

_fcb_3byte_arg1:
    ld      a, c
    ld      (cmd_arg1), a
    ld      a, #3
    ld      (cmd_state), a
    ret

_fcb_opcode:
    ld      a, c
    or      a
    ret     z                   ; 0x00 = NOP

    ;; 0x40..0x5F: 2-byte command
    cp      #0x40
    jr      c, _fcb_1byte
    cp      #0x60
    jr      nc, _fcb_chk3
    ld      (cmd_op), a
    ld      a, #1
    ld      (cmd_state), a
    ret

_fcb_chk3:
    ;; 0x60..0x6F: 3-byte command
    cp      #0x70
    jr      nc, _fcb_1byte
    ld      (cmd_op), a
    ld      a, #2
    ld      (cmd_state), a
    ret

_fcb_1byte:
    ;; 0x30: Stop music (ADPCM-B and sequenced song)
    cp      #0x30
    jr      nz, _c1_31
    call    fade_stop
    call    stop_music
    jp      seq_stop

_c1_31:
    ;; 0x31: Pause music (ADPCM-B or sequenced song)
    cp      #0x31
    jr      nz, _c1_32
    jp      pause_music

_c1_32:
    ;; 0x32: Resume music (ADPCM-B or sequenced song)
    cp      #0x32
    jr      nz, _c1_33
    jp      resume_music

_c1_33:
    ;; 0x33: Stop sequenced song only
    cp      #0x33
    jr      nz, _c1_38
    jp      seq_stop

_c1_38:
    ;; 0x38..0x3D: Stop SFX channel 0..5
    cp      #0x38
    jr      c, _c1_70
    cp      #0x3E
    jr      nc, _c1_3e
    sub     #0x38
    jp      stop_sfx_channel

_c1_3e:
    ;; 0x3E: Stop all non-drum SFX channels (or all if no drums)
    cp      #0x3E
    jr      nz, _c1_70
    jp      stop_all_sfx

_c1_70:
    ;; 0x70: Stop all audio
    cp      #0x70
    jr      nz, _c1_80
    jp      stop_all

_c1_80:
    ;; 0x80..0x8F: Set master volume (0..15)
    cp      #0x80
    ret     c
    cp      #0x90
    ret     nc
    and     #0x0F
    ld      (master_vol_15), a
    sla     a
    sla     a                   ; 0..60 (step 4)
    ld      (master_volume), a
    call    set_master_volume
    jp      apply_effective_music_vol

;;; Dispatch 2-byte command: B = opcode, A = arg1
dispatch_2byte:
    ld      c, a                ; Save arg1 in C
    ld      a, b

    ;; 0x40: Play SFX center pan
    ld      d, c
    ld      e, #0xC0 + SFX_PRIO_NORMAL
    cp      #0x40
    jp      z, play_sfx

    ;; 0x41: Play SFX left pan
    ld      e, #0x80 + SFX_PRIO_NORMAL
    cp      #0x41
    jp      z, play_sfx

    ;; 0x42: Play SFX right pan
    ld      e, #0x40 + SFX_PRIO_NORMAL
    cp      #0x42
    jp      z, play_sfx

    ;; 0x44: Play ADPCM-B music looping
    cp      #0x44
    jr      nz, _c2_45
    call    fade_stop
    ld      a, (music_vol)
    ld      (fade_vol), a
    call    apply_effective_music_vol
    call    seq_stop
    ld      a, #1
    ld      (music_loop), a
    ld      a, c
    jp      play_music

_c2_45:
    ;; 0x45: Play ADPCM-B music one-shot
    cp      #0x45
    jr      nz, _c2_46
    call    fade_stop
    ld      a, (music_vol)
    ld      (fade_vol), a
    call    apply_effective_music_vol
    call    seq_stop
    xor     a
    ld      (music_loop), a
    ld      a, c
    jp      play_music

_c2_46:
    ;; 0x46: Play sequenced song (0..15)
    cp      #0x46
    jr      nz, _c2_48
    call    fade_stop
    ld      a, (music_vol)
    ld      (fade_vol), a
    call    apply_effective_music_vol
    call    stop_music
    ld      a, c
    jp      seq_start

_c2_48:
    ;; 0x48: Set music volume (0..255)
    cp      #0x48
    jr      nz, _c2_49
    call    fade_stop
    ld      a, c
    ld      (music_vol), a
    ld      (fade_vol), a
    jp      apply_effective_music_vol

_c2_49:
    ;; 0x49: Fade music OUT over arg1 frames (1..255)
    cp      #0x49
    jr      nz, _c2_4a
    ld      a, c
    jp      fade_start_out

_c2_4a:
    ;; 0x4A: Fade music IN over arg1 frames (1..255)
    cp      #0x4A
    jr      nz, _c2_4b
    ld      a, c
    jp      fade_start_in

_c2_4b:
    ;; 0x4B: Set live YM2610 FM modulator low-pass filter attenuation (0..63)
    cp      #0x4B
    ret     nz
    ld      a, c
    cp      #64
    jr      c, _c2_4b_ok
    ld      a, #63
_c2_4b_ok:
    ld      (seq_fm_filter), a
    jp      seq_refresh_volumes

;;; Dispatch 3-byte command: B = opcode, D = arg1, A = arg2
dispatch_3byte:
    ld      e, a                ; E = arg2
    ld      a, b

    ;; 0x60: Set ADPCM-A channel D (0..5) volume E (0..31)
    cp      #0x60
    jr      nz, _c3_61
    ld      a, d
    cp      #6
    ret     nc
    ld      c, a
    ld      a, e
    and     #0x1F
    call    sfx_channel
    ld      SFX_VOL (ix), a
    ;; Song drums have a volume of their own
    ld      a, c
    call    chan_bit
    ld      hl, #seq_drum_mask
    and     (hl)
    ret     nz
    ld      a, SFX_PAN (ix)
    or      SFX_VOL (ix)
    ld      e, a
    ld      a, #REG_ADPCM_A1_PAN_VOL
    add     a, c
    ld      b, a
    ld      a, e
    jp      ym_write_b

_c3_61:
    ;; 0x61: Set ADPCM-B delta-N pitch (D = lo, E = hi)
    cp      #0x61
    jr      nz, _c3_62
    ld      b, #REG_ADPCM_B_DELTA_L
    ld      a, d
    call    ym_write_a
    ld      b, #REG_ADPCM_B_DELTA_H
    ld      a, e
    jp      ym_write_a

_c3_62:
    ;; 0x62: Play SFX idx=D (0..255), E as in play_sfx
    cp      #0x62
    ret     nz
    jp      play_sfx

;;; === Hardware Timer Control Helpers (preserves A/B independence) ===

;;; Start Timer A at 60Hz (preserves Timer B state)
timer_a_start:
    push    bc
    ld      b, #REG_TIMER_A_HI
    ld      a, #TIMER_A_60HZ_HI
    call    ym_write_a
    ld      b, #REG_TIMER_A_LO
    ld      a, #TIMER_A_60HZ_LO
    call    ym_write_a
    ld      a, (timer_ctrl)
    or      #0x05               ; Enable A + Load A
    ld      (timer_ctrl), a
    or      #0x10               ; Reset stale A flag
    ld      b, #REG_TIMER_FLAGS
    call    ym_write_a
    pop     bc
    ret

;;; Stop Timer A (preserves Timer B state)
timer_a_stop:
    push    bc
    ld      a, (timer_ctrl)
    and     #0xFA               ; Clear A enable + load
    ld      (timer_ctrl), a
    or      #0x10               ; Clear A flag
    ld      b, #REG_TIMER_FLAGS
    call    ym_write_a
    pop     bc
    ret

;;; Start Timer B with load value A (preserves Timer A state)
timer_b_start:
    push    bc
    ld      b, #REG_TIMER_B_LOAD
    call    ym_write_a
    ld      a, (timer_ctrl)
    or      #0x0A               ; Enable B + Load B
    ld      (timer_ctrl), a
    or      #0x20               ; Reset stale B flag
    ld      b, #REG_TIMER_FLAGS
    call    ym_write_a
    pop     bc
    ret

;;; Stop Timer B (preserves Timer A state)
timer_b_stop:
    push    bc
    ld      a, (timer_ctrl)
    and     #0xF5               ; Clear B enable + load
    ld      (timer_ctrl), a
    or      #0x20               ; Clear B flag
    ld      b, #REG_TIMER_FLAGS
    call    ym_write_a
    pop     bc
    ret

;;; === Smooth 60Hz Fade Engine (YM2610 Timer A) ===

;;; Fade music OUT over A frames (1..255)
fade_start_out:
    or      a
    jr      nz, _fso_nz
    ld      a, #1
_fso_nz:
    ld      (fade_frames), a
    ld      (fade_remain), a
    ld      a, (fade_vol)
    ld      (fade_start_v), a
    ld      a, #1               ; 1 = fade out
    ld      (fade_active), a
    jp      timer_a_start

;;; Fade music IN from 0 to music_vol over A frames (1..255)
fade_start_in:
    or      a
    jr      nz, _fsi_nz
    ld      a, #1
_fsi_nz:
    ld      (fade_frames), a
    ld      (fade_remain), a
    xor     a
    ld      (fade_vol), a
    ld      a, (music_vol)
    ld      (fade_start_v), a   ; Target volume for fade-in
    ld      a, #2               ; 2 = fade in
    ld      (fade_active), a
    call    apply_effective_music_vol
    jp      timer_a_start

;;; Cancel any active fade
fade_stop:
    ld      a, (fade_active)
    or      a
    ret     z
    xor     a
    ld      (fade_active), a
    jp      timer_a_stop

;;; Poll Timer A for 60Hz fade steps (main_loop context)
fade_poll:
    in      a, (PORT_YM2610_A_ADDR)
    bit     0, a                ; Timer A flag
    ret     z

    ;; Ack Timer A while preserving Timer B
    ld      a, (timer_ctrl)
    or      #0x10
    ld      b, #REG_TIMER_FLAGS
    call    ym_write_a

    ld      a, (fade_remain)
    or      a
    jr      z, _fp_finish
    dec     a
    ld      (fade_remain), a
    jr      z, _fp_finish

    ;; Compute step = (fade_start_v * numerator) / fade_frames
    ;; For fade-out (mode 1): numerator = fade_remain
    ;; For fade-in  (mode 2): numerator = fade_frames - fade_remain
    ld      c, a                ; C = remain
    ld      a, (fade_active)
    cp      #1
    jr      z, _fp_have_num
    ld      a, (fade_frames)
    sub     c
    ld      c, a                ; C = elapsed
_fp_have_num:
    ld      a, (fade_start_v)
    ld      d, a                ; D = peak vol
    call    mul8x8              ; HL = D * C
    ld      a, (fade_frames)
    ld      c, a                ; C = divisor
    call    div16x8             ; A = HL / C
    ld      (fade_vol), a
    jp      apply_effective_music_vol

_fp_finish:
    ld      a, (fade_active)
    cp      #1
    jr      nz, _fp_in_done
    ;; Fade-out completed: stop music & restore fade_vol = music_vol for next track
    call    fade_stop
    call    stop_music
    call    seq_stop
    ld      a, (music_vol)
    ld      (fade_vol), a
    jp      apply_effective_music_vol

_fp_in_done:
    ;; Fade-in completed: snap to full music_vol
    call    fade_stop
    ld      a, (music_vol)
    ld      (fade_vol), a
    jp      apply_effective_music_vol

;;; 8x8 -> 16-bit unsigned multiply: HL = D * C
mul8x8:
    ld      hl, #0
    ld      e, d
    ld      d, #0
    ld      b, #8
_m8_ok:
    srl     c
    jr      nc, _m8_no_add
    add     hl, de
_m8_no_add:
    sla     e
    rl      d
    djnz    _m8_ok
    ret

;;; 16 / 8 -> 8-bit quotient: A = HL / C (C > 0, quotient <= 255)
div16x8:
    xor     a                   ; A = quotient
    ld      d, #0
    ld      e, c                ; DE = divisor
    ;; Subtract divisor shifted? Or restoring binary division (8 iterations):
    ;; HL = dividend (0..65025), C = divisor (1..255), result <= 255 -> H < C
    ld      b, #8
_d16_loop:
    add     hl, hl              ; shift dividend left 1
    ld      a, h
    sub     c
    jr      c, _d16_next
    ld      h, a
    inc     l                   ; set quotient bit 0
_d16_next:
    djnz    _d16_loop
    ld      a, l                ; quotient in L
    ret

;;; Recompute eff_music_vol = (fade_vol * master_vol_15) / 15 and apply to
;;; ADPCM-B + sequenced FM/SSG channels
apply_effective_music_vol:
    push    bc
    push    de
    push    hl

    ld      a, (master_vol_15)
    or      a
    jr      z, _aemv_zero
    cp      #15
    jr      z, _aemv_full

    ;; Scale fade_vol by master_vol_15 / 15: approximate (fade_vol * (m + 1)) >> 4
    inc     a
    ld      c, a
    ld      a, (fade_vol)
    ld      d, a
    ;; HL = D * C
    ld      hl, #0
    ld      e, d
    ld      d, #0
    ld      b, #5               ; C <= 16 (5 bits)
_aemv_mul:
    srl     c
    jr      nc, _aemv_na
    add     hl, de
_aemv_na:
    sla     e
    rl      d
    djnz    _aemv_mul
    ;; A = HL >> 4
    srl     h
    rr      l
    srl     h
    rr      l
    srl     h
    rr      l
    srl     h
    rr      l
    ld      a, l
    jr      _aemv_store

_aemv_zero:
    xor     a
    jr      _aemv_store

_aemv_full:
    ld      a, (fade_vol)

_aemv_store:
    ld      (eff_music_vol), a

    ;; Compute seq_atten = (255 - eff) >> 1 (0 loudest .. 127 silent)
    cpl                         ; A = 255 - eff
    srl     a
    ld      (seq_atten), a

    ;; Compute seq_ssg_scale = eff >> 4 (0..15)
    ld      a, (eff_music_vol)
    rrca
    rrca
    rrca
    rrca
    and     #0x0F
    ld      (seq_ssg_scale), a

    ;; Apply to ADPCM-B if active
    ld      a, (current_music)
    or      a
    jr      z, _aemv_seq
    ld      b, #REG_ADPCM_B_VOL
    ld      a, (eff_music_vol)
    call    ym_write_a

_aemv_seq:
    ;; Apply immediately to active sequenced FM/SSG tracks
    ld      a, (seq_active)
    or      a
    jr      z, _aemv_done
    ld      a, (seq_paused)
    or      a
    call    z, seq_refresh_volumes

_aemv_done:
    pop     hl
    pop     de
    pop     bc
    ret

;;; === ADPCM-A (Sound Effects) ===

    .equ    SFX_PAN,            0       ; Pan bits
    .equ    SFX_VOL,            1       ; Volume 0..31
    .equ    SFX_PRIO,           2       ; Priority of the sound it plays, 0..15
    .equ    SFX_AGE,            3       ; sfx_age when that began
    .equ    SFX_SIZE,           4

    .equ    SFX_PRIO_NORMAL,    8

;;; Play SFX sample D (0..255), E = pan (bits 6-7) | also at volume 0 (bit 4) | priority (bits 0-3).
;;;
;;; Takes a silent channel if there is one, and the last of these: songs have their drums
;;; on the first ones, and a song that starts would cut the sound off. If there is none,
;;; takes over from the sound
;;; with the lowest priority, and of these from the oldest. If every sound that
;;; is playing is more important, the new one is left out.
;;;
;;; At volume 0 nothing starts, except a sound with bit 4 of E: a coin is always heard.
play_sfx:
    ld      a, (master_vol_15)
    or      a
    jr      nz, _ps_audible
    bit     4, e
    ret     z
    ld      a, #0x3F            ; Until the volume is set again. The other sounds stay away
    call    set_master_volume
_ps_audible:
    call    find_channel        ; C = channel, IX = its state
    ret     c

    ld      a, e
    and     #0x0F
    ld      SFX_PRIO (ix), a
    ld      a, e
    and     #0xC0
    jr      nz, _ps_has_pan
    ld      a, #0xC0
_ps_has_pan:
    ld      SFX_PAN (ix), a
    or      SFX_VOL (ix)
    ld      e, a
    ld      hl, #sfx_age
    inc     (hl)
    ld      a, (hl)
    ld      SFX_AGE (ix), a

    ld      a, d
    call    start_adpcm_a

    ;; Mark busy
    ld      a, c
    call    chan_bit
    ld      hl, #adpcm_a_busy
    or      (hl)
    ld      (hl), a
    ret

;;; Start ADPCM-A sample A on channel C with pan and volume E.
;;; Keeps C. Clears its end flag.
start_adpcm_a:
    ;; HL = &sfx_table[sample] (sample * 4)
    ld      l, a
    ld      h, #0
    add     hl, hl
    add     hl, hl
    push    de
    ld      de, #sfx_table
    add     hl, de
    pop     de

    ;; Stop channel first
    ld      a, c
    call    chan_bit
    ld      d, a                ; D = channel bit
    or      #0x80
    ld      b, #REG_ADPCM_A_CTRL
    call    ym_write_b
    ld      a, d
    call    clear_end_flags

    ;; Start/Stop addresses: registers 0x10, 0x18, 0x20, 0x28 + channel
    ld      a, #REG_ADPCM_A1_START_L
    add     a, c
_saa_address:
    ld      b, a
    ld      a, (hl)
    inc     hl
    call    ym_write_b
    ld      a, b
    add     a, #8
    cp      #0x30
    jr      c, _saa_address

    ld      a, #REG_ADPCM_A1_PAN_VOL
    add     a, c
    ld      b, a
    ld      a, e
    call    ym_write_b

    ;; Start channel
    ld      b, #REG_ADPCM_A_CTRL
    ld      a, d
    jp      ym_write_b

;;; Reset the end flags A (bits 0-5 ADPCM-A, 7 ADPCM-B) and let them work again
clear_end_flags:
    ld      b, #REG_ADPCM_FLAG
    call    ym_write_a
    xor     a
    jp      ym_write_a

;;; IX = &sfx_channels[C]
sfx_channel:
    push    af
    push    de
    ld      a, c
    add     a, a
    add     a, a
    ld      e, a
    ld      d, #0
    ld      ix, #sfx_channels
    add     ix, de
    pop     de
    pop     af
    ret

;;; Find a channel for a sound with priority E & 15, see play_sfx.
;;; Returns C = channel and IX = its state, or carry if there is none. Keeps DE.
find_channel:
    push    de
    ld      a, e
    and     #0x0F
    ld      e, a                ; E = priority to stay at or below
    ld      a, (seq_drum_mask)
    cpl
    and     #0x3F
    ld      l, a                ; L = channels open to sounds
    ld      a, (adpcm_a_busy)
    cpl
    and     l                   ; A = silent ones of these
    ld      c, #6
    jr      z, _fc_busy
_fc_silent:
    dec     c
    bit     5, a
    jr      nz, _fc_found
    add     a, a
    jr      _fc_silent

_fc_busy:
    ld      ix, #sfx_channels
    ld      bc, #0x06FF         ; B = channels left, C = best channel
    ld      d, #0               ; D = age of the best
_fc_try:
    srl     l
    jr      nc, _fc_next        ; Belongs to the song
    ld      a, SFX_PRIO (ix)
    cp      e
    jr      z, _fc_same
    jr      nc, _fc_next        ; More important
    ;; Less important than all before
    ld      e, a
    jr      _fc_take
_fc_same:
    ld      a, c
    inc     a
    jr      z, _fc_take         ; Nothing found yet
    ld      a, (sfx_age)
    sub     a, SFX_AGE (ix)
    cp      d
    jr      c, _fc_next         ; Younger
_fc_take:
    ld      a, #6
    sub     b
    ld      c, a
    ld      a, (sfx_age)
    sub     a, SFX_AGE (ix)
    ld      d, a
_fc_next:
    push    de
    ld      de, #SFX_SIZE
    add     ix, de
    pop     de
    djnz    _fc_try

    ld      a, c
    inc     a
    jr      nz, _fc_found
    pop     de
    scf
    ret
_fc_found:
    call    sfx_channel
    pop     de
    or      a                   ; No carry
    ret

;;; A = channel (0..5) -> A = (1 << channel)
chan_bit:
    push    bc
    ld      b, a
    ld      a, #1
_cb_loop:
    dec     b
    jp      m, _cb_done
    add     a, a
    jr      _cb_loop
_cb_done:
    pop     bc
    ret

;;; Stop SFX on channel A (0..5)
stop_sfx_channel:
    push    bc
    ld      c, a
    call    chan_bit
    ld      b, a
    or      #0x80
    push    bc
    ld      b, #REG_ADPCM_A_CTRL
    call    ym_write_b
    pop     bc
    ld      a, b
    cpl
    ld      b, a
    ld      a, (adpcm_a_busy)
    and     b
    ld      (adpcm_a_busy), a
    pop     bc
    ret

;;; Stop all non-drum SFX channels (preserves playing song drums)
stop_all_sfx:
    push    bc
    ld      a, (seq_drum_mask)
    cpl
    and     #0x3F               ; All channels NOT reserved for drums
    jr      z, _sas_done
    ld      c, a
    or      #0x80
    ld      b, #REG_ADPCM_A_CTRL
    call    ym_write_b
    ld      a, c
    cpl
    ld      b, a
    ld      a, (adpcm_a_busy)
    and     b
    ld      (adpcm_a_busy), a
_sas_done:
    pop     bc
    ret

;;; === ADPCM-B (Music) ===

;;; Play ADPCM-B music sample A (0..127); uses music_loop (1=loop, 0=one-shot)
play_music:
    push    bc
    push    de
    push    hl

    and     #0x7F
    ld      c, a
    inc     a
    ld      (current_music), a
    xor     a
    ld      (music_paused), a
    ld      a, c

    ;; HL = &music_table[A] (A * 6)
    ld      h, #0
    ld      l, a
    add     hl, hl              ; * 2
    ld      d, h
    ld      e, l
    add     hl, hl              ; * 4
    add     hl, de              ; * 6
    ld      de, #music_table
    add     hl, de

    ;; Reset ADPCM-B
    ld      b, #REG_ADPCM_B_CTRL
    ld      a, #0x01
    call    ym_write_a

    ;; Clear stale ADPCM-B end flag
    ld      a, #0x80
    call    clear_end_flags

    ;; Start/Stop/Delta-N
    ld      b, #REG_ADPCM_B_START_L
    ld      a, (hl)
    inc     hl
    call    ym_write_a
    ld      b, #REG_ADPCM_B_START_H
    ld      a, (hl)
    inc     hl
    call    ym_write_a
    ld      b, #REG_ADPCM_B_STOP_L
    ld      a, (hl)
    inc     hl
    call    ym_write_a
    ld      b, #REG_ADPCM_B_STOP_H
    ld      a, (hl)
    inc     hl
    call    ym_write_a
    ld      b, #REG_ADPCM_B_DELTA_L
    ld      a, (hl)
    inc     hl
    call    ym_write_a
    ld      b, #REG_ADPCM_B_DELTA_H
    ld      a, (hl)
    call    ym_write_a

    ;; Center pan
    ld      b, #REG_ADPCM_B_PAN
    ld      a, #0xC0
    call    ym_write_a

    ;; Apply current effective music volume
    ld      b, #REG_ADPCM_B_VOL
    ld      a, (eff_music_vol)
    call    ym_write_a

    ;; Start (0x90 = Start+Repeat, 0x80 = Start one-shot)
    ld      a, (music_loop)
    or      a
    jr      nz, _pm_loop
    ld      a, #0x80
    jr      _pm_go
_pm_loop:
    ld      a, #0x90
_pm_go:
    ld      b, #REG_ADPCM_B_CTRL
    call    ym_write_a

    pop     hl
    pop     de
    pop     bc
    ret

;;; Note which samples have come to their end (ADPCM-B restarts if it loops)
check_adpcm_end:
    in      a, (PORT_YM2610_B_ADDR)
    and     #0xBF
    ret     z
    ld      c, a
    call    clear_end_flags

    ld      a, c
    cpl
    ld      hl, #adpcm_a_busy
    and     (hl)
    ld      (hl), a

    bit     7, c
    ret     z
    ld      a, (current_music)
    or      a
    ret     z
    ld      c, a
    ld      a, (music_paused)
    or      a
    ret     nz
    ld      a, (music_loop)
    or      a
    ld      a, c
    jr      nz, _cae_restart
    ;; One-shot finished
    xor     a
    ld      (current_music), a
    ret
_cae_restart:
    dec     a
    jp      play_music

;;; Stop ADPCM-B music
stop_music:
    push    bc
    ld      b, #REG_ADPCM_B_CTRL
    ld      a, #0x01
    call    ym_write_a
    xor     a
    ld      (current_music), a
    ld      (music_paused), a
    pop     bc
    ret

;;; Pause active music (ADPCM-B or sequenced song)
pause_music:
    push    bc
    ld      a, (current_music)
    or      a
    jr      z, _pau_chk_seq
    ld      b, #REG_ADPCM_B_CTRL
    ld      a, #0x00
    call    ym_write_a
    ld      a, #1
    ld      (music_paused), a
_pau_chk_seq:
    ld      a, (seq_active)
    or      a
    jr      z, _pau_done
    ld      a, #1
    ld      (seq_paused), a
    call    timer_b_stop
    call    fm_keyoff_all
    call    ssg_mute_all
_pau_done:
    pop     bc
    ret

;;; Resume paused music (ADPCM-B or sequenced song)
resume_music:
    push    bc
    ld      a, (music_paused)
    or      a
    jr      z, _res_chk_seq
    ld      a, (music_loop)
    or      a
    jr      nz, _res_loop
    ld      a, #0x80
    jr      _res_go
_res_loop:
    ld      a, #0x90
_res_go:
    ld      b, #REG_ADPCM_B_CTRL
    call    ym_write_a
    xor     a
    ld      (music_paused), a
_res_chk_seq:
    ld      a, (seq_paused)
    or      a
    jr      z, _res_done
    xor     a
    ld      (seq_paused), a
    ld      a, (seq_timer_b)
    call    timer_b_start
_res_done:
    pop     bc
    ret

;;; Stop all audio across all YM2610 subsystems
stop_all:
    push    bc
    call    fade_stop
    call    seq_stop
    call    fm_stop
    xor     a
    ld      (fm_request), a

    ;; Stop all ADPCM-A channels
    ld      b, #REG_ADPCM_A_CTRL
    ld      a, #0xBF
    call    ym_write_b

    ;; Stop ADPCM-B
    call    stop_music

    ;; Mute SSG
    call    ssg_mute_all

    xor     a
    ld      (adpcm_a_busy), a
    pop     bc
    ret

;;; Set ADPCM-A master volume (A = 0..63)
set_master_volume:
    push    bc
    ld      b, #REG_ADPCM_A_MASTER_VOL
    call    ym_write_b
    pop     bc
    ret

;;; Mute all 3 SSG channels and disable tone/noise mixer
ssg_mute_all:
    push    bc
    ld      b, #REG_SSG_A_VOL
    xor     a
    call    ym_write_a
    ld      b, #REG_SSG_B_VOL
    xor     a
    call    ym_write_a
    ld      b, #REG_SSG_C_VOL
    xor     a
    call    ym_write_a
    ld      a, #0x3F
    ld      (ssg_mixer), a
    ld      b, #REG_SSG_MIXER
    call    ym_write_a
    pop     bc
    ret

;;; === FM Boot Music (eyecatcher jingle) ===

    .equ    TRK_ACTIVE,     0
    .equ    TRK_PTR_L,      1
    .equ    TRK_PTR_H,      2
    .equ    TRK_DUR,        3
    .equ    TRK_WAIT,       4
    .equ    TRK_FNUM_SUB,   5
    .equ    TRK_KEYON,      6
    .equ    TRK_CHOFF,      7
    .equ    TRK_PORT,       8
    .equ    TRK_TL,         9
    .equ    TRK_FLAGS,      10
    .equ    TRK_CNT,        11
    .equ    TRK_SIZE,       12

fm_boot_start:
    xor     a
    ld      (fm_request), a

    ;; Stop any active music/song before starting boot jingle
    call    fade_stop
    call    stop_music
    call    seq_stop

    ;; LFO off
    ld      b, #REG_FM_LFO
    xor     a
    call    ym_write_a

    ;; Load boot jingle patches
    ld      hl, #fm_patch_melody
    ld      c, #1
    xor     a
    call    fm_load_patch
    ld      hl, #fm_patch_melody
    ld      c, #2
    xor     a
    call    fm_load_patch
    ld      hl, #fm_patch_run
    ld      c, #1
    ld      a, #1
    call    fm_load_patch
    ld      hl, #fm_patch_run
    ld      c, #2
    ld      a, #1
    call    fm_load_patch

    call    fm_keyoff_all

    ld      hl, #fm_track_init
    ld      de, #fm_tracks
    ld      bc, #4 * TRK_SIZE
    ldir

    ld      a, #TIMER_B_32ND
    call    timer_b_start

    ld      a, #1
    ld      (fm_active), a
    ret

fm_poll:
    in      a, (PORT_YM2610_A_ADDR)
    bit     1, a
    ret     z

    ;; Ack Timer B (preserving Timer A)
    ld      a, (timer_ctrl)
    or      #0x20
    ld      b, #REG_TIMER_FLAGS
    call    ym_write_a

    ld      ix, #fm_tracks
    call    fm_track_tick
    ld      ix, #fm_tracks + TRK_SIZE
    call    fm_track_tick
    ld      ix, #fm_tracks + 2*TRK_SIZE
    call    fm_track_tick
    ld      ix, #fm_tracks + 3*TRK_SIZE
    call    fm_track_tick

    ld      a, (fm_tracks + TRK_ACTIVE)
    ld      hl, #fm_tracks + TRK_SIZE + TRK_ACTIVE
    or      (hl)
    ld      hl, #fm_tracks + 2*TRK_SIZE + TRK_ACTIVE
    or      (hl)
    ld      hl, #fm_tracks + 3*TRK_SIZE + TRK_ACTIVE
    or      (hl)
    ret     nz

    jp      fm_stop

fm_stop:
    call    fm_keyoff_all
    call    timer_b_stop
    xor     a
    ld      (fm_active), a
    ret

fm_keyoff_all:
    push    bc
    ld      b, #REG_FM_KEYON
    ld      a, #0x01
    call    ym_write_a
    ld      b, #REG_FM_KEYON
    ld      a, #0x02
    call    ym_write_a
    ld      b, #REG_FM_KEYON
    ld      a, #0x05
    call    ym_write_a
    ld      b, #REG_FM_KEYON
    ld      a, #0x06
    call    ym_write_a
    pop     bc
    ret

fm_load_patch:
    ld      (fm_cur_port), a
    ld      de, #fm_patch_regs
    ld      b, #30
_patch_loop:
    push    bc
    ld      a, (de)
    inc     de
    add     a, c
    ld      b, a
    ld      a, (hl)
    inc     hl
    call    fm_write_cur
    pop     bc
    djnz    _patch_loop
    ret

fm_write_cur:
    push    af
    ld      a, (fm_cur_port)
    or      a
    jr      nz, _fwc_port_b
    pop     af
    jp      ym_write_a
_fwc_port_b:
    pop     af
    jp      ym_write_b

fm_track_tick:
    ld      a, TRK_ACTIVE (ix)
    or      a
    ret     z

    ld      a, TRK_WAIT (ix)
    or      a
    jr      z, _trk_run
    dec     TRK_WAIT (ix)
    ret

_trk_run:
    ld      a, TRK_DUR (ix)
    or      a
    jr      z, _trk_fetch
    dec     TRK_DUR (ix)
    jr      z, _trk_fetch
    ret

_trk_fetch:
    ld      l, TRK_PTR_L (ix)
    ld      h, TRK_PTR_H (ix)
    ld      a, (hl)
    cp      #0xFF
    jp      z, _trk_end
    inc     hl
    ld      d, a
    ld      a, (hl)
    inc     hl
    ld      TRK_DUR (ix), a
    ld      TRK_PTR_L (ix), l
    ld      TRK_PTR_H (ix), h

    ld      a, d
    ld      (fm_cur_note), a
    and     #0x0F
    jp      z, _trk_keyoff

    ld      a, d
    rrca
    rrca
    rrca
    and     #0x1E
    add     a, TRK_TL (ix)
    ld      c, a
    ld      a, #0x48
    add     a, TRK_CHOFF (ix)
    ld      b, a
    ld      a, c
    call    fm_track_write
    ld      a, #0x4C
    add     a, TRK_CHOFF (ix)
    ld      b, a
    ld      a, c
    call    fm_track_write

    ld      a, TRK_FLAGS (ix)
    or      a
    jr      z, _trk_no_pan
    ld      a, TRK_CNT (ix)
    inc     TRK_CNT (ix)
    rrca
    rrca
    and     #0x03
    ld      e, a
    ld      d, #0
    ld      hl, #fm_pan_table
    add     hl, de
    ld      a, #REG_FM_LR_AMS_PMS
    add     a, TRK_CHOFF (ix)
    ld      b, a
    ld      a, (hl)
    call    fm_track_write
_trk_no_pan:
    ld      a, (fm_cur_note)
    and     #0x0F
    dec     a
    add     a, a
    ld      e, a
    ld      d, #0
    ld      hl, #fm_note_table
    add     hl, de
    ld      a, (hl)
    ld      d, a
    inc     hl
    ld      a, (hl)
    sub     TRK_FNUM_SUB (ix)
    ld      e, a
    jr      nc, _trk_no_borrow
    dec     d
_trk_no_borrow:
    ld      b, #REG_FM_KEYON
    ld      a, TRK_KEYON (ix)
    call    ym_write_a

    ld      a, #REG_FM_FNUM_HI
    add     a, TRK_CHOFF (ix)
    ld      b, a
    ld      a, d
    call    fm_track_write
    ld      a, #REG_FM_FNUM_LO
    add     a, TRK_CHOFF (ix)
    ld      b, a
    ld      a, e
    call    fm_track_write

    ld      b, #REG_FM_KEYON
    ld      a, TRK_KEYON (ix)
    or      #0xF0
    jp      ym_write_a

_trk_end:
    xor     a
    ld      TRK_ACTIVE (ix), a
_trk_keyoff:
    ld      b, #REG_FM_KEYON
    ld      a, TRK_KEYON (ix)
    jp      ym_write_a

fm_track_write:
    push    af
    ld      a, TRK_PORT (ix)
    or      a
    jr      nz, _ftw_port_b
    pop     af
    jp      ym_write_a
_ftw_port_b:
    pop     af
    jp      ym_write_b

;;; === YM2610 Low-Level Access ===

ym2610_reset:
    push    bc

    ;; Reset timers
    xor     a
    ld      (timer_ctrl), a
    ld      b, #REG_TIMER_FLAGS
    ld      a, #0x30
    call    ym_write_a

    ;; Key off all FM channels
    call    fm_keyoff_all

    ;; Silence all 3 SSG channels
    call    ssg_mute_all

    ;; Stop all ADPCM-A
    ld      b, #REG_ADPCM_A_CTRL
    ld      a, #0xBF
    call    ym_write_b

    ;; Set ADPCM-A master volume
    ld      b, #REG_ADPCM_A_MASTER_VOL
    ld      a, #0x3F
    call    ym_write_b

    ;; Stop ADPCM-B
    ld      b, #REG_ADPCM_B_CTRL
    ld      a, #0x01
    call    ym_write_a

    ;; Clear playback flags
    ld      a, #0xBF
    call    clear_end_flags

    pop     bc
    ret

;;; Write B = register, A = value to YM2610 Port A
ym_write_a:
    push    af
    ld      a, b
    out     (PORT_YM2610_A_ADDR), a
    call    ym_wait_addr
    pop     af
    out     (PORT_YM2610_A_VAL), a
    call    ym_wait_data
    ret

;;; Write B = register, A = value to YM2610 Port B
ym_write_b:
    push    af
    ld      a, b
    out     (PORT_YM2610_B_ADDR), a
    call    ym_wait_addr
    pop     af
    out     (PORT_YM2610_B_VAL), a
    call    ym_wait_data
    ret

ym_wait_addr:
    nop
    ret

ym_wait_data:
    push    bc
    pop     bc
    push    bc
    pop     bc
    push    bc
    pop     bc
    ret

;;; === FM Boot Music Data (0x0D00) ===
    .org    0x0D00

fm_patch_regs:
    .byte   0x30, 0x34, 0x38, 0x3C
    .byte   0x40, 0x44, 0x48, 0x4C
    .byte   0x50, 0x54, 0x58, 0x5C
    .byte   0x60, 0x64, 0x68, 0x6C
    .byte   0x70, 0x74, 0x78, 0x7C
    .byte   0x80, 0x84, 0x88, 0x8C
    .byte   0x90, 0x94, 0x98, 0x9C
    .byte   0xB0
    .byte   0xB4

fm_patch_melody:
    .byte   0x33, 0x74, 0x78, 0x30
    .byte   0x15, 0x40, 0x7F, 0x7F
    .byte   0x0F, 0x0F, 0x0F, 0x0F
    .byte   0x0C, 0x0C, 0x0C, 0x05
    .byte   0x06, 0x06, 0x05, 0x00
    .byte   0x07, 0x97, 0x17, 0x27
    .byte   0x00, 0x00, 0x00, 0x00
    .byte   0x04
    .byte   0xC0

fm_patch_run:
    .byte   0x00, 0x06, 0x00, 0x01
    .byte   0x14, 0x1A, 0x7F, 0x7F
    .byte   0x19, 0xD9, 0x59, 0x59
    .byte   0x02, 0x02, 0x06, 0x0C
    .byte   0x0A, 0x09, 0x0A, 0x0F
    .byte   0x14, 0x02, 0x15, 0xA5
    .byte   0x00, 0x00, 0x00, 0x00
    .byte   0x0C
    .byte   0xC0

fm_pan_table:
    .byte   0xC0, 0x40, 0xC0, 0x80

fm_note_table:
    .byte   0x23, 0x9E          ;  1: G4
    .byte   0x24, 0x0E          ;  2: A4
    .byte   0x2A, 0x6A          ;  3: C5
    .byte   0x2A, 0xB6          ;  4: D5
    .byte   0x2B, 0x0A          ;  5: E5
    .byte   0x2B, 0x39          ;  6: F5
    .byte   0x2B, 0x9E          ;  7: G5
    .byte   0x2C, 0x0E          ;  8: A5
    .byte   0x2C, 0x4C          ;  9: Bb5
    .byte   0x2C, 0x8D          ; 10: B5
    .byte   0x32, 0x6A          ; 11: C6

fm_song_melody:
    .byte   0x07,6, 0x47,6, 0x05,6, 0x45,6, 0x0A,4, 0x4A,4
    .byte   0x08,4, 0x18,4, 0x28,4, 0x38,4, 0x48,4, 0x58,4, 0x68,4, 0x78,4
    .byte   0x0B,6, 0x4B,6, 0x0A,6, 0x4A,6, 0x07,4, 0x47,4
    .byte   0x08,4, 0x18,4, 0x28,4, 0x38,4, 0x48,4, 0x58,4, 0x68,4
    .byte   0x00,4
    .byte   0xFF

fm_song_run:
    .byte   0x01,1, 0x41,1, 0x03,1, 0x43,1, 0x04,1, 0x44,1, 0x06,1, 0x46,1
    .byte   0x07,1, 0x47,1, 0x06,1, 0x46,1, 0x04,1, 0x44,1, 0x03,1, 0x43,1
    .byte   0x04,1, 0x44,1, 0x01,1, 0x41,1, 0x03,1, 0x43,1, 0x04,1, 0x44,1
    .byte   0x04,1, 0x44,1, 0x01,1, 0x41,1, 0x03,1, 0x43,1, 0x04,1, 0x44,1
    .byte   0x02,1, 0x42,1, 0x04,1, 0x44,1, 0x05,1, 0x45,1, 0x07,1, 0x47,1
    .byte   0x08,1, 0x48,1, 0x07,1, 0x47,1, 0x05,1, 0x45,1, 0x04,1, 0x44,1
    .byte   0x05,1, 0x45,1, 0x02,1, 0x42,1, 0x04,1, 0x44,1, 0x05,1, 0x45,1
    .byte   0x05,1, 0x45,1, 0x02,1, 0x42,1, 0x04,1, 0x44,1, 0x05,1, 0x45,1
    .byte   0x03,1, 0x43,1, 0x05,1, 0x45,1, 0x07,1, 0x47,1, 0x09,1, 0x49,1
    .byte   0x0B,1, 0x4B,1, 0x09,1, 0x49,1, 0x07,1, 0x47,1, 0x05,1, 0x45,1
    .byte   0x09,1, 0x49,1, 0x03,1, 0x43,1, 0x05,1, 0x45,1, 0x07,1, 0x47,1
    .byte   0x09,1, 0x49,1, 0x03,1, 0x43,1, 0x05,1, 0x45,1, 0x07,1, 0x47,1
    .byte   0x02,1, 0x42,1, 0x04,1, 0x44,1, 0x05,1, 0x45,1, 0x08,1, 0x48,1
    .byte   0x02,1, 0x42,1, 0x04,1, 0x44,1, 0x05,1, 0x45,1, 0x08,1, 0x48,1
    .byte   0x02,1, 0x42,1, 0x04,1, 0x44,1, 0x05,1, 0x45,1, 0x08,1, 0x48,1
    .byte   0x02,1, 0x42,1, 0x04,1, 0x44,1, 0x05,1, 0x45,1, 0x08,1, 0x48,1
    .byte   0xFF

fm_track_init:
    .byte   1
    .word   fm_song_melody
    .byte   0, 5, 0, 0x01, 0x01, 0x00, 0x14, 0x00, 0
    .byte   1
    .word   fm_song_melody
    .byte   0, 6, 6, 0x02, 0x02, 0x00, 0x16, 0x00, 0
    .byte   1
    .word   fm_song_run
    .byte   0, 0, 0, 0x05, 0x01, 0x01, 0x1A, 0x01, 0
    .byte   1
    .word   fm_song_run
    .byte   0, 1, 6, 0x06, 0x02, 0x01, 0x1C, 0x01, 0

;;; === Sequenced Song Engine (0x1000) ===
;;; Supports up to 11 concurrent tracks:
;;;   type 0 = YM2610 FM (channels 0..3)
;;;   type 1 = ADPCM-A Drums (channels 0..5, reserved from SFX allocator)
;;;   type 2 = YM2610 SSG (channels 0..2: tone, noise, or tone+noise)
    .org    0x1000

    .equ    SONG_BASE,      0x2000
    .equ    SONG_INST_BASE, SONG_BASE + 0x20
    .equ    SEQ_MAX_TRACKS, 11

    .equ    SEQ_TYPE_FM,    0
    .equ    SEQ_TYPE_DRUM,  1
    .equ    SEQ_TYPE_SSG,   2

    ;; Per-track state (16 bytes)
    .equ    SEQ_ACTIVE,     0
    .equ    SEQ_PTR_L,      1
    .equ    SEQ_PTR_H,      2
    .equ    SEQ_DUR,        3
    .equ    SEQ_TYPE,       4   ; 0=FM, 1=Drum, 2=SSG
    .equ    SEQ_CH,         5   ; FM 0..3, Drum 0..5, SSG 0..2
    .equ    SEQ_VOL,        6   ; FM: atten 0..127, Drum: 0..31, SSG: 0..15
    .equ    SEQ_LOOP_L,     7
    .equ    SEQ_LOOP_H,     8
    .equ    SEQ_KEYON,      9   ; FM keyon code / SSG sounding flag (1=on)
    .equ    SEQ_CHOFF,      10  ; FM reg offset
    .equ    SEQ_PORT,       11  ; FM port (0=A, 1=B)
    .equ    SEQ_CARMASK,    12  ; FM carrier mask / SSG mode (0=tone, 1=noise, 2=both)
    .equ    SEQ_SIZE,       16

    .equ    SEQ_OP_REST,    0x60
    .equ    SEQ_OP_INST,    0x61
    .equ    SEQ_OP_VOL,     0x62
    .equ    SEQ_OP_PAN,     0x63
    .equ    SEQ_OP_TIE,     0x64
    .equ    SEQ_OP_END,     0xFF

seq_write:
    push    af
    ld      a, SEQ_PORT (ix)
    or      a
    jr      nz, _seq_write_b
    pop     af
    jp      ym_write_a
_seq_write_b:
    pop     af
    jp      ym_write_b

seq_fm_map:
    .byte   0x01, 1, 0
    .byte   0x02, 2, 0
    .byte   0x05, 1, 1
    .byte   0x06, 2, 1

;;; Start sequenced song A (0..15). Main loop context.
seq_start:
    push    bc
    push    de
    push    hl

    and     #0x0F
    ld      (seq_song), a

    call    seq_stop_quiet
    call    fm_stop

    xor     a
    ld      (seq_paused), a
    ld      (seq_drum_mask), a
    ld      (seq_beat_tick), a
    ld      (seq_beat_num), a
    ld      (seq_hit_flags), a

    ;; HL = song_table[A]
    ld      a, (seq_song)
    ld      l, a
    ld      h, #0
    add     hl, hl
    ld      de, #SONG_BASE
    add     hl, de
    ld      e, (hl)
    inc     hl
    ld      d, (hl)
    ld      a, d
    or      e
    jp      z, _seq_start_done

    ex      de, hl
    ld      a, (hl)                 ; tempo (Timer B reload)
    ld      (seq_timer_b), a
    inc     hl
    ld      a, (hl)                 ; track count
    inc     hl
    cp      #SEQ_MAX_TRACKS + 1
    jr      c, _seq_count_ok
    ld      a, #SEQ_MAX_TRACKS
_seq_count_ok:
    ld      (seq_ntracks), a
    or      a
    jp      z, _seq_start_done
    ld      b, a

    ld      ix, #seq_tracks
_seq_init_track:
    push    bc

    ld      a, (hl)                 ; type
    inc     hl
    ld      SEQ_TYPE (ix), a
    ld      a, (hl)                 ; channel
    inc     hl
    ld      SEQ_CH (ix), a
    ld      c, (hl)                 ; instrument / SSG mode
    inc     hl

    ld      a, (hl)
    inc     hl
    ld      SEQ_PTR_L (ix), a
    ld      a, (hl)
    inc     hl
    ld      SEQ_PTR_H (ix), a
    ld      a, (hl)
    inc     hl
    ld      SEQ_LOOP_L (ix), a
    ld      a, (hl)
    inc     hl
    ld      SEQ_LOOP_H (ix), a

    ld      a, #1
    ld      SEQ_ACTIVE (ix), a
    xor     a
    ld      SEQ_DUR (ix), a
    ld      SEQ_KEYON (ix), a

    ld      a, SEQ_TYPE (ix)
    cp      #SEQ_TYPE_FM
    jr      z, _seq_init_fm
    cp      #SEQ_TYPE_DRUM
    jr      z, _seq_init_drum

    ;; SSG track setup (type == 2)
    ld      a, #12                  ; Default SSG volume (0..15)
    ld      SEQ_VOL (ix), a
    ld      a, c
    and     #0x03
    ld      SEQ_CARMASK (ix), a     ; SSG mode: 0=tone, 1=noise, 2=both
    jr      _seq_init_next

_seq_init_drum:
    ld      a, #31                  ; Default drum volume (0..31)
    ld      SEQ_VOL (ix), a
    ;; Reserve this ADPCM-A channel from SFX allocator
    ld      a, SEQ_CH (ix)
    cp      #6
    jr      nc, _seq_init_next
    call    chan_bit
    ld      c, a
    ld      a, (seq_drum_mask)
    or      c
    ld      (seq_drum_mask), a
    jr      _seq_init_next

_seq_init_fm:
    ld      a, #0x20
    ld      SEQ_VOL (ix), a

    push    hl
    ld      a, SEQ_CH (ix)
    ld      l, a
    ld      h, #0
    ld      d, h
    ld      e, l
    add     hl, hl
    add     hl, de                  ; * 3
    ld      de, #seq_fm_map
    add     hl, de
    ld      a, (hl)
    ld      SEQ_KEYON (ix), a
    inc     hl
    ld      a, (hl)
    ld      SEQ_CHOFF (ix), a
    inc     hl
    ld      a, (hl)
    ld      SEQ_PORT (ix), a
    pop     hl

    ld      a, c
    call    seq_load_instrument
    call    seq_apply_volume

_seq_init_next:
    ld      de, #SEQ_SIZE
    add     ix, de
    pop     bc
    dec     b
    jp      nz, _seq_init_track

    ld      a, (seq_timer_b)
    call    timer_b_start

    ld      a, #1
    ld      (seq_active), a

_seq_start_done:
    pop     hl
    pop     de
    pop     bc
    ret

seq_load_instrument:
    push    bc
    push    de
    push    hl

    ld      l, a
    ld      h, #0
    add     hl, hl
    add     hl, hl
    add     hl, hl
    add     hl, hl
    add     hl, hl                  ; * 32
    ld      de, #SONG_INST_BASE
    add     hl, de

    push    hl
    ld      de, #30
    add     hl, de
    ld      a, (hl)
    ld      SEQ_CARMASK (ix), a
    pop     hl

    ;; Cache base operator 1..4 TL bytes (patch offset 4..7) for live FM low-pass filter
    push    hl
    ld      de, #4
    add     hl, de
    ld      a, SEQ_CH (ix)
    and     #0x03
    add     a, a
    add     a, a
    ld      e, a
    ld      d, #0
    push    hl
    ld      hl, #seq_fm_base_tl
    add     hl, de
    ex      de, hl
    pop     hl
    ld      bc, #4
    ldir
    pop     hl

    ld      c, SEQ_CHOFF (ix)
    ld      a, SEQ_PORT (ix)
    call    fm_load_patch

    pop     hl
    pop     de
    pop     bc
    ret

;;; Apply effective volume to FM or SSG track (IX = track)
seq_apply_volume:
    ld      a, SEQ_TYPE (ix)
    cp      #SEQ_TYPE_SSG
    jp      z, seq_ssg_apply_vol
    or      a
    ret     nz                      ; Drums apply on trigger

    push    bc
    push    de
    push    hl
    ;; Effective carrier TL = min(127, SEQ_VOL + seq_atten)
    ld      a, (seq_atten)
    add     a, SEQ_VOL (ix)
    cp      #128
    jr      c, _sav_tl_ok
    ld      a, #127
_sav_tl_ok:
    ld      (seq_tmp_vol), a

    ;; HL = &seq_fm_base_tl[SEQ_CH * 4] for modulator low-pass filter offsets
    ld      a, SEQ_CH (ix)
    and     #0x03
    add     a, a
    add     a, a
    ld      e, a
    ld      d, #0
    ld      hl, #seq_fm_base_tl
    add     hl, de

    ld      c, SEQ_CARMASK (ix)
    ld      d, #0x40
    ld      e, #4
_seq_vol_slot:
    rr      c
    jr      nc, _seq_vol_mod
    ld      a, (seq_tmp_vol)
    jr      _seq_vol_wr
_seq_vol_mod:
    ;; Modulator TL = min(127, base_tl + seq_fm_filter)
    ld      a, (seq_fm_filter)
    add     a, (hl)
    cp      #128
    jr      c, _seq_vol_wr
    ld      a, #127
_seq_vol_wr:
    push    af
    ld      a, d
    add     a, SEQ_CHOFF (ix)
    ld      b, a
    pop     af
    call    seq_write
    inc     hl
    ld      a, d
    add     a, #4
    ld      d, a
    dec     e
    jr      nz, _seq_vol_slot
    pop     hl
    pop     de
    pop     bc
    ret

;;; Compute scaled SSG volume (0..15) for track IX and write if sounding
seq_ssg_apply_vol:
    ld      a, SEQ_KEYON (ix)
    or      a
    ret     z                       ; Not currently sounding
    push    bc
    push    de
    ld      a, (seq_ssg_scale)
    or      a
    jr      z, _ssgv_zero
    cp      #15
    jr      z, _ssgv_full
    ;; A = (SEQ_VOL * (scale + 1)) >> 4
    inc     a
    ld      b, a
    ld      d, SEQ_VOL (ix)
    xor     a
_ssgv_mul:
    add     a, d
    djnz    _ssgv_mul
    rrca
    rrca
    rrca
    rrca
    and     #0x0F
    jr      _ssgv_wr
_ssgv_zero:
    xor     a
    jr      _ssgv_wr
_ssgv_full:
    ld      a, SEQ_VOL (ix)
    and     #0x0F
_ssgv_wr:
    ld      d, a
    ld      a, #REG_SSG_A_VOL
    add     a, SEQ_CH (ix)
    ld      b, a
    ld      a, d
    call    ym_write_a
    pop     de
    pop     bc
    ret

;;; Refresh volumes on all active sequenced tracks (called on master/fade change)
seq_refresh_volumes:
    push    bc
    push    de
    push    ix
    ld      a, (seq_ntracks)
    or      a
    jr      z, _srv_done
    ld      b, a
    ld      ix, #seq_tracks
_srv_loop:
    push    bc
    ld      a, SEQ_ACTIVE (ix)
    or      a
    call    nz, seq_apply_volume
    ld      de, #SEQ_SIZE
    add     ix, de
    pop     bc
    djnz    _srv_loop
_srv_done:
    pop     ix
    pop     de
    pop     bc
    ret

;;; Poll Timer B and advance every track (main_loop context)
seq_poll:
    in      a, (PORT_YM2610_A_ADDR)
    bit     1, a
    ret     z

    ;; Ack Timer B (preserving Timer A)
    ld      a, (timer_ctrl)
    or      #0x20
    ld      b, #REG_TIMER_FLAGS
    call    ym_write_a

    ld      a, (seq_ntracks)
    or      a
    ret     z
    ld      b, a
    ld      ix, #seq_tracks
_seq_poll_track:
    push    bc
    call    seq_track_tick
    ld      de, #SEQ_SIZE
    add     ix, de
    pop     bc
    djnz    _seq_poll_track

    ;; Advance quarter-note beat counter (24 ticks per beat, 0..7 = two 4/4 bars)
    ld      a, (seq_beat_tick)
    inc     a
    cp      #24
    jr      c, _sp_bt_store
    xor     a
    ld      (seq_beat_tick), a
    ld      a, (seq_beat_num)
    inc     a
    and     #0x07
    ld      (seq_beat_num), a
    ret
_sp_bt_store:
    ld      (seq_beat_tick), a
    ret

seq_track_tick:
    ld      a, SEQ_ACTIVE (ix)
    or      a
    ret     z

    ld      a, SEQ_DUR (ix)
    or      a
    jr      z, _seq_fetch
    dec     SEQ_DUR (ix)
    ret     nz

_seq_fetch:
    ld      l, SEQ_PTR_L (ix)
    ld      h, SEQ_PTR_H (ix)

_seq_fetch_loop:
    ld      a, (hl)
    inc     hl

    cp      #SEQ_OP_END
    jr      nz, _seq_not_end
    ld      l, SEQ_LOOP_L (ix)
    ld      h, SEQ_LOOP_H (ix)
    jr      _seq_fetch_loop

_seq_not_end:
    cp      #SEQ_OP_REST
    jr      nz, _seq_not_rest
    ld      a, (hl)
    inc     hl
    ld      SEQ_DUR (ix), a
    call    seq_note_off
    jp      _seq_store_ptr

_seq_not_rest:
    cp      #SEQ_OP_INST
    jr      nz, _seq_not_inst
    ld      a, (hl)
    inc     hl
    push    hl
    ld      c, a
    ld      a, SEQ_TYPE (ix)
    cp      #SEQ_TYPE_SSG
    jr      nz, _sni_fm
    ld      a, c
    and     #0x03
    ld      SEQ_CARMASK (ix), a     ; Switch SSG mode (0=tone, 1=noise, 2=both)
    jr      _sni_done
_sni_fm:
    or      a
    jr      nz, _sni_done
    ld      a, c
    call    seq_load_instrument
    call    seq_apply_volume
_sni_done:
    pop     hl
    jr      _seq_fetch_loop

_seq_not_inst:
    cp      #SEQ_OP_VOL
    jr      nz, _seq_not_vol
    ld      a, (hl)
    inc     hl
    ld      SEQ_VOL (ix), a
    push    hl
    call    seq_apply_volume
    pop     hl
    jr      _seq_fetch_loop

_seq_not_vol:
    cp      #SEQ_OP_PAN
    jr      nz, _seq_not_pan
    ld      a, (hl)
    inc     hl
    push    hl
    ld      c, a
    ld      a, SEQ_TYPE (ix)
    or      a
    jr      nz, _seq_pan_done
    ld      a, #REG_FM_LR_AMS_PMS
    add     a, SEQ_CHOFF (ix)
    ld      b, a
    ld      a, c
    call    seq_write
_seq_pan_done:
    pop     hl
    jr      _seq_fetch_loop

_seq_not_pan:
    cp      #SEQ_OP_TIE
    jr      nz, _seq_note
    ld      a, (hl)
    inc     hl
    ld      SEQ_DUR (ix), a
    jr      _seq_store_ptr

_seq_note:
    ld      c, a
    ld      a, (hl)
    inc     hl
    ld      SEQ_DUR (ix), a
    push    hl
    ld      a, SEQ_TYPE (ix)
    cp      #SEQ_TYPE_FM
    jr      z, _sn_fm
    cp      #SEQ_TYPE_DRUM
    jr      z, _sn_drum
    ld      a, c
    call    seq_ssg_note_on
    jr      _sn_done
_sn_fm:
    ld      a, c
    call    seq_note_on
    jr      _sn_done
_sn_drum:
    ld      a, c
    call    seq_drum_trigger
_sn_done:
    pop     hl

_seq_store_ptr:
    ld      SEQ_PTR_L (ix), l
    ld      SEQ_PTR_H (ix), h
    ret

;;; FM Note On (A = note 0..84)
seq_note_on:
    push    bc
    push    de
    push    hl

    ld      c, a
    call    seq_apply_volume

    ld      l, c
    ld      h, #0
    add     hl, hl
    ld      de, #seq_note_table
    add     hl, de
    ld      d, (hl)
    inc     hl
    ld      e, (hl)

    ld      b, #REG_FM_KEYON
    ld      a, SEQ_KEYON (ix)
    call    ym_write_a

    ld      a, #REG_FM_FNUM_HI
    add     a, SEQ_CHOFF (ix)
    ld      b, a
    ld      a, d
    call    seq_write
    ld      a, #REG_FM_FNUM_LO
    add     a, SEQ_CHOFF (ix)
    ld      b, a
    ld      a, e
    call    seq_write

    ld      b, #REG_FM_KEYON
    ld      a, SEQ_KEYON (ix)
    or      #0xF0
    call    ym_write_a

    ;; Atomically flag FM note trigger (bit 0) for 68k beat visualizer telemetry
    ld      hl, #seq_hit_flags
    set     0, (hl)

    pop     hl
    pop     de
    pop     bc
    ret

;;; SSG Note On (A = note 0..84, IX = SSG track, SEQ_CH = 0..2)
seq_ssg_note_on:
    push    bc
    push    de
    push    hl

    ld      c, a                    ; C = note index
    ld      a, SEQ_CH (ix)
    cp      #3
    jp      nc, _ssg_on_done

    ;; Update mixer bits for channel ch (bit ch = tone disable, bit ch+3 = noise disable)
    call    chan_bit                ; A = 1 << ch (tone mask)
    ld      d, a                    ; D = tone bit
    add     a, a
    add     a, a
    add     a, a                    ; A = 1 << (ch + 3) (noise mask)
    ld      e, a                    ; E = noise bit

    ;; Disable both first (set both bits), then enable per SEQ_CARMASK mode
    ld      a, (ssg_mixer)
    or      d
    or      e
    ld      b, a                    ; B = mixer with this ch muted
    ld      a, SEQ_CARMASK (ix)
    cp      #1
    jr      z, _ssg_mode_noise
    cp      #2
    jr      z, _ssg_mode_both

    ;; Mode 0: Tone only -> clear tone bit D
    ld      a, d
    cpl
    and     b
    jr      _ssg_wr_mixer

_ssg_mode_noise:
    ;; Mode 1: Noise only -> clear noise bit E, write noise period = note & 0x1F
    push    bc
    ld      b, #REG_SSG_NOISE
    ld      a, c
    and     #0x1F
    call    ym_write_a
    pop     bc
    ld      a, e
    cpl
    and     b
    jr      _ssg_wr_mixer

_ssg_mode_both:
    ;; Mode 2: Tone + Noise -> clear both D and E, set noise period = 12
    push    bc
    ld      b, #REG_SSG_NOISE
    ld      a, #12
    call    ym_write_a
    pop     bc
    ld      a, d
    or      e
    cpl
    and     b

_ssg_wr_mixer:
    ld      (ssg_mixer), a
    ld      b, #REG_SSG_MIXER
    call    ym_write_a

    ;; Write 12-bit tone period unless pure noise mode
    ld      a, SEQ_CARMASK (ix)
    cp      #1
    jr      z, _ssg_set_vol

    ld      l, c
    ld      h, #0
    add     hl, hl
    ld      de, #ssg_note_table
    add     hl, de
    ld      e, (hl)                 ; Fine (low 8 bits)
    inc     hl
    ld      d, (hl)                 ; Coarse (high 4 bits)

    ld      a, SEQ_CH (ix)
    add     a, a                    ; ch * 2 -> 0, 2, 4
    ld      b, a
    ld      a, e
    call    ym_write_a
    inc     b                       ; 1, 3, 5
    ld      a, d
    call    ym_write_a

_ssg_set_vol:
    ld      a, #1
    ld      SEQ_KEYON (ix), a
    call    seq_ssg_apply_vol
    ;; Atomically flag SSG trigger (bit 2) for 68k beat visualizer telemetry
    ld      hl, #seq_hit_flags
    set     2, (hl)

_ssg_on_done:
    pop     hl
    pop     de
    pop     bc
    ret

;;; Note Off (FM key off or SSG mute; drums ring out)
seq_note_off:
    ld      a, SEQ_TYPE (ix)
    cp      #SEQ_TYPE_FM
    jr      z, _sno_fm
    cp      #SEQ_TYPE_SSG
    ret     nz
    ;; SSG mute
    xor     a
    ld      SEQ_KEYON (ix), a
    push    bc
    ld      a, #REG_SSG_A_VOL
    add     a, SEQ_CH (ix)
    ld      b, a
    xor     a
    call    ym_write_a
    pop     bc
    ret

_sno_fm:
    push    bc
    ld      b, #REG_FM_KEYON
    ld      a, SEQ_KEYON (ix)
    call    ym_write_a
    pop     bc
    ret

;;; Trigger ADPCM-A drum sample A (0..255) on track's reserved channel
seq_drum_trigger:
    push    bc
    push    de
    push    hl
    push    af

    ;; Scale drum volume (0..31) by seq_ssg_scale (0..15) so music fades fade drums too
    ld      a, SEQ_VOL (ix)
    cp      #32
    jr      c, _sdt_vok
    ld      a, #31
_sdt_vok:
    ld      d, a
    ld      a, (seq_ssg_scale)
    or      a
    jr      z, _sdt_vzero
    cp      #15
    jr      z, _sdt_vfull
    inc     a
    ld      b, a
    ld      hl, #0
    ld      e, d
    ld      d, #0
_sdt_vmul:
    add     hl, de
    djnz    _sdt_vmul
    srl     h
    rr      l
    srl     h
    rr      l
    srl     h
    rr      l
    srl     h
    rr      l
    ld      a, l
    jr      _sdt_vwr
_sdt_vzero:
    xor     a
    jr      _sdt_vwr
_sdt_vfull:
    ld      a, d
_sdt_vwr:
    or      #0xC0                   ; Center pan
    ld      e, a
    ld      c, SEQ_CH (ix)
    ld      a, (master_vol_15)
    or      a
    jr      z, _sdt_silent          ; A coin may have the channels turned up, see play_sfx
    pop     af
    call    start_adpcm_a
    jr      _sdt_hit
_sdt_silent:
    pop     af
_sdt_hit:

    ;; Atomically flag ADPCM-A drum hit (bit 1) for 68k beat visualizer telemetry
    ld      hl, #seq_hit_flags
    set     1, (hl)

    pop     hl
    pop     de
    pop     bc
    ret

;;; Stop sequenced song and silence FM, SSG, and reserved drum channels
seq_stop:
    call    seq_stop_quiet
    jp      timer_b_stop

seq_stop_quiet:
    push    bc
    push    de
    ld      a, (seq_active)
    or      a
    jr      z, _seq_stopq_done

    ld      a, (seq_ntracks)
    or      a
    jr      z, _seq_stopq_clear
    ld      b, a
    ld      ix, #seq_tracks
_seq_stopq_track:
    push    bc
    call    seq_note_off
    xor     a
    ld      SEQ_ACTIVE (ix), a
    ld      de, #SEQ_SIZE
    add     ix, de
    pop     bc
    djnz    _seq_stopq_track

_seq_stopq_clear:
    ;; Stop reserved drum channels cleanly and release reservation
    ld      a, (seq_drum_mask)
    or      a
    jr      z, _seq_stopq_nodrum
    or      #0x80
    ld      b, #REG_ADPCM_A_CTRL
    call    ym_write_b
    xor     a
    ld      (seq_drum_mask), a
_seq_stopq_nodrum:
    call    ssg_mute_all
    xor     a
    ld      (seq_active), a
    ld      (seq_paused), a
    ld      (seq_ntracks), a
_seq_stopq_done:
    pop     de
    pop     bc
    ret

;;; FM Note Table: Block|F-num-hi, F-num-lo for note indices 0..84 (C1..C8)
seq_note_table:
    .byte   0x04, 0xD3          ;   0: C1
    .byte   0x0A, 0x8E          ;   1: C+1
    .byte   0x0A, 0xB5          ;   2: D1
    .byte   0x0A, 0xDE          ;   3: D+1
    .byte   0x0B, 0x0A          ;   4: E1
    .byte   0x0B, 0x38          ;   5: F1
    .byte   0x0B, 0x69          ;   6: F+1
    .byte   0x0B, 0x9D          ;   7: G1
    .byte   0x0B, 0xD4          ;   8: G+1
    .byte   0x0C, 0x0E          ;   9: A1
    .byte   0x0C, 0x4C          ;  10: A+1
    .byte   0x0C, 0x8D          ;  11: B1
    .byte   0x0C, 0xD3          ;  12: C2
    .byte   0x12, 0x8E          ;  13: C+2
    .byte   0x12, 0xB5          ;  14: D2
    .byte   0x12, 0xDE          ;  15: D+2
    .byte   0x13, 0x0A          ;  16: E2
    .byte   0x13, 0x38          ;  17: F2
    .byte   0x13, 0x69          ;  18: F+2
    .byte   0x13, 0x9D          ;  19: G2
    .byte   0x13, 0xD4          ;  20: G+2
    .byte   0x14, 0x0E          ;  21: A2
    .byte   0x14, 0x4C          ;  22: A+2
    .byte   0x14, 0x8D          ;  23: B2
    .byte   0x14, 0xD3          ;  24: C3
    .byte   0x1A, 0x8E          ;  25: C+3
    .byte   0x1A, 0xB5          ;  26: D3
    .byte   0x1A, 0xDE          ;  27: D+3
    .byte   0x1B, 0x0A          ;  28: E3
    .byte   0x1B, 0x38          ;  29: F3
    .byte   0x1B, 0x69          ;  30: F+3
    .byte   0x1B, 0x9D          ;  31: G3
    .byte   0x1B, 0xD4          ;  32: G+3
    .byte   0x1C, 0x0E          ;  33: A3
    .byte   0x1C, 0x4C          ;  34: A+3
    .byte   0x1C, 0x8D          ;  35: B3
    .byte   0x1C, 0xD3          ;  36: C4
    .byte   0x22, 0x8E          ;  37: C+4
    .byte   0x22, 0xB5          ;  38: D4
    .byte   0x22, 0xDE          ;  39: D+4
    .byte   0x23, 0x0A          ;  40: E4
    .byte   0x23, 0x38          ;  41: F4
    .byte   0x23, 0x69          ;  42: F+4
    .byte   0x23, 0x9D          ;  43: G4
    .byte   0x23, 0xD4          ;  44: G+4
    .byte   0x24, 0x0E          ;  45: A4
    .byte   0x24, 0x4C          ;  46: A+4
    .byte   0x24, 0x8D          ;  47: B4
    .byte   0x24, 0xD3          ;  48: C5
    .byte   0x2A, 0x8E          ;  49: C+5
    .byte   0x2A, 0xB5          ;  50: D5
    .byte   0x2A, 0xDE          ;  51: D+5
    .byte   0x2B, 0x0A          ;  52: E5
    .byte   0x2B, 0x38          ;  53: F5
    .byte   0x2B, 0x69          ;  54: F+5
    .byte   0x2B, 0x9D          ;  55: G5
    .byte   0x2B, 0xD4          ;  56: G+5
    .byte   0x2C, 0x0E          ;  57: A5
    .byte   0x2C, 0x4C          ;  58: A+5
    .byte   0x2C, 0x8D          ;  59: B5
    .byte   0x2C, 0xD3          ;  60: C6
    .byte   0x32, 0x8E          ;  61: C+6
    .byte   0x32, 0xB5          ;  62: D6
    .byte   0x32, 0xDE          ;  63: D+6
    .byte   0x33, 0x0A          ;  64: E6
    .byte   0x33, 0x38          ;  65: F6
    .byte   0x33, 0x69          ;  66: F+6
    .byte   0x33, 0x9D          ;  67: G6
    .byte   0x33, 0xD4          ;  68: G+6
    .byte   0x34, 0x0E          ;  69: A6
    .byte   0x34, 0x4C          ;  70: A+6
    .byte   0x34, 0x8D          ;  71: B6
    .byte   0x34, 0xD3          ;  72: C7
    .byte   0x3A, 0x8E          ;  73: C+7
    .byte   0x3A, 0xB5          ;  74: D7
    .byte   0x3A, 0xDE          ;  75: D+7
    .byte   0x3B, 0x0A          ;  76: E7
    .byte   0x3B, 0x38          ;  77: F7
    .byte   0x3B, 0x69          ;  78: F+7
    .byte   0x3B, 0x9D          ;  79: G7
    .byte   0x3B, 0xD4          ;  80: G+7
    .byte   0x3C, 0x0E          ;  81: A7
    .byte   0x3C, 0x4C          ;  82: A+7
    .byte   0x3C, 0x8D          ;  83: B7
    .byte   0x3C, 0xD3          ;  84: C8

;;; SSG Note Table: 12-bit period (fine, coarse) for C1..C8 (125000 Hz / freq)
ssg_note_table:
    .byte   0xEE, 0x0E          ;   0: C1
    .byte   0x18, 0x0E          ;   1: C+1
    .byte   0x4D, 0x0D          ;   2: D1
    .byte   0x8E, 0x0C          ;   3: D+1
    .byte   0xDA, 0x0B          ;   4: E1
    .byte   0x2F, 0x0B          ;   5: F1
    .byte   0x8F, 0x0A          ;   6: F+1
    .byte   0xF7, 0x09          ;   7: G1
    .byte   0x68, 0x09          ;   8: G+1
    .byte   0xE1, 0x08          ;   9: A1
    .byte   0x61, 0x08          ;  10: A+1
    .byte   0xE9, 0x07          ;  11: B1
    .byte   0x77, 0x07          ;  12: C2
    .byte   0x0C, 0x07          ;  13: C+2
    .byte   0xA7, 0x06          ;  14: D2
    .byte   0x47, 0x06          ;  15: D+2
    .byte   0xED, 0x05          ;  16: E2
    .byte   0x98, 0x05          ;  17: F2
    .byte   0x47, 0x05          ;  18: F+2
    .byte   0xFC, 0x04          ;  19: G2
    .byte   0xB4, 0x04          ;  20: G+2
    .byte   0x70, 0x04          ;  21: A2
    .byte   0x31, 0x04          ;  22: A+2
    .byte   0xF4, 0x03          ;  23: B2
    .byte   0xBC, 0x03          ;  24: C3
    .byte   0x86, 0x03          ;  25: C+3
    .byte   0x53, 0x03          ;  26: D3
    .byte   0x24, 0x03          ;  27: D+3
    .byte   0xF6, 0x02          ;  28: E3
    .byte   0xCC, 0x02          ;  29: F3
    .byte   0xA4, 0x02          ;  30: F+3
    .byte   0x7E, 0x02          ;  31: G3
    .byte   0x5A, 0x02          ;  32: G+3
    .byte   0x38, 0x02          ;  33: A3
    .byte   0x18, 0x02          ;  34: A+3
    .byte   0xFA, 0x01          ;  35: B3
    .byte   0xDE, 0x01          ;  36: C4
    .byte   0xC3, 0x01          ;  37: C+4
    .byte   0xAA, 0x01          ;  38: D4
    .byte   0x92, 0x01          ;  39: D+4
    .byte   0x7B, 0x01          ;  40: E4
    .byte   0x66, 0x01          ;  41: F4
    .byte   0x52, 0x01          ;  42: F+4
    .byte   0x3F, 0x01          ;  43: G4
    .byte   0x2D, 0x01          ;  44: G+4
    .byte   0x1C, 0x01          ;  45: A4
    .byte   0x0C, 0x01          ;  46: A+4
    .byte   0xFD, 0x00          ;  47: B4
    .byte   0xEF, 0x00          ;  48: C5
    .byte   0xE1, 0x00          ;  49: C+5
    .byte   0xD5, 0x00          ;  50: D5
    .byte   0xC9, 0x00          ;  51: D+5
    .byte   0xBE, 0x00          ;  52: E5
    .byte   0xB3, 0x00          ;  53: F5
    .byte   0xA9, 0x00          ;  54: F+5
    .byte   0x9F, 0x00          ;  55: G5
    .byte   0x96, 0x00          ;  56: G+5
    .byte   0x8E, 0x00          ;  57: A5
    .byte   0x86, 0x00          ;  58: A+5
    .byte   0x7F, 0x00          ;  59: B5
    .byte   0x77, 0x00          ;  60: C6
    .byte   0x71, 0x00          ;  61: C+6
    .byte   0x6A, 0x00          ;  62: D6
    .byte   0x64, 0x00          ;  63: D+6
    .byte   0x5F, 0x00          ;  64: E6
    .byte   0x59, 0x00          ;  65: F6
    .byte   0x54, 0x00          ;  66: F+6
    .byte   0x50, 0x00          ;  67: G6
    .byte   0x4B, 0x00          ;  68: G+6
    .byte   0x47, 0x00          ;  69: A6
    .byte   0x43, 0x00          ;  70: A+6
    .byte   0x3F, 0x00          ;  71: B6
    .byte   0x3C, 0x00          ;  72: C7
    .byte   0x38, 0x00          ;  73: C+7
    .byte   0x35, 0x00          ;  74: D7
    .byte   0x32, 0x00          ;  75: D+7
    .byte   0x2F, 0x00          ;  76: E7
    .byte   0x2D, 0x00          ;  77: F7
    .byte   0x2A, 0x00          ;  78: F+7
    .byte   0x28, 0x00          ;  79: G7
    .byte   0x26, 0x00          ;  80: G+7
    .byte   0x24, 0x00          ;  81: A7
    .byte   0x22, 0x00          ;  82: A+7
    .byte   0x20, 0x00          ;  83: B7
    .byte   0x1E, 0x00          ;  84: C8

;;; === Patched Sample Tables (0x1800, seek=6144 in Makefiles) ===
;;; progear_assets.py writes 1792 bytes to audio-tables.bin:
;;;   0x1800..0x1BFF: sfx_table   (256 x 4 bytes)
;;;   0x1C00..0x1EFF: music_table (128 x 6 bytes)
    .org    0x1800

sfx_table::
    .ds     1024                ; 256 * 4 bytes

music_table::
    .ds     768                 ; 128 * 6 bytes

;;; === Z80 RAM Data Section (0xF800 - 0xFFEB) ===
    .area   _DATA

cmd_buf:
    .ds     CMD_BUF_SIZE
cmd_head:
    .ds     1
cmd_tail:
    .ds     1
cmd_state:
    .ds     1
cmd_op:
    .ds     1
cmd_arg1:
    .ds     1
nmi_expect_args:
    .ds     1
ack_seq:
    .ds     1

timer_ctrl:
    .ds     1
ssg_mixer:
    .ds     1

adpcm_a_busy:
    .ds     1
sfx_channels:
    .ds     6 * SFX_SIZE
sfx_age:
    .ds     1
seq_drum_mask:
    .ds     1

current_music:
    .ds     1
music_loop:
    .ds     1
music_paused:
    .ds     1
master_vol_15:
    .ds     1
master_volume:
    .ds     1
music_vol:
    .ds     1
fade_vol:
    .ds     1
eff_music_vol:
    .ds     1

fade_active:
    .ds     1
fade_frames:
    .ds     1
fade_remain:
    .ds     1
fade_start_v:
    .ds     1

seq_song:
    .ds     1
seq_active:
    .ds     1
seq_paused:
    .ds     1
seq_ntracks:
    .ds     1
seq_timer_b:
    .ds     1
seq_atten:
    .ds     1
seq_ssg_scale:
    .ds     1
seq_tmp_vol:
    .ds     1
seq_fm_filter:
    .ds     1
seq_beat_tick:
    .ds     1
seq_beat_num:
    .ds     1
seq_hit_flags:
    .ds     1
seq_fm_base_tl:
    .ds     16
seq_tracks:
    .ds     SEQ_MAX_TRACKS * SEQ_SIZE

fm_request:
    .ds     1
fm_active:
    .ds     1
fm_cur_port:
    .ds     1
fm_cur_note:
    .ds     1
fm_tracks:
    .ds     4 * TRK_SIZE
