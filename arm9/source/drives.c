// SPDX-License-Identifier: MIT
//
// Drives: the file browser, copy and paste, and undo.

#include "desktop.h"

int MAX_ENTS = MAX_ENTS_DS;

static int fsort = 0;            // Drives: 0 by name, 1 by size, 2 by date

Ent *ents;

int nents = 0;
static char fdrag_name[NAME_MAX_LEN];   // what is being dragged
static char fdrag_dir[256];
int fscroll = 0;
int fsel = -1;
static char cwd_str[256] = "";

static int at_root(void)
{
    // paths look like "sd:/" or "fat:/" at the root
    const char *colon = strchr(cwd_str, ':');
    if (!colon) return 1;
    return colon[1] == 0 || (colon[1] == '/' && colon[2] == 0);
}

// The size comes with the name in BlocksDS's folder list. Asking for each
// file by name instead makes the card search the whole folder every time.
static u32 listed_size(const struct dirent *e)
{
#ifdef __arm__
    return (u32)((const struct libnds_dirent *)e)->file_size;
#else
    struct stat st;                          // the PC test
    return stat(e->d_name, &st) == 0 ? (u32)st.st_size : 0;
#endif
}

static u32 file_time(const char *name)
{
    struct stat st;
    return stat(name, &st) == 0 ? (u32)st.st_mtime : 0;
}

static void add_ent(const char *name, int dir, u32 size)
{
    if (nents >= MAX_ENTS) return;
    if (strlen(name) > NAME_MAX_LEN - 1) return; // can't hold it, so don't show a wrong name
    strcpy(ents[nents].name, name);
    ents[nents].dir = (u8)dir;
    ents[nents].size = size;
    ents[nents].mtime = fsort == 2 && strcmp(name, "..") ? file_time(name) : 0;    // only asked for when needed
    nents++;
}

// The list can be read again while a file is being dragged (a copy or a
// recording just finished): find the same file again, or let go of it.
static void fdrag_follow(void)
{
    if (fdrag_idx < 0) return;
    fdrag_idx = -1;
    if (!strcmp(fdrag_dir, cwd_str))
        for (int i = 0; i < nents; i++)
            if (!strcmp(ents[i].name, fdrag_name)) fdrag_idx = i;
    if (fdrag_idx < 0) fdrag_active = 0;
}

static int read_dir(void);

// A note or drawing whose save was cut short by a power cut is still here as
// NAME.TXT.new, whole. Give it its name back, when nothing else has it.
static int is_cut_short(const char *n)
{
    size_t l = strlen(n);
    return l > 8 && l < NAME_MAX_LEN && !strcmp(n + l - 4, ".new") &&
           (!strncasecmp(n + l - 8, ".txt", 4) || !strncasecmp(n + l - 8, ".bmp", 4));
}

static int rescue_saves(void)
{
    char got[4][NAME_MAX_LEN];
    int n = 0, back = 0;
    DIR *d = opendir(".");
    if (!d) return 0;
    struct dirent *e;
    while ((e = readdir(d)) && n < 4)
        if (e->d_type != DT_DIR && is_cut_short(e->d_name)) strcpy(got[n++], e->d_name);
    closedir(d);
    while (n--) {
        char base[NAME_MAX_LEN];
        snprintf(base, sizeof(base), "%.*s", (int)strlen(got[n]) - 4, got[n]);
        if (!file_exists(base) && rename(got[n], base) == 0) { set_finder_msg("GOT BACK AN UNFINISHED SAVE"); back = 1; }
    }
    return back;
}

void load_dir(void)
{
    if (read_dir() && rescue_saves()) read_dir();
    fdrag_follow();
}

// Folders stay first; each group is sorted the chosen way. A list of numbers
// is sorted, and the entries then move once each: they are 268 bytes.
static int ent_order(const void *a, const void *b)
{
    int i = *(const u16 *)a, j = *(const u16 *)b, c = 0;
    const Ent *x = &ents[i], *y = &ents[j];
    if (x->dir != y->dir) return y->dir - x->dir;
    if (fsort == 1) c = (x->size < y->size) - (x->size > y->size);
    else if (fsort == 2) c = (x->mtime < y->mtime) - (x->mtime > y->mtime);
    else c = strcasecmp(x->name, y->name);
    return c ? c : i - j;
}

