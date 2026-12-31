// SPDX-License-Identifier: MIT
//
// dsi-desktop launcher, ARM9 side.
//
// The hand-off follows the libnds reset protocol: the ARM9 writes the new
// ARM7 start address to 0x02FFFE34 and sends a reset command over the FIFO
// (libnds resetARM7()). The ARM7's stock FIFO handler syncs with the ARM9 and
// jumps there. Our ARM7 loader, sitting in VRAM D, copies the staged binaries
// into place, writes the new ARM9 start address to 0x02FFFE24 and starts the
// new ARM7 binary. Meanwhile the ARM9 waits in ITCM, which nothing overwrites,
// for 0x02FFFE24 to become non-zero.
//
// Written from the libnds sources (zlib) and documented hardware addresses.

#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include <nds.h>

#include "launch.h"
#include "launch_loader_bin.h"
#include "../../common/launch_params.h"

// Staging area. Main RAM is 16 MB in DSi mode; we use the upper part, which
// the desktop's heap never reaches (checked with sbrk), and stay below the
// DTCM/bootstub area at 0x02FF0000.
#define STAGE_BASE      0x02C00000u
#define STAGE_END       0x02F00000u
#define HEADER_SIZE     0x1000u

#define MAIN_RAM_START  0x02000000u
#define MAIN_RAM_LIMIT  0x02FF0000u
#define IWRAM7_START    0x037F8000u
#define IWRAM7_END      0x03810000u

_Static_assert(sizeof(launch_params_t) <= LAUNCH_PARAMS_SPACE,
               "launch_params_t no longer fits the space in loader_start.s");
_Static_assert(0x02FFFE8C + LAUNCH_CMDLINE_MAX <= 0x02FFFFA0,
               "command line would run into other system data");

static launch_params_t staged;
static launch_info_t staged_info;
static bool have_staged = false;

static volatile uint16_t *marker_main = NULL;
static volatile uint16_t *marker_sub = NULL;

const char *launch_result_str(launch_result_t r)
{
    switch (r)
    {
        case LAUNCH_OK: return "STAGED OK";
        case LAUNCH_ERR_NEEDS_DSI_MODE: return "NEEDS DSI MODE";
        case LAUNCH_ERR_HEAP_TOO_HIGH: return "RESTART THE DESKTOP FIRST";
        case LAUNCH_ERR_OPEN: return "COULDN'T OPEN IT";
        case LAUNCH_ERR_HEADER: return "NOT A DS PROGRAM";
        case LAUNCH_ERR_A9_DEST: return "IT CAN'T START FROM HERE (1)";
        case LAUNCH_ERR_A7_DEST: return "IT CAN'T START FROM HERE (2)";
        case LAUNCH_ERR_A9I_DEST: return "IT CAN'T START FROM HERE (3)";
        case LAUNCH_ERR_A7I_DEST: return "IT CAN'T START FROM HERE (4)";
        case LAUNCH_ERR_OVERLAP: return "IT CAN'T START FROM HERE (5)";
        case LAUNCH_ERR_TOO_BIG: return "TOO BIG TO START";
        case LAUNCH_ERR_READ: return "THE CARD COULDN'T READ IT";
        case LAUNCH_ERR_NOT_STAGED: return "NOTHING TO START";
    }
    return "?";
}

const launch_info_t *launch_staged_info(void)
{
    return have_staged ? &staged_info : NULL;
}

void launch_set_marker_palette(volatile uint16_t *main_entry,
                               volatile uint16_t *sub_entry)
{
    marker_main = main_entry;
    marker_sub = sub_entry;
}

static uint32_t rd32(const uint8_t *h, uint32_t off)
{
    return h[off] | (h[off + 1] << 8) | (h[off + 2] << 16) | ((uint32_t)h[off + 3] << 24);
}

static bool overlaps(uint32_t a, uint32_t asize, uint32_t b, uint32_t bsize)
{
    return (a < b + bsize) && (b < a + asize);
}

static bool in_main_ram(uint32_t dst, uint32_t size)
{
    return dst >= MAIN_RAM_START && size <= MAIN_RAM_LIMIT - dst;
}

static bool in_arm7_iwram(uint32_t dst, uint32_t size)
{
    return dst >= IWRAM7_START && dst < IWRAM7_END && size <= IWRAM7_END - dst;
}

static bool read_at(FILE *f, uint32_t offset, uint32_t dst, uint32_t size)
{
    if (fseek(f, offset, SEEK_SET) != 0)
        return false;
    return fread((void *)dst, 1, size, f) == size;
}

launch_result_t launch_stage(const char *path)
{
    return launch_stage_arg(path, NULL);
}

