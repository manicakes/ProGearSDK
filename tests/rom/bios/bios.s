| Stub NeoGeo system ROM for automated tests
|
| Does what a cartridge depends on: clears memory, maps the cartridge's vectors
| and fix tiles, and jumps to its USER entry with the requests of an arcade
| system. It keeps the cartridge's save data in backup RAM, handles credits and
| memory card saves, and like the real one it saves no registers. Between two
| runs of the game it spoils the work RAM. It is written from public
| documentation and contains no SNK code.
|
| There are no real coins or cards: a test writes to STUB_INPUT, and the "card" is
| a part of the backup RAM.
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
    .equ    STUB_INPUT,     0x10FFEC    | Test: bit 0 coin, 1 start P1, 2 start P2
    .equ    STUB_RETURNS,   0x10FFED    | Number of SYSTEM_RETURN calls

    .equ    BIOS_GAME_DIP,  0x10FD84
    .equ    BIOS_USER_MODE, 0x10FDAF
    .equ    BIOS_CREDIT_DEC, 0x10FDB0
    .equ    BIOS_START_FLAG, 0x10FDB4
    .equ    BIOS_PLAYER_MOD, 0x10FDB6
    .equ    BIOS_CARD_COMMAND, 0x10FDC4
    .equ    BIOS_CARD_ANSWER, 0x10FDC6
    .equ    BIOS_CARD_START, 0x10FDC8
    .equ    BIOS_CARD_SIZE, 0x10FDCC
    .equ    BIOS_CARD_SUB,  0x10FDD0
    .equ    BIOS_CALENDAR,  0x10FDD2

    .equ    SRAM_LOCK,      0x3A000D
    .equ    SRAM_UNLOCK,    0x3A001D
    .equ    CREDITS,        0xD00034
    .equ    GAME_BLOCK,     0xD00320
    .equ    CARD_FORMATTED, 0xD0C000    | 0xCA2D
    .equ    CARD_SAVES,     0xD08000    | 0x400 each: 0xCA2D, data

    .equ    HEADER_BLOCK,   0x10E       | Cartridge header
    .equ    HEADER_SIZE,    0x112
    .equ    HEADER_DIPS,    0x11E
    .equ    USER,           0x122
    .equ    PLAYER_START,   0x128
    .equ    DEMO_END,       0x12E
    .equ    COIN_SOUND,     0x134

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
    entry   0x450, credit_check
    entry   0x456, credit_down
    entry   0x45C, read_calendar
    entry   0x468, card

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

    move.l  HEADER_DIPS.l, %a0      | Soft DIPs: the game's defaults
    lea     16(%a0), %a0
    lea     BIOS_GAME_DIP, %a1
    moveq   #5, %d1
4:  move.b  (%a0)+, (%a1)+          | Times and counts
    dbf     %d1, 4b
    moveq   #9, %d1
5:  move.b  (%a0)+, %d0             | Choices: default in the upper half
    lsr.b   #4, %d0
    move.b  %d0, (%a1)+
    dbf     %d1, 5b

    clr.b   BIOS_USER_REQ           | Set up new save data
    lea     STACK, %sp
    jmp     USER.l

system_int1:
    move.w  #4, 0x3C000C
    move.b  %d0, WATCHDOG
    rte

| The game gives control back: keep its data, and start it again
system_return:
    addq.b  #1, STUB_RETURNS
    moveq   #2, %d7                 | Attract mode
    tst.b   CREDITS
    beq.s   restart
    moveq   #3, %d7                 | Title
restart:
    move.w  #0x2700, %sr
    lea     STACK, %sp
    move.b  %d0, WATCHDOG

    move.l  HEADER_BLOCK.l, %a0
    lea     GAME_BLOCK, %a1
    bsr.s   copy_block

    lea     0x100000, %a0           | Nothing else in work RAM survives
    move.w  #0x3CBF, %d1
1:  move.l  #0xA5A5A5A5, (%a0)+
    move.b  %d0, WATCHDOG
    dbf     %d1, 1b

    lea     GAME_BLOCK, %a0
    move.l  HEADER_BLOCK.l, %a1
    bsr.s   copy_block
    clr.l   BIOS_PLAYER_MOD
    clr.b   BIOS_START_FLAG
    move.b  %d7, BIOS_USER_REQ
    jmp     USER.l

copy_block:                         | From %a0 to %a1
    move.w  HEADER_SIZE.l, %d1
    move.b  %d0, SRAM_UNLOCK
    bra.s   2f
1:  move.b  (%a0)+, (%a1)+
2:  dbf     %d1, 1b
    move.b  %d0, SRAM_LOCK
    rts

