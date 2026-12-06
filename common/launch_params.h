// SPDX-License-Identifier: MIT
//
// Shared between the ARM9 launcher (arm9/source/launch.c) and the tiny ARM7
// loader (loader/loader.c). Keep both sides built from this one header.

#ifndef LAUNCH_PARAMS_H__
#define LAUNCH_PARAMS_H__

#include <stdint.h>

#define LAUNCH_PARAMS_MAGIC     0x4C4E4348u // "LNCH"

// The loader is copied to VRAM D and runs there on the ARM7.
#define LAUNCH_LOADER_ADDR      0x06000000u

// The parameter block sits right after the first instruction of the loader.
#define LAUNCH_PARAMS_OFFSET    4u
// Room reserved for it in loader/loader_start.s (.space). Keep them equal.
#define LAUNCH_PARAMS_SPACE     512u

// Longest command line (the launched file's path, with its NUL) we pass on.
// The loader writes it right after the argv struct at 0x02FFFE70, where
// libnds puts its own (see crt0_device_list.c), so it must stay small.
#define LAUNCH_CMDLINE_MAX      256u

// Section order in launch_params_t.sec[]
enum {
    LAUNCH_SEC_ARM9 = 0,
    LAUNCH_SEC_ARM7,
    LAUNCH_SEC_ARM9I,
    LAUNCH_SEC_ARM7I,
    LAUNCH_SEC_COUNT
};

typedef struct {
    uint32_t src;   // staged copy in main RAM
    uint32_t dst;   // where the program wants it
    uint32_t size;  // bytes, 0 = not present
} launch_section_t;

typedef struct {
    uint32_t magic;
    uint32_t entry9;
    uint32_t entry7;
    uint32_t hdr_src;     // staged copy of the 0x1000-byte cartridge header
    uint32_t hdr_is_dsi;  // also copy the full header to 0x02FFE000
    launch_section_t sec[LAUNCH_SEC_COUNT];
    uint32_t cmdline_len; // bytes including the NUL, 0 = no argv
    char cmdline[LAUNCH_CMDLINE_MAX];
} launch_params_t;

// Progress values the ARM7 loader puts in its IPC_SYNC output nibble. The
// parked ARM9 reads them and turns them into colours on screen.
#define LAUNCH_SYNC_LOADER_ALIVE    4
#define LAUNCH_SYNC_COPIED          5
#define LAUNCH_SYNC_RELEASING       6
#define LAUNCH_SYNC_BAD_PARAMS      0xE

#endif // LAUNCH_PARAMS_H__