launch_result_t launch_stage_arg(const char *path, const char *arg1)
{
    have_staged = false;

    if (!isDSiMode())
        return LAUNCH_ERR_NEEDS_DSI_MODE;

    if ((uint32_t)sbrk(0) > STAGE_BASE)
        return LAUNCH_ERR_HEAP_TOO_HIGH;

    FILE *f = fopen(path, "rb");
    if (f == NULL)
        return LAUNCH_ERR_OPEN;

    uint8_t *h = (uint8_t *)STAGE_BASE;
    memset(h, 0, HEADER_SIZE);
    size_t got = fread(h, 1, HEADER_SIZE, f);
    if (got < 0x200)
    {
        fclose(f);
        return LAUNCH_ERR_HEADER;
    }

    launch_params_t p;
    memset(&p, 0, sizeof(p));
    p.magic = LAUNCH_PARAMS_MAGIC;
    p.hdr_src = STAGE_BASE;

    // argv[0] = this file's path, if it fits. Without it, a launched program
    // can't tell where it lives on the SD card.
    // An extra argument (argv[1], e.g. the game for an emulator) follows it,
    // each one ending in a zero byte.
    size_t plen = strlen(path) + 1;
    size_t alen = arg1 ? strlen(arg1) + 1 : 0;
    if (alen && plen + alen > LAUNCH_CMDLINE_MAX)
    {
        fclose(f);
        return LAUNCH_ERR_OPEN;
    }
    if (plen <= LAUNCH_CMDLINE_MAX)
    {
        memcpy(p.cmdline, path, plen);
        if (alen)
            memcpy(p.cmdline + plen, arg1, alen);
        p.cmdline_len = plen + alen;
    }

    uint8_t unit = h[0x12];
    bool dsi_bins = (unit & 0x02) && got >= HEADER_SIZE;
    p.hdr_is_dsi = dsi_bins;

    uint32_t rom_off[LAUNCH_SEC_COUNT];
    rom_off[LAUNCH_SEC_ARM9] = rd32(h, 0x20);
    p.entry9 = rd32(h, 0x24);
    p.sec[LAUNCH_SEC_ARM9].dst = rd32(h, 0x28);
    p.sec[LAUNCH_SEC_ARM9].size = rd32(h, 0x2C);

    rom_off[LAUNCH_SEC_ARM7] = rd32(h, 0x30);
    p.entry7 = rd32(h, 0x34);
    p.sec[LAUNCH_SEC_ARM7].dst = rd32(h, 0x38);
    p.sec[LAUNCH_SEC_ARM7].size = rd32(h, 0x3C);

    if (dsi_bins)
    {
        rom_off[LAUNCH_SEC_ARM9I] = rd32(h, 0x1C0);
        p.sec[LAUNCH_SEC_ARM9I].dst = rd32(h, 0x1C8);
        p.sec[LAUNCH_SEC_ARM9I].size = rd32(h, 0x1CC);
        rom_off[LAUNCH_SEC_ARM7I] = rd32(h, 0x1D0);
        p.sec[LAUNCH_SEC_ARM7I].dst = rd32(h, 0x1D8);
        p.sec[LAUNCH_SEC_ARM7I].size = rd32(h, 0x1DC);
    }
    else
    {
        rom_off[LAUNCH_SEC_ARM9I] = rom_off[LAUNCH_SEC_ARM7I] = 0;
    }

    if (p.sec[LAUNCH_SEC_ARM9].size == 0 || p.sec[LAUNCH_SEC_ARM7].size == 0 ||
        p.entry9 == 0 || p.entry7 == 0)
    {
        fclose(f);
        return LAUNCH_ERR_HEADER;
    }

    // Destination checks
    static const launch_result_t dest_err[LAUNCH_SEC_COUNT] = {
        LAUNCH_ERR_A9_DEST, LAUNCH_ERR_A7_DEST,
        LAUNCH_ERR_A9I_DEST, LAUNCH_ERR_A7I_DEST
    };
    for (int i = 0; i < LAUNCH_SEC_COUNT; i++)
    {
        launch_section_t *s = &p.sec[i];
        if (s->size == 0)
            continue;
        bool ok = in_main_ram(s->dst, s->size);
        if (i == LAUNCH_SEC_ARM7 && in_arm7_iwram(s->dst, s->size))
            ok = true;
        if (!ok || (s->dst & 3))
        {
            fclose(f);
            return dest_err[i];
        }
    }

    // Read each binary into the staging area
    uint32_t ptr = STAGE_BASE + HEADER_SIZE;
    for (int i = 0; i < LAUNCH_SEC_COUNT; i++)
    {
        launch_section_t *s = &p.sec[i];
        if (s->size == 0)
            continue;
        if (s->size > STAGE_END - ptr)
        {
            fclose(f);
            return LAUNCH_ERR_TOO_BIG;
        }
        if (!read_at(f, rom_off[i], ptr, s->size))
        {
            fclose(f);
            return LAUNCH_ERR_READ;
        }
        s->src = ptr;
        ptr = (ptr + s->size + 3) & ~3u;
    }
    fclose(f);

    // The loader copies section by section, so no destination may overlap
    // the staged data or another destination.
    for (int i = 0; i < LAUNCH_SEC_COUNT; i++)
    {
        launch_section_t *a = &p.sec[i];
        if (a->size == 0)
            continue;
        if (overlaps(a->dst, a->size, STAGE_BASE, ptr - STAGE_BASE))
            return LAUNCH_ERR_OVERLAP;
        for (int j = i + 1; j < LAUNCH_SEC_COUNT; j++)
        {
            launch_section_t *b = &p.sec[j];
            if (b->size != 0 && overlaps(a->dst, a->size, b->dst, b->size))
                return LAUNCH_ERR_OVERLAP;
        }
    }

    // The ARM7 reads the staged data straight from RAM, so it must not be
    // sitting in the ARM9's data cache.
    DC_FlushAll();

    staged = p;
    staged_info.entry9 = p.entry9;
    staged_info.ram9 = p.sec[LAUNCH_SEC_ARM9].dst;
    staged_info.size9 = p.sec[LAUNCH_SEC_ARM9].size;
    staged_info.entry7 = p.entry7;
    staged_info.ram7 = p.sec[LAUNCH_SEC_ARM7].dst;
    staged_info.size7 = p.sec[LAUNCH_SEC_ARM7].size;
    staged_info.size9i = p.sec[LAUNCH_SEC_ARM9I].size;
    staged_info.size7i = p.sec[LAUNCH_SEC_ARM7I].size;
    staged_info.unit_code = unit;
    have_staged = true;

    return LAUNCH_OK;
}

