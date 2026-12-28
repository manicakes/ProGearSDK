| This file is part of ProGearSDK.
| Copyright (c) 2024-2025 ProGearSDK contributors
| SPDX-License-Identifier: MIT

| crt0.s - NeoGeo 68000 startup code
| Minimal header based on wiki.neogeodev.org/index.php?title=68k_program_header

    .text
    .global _start
    .global NGWaitVBlank

| External interrupt handler pointers and frame counter (defined in ng_interrupt.c)
    .extern ng_vblank_handler
    .extern ng_vblank_upload
    .extern ng_timer_handler
    .extern ng_frame_count
    .extern ng_vblank_flag
    .extern ng_lag_count
    .extern ng_unattended_frames
    .extern ng_audio_pending
    .extern NGAudioUpdate
    .extern ng_lspcmode_shadow

| NeoCopper ASM raster command-list state (defined in ng_copper.c)
    .extern ng_copper_ptr
    .extern ng_copper_front
    .extern ng_copper_pending
    .extern ng_copper_primed
    .extern ng_copper_intro
    .extern ng_copper_vb_flags
    .extern ng_copper_paused

| System ROM interface (defined in ng_arcade.c, ng_bios.c and ng_save.c)
    .extern ng_soft_dips
    .extern ng_start_accept
    .extern ng_started
    .extern ng_coins
    .extern ng_coin_due
    .extern ng_system_io_late
    .extern ng_system_io_due
    .extern ng_save_start
    .extern NGArcadeEnd

| System ROM entry points and work RAM
    .equ    SYSTEM_INT1,       0xC00438
    .equ    SYSTEM_RETURN,     0xC00444
    .equ    SYSTEM_IO,         0xC0044A
    .equ    BIOS_SYSTEM_MODE,  0x10FD80
    .equ    BIOS_USER_REQUEST, 0x10FDAE
    .equ    BIOS_USER_MODE,    0x10FDAF
    .equ    BIOS_START_FLAG,   0x10FDB4
    .equ    BIOS_TITLE_MODE,   0x10FEC5

| Data section bounds (defined in link.ld)
    .extern __data_start
    .extern __data_end
    .extern __data_load

| BSS section bounds (defined in link.ld)
    .extern __bss_start
    .extern __bss_end

| ============================================================================
| 68000 Exception Vector Table (0x000000 - 0x0000FF)
| ============================================================================
    .org    0x000000

| The errors lead to the system ROM, or to the crash screen in debug builds: see
| link.ld and ng_crash.c.
_vectors:
    .long   0x0010F300          | 00: Initial SP
    .long   0x00C00402          | 04: Initial PC -> BIOS init
    .long   _fault_2            | 08: Bus error
    .long   _fault_3            | 0C: Address error
    .long   _fault_4            | 10: Illegal instruction
    .long   _fault_5            | 14: Division by zero
    .long   _fault_6            | 18: CHK instruction
    .long   _fault_7            | 1C: TRAPV instruction
    .long   _fault_8            | 20: Privilege violation
    .long   _fault_9            | 24: Trace
    .long   _fault_10           | 28: Line 1010 emulator
    .long   _fault_11           | 2C: Line 1111 emulator
    .long   0xFFFFFFFF          | 30: Reserved
    .long   0xFFFFFFFF          | 34: Reserved
    .long   0xFFFFFFFF          | 38: Reserved
    .long   _fault_15           | 3C: Uninitialized interrupt
    .long   0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF  | 40-4C
    .long   0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF  | 50-5C
    .long   _fault_24           | 60: Spurious interrupt
    .long   _vblank             | 64: Level 1 interrupt (VBlank)
    .long   _timer              | 68: Level 2 interrupt (Timer)
    .long   0x00000000          | 6C: Level 3 interrupt (unused)
    .long   0x00000000, 0x00000000, 0x00000000, 0x00000000  | 70-7C
    | 0x80-0xFF: Unused vectors (fill with zeros like ngdevkit)
    .rept   32
    .long   0x00000000
    .endr

| ============================================================================
| NeoGeo ROM Header
| ============================================================================
    .org    0x000100

    .ascii  "NEO-GEO"           | 0x100: Magic string
    .byte   0x00                | 0x107: Null terminator

    .org    0x000108
    .global ng_header_ngh
