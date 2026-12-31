// SPDX-License-Identifier: MIT
//
// The Trash: moving things in, putting them back, emptying it.

#include "desktop.h"

static char (*tr_names)[256];
static void trash_put_back(void);

void draw_trash_body(const Window *wn)
{
    int x = wn->x, y = wn->y;
    if (!tr_names) trash_scan();
    if (tr_scroll > tr_n - TRW_ROWS) tr_scroll = tr_n - TRW_ROWS;
    if (tr_scroll < 0) tr_scroll = 0;
    text(x + 6, y + TITLE_H + 3, tr_n ? "DELETED THINGS WAIT HERE." : "THE TRASH IS EMPTY.", BLACK);
    rect(x, y + TITLE_H + 10, wn->w, 1, BLACK);
    int ly = y + TITLE_H + 12;
    int more = tr_n > TRW_ROWS;              // room for the scroll arrows
    for (int i = 0; i < TRW_ROWS && tr_scroll + i < tr_n; i++) {
        int k = tr_scroll + i;
        int on = (k == tr_sel);
        rect(x + 2, ly + i * ROW_H, wn->w - (more ? 16 : 4), ROW_H, on ? HI : WHITE);
        char nm[64];
        clip_copy(nm, sizeof(nm), tr_names[k], (wn->w - (more ? 24 : 12)) / 4);
        text(x + 6, ly + i * ROW_H + 1, nm, on ? WHITE : BLACK);
    }
    if (more) {
        draw_arrow_box(x + wn->w - 12, ly, 1);
        draw_arrow_box(x + wn->w - 12, ly + TRW_ROWS * ROW_H - 10, 0);
        char cnt[24];
        snprintf(cnt, sizeof(cnt), "%d ITEMS", tr_n);
        text(x + wn->w - 6 - text_w(cnt), y + TITLE_H + 3, cnt, BLACK);
    }
    int by = y + wn->h - NB_Y_FROM_BOTTOM;
    rect(x, by - 3, wn->w, 1, BLACK);
    draw_button(x + 6, by, 48, "PUT BACK");
    draw_button(x + 58, by, 60, "EMPTY TRASH");
}

void click_trash(Window *wn, int cx, int cy)
{
    int x = wn->x, y = wn->y;
    int by = y + wn->h - NB_Y_FROM_BOTTOM;
    if (in_rect(cx, cy, x + 6, by, 48, NB_H)) { trash_put_back(); return; }
    if (in_rect(cx, cy, x + 58, by, 60, NB_H)) { ask_empty_trash(); return; }
    int ly = y + TITLE_H + 12;
    if (tr_n > TRW_ROWS && in_rect(cx, cy, x + wn->w - 12, ly, 10, 10)) { tr_scroll--; return; }
    if (tr_n > TRW_ROWS && in_rect(cx, cy, x + wn->w - 12, ly + TRW_ROWS * ROW_H - 10, 10, 10)) { tr_scroll++; return; }
    if (cy >= ly && cy < ly + TRW_ROWS * ROW_H) {
        int k = tr_scroll + (cy - ly) / ROW_H;
        tr_sel = k < tr_n ? k : -1;
    }
}

int confirm_open = 0;        // "delete this?" dialog is showing

// ---- the Trash: deleting moves things to <card>/_trash (the same card the
// file is on). _trash/.where.txt remembers where each came from, so the
// Trash window can PUT BACK. EMPTY TRASH deletes them for good.
void trash_dir_for(const char *path, char *out, size_t n)
{
    const char *c = strstr(path, ":/");
    if (c && c - path < 6) snprintf(out, n, "%.*s_trash", (int)(c - path + 2), path);
    else { find_card_root(); snprintf(out, n, "%s_trash", card_root); }
}

int du_kind = DU_NONE;
char du_a[PATH_LEN], du_b[PATH_LEN];   // TRASH/RENAME/MOVE: from, to; COPY/FOLDER: made
void du_set(int kind, const char *a, const char *b)
{
    du_kind = kind;
    snprintf(du_a, sizeof(du_a), "%s", a ? a : "");
    snprintf(du_b, sizeof(du_b), "%s", b ? b : "");
}

static char trash_last[PATH_LEN];   // where trash_move put the last thing

// Is this the Trash folder itself? Moving it into itself would rename it
// into its own inside, and everything in it would be out of reach.
static int is_trash_dir(const char *path)
{
    char td[64];
    trash_dir_for(path, td, sizeof(td));
    size_t tl = strlen(td), pl = strlen(path);
    while (pl > tl && path[pl - 1] == '/') pl--;
    return pl == tl && strncasecmp(path, td, tl) == 0;
}

