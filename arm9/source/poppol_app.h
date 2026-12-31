// SPDX-License-Identifier: MIT
//
// PopPol's window and tips on screen (his rules are poppol.c, his brain ppm.arm.c).

#ifndef POPPOL_APP_H__
#define POPPOL_APP_H__

#define ME_LEN 40

extern int menu_clock_x;
extern int pp_pending;
extern int pp_view;
extern int pp_chat_scroll;
extern int pb_busy;

int me_name(char *out, int n);
void tip_offer(const char *text, int delay);
void tip_note_open(const char *title);
int brain_tick(void);
void pp_setup(void);
void pp_open(void);
void pp_light(int on);
void brain_done(int best);
void pp_answer(int yes);
void pp_type(char c);
int pp_tick(void);
void draw_pp_face(int x, int y, int face, int sc);
void draw_poppol_body(const Window *wn);
void click_poppol(Window *wn, int cx, int cy);
void big_button(int x, int y, int w, int h, const char *label, int sc);
void render_pop_tab(void);
int pop_tab_touch(int tx, int ty, int mode);
void draw_pp_menu_icon(void);
void draw_menu_clock(void);
int tip_tick(void);
void draw_tip(void);
int tip_click(int cx, int cy);

#endif // POPPOL_APP_H__
