/* SPDX-License-Identifier: MIT */
/* The ARM7 loader runs from VRAM C, which the ARM9 maps at 0x06000000. */

ENTRY(_start)

MEMORY
{
    vram : ORIGIN = 0x06000000, LENGTH = 128K
}

SECTIONS
{
    .text : {
        KEEP(*(.text.start))
        *(.text .text.*)
        *(.rodata .rodata.*)
        . = ALIGN(4);
    } > vram

    /DISCARD/ : { *(.ARM.attributes) *(.comment) *(.note*) }
}