static void sort_ents(int first)
{
    int n = nents - first;
    u16 *order = n > 1 ? malloc((size_t)n * sizeof(u16)) : NULL;
    if (!order) return;
    for (int i = 0; i < n; i++) order[i] = (u16)(first + i);
    qsort(order, (size_t)n, sizeof(u16), ent_order);
    for (int i = 0; i < n; i++) {            // follow each ring of moves round
        if (order[i] == first + i) continue;
        Ent t = ents[first + i];
        int at = i;
        while (order[at] != first + i) {
            int from = order[at] - first;
            ents[first + at] = ents[first + from];
            order[at] = (u16)(first + at);
            at = from;
        }
        ents[first + at] = t;
        order[at] = (u16)(first + at);
    }
    free(order);
}

// Returns 1 when a cut-short save (*.new) is among the files.
static int read_dir(void)
{
    int cut_short = 0;
    nents = 0;
    fscroll = 0;
    fsel = -1;

    if (!getcwd(cwd_str, sizeof(cwd_str)))
        strcpy(cwd_str, "?");

    if (!at_root())
        add_ent("..", 1, 0);

    DIR *d = opendir(".");
    if (!d) return 0;

    // One reading finds everything. Only a folder with more than fits is read
    // again, folders first, so none of those are left out.
    for (int pass = 0; pass < 3; pass++) {
        if (pass == 1) {
            if (nents < MAX_ENTS) break;
            nents = at_root() ? 0 : 1;
        }
        if (pass) rewinddir(d);
        struct dirent *e;
        while ((e = readdir(d)) != NULL) {
            music_keepalive();
            if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0)
                continue;
            int is_dir = (e->d_type == DT_DIR);
            if (pass == 0 || is_dir == (pass == 1))
                add_ent(e->d_name, is_dir, is_dir ? 0 : listed_size(e));
            if (!is_dir && is_cut_short(e->d_name)) cut_short = 1;
        }
    }
    closedir(d);

    sort_ents(nents && !strcmp(ents[0].name, "..") ? 1 : 0);
    return cut_short;
}

static void enter_dir(const char *name)
{
    if (chdir(name) == 0)
        load_dir();
}

int is_txt(const char *name)
{
    size_t n = strlen(name);
    if (n < 5) return 0;
    const char *e = name + n - 4;
    return e[0] == '.' &&
           (e[1] == 't' || e[1] == 'T') &&
           (e[2] == 'x' || e[2] == 'X') &&
           (e[3] == 't' || e[3] == 'T');
}

int is_nds(const char *name)
{
    size_t n = strlen(name);
    if (n < 5) return 0;
    const char *e = name + n - 4;
    return e[0] == '.' &&
           (e[1] == 'n' || e[1] == 'N') &&
           (e[2] == 'd' || e[2] == 'D') &&
           (e[3] == 's' || e[3] == 'S');
}

// "<cwd>/<name>" into out.
void path_in_cwd(char *out, size_t outsz, const char *name)
{
    size_t cl = strlen(cwd_str);
    const char *sep = (cl > 0 && cwd_str[cl - 1] == '/') ? "" : "/";
    snprintf(out, outsz, "%s%s%s", cwd_str, sep, name);
}

// ---- SD card window
static int finder_list_y(const Window *wn) { return wn->y + TITLE_H + 12; }
static int finder_rows(const Window *wn)   { return (wn->h - TITLE_H - 12 - 4) / ROW_H; }

void finder_clamp_scroll(const Window *wn)
{
    int max = nents - finder_rows(wn);
    if (max < 0) max = 0;
    if (fscroll > max) fscroll = max;
    if (fscroll < 0) fscroll = 0;
}

void draw_small_file_icon(int x, int y, int dir, u8 fg, u8 bg)
{
    if (dir) {
        rect(x, y, 3, 1, fg);
        rect(x, y + 1, 7, 5, fg);
        rect(x + 1, y + 2, 5, 3, bg);
    } else {
        rect(x + 1, y, 5, 6, fg);
        rect(x + 2, y + 1, 3, 4, bg);
    }
}

