ENTRY(_start)
SECTIONS {
    . = 0x80010000;
    .text   : { *(.start) . = ALIGN(4096); *(.text.hot) *(.text .text.*) }
    .rodata : ALIGN(16) { *(.rodata .rodata.*) }
    .data   : ALIGN(16) { *(.data .data.* .sdata .sdata.*) . = ALIGN(16); }
    .bss    : ALIGN(16) { __bss_start = .; *(.bss .bss.* .sbss .sbss.* COMMON) . = ALIGN(16); }
    __bss_end = .;
    /DISCARD/ : { *(.comment) *(.reginfo) *(.MIPS.*) *(.gnu.*) *(.pdr) *(.eh_frame) *(.mdebug.*) }
}
