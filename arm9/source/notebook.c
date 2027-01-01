// SPDX-License-Identifier: MIT
//
// Notebook: the text, its cursor, undo, saving and its window.

#include "desktop.h"

static void note_rowcol(int idx, int cols, int *row, int *col);
static int note_read(FILE *f);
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
static u32 note_saved_sum = 0;             // the note as it was last opened or saved
static int note_saved_len = 0;
static int note_bom = 0, note_crlf = 0;    // how the file marks its start and its lines

// ---- letters
// The note holds the file's bytes exactly as they are. An accented letter or
// a curly quote takes two to four bytes (UTF-8): the first is drawn as ?, the
// rest take no room, and the cursor steps over them together.
static int note_nowidth(int i)
{
    u8 c = (u8)note[i];
    if (c == '\r') return 1;
    return (c & 0xC0) == 0x80 && i > 0 && (u8)note[i - 1] >= 0x80;
}
static int note_next(int i)
{
    if (i < note_len) i++;
    while (i < note_len && note_nowidth(i)) i++;
    return i;
}
static int note_prev(int i)
{
    if (i > 0) i--;
    while (i > 0 && note_nowidth(i)) i--;
    return i;
}

// A checksum, to tell whether something has changed since it was saved.
u32 sum_of(const void *p, size_t n)
{
    const u8 *b = p;
    u32 h = 2166136261u;
    while (n--) h = (h ^ *b++) * 16777619u;
    return h;
}

// ---- where the rows of a long note start
// Finding a row means wrapping every word before it, so the start of each
// 32nd row is kept. An edit only forgets the rows after it.
#define ROW_STEP 32
static int row_mark[NOTE_MAX_DSI / ROW_STEP + 2];   // the first letter of row 0, 32, 64...
static int row_marks = 0, row_cols = 0, row_last = -1;  // row_last: the last row, or -1
static int note_ver = 0;                            // goes up with every edit

// The note is different from letter `at` on.
static void note_touched(int at)
{
    note_ver++;
    row_last = -1;
    // a word is looked at as far as a window is wide, so keep well clear
    while (row_marks && row_mark[row_marks - 1] > at - 512) row_marks--;
}

static void note_is_saved(void)
{
    note_ver++;
    note_saved_len = note_len;
    note_saved_sum = sum_of(note, (size_t)note_len);
}

// Is there something in the note that isn't on the card?
int note_changed(void)
{
    if (!note_path[0]) return note_len > 0;
    static int ver = -1, was = 0;                   // adding up 64 KB takes a while: once an edit
    if (ver != note_ver) {
        ver = note_ver;
        was = note_len != note_saved_len || sum_of(note, (size_t)note_len) != note_saved_sum;
    }
    return was;
}

void note_set_cursor(int i)
{
    if (i < 0) i = 0;
    if (i > note_len) i = note_len;
    while (i < note_len && note_nowidth(i)) i++;       // never inside a letter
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
    note_touched(0);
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
    note_touched(a);
    memmove(note + a, note + b, note_len - b + 1);
    note_len -= b - a;
    note_set_cursor(a);
}

static int note_insert(const char *t, int n)
{
    int a, b;
    if (note_sel(&a, &b)) note_delete_range(a, b);
    if (note_len + n > NOTE_MAX) { set_status("NOTE IS FULL"); sound_beep(); return 0; }
    note_touched(note_cur);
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
    if (key == KC_LEFT)  to = (!extend && had) ? a : note_prev(note_cur);
    if (key == KC_RIGHT) to = (!extend && had) ? b : note_next(note_cur);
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
        else if (note_cur > 0) { note_snapshot(2); note_delete_range(note_prev(note_cur), note_cur); }
    } else {
        note_snapshot(note_sel(&a, &b) ? 0 : 1);
        note_insert(&c, 1);
    }
    note_follow = 1;
}

// Edit > CLEAR NOTE
void note_clear(void)
{
    note_touched(0);
    note_len = 0;
    note[0] = 0;
    note_scroll = 0;
    note_set_cursor(0);
}

static void note_blank(void)
{
    note_touched(0);
    note_len = 0;
    note[0] = 0;
    note_path[0] = 0;
    note_scroll = 0;
    note_set_cursor(0);
    note_undo_len = -1;
    note_bom = note_crlf = 0;
    note_is_saved();
}
void note_new(void) { note_blank(); set_status("NEW NOTE"); }

