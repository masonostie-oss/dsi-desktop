// SPDX-License-Identifier: MIT
//
// Notebook: the text, its cursor, undo, saving and its window.

#include "desktop.h"

static void note_rowcol(int idx, int cols, int *row, int *col);
static int note_index_at(int row, int col, int cols);

int NOTE_MAX = NOTE_MAX_DS;
char *note;
char *note_load_buf;
int note_len = 0;
char note_path[PATH_LEN] = "";   // empty = unsaved new note
int note_scroll = 0;        // first visible line
int note_follow = 1;        // keep the cursor line in view

int note_cur = 0, note_anchor = -1;
static int note_cols = 40;                 // the Notebook's width, set when drawn
static char *text_clip = NULL;             // EDIT > COPY / CUT
static int text_clip_len = 0;
static char *note_undo = NULL;             // EDIT > UNDO: the note before the last change
static int note_undo_len = -1, note_undo_cur = 0;
static int note_last_edit = -1000, note_edit_kind = 0;

void note_set_cursor(int i)
{
    if (i < 0) i = 0;
    if (i > note_len) i = note_len;
    note_cur = i;
    note_anchor = -1;
    note_follow = 1;
}

static int note_sel(int *a, int *b)
{
    if (note_anchor < 0 || note_anchor == note_cur) return 0;
    *a = note_anchor < note_cur ? note_anchor : note_cur;
    *b = note_anchor < note_cur ? note_cur : note_anchor;
    return 1;
}

// Keep a copy for UNDO: before a cut, paste or clear, and before typing that
// starts after a pause or after the cursor moved.
void note_snapshot(int kind)
{
    if (kind && kind == note_edit_kind && frame - note_last_edit < 90) { note_last_edit = frame; return; }
    if (!note_undo) note_undo = malloc(NOTE_MAX + 1);
    if (!note_undo) return;
    memcpy(note_undo, note, note_len + 1);
    note_undo_len = note_len;
    note_undo_cur = note_cur;
    note_edit_kind = kind;
    note_last_edit = frame;
}

void note_undo_do(void)
{
    if (!note_undo || note_undo_len < 0) { set_status("NOTHING TO UNDO"); sound_beep(); return; }
    // swap, so UNDO again puts it back
    char *t = note_load_buf;
    memcpy(t, note, note_len + 1);
    int tl = note_len, tc = note_cur;
    memcpy(note, note_undo, note_undo_len + 1);
    note_len = note_undo_len;
    memcpy(note_undo, t, tl + 1);
    note_undo_len = tl;
    note_set_cursor(note_undo_cur);
    note_undo_cur = tc;
    note_edit_kind = 0;
    set_status("UNDONE");
}

static void note_delete_range(int a, int b)
{
    memmove(note + a, note + b, note_len - b + 1);
    note_len -= b - a;
    note_set_cursor(a);
}

static int note_insert(const char *t, int n)
{
    int a, b;
    if (note_sel(&a, &b)) note_delete_range(a, b);
    if (note_len + n > NOTE_MAX) { set_status("NOTE IS FULL"); sound_beep(); return 0; }
    memmove(note + note_cur + n, note + note_cur, note_len - note_cur + 1);
    memcpy(note + note_cur, t, n);
    note_len += n;
    note_set_cursor(note_cur + n);
    return 1;
}

void note_copy_sel(int cut)
{
    int a, b;
    if (!note_sel(&a, &b)) { set_status("SELECT SOME TEXT FIRST"); sound_beep(); return; }
    if (!text_clip) text_clip = malloc(NOTE_MAX + 1);
    if (!text_clip) return;
    memcpy(text_clip, note + a, b - a);
    text_clip_len = b - a;
    if (cut) { note_snapshot(0); note_delete_range(a, b); set_status("CUT"); }
    else set_status("COPIED");
}

void note_paste(void)
{
    if (!text_clip_len) { set_status("COPY SOME TEXT FIRST"); sound_beep(); return; }
    note_snapshot(0);
    note_insert(text_clip, text_clip_len);
}

