// SPDX-License-Identifier: MIT
//
// Entry point of the tiny ARM7 loader. It runs from VRAM D, mapped to the
// ARM7 at 0x06000000. libnds jumps here from the ARM7's FIFO interrupt
// handler (swiSoftReset reads the address the ARM9 put at 0x02FFFE34), so we
// are still in IRQ mode on the old IRQ stack when we arrive.

    .syntax unified
    .arch   armv4t
    .section ".text.start","ax"
    .arm

    .global _start
    .global launch_params

_start:
    b       real_start

    // Filled in by the ARM9 before the reset. Must stay at offset 4.
launch_params:
    .space  512     // LAUNCH_PARAMS_SPACE in common/launch_params.h

real_start:
    // System mode, IRQ and FIQ masked
    msr     cpsr_c, #0xDF

    // REG_IME = 0, REG_IE = 0
    mov     r0, #0x04000000
    mov     r1, #0
    str     r1, [r0, #0x208]
    str     r1, [r0, #0x210]

    // Stack near the top of the 128 KB VRAM D bank
    ldr     sp, =0x0601FF00

    bl      loader_main

hang:
    b       hang

    .pool
