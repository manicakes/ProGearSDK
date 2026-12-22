OUTPUT_FORMAT("elf32-m68k")
OUTPUT_ARCH(m68k)
ENTRY(_start)

MEMORY
{
    ROM (rx)      : ORIGIN = 0x000000, LENGTH = 1M      /* Fixed 1 MB P-ROM */
    RAM (rwx)     : ORIGIN = 0x100000, LENGTH = 0xF000  /* Leave top 4KB for BIOS */
    BANK_ROM (rx) : ORIGIN = 0x200000, LENGTH = 1M      /* Switchable 1 MB P2 window (0x2FFFF0) */
}

/*
 * Banked data and code (NG_BANKED_DATA(n) / NG_BANKED_CODE(n) in ng_bank.h).
 * Every bank runs at 0x200000 and is stored in the P-ROM after the fixed 1 MB.
 * Banks that hold nothing add nothing to the ROM image.
 */

/* Exception vectors: the crash screen (ng_crash.c) if it is linked, as in debug
 * builds, or else the system ROM */
_fault_2  = DEFINED(ng_crash_2)  ? ng_crash_2  : 0xC00408;
_fault_3  = DEFINED(ng_crash_3)  ? ng_crash_3  : 0xC0040E;
_fault_4  = DEFINED(ng_crash_4)  ? ng_crash_4  : 0xC00414;
_fault_5  = DEFINED(ng_crash_5)  ? ng_crash_5  : 0xC0041A;
_fault_6  = DEFINED(ng_crash_6)  ? ng_crash_6  : 0xC0041A;
_fault_7  = DEFINED(ng_crash_7)  ? ng_crash_7  : 0xC0041A;
_fault_8  = DEFINED(ng_crash_8)  ? ng_crash_8  : 0xC0041A;
_fault_9  = DEFINED(ng_crash_9)  ? ng_crash_9  : 0xC00420;
_fault_10 = DEFINED(ng_crash_10) ? ng_crash_10 : 0xC00426;
_fault_11 = DEFINED(ng_crash_11) ? ng_crash_11 : 0xC00426;
_fault_15 = DEFINED(ng_crash_15) ? ng_crash_15 : 0xC0042C;
_fault_24 = DEFINED(ng_crash_24) ? ng_crash_24 : 0xC00432;

SECTIONS
{
    .text :
    {
        /* crt0.o MUST be first - contains vector table at address 0 */
        KEEP(*/crt0.o(.text))
        KEEP(*(.text.ng_crash_stubs))
        *(.text)
        *(.text.*)
        *(.rodata)
        *(.rodata.*)
        . = ALIGN(4);
    } > ROM

    /* Variables that the system ROM keeps when the power is off (ng_save.h). The
     * header of the cartridge points here. Nothing may clear them at startup. */
    .save (NOLOAD) :
    {
        __save_start = .;
        KEEP(*(.save.header))
        KEEP(*(.save))
        . = ALIGN(4);
        __save_end = .;
    } > RAM
    __save_size = SIZEOF(.save);

    /* The game's number in the header, NEO_NGH in mk/game.mk */
    PROVIDE(ng_game_ngh = 0x9999);
    ASSERT(__save_size <= 4096, "NG_SAVE_DATA variables exceed 4096 bytes")

    .data :
    {
        __data_start = .;
        *(.data)
        *(.data.*)
        . = ALIGN(4);
        __data_end = .;
    } > RAM AT > ROM

    __data_load = LOADADDR(.data);

    .bss :
    {
        __bss_start = .;
        *(.bss)
        *(.bss.*)
        *(COMMON)
        . = ALIGN(4);
        __bss_end = .;
    } > RAM

    .bank0 0x200000 : AT(0x100000) { *(.bank0.text) *(.bank0.rodata) *(.bank0.*) } > BANK_ROM
    .bank1 0x200000 : AT(0x200000) { *(.bank1.text) *(.bank1.rodata) *(.bank1.*) } > BANK_ROM
    .bank2 0x200000 : AT(0x300000) { *(.bank2.text) *(.bank2.rodata) *(.bank2.*) } > BANK_ROM
    .bank3 0x200000 : AT(0x400000) { *(.bank3.text) *(.bank3.rodata) *(.bank3.*) } > BANK_ROM
    .bank4 0x200000 : AT(0x500000) { *(.bank4.text) *(.bank4.rodata) *(.bank4.*) } > BANK_ROM
    .bank5 0x200000 : AT(0x600000) { *(.bank5.text) *(.bank5.rodata) *(.bank5.*) } > BANK_ROM
    .bank6 0x200000 : AT(0x700000) { *(.bank6.text) *(.bank6.rodata) *(.bank6.*) } > BANK_ROM
    .bank7 0x200000 : AT(0x800000) { *(.bank7.text) *(.bank7.rodata) *(.bank7.*) } > BANK_ROM

    /* Dynamic arena pool spans from __bss_end to __ram_free_end, leaving 4 KB
     * for the 68000 stack below BIOS RAM (SP initialized to 0x10F300 in crt0.s). */
    __ram_free_start = __bss_end;
    __ram_free_end   = 0x10E300;
    ASSERT(__ram_free_start <= __ram_free_end,
           "RAM overflow: .data + .bss exceeds 68000 Work RAM before stack")

    /* Notes and unwind tables would otherwise be placed in front of the vectors */
    /DISCARD/ :
    {
        *(.note)
        *(.note.*)
        *(.comment)
        *(.eh_frame)
        *(.eh_frame.*)
    }
}
