OUTPUT_FORMAT("elf32-m68k")
OUTPUT_ARCH(m68k)
ENTRY(_start)

MEMORY
{
    ROM (rx)      : ORIGIN = 0x000000, LENGTH = 1M      /* Fixed 1 MB P-ROM */
    RAM (rwx)     : ORIGIN = 0x100000, LENGTH = 0xF000  /* Leave top 4KB for BIOS */
    BANK_ROM (rx) : ORIGIN = 0x200000, LENGTH = 1M      /* Switchable 1 MB P2 window (0x2FFFF0) */
}

SECTIONS
{
    .text :
    {
        /* crt0.o MUST be first - contains vector table at address 0 */
        KEEP(*/crt0.o(.text))
        *(.text)
        *(.text.*)
        *(.rodata)
        *(.rodata.*)
        . = ALIGN(4);
    } > ROM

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

    /* Dynamic arena pool spans from __bss_end to __ram_free_end, leaving 4 KB
     * for the 68000 stack below BIOS RAM (SP initialized to 0x10F300 in crt0.s). */
    __ram_free_start = __bss_end;
    __ram_free_end   = 0x10E300;
    ASSERT(__ram_free_start <= __ram_free_end,
           "RAM overflow: .data + .bss exceeds 68000 Work RAM before stack")
}