system_io:
    addq.w  #1, SYSTEM_IO_CALLS
    move.b  STUB_INPUT, %d7
    clr.b   STUB_INPUT

    btst    #0, %d7
    beq.s   1f
    move.b  %d0, SRAM_UNLOCK
    addq.b  #1, CREDITS
    move.b  %d0, SRAM_LOCK
    jsr     COIN_SOUND.l
    cmp.b   #1, BIOS_USER_MODE
    bne.s   1f
    jsr     DEMO_END.l
    moveq   #3, %d7
    bra     restart
1:
    lsr.b   #1, %d7                 | Players who press start,
    moveq   #0, %d6
    lea     BIOS_PLAYER_MOD, %a5
2:  btst    %d6, %d7
    beq.s   3f
    cmp.b   #1, (%a5)               | who do not play already,
    bne.s   4f
3:  bclr    %d6, %d7
4:  addq.l  #1, %a5
    addq.b  #1, %d6
    cmp.b   #2, %d6
    bne.s   2b
    tst.b   %d7
    beq     trash
    tst.b   CREDITS                 | and can pay
    beq     trash
    move.b  %d7, BIOS_START_FLAG
    jsr     PLAYER_START.l
    move.b  %d0, SRAM_UNLOCK
    btst    #0, BIOS_START_FLAG
    beq.s   5f
    subq.b  #1, CREDITS
5:  btst    #1, BIOS_START_FLAG
    beq.s   6f
    subq.b  #1, CREDITS
6:  move.b  %d0, SRAM_LOCK

trash:                              | No routine preserves registers
    movem.l 1f(%pc), %d0-%d7/%a0-%a6
    rts
1:  .rept   15
    .long   0xDEADBEEF
    .endr

credit_check:
    move.b  CREDITS, %d0
    cmp.b   BIOS_CREDIT_DEC, %d0
    bhs     trash
    clr.b   BIOS_CREDIT_DEC
    bra     trash

credit_down:
    move.b  BIOS_CREDIT_DEC, %d0
    move.b  %d0, SRAM_UNLOCK
    sub.b   %d0, CREDITS
    move.b  %d0, SRAM_LOCK
    bra     trash

read_calendar:
    lea     BIOS_CALENDAR, %a0
    move.l  #0x26122202, (%a0)+     | 2026-12-22, Tuesday
    move.w  #0x2359, (%a0)+
    move.b  #0x58, (%a0)
    bra     trash

card:
    move.b  %d0, SRAM_UNLOCK
    move.b  BIOS_CARD_COMMAND, %d0
    beq     card_format
    move.b  #0x81, BIOS_CARD_ANSWER | Not formatted
    cmp.w   #0xCA2D, CARD_FORMATTED
    bne     card_end
    move.b  #0x82, BIOS_CARD_ANSWER | Not found
    lea     CARD_SAVES, %a0
    cmp.b   #1, %d0
    beq     card_search
    moveq   #0, %d1
    move.w  BIOS_CARD_SUB, %d1
    lsl.w   #8, %d1
    lsl.w   #2, %d1
    add.l   %d1, %a0
    move.l  BIOS_CARD_START, %a1
    move.w  BIOS_CARD_SIZE, %d1
    cmp.b   #3, %d0
    beq.s   card_save
    cmp.w   #0xCA2D, (%a0)
    bne     card_end
    cmp.b   #4, %d0
    beq     card_delete
    addq.l  #2, %a0
    bra.s   2f
1:  move.b  (%a0)+, (%a1)+
2:  dbf     %d1, 1b
    bra     card_ok
card_save:
    move.w  #0xCA2D, (%a0)+
    bra.s   2f
1:  move.b  (%a1)+, (%a0)+
2:  dbf     %d1, 1b
    bra     card_ok
card_delete:
    clr.w   (%a0)
    bra     card_ok
card_search:
    moveq   #0, %d1
    moveq   #0, %d2
1:  cmp.w   #0xCA2D, (%a0)
    bne.s   2f
    bset    %d2, %d1
2:  lea     0x400(%a0), %a0
    addq.w  #1, %d2
    cmp.w   #16, %d2
    bne.s   1b
    move.w  %d1, BIOS_CARD_SUB
    bra     card_ok
card_format:
    lea     CARD_SAVES, %a0
    moveq   #15, %d1
1:  clr.w   (%a0)
    lea     0x400(%a0), %a0
    dbf     %d1, 1b
    move.w  #0xCA2D, CARD_FORMATTED
card_ok:
    clr.b   BIOS_CARD_ANSWER
card_end:
    move.b  %d0, SRAM_LOCK
    bra     trash

    .org    0x1FFFC
    .long   0
