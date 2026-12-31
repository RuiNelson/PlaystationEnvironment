OUTPUT_FORMAT("elf32-littlemips")
ENTRY(_start)
SECTIONS {
    . = 0x80010000;
    .text : { *(.start) *(.text*) *(.rodata*) *(.data*) *(.bss*) *(.sdata*) }
    /DISCARD/ : { *(.reginfo) *(.MIPS.abiflags) *(.pdr) *(.comment) *(.gnu.attributes) }
}
