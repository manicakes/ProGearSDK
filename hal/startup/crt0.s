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
    .extern ng_timer_handler
    .extern ng_frame_count
    .extern ng_vblank_flag
    .extern ng_lag_count
    .extern ng_lspcmode_shadow

| NeoCopper ASM raster command-list state (defined in ng_copper.c)
    .extern ng_copper_ptr
    .extern ng_copper_front
    .extern ng_copper_pending
    .extern ng_copper_start_ticks
    .extern ng_copper_vb_flags
    .extern ng_copper_paused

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

_vectors:
    .long   0x0010F300          | 00: Initial SP
    .long   0x00C00402          | 04: Initial PC -> BIOS init
    .long   0x00C00408          | 08: Bus error -> BIOS
    .long   0x00C0040E          | 0C: Address error -> BIOS
    .long   0x00C00414          | 10: Illegal instruction -> BIOS
    .long   0x00C0041A          | 14: Division by zero -> BIOS
    .long   0x00C0041A          | 18: CHK instruction -> BIOS
    .long   0x00C0041A          | 1C: TRAPV instruction -> BIOS
    .long   0x00C0041A          | 20: Privilege violation -> BIOS
    .long   0x00C00420          | 24: Trace -> BIOS
    .long   0x00C00426          | 28: Line 1010 emulator -> BIOS
    .long   0x00C00426          | 2C: Line 1111 emulator -> BIOS
    .long   0xFFFFFFFF          | 30: Reserved
    .long   0xFFFFFFFF          | 34: Reserved
    .long   0xFFFFFFFF          | 38: Reserved
    .long   0x00C0042C          | 3C: Uninitialized interrupt -> BIOS
    .long   0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF  | 40-4C
    .long   0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF  | 50-5C
    .long   0x00C00432          | 60: Spurious interrupt -> BIOS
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
    .word   0x0539              | 0x108: NGH number (must be > 0)
    .word   0x0010              | 0x10A: Program bank size (16 = 1MB)
    .long   0x00100000          | 0x10C: Program ROM size
    .long   0x00000000          | 0x110: Reserved

    .org    0x000114
    | Eyecatcher config: dd swab swaps these bytes, then MAME unswaps on load,
    | so BIOS sees exactly what we write here.
    .byte   0x00                | Eye catcher animation (0=cart, 1=BIOS, 2=skip)
    .byte   0x01                | Eye catcher sprite bank (bank 1 = tiles 256-319)
    .long   _ings_name          | 0x116: Pointer to JP soft DIPs
    .long   _ings_name          | 0x11A: Pointer to US soft DIPs
    .long   _ings_name          | 0x11E: Pointer to EU soft DIPs

    .org    0x000122
    jmp     _user_init.l        | 0x122: USER entry point
    jmp     _dummy_rts.l        | 0x128: PLAYER_START
    jmp     _dummy_rts.l        | 0x12E: DEMO
    jmp     _dummy_rts.l        | 0x134: COIN_SOUND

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
| USER_INIT - Called by BIOS at startup
| Just call main() directly - it will loop forever
| ============================================================================
_user_init:
    move.b  %d0, 0x300001       | Kick watchdog

    | Copy initialized data from ROM to RAM
    lea     __data_load, %a0    | Source (ROM)
    lea     __data_start, %a1   | Destination (RAM)
    lea     __data_end, %a2     | End marker
    cmp.l   %a1, %a2
    beq.s   1f                  | Skip if .data is empty
0:  move.l  (%a0)+, (%a1)+
    cmp.l   %a1, %a2
    bhi.s   0b
1:
    | Clear BSS section (zero-initialized data)
    lea     __bss_start, %a0
    lea     __bss_end, %a1
    cmp.l   %a0, %a1
    beq.s   3f                  | Skip if BSS is empty
2:  clr.l   (%a0)+
    cmp.l   %a0, %a1
    bhi.s   2b
3:
    bset    #7, 0x10FD80        | Set bit 7 of BIOS_SYSTEM_MODE (game has control)
    move.w  #0x2000, %sr        | Enable interrupts
    jmp     main                | Jump to main (never returns)

| ============================================================================
| VBlank Interrupt Handler
| Must check BIOS system mode and call BIOS VBlank processing
| ============================================================================
_vblank:
    movem.l %d0-%d1/%a0-%a1, -(%sp)  | Save registers
    btst    #7, 0x10FD80        | Check bit 7 of BIOS_SYSTEM_MODE
    bne.s   1f                  | If set, handle it ourselves
    movem.l (%sp)+, %d0-%d1/%a0-%a1  | Restore registers
    jmp     0xC00438.l          | Let BIOS handle VBlank
