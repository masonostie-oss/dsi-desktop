@ SPDX-License-Identifier: MIT
@
@ Tiny ARM7 loader for dsi-desktop.
@
@ The ARM9 copies this blob into VRAM C and maps it at 0x06000000 for the ARM7,
@ then makes the ARM7 soft-reset into it (the same protocol libnds uses for
@ "exit to loader"). By the time this code runs, the ARM9 has parked itself in
@ ITCM, so main RAM can be overwritten safely.
@
@ Offset 0 is a branch over the descriptor. The ARM9 fills the descriptor
@ (offset 4, eight 32-bit words) before the ARM7 starts:
@
@   +0  ARM9 source (staging)   +16  ARM7 source (staging)
@   +4  ARM9 destination        +20  ARM7 destination
@   +8  ARM9 size               +24  ARM7 size
@   +12 ARM9 entry point        +28  ARM7 entry point

    .arm
    .section .text.start, "ax", %progbits
    .global _start

_start:
    b       1f

loader_desc:
    .space  32

1:
    mov     r0, #0x04000000
    mov     r1, #0
    str     r1, [r0, #0x208]        @ REG_IME = 0
    msr     cpsr_c, #0xDF           @ system mode, IRQ and FIQ masked
    mov     sp, #0x03800000
    add     sp, sp, #0xFF00         @ stack near the top of ARM7 IWRAM
    adr     r4, loader_desc

    ldr     r0, [r4, #4]            @ ARM9 destination
    ldr     r1, [r4, #0]            @ ARM9 source
    ldr     r2, [r4, #8]            @ ARM9 size
    bl      copy

    ldr     r0, [r4, #20]           @ ARM7 destination
    ldr     r1, [r4, #16]           @ ARM7 source
    ldr     r2, [r4, #24]           @ ARM7 size
    bl      copy

    @ Release the ARM9: it waits for a non-zero address at 0x02FFFE24.
    mov     r1, #0x02000000
    orr     r1, r1, #0x00FF0000
    orr     r1, r1, #0x0000FE00
    orr     r1, r1, #0x24
    ldr     r0, [r4, #12]           @ ARM9 entry point
    str     r0, [r1]

    ldr     r0, [r4, #28]           @ ARM7 entry point
    bx      r0

@ r0 = destination, r1 = source, r2 = size in bytes
copy:
    orr     r3, r0, r1
    orr     r3, r3, r2
    tst     r3, #3
    bne     2f
3:  cmp     r2, #0                  @ word copy
    bxeq    lr
    ldr     r3, [r1], #4
    str     r3, [r0], #4
    subs    r2, r2, #4
    b       3b
2:  cmp     r2, #0                  @ byte copy (unaligned addresses or size)
    bxeq    lr
    ldrb    r3, [r1], #1
    strb    r3, [r0], #1
    subs    r2, r2, #1
    b       2b

    .balign 4