ng_header_ngh:
    .word   ng_game_ngh         | 0x108: NGH number, NEO_NGH from the Makefile (link option)
    .long   0x00100000          | 0x10A: P-ROM size, set by neo_cart.py
    .long   __save_start        | 0x10E: Work RAM that the system ROM keeps (ng_save.c)
    .word   __save_size         | 0x112: and its size, up to 4096 bytes

    .org    0x000114
    .byte   0x00                | 0x114: Boot logo: 0 = system ROM shows it, 1 = game, 2 = none
    .byte   0x01                | 0x115: Its tiles are 256-511
    .long   ng_soft_dips        | 0x116: Soft DIPs for Japan
    .long   ng_soft_dips        | 0x11A: for the USA
    .long   ng_soft_dips        | 0x11E: for Europe

    .org    0x000122
    jmp     _user.l             | 0x122: USER
    jmp     _player_start.l     | 0x128: PLAYER_START
    jmp     _demo_end.l         | 0x12E: DEMO_END
    jmp     _coin_sound.l       | 0x134: COIN_SOUND

| ============================================================================
| Security Code Pointer and Code (from wiki minimal example)
| ============================================================================
    .org    0x000182

    .long   _scode              | 0x182: Pointer to security code

_scode:
    .long   0x76004A6D, 0x0A146600, 0x003C206D, 0x0A043E2D
    .long   0x0A0813C0, 0x00300001, 0x32100C01, 0x00FF671A
    .long   0x30280002, 0xB02D0ACE, 0x66103028, 0x0004B02D
    .long   0x0ACF6606, 0xB22D0AD0, 0x67085088, 0x51CFFFD4
    .long   0x36074E75, 0x206D0A04, 0x3E2D0A08, 0x3210E049
    .long   0x0C0100FF, 0x671A3010, 0xB02D0ACE, 0x66123028
    .long   0x0002E048, 0xB02D0ACF, 0x6606B22D, 0x0AD06708
    .long   0x588851CF, 0xFFD83607
    .word   0x4E75

| ============================================================================
| USER - The system ROM jumps here with a request:
|   0  Set up new save data. MVS: once per cabinet, AES: at every start
|   1  Show the game's own boot logo (only if the header asks for it)
|   2  Run the attract mode, or simply the game
|   3  Show the title screen, a coin was inserted (MVS)
| It gets control back through SYSTEM_RETURN.
| ============================================================================
_user:
    move.w  #0x2700, %sr
    lea     0x10F300, %sp
    move.b  %d0, 0x300001       | Kick watchdog

    | Copy initialized data from ROM to RAM
    lea     __data_load, %a0    | Source (ROM)
    lea     __data_start, %a1   | Destination (RAM)
    lea     __data_end, %a2     | End marker
    bra.s   1f
0:  move.l  (%a0)+, (%a1)+
1:  cmp.l   %a1, %a2
    bhi.s   0b

    | Clear BSS section (zero-initialized data)
    lea     __bss_start, %a0
    lea     __bss_end, %a1
    bra.s   3f
2:  clr.l   (%a0)+
3:  cmp.l   %a0, %a1
    bhi.s   2b

    cmp.b   #1, BIOS_USER_REQUEST
    beq.s   _to_system
    bhi.s   _run

    clr.b   BIOS_USER_MODE
    pea     1.w                 | New save data
    jsr     ng_save_start
_to_system:
    jmp     SYSTEM_RETURN.l

_run:
    clr.l   -(%sp)              | Keep the save data if it is valid
    jsr     ng_save_start
    addq.l  #4, %sp
    cmp.b   #3, BIOS_USER_REQUEST
    bne.s   1f
    move.b  #1, BIOS_TITLE_MODE | Do not ask for the title twice
1:  move.b  #2, BIOS_USER_MODE  | No interruptions, unless NGArcadeSetMode() allows them
    bset    #7, BIOS_SYSTEM_MODE | VBlank is ours
    move.w  #7, 0x3C000C        | Forget interrupts from before
    move.w  #0x2000, %sr        | Enable interrupts
    jsr     main
    jmp     NGArcadeEnd         | The game is over

| ============================================================================
| Subroutines that SYSTEM_IO calls. They only take notes, see ng_arcade.c.
| ============================================================================