// -----------------------------------------------------------------------------
// Hand-off
// -----------------------------------------------------------------------------

#define COL_RED     RGB15(31, 0, 0)
#define COL_YELLOW  RGB15(31, 31, 0)
#define COL_GREEN   RGB15(0, 31, 0)
#define COL_CYAN    RGB15(0, 31, 31)
#define COL_BLUE    RGB15(0, 0, 31)
#define COL_MAGENTA RGB15(31, 0, 31)
#define COL_WHITE   RGB15(31, 31, 31)
#define COL_GREY    RGB15(12, 12, 12)

static void show_colour(uint16_t c)
{
    BG_PALETTE[0] = c;
    BG_PALETTE_SUB[0] = c;
    if (marker_main)
        *marker_main = c;
    if (marker_sub)
        *marker_sub = c;
}

// Everything below runs from ITCM with caches and the MPU off, while the ARM7
// overwrites main RAM. It must not read anything from main RAM except
// 0x02FFFE24, so all values it needs are passed in as arguments (registers or
// the DTCM stack). The colour for each loader step is chosen with plain
// comparisons rather than a table, because a table would live in main RAM
// (and no-jump-tables stops the compiler from building one anyway; check the
// disassembly: no literal in this function may point into 0x02xxxxxx except
// 0x02FFFE24).
ITCM_CODE ARM_CODE __attribute__((noinline, noreturn, optimize("no-jump-tables")))
static void launch_tail(volatile uint16_t *m1, volatile uint16_t *m2,
                        void (*reset7)(u32))
{
    volatile uint16_t *pal_main = (volatile uint16_t *)0x05000000;
    volatile uint16_t *pal_sub = (volatile uint16_t *)0x05000400;
    volatile uint16_t *ipc_sync = (volatile uint16_t *)0x04000180;
    volatile uint32_t *arm9_start = (volatile uint32_t *)0x02FFFE24;

#define TAIL_COLOUR(c) do {         \
        uint16_t c_ = (c);              \
        *pal_main = c_;                 \
        *pal_sub = c_;                  \
        if (m1)                         \
            *m1 = c_;                   \
        if (m2)                         \
            *m2 = c_;                   \
    } while (0)

    // Quiet the ARM9 side, as a fresh boot would leave it: no interrupt
    // enabled or pending, no DMA, NDMA (DSi) or timer running. Plain register
    // writes only, nothing that lives in main RAM.
    *(volatile uint32_t *)0x04000210 = 0;            // IE
    *(volatile uint32_t *)0x04000214 = 0xFFFFFFFF;   // IF
    for (int i = 0; i < 4; i++)
    {
        *(volatile uint32_t *)(0x040000B8 + i * 12) = 0;   // DMA control
        *(volatile uint16_t *)(0x04000102 + i * 4) = 0;    // timer control
        *(volatile uint32_t *)(0x0400411C + i * 0x1C) = 0; // NDMA control
    }

    // Caches, MPU off. Leave the TCMs on: we are running from ITCM and the
    // stack is in DTCM. The new program's startup code sets CP15 up again.
    uint32_t cr;
    asm volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(cr));
    cr &= ~((1u << 0) | (1u << 2) | (1u << 12));
    asm volatile("mcr p15, 0, %0, c1, c0, 0" :: "r"(cr));
    asm volatile("mcr p15, 0, %0, c7, c5, 0" :: "r"(0)); // invalidate I-cache
    asm volatile("mcr p15, 0, %0, c7, c6, 0" :: "r"(0)); // invalidate D-cache
    asm volatile("mcr p15, 0, %0, c7, c10, 4" :: "r"(0)); // drain write buffer

    *arm9_start = 0;

    // Step 2: ask the ARM7 to reset into the loader. libnds' resetARM7()
    // writes the address to 0x02FFFE34, sends the FIFO command and does the
    // IPC_SYNC handshake. If we stay YELLOW, the ARM7 never answered.
    TAIL_COLOUR(COL_YELLOW);
    reset7(LAUNCH_LOADER_ADDR);

    // Step 3: the ARM7 has jumped to the loader. Park here.
    TAIL_COLOUR(COL_GREEN);

    // The old ARM7 program may have left messages (touch, keys) in the FIFO.
    // Clear our send side and read out anything waiting, so the new program
    // starts with an empty FIFO. IPC_FIFO_CR: enable, clear send, ack error.
    {
        volatile uint32_t *fifo_cr = (volatile uint32_t *)0x04000184;
        volatile uint32_t *fifo_rx = (volatile uint32_t *)0x04100000;
        *fifo_cr = (1u << 15) | (1u << 14) | (1u << 3);
        for (int n = 0; n < 32 && !(*fifo_cr & (1u << 8)); n++)
            (void)*fifo_rx;
    }

    uint32_t last = 0xFFFF;
    uint32_t entry;
    while ((entry = *arm9_start) == 0)
    {
        uint32_t v = *ipc_sync & 0xF;
        if (v != last)
        {
            last = v;
            if (v == LAUNCH_SYNC_LOADER_ALIVE)
                TAIL_COLOUR(COL_CYAN);
            else if (v == LAUNCH_SYNC_COPIED)
                TAIL_COLOUR(COL_BLUE);
            else if (v == LAUNCH_SYNC_RELEASING)
                TAIL_COLOUR(COL_MAGENTA);
            else if (v == LAUNCH_SYNC_BAD_PARAMS)
                TAIL_COLOUR(COL_WHITE);
        }
    }

    TAIL_COLOUR(COL_MAGENTA);