void note_select_all(void)
{
    note_anchor = 0;
    note_cur = note_len;
    note_follow = 1;
}

void note_move(int key, int extend)
{
    int keep = note_anchor;
    if (extend && keep < 0) keep = note_cur;
    int a, b;
    int had = note_sel(&a, &b);
    int to = note_cur;
    if (key == KC_LEFT)  to = (!extend && had) ? a : note_cur - 1;
    if (key == KC_RIGHT) to = (!extend && had) ? b : note_cur + 1;
    if (key == KC_UP || key == KC_DOWN) {
        int r, c;
        note_rowcol(note_cur, note_cols, &r, &c);
        r += key == KC_UP ? -1 : 1;
        to = r < 0 ? 0 : note_index_at(r, c, note_cols);
    }
    note_set_cursor(to);
    if (extend) note_anchor = keep;
    note_edit_kind = 0;
}

void note_type(char c)
{
    if (c >= KC_LEFT && c <= KC_DOWN) return;          // see note_key
    int a, b;
    if (c == '\b') {
        if (note_sel(&a, &b)) { note_snapshot(0); note_delete_range(a, b); }
        else if (note_cur > 0) { note_snapshot(2); note_delete_range(note_cur - 1, note_cur); }
    } else {
        note_snapshot(note_sel(&a, &b) ? 0 : 1);
        note_insert(&c, 1);
    }
    note_follow = 1;
}

void note_new(void)
{
    note_len = 0;
    note[0] = 0;
    note_path[0] = 0;
    note_scroll = 0;
    note_set_cursor(0);
    note_undo_len = -1;
    set_status("NEW NOTE");
}

void note_save(void)
{
    if (!sd_ok) { set_status("NO SD CARD"); return; }

    if (!note_path[0]) {
        // new notes go in <card>/Documents: note1.txt, note2.txt, ...
        char dir[64];
        find_card_root();
        snprintf(dir, sizeof(dir), "%sDocuments", card_root);
        mkdir(dir, 0777);
        for (int n = 1; n < 1000; n++) {
            snprintf(note_path, sizeof(note_path), "%s/note%d.txt", dir, n);
            FILE *t = fopen(note_path, "r");
            if (!t) break;
            fclose(t);
            note_path[0] = 0;
        }
        if (!note_path[0]) { set_status("TOO MANY NOTES"); return; }
    }

    FILE *f = safe_open_w(note_path);
    if (!f) { set_status("SAVE FAILED"); note_path[0] = 0; return; }
    size_t wrote = fwrite(note, 1, (size_t)note_len, f);
    int ok = safe_commit(f, note_path);
    set_status(wrote == (size_t)note_len && ok ? "SAVED" : "SAVE FAILED");
}

int note_load(const char *path)
{
    char *buf = note_load_buf;

    FILE *f = fopen(path, "rb");
    if (!f) { set_status("OPEN FAILED"); return 0; }

    // Read one byte past the limit so a file that doesn't fit is refused
    // instead of being cut short (and then saved back truncated).
    size_t n = fread(buf, 1, NOTE_MAX + 1, f);
    fclose(f);
    if (n > NOTE_MAX) { set_status("FILE TOO BIG"); return 0; }

    note_len = 0;
    for (size_t i = 0; i < n; i++) {
        char c = buf[i];
        if (c == '\r') continue;                        // drop Windows CRs
        if (c == '\t') c = ' ';
        if (c == '\n' || (c >= 32 && c < 127))
            note[note_len++] = c;
    }
    note[note_len] = 0;
    note_scroll = 0;
    note_cur = 0;
    note_anchor = -1;
    note_undo_len = -1;
    note_follow = 0;   // show the top of the file

    clip_copy(note_path, sizeof(note_path), path, (int)sizeof(note_path));
    return 1;
}

#define NB_SAVE_W 26
#define NB_NEW_X 36
#define NB_NEW_W 22
#define NB_REN_X 62
#define NB_REN_W 30

