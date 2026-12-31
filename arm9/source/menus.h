// SPDX-License-Identifier: MIT
//
// The menu bar and what each menu item does.

#ifndef MENUS_H__
#define MENUS_H__

// Drop-down menus in the menu bar. Click a title with L to open it, then
// click an item; clicking anywhere else closes it.

enum {
    MA_ABOUT, MA_SETTINGS, MA_NEW_NOTE, MA_SAVE_NOTE, MA_CLOSE_WIN,
    MA_INSERT_DATE, MA_CLEAR_NOTE, MA_DRIVES, MA_NOTEBOOK, MA_ARCADE,
    MA_REFRESH, MA_TWILIGHT, MA_SHUTDOWN, MA_CALC, MA_PAINT,
    MA_LISTEN, MA_MUSIC_PAUSE, MA_MUSIC_NEXT, MA_TIME, MA_POPPOL, MA_WEB,
    MA_RENAME_NOTE, MA_RENAME_FILE, MA_SAVE_DRAWING, MA_CLEAR_DRAWING,
    MA_ADD_BOOKMARK, MA_WEB_HOME, MA_LEAVE, MA_UTILITIES, MA_NONE,
    MA_UNDO_DRIVES, MA_CUT, MA_COPY, MA_PASTE, MA_NEW_FOLDER, MA_DELETE, MA_OPEN_FILE,
    MA_OPEN_DRAWING, MA_NEW_DRAWING, MA_SAVE_NEW_DRAWING, MA_CAMERA, MA_ALBUM,
    MA_MUSIC_STOP, MA_GET_INFO, MA_SORT, MA_OPEN_NOTE, MA_SAVE_NEW_NOTE, MA_UNDO_NOTE,
    MA_CUT_TEXT, MA_COPY_TEXT, MA_PASTE_TEXT, MA_SELECT_ALL, MA_UNDO_DRAWING,
    MA_EMPTY_TRASH, MA_TRASH, MA_SCREENSHOT, MA_RESTART,
    MA_CLEAN_UP, MA_SHORTCUT, MA_XFER, MA_MEMOS, MA_MEMO_REC, MA_MEMO_PLAY, MA_MEMO_RENAME, MA_MEMO_TRASH,
};

typedef struct { const char *label; u8 action; } MenuItem;
typedef struct { const char *title; int x; const MenuItem *items; int n; } Menu;

#define NMENUS 5

extern Menu menus[5];
extern int menu_open;

void menus_refresh(void);
int menu_title_w(int m);
int menu_item_at(int m, int cx, int cy);
void draw_menu_titles(void);
void draw_open_menu(int cx, int cy);

#endif // MENUS_H__
