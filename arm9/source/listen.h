// SPDX-License-Identifier: MIT
//
// Listen: the song list and player window.

#ifndef LISTEN_H__
#define LISTEN_H__

extern int lis_scroll;

int is_wav(const char *name);
void listen_scan(void);
int listen_play_path(const char *path, const char *name);
void listen_skip(int dir);
void listen_toggle(void);
void listen_stop(void);
int listen_tick(void);
void lis_clamp_scroll(const Window *wn);
void draw_listen_body(const Window *wn);
void click_listen(Window *wn, int cx, int cy);

#endif // LISTEN_H__
