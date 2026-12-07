// SPDX-License-Identifier: MIT
//
// File Transfer: a small web server so a PC can send files to the SD card
// and fetch them from it with a browser (xfer.c).

#ifndef XFER_H__
#define XFER_H__

#include <nds/ndstypes.h>

#define XFER_IDLE      0
#define XFER_RECEIVING 1
#define XFER_SENDING   2

typedef struct {
    char last[64];        // what happened last, for the window
    char name[64];        // the file moving now
    int dir;              // XFER_IDLE / RECEIVING / SENDING
    u32 done, total;      // bytes of the file moving now
    u32 files_in, files_out, clients;
    u32 card_changed;     // goes up when files or folders were added
    u32 changes;          // goes up whenever `last` changes
} xfer_info_t;

int xfer_start(const char *card_root);   // Wi-Fi must be on; 0 = serving
void xfer_stop(void);
int xfer_running(void);
const volatile xfer_info_t *xfer_info(void);
u32 xfer_ip(void);                        // the DSi's address (network order)

#endif // XFER_H__