void draw_finder_body(const Window *wn)
{
    int x = wn->x, y = wn->y, w = wn->w;

    if (!sd_ok) {
        text(x + 8, y + TITLE_H + 8, "NO SD CARD", BLACK);
        return;
    }

    int max_chars = (w - 12) / 4;
    char line[64];
    if (frame < finder_msg_until) {
        clip_copy(line, sizeof(line), finder_msg, max_chars);
    } else {
        int len = (int)strlen(cwd_str);
        const char *shown = cwd_str;
        if (len > max_chars) shown = cwd_str + (len - max_chars);
        clip_copy(line, sizeof(line), shown, max_chars);
    }
    text(x + 6, y + TITLE_H + 3, line, BLACK);
    rect(x, y + TITLE_H + 10, w, 1, BLACK);

    int list_y = finder_list_y(wn);
    int rows = finder_rows(wn);
    int name_chars = (w - 16 - 15) / 4 - 6;

    for (int i = 0; i < rows; i++) {
        int idx = fscroll + i;
        if (idx >= nents) break;
        int ry = list_y + i * ROW_H;
        int sel = (idx == fsel);
        u8 fg = sel ? WHITE : BLACK;
        u8 bg = sel ? HI : WHITE;

        rect(x + 2, ry, w - 16, ROW_H, bg);
        draw_small_file_icon(x + 5, ry + 1, ents[idx].dir, fg, bg);

        char buf[64];
        clip_copy(buf, sizeof(buf), ents[idx].name, name_chars);
        text(x + 15, ry + 1, buf, fg);
        // a size (or, sorted by date, the date) on the right
        char sz[12] = "";
        const Ent *e = &ents[idx];
        if (fsort == 2 && e->mtime) {
            time_t tt = (time_t)e->mtime;
            struct tm *g = gmtime(&tt);
            if (g) snprintf(sz, sizeof(sz), "%02d-%02d", g->tm_mon + 1, g->tm_mday);
        } else if (!e->dir) {
            u32 b = e->size;
            if (b < 1000) snprintf(sz, sizeof(sz), "%luB", (unsigned long)b);
            else if (b < 1000000) snprintf(sz, sizeof(sz), "%luK", (unsigned long)((b + 1023) / 1024));
            else if (b < 100000000) snprintf(sz, sizeof(sz), "%lu.%luM", (unsigned long)(b >> 20), (unsigned long)(((b & 0xFFFFF) * 10) >> 20));
            else snprintf(sz, sizeof(sz), "%luM", (unsigned long)(b >> 20));
        }
        if (sz[0]) text(x + w - 16 - text_w(sz), ry + 1, sz, fg);
    }

    if (nents == 0)
        text(x + 8, list_y + 2, "EMPTY", BLACK);

    draw_arrow_box(x + w - 12, list_y, 1);
    draw_arrow_box(x + w - 12, list_y + rows * ROW_H - 10, 0);
}

// file drag toward the trash
int fdrag_idx = -1;     // row pressed in the SD card list, or -1
int fdrag_active = 0;   // moved far enough to count as a drag
int fdrag_sx, fdrag_sy;

// The trash icon counts as a drop target only where no window covers it.
int over_trash(int x, int y)
{
    return icon_hit(ICON_TRASH, x, y) && win_at(x, y) < 0;
}

