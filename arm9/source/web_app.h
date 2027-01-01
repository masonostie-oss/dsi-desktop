// SPDX-License-Identifier: MIT
//
// Web: its window, bookmarks and history (page reading is web.c, loading is net.c).

#ifndef WEB_APP_H__
#define WEB_APP_H__

extern int web_scroll;
extern int web_hover;
extern int tz_min;
extern int tz_known;
extern int sync_state;
extern char sync_msg[32];
extern int sync_msg_until;

int web_rows(const Window *wn);
void web_go(const char *typed, int push);
void web_add_bookmark(void);
void web_open(void);
int web_tick(void);
void web_type(char c);
void web_clamp_scroll(const Window *wn);
int web_link_at(const Window *wn, int cx, int cy);
void draw_web_body(const Window *wn);
void click_web(Window *wn, int cx, int cy);
void clock_sync_start(void);
void clock_sync_tick(void);
void tz_step(int dir);
void tz_text(char *out, size_t n);

#endif // WEB_APP_H__
