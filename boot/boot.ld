OUTPUT_FORMAT(elf32-i386)
ENTRY(boot_start)
SECTIONS
{
    . = 0x7c00;
    .text : { *(.text) }
    . = 0x7dfe;
    .signature : { SHORT(0xaa55) }
    /DISCARD/ : { *(*) }
}