| BIOS_START_FLAG holds the players who pressed start and can pay. Those left in
| it on return have started: the system ROM takes their credits.
_player_start:
    movem.l %d0-%d1, -(%sp)
    move.b  BIOS_START_FLAG, %d0
    and.b   #0x0F, %d0
    and.b   ng_start_accept, %d0
    move.b  %d0, BIOS_START_FLAG
    beq.s   1f
    tst.b   ng_start_accept
    bpl.s   0f
    move.b  %d0, %d1            | NG_ARCADE_ONE: only the first of them,
    neg.b   %d1
    and.b   %d1, %d0
    move.b  %d0, BIOS_START_FLAG
    clr.b   ng_start_accept     | and nobody after that
0:  or.b    %d0, ng_started
    move.b  #2, BIOS_USER_MODE  | From now on this is a game
1:  movem.l (%sp)+, %d0-%d1
    rts

_coin_sound:
    addq.b  #1, ng_coins
    st      ng_coin_due
_demo_end:                      | Everything worth keeping has been committed already
    rts

| ============================================================================
| void ng_bios_call(u32 address) - The system ROM does not save any registers
| ============================================================================
    .global ng_bios_call
ng_bios_call:
    movem.l %d2-%d7/%a2-%a6, -(%sp)
    move.l  48(%sp), %a0
    jsr     (%a0)
    movem.l (%sp)+, %d2-%d7/%a2-%a6
    rts

| ============================================================================
| VBlank Interrupt Handler
| Must check BIOS system mode and call BIOS VBlank processing
| ============================================================================
_vblank:
    movem.l %d0-%d1/%a0-%a1, -(%sp)  | Save registers
    btst    #7, BIOS_SYSTEM_MODE
    bne.s   1f                  | If set, handle it ourselves
    movem.l (%sp)+, %d0-%d1/%a0-%a1  | Restore registers
    jmp     SYSTEM_INT1.l       | Let BIOS handle VBlank
1:
    move.w  #4, 0x3C000C        | Acknowledge VBlank interrupt
    addq.l  #1, ng_frame_count  | Increment 32-bit VBlank frame counter
    move.b  #1, ng_vblank_flag  | Set vblank flag for NGWaitVBlank

    | Kick the watchdog while the program is alive: a hung game must reset
    addq.b  #1, ng_unattended_frames
    bcs.s   2f                  | 256 frames without NGWaitVBlank or NGWatchdogKick
    move.b  %d0, 0x300001
    bra.s   3f
2:  subq.b  #1, ng_unattended_frames
3:
    | NeoCopper: take over a new list and start it
    tst.b   ng_copper_paused
    bne.w   _vb_copper_done
    move.l  ng_copper_pending, %d0
    beq.s   1f
    move.l  %d0, ng_copper_front
    clr.l   ng_copper_pending
1:  move.l  ng_copper_front, %d1
    beq.w   _vb_copper_done
    move.b  ng_copper_vb_flags, %d0
    btst    #0, %d0
    beq.s   1f
    move.b  %d0, 0x3A001F       | Reset Palette Bank 0 for top of frame
1:  btst    #1, %d0
    beq.s   1f
    move.b  %d0, 0x3A0001       | Reset hardware shadow OFF for top of frame
1:
    lea     0x3C0006, %a1
    tst.l   ng_copper_ptr       | Did the last list come to its end?
    bne.s   1f
    tst.b   ng_copper_primed
    bne.s   2f                  | Yes: the LSPC loads the timer by itself
1:  clr.w   2(%a1)              | A timer without a wait would interrupt all the time,
    move.w  ng_copper_intro, 4(%a1)  | so set one before switching it on
    move.w  ng_lspcmode_shadow, %d0
    or.w    #0x00F0, %d0
    move.w  %d0, (%a1)          | Load the timer when TIMER_LOW is written
    move.w  ng_copper_intro, 4(%a1)
    and.w   #0xFFDF, %d0
    move.w  %d0, (%a1)          | From now on writes only set the next wait
    move.w  %d0, ng_lspcmode_shadow
2:  move.w  #2, 6(%a1)          | Clear any stale timer interrupt
    clr.b   ng_copper_primed
    move.l  %d1, ng_copper_ptr
_vb_copper_done:

    | An engine that works ahead has a finished picture here
    move.l  ng_vblank_upload, %d0
    beq.s   1f
    move.l  %d0, %a0
    jsr     (%a0)
1:
    | Check for custom VBlank handler
    move.l  ng_vblank_handler, %a0
    cmp.l   #0, %a0
    beq.s   2f                  | No custom handler
    jsr     (%a0)               | Call custom handler