int trash_move(const char *path)
{
    char td[64], to[PATH_LEN], idx[96];
    if (is_trash_dir(path)) return 0;
    trash_dir_for(path, td, sizeof(td));
    mkdir(td, 0777);
    free_name(to, sizeof(to), td, file_name_of(path));
    if (rename(path, to) != 0) return 0;
    safe_drop(path);                     // a cut-short save of it goes too, or it would come back
    snprintf(trash_last, sizeof(trash_last), "%s", to);
    snprintf(idx, sizeof(idx), "%s/.where.txt", td);
    FILE *f = safe_open_r(idx);          // brings back one a power cut left as .new
    if (f) fclose(f);
    f = fopen(idx, "ab");
    if (f) { fprintf(f, "%s\t%s\n", file_name_of(to), path); fclose(f); }
    return 1;
}

void ask_delete(int idx)
{
    char path[PATH_LEN];
    path_in_cwd(path, sizeof(path), ents[idx].name);
    if (is_trash_dir(path)) { set_finder_msg("THE TRASH CAN'T GO IN THE TRASH"); sound_beep(); return; }
    const char *busy = file_busy(path);
    if (busy) { set_finder_msg(busy); sound_beep(); return; }
    if (!trash_move(path)) { set_finder_msg("COULDN'T MOVE IT TO THE TRASH"); sound_beep(); return; }
    du_set(DU_TRASH, path, trash_last);
    sound_trash();
    // the open note or drawing (or the folder it's in) went: it's unsaved now
    size_t pl = strlen(path);
    if (note_path[0] && !strncmp(note_path, path, pl) && (!note_path[pl] || note_path[pl] == '/')) note_path[0] = 0;
    if (paint_file[0] && !strncmp(paint_file, path, pl) && (!paint_file[pl] || paint_file[pl] == '/')) paint_file[0] = 0;
    int keep = fscroll;
    load_dir();
    fscroll = keep;
    int f = find_win("DRIVES");
    if (f >= 0) finder_clamp_scroll(&wins[f]);
    set_finder_msg("MOVED TO THE TRASH");
}

// Delete a file or a whole folder, for good. Only used on the Trash.
static int rm_tree(const char *path, int depth)
{
    struct stat st;
    if (stat(path, &st) != 0) return 0;
    if (!S_ISDIR(st.st_mode)) return unlink(path) == 0;
    if (depth > 12) return 0;
    DIR *d = opendir(path);
    if (d) {
        struct dirent *e;
        char sub[PATH_LEN];
        while ((e = readdir(d))) {
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
            snprintf(sub, sizeof(sub), "%s/%s", path, e->d_name);
            rm_tree(sub, depth + 1);
            music_keepalive();
        }
        closedir(d);
    }
    return rmdir(path) == 0;
}

// Everything in _trash is listed (long names and names starting with a dot
// too), so PUT BACK can reach it all. Only our own index file is left out.
#define TR_MAX 1024
static char (*tr_names)[256] = NULL;
int tr_n = 0, tr_sel = -1, tr_scroll = 0, tr_cap = 0;

void trash_scan(void)
{
    tr_n = 0;
    if (!sd_ok) return;
    if (!tr_names) {
        tr_cap = 64;
        tr_names = malloc(tr_cap * sizeof(*tr_names));
        if (!tr_names) { tr_cap = 0; return; }
    }
    char td[64];
    find_card_root();
    snprintf(td, sizeof(td), "%s_trash", card_root);
    DIR *d = opendir(td);
    if (!d) { tr_sel = -1; return; }
    struct dirent *e;
    while ((e = readdir(d)) && tr_n < TR_MAX) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") ||
            !strcasecmp(e->d_name, ".where.txt") || !strcasecmp(e->d_name, ".where.txt.new")) continue;
        if (tr_n >= tr_cap) {
            int nc = tr_cap * 2 > TR_MAX ? TR_MAX : tr_cap * 2;
            void *nb = realloc(tr_names, nc * sizeof(*tr_names));
            if (!nb) break;
            tr_names = nb;
            tr_cap = nc;
        }
        snprintf(tr_names[tr_n++], sizeof(tr_names[0]), "%s", e->d_name);
        music_keepalive();
    }
    closedir(d);
    if (tr_sel >= tr_n) tr_sel = -1;
}

static void trash_empty(void)
{
    char td[64];
    find_card_root();
    snprintf(td, sizeof(td), "%s_trash", card_root);
    trash_scan();
    if (file_busy(td)) { set_status("SOMETHING IN IT IS IN USE"); sound_beep(); return; }
    int gone = 0;
    for (int i = 0; i < tr_n; i++) {
        char p[PATH_LEN];
        snprintf(p, sizeof(p), "%s/%s", td, tr_names[i]);
        gone += rm_tree(p, 0);
    }
    char idx[96];
    snprintf(idx, sizeof(idx), "%s/.where.txt", td);
    unlink(idx);
    trash_scan();
    sound_trash();
    set_status(tr_n ? "SOME COULDN'T BE DELETED" : "TRASH EMPTIED");
    (void)gone;
    if (find_win("DRIVES") >= 0) load_dir();
}