// FILE > GET INFO on the row picked in Drives
void get_info(void)
{
    if (fsel < 0 || fsel >= nents || !strcmp(ents[fsel].name, "..")) { set_finder_msg("PICK A FILE FIRST"); sound_beep(); return; }
    const Ent *e = &ents[fsel];
    char nm[48];
    clip_copy(nm, sizeof(nm), e->name, (DLG_W - 20) / 4);
    snprintf(dlg_info[0], sizeof(dlg_info[0]), "%s", nm);
    const char *kind = e->dir ? "FOLDER" : is_txt(e->name) ? "TEXT" : is_nds(e->name) ? "DS PROGRAM OR GAME"
                     : name_is_bmp(e->name) ? "PICTURE" : is_wav(e->name) ? "SOUND" : "FILE";
    snprintf(dlg_info[1], sizeof(dlg_info[1]), "KIND: %s", kind);
    if (e->dir) snprintf(dlg_info[2], sizeof(dlg_info[2]), "SIZE: -");
    else snprintf(dlg_info[2], sizeof(dlg_info[2]), "SIZE: %lu BYTES", (unsigned long)e->size);
    time_t tt = (time_t)file_time(e->name);
    struct tm *g = tt ? gmtime(&tt) : NULL;
    if (g) snprintf(dlg_info[3], sizeof(dlg_info[3]), "CHANGED: %04d-%02d-%02d %02d:%02d", g->tm_year + 1900,
                    g->tm_mon + 1, g->tm_mday, g->tm_hour, g->tm_min);
    else snprintf(dlg_info[3], sizeof(dlg_info[3]), "CHANGED: ?");
    char where[48];
    int len = (int)strlen(cwd_str), fit = (DLG_W - 50) / 4;
    clip_copy(where, sizeof(where), len > fit ? cwd_str + len - fit : cwd_str, fit);
    snprintf(dlg_info[4], sizeof(dlg_info[4]), "IN: %s", where);
    for (int i = 0; i < 5; i++)
        for (char *c = dlg_info[i]; *c; c++) *c = (char)toupper((unsigned char)*c);
    dlg_kind = DLGK_INFO;
}

void drives_sort_next(void)
{
    fsort = (fsort + 1) % 3;
    load_dir();
    static const char *const n[3] = { "SORTED BY NAME", "SORTED BY SIZE", "SORTED BY DATE" };
    set_finder_msg(n[fsort]);
}

// EDIT > CUT or COPY remembers the selected file or folder; PASTE puts it in
// the folder Drives is showing. A cut moves it (a rename, so it is quick);
// a copy is done a piece every frame, so big files don't freeze anything.
static char clip_path[PATH_LEN] = "";
static int clip_cut = 0;

typedef struct { char from[PATH_LEN], to[PATH_LEN]; } CopyJob;
static CopyJob *cj = NULL;
static int cj_n = 0, cj_i = 0, cj_max = 0, cj_files = 0;
static int cj_failed = 0, cj_short = 0;     // files that didn't copy; not everything fitted the list
static FILE *cj_in = NULL, *cj_out = NULL;
static u8 *cj_buf = NULL;
static u32 cj_done = 0, cj_size = 0;

int path_is_dir(const char *p)
{
    struct stat st;
    return stat(p, &st) == 0 && S_ISDIR(st.st_mode);
}

void clip_take(int cut)
{
    if (fsel < 0 || fsel >= nents || !strcmp(ents[fsel].name, "..")) {
        set_finder_msg("PICK A FILE FIRST");
        sound_beep();
        return;
    }
    path_in_cwd(clip_path, sizeof(clip_path), ents[fsel].name);
    clip_cut = cut;
    char m[40], nm[24];
    clip_copy(nm, sizeof(nm), ents[fsel].name, 18);
    snprintf(m, sizeof(m), "%s %s", cut ? "CUT" : "COPIED", nm);
    set_finder_msg(m);
}

// A free name for <name> in <dir>: NAME.EXT, NAME COPY.EXT, NAME COPY 2.EXT...
// Never one that is taken: with none left, <out> is empty and using it fails.
void free_name(char *out, size_t n, const char *dir, const char *name)
{
    const char *dot = strrchr(name, '.');
    int base = dot && dot != name ? (int)(dot - name) : (int)strlen(name);
    const char *ext = dot && dot != name ? dot : "";
    size_t dl = strlen(dir);
    const char *sep = (dl && dir[dl - 1] == '/') ? "" : "/";
    snprintf(out, n, "%s%s%s", dir, sep, name);
    for (int k = 1; file_exists(out); k++) {
        if (k > 9999) { out[0] = 0; return; }
        if (k == 1) snprintf(out, n, "%s%s%.*s COPY%s", dir, sep, base, name, ext);
        else snprintf(out, n, "%s%s%.*s COPY %d%s", dir, sep, base, name, k, ext);
    }
}

