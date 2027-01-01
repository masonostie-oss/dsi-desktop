// SPDX-License-Identifier: MIT
//
// Listen: the song list and player window.

#include "desktop.h"

// A music player. It finds WAV files in the card's "music" folder (and its
// subfolders, two levels down) and in the card root, and plays them one
// after another. The list is read again each time the window opens.
// music.c streams the file, and listen_tick() in the main
// loop keeps it going, so songs carry on while other windows are used and
// after the Listen window is closed.

#define LIS_MAX 300
typedef struct {
    char path[ARC_PATH_LEN];
    char name[ARC_NAME_LEN];
} Song;

static Song *songs = NULL;
static int nsongs = 0;
static int lis_scanned = 0;
int lis_scroll = 0;
static int lis_sel = -1;
static int lis_cur = -1;            // song in the list that is playing, or -1
static char lis_now[ARC_NAME_LEN] = "";   // its name (also for files from Drives)
static int lis_shuffle = 0;
static int lis_last_row = -1, lis_last_frame = -1000;
static char lis_msg[32] = "";
static int lis_msg_until = 0;
static u32 lis_seed = 12345;

static void set_lis_msg(const char *s)
{
    message(lis_msg, sizeof(lis_msg), &lis_msg_until, 150, "LISTEN", s);
}

int is_wav(const char *name)
{
    size_t n = strlen(name);
    return n > 4 && str_icmp(name + n - 4, ".wav") == 0;
}

static void lis_add(const char *dir, const char *name)
{
    Song *s = &songs[nsongs];
    size_t dl = strlen(dir);
    const char *sep = (dl > 0 && dir[dl - 1] == '/') ? "" : "/";
    int n = snprintf(s->path, sizeof(s->path), "%s%s%s", dir, sep, name);
    if (n <= 0 || n >= (int)sizeof(s->path)) return;
    // the name without ".wav"
    clip_copy(s->name, sizeof(s->name), name, (int)sizeof(s->name) - 1);
    size_t nl = strlen(s->name);
    if (nl > 4 && is_wav(s->name)) s->name[nl - 4] = 0;
    for (char *c = s->name; *c; c++)
        if (*c >= 'a' && *c <= 'z') *c -= 32;   // the font is upper case
    nsongs++;
}

static void lis_scan_dir(const char *dir, int depth)
{
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) != NULL && nsongs < LIS_MAX) {
        music_keepalive();
        const char *nm = e->d_name;
        if (nm[0] == '.') continue;
        if (e->d_type == DT_DIR) {
            if (depth <= 0 || nm[0] == '_' || str_icmp(nm, "Memos") == 0) continue;   // voice memos stay out of the playlist
            char sub[ARC_PATH_LEN];
            size_t dl = strlen(dir);
            const char *sep = (dl > 0 && dir[dl - 1] == '/') ? "" : "/";
            int n = snprintf(sub, sizeof(sub), "%s%s%s", dir, sep, nm);
            if (n > 0 && n < (int)sizeof(sub))
                lis_scan_dir(sub, depth - 1);
        } else if (is_wav(nm)) {
            lis_add(dir, nm);
        }
    }
    closedir(d);
}

void listen_scan(void)
{
    if (!songs) songs = calloc(LIS_MAX, sizeof(Song));
    nsongs = 0;
    lis_scroll = 0;
    lis_sel = -1;
    lis_cur = -1;
    lis_scanned = 1;
    if (!songs || !sd_ok) return;
    find_card_root();
    char path[ARC_PATH_LEN];
    snprintf(path, sizeof(path), "%smusic", card_root);
    lis_scan_dir(path, 2);
    lis_scan_dir(card_root, 0);

    for (int i = 1; i < nsongs; i++) {        // alphabetical
        Song t = songs[i];
        int j = i - 1;
        while (j >= 0 && str_icmp(songs[j].name, t.name) > 0) {
            songs[j + 1] = songs[j];
            j--;
        }
        songs[j + 1] = t;
    }
    // the song that is playing keeps its place in the new list
    if (music_state() != MUSIC_STOPPED)
        for (int i = 0; i < nsongs; i++)
            if (strcmp(songs[i].name, lis_now) == 0) lis_cur = i;
}

