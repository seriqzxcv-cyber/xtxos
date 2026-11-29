OUTPUT_FORMAT(elf32-i386)
ENTRY(_start)
SECTIONS
{
    . = 0x10000;
    .text : { *(.text.entry) *(.text*) }
    . = ALIGN(4096);
    .rodata : { *(.rodata*) }
    . = ALIGN(4096);
    .data : { *(.data*) }
    . = ALIGN(4096);

    /* .bss must not overlap the legacy VGA window at 0xA0000-0xBFFFF.
       Keep it above 1 MiB, below the kernel stack at 0x1E0000. */
    . = 0x100000;
    __bss_start = .;
    .bss : { *(COMMON) *(.bss*) }
    . = ALIGN(4096);
    __bss_end = .;
    _kernel_end = .;
}