2:
    | Let the system ROM look at coins and start buttons. The engine wants VBlank
    | for its uploads: if it waits for them, it calls NGBiosSystemIO() afterwards.
    tst.b   ng_system_io_late
    beq.s   3f
    tst.b   _waiting
    beq.s   3f
    tst.b   ng_system_io_due    | Not done since last time: do it here
    bne.s   3f
    st      ng_system_io_due
    bra.s   4f
3:  clr.b   ng_system_io_due
    movem.l %d2-%d7/%a2-%a6, -(%sp)
    jsr     SYSTEM_IO.l
    movem.l (%sp)+, %d2-%d7/%a2-%a6
4:
    movem.l (%sp)+, %d0-%d1/%a0-%a1  | Restore registers
    rte

    .lcomm  _waiting, 1         | NGWaitVBlank is waiting

| ============================================================================
| Timer Interrupt Handler
| Used for raster effects (mid-frame register changes)
| ============================================================================
_timer:
    | The time up to the first write is part of LATENCY_TICKS in ng_copper.c
    movem.l %d0/%a0-%a1, -(%sp)
    move.w  #2, 0x3C000C        | Acknowledge timer interrupt

    | Fast path: NeoCopper bare-metal command-list interpreter
    move.l  ng_copper_ptr, %d0
    beq.s   _timer_c_handler
    move.l  %d0, %a0

    | A command is: long bus address, word value, word wait. VRAM addresses are
    | marked with the top bit.
_copper_loop:
    move.l  (%a0)+, %d0
    bmi.s   _copper_vram
    beq.s   _copper_end
    move.l  %d0, %a1
    move.w  (%a0)+, (%a1)
    move.w  (%a0)+, %d0
    beq.s   _copper_loop        | No wait: next command for the same line

_copper_wait:
    | The timer already counts the wait up to the next group. Set the one after.
    move.w  %d0, 0x3C000A
    move.l  %a0, ng_copper_ptr
    movem.l (%sp)+, %d0/%a0-%a1
    rte

_copper_vram:
    lea     0x3C0000, %a1
    move.w  %d0, (%a1)+         | VRAMADDR
    move.w  (%a0)+, (%a1)       | VRAMDATA
    move.w  (%a0)+, %d0
    beq.s   _copper_loop
    bra.s   _copper_wait

_copper_end:
    clr.l   ng_copper_ptr
    lea     0x3C0006, %a1
    move.w  ng_lspcmode_shadow, %d0
    or.w    #0x00F0, %d0
    move.w  %d0, (%a1)
    move.w  #0x00FF, 2(%a1)     | Nothing more in this picture
    move.w  %d0, 4(%a1)
    and.w   #0xFFDF, %d0
    move.w  %d0, (%a1)
    clr.w   2(%a1)              | The LSPC loads this when VBlank starts, so that
    move.w  ng_copper_intro, 4(%a1)  | every picture starts at exactly the same time
    st      ng_copper_primed
    movem.l (%sp)+, %d0/%a0-%a1
    rte

_timer_c_handler:
    | Check for custom C Timer handler
    move.l  ng_timer_handler, %a0
    cmp.l   #0, %a0
    beq.s   1f                  | No custom handler
    move.l  %d1, -(%sp)         | The last one that C functions may change
    jsr     (%a0)               | Call custom handler
    move.l  (%sp)+, %d1
1:
    movem.l (%sp)+, %d0/%a0-%a1
    rte

| ============================================================================
| NGWaitVBlank - Wait for the start of the next vertical blank
|
| A flag that is already set on entry belongs to a VBlank that has passed: the
| frame took too long. Returning at once would start the VRAM commit somewhere
| in the visible picture, so count the lag and wait for a fresh VBlank.
| ============================================================================
NGWaitVBlank:
    clr.b   ng_unattended_frames
    tst.b   ng_vblank_flag
    beq.s   1f
    addq.l  #1, ng_lag_count
    clr.b   ng_vblank_flag
1:  st      _waiting
1:  tst.b   ng_vblank_flag      | Set by _vblank
    bne.s   2f
    tst.b   ng_audio_pending    | Meanwhile, send sound commands
    beq.s   1b
    jsr     NGAudioUpdate
    bra.s   1b
2:  clr.b   ng_vblank_flag
    clr.b   _waiting
    rts

| ============================================================================
| Startup loop (if reset hits here, just kick watchdog)
| ============================================================================
_start:
1:  move.b  %d0, 0x300001
    bra.s   1b

    .end