// Play a file by path. name is shown while it plays.
int listen_play_path(const char *path, const char *name)
{
    const char *e = music_open(path);
    if (e) {
        set_lis_msg(e);
        sound_beep();
        lis_now[0] = 0;
        lis_cur = -1;
        return 0;
    }
    clip_copy(lis_now, sizeof(lis_now), name, (int)sizeof(lis_now) - 1);
    size_t nl = strlen(lis_now);
    if (nl > 4 && is_wav(lis_now)) lis_now[nl - 4] = 0;
    for (char *c = lis_now; *c; c++)
        if (*c >= 'a' && *c <= 'z') *c -= 32;
    lis_cur = -1;
    music_play_from(0);
    return 1;
}

static void listen_play(int i)
{
    if (i < 0 || i >= nsongs) return;
    if (listen_play_path(songs[i].path, songs[i].name)) {
        lis_cur = i;
        lis_sel = i;
    }
}

// Next (dir 1) or previous (dir -1) song. Shuffle picks any other song.
void listen_skip(int dir)
{
    if (!lis_scanned) listen_scan();
    if (nsongs == 0) { set_lis_msg("NO SONGS FOUND"); return; }
    int i;
    if (lis_shuffle && nsongs > 1) {
        do {
            lis_seed = lis_seed * 1103515245u + 12345u + (u32)frame;
            i = (int)((lis_seed >> 16) % (u32)nsongs);
        } while (i == lis_cur);
    } else if (lis_cur < 0) {
        i = (dir > 0) ? 0 : nsongs - 1;
    } else {
        i = (lis_cur + dir + nsongs) % nsongs;
    }
    listen_play(i);
}

// Play, or pause and carry on.
void listen_toggle(void)
{
    int st = music_state();
    if (st == MUSIC_PLAYING) music_pause();
    else if (st == MUSIC_PAUSED) music_resume();
    else if (lis_sel >= 0) listen_play(lis_sel);
    else listen_skip(1);
}

void listen_stop(void)
{
    music_stop();
    lis_cur = -1;
    lis_now[0] = 0;
}

// Called every frame. Returns 1 when a new song started.
int listen_tick(void)
{
    if (!music_update()) return 0;
    // the song ended: on to the next one in the list (it goes round). A file
    // played from Drives isn't in the list, so it just stops.
    if (nsongs > 0 && lis_cur >= 0) {
        listen_skip(1);
        return 1;
    }
    lis_now[0] = 0;
    return 1;
}

#define LB_Y_FROM_BOTTOM 12
#define LB_N 5
enum { LB_PREV, LB_PLAY, LB_NEXT, LB_STOP, LB_SHUF };
static const u8 lb_w[LB_N] = { 18, 34, 18, 28, 32 };

static int lb_x(int i)
{
    int x = 6;
    for (int k = 0; k < i; k++) x += lb_w[k] + 4;
    return x;
}

static int lis_list_y(const Window *wn) { return wn->y + TITLE_H + 12; }
static int lis_rows(const Window *wn)   { return (wn->h - TITLE_H - 12 - 40) / ROW_H; }
static int lis_bar_y(const Window *wn)  { return wn->y + wn->h - 23; }
#define LIS_BAR_X 6

void lis_clamp_scroll(const Window *wn)
{
    int max = nsongs - lis_rows(wn);
    if (max < 0) max = 0;
    if (lis_scroll > max) lis_scroll = max;
    if (lis_scroll < 0) lis_scroll = 0;
}

static void fmt_time(char *out, size_t n, u32 secs)
{
    snprintf(out, n, "%lu:%02lu", (unsigned long)(secs / 60), (unsigned long)(secs % 60));
}

