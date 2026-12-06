// SPDX-License-Identifier: MIT
//
// Tiny ARM7 loader for dsi-desktop's launcher. Written from the documented
// hardware addresses and the libnds reset protocol, not copied from any
// existing loader.
//
// At this point the ARM9 is parked in ITCM, polling 0x02FFFE24 for the entry
// point of the new ARM9 binary, and showing our progress (the IPC_SYNC value)
// as a colour on screen.

#include <stdint.h>

#include "../common/launch_params.h"

#define REG_IPC_SYNC    (*(volatile uint16_t *)0x04000180)
#define REG32(a)        (*(volatile uint32_t *)(a))
#define REG16(a)        (*(volatile uint16_t *)(a))
#define REG8(a)         (*(volatile uint8_t *)(a))

#define ARM9_START_ADDR (*(volatile uint32_t *)0x02FFFE24)

extern launch_params_t launch_params;

static void sync_out(uint32_t value)
{
    REG_IPC_SYNC = (value & 0xF) << 8;
}

// Leave the ARM7 hardware the way a fresh boot would: no interrupts pending,
// no DMA or timers running, every sound channel and sound capture stopped.
// Without this, the desktop's last sound or a running timer can carry over
// into the launched program.
static void quiet_hardware(void)
{
    REG32(0x04000208) = 0;              // IME
    REG32(0x04000210) = 0;              // IE
    REG32(0x04000214) = 0xFFFFFFFF;     // IF: acknowledge everything
    REG32(0x04000218) = 0;              // DSi AUX IE
    REG32(0x0400021C) = 0xFFFFFFFF;     // DSi AUX IF

    for (int i = 0; i < 4; i++)
    {
        REG32(0x040000B8 + i * 12) = 0;   // DMA control
        REG16(0x04000102 + i * 4) = 0;    // timer control
        REG32(0x0400411C + i * 0x1C) = 0; // DSi NDMA control
    }

    for (int i = 0; i < 16; i++)
        REG32(0x04000400 + i * 16) = 0;   // sound channel control

    REG8(0x04000508) = 0;               // sound capture 0
    REG8(0x04000509) = 0;               // sound capture 1
}

static void copy_words(uint32_t dst, uint32_t src, uint32_t size)
{
    volatile uint32_t *d = (volatile uint32_t *)dst;
    const volatile uint32_t *s = (const volatile uint32_t *)src;

    for (uint32_t n = (size + 3) / 4; n > 0; n--)
        *d++ = *s++;
}

void loader_main(void)
{
    launch_params_t *p = &launch_params;

    // The ARM9 finishes the libnds reset handshake by sending 0. Wait for it
    // before using IPC_SYNC for our own progress values, so the ARM9 never
    // misses the 0 it is waiting for from us.
    while ((REG_IPC_SYNC & 0xF) != 0)
        ;

    sync_out(LAUNCH_SYNC_LOADER_ALIVE);

    quiet_hardware();

    if (p->magic != LAUNCH_PARAMS_MAGIC)
    {
        sync_out(LAUNCH_SYNC_BAD_PARAMS);
        for (;;)
            ;
    }

    for (int i = 0; i < LAUNCH_SEC_COUNT; i++)
    {
        launch_section_t *s = &p->sec[i];
        if (s->size != 0)
            copy_words(s->dst, s->src, s->size);
    }

    sync_out(LAUNCH_SYNC_COPIED);

    // DSi header copy, read by the new program's startup code to find its
    // ARM9i and ARM7i binaries.
    if (p->hdr_is_dsi)
        copy_words(0x02FFE000, p->hdr_src, 0x1000);

    // DS header copy at 0x02FFFE00. Word 0x24 is the ARM9 start address the
    // parked ARM9 is polling, so leave it at 0 until everything else is done.
    {
        volatile uint32_t *d = (volatile uint32_t *)0x02FFFE00;
        const volatile uint32_t *s = (const volatile uint32_t *)p->hdr_src;
        for (int i = 0; i < 0x170 / 4; i++)
        {
            if (i != 0x24 / 4)
                d[i] = s[i];
        }
    }

    // argv block at 0x02FFFE70 (the devkitARM/libnds layout, which other
    // toolchains read too). The header copy just filled it with header bytes,
    // so always rewrite it. With a command line, argv[0] is the launched
    // file's own path, which lets the program find its files (and NitroFS).
    {
        volatile uint32_t *a = (volatile uint32_t *)0x02FFFE70;
        uint32_t len = p->cmdline_len;
        if (len > LAUNCH_CMDLINE_MAX)
            len = 0;
        if (len != 0)
        {
            volatile uint8_t *d = (volatile uint8_t *)0x02FFFE8C;
            for (uint32_t i = 0; i < len; i++)
                d[i] = (uint8_t)p->cmdline[i];
            d[len - 1] = 0;
        }
        a[0] = len ? 0x5F617267u : 0;   // argvMagic ('_arg') or invalid
        a[1] = len ? 0x02FFFE8Cu : 0;   // commandLine
        a[2] = len;                     // length
        a[3] = 0;                       // argc   (filled by the program)
        a[4] = 0;                       // argv   (filled by the program)
        a[5] = 0;                       // endARGV
        a[6] = 0;                       // host
    }

    sync_out(LAUNCH_SYNC_RELEASING);

    // Release the ARM9, then start the new ARM7 binary.
    ARM9_START_ADDR = p->entry9;

    void (*entry7)(void) = (void (*)(void))p->entry7;
    entry7();

    for (;;)
        ;
}
