/* SPDX-License-Identifier: MIT */

OUTPUT_ARCH(arm)
ENTRY(_start)

MEMORY {
    vram : ORIGIN = 0x06000000, LENGTH = 0x1F000
}

SECTIONS {
    .text : {
        KEEP(*(.text.start))
        *(.text .text.*)
        *(.rodata .rodata.*)
        *(.data .data.*)
        . = ALIGN(4);
        __bss_start = .;
        *(.bss .bss.* COMMON)
        . = ALIGN(4);
        __bss_end = .;
    } > vram

    /DISCARD/ : { *(.ARM.exidx*) *(.ARM.attributes) *(.comment) }
}