// The note as its file has it: the mark at the start and the line ends it came with.
static int note_write(FILE *f)
{
    if (note_bom && fwrite("\xEF\xBB\xBF", 1, 3, f) != 3) return 0;
    for (int i = 0; i < note_len; ) {                  // whole lines, with the file's own endings
        const char *nl = note_crlf ? memchr(note + i, '\n', (size_t)(note_len - i)) : NULL;
        size_t n = nl ? (size_t)(nl - (note + i)) : (size_t)(note_len - i);
        if (n && fwrite(note + i, 1, n, f) != n) return 0;
        i += (int)n;
        if (nl) { if (fwrite("\r\n", 1, 2, f) != 2) return 0; i++; }
    }
    return 1;
}

// Returns 1 when the note is safely on the card.
int note_save(void)
{
    if (!sd_ok) { set_status("NO SD CARD"); sound_beep(); return 0; }
    if (note_path[0] && copy_uses(note_path)) { set_status("IT'S STILL BEING COPIED"); sound_beep(); return 0; }
    int fresh = !note_path[0];

    if (!note_path[0]) {
        // new notes go in <card>/Documents: note1.txt, note2.txt, ...
        char dir[64];
        find_card_root();
        snprintf(dir, sizeof(dir), "%sDocuments", card_root);
        mkdir(dir, 0777);
        for (int n = 1; n < 1000; n++) {
            snprintf(note_path, sizeof(note_path), "%s/note%d.txt", dir, n);
            if (!file_exists(note_path)) break;
            note_path[0] = 0;
        }
        if (!note_path[0]) { set_status("TOO MANY NOTES"); sound_beep(); return 0; }
    }

    FILE *f = safe_open_w(note_path);
    int ok = f != NULL;
    if (ok) {
        ok = note_write(f);
        if (!ok) { fclose(f); safe_drop(note_path); }
        else ok = safe_commit(f, note_path);
    }
    if (!ok) {
        if (fresh) note_path[0] = 0;                   // it has no file after all
        set_status(not_saved());
        sound_beep();
        return 0;
    }
    note_is_saved();
    sound_done();
    set_status("SAVED");
    return 1;
}

int note_load(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) { set_status(cant_read(path)); return 0; }

    if (!note_read(f)) return 0;
    clip_copy(note_path, sizeof(note_path), path, (int)sizeof(note_path));
    note_is_saved();
    return 1;
}

// Fill the note from an open file, and close it.
static int note_read(FILE *f)
{
    char *buf = note_load_buf;
    // Read one byte past the limit so a file that doesn't fit is refused
    // instead of being cut short (and then saved back truncated).
    size_t n = fread(buf, 1, NOTE_MAX + 1, f);
    fclose(f);
    if (n > NOTE_MAX) { set_status("FILE TOO BIG"); return 0; }

    // Accents, tabs and anything else stay as they are, so saving puts back
    // what was there. Windows line ends (when every line has one) and the
    // UTF-8 mark at the start are taken off here and put back by note_save.
    size_t from = 0, lf = 0, cr = 0, pairs = 0;
    note_bom = n >= 3 && !memcmp(buf, "\xEF\xBB\xBF", 3);
    if (note_bom) from = 3;
    for (size_t i = from; i < n; i++) {
        if (buf[i] == '\r') { cr++; if (i + 1 < n && buf[i + 1] == '\n') pairs++; }
        else if (buf[i] == '\n') lf++;
    }
    note_crlf = lf && cr == lf && pairs == lf;
    note_touched(0);
    note_len = 0;
    for (size_t i = from; i < n; i++)
        if (!note_crlf || buf[i] != '\r') note[note_len++] = buf[i];
    note[note_len] = 0;
    note_scroll = 0;
    note_set_cursor(0);
    note_anchor = -1;
    note_undo_len = -1;
    note_follow = 0;   // show the top of the file
    return 1;
}

// ---- a backup of what isn't saved yet
// While a note has changes that aren't on the card, a copy goes to
// _nds/dsi-desktop-note.bak a few seconds after you stop typing (and at least
// once a minute). It is taken away when the note is saved, or when you leave
// the desktop. So the file is only there at the next start after a crash or a
// power cut, and only then the desktop asks about it.
static int bk_there = 0;             // the file is on the card
static int bk_ver = 0;               // the note_ver it holds
static char bk_name[48];
static int bk_ask = 0;               // found one at the start: ask about it

static void bk_file(char *out, size_t n)
{
    find_card_root();
    snprintf(out, n, "%s_nds/dsi-desktop-note.bak", card_root);
}

int note_backed_up(void) { return bk_there && !bk_ask; }

void note_backup_drop(void)
{
    char p[64];
    bk_ver = -1;
    if (!bk_there || bk_ask) return;             // one that waits for an answer stays
    bk_file(p, sizeof(p));
    remove(p);
    bk_there = 0;
}

