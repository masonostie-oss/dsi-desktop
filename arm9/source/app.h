// SPDX-License-Identifier: MIT
//
// What an app is. Every window on the desktop belongs to one of these.
//
// To make a new app: write one file with its functions and an `App` at the
// end (calculator.c is a small one to copy), and add that App to the list in
// apps.c. It is then in the View menu, on the Spaces tab, and PopPol can open
// it. Everything but the title, size and draw() can be left out.

#ifndef APP_H__
#define APP_H__

// One line of a menu: what it says, and what it does.
typedef struct { const char *label; void (*run)(void); } MenuItem;

#define MENU_MAX 9                     // lines an app's own menu can have

// Where the pointer is and what is held, for the app in front.
typedef struct {
    int x, y;
    int moved;                         // since the last frame
    int over;                          // it is on this window, with no menu or box open
    int down;                          // L or A is held
} Pointing;

typedef struct App {
    const char *title;                 // in the window's title bar, and its name everywhere
    const u16 *icon;                   // 11 x 11, or none
    s16 w, h;                          // the size of its window
    s16 x, y;                          // where it opens; 0, 0 is beside the last one
    u8 space;                          // its place on the Spaces tab from the start, 0 = not there
    u8 hidden;                         // 1 = leave it out of the View menu
    MenuItem file[MENU_MAX], edit[MENU_MAX];      // the FILE and EDIT menus while it is in front

    void (*open)(void);                // when opening it takes more than a window
    void (*opened)(Window *wn);        // its window was just made
    void (*draw)(const Window *wn);    // everything inside the frame
    void (*click)(Window *wn, int cx, int cy);    // L or A pressed inside it
    int (*type)(char ch);              // a letter from the keyboard; 1 = it was used
    void (*arrow)(int key, int shift);  // the arrow keys above the keyboard
    int (*scroll)(Window *wn, int dir);           // Y (-1) or B (1); 1 = it was used
    int (*answer)(u32 down);           // A or B, before anything else gets them; 1 = used
    int (*front)(Window *wn, const Pointing *p);  // every frame while in front; 1 = draw again
    int (*tick)(void);                 // every frame, open or not: 1 = draw again if it is open,
                                       // 2 = draw the desktop again anyway
    int (*job)(char *out, size_t n);   // 1 = it is doing something now, and what (About > ACTIVITY)
    void (*stop)(void);                // stops that
} App;

extern const App *const apps[];
extern const int napps;

const App *app_find(const char *title);
void app_open(const App *a);
void close_front(void);                // FILE > CLOSE WINDOW

extern const App app_drives, app_notebook, app_arcade, app_listen, app_time, app_web, app_poppol,
    app_utilities, app_calculator, app_paint, app_memos, app_transfer, app_camera, app_trash,
    app_settings, app_about;

static inline int is_finder(const Window *wn)   { return wn->app == &app_drives; }
static inline int is_notes(const Window *wn)    { return wn->app == &app_notebook; }
static inline int is_poppol(const Window *wn)   { return wn->app == &app_poppol; }
static inline int is_paint(const Window *wn)    { return wn->app == &app_paint; }

#endif // APP_H__
