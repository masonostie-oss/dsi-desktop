// SPDX-License-Identifier: MIT
//
// The Trash: moving things in, putting them back, emptying it.

#ifndef TRASH_H__
#define TRASH_H__

#define TRW_ROWS 7

#define DLG_W 200
#define DLG_H 60
#define DLG_X ((W - DLG_W) / 2)
#define DLG_Y ((H - DLG_H) / 2 + 4)
#define DLG_BTN_W 40
#define DLG_BTN_Y (DLG_Y + DLG_H - 15)
#define DLG_CANCEL_X (DLG_X + DLG_W - 2 * DLG_BTN_W - 16)
#define DLG_DELETE_X (DLG_X + DLG_W - DLG_BTN_W - 8)

// ---- Drives undo: the last thing done to a file, and how to take it back
enum { DU_NONE, DU_TRASH, DU_RENAME, DU_MOVE, DU_COPY, DU_FOLDER };

extern int confirm_open;
extern int du_kind;
extern char du_a[520];
extern char du_b[520];
extern int tr_n;
extern int tr_sel;
extern int tr_scroll;
extern int tr_cap;

void draw_trash_body(const Window *wn);
void click_trash(Window *wn, int cx, int cy);
void trash_dir_for(const char *path, char *out, size_t n);
void du_set(int kind, const char *a, const char *b);
int trash_move(const char *path);
void ask_delete(int idx);
void trash_scan(void);
int trash_emptying(void);
void trash_stop(void);
void ask_empty_trash(void);
void do_delete(void);
void draw_confirm(void);

#endif // TRASH_H__