// Read it into the note. Its first line says which file it was, if any.
static int bk_read(void)
{
    char p[64], line[PATH_LEN + 4] = "";
    bk_file(p, sizeof(p));
    FILE *f = safe_open_r(p);
    if (!f) return 0;
    if (!fgets(line, sizeof(line), f) || strncmp(line, "NOTE ", 5)) { fclose(f); return 0; }
    line[strcspn(line, "\r\n")] = 0;
    if (!note_read(f)) return 0;
    snprintf(note_path, sizeof(note_path), "%s", line + 5);
    return 1;
}

static void bk_yes(void)
{
    bk_ask = 0;
    if (!bk_read()) { set_status(cant_read(note_path)); sound_beep(); return; }
    if (note_path[0] && !file_exists(note_path)) note_path[0] = 0;
    note_saved_len = -1;                         // it isn't saved
    note_ver++;
    bk_ver = note_ver;                           // and this is what the backup has
    open_window("NOTEBOOK");
    set_status("HERE IT IS. PRESS SAVE");
}

// Not wanted: into the Trash as a text file, in case it is after all.
static void bk_no(void)
{
    char td[64], to[PATH_LEN];
    bk_ask = 0;
    if (!bk_read()) return;
    trash_dir_for(card_root, td, sizeof(td));
    mkdir(td, 0777);
    free_name(to, sizeof(to), td, note_path[0] ? file_name_of(note_path) : "note.txt");
    FILE *f = safe_open_w(to);
    int ok = f && note_write(f);
    if (f) ok = safe_commit(f, to) && ok;
    note_blank();
    if (ok) note_backup_drop();
    set_status(ok ? "IT'S IN THE TRASH" : not_saved());
}

// At the start: is there one?
void note_backup_find(void)
{
    if (!sd_ok || !bk_read()) { note_blank(); return; }
    bk_there = 1;
    char was[PATH_LEN];
    snprintf(was, sizeof(was), "%s", note_path);
    u32 sum = sum_of(note, (size_t)note_len);
    int len = note_len, same = 0;
    if (was[0] && file_exists(was) && note_load(was))      // saved just before the power went?
        same = note_len == len && sum_of(note, (size_t)note_len) == sum;
    note_blank();
    if (same || !len) note_backup_drop();
    else {
        bk_ask = 1;
        snprintf(bk_name, sizeof(bk_name), "%s", was[0] ? file_name_of(was) : "A NEW NOTE");
    }
}

static int note_tick(void)
{
    static int seen = 0, seen_at = 0, since = 0;
    if (bk_ask) {
        if (dlg_kind == DLGK_NONE && !confirm_open && !cam_on && frame > 20)
            ask_two("UNSAVED NOTE FOUND", bk_name, "THE DESKTOP STOPPED BEFORE IT WAS SAVED.", "TRASH IT", "OPEN IT", bk_no, bk_yes);
        return 0;
    }
    if (!sd_ok || note_ver == bk_ver) return 0;
    if (note_ver != seen) {
        seen = note_ver;
        seen_at = frame;
        if (!since) since = frame;
        if (bk_there && !note_changed()) { note_backup_drop(); bk_ver = note_ver; since = 0; }
        return 0;
    }
    if (cam_on || rec_on || (frame - seen_at < 5 * 60 && frame - since < 60 * 60)) return 0;
    since = 0;
    bk_ver = note_ver;
    if (!note_changed()) { note_backup_drop(); bk_ver = note_ver; return 0; }
    char p[64], dir[24];
    bk_file(p, sizeof(p));
    snprintf(dir, sizeof(dir), "%s_nds", card_root);
    mkdir(dir, 0777);
    FILE *f = safe_open_w(p);
    if (!f) return 0;
    fprintf(f, "NOTE %s\n", note_path);
    int ok = note_write(f);
    if (!ok) { fclose(f); safe_drop(p); }
    else if (safe_commit(f, p)) bk_there = 1;
    return 0;
}

static char open_next[PATH_LEN];
static void note_open_next(void)
{
    if (note_load(open_next)) open_window("NOTEBOOK");
    else { set_finder_msg(status_msg); sound_beep(); }
}

// Open a text file, asking first when the note there has changes. The file
// that is already open just comes to the front, as it is.
void note_open(const char *path)
{
    if (note_path[0] && !strcasecmp(path, note_path) && note_changed()) { open_window("NOTEBOOK"); return; }
    snprintf(open_next, sizeof(open_next), "%s", path);
    before_losing(LOSE_NOTE, note_open_next);
}

