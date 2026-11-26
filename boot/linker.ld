ENTRY(_start)
SECTIONS
{
    . = 0x10000;              /* stage 2 loads here (segment 0x1000:0x0000) */
    .text : ALIGN(16) { *(.text .text*) }
    .rodata : ALIGN(16) { *(.rodata .rodata*) }
    .data : ALIGN(16) { *(.data .data*) }
    _bss_start = .;
    .bss : ALIGN(16) { *(.bss .bss*) *(COMMON) }
    _bss_end = .;
    _kernel_end = .;
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
