// SPDX-License-Identifier: MIT
//
// The menu bar and what each menu item does.

#include "desktop.h"

#define NITEMS(a) ((int)(sizeof(a) / sizeof(a[0])))

// OWL, View and Special are always the same. File and Edit follow the front
// window, so they always act on what you are looking at.
static const MenuItem mi_owl[]   = { { "ABOUT DSI DESKTOP", MA_ABOUT }, { "SETTINGS", MA_SETTINGS },
                                     { "RESTART DESKTOP", MA_RESTART } };
static const MenuItem mi_view[]  = { { "DRIVES", MA_DRIVES }, { "NOTEBOOK", MA_NOTEBOOK },
                                     { "ARCADE", MA_ARCADE }, { "LISTEN", MA_LISTEN }, { "TIME", MA_TIME },
                                     { "WEB", MA_WEB }, { "POPPOL", MA_POPPOL },
                                     { "UTILITIES", MA_UTILITIES }, { "CALCULATOR", MA_CALC },
                                     { "PAINT", MA_PAINT }, { "VOICE MEMOS", MA_MEMOS },
                                     { "FILE TRANSFER", MA_XFER },
                                     { "CAMERA", MA_CAMERA },
                                     { "TRASH", MA_TRASH }, { "SETTINGS", MA_SETTINGS },
                                     { "CLEAN UP DESKTOP", MA_CLEAN_UP } };
static const MenuItem mi_spec[]  = { { "PLAY/PAUSE MUSIC", MA_MUSIC_PAUSE }, { "NEXT SONG", MA_MUSIC_NEXT },
                                     { "EMPTY TRASH...", MA_EMPTY_TRASH }, { "TAKE SCREENSHOT (L+R)", MA_SCREENSHOT },
                                     { "LEAVE DESKTOP...", MA_LEAVE }, { "SHUT DOWN", MA_SHUTDOWN } };

static const MenuItem mf_note[]   = { { "NEW NOTE", MA_NEW_NOTE }, { "OPEN NOTE...", MA_OPEN_NOTE },
                                      { "SAVE NOTE", MA_SAVE_NOTE }, { "SAVE AS NEW", MA_SAVE_NEW_NOTE },
                                      { "RENAME NOTE...", MA_RENAME_NOTE }, { "CLOSE WINDOW", MA_CLOSE_WIN } };
static const MenuItem mf_paint[]  = { { "NEW DRAWING", MA_NEW_DRAWING }, { "OPEN DRAWING...", MA_OPEN_DRAWING },
                                      { "SAVE DRAWING", MA_SAVE_DRAWING }, { "SAVE AS NEW", MA_SAVE_NEW_DRAWING },
                                      { "CLOSE WINDOW", MA_CLOSE_WIN } };
static const MenuItem mf_drives[] = { { "OPEN", MA_OPEN_FILE }, { "GET INFO", MA_GET_INFO },
                                      { "NEW FOLDER", MA_NEW_FOLDER }, { "RENAME...", MA_RENAME_FILE },
                                      { "MAKE SHORTCUT", MA_SHORTCUT },
                                      { "MOVE TO TRASH", MA_DELETE }, { "SORT: NAME/SIZE/DATE", MA_SORT },
                                      { "CLOSE WINDOW", MA_CLOSE_WIN } };
static const MenuItem me_drives[] = { { "UNDO", MA_UNDO_DRIVES }, { "CUT", MA_CUT }, { "COPY", MA_COPY }, { "PASTE", MA_PASTE } };
static const MenuItem mf_camera[] = { { "TAKE PHOTOS", MA_CAMERA }, { "ALBUM", MA_ALBUM },
                                      { "CLOSE WINDOW", MA_CLOSE_WIN } };
static const MenuItem mf_memos[] = { { "NEW RECORDING", MA_MEMO_REC }, { "PLAY/STOP", MA_MEMO_PLAY },
                                      { "RENAME...", MA_MEMO_RENAME }, { "MOVE TO TRASH", MA_MEMO_TRASH },
                                      { "CLOSE WINDOW", MA_CLOSE_WIN } };
static const MenuItem mf_web[]    = { { "ADD BOOKMARK", MA_ADD_BOOKMARK }, { "HOME PAGE", MA_WEB_HOME },
                                      { "CLOSE WINDOW", MA_CLOSE_WIN } };
static const MenuItem mf_arcade[] = { { "REFRESH GAMES", MA_REFRESH }, { "CLOSE WINDOW", MA_CLOSE_WIN } };
static const MenuItem mf_listen[] = { { "PLAY/PAUSE", MA_MUSIC_PAUSE }, { "NEXT SONG", MA_MUSIC_NEXT },
                                      { "STOP", MA_MUSIC_STOP }, { "CLOSE WINDOW", MA_CLOSE_WIN } };
static const MenuItem mf_other[]  = { { "NEW NOTE", MA_NEW_NOTE }, { "CLOSE WINDOW", MA_CLOSE_WIN } };
static const MenuItem me_note[]   = { { "UNDO", MA_UNDO_NOTE }, { "CUT", MA_CUT_TEXT }, { "COPY", MA_COPY_TEXT },
                                      { "PASTE", MA_PASTE_TEXT }, { "SELECT ALL", MA_SELECT_ALL },
                                      { "INSERT DATE AND TIME", MA_INSERT_DATE }, { "CLEAR NOTE", MA_CLEAR_NOTE } };
static const MenuItem me_paint[]  = { { "UNDO", MA_UNDO_DRAWING }, { "CLEAR DRAWING", MA_CLEAR_DRAWING } };
static const MenuItem me_none[]   = { { "NOTHING TO EDIT HERE", MA_NONE } };

Menu menus[NMENUS] = {
    { NULL,      3,  mi_owl,  NITEMS(mi_owl) },     // drawn as the black square
    { "FILE",    18, mf_other, NITEMS(mf_other) },
    { "EDIT",    40, me_none, NITEMS(me_none) },
    { "VIEW",    62, mi_view, NITEMS(mi_view) },
    { "SPECIAL", 84, mi_spec, NITEMS(mi_spec) },
};

#define SETM(m, arr) do { menus[m].items = arr; menus[m].n = NITEMS(arr); } while (0)

void menus_refresh(void)
{
    Window *fw = front_win();
    if (fw && is_notes(fw))       { SETM(1, mf_note);   SETM(2, me_note); }
    else if (fw && is_paint(fw))  { SETM(1, mf_paint);  SETM(2, me_paint); }
    else if (fw && is_finder(fw)) { SETM(1, mf_drives); SETM(2, me_drives); }
    else if (fw && is_camera(fw)) { SETM(1, mf_camera); SETM(2, me_none); }
    else if (fw && is_web(fw))    { SETM(1, mf_web);    SETM(2, me_none); }
    else if (fw && is_memos(fw))  { SETM(1, mf_memos);  SETM(2, me_none); }
    else if (fw && is_arcade(fw)) { SETM(1, mf_arcade); SETM(2, me_none); }
    else if (fw && is_listen(fw)) { SETM(1, mf_listen); SETM(2, me_none); }
    else                          { SETM(1, mf_other);  SETM(2, me_none); }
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
        text(x + 8, iy + 2, menus[m].items[i].label, i == hot ? WHITE : BLACK);
    }
}