// Put the selected item back where it came from (or at the top of the card
// if that folder is gone).
static void trash_put_back(void)
{
    if (tr_sel < 0 || tr_sel >= tr_n) { set_status("PICK SOMETHING FIRST"); sound_beep(); return; }
    char td[64], idx[96], from[PATH_LEN], back[PATH_LEN] = "";
    find_card_root();
    snprintf(td, sizeof(td), "%s_trash", card_root);
    snprintf(idx, sizeof(idx), "%s/.where.txt", td);
    snprintf(from, sizeof(from), "%s/%s", td, tr_names[tr_sel]);
    // read the index, keep every line except this item's
    FILE *f = safe_open_r(idx);
    char *keep = NULL;
    size_t kl = 0;
    if (f) {
        fseek(f, 0, SEEK_END);
        long sz = ftell(f);
        fseek(f, 0, SEEK_SET);
        keep = malloc(sz + 1);
        char line[PATH_LEN + 80];
        while (keep && fgets(line, sizeof(line), f)) {
            char *tab = strchr(line, '\t');
            size_t nl = tab ? (size_t)(tab - line) : 0;
            if (tab && nl == strlen(tr_names[tr_sel]) && !strncmp(line, tr_names[tr_sel], nl)) {
                snprintf(back, sizeof(back), "%s", tab + 1);
                back[strcspn(back, "\r\n")] = 0;
                continue;
            }
            size_t l = strlen(line);
            memcpy(keep + kl, line, l);
            kl += l;
        }
        fclose(f);
    }
    char dir[PATH_LEN], to[PATH_LEN];
    const char *slash = back[0] ? strrchr(back, '/') : NULL;
    if (slash) snprintf(dir, sizeof(dir), "%.*s", (int)(slash - back), back);
    if (!slash || !path_is_dir(dir)) snprintf(dir, sizeof(dir), "%.*s", (int)strlen(card_root) - 1, card_root);
    free_name(to, sizeof(to), dir, back[0] ? file_name_of(back) : tr_names[tr_sel]);
    if (file_busy(from) || rename(from, to) != 0) { free(keep); set_status("COULDN'T PUT IT BACK"); sound_beep(); return; }
    if (keep && (f = safe_open_w(idx))) { fwrite(keep, 1, kl, f); safe_commit(f, idx); }
    free(keep);
    trash_scan();
    tr_sel = -1;
    set_status("PUT BACK");
    sound_tick();
    if (find_win("DRIVES") >= 0) load_dir();
}

void ask_empty_trash(void)
{
    trash_scan();
    if (!tr_n) { set_status("THE TRASH IS EMPTY"); return; }
    confirm_open = 1;
}

void do_delete(void)
{
    trash_empty();
}

void draw_confirm(void)
{
    rect(DLG_X + 2, DLG_Y + 2, DLG_W, DLG_H, BLACK);
    rect(DLG_X, DLG_Y, DLG_W, DLG_H, WHITE);
    frame_rect(DLG_X, DLG_Y, DLG_W, DLG_H, BLACK);
    frame_rect(DLG_X + 2, DLG_Y + 2, DLG_W - 4, DLG_H - 4, BLACK);

    // trash icon on the left, like an alert box
    blit_icon(icon_trash, DLG_X + 10, DLG_Y + 10, 0);

    char line[72];
    snprintf(line, sizeof(line), "EMPTY THE TRASH?");
    text(DLG_X + 30, DLG_Y + 10, line, BLACK);
    snprintf(line, sizeof(line), "%d THING%s WILL BE DELETED FOR GOOD.", tr_n, tr_n == 1 ? "" : "S");
    text(DLG_X + 30, DLG_Y + 18, line, BLACK);
    text(DLG_X + 30, DLG_Y + 28, "THIS CAN'T BE UNDONE.", BLACK);

    draw_button(DLG_CANCEL_X, DLG_BTN_Y, DLG_BTN_W, "CANCEL");
    draw_button(DLG_DELETE_X, DLG_BTN_Y, DLG_BTN_W, "EMPTY");
    frame_rect(DLG_DELETE_X - 2, DLG_BTN_Y - 2, DLG_BTN_W + 4, NB_H + 4, BLACK);
}

// ---- the app
static void trash_opened(Window *wn) { (void)wn; trash_scan(); }
static int trash_scroll(Window *wn, int dir)
{
    (void)wn;
    if (tr_n <= TRW_ROWS) return 0;
    tr_scroll += dir;                   // clamped when drawn
    return 1;
}

const App app_trash = {
    .title = "TRASH", .icon = icon_trash, .w = 150, .h = 92,
    .opened = trash_opened, .draw = draw_trash_body, .click = click_trash, .scroll = trash_scroll,
};