#define NOTE_ROW_H 7

static int notes_cols(const Window *wn) { return (wn->w - 16 - 12) / 4; }
static int notes_rows(const Window *wn) { return (wn->h - TITLE_H - 22) / NOTE_ROW_H; }
static int notes_text_y(const Window *wn) { return wn->y + TITLE_H + 4; }

// Word wrap: walk the note one character at a time, knowing the row and
// column each one is drawn at. A word that doesn't fit on the rest of a line
// moves to the next one (unless it is longer than a whole line).
typedef struct { int i, row, col; } NPos;

static void np_wrap(NPos *p, int cols)
{
    if (p->i >= note_len) { if (p->col >= cols) { p->row++; p->col = 0; } return; }
    char c = note[p->i];
    if (c == '\n') return;
    if (p->col >= cols) { p->row++; p->col = 0; return; }
    if (p->col > 0 && c != ' ' && note[p->i - 1] == ' ') {
        int wl = 0;
        while (p->i + wl < note_len && note[p->i + wl] != ' ' && note[p->i + wl] != '\n' && wl <= cols) wl++;
        if (p->col + wl > cols && wl <= cols) { p->row++; p->col = 0; }
    }
}
static void np_begin(NPos *p, int cols) { p->i = 0; p->row = 0; p->col = 0; np_wrap(p, cols); }
static void np_next(NPos *p, int cols)
{
    if (note[p->i] == '\n') { p->row++; p->col = 0; } else p->col++;
    p->i++;
    np_wrap(p, cols);
}

static void note_rowcol(int idx, int cols, int *row, int *col)
{
    NPos p;
    np_begin(&p, cols);
    while (p.i < idx && p.i < note_len) np_next(&p, cols);
    *row = p.row;
    *col = p.col;
}

// The character position nearest to (row, col).
static int note_index_at(int row, int col, int cols)
{
    NPos p;
    np_begin(&p, cols);
    int best = -1;
    while (1) {
        if (p.row > row) break;
        if (p.row == row) {
            if (p.col <= col) best = p.i;
            if (p.i < note_len && note[p.i] == '\n') { if (best < 0) best = p.i; break; }
        }
        if (p.i >= note_len) break;
        np_next(&p, cols);
    }
    return best < 0 ? note_len : best;
}

static int note_line_of(int upto, int cols)
{
    int r, c;
    note_rowcol(upto, cols, &r, &c);
    return r;
}

static void notes_clamp_scroll(const Window *wn)
{
    int rows = notes_rows(wn);
    int last = note_line_of(note_len, notes_cols(wn));
    if (note_follow) {
        int cr = note_line_of(note_cur, notes_cols(wn));
        if (note_scroll > cr) note_scroll = cr;
        if (note_scroll < cr - rows + 1) note_scroll = cr - rows + 1;
    }
    int max = last - rows + 1;
    if (max < 0) max = 0;
    if (note_scroll > max) note_scroll = max;
    if (note_scroll < 0) note_scroll = 0;
}