static int cj_add(const char *from, const char *to)
{
    if (cj_n >= cj_max) return 0;
    snprintf(cj[cj_n].from, PATH_LEN, "%s", from);
    snprintf(cj[cj_n].to, PATH_LEN, "%s", to);
    cj_n++;
    return 1;
}

// List everything under a folder; folders are made right away.
static int cj_walk(const char *from, const char *to, int depth)
{
    if (depth > 8 || mkdir(to, 0777) != 0) return 0;
    DIR *d = opendir(from);
    if (!d) return 0;
    struct dirent *e;
    int ok = 1;
    while (ok && (e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char f[PATH_LEN], t[PATH_LEN];
        snprintf(f, sizeof(f), "%s/%s", from, e->d_name);
        snprintf(t, sizeof(t), "%s/%s", to, e->d_name);
        if (e->d_type == DT_DIR) ok = cj_walk(f, t, depth + 1);
        else ok = cj_add(f, t);
        music_keepalive();
    }
    closedir(d);
    return ok;
}

int copy_busy(void) { return cj_n > 0; }

// Stop a copy: what is whole stays, the file being written goes.
void copy_stop(void)
{
    if (!cj_n) return;
    if (cj_in) {
        fclose(cj_in);
        fclose(cj_out);
        cj_in = cj_out = NULL;
        unlink(cj[cj_i].to);
    }
    cj_n = 0;
}

static int copy_job(char *out, size_t n)
{
    if (!copy_busy()) return 0;
    int pct = cj_size ? (int)((u64)cj_done * 100 / cj_size) : 0;
    if (cj_n > 1) snprintf(out, n, "COPYING %d OF %d: %d%%", cj_i + 1 > cj_n ? cj_n : cj_i + 1, cj_n, pct);
    else snprintf(out, n, "COPYING: %d%%", pct);
    return 1;
}

static void copy_stopped(void)
{
    copy_stop();
    load_dir();
    set_finder_msg("COPY STOPPED");
}

// Is a copy still reading or writing this file, or something in this folder?
int copy_uses(const char *path)
{
    for (int i = cj_i; i < cj_n; i++)
        if (path_under(cj[i].from, path) || path_under(cj[i].to, path)) return 1;
    return 0;
}

void clip_paste(void)
{
    if (!clip_path[0]) { set_finder_msg("CUT OR COPY SOMETHING FIRST"); sound_beep(); return; }
    if (copy_busy()) { set_finder_msg("STILL COPYING"); sound_beep(); return; }
    if (!file_exists(clip_path)) { clip_path[0] = 0; set_finder_msg("IT ISN'T THERE ANY MORE"); sound_beep(); return; }
    const char *name = file_name_of(clip_path);
    char to[PATH_LEN];
    size_t sl = strlen(clip_path) - strlen(name);      // the folder it came from, with its '/'
    int same_dir = strlen(cwd_str) + 1 >= sl && !strncmp(clip_path, cwd_str, sl - 1) &&
                   (cwd_str[sl - 1] == 0 || (cwd_str[sl - 1] == '/' && cwd_str[sl] == 0));
    if (clip_cut && same_dir) { set_finder_msg("IT'S ALREADY HERE"); return; }
    free_name(to, sizeof(to), cwd_str, name);
    int isdir = path_is_dir(clip_path);
    size_t cl = strlen(clip_path);
    if (isdir && !strncmp(to, clip_path, cl) && to[cl] == '/') {
        set_finder_msg("CAN'T PUT A FOLDER IN ITSELF");
        sound_beep();
        return;
    }
    const char *busy = clip_cut ? file_busy(clip_path) : NULL;
    if (!busy && memo_recording_to() && path_under(memo_recording_to(), clip_path)) busy = "IT'S STILL RECORDING";
    if (busy) { set_finder_msg(busy); sound_beep(); return; }
    if (clip_cut) {
        if (rename(clip_path, to) != 0) { set_finder_msg("COULDN'T MOVE IT"); sound_beep(); return; }
        du_set(DU_MOVE, clip_path, to);
        path_fix_after_move(clip_path, to);
        clip_path[0] = 0;
        load_dir();
        set_finder_msg("MOVED");
        sound_tick();
        return;
    }
    cj_max = isDSiMode() ? 512 : 64;
    if (!cj) cj = malloc(cj_max * sizeof(CopyJob));
    if (!cj_buf) cj_buf = malloc(32 * 1024);
    if (!cj || !cj_buf) { set_finder_msg("NOT ENOUGH MEMORY"); sound_beep(); return; }
    cj_n = cj_i = cj_files = cj_failed = 0;
    int ok = isdir ? cj_walk(clip_path, to, 0) : cj_add(clip_path, to);
    if (!ok && !cj_n) { set_finder_msg("COULDN'T COPY IT"); sound_beep(); return; }
    cj_short = !ok;
    if (cj_short) set_finder_msg("TOO MANY FILES: COPYING SOME");
    du_set(DU_COPY, to, NULL);
    if (isdir) load_dir();
}

// One step of a copy: 32 KB, or 8 KB while you are pressing things, so the
// pointer stays smooth. Returns 1 when Drives should redraw.
int copy_tick(void)
{
    if (!cj_n) return 0;
    if (!cj_in) {
        if (cj_i >= cj_n) {
            cj_n = 0;
            load_dir();
            char m[64];
            if (!cj_files) snprintf(m, sizeof(m), "NOT COPIED: %s", card_why());
            else if (cj_failed) snprintf(m, sizeof(m), "%d COPIED, %d NOT: %s", cj_files, cj_failed, card_why());
            else if (cj_short) snprintf(m, sizeof(m), "ONLY %d COPIED: TOO MANY", cj_files);
            else snprintf(m, sizeof(m), "COPIED");
            set_finder_msg(m);
            if (cj_files && !cj_failed && !cj_short) sound_done(); else sound_beep();
            return 1;
        }
        cj_in = fopen(cj[cj_i].from, "rb");
        cj_out = cj_in ? fopen(cj[cj_i].to, "wb") : NULL;
        if (!cj_in || !cj_out) {
            if (cj_in) fclose(cj_in);
            cj_in = NULL;
            cj_failed++;
            cj_i++;
            return 0;
        }
        fseek(cj_in, 0, SEEK_END);
        cj_size = (u32)ftell(cj_in);
        fseek(cj_in, 0, SEEK_SET);
        cj_done = 0;
    }
    size_t want = hands_off() ? 32 * 1024 : 8 * 1024;
    size_t got = fread(cj_buf, 1, want, cj_in);
    int bad = got && fwrite(cj_buf, 1, got, cj_out) != got;
    if (ferror(cj_in)) bad = 1;
    cj_done += (u32)got;
    if (got < want || bad) {
        fclose(cj_in);
        if (fclose(cj_out) != 0) bad = 1;
        cj_in = cj_out = NULL;
        if (cj_done != cj_size) bad = 1;     // it stopped early
        if (bad) { unlink(cj[cj_i].to); cj_failed++; }   // only our own half-made copy
        else cj_files++;
        cj_i++;
    }
    if ((frame & 15) == 0) {
        char m[40];
        int pct = cj_size ? (int)((u64)cj_done * 100 / cj_size) : 100;
        if (cj_n > 1) snprintf(m, sizeof(m), "COPYING %d OF %d", cj_i + 1 > cj_n ? cj_n : cj_i + 1, cj_n);
        else snprintf(m, sizeof(m), "COPYING %d%%", pct);
        set_finder_msg(m);
        return 1;
    }
    return 0;
}

// After a rename or move, the open note and drawing follow it (and follow
// their folder, when it was a folder that moved).
static void path_follow(char *p, size_t n, const char *from, const char *to)
{
    size_t fl = strlen(from);
    if (!p[0] || strncmp(p, from, fl) || (p[fl] != 0 && p[fl] != '/')) return;
    char t[PATH_LEN];
    snprintf(t, sizeof(t), "%s%s", to, p + fl);
    snprintf(p, n, "%s", t);
}

void path_fix_after_move(const char *from, const char *to)
{
    path_follow(note_path, sizeof(note_path), from, to);
    path_follow(paint_file, sizeof(paint_file), from, to);
    icons_follow(from, to);
}

// EDIT > UNDO in Drives: takes back the last trash, rename, move, copy or
// new folder. A copy is undone by moving the copy to the Trash, so nothing
// is ever deleted for good here.
void drives_undo(void)
{
    if (copy_busy()) { set_finder_msg("STILL COPYING"); sound_beep(); return; }
    const char *busy = du_kind == DU_COPY ? file_busy(du_a) : du_b[0] ? file_busy(du_b) : NULL;
    if (busy) { set_finder_msg(busy); sound_beep(); return; }
    int ok = 0;
    switch (du_kind) {
        case DU_TRASH: {
            // put it back where it was (unless something new took the name)
            if (!file_exists(du_b) || file_exists(du_a)) break;
            if (rename(du_b, du_a) != 0) break;
            // drop its line from the Trash's index
            char td[64], idx[96];
            trash_dir_for(du_a, td, sizeof(td));
            snprintf(idx, sizeof(idx), "%s/.where.txt", td);
            FILE *f = safe_open_r(idx);
            if (f) {
                fseek(f, 0, SEEK_END);
                long sz = ftell(f);
                fseek(f, 0, SEEK_SET);
                char *keep = malloc(sz + 1), line[PATH_LEN + 80];
                size_t kl = 0;
                const char *nm = file_name_of(du_b);
                while (keep && fgets(line, sizeof(line), f)) {
                    char *tab = strchr(line, '\t');
                    if (tab && (size_t)(tab - line) == strlen(nm) && !strncmp(line, nm, tab - line)) continue;
                    size_t l = strlen(line);
                    memcpy(keep + kl, line, l);
                    kl += l;
                }
                fclose(f);
                if (keep && (f = safe_open_w(idx))) { fwrite(keep, 1, kl, f); safe_commit(f, idx); }
                free(keep);
            }
            ok = 1;
            break;
        }
        case DU_RENAME:
        case DU_MOVE:
            if (!file_exists(du_b) || (strcasecmp(du_a, du_b) && file_exists(du_a))) break;
            ok = rename(du_b, du_a) == 0;
            if (ok) path_fix_after_move(du_b, du_a);
            break;
        case DU_COPY:
            ok = file_exists(du_a) && trash_move(du_a);
            break;
        case DU_FOLDER:
            ok = rmdir(du_a) == 0;        // only if it's still empty
            break;
        default:
            set_finder_msg("NOTHING TO UNDO");
            return;
    }
    du_kind = DU_NONE;
    if (!ok) { set_finder_msg("COULDN'T UNDO THAT"); sound_beep(); return; }
    memo_scanned = 0;
    int keep = fscroll;
    load_dir();
    fscroll = keep;
    int w = find_win("DRIVES");
    if (w >= 0) finder_clamp_scroll(&wins[w]);
    if (find_win("TRASH") >= 0) trash_scan();
    set_finder_msg("UNDONE");
    sound_tick();
}

void new_folder(void)
{
    char to[PATH_LEN];
    free_name(to, sizeof(to), cwd_str, "NEW FOLDER");
    if (mkdir(to, 0777) != 0) { set_finder_msg("COULDN'T MAKE IT"); sound_beep(); return; }
    du_set(DU_FOLDER, to, NULL);
    load_dir();
    for (int i = 0; i < nents; i++)
        if (!strcmp(ents[i].name, file_name_of(to))) fsel = i;
    set_finder_msg("FILE > RENAME TO NAME IT");
}

void click_finder(Window *wn, int cx, int cy)
{
    if (!sd_ok) return;
    int ly = finder_list_y(wn);
    int rows = finder_rows(wn);

    if (in_rect(cx, cy, wn->x + wn->w - 12, ly, 10, 10)) {
        fscroll--;
        finder_clamp_scroll(wn);
    } else if (in_rect(cx, cy, wn->x + wn->w - 12, ly + rows * ROW_H - 10, 10, 10)) {
        fscroll++;
        finder_clamp_scroll(wn);
    } else if (in_rect(cx, cy, wn->x + 2, ly, wn->w - 16, rows * ROW_H)) {
        int idx = fscroll + (cy - ly) / ROW_H;
        if (idx >= nents) return;
        if (idx == last_row && frame - last_row_frame < 25) {
            fsel = idx;
            finder_open_sel();
            return;
        }
        fsel = idx;
        last_row = idx;
        last_row_frame = frame;
        if (strcmp(ents[idx].name, "..") != 0) {
            fdrag_idx = idx;           // might become a drag to the trash
            snprintf(fdrag_name, sizeof(fdrag_name), "%s", ents[idx].name);
            snprintf(fdrag_dir, sizeof(fdrag_dir), "%s", cwd_str);
            fdrag_active = 0;
            fdrag_sx = cx;
            fdrag_sy = cy;
        }
    }
}

// Open the selected row: folders open, files open in their app.
// Open a file or folder by its full path, the way Drives does. Returns NULL,
// or a short reason why nothing opened.
const char *open_path(const char *path)
{
    const char *name = file_name_of(path);
    if (path_is_dir(path)) {
        if (chdir(path) != 0) return "COULDN'T OPEN IT";
        load_dir();
        open_window("DRIVES");
        return NULL;
    }
    if (is_nds(name) || is_gba(name)) return game_start(path);
    if (is_txt(name)) {
        note_open(path);
        return NULL;
    }
    if (name_is_bmp(name)) {
        char dir[PATH_LEN];
        snprintf(dir, sizeof(dir), "%.*s", (int)(name - path), path);
        open_picture(dir, name);
        return NULL;
    }
    if (is_wav(name)) {
        listen_play_path(path, name);
        open_window("LISTEN");
        return NULL;
    }
    return "NOTHING OPENS THIS KIND";
}

void finder_open_sel(void)
{
    if (fsel < 0 || fsel >= nents) return;
    char name[NAME_MAX_LEN], path[PATH_LEN];
    strcpy(name, ents[fsel].name);
    last_row = -1;
    if (ents[fsel].dir) { enter_dir(name); return; }
    if (is_nds(name)) { nds_box_open(name); return; }    // says what it is first
    path_in_cwd(path, sizeof(path), name);
    const char *err = open_path(path);
    if (err) { set_finder_msg(err); sound_beep(); }
}

// Show a folder at the top of the card, made if it isn't there: OPEN NOTE...
void open_folder(const char *name, const char *hint)
{
    char d[64];
    find_card_root();
    snprintf(d, sizeof(d), "%s%s", card_root, name);
    mkdir(d, 0777);
    if (chdir(d) == 0) load_dir();
    open_window("DRIVES");
    set_finder_msg(hint);
}

// ---- the app
static void menu_cut(void)   { clip_take(1); }
static void menu_copy(void)  { clip_take(0); }
static void menu_open_file(void)
{
    if (fsel >= 0 && fsel < nents) finder_open_sel();
    else { set_finder_msg("PICK A FILE FIRST"); sound_beep(); }
}
static void menu_trash(void)
{
    if (fsel >= 0 && fsel < nents && strcmp(ents[fsel].name, "..")) ask_delete(fsel);
    else { set_finder_msg("PICK A FILE FIRST"); sound_beep(); }
}
static void drives_opened(Window *wn) { (void)wn; if (sd_ok) load_dir(); }
static int drives_scroll(Window *wn, int dir) { fscroll += dir; finder_clamp_scroll(wn); return 1; }

const App app_drives = {
    .title = "DRIVES", .icon = icon_hdd, .w = 170, .h = 120, .space = 1,
    .file = { { "OPEN", menu_open_file }, { "GET INFO", get_info }, { "NEW FOLDER", new_folder },
              { "RENAME...", rename_selected }, { "MAKE SHORTCUT", shortcut_selected },
              { "MOVE TO TRASH", menu_trash }, { "SORT: NAME/SIZE/DATE", drives_sort_next },
              { "CLOSE WINDOW", close_front } },
    .edit = { { "UNDO", drives_undo }, { "CUT", menu_cut }, { "COPY", menu_copy }, { "PASTE", clip_paste } },
    .opened = drives_opened, .draw = draw_finder_body, .click = click_finder, .scroll = drives_scroll,
    .tick = copy_tick, .job = copy_job, .stop = copy_stopped,
};