void draw_listen_body(const Window *wn)
{
    int x = wn->x, y = wn->y, w = wn->w;
    if (!sd_ok) {
        text(x + 8, y + TITLE_H + 8, "NO SD CARD", BLACK);
        return;
    }
    if (!lis_scanned) listen_scan();

    char line[48];
    if (frame < lis_msg_until)
        clip_copy(line, sizeof(line), lis_msg, (w - 12) / 4);
    else
        snprintf(line, sizeof(line), "%d SONG%s", nsongs, nsongs == 1 ? "" : "S");
    text(x + 6, y + TITLE_H + 3, line, BLACK);
    rect(x, y + TITLE_H + 10, w, 1, BLACK);

    int ly = lis_list_y(wn);
    int rows = lis_rows(wn);
    int name_chars = (w - 16 - 13) / 4;
    for (int i = 0; i < rows; i++) {
        int idx = lis_scroll + i;
        if (idx >= nsongs) break;
        int ry = ly + i * ROW_H;
        int sel = (idx == lis_sel);
        u8 fg = sel ? WHITE : BLACK, bg = sel ? HI : WHITE;
        rect(x + 2, ry, w - 16, ROW_H, bg);
        if (idx == lis_cur && music_state() != MUSIC_STOPPED) {
            // a small speaker-ish triangle marks the song that is playing
            for (int r = 0; r < 5; r++) rect(x + 5, ry + 1 + r, r < 3 ? r + 1 : 5 - r, 1, fg);
        }
        char buf[48];
        clip_copy(buf, sizeof(buf), songs[idx].name, name_chars);
        text(x + 13, ry + 1, buf, fg);
    }
    if (nsongs == 0) {
        text(x + 8, ly + 2, "NO .WAV FILES FOUND", BLACK);
        text(x + 8, ly + 10, "PUT SONGS IN A FOLDER", BLACK);
        text(x + 8, ly + 18, "CALLED MUSIC ON THE", BLACK);
        text(x + 8, ly + 26, "SD CARD, THEN REFRESH", BLACK);
    }
    draw_arrow_box(x + w - 12, ly, 1);
    draw_arrow_box(x + w - 12, ly + rows * ROW_H - 10, 0);

    // now playing: name and time, then a progress bar you can tap
    int ny = wn->y + wn->h - 36;
    rect(x, ny - 3, w, 1, BLACK);
    int st = music_state();
    char tbuf[40] = "";
    if (st != MUSIC_STOPPED) {
        char a[16], b[16];
        fmt_time(a, sizeof(a), music_pos() / music_rate());
        fmt_time(b, sizeof(b), music_len() / music_rate());
        snprintf(tbuf, sizeof(tbuf), "%s/%s", a, b);
    }
    int tw = text_w(tbuf);
    const char *nm = (st == MUSIC_STOPPED) ? "NOT PLAYING" : lis_now;
    char nbuf[48];
    clip_copy(nbuf, sizeof(nbuf), nm, (w - 12 - tw - 6) / 4);
    text(x + 6, ny, nbuf, BLACK);
    text(x + w - 6 - tw, ny, tbuf, BLACK);

    int bx = x + LIS_BAR_X, by = lis_bar_y(wn), bw = w - 2 * LIS_BAR_X;
    frame_rect(bx, by, bw, 6, BLACK);
    if (st != MUSIC_STOPPED && music_len()) {
        int fill = (int)((u64)(bw - 2) * music_pos() / music_len());
        rect(bx + 1, by + 1, fill, 4, BLACK);
    }

    int bty = wn->y + wn->h - LB_Y_FROM_BOTTOM;
    for (int i = 0; i < LB_N; i++) {
        int bxx = x + lb_x(i);
        const char *lab = "";
        switch (i) {
            case LB_PREV: lab = "|<"; break;
            case LB_PLAY: lab = (st == MUSIC_PLAYING) ? "PAUSE" : "PLAY"; break;
            case LB_NEXT: lab = ">|"; break;
            case LB_STOP: lab = "STOP"; break;
            case LB_SHUF: lab = "SHUF"; break;
        }
        draw_button(bxx, bty, lb_w[i], lab);
        if (i == LB_SHUF && lis_shuffle) {        // on: shown inverted
            rect(bxx + 1, bty + 1, lb_w[i] - 2, NB_H - 2, BLACK);
            text(bxx + (lb_w[i] - text_w(lab)) / 2, bty + 2, lab, WHITE);
        }
    }
}