static void note_new_now(void) { open_window("NOTEBOOK"); note_new(); }
void note_ask_new(void) { before_losing(LOSE_NOTE, note_new_now); }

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
static int is_gap(char c) { return c == ' ' || c == '\t'; }

static void np_wrap(NPos *p, int cols)
{
    if (p->i >= note_len) { if (p->col >= cols) { p->row++; p->col = 0; } return; }
    char c = note[p->i];
    if (c == '\n') return;
    if (p->col >= cols) { p->row++; p->col = 0; return; }
    if (p->col > 0 && !is_gap(c) && is_gap(note[p->i - 1])) {
        int wl = 0;
        for (int k = p->i; k < note_len && !is_gap(note[k]) && note[k] != '\n' && wl <= cols; k++)
            if (!note_nowidth(k)) wl++;
        if (p->col + wl > cols && wl <= cols) { p->row++; p->col = 0; }
    }
}
static void np_begin(NPos *p, int cols) { p->i = note_len && note_nowidth(0) ? note_next(0) : 0; p->row = 0; p->col = 0; np_wrap(p, cols); }
static void np_next(NPos *p, int cols)
{
    if (note[p->i] == '\n') { p->row++; p->col = 0; } else p->col++;
    p->i = note_next(p->i);
    np_wrap(p, cols);
}

// Wrap the whole note once, keeping the marks and the number of rows.
static void note_layout(int cols)
{
    if (cols != row_cols) { row_marks = 0; row_last = -1; row_cols = cols; }
    if (row_last >= 0) return;
    NPos p;
    if (!row_marks) {
        np_begin(&p, cols);
        row_mark[row_marks++] = p.i;
    } else {
        p.i = row_mark[row_marks - 1];
        p.row = (row_marks - 1) * ROW_STEP;
        p.col = 0;
    }
    while (p.i < note_len) {
        np_next(&p, cols);
        if (p.row >= row_marks * ROW_STEP && p.col == 0 && row_marks < (int)(sizeof(row_mark) / sizeof(row_mark[0]))) row_mark[row_marks++] = p.i;
    }
    row_last = p.row;
}

// Start at the kept row before this one, or before this letter.
static void np_near_row(NPos *p, int cols, int row)
{
    note_layout(cols);
    int k = row < 0 ? 0 : row / ROW_STEP;
    if (k >= row_marks) k = row_marks - 1;
    p->i = row_mark[k];
    p->row = k * ROW_STEP;
    p->col = 0;
}
static void np_near_letter(NPos *p, int cols, int i)
{
    note_layout(cols);
    int k = 0, end = row_marks;                     // the last mark at or before i
    while (end - k > 1) {
        int mid = (k + end) / 2;
        if (row_mark[mid] <= i) k = mid; else end = mid;
    }
    np_near_row(p, cols, k * ROW_STEP);
}

static void note_rowcol(int idx, int cols, int *row, int *col)
{
    NPos p;
    np_near_letter(&p, cols, idx);
    while (p.i < idx && p.i < note_len) np_next(&p, cols);
    *row = p.row;
    *col = p.col;
}

