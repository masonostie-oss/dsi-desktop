// SPDX-License-Identifier: MIT
//
// File Transfer: its window (the server is xfer.c).

#ifndef TRANSFER_H__
#define TRANSFER_H__

extern int xf_state;

int xfer_tick(void);
void draw_xfer_body(const Window *wn);
void click_xfer(Window *wn, int cx, int cy);

#endif // TRANSFER_H__
