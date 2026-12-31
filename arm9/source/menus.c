// SPDX-License-Identifier: MIT
//
// The menu bar and what each menu item does.

#include "desktop.h"

#define NITEMS(a) ((int)(sizeof(a) / sizeof(a[0])))

// The square, View and Special are always the same. File and Edit belong to
// the app in front, so they always act on what you are looking at.
static void open_about(void)    { app_open(&app_about); }
static void open_settings(void) { app_open(&app_settings); }
static void next_song(void)     { listen_skip(1); }
static void screenshot(void)    { shot_pending = 1; }
static void leave_box(void)     { dlg_kind = DLGK_LEAVE; }
static void nothing(void)       { }

static const MenuItem mi_owl[]  = { { "ABOUT DSI DESKTOP", open_about }, { "ACTIVITY", about_activity },
                                    { "SETTINGS", open_settings },
                                    { "RESTART DESKTOP", restart_desktop } };
static const MenuItem mi_spec[] = { { "PLAY/PAUSE MUSIC", listen_toggle }, { "NEXT SONG", next_song },
                                    { "EMPTY TRASH...", ask_empty_trash }, { "TAKE SCREENSHOT (L+R)", screenshot },
                                    { "LEAVE DESKTOP...", leave_box }, { "SHUT DOWN", ask_shut_down } };
static const MenuItem mi_file[] = { { "NEW NOTE", note_ask_new }, { "CLOSE WINDOW", close_front } };
static const MenuItem mi_none[] = { { "NOTHING TO EDIT HERE", nothing } };
static MenuItem mi_view[24];        // every app, made from the list in apps.c

Menu menus[NMENUS] = {
    { NULL,      3,  mi_owl,  NITEMS(mi_owl) },     // drawn as the black square
    { "FILE",    18, mi_file, NITEMS(mi_file) },
    { "EDIT",    40, mi_none, NITEMS(mi_none) },
    { "VIEW",    62, mi_view, 0 },
    { "SPECIAL", 84, mi_spec, NITEMS(mi_spec) },
};

static void use_menu(int m, const MenuItem *own, const MenuItem *other, int nother)
{
    int n = 0;
    while (own && n < MENU_MAX && own[n].label) n++;
    menus[m].items = n ? own : other;
    menus[m].n = n ? n : nother;
}

void menus_refresh(void)
{
    if (!menus[MENU_VIEW].n) {
        int n = 0;
        for (int i = 0; i < napps && n < NITEMS(mi_view) - 1; i++)
            if (!apps[i]->hidden) mi_view[n++].label = apps[i]->title;
        mi_view[n].label = "CLEAN UP DESKTOP";
        mi_view[n++].run = icons_clean_up;
        menus[MENU_VIEW].n = n;
    }
    const Window *fw = front_win();
    use_menu(1, fw ? fw->app->file : NULL, mi_file, NITEMS(mi_file));
    use_menu(2, fw ? fw->app->edit : NULL, mi_none, NITEMS(mi_none));
}

void menu_run(int m, int i)
{
    const MenuItem *it = &menus[m].items[i];
    if (it->run) it->run();
    else app_open(app_find(it->label));      // the View menu's apps
}

#define MENU_ITEM_H 10

int menu_open = -1;

int menu_title_w(int m) { return menus[m].title ? text_w(menus[m].title) + 4 : 11; }

static int menu_width(int m)
{
    int w = 0;
    for (int i = 0; i < menus[m].n; i++) {
        int tw = text_w(menus[m].items[i].label);
        if (tw > w) w = tw;
    }
    return w + 16;
}

int menu_item_at(int m, int cx, int cy)
{
    int x = menus[m].x, y = MENU_H - 1, w = menu_width(m);   // as draw_open_menu
    if (cx < x || cx >= x + w || cy < y + 2) return -1;
    int i = (cy - y - 2) / MENU_ITEM_H;
    return (i < menus[m].n) ? i : -1;
}

void draw_menu_titles(void)
{
    menus_refresh();
    for (int m = 0; m < NMENUS; m++) {
        int x = menus[m].x, w = menu_title_w(m);
        int on = (m == menu_open);
        if (on) rect(x, 0, w, MENU_H - 1, HI);
        if (menus[m].title)
            text(x + 2, 3, menus[m].title, on ? WHITE : BLACK);
        else if (colour_ui() && !on) {      // a little striped badge
            static const u8 stripe[5] = { MINT, GOLD, CORAL, HI, DESK };
            for (int r = 0; r < 5; r++) rect(x + 3, 3 + r, 5, 1, stripe[r]);
        } else {
            rect(x + 3, 3, 5, 5, on ? WHITE : BLACK);
        }
    }
}

void draw_open_menu(int cx, int cy)
{
    if (menu_open < 0) return;
    int m = menu_open;
    int x = menus[m].x, y = MENU_H - 1, w = menu_width(m);
    int h = menus[m].n * MENU_ITEM_H + 4;
    rect(x + 2, y + 2, w, h, BLACK);           // shadow
    rect(x, y, w, h, WHITE);
    frame_rect(x, y, w, h, BLACK);
    int hot = menu_item_at(m, cx, cy);
    for (int i = 0; i < menus[m].n; i++) {
        int iy = y + 2 + i * MENU_ITEM_H;
        if (i == hot) rect(x + 1, iy, w - 2, MENU_ITEM_H, HI);
        u8 ink = i == hot ? WHITE : BLACK;
        text(x + 8, iy + 2, menus[m].items[i].label, ink);
        int open = m == MENU_VIEW ? find_win(menus[m].items[i].label) : -1;
        if (open == nwins - 1 && open >= 0) {        // a tick by the window in front
            static const u8 tick[5] = { 1, 1, 10, 10, 4 };
            for (int j = 0; j < 5; j++)
                for (int k = 0; k < 4; k++)
                    if ((tick[j] >> (3 - k)) & 1) px(x + 3 + k, iy + 2 + j, ink);
        } else if (open >= 0) {                      // a dot by the others that are open
            rect(x + 4, iy + 4, 2, 2, ink);
        }
    }
}