#undef TAIL_COLOUR

    // Jump to the new ARM9 binary (ARM mode, so a plain bx).
    asm volatile("bx %0" :: "r"(entry));
    __builtin_unreachable();
}

launch_result_t launch_go(launch_step_fn step)
{
    if (!have_staged)
        return LAUNCH_ERR_NOT_STAGED;

    // Step 1: put the loader and its parameters in VRAM D, then give the bank
    // to the ARM7. VRAM ignores 8-bit writes, so copy 32 bits at a time.
    if (step)
        step(1, "LOADER TO VRAM D");

    vramSetBankD(VRAM_D_LCD);
    volatile uint32_t *vram = (volatile uint32_t *)VRAM_D;
    const uint32_t *src = (const uint32_t *)launch_loader_bin;
    uint32_t words = (launch_loader_bin_size + 3) / 4;
    for (uint32_t i = 0; i < words; i++)
        vram[i] = src[i];

    const uint32_t *pw = (const uint32_t *)&staged;
    for (uint32_t i = 0; i < sizeof(staged) / 4; i++)
        vram[LAUNCH_PARAMS_OFFSET / 4 + i] = pw[i];

    // Read back the magic word so a bad VRAM write shows up as an error here
    // instead of a hang later.
    if (vram[LAUNCH_PARAMS_OFFSET / 4] != LAUNCH_PARAMS_MAGIC)
    {
        show_colour(COL_WHITE);
        if (step)
            step(1, "VRAM D WRITE FAILED");
        return LAUNCH_ERR_NOT_STAGED;
    }

    vramSetBankD(VRAM_D_ARM7_0x06000000);

    // Switch every background and sprite off on both screens. The screens
    // then show only the backdrop colour, which is what the progress colours
    // change, so the whole screen turns red, yellow, ... and no leftover
    // desktop picture or pointer shows while the new program starts.
    REG_DISPCNT = MODE_0_2D;
    REG_DISPCNT_SUB = MODE_0_2D;
    show_colour(COL_RED);

    // Step 2 onwards: no interrupts. The interrupt handlers live in main RAM,
    // which is about to be overwritten.
    if (step)
        step(2, "RESET ARM7");

    REG_IME = 0;
    DC_FlushAll();

    launch_tail(marker_main, marker_sub, resetARM7);
}