void click_listen(Window *wn, int cx, int cy)
{
    if (!sd_ok) return;
    int ly = lis_list_y(wn);
    int rows = lis_rows(wn);
    int bty = wn->y + wn->h - LB_Y_FROM_BOTTOM;
    int bx = wn->x + LIS_BAR_X, by = lis_bar_y(wn), bw = wn->w - 2 * LIS_BAR_X;

    for (int i = 0; i < LB_N; i++) {
        if (!in_rect(cx, cy, wn->x + lb_x(i), bty, lb_w[i], NB_H)) continue;
        switch (i) {
            case LB_PREV:
                // like a CD player: back to the start first, then the song before
                if (music_state() != MUSIC_STOPPED && music_pos() > 3 * music_rate())
                    music_play_from(0);
                else
                    listen_skip(-1);
                break;
            case LB_PLAY: listen_toggle(); break;
            case LB_NEXT: listen_skip(1); break;
            case LB_STOP: listen_stop(); break;
            case LB_SHUF:
                lis_shuffle = !lis_shuffle;
                set_lis_msg(lis_shuffle ? "SHUFFLE ON" : "SHUFFLE OFF");
                break;
        }
        return;
    }
    if (in_rect(cx, cy, bx, by - 2, bw, 10)) {
        // jump to that point in the song
        if (music_state() != MUSIC_STOPPED && music_len()) {
            int off = cx - bx - 1;
            if (off < 0) off = 0;
            u32 f = (u32)((u64)music_len() * (u32)off / (u32)(bw - 2));
            if (music_state() == MUSIC_PAUSED) {
                music_play_from(f);
                music_pause();
            } else {
                music_play_from(f);
            }
        }
    } else if (in_rect(cx, cy, wn->x + wn->w - 12, ly, 10, 10)) {
        lis_scroll--;
        lis_clamp_scroll(wn);
    } else if (in_rect(cx, cy, wn->x + wn->w - 12, ly + rows * ROW_H - 10, 10, 10)) {
        lis_scroll++;
        lis_clamp_scroll(wn);
    } else if (in_rect(cx, cy, wn->x + 2, ly, wn->w - 16, rows * ROW_H)) {
        int idx = lis_scroll + (cy - ly) / ROW_H;
        if (idx >= nsongs) return;
        if (idx == lis_last_row && frame - lis_last_frame < 25) {
            lis_last_row = -1;
            listen_play(idx);
            return;
        }
        lis_sel = idx;
        lis_last_row = idx;
        lis_last_frame = frame;
    }
}

// ---- the app
static void menu_next(void) { listen_skip(1); }
static void listen_opened(Window *wn) { (void)wn; if (sd_ok) listen_scan(); }     // songs copied since last time
static int listen_scroll(Window *wn, int dir) { lis_scroll += dir; lis_clamp_scroll(wn); return 1; }

static int listen_job(char *out, size_t n)
{
    if (music_state() != MUSIC_PLAYING) return 0;
    snprintf(out, n, "PLAYING %s", lis_now);
    return 1;
}

const App app_listen = {
    .title = "LISTEN", .icon = icon_listen, .w = 200, .h = 140, .space = 5,
    .file = { { "PLAY/PAUSE", listen_toggle }, { "NEXT SONG", menu_next }, { "STOP", music_stop },
              { "CLOSE WINDOW", close_front } },
    .opened = listen_opened, .draw = draw_listen_body, .click = click_listen, .scroll = listen_scroll,
    .tick = listen_tick, .job = listen_job, .stop = listen_stop,
};
