// SPDX-License-Identifier: MIT
//
// The desktop itself: shared state, the menu-bar battery, the pointer, putting the top screen together, clicks and power saving.

#ifndef DESK_H__
#define DESK_H__

#define IPC_CH       FIFO_USER_01

// Shown in the About box so it is obvious which build is running. Bump it
// whenever a step is delivered.
#define BUILD_TAG "1.2 TEST 7"

#define BATT_W 15   // menu-bar battery, with its nub

// room for any cwd (255) + "/" + file name (255), so paths are never cut short
#define PATH_LEN 520

extern int frame;
extern int sd_ok;
extern char root_path[160];
extern char status_msg[32];
extern int status_until;
extern int battery_frame;
extern char finder_msg[32];
extern int finder_msg_until;
extern int dragging;
extern int drag_dx;
extern int drag_dy;
extern int last_icon;
extern int last_row;
extern int last_row_frame;

void set_status(const char *s);
int battery_level(void);
int battery_charging(void);
void draw_battery(int x, int y);
void set_finder_msg(const char *s);
void desk_mem_init(void);
#define POINTER_N 3
extern int pointer;
const char *pointer_name(void);
void cursor_set(void);
void cursor_init(void);
void cursor_place(int cx, int cy, int show);
void render_top(int cx, int cy, int sel);
extern int click_raised;
extern int click_px, click_py, click_at;
void click(int cx, int cy, int *sel);
int power_tick(u32 held, u32 down);
int lid_is_shut(void);
int hands_off(void);

#endif // DESK_H__
