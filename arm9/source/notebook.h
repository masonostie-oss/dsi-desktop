// SPDX-License-Identifier: MIT
//
// Notebook: the text, its cursor, undo, saving and its window.

#ifndef NOTEBOOK_H__
#define NOTEBOOK_H__

// Notes are 16 KB on a DS and 64 KB on a DSi, which has 16 MB of RAM.
// The buffers come from malloc() in desk_mem_init(), which in DSi mode already
// hands out the full 16 MB.
#define NOTE_MAX_DS  16384
#define NOTE_MAX_DSI 65536

// ---- editing: a text cursor, a selection, a clipboard and one step of undo
// note_cur is where typing goes; note_anchor is the other end of the
// selection (-1 = nothing selected).
#define KC_LEFT  2         // arrow keys on the keyboard (see build_keys)
#define KC_RIGHT 3
#define KC_UP    4
#define KC_DOWN  5

// Folder listings hold 128 entries on a DS and 1024 on a DSi.
#define MAX_ENTS_DS  128
#define MAX_ENTS_DSI 1024

extern int NOTE_MAX;
extern char *note;
extern char *note_load_buf;
extern int note_len;
extern char note_path[520];
extern int note_scroll;
extern int note_follow;
extern int note_cur;
extern int note_anchor;
extern int note_dragging;
extern int note_drag_from;

void note_set_cursor(int i);
void note_snapshot(int kind);
void note_undo_do(void);
void note_copy_sel(int cut);
void note_paste(void);
void note_select_all(void);
void note_move(int key, int extend);
int note_find(const char *what);
void note_type(char c);
void note_new(void);
int note_save(void);
void note_backup_find(void);
void note_backup_drop(void);
int note_backed_up(void);
int note_changed(void);
void note_clear(void);
void note_open(const char *path);
void note_ask_new(void);
u32 sum_of(const void *p, size_t n);
int note_load(const char *path);
void draw_notes_body(const Window *wn);
void insert_date_time(void);
int moved_since_click(int cx, int cy);
int note_index_at_xy(const Window *wn, int cx, int cy);
void click_notes(Window *wn, int cx, int cy);

#endif // NOTEBOOK_H__
