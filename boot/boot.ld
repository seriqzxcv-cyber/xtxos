OUTPUT_FORMAT(binary)
ENTRY(_start)
SECTIONS
{
    . = 0x7C00;
    .text   : { *(.text) }
    .data   : { *(.data) }
    . = 0x7DFE;
    .sig    : { SHORT(0xAA55); }
    ASSERT(. == 0x7E00, "boot sector must be exactly 512 bytes")
}