// The character position nearest to (row, col).
static int note_index_at(int row, int col, int cols)
{
    NPos p;
    np_near_row(&p, cols, row);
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
    note_layout(notes_cols(wn));
    int last = row_last;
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
    np_near_row(&p, cols, note_scroll);
    while (1) {
        int vr = p.row - note_scroll;
        if (vr >= rows) break;
        int cx = bx + p.col * 4, cy = by + vr * NOTE_ROW_H;
        if (vr >= 0) {
            char c = p.i < note_len ? note[p.i] : 0;
            int in_sel = p.i >= sa && p.i < sb;
            if (in_sel) rect(cx - 1, cy - 1, (c == '\n' ? 2 : 4), NOTE_ROW_H, colour_ui() ? HI : BLACK);
            if ((u8)c >= 127 || (c && c < 32 && c != '\n' && c != '\t')) c = '?';     // not in our font
            if (c && c != '\n' && c != '\t') char_s(cx, cy, c, in_sel ? WHITE : BLACK, 1);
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
    int fit = (wn->w - (NB_REN_X + NB_REN_W + 12)) / 4;
    int plain = msg != status_msg;
    if (!plain && text_w(msg) > fit * 4) {          // too long for here: the menu bar has all of it
        msg = note_path[0] ? file_name_of(note_path) : "UNSAVED";
        plain = 1;
    }
    clip_copy(shown, sizeof(shown), msg, fit);
    if (plain && note_path[0] && note_changed()) {      // a star: not saved yet
        clip_copy(shown, sizeof(shown), msg, fit - 2);
        strcat(shown, " *");
    }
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
        note_ask_new();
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

// ---- EDIT > FIND
// Looks from the cursor on, then from the top, and selects what it finds.
// Capitals don't matter. 1 = found, 2 = found from the top again, 0 = no.
int note_find(const char *what)
{
    int n = (int)strlen(what), a, b;
    int from = note_sel(&a, &b) ? a + 1 : note_cur, last = note_len - n;
    for (int turn = 0; turn < 2; turn++) {
        int i = turn ? 0 : from, end = turn ? (from - 1 < last ? from - 1 : last) : last;
        for (; i <= end; i++) {
            if (tolower((u8)note[i]) != tolower((u8)what[0]) || strncasecmp(note + i, what, (size_t)n)) continue;
            note_set_cursor(i + n);
            note_anchor = i;
            note_edit_kind = 0;
            return turn + 1;
        }
    }
    return 0;
}

// FILE > WORD COUNT, of the selection too.
static void count_words(int i, int end, int *words, int *letters)
{
    int in = 0;
    *words = *letters = 0;
    for (; i < end; i++) {
        if (note_nowidth(i)) continue;
        int space = note[i] == ' ' || note[i] == '\n' || note[i] == '\t';
        if (!space && !in) (*words)++;
        in = !space;
        if (note[i] != '\n') (*letters)++;
    }
}

static void menu_count(void)
{
    int w, l, a, b, lines = note_len > 0;
    for (int i = 0; i < note_len - 1; i++) lines += note[i] == '\n';
    memset(dlg_info, 0, sizeof(dlg_info));
    clip_copy(dlg_info[0], sizeof(dlg_info[0]), note_path[0] ? file_name_of(note_path) : "A NEW NOTE", (DLG_W - 20) / 4);
    count_words(0, note_len, &w, &l);
    snprintf(dlg_info[1], sizeof(dlg_info[1]), "%d WORD%s", w, w == 1 ? "" : "S");
    snprintf(dlg_info[2], sizeof(dlg_info[2]), "%d LETTER%s, WITH THE SPACES", l, l == 1 ? "" : "S");
    snprintf(dlg_info[3], sizeof(dlg_info[3]), "%d LINE%s", lines, lines == 1 ? "" : "S");
    if (note_sel(&a, &b)) {
        count_words(a, b, &w, &l);
        snprintf(dlg_info[4], sizeof(dlg_info[4]), "SELECTED: %d WORD%s", w, w == 1 ? "" : "S");
    }
    dlg_kind = DLGK_INFO;
}

// ---- the app
static void menu_open_note(void)  { open_folder("Documents", "DOUBLE-CLICK A NOTE"); }
static void menu_save(void)       { note_save(); }
static void menu_save_new(void)   { note_path[0] = 0; note_save(); }
static void menu_cut(void)        { note_copy_sel(1); }
static void menu_copy(void)       { note_copy_sel(0); }
static void menu_clear(void)
{
    note_snapshot(0);
    note_clear();
    set_status("NOTE CLEARED");
}
static int notes_type(char ch) { note_type(ch); return 1; }
static int notes_scroll(Window *wn, int dir) { (void)wn; note_follow = 0; note_scroll += dir; return 1; }

// Selecting text: hold L (or A) and move.
static int notes_front(Window *wn, const Pointing *p)
{
    if (!p->down) note_dragging = 0;
    if (!note_dragging) return 0;
    int i = note_index_at_xy(wn, p->x, p->y);
    note_cur = i;
    note_anchor = (i == note_drag_from) ? -1 : note_drag_from;
    return moved_since_click(p->x, p->y);
}

const App app_notebook = {
    .title = "NOTEBOOK", .icon = icon_notes, .w = 150, .h = 100, .space = 2,
    .file = { { "NEW NOTE", note_ask_new }, { "OPEN NOTE...", menu_open_note }, { "SAVE NOTE", menu_save },
              { "SAVE AS NEW", menu_save_new }, { "RENAME NOTE...", rename_note }, { "WORD COUNT", menu_count },
              { "CLOSE WINDOW", close_front } },
    .edit = { { "UNDO", note_undo_do }, { "CUT", menu_cut }, { "COPY", menu_copy }, { "PASTE", note_paste },
              { "SELECT ALL", note_select_all }, { "FIND...", ask_find }, { "FIND NEXT", find_next },
              { "INSERT DATE AND TIME", insert_date_time },
              { "CLEAR NOTE", menu_clear } },
    .draw = draw_notes_body, .click = click_notes, .type = notes_type, .arrow = note_move,
    .scroll = notes_scroll, .front = notes_front, .tick = note_tick,
};
