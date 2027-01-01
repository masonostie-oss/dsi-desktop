// SPDX-License-Identifier: MIT
//
// Voice Memos: recording from the microphone.

#ifndef MEMOS_H__
#define MEMOS_H__

extern int memo_scanned;
extern int rec_on;

void memo_record_toggle(void);
int memo_tick(void);
void memo_finish_now(void);
const char *memo_recording_to(void);
void memo_play_toggle(void);
void memo_rename(void);
void memo_trash(void);
void draw_memos_body(const Window *wn);
void click_memos(Window *wn, int cx, int cy);

#endif // MEMOS_H__
