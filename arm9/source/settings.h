// SPDX-License-Identifier: MIT
//
// Settings.

#ifndef SETTINGS_H__
#define SETTINGS_H__

// Settings: clock, screen brightness, sound volume and battery. Brightness
// and volume are kept in <card>/_nds/dsi-desktop.cfg so they survive a
// restart (the DSi also remembers brightness by itself).

#define TIME_CH FIFO_USER_02   // same as arm7/source/main.c

#define NALARMS 4

#define WT_TAB_H 11
#define WT_BODY_Y (TITLE_H + WT_TAB_H + 2)     // where a window with tabs starts below them

// ---- Settings: six tabs, like the DSi's own System Settings. Whole-DSi
// options live here; options for one app live in that app. The clock itself
// is set in Time (Settings links to it).
enum { SET_DISPLAY, SET_LOOK, SET_SOUND, SET_CLOCK, SET_WIFI, SET_POPPOL, SET_SYSTEM, SET_NTABS };

extern int set_bright;
extern int dim_secs;
extern int wifi_idle_off;
extern int startup_chime;
extern int set_volume;
extern int clock24;
extern int ed_touched;
typedef struct { u8 h, m, on; } Alarm;
extern Alarm alarms[NALARMS];
extern int set_tab;
extern int wf_n;
extern int wf_scroll;

void apply_volume(void);
void settings_load(void);
void settings_save(void);
void fmt_hm(char *out, size_t n, int h, int m);
void fmt_hour(char *out, size_t n, int h);
int weekday_of(int y, int m, int d);
void clock_fields_from_now(void);
void clock_apply(void);
void draw_win_tabs(const Window *wn, const char *const *names, int n, int sel);
int win_tab_at(const Window *wn, int n, int cx, int cy);
void draw_clock_fields(int x, int fy);
int click_clock_fields(int x, int fy, int cx, int cy);
void draw_settings_body(const Window *wn);
void click_settings(Window *wn, int cx, int cy);

#endif // SETTINGS_H__
