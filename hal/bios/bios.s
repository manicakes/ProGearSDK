| A small NeoGeo system ROM
|
| For everybody who has no neogeo.zip, and for the ROM tests. It does what a
| cartridge depends on: clears memory, maps the cartridge's vectors and fix tiles,
| and jumps to its USER entry with the requests of an arcade system. It takes coins,
| calls the game when somebody presses start or has thought about it for 30 seconds,
| obeys the switch for free play, keeps the game's save data in backup RAM, and saves
| to a memory card. Both coin slots count together, unless the country is the USA. Like the real one it saves no registers, and
| between two runs of the game it spoils the work RAM. It is written from public
| documentation and contains no SNK code.
|
| What it does not have: a logo, menus, more than one cartridge, sound of its own, a
| clock that runs. The memory card is a part of the backup RAM. A game that works
| here still has to be tried with the official system ROM.
|
| Any 68000 fault stores a register dump and the marker 0xDEAD, which the scripts of
| the tests turn into a CRASH report.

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
    .equ    COINS_HELD,     0x10FFEC    | Coin switches in the frame before
    .equ    RETURNS,        0x10FFED    | For tests: number of SYSTEM_RETURN calls

    .equ    STATUS_A,       0x320001    | Bits 0 and 1: coins. 0 is pressed
    .equ    STATUS_B,       0x380000    | Bit 0: start of player 1, 2: of player 2

    .equ    BIOS_GAME_DIP,  0x10FD84
    .equ    BIOS_USER_MODE, 0x10FDAF
    .equ    BIOS_START_HELD, 0x10FDAC   | Like STATUS_B, but 1 is pressed
    .equ    BIOS_START_NEW, 0x10FDAD
    .equ    BIOS_CREDIT_DEC, 0x10FDB0
    .equ    BIOS_TIMER,     0x10FDDA    | Seconds until the title starts by itself, BCD
    .equ    BIOS_TIMER_FRAMES, 0x10FDDB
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
    .equ    CREDITS,        0xD00034    | BCD
    .equ    CREDITS_P2,     0xD00035    | Only in the USA
    .equ    GAME_BLOCK,     0xD00320
    .equ    BLOCK_OWNER,    0xD00310    | Whose it is: "PG", number and size
    .equ    CARD_FORMATTED, 0xD0C000    | 0xCA2D
    .equ    CARD_SAVES,     0xD08000    | 0x400 each: 0xCA2D, data

    .equ    HEADER_NGH,     0x108       | Cartridge header
    .equ    HEADER_BLOCK,   0x10E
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
    move.b  %d0, 0x380065           | Coin slots open. They are shut without this
    move.b  %d0, 0x380067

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

    lea     STACK, %sp
    lea     BLOCK_OWNER, %a0        | Save data of this game from the last time?
    cmp.w   #0x5047, (%a0)+
    bne.s   6f
    move.w  HEADER_NGH.l, %d0
    cmp.w   (%a0)+, %d0
    bne.s   6f
    move.w  HEADER_SIZE.l, %d0
    cmp.w   (%a0), %d0
    beq.s   begin
6:  clr.b   BIOS_USER_REQ           | No: the game has to set up new data
    jmp     USER.l

system_int1:
    move.w  #4, 0x3C000C
    move.b  %d0, WATCHDOG
    rte

| The game gives control back: keep its data, and start it again
system_return:
    addq.b  #1, RETURNS
    bsr.s   keep_block
begin:
    moveq   #2, %d7                 | Attract mode
    tst.w   CREDITS
    beq.s   start_game
title:
    moveq   #3, %d7
    move.b  #0x30, BIOS_TIMER
    move.b  #60, BIOS_TIMER_FRAMES
start_game:
    move.w  #0x2700, %sr
    lea     STACK, %sp
    move.b  %d0, WATCHDOG

    lea     0x100000, %a0           | Nothing in work RAM survives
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

keep_block:                         | Save data to backup RAM, and whose it is
    move.w  #0x2700, %sr
    move.b  %d0, SRAM_UNLOCK
    lea     BLOCK_OWNER, %a1
    move.w  #0x5047, (%a1)+
    move.w  HEADER_NGH.l, (%a1)+
    move.w  HEADER_SIZE.l, (%a1)
    move.l  HEADER_BLOCK.l, %a0
    lea     GAME_BLOCK, %a1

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

    move.b  STATUS_A, %d0           | Coins that fall in this frame
    not.b   %d0
    and.b   #3, %d0
    move.b  COINS_HELD, %d1
    move.b  %d0, COINS_HELD
    not.b   %d1
    and.b   %d1, %d0
    beq.s   1f
    lea     CREDITS, %a0
    btst    #1, %d0                 | The second slot
    beq.s   0f
    bsr     second_credits
