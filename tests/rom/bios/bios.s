| Stub NeoGeo system ROM for automated tests
|
| Does the minimum a cartridge depends on: clears memory, maps the cartridge's
| vectors and fix tiles, and jumps to its USER entry. It is written from public
| documentation and contains no SNK code.
|
| Any 68000 fault stores a register dump and the marker 0xDEAD, which rt.lua
| turns into a CRASH report.

    .equ    WATCHDOG,       0x300001
    .equ    BIOS_VBL_FLAG,  0x10FD80
    .equ    BIOS_MVS_FLAG,  0x10FD82
    .equ    BIOS_COUNTRY,   0x10FD83
    .equ    BIOS_USER_REQ,  0x10FDAE
    .equ    STACK,          0x10F300
    .equ    DUMP_REGS,      0x10FF80
    .equ    DUMP_PC,        0x10FFE0
    .equ    DUMP_SR,        0x10FFE4
    .equ    DUMP_ADDRESS,   0x10FFF0
    .equ    DUMP_MARK,      0x10FFF4
    .equ    SYSTEM_IO_CALLS, 0x10FFF8

    .text
    .org    0
    .long   STACK, 0x00C00402
    .rept   62
    .long   0x00C00300
    .endr

    .org    0x300
crash:
    move.w  #0x2700, %sr
    movem.l %d0-%d7/%a0-%a7, DUMP_REGS
    move.l  2(%sp), DUMP_ADDRESS    | Group 0 frame: access address
    move.l  10(%sp), DUMP_PC
    move.w  8(%sp), DUMP_SR
    move.w  #0xDEAD, DUMP_MARK
1:  move.b  %d0, WATCHDOG
    bra.s   1b

    .macro  entry address, target
    .org    \address
    jmp     \target
    .endm

    entry   0x402, reset
    entry   0x408, crash            | Bus error
    entry   0x40E, crash            | Address error
    entry   0x414, crash            | Illegal instruction
    entry   0x41A, crash            | Divide by zero, CHK, TRAPV, privilege
    entry   0x420, crash            | Trace
    entry   0x426, crash            | Line A and line F
    entry   0x42C, crash            | Uninitialized interrupt
    entry   0x432, crash            | Spurious interrupt
    entry   0x438, system_int1
    entry   0x444, system_return
    entry   0x44A, system_io

    .org    0x600
reset:
    move.w  #0x2700, %sr
    move.b  %d0, WATCHDOG
    lea     0x100000, %a0           | Clear work RAM
    move.w  #0x3FFF, %d1
1:  clr.l   (%a0)+
    move.b  %d0, WATCHDOG
    dbf     %d1, 1b

    move.b  %d0, 0x3A0013           | Cartridge vectors
    move.b  %d0, 0x3A001B           | Cartridge fix tiles and Z80 program
    move.b  %d0, 0x3A0001           | Shadow off
    move.b  %d0, 0x3A001F           | Palette bank 0
    move.w  #0, 0x3C0006            | Timer off
    move.w  #7, 0x3C000C            | Acknowledge all interrupts

    move.w  #0, 0x3C0000            | Clear VRAM
    move.w  #1, 0x3C0004
    move.w  #0x87FF, %d1
2:  move.w  #0, 0x3C0002
    move.b  %d0, WATCHDOG
    dbf     %d1, 2b

    move.l  #0x1000, %d2            | Give the Z80 time to start
3:  move.b  %d0, WATCHDOG
    subq.l  #1, %d2
    bne.s   3b

    move.b  #0x80, BIOS_MVS_FLAG
    move.b  #2, BIOS_COUNTRY
    move.b  #2, BIOS_USER_REQ       | Demo request
    lea     STACK, %sp
    jmp     0x122.l                 | USER

system_int1:
    move.w  #4, 0x3C000C
    move.b  %d0, WATCHDOG
    rte

system_return:
    move.b  %d0, WATCHDOG
    bra.s   system_return

system_io:
    addq.w  #1, SYSTEM_IO_CALLS
    rts

    .org    0x1FFFC
    .long   0
