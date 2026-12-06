// SPDX-License-Identifier: MIT
//
// dsi-desktop launcher: stage an .nds file into RAM, then hand off both CPUs.

#ifndef LAUNCH_H__
#define LAUNCH_H__

#include <stdint.h>

typedef enum {
    LAUNCH_OK = 0,
    LAUNCH_ERR_NEEDS_DSI_MODE,
    LAUNCH_ERR_HEAP_TOO_HIGH,
    LAUNCH_ERR_OPEN,
    LAUNCH_ERR_HEADER,
    LAUNCH_ERR_A9_DEST,
    LAUNCH_ERR_A7_DEST,
    LAUNCH_ERR_A9I_DEST,
    LAUNCH_ERR_A7I_DEST,
    LAUNCH_ERR_OVERLAP,
    LAUNCH_ERR_TOO_BIG,
    LAUNCH_ERR_READ,
    LAUNCH_ERR_NOT_STAGED,
} launch_result_t;

// Short message for a result, e.g. "STAGED OK" or "A7 DEST BAD".
const char *launch_result_str(launch_result_t r);

// Read the ARM9, ARM7 (and on DSi, ARM9i/ARM7i) binaries of an .nds file into
// the staging area. Nothing is run. Safe to call repeatedly.
launch_result_t launch_stage(const char *path);

// The same, with arg1 passed to the program as argv[1] (NULL for none).
launch_result_t launch_stage_arg(const char *path, const char *arg1);

// Info about the last successful launch_stage(), for display.
typedef struct {
    uint32_t entry9, ram9, size9;
    uint32_t entry7, ram7, size7;
    uint32_t size9i, size7i;
    uint8_t unit_code;
} launch_info_t;

const launch_info_t *launch_staged_info(void);

// Step callback: called with the step number (1..3) and a short message
// before each ARM9-side step, so the caller can draw it. It must return
// normally and must not use interrupts (they are off from step 2).
typedef void (*launch_step_fn)(int step, const char *msg);

// Colour markers: the launcher writes the step colour into these palette
// entries (in addition to the backdrop, entry 0 of the main palette). Pass
// NULL for none. With the desktop this is &BG_PALETTE[BLACK] so every black
// pixel on the top screen changes colour.
void launch_set_marker_palette(volatile uint16_t *main_entry,
                               volatile uint16_t *sub_entry);

// Hand off to the staged program. Only returns on error
// (LAUNCH_ERR_NOT_STAGED). Steps and colours:
//
//   1 RED     ARM9 copied the ARM7 loader into VRAM D
//   2 YELLOW  ARM9 asked the ARM7 to reset into the loader, waiting for it
//   3 GREEN   ARM7 answered, ARM9 parked in ITCM waiting to be released
//   4 CYAN    ARM7 loader is running
//   5 BLUE    ARM7 loader finished copying the binaries
//   6 MAGENTA ARM7 loader released the ARM9 and is jumping to the new ARM7
//   E WHITE   ARM7 loader found a bad parameter block
//
// After 6 the new program starts and sets up its own screens.
launch_result_t launch_go(launch_step_fn step);

#endif // LAUNCH_H__