0:  move.b  (%a0), %d0
    cmp.b   #0x99, %d0
    beq.s   0f
    moveq   #1, %d1
    move    #0, %ccr
    abcd    %d1, %d0
    move.b  %d0, SRAM_UNLOCK
    move.b  %d0, (%a0)
    move.b  %d0, SRAM_LOCK
0:  jsr     COIN_SOUND.l
    cmp.b   #1, BIOS_USER_MODE
    bne.s   1f
    jsr     DEMO_END.l
    bsr     keep_block
    bra     title
1:
    move.b  STATUS_B, %d0           | Start buttons that go down in this frame
    not.b   %d0
    and.b   #5, %d0
    move.b  BIOS_START_HELD, %d1
    move.b  %d0, BIOS_START_HELD
    not.b   %d1
    and.b   %d1, %d0
    move.b  %d0, BIOS_START_NEW
    moveq   #1, %d7                 | One bit for each player
    and.b   %d0, %d7
    lsr.b   #1, %d0
    or.b    %d0, %d7
    and.b   #3, %d7
    cmp.b   #1, BIOS_USER_MODE      | On the title,
    bne.s   2f
    cmp.b   #3, BIOS_USER_REQ
    bne.s   1f
    subq.b  #1, BIOS_TIMER_FRAMES   | player 1 starts when the time is over,
    bne.s   1f
    move.b  #60, BIOS_TIMER_FRAMES
    move.b  BIOS_TIMER, %d0
    beq.s   1f
    moveq   #1, %d1
    move    #0, %ccr
    sbcd    %d1, %d0
    move.b  %d0, BIOS_TIMER
    bne.s   1f
    moveq   #1, %d7
1:  cmp.b   #1, BIOS_COUNTRY        | and where both have the same credits, the button
    beq.s   2f                      | of player 2 starts a game for two
    btst    #1, %d7
    beq.s   2f
    moveq   #3, %d7
2:
    moveq   #0, %d6                 | Players who press start,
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
    btst    #6, WATCHDOG            | Free play? Reading this shows the switches
    beq.s   call_start
    move.b  CREDITS, %d0            | Those who can pay
    cmp.b   #1, BIOS_COUNTRY
    beq.s   1f
    cmp.b   #3, %d7
    bne.s   3f
    cmp.b   #2, %d0                 | Two of them, with the same credits
    bhs.s   call_start
    bra     trash
1:  tst.b   CREDITS_P2
    bne.s   3f
    bclr    #1, %d7
3:  tst.b   %d0
    bne.s   4f
    cmp.b   #1, BIOS_COUNTRY
    bne     trash
    bclr    #0, %d7
4:
call_start:
    tst.b   %d7
    beq     trash
    move.b  %d7, BIOS_START_FLAG
    jsr     PLAYER_START.l
    btst    #6, WATCHDOG
    beq.s   trash
    btst    #0, BIOS_START_FLAG
    beq.s   5f
    lea     CREDITS, %a0
    moveq   #1, %d0
    bsr.s   take_credits
5:  btst    #1, BIOS_START_FLAG
    beq.s   trash
    bsr.s   second_credits
    moveq   #1, %d0
    bsr.s   take_credits

trash:                              | No routine preserves registers
    movem.l 1f(%pc), %d0-%d7/%a0-%a6
    rts
1:  .rept   15
    .long   0xDEADBEEF
    .endr

second_credits:                     | Where those of player 2 are, in %a0
    lea     CREDITS, %a0
    cmp.b   #1, BIOS_COUNTRY
    bne.s   1f
    addq.l  #1, %a0
1:  rts

take_credits:                       | From (%a0), as many as %d0 says, in BCD, or all
    move.b  (%a0), %d1
    cmp.b   %d0, %d1
    bhs.s   1f
    move.b  %d1, %d0
1:  move    #0, %ccr
    sbcd    %d0, %d1
    move.b  %d0, SRAM_UNLOCK
    move.b  %d1, (%a0)
    move.b  %d0, SRAM_LOCK
    rts

credit_check:
    move.b  CREDITS, %d0
    cmp.b   BIOS_CREDIT_DEC, %d0
    bhs     trash
    clr.b   BIOS_CREDIT_DEC
    bra     trash

credit_down:
    lea     CREDITS, %a0
    move.b  BIOS_CREDIT_DEC, %d0
    bsr.s   take_credits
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