void draw_notes_body(const Window *wn)
{
    int cols = notes_cols(wn);
    int rows = notes_rows(wn);
    int bx = wn->x + 6;
    int by = notes_text_y(wn);

    note_cols = cols;
    if (note_cur > note_len) note_cur = note_len;
    notes_clamp_scroll(wn);

    int sa = -1, sb = -1;
    note_sel(&sa, &sb);
    int active = (wn == front_win());
    NPos p;
    np_begin(&p, cols);
    while (1) {
        int vr = p.row - note_scroll;
        if (vr >= rows) break;
        int cx = bx + p.col * 4, cy = by + vr * NOTE_ROW_H;
        if (vr >= 0) {
            char c = p.i < note_len ? note[p.i] : 0;
            int in_sel = p.i >= sa && p.i < sb;
            if (in_sel) rect(cx - 1, cy - 1, (c == '\n' ? 2 : 4), NOTE_ROW_H, colour_ui() ? HI : BLACK);
            if (c && c != '\n') char_s(cx, cy, c, in_sel ? WHITE : BLACK, 1);
            if (p.i == note_cur && sa < 0 && active && ((frame >> 4) & 1))
                rect(cx - 1, cy - 1, 1, 7, BLACK);
        }
        if (p.i >= note_len) break;
        np_next(&p, cols);
    }

    // scroll arrows on the right
    int ay = wn->y + TITLE_H + 2;
    int ah = rows * NOTE_ROW_H;
    draw_arrow_box(wn->x + wn->w - 12, ay, 1);
    draw_arrow_box(wn->x + wn->w - 12, ay + ah - 10, 0);

    // button row
    int ty = wn->y + wn->h - NB_Y_FROM_BOTTOM;
    rect(wn->x, ty - 3, wn->w, 1, BLACK);
    draw_button(wn->x + NB_SAVE_X, ty, NB_SAVE_W, "SAVE");
    draw_button(wn->x + NB_NEW_X, ty, NB_NEW_W, "NEW");
    draw_button(wn->x + NB_REN_X, ty, NB_REN_W, "RENAME");

    // status text: message if recent, otherwise the file name
    const char *msg = (frame < status_until) ? status_msg
                    : (note_path[0] ? file_name_of(note_path) : "UNSAVED");
    char shown[24];
    clip_copy(shown, sizeof(shown), msg, (wn->w - (NB_REN_X + NB_REN_W + 12)) / 4);
    text(wn->x + NB_REN_X + NB_REN_W + 6, ty + 2, shown, BLACK);
}

void insert_date_time(void)
{
    struct tm t;
    now_tm(&t);
    char buf[48];
    char hm[12];
    fmt_hm(hm, sizeof(hm), t.tm_hour, t.tm_min);
    snprintf(buf, sizeof(buf), "%04d-%02d-%02d %s", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, hm);
    open_window("NOTEBOOK");
    for (char *p = buf; *p; p++) note_type(*p);
}

int note_dragging = 0, note_drag_from = 0;
int moved_since_click(int cx, int cy)
{
    static int px = -1, py = -1;
    int m = cx != px || cy != py;
    px = cx;
    py = cy;
    return m;
}

int note_index_at_xy(const Window *wn, int cx, int cy)
{
    int r = note_scroll + (cy - notes_text_y(wn) + 1) / NOTE_ROW_H;
    int c = (cx - (wn->x + 6) + 2) / 4;
    if (c < 0) c = 0;
    if (r < 0) r = 0;
    return note_index_at(r, c, notes_cols(wn));
}

void click_notes(Window *wn, int cx, int cy)
{
    if (in_rect(cx, cy, wn->x + 2, notes_text_y(wn) - 2, wn->w - 16,
                notes_rows(wn) * NOTE_ROW_H + 2)) {
        int i = note_index_at_xy(wn, cx, cy);
        note_set_cursor(i);
        note_follow = 0;
        note_dragging = 1;
        note_drag_from = i;
        note_edit_kind = 0;
        return;
    }
    int ty = wn->y + wn->h - NB_Y_FROM_BOTTOM;
    int ay = wn->y + TITLE_H + 2;
    int ah = notes_rows(wn) * NOTE_ROW_H;

    if (in_rect(cx, cy, wn->x + NB_SAVE_X, ty, NB_SAVE_W, NB_H))
        note_save();
    else if (in_rect(cx, cy, wn->x + NB_NEW_X, ty, NB_NEW_W, NB_H))
        note_new();
    else if (in_rect(cx, cy, wn->x + NB_REN_X, ty, NB_REN_W, NB_H))
        rename_note();
    else if (in_rect(cx, cy, wn->x + wn->w - 12, ay, 10, 10)) {
        note_follow = 0;
        note_scroll--;
    } else if (in_rect(cx, cy, wn->x + wn->w - 12, ay + ah - 10, 10, 10)) {
        note_follow = 0;
        note_scroll++;
    }
}