1:
    move.w  #4, 0x3C000C        | Acknowledge VBlank interrupt
    move.b  %d0, 0x300001       | Kick watchdog
    addq.l  #1, ng_frame_count  | Increment 32-bit VBlank frame counter
    move.b  #1, ng_vblank_flag        | Set vblank flag for NGWaitVBlank

    | NeoCopper VBlank double-buffer swap, hardware auto-reset, and zero-drift RELOAD_ZERO arm
    tst.b   ng_copper_paused
    bne.w   _vb_copper_done
    move.l  ng_copper_pending, %a0
    cmp.l   #0, %a0
    beq.s   _vb_copper_no_swap
    move.l  %a0, ng_copper_front
    clr.l   ng_copper_pending
_vb_copper_no_swap:
    move.l  ng_copper_front, %a0
    cmp.l   #0, %a0
    beq.w   _vb_copper_done
    move.b  ng_copper_vb_flags, %d0
    btst    #0, %d0
    beq.s   _vb_copper_no_pb
    move.b  %d0, 0x3A001F       | Reset Palette Bank 0 for top of frame
_vb_copper_no_pb:
    btst    #1, %d0
    beq.s   _vb_copper_no_sh
    move.b  %d0, 0x3A0001       | Reset hardware shadow OFF for top of frame
_vb_copper_no_sh:
    move.w  #2, 0x3C000C        | Clear any stale Timer IRQ from previous frame!
    move.l  %a0, ng_copper_ptr
    | Arm initial start countdown using RELOAD_WRITE, then switch to RELOAD_ZERO
    move.w  ng_lspcmode_shadow, %d0
    and.w   #0xFF0F, %d0
    or.w    #0x0030, %d0        | ENABLE (0x10) | RELOAD_WRITE (0x20)
    move.w  %d0, 0x3C0006
    move.l  ng_copper_start_ticks, %d1
    lea     0x3C0008, %a1
    swap    %d1
    move.w  %d1, (%a1)+         | TIMER_HIGH
    swap    %d1
    move.w  %d1, (%a1)          | TIMER_LOW (triggers immediate start countdown)
    | Switch to hardware RELOAD_ZERO (0x90) so next TIMER_LOW write ONLY loads latch
    and.w   #0xFF0F, %d0
    or.w    #0x0090, %d0        | ENABLE (0x10) | RELOAD_ZERO (0x80)
    move.w  %d0, 0x3C0006
    move.w  %d0, ng_lspcmode_shadow
    | Preload Group 0's wait into RELOAD_ZERO latch (auto-reloaded at exact tick 0!)
    move.l  %a0, %a1
_vb_copper_peek:
    tst.w   (%a1)               | OP_END?
    beq.s   _vb_copper_nowait
    move.w  6(%a1), %d0
    addq.l  #8, %a1
    tst.w   %d0
    beq.s   _vb_copper_peek
    lea     0x3C0008, %a1
    move.w  #0, (%a1)+          | TIMER_HIGH = 0
    move.w  %d0, (%a1)          | TIMER_LOW = Group 0 wait (latch only)
    bra.s   _vb_copper_done
_vb_copper_nowait:
    lea     0x3C0008, %a1
    move.w  #0x00FF, (%a1)+     | Single-group list: harmless long latch until _copper_end
    move.w  #0xFFFF, (%a1)
_vb_copper_done:

    | Check for custom VBlank handler
    move.l  ng_vblank_handler, %a0
    cmp.l   #0, %a0
    beq.s   2f                  | No custom handler
    jsr     (%a0)               | Call custom handler
2:
    movem.l (%sp)+, %d0-%d1/%a0-%a1  | Restore registers
    rte

| ============================================================================
| Timer Interrupt Handler
| Used for raster effects (mid-frame register changes)
| ============================================================================
_timer:
    movem.l %d0-%d1/%a0-%a1, -(%sp)  | Save registers
    move.w  #2, 0x3C000C        | Acknowledge timer interrupt
    move.b  %d0, 0x300001       | Kick watchdog (prevent reset)

    | Fast path: NeoCopper bare-metal command-list interpreter
    move.l  ng_copper_ptr, %a0
    cmp.l   #0, %a0
    beq.w   _timer_c_handler

_copper_loop:
    move.w  (%a0)+, %d0         | op (0=END, 1=VRAM, 2=PAL, 3=PALBANK, 4=SHADOW, 5=WAIT)
    beq.w   _copper_end
    move.w  (%a0)+, %d1         | addr (VRAM addr or Palette byte offset 0..0x1FFE)
    cmp.w   #1, %d0
    beq.s   _copper_vram
    cmp.w   #2, %d0
    beq.s   _copper_pal
    cmp.w   #3, %d0
    beq.s   _copper_palbank
    cmp.w   #4, %d0
    beq.s   _copper_shadow
    addq.l  #2, %a0             | OP_WAIT: skip val word
    bra.s   _copper_next

