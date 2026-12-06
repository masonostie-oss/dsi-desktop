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

#define ARM9_START_ADDR (*(volatile uint32_t *)0x02FFFE24)

extern launch_params_t launch_params;

static void sync_out(uint32_t value)
{
    REG_IPC_SYNC = (value & 0xF) << 8;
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

    // No command line: clear the argv block (0x02FFFE70) that the header copy
    // just filled with header bytes. argvMagic and endARGV.
    *(volatile uint32_t *)0x02FFFE70 = 0;
    *(volatile uint32_t *)0x02FFFE84 = 0;

    sync_out(LAUNCH_SYNC_RELEASING);

    // Release the ARM9, then start the new ARM7 binary.
    ARM9_START_ADDR = p->entry9;

    void (*entry7)(void) = (void (*)(void))p->entry7;
    entry7();

    for (;;)
        ;
}
