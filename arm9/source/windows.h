// SPDX-License-Identifier: MIT
//
// Windows: the list, opening, stacking and their frames.

#ifndef WINDOWS_H__
#define WINDOWS_H__

// Up to MAX_WINS windows. wins[nwins - 1] is the front one.
typedef struct {
    int x, y, w, h;
    const char *title;
} Window;

#define TITLE_H 11
#define ROW_H 8

#define PP_ICON_X   122     // PopPol's menu bar icon, right of SPECIAL
#define PP_ICON_W   11

// ---- Notes window
// Buttons (positions relative to the window)
#define NB_Y_FROM_BOTTOM 12
#define NB_H 9
#define NB_SAVE_X 6

extern Window wins[3];
extern int nwins;

Window *front_win(void);
int find_win(const char *title);
int is_finder(const Window *wn);
int is_notes(const Window *wn);
int is_arcade(const Window *wn);
int is_listen(const Window *wn);
int is_time(const Window *wn);
int is_poppol(const Window *wn);
int is_web(const Window *wn);
int is_camera(const Window *wn);
void bring_to_front(int i);
void send_to_back(int i);
void close_win(int i);
int win_at(int x, int y);
void draw_arrow_box(int bx, int by, int up);
void draw_button(int x, int y, int w, const char *label);
const char *file_name_of(const char *path);
int is_settings(const Window *wn);
int is_utilities(const Window *wn);
int is_calc(const Window *wn);
int is_paint(const Window *wn);
int is_memos(const Window *wn);
int is_xfer(const Window *wn);
int win_hidden(int i);
void draw_window(const Window *wn, int active);
Window *open_window(const char *title);

#endif // WINDOWS_H__
