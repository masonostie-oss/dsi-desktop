// SPDX-License-Identifier: MIT
//
// The Trash: moving things in, putting them back, emptying it.

#include "desktop.h"

static char (*tr_names)[256];
static char (*em_names)[256] = NULL;             // what is being emptied, or NULL
static void trash_put_back(void);
static void trash_stopped(void);
static int trash_job(char *out, size_t n);

void draw_trash_body(const Window *wn)
{
    int x = wn->x, y = wn->y;
    if (!tr_names) trash_scan();
    if (tr_scroll > tr_n - TRW_ROWS) tr_scroll = tr_n - TRW_ROWS;
    if (tr_scroll < 0) tr_scroll = 0;
    char job[40];
    text(x + 6, y + TITLE_H + 3, trash_job(job, sizeof(job)) ? job : tr_n ? "DELETED THINGS WAIT HERE." : "THE TRASH IS EMPTY.", BLACK);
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
    draw_button(x + 58, by, 60, em_names ? "STOP" : "EMPTY TRASH");
}

void click_trash(Window *wn, int cx, int cy)
{
    int x = wn->x, y = wn->y;
    int by = y + wn->h - NB_Y_FROM_BOTTOM;
    if (in_rect(cx, cy, x + 6, by, 48, NB_H)) { trash_put_back(); return; }
    if (in_rect(cx, cy, x + 58, by, 60, NB_H)) { if (em_names) trash_stopped(); else ask_empty_trash(); return; }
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
    // the open note or drawing (or the folder it's in) went: it's unsaved now
    if (path_under(note_path, path)) note_path[0] = 0;
    if (path_under(paint_file, path)) paint_file[0] = 0;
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
    int keep = fscroll;
    load_dir();
    fscroll = keep;
    int f = find_win("DRIVES");
    if (f >= 0) finder_clamp_scroll(&wins[f]);
    set_finder_msg("MOVED TO THE TRASH");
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

// ---- emptying it, a little every frame
// Deletes for good, and only what was in the Trash when EMPTY was pressed:
// something thrown away meanwhile stays. STOP leaves the rest where it is.
#define EM_DEEP 13
static int em_n = 0, em_i = 0, em_deep = 0;      // em_deep: how many folders are open
static int em_bad = 0;                           // things that wouldn't go
static DIR *em_dir[EM_DEEP];
static char em_path[PATH_LEN];                   // what is being deleted now

int trash_emptying(void) { return em_names != NULL; }

static void em_end(void)
{
    while (em_deep) closedir(em_dir[--em_deep]);
    free(em_names);
    em_names = NULL;
}

// Delete em_path if it's a file, or go into it if it's a folder.
static void em_take(int isdir)
{
    DIR *d;
    if (!isdir) em_bad += unlink(em_path) != 0;
    else if (em_deep < EM_DEEP && (d = opendir(em_path))) { em_dir[em_deep++] = d; return; }
    else em_bad++;
    if (em_deep) *strrchr(em_path, '/') = 0;     // back to the folder it was in
}

static void em_step(void)
{
    if (!em_deep) {                              // the next thing in the Trash
        char td[64];
        find_card_root();
        snprintf(td, sizeof(td), "%s_trash", card_root);
        snprintf(em_path, sizeof(em_path), "%s/%s", td, em_names[em_i++]);
        em_take(path_is_dir(em_path));
        return;
    }
    struct dirent *e = readdir(em_dir[em_deep - 1]);
    if (!e) {                                    // this folder is empty now
        closedir(em_dir[--em_deep]);
        em_bad += rmdir(em_path) != 0;
        if (em_deep) *strrchr(em_path, '/') = 0;
        return;
    }
    if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) return;
    size_t l = strlen(em_path);
    if (l + 1 + strlen(e->d_name) >= sizeof(em_path)) { em_bad++; return; }
    snprintf(em_path + l, sizeof(em_path) - l, "/%s", e->d_name);
    em_take(e->d_type == DT_DIR);
}

static void trash_show_again(void)
{
    trash_scan();
    tr_sel = -1;
    if (find_win("DRIVES") >= 0) { int keep = fscroll; load_dir(); fscroll = keep; }
}

static int trash_tick(void)
{
    if (!em_names) return 0;
    int v0 = REG_VCOUNT, room = hands_off() ? 150 : 60, used;
    do {
        if (!em_deep && em_i >= em_n) {
            em_end();
            trash_show_again();
            if (!tr_n) {
                char idx[96];
                snprintf(idx, sizeof(idx), "%s_trash/.where.txt", card_root);
                unlink(idx);
            }
            sound_trash();
            set_status(em_bad ? "SOME COULDN'T BE DELETED" : "TRASH EMPTIED");
            return 1;
        }
        em_step();
        music_keepalive();
        used = REG_VCOUNT - v0;
        if (used < 0) used += 263;
    } while (used < room);
    if ((frame & 31) || find_win("TRASH") < 0) return 0;
    trash_scan();
    return 1;
}

static int trash_job(char *out, size_t n)
{
    if (!em_names) return 0;
    snprintf(out, n, "EMPTYING THE TRASH: %d OF %d", em_i, em_n);
    return 1;
}

void trash_stop(void) { if (em_names) em_end(); }
static void trash_stopped(void)
{
    trash_stop();
    trash_show_again();
    set_status("STOPPED: THE REST IS STILL HERE");
}

static void trash_empty(void)
{
    char td[64];
    if (em_names) return;
    find_card_root();
    snprintf(td, sizeof(td), "%s_trash", card_root);
    trash_scan();
    const char *busy = file_busy(td);
    if (busy) { set_status(busy); sound_beep(); return; }
    if (!tr_n) return;
    em_names = tr_names;                         // the list is the job's now
    em_n = tr_n;
    em_i = em_deep = em_bad = 0;
    tr_names = NULL;
    tr_n = tr_cap = 0;
    tr_sel = -1;
}

// Put the selected item back where it came from (or at the top of the card
// if that folder is gone).
static void trash_put_back(void)
{
    if (em_names) { set_status("STOP EMPTYING IT FIRST"); sound_beep(); return; }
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
    if (em_names) { set_status("STILL EMPTYING IT"); sound_beep(); return; }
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
    .tick = trash_tick, .job = trash_job, .stop = trash_stopped,
};