_copper_vram:
    lea     0x3C0000, %a1
    move.w  %d1, (%a1)          | VRAMADDR = addr
    move.w  (%a0)+, 2(%a1)      | VRAMDATA = val
    bra.s   _copper_next

_copper_pal:
    lea     0x400000, %a1
    move.w  (%a0)+, (%a1, %d1.w) | Palette RAM[addr] = val (addr in 0..0x1FFE)
    bra.s   _copper_next

_copper_palbank:
    tst.w   (%a0)+
    beq.s   1f
    move.b  %d0, 0x3A000F       | NG_REG_PALBANK1
    bra.s   _copper_next
1:  move.b  %d0, 0x3A001F       | NG_REG_PALBANK0
    bra.s   _copper_next

_copper_shadow:
    tst.w   (%a0)+
    beq.s   1f
    move.b  %d0, 0x3A0011       | NG_REG_SHADOW
    bra.s   _copper_next
1:  move.b  %d0, 0x3A0001       | NG_REG_NOSHADOW
    | Fall through directly to _copper_next

_copper_next:
    move.w  (%a0)+, %d0         | wait ticks (0 = execute next op on same scanline!)
    beq.s   _copper_loop
    move.l  %a0, ng_copper_ptr
    | Hardware RELOAD_ZERO already loaded current hop's counter at tick 0;
    | peek ahead and load the NEXT hop's wait into the hardware reload latch.
    move.l  %a0, %a1
_copper_peek:
    tst.w   (%a1)               | OP_END?
    beq.s   _copper_peek_end
    move.w  6(%a1), %d0
    addq.l  #8, %a1
    tst.w   %d0
    beq.s   _copper_peek
    lea     0x3C0008, %a1
    move.w  #0, (%a1)+          | TIMER_HIGH = 0
    move.w  %d0, (%a1)          | TIMER_LOW = next hop wait (latch only!)
    movem.l (%sp)+, %d0-%d1/%a0-%a1
    rte
_copper_peek_end:
    lea     0x3C0008, %a1
    move.w  #0x00FF, (%a1)+     | Next group is final group; long latch until _copper_end
    move.w  #0xFFFF, (%a1)
    movem.l (%sp)+, %d0-%d1/%a0-%a1
    rte

_copper_end:
    clr.l   ng_copper_ptr
    move.w  ng_lspcmode_shadow, %d0
    and.w   #0xFF0F, %d0        | Disable timer cleanly until next VBlank
    move.w  %d0, ng_lspcmode_shadow
    move.w  %d0, 0x3C0006
    move.w  #2, 0x3C000C
    movem.l (%sp)+, %d0-%d1/%a0-%a1
    rte

_timer_c_handler:
    | Check for custom C Timer handler
    move.l  ng_timer_handler, %a0
    cmp.l   #0, %a0
    beq.s   1f                  | No custom handler
    jsr     (%a0)               | Call custom handler
1:
    movem.l (%sp)+, %d0-%d1/%a0-%a1  | Restore registers
    rte

| ============================================================================
| NGWaitVBlank - Wait for the start of the next vertical blank
|
| A flag that is already set on entry belongs to a VBlank that has passed: the
| frame took too long. Returning at once would start the VRAM commit somewhere
| in the visible picture, so count the lag and wait for a fresh VBlank.
| ============================================================================
NGWaitVBlank:
    move.b  %d0, 0x300001       | Kick watchdog
    tst.b   ng_vblank_flag
    beq.s   1f
    addq.l  #1, ng_lag_count
    clr.b   ng_vblank_flag
1:  tst.b   ng_vblank_flag      | Set by _vblank
    beq.s   1b
    clr.b   ng_vblank_flag
    rts

| ============================================================================
| Dummy handler for unused BIOS callbacks - must return via BIOS
| ============================================================================
_dummy_rts:
    jmp     0xC00444.l          | Return to BIOS system

| ============================================================================
| Startup loop (if reset hits here, just kick watchdog)
| ============================================================================
_start:
1:  move.b  %d0, 0x300001
    bra.s   1b

| ============================================================================
| ROM name for soft DIPs (16 bytes + padding)
| ============================================================================
_ings_name:
    .ascii  "PROGEARSDK      "  | 16 chars ROM name
    .long   0xFFFFFFFF          | Padding
    .long   0xFFFFFFFF
    .long   0x00000000
    .long   0x00000000
    .long   0x00000000
    .long   0x00000000

    .end
