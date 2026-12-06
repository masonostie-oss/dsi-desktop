// DSi desktop - up to two windows, Notes with long text, SD browser with trash,
// and the experimental .nds launcher (X stages, R hands off).
// Both screens are 256x192 8-bit bitmaps with 2 colors, drawn via back buffers.

#include <nds.h>
#include <fat.h>
#include <dirent.h>
#include <unistd.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "icons.h"
#include "launch.h"        // .nds staging and hand-off (launch.c)
#include "sound.h"         // generated sounds (sound.c)

#define W 256
#define H 192
#define MENU_H 11
#define TAB_H 11

#define WHITE 0
#define BLACK 1

static u8 back_top[W * H] ALIGN(32);
static u8 back_bot[W * H] ALIGN(32);
static u8 *dst = back_top; // which buffer px() draws into

static inline void px(int x, int y, u8 c)
{
    if ((unsigned)x < W && (unsigned)y < H)
        dst[y * W + x] = c;
}

static void rect(int x, int y, int w, int h, u8 c)
{
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++)
            px(x + i, y + j, c);
}

static void frame_rect(int x, int y, int w, int h, u8 c)
{
    rect(x, y, w, 1, c);
    rect(x, y + h - 1, w, 1, c);
    rect(x, y, 1, h, c);
    rect(x + w - 1, y, 1, h, c);
}

static int in_rect(int x, int y, int rx, int ry, int rw, int rh)
{
    return x >= rx && x < rx + rw && y >= ry && y < ry + rh;
}

// ---------------------------------------------------------------- font
// 3x5 font with a descender row, covering printable ASCII (32-126).
// Each row is 3 bits, bit 2 = left pixel. Row 5 is only used below the
// baseline by g j p q y , ;
#define FONT_ROWS 6
static const u8 font[95][FONT_ROWS] = {
    {0,0,0,0,0,0}, {2,2,2,0,2,0}, {5,5,0,0,0,0}, {5,7,5,7,5,0}, // space ! " #
    {3,6,7,3,6,0}, {5,1,2,4,5,0}, {6,6,7,5,3,0}, {2,2,0,0,0,0}, // $ % & '
    {1,2,2,2,1,0}, {4,2,2,2,4,0}, {0,5,2,5,0,0}, {0,2,7,2,0,0}, // ( ) * +
    {0,0,0,0,2,4}, {0,0,7,0,0,0}, {0,0,0,0,2,0}, {1,1,2,4,4,0}, // , - . /
    {7,5,5,5,7,0}, {2,6,2,2,7,0}, {6,1,2,4,7,0}, {6,1,2,1,6,0}, // 0-3
    {5,5,7,1,1,0}, {7,4,6,1,6,0}, {3,4,7,5,7,0}, {7,1,2,2,2,0}, // 4-7
    {7,5,7,5,7,0}, {7,5,7,1,6,0},                               // 8 9
    {0,2,0,2,0,0}, {0,2,0,2,4,0}, {1,2,4,2,1,0}, {0,7,0,7,0,0}, // : ; < =
    {4,2,1,2,4,0}, {6,1,2,0,2,0}, {2,5,7,4,3,0},                // > ? @
    {2,5,7,5,5,0}, {6,5,6,5,6,0}, {3,4,4,4,3,0}, {6,5,5,5,6,0}, // A-D
    {7,4,6,4,7,0}, {7,4,6,4,4,0}, {3,4,5,5,3,0}, {5,5,7,5,5,0}, // E-H
    {7,2,2,2,7,0}, {1,1,1,5,2,0}, {5,5,6,5,5,0}, {4,4,4,4,7,0}, // I-L
    {5,7,7,5,5,0}, {6,5,5,5,5,0}, {2,5,5,5,2,0}, {6,5,6,4,4,0}, // M-P
    {2,5,5,7,3,0}, {6,5,6,5,5,0}, {3,4,2,1,6,0}, {7,2,2,2,2,0}, // Q-T
    {5,5,5,5,7,0}, {5,5,5,5,2,0}, {5,5,7,7,5,0}, {5,5,2,5,5,0}, // U-X
    {5,5,2,2,2,0}, {7,1,2,4,7,0},                               // Y Z
    {6,4,4,4,6,0}, {4,4,2,1,1,0}, {3,1,1,1,3,0}, {2,5,0,0,0,0}, // [ \ ] ^
    {0,0,0,0,7,0}, {4,2,0,0,0,0},                               // _ `
    {0,6,3,5,7,0}, {4,6,5,5,6,0}, {0,3,4,4,3,0}, {1,3,5,5,3,0}, // a-d
    {0,3,5,6,3,0}, {1,2,7,2,2,0}, {0,3,5,5,3,6}, {4,6,5,5,5,0}, // e-h
    {2,0,2,2,2,0}, {1,0,1,1,1,6}, {4,5,6,6,5,0}, {6,2,2,2,7,0}, // i-l
    {0,7,7,7,5,0}, {0,6,5,5,5,0}, {0,2,5,5,2,0}, {0,6,5,5,6,4}, // m-p
    {0,3,5,5,3,1}, {0,3,4,4,4,0}, {0,3,6,3,6,0}, {2,7,2,2,3,0}, // q-t
    {0,5,5,5,3,0}, {0,5,5,7,2,0}, {0,5,7,7,7,0}, {0,5,2,2,5,0}, // u-x
    {0,5,5,3,1,6}, {0,7,3,6,7,0},                               // y z
    {3,2,6,2,3,0}, {2,2,2,2,2,0}, {6,2,3,2,6,0}, {0,3,6,0,0,0}, // { | } ~
};

static int glyph_index(char ch)
{
    if (ch < 32 || ch > 126) return -1;
    return ch - 32;
}

static int text_w_s(const char *s, int sc)
{
    int n = (int)strlen(s);
    return n ? n * 4 * sc - sc : 0;
}

static void char_s(int x, int y, char ch, u8 c, int sc)
{
    int g = glyph_index(ch);
    if (g <= 0) return; // unknown or space
    for (int j = 0; j < FONT_ROWS; j++)
        for (int i = 0; i < 3; i++)
            if ((font[g][j] >> (2 - i)) & 1)
                rect(x + i * sc, y + j * sc, sc, sc, c);
}

static void text_s(int x, int y, const char *s, u8 c, int sc)
{
    for (; *s; s++, x += 4 * sc)
        char_s(x, y, *s, c, sc);
}

static int  text_w(const char *s)                   { return text_w_s(s, 1); }
static void text(int x, int y, const char *s, u8 c) { text_s(x, y, s, c, 1); }

// Copy at most max_chars of s into out (size outsz).
static void clip_copy(char *out, size_t outsz, const char *s, int max_chars)
{
    size_t n = strlen(s);
    if (max_chars < 0) max_chars = 0;
    if (n > (size_t)max_chars) n = (size_t)max_chars;
    if (n > outsz - 1) n = outsz - 1;
    memcpy(out, s, n);
    out[n] = 0;
}

// ---------------------------------------------------------------- icons
static void blit_icon(const u16 *icon, int x, int y, int invert)
{
    for (int j = 0; j < ICON_H; j++)
        for (int i = 0; i < ICON_W; i++) {
            int bit = (icon[j] >> (ICON_W - 1 - i)) & 1;
            px(x + i, y + j, (u8)(bit ^ invert));
        }
}

typedef struct {
    const u16 *bits;
    const char *name;
    int x, y;
} Icon;

#define ICON_TRASH 1
static const Icon icons[] = {
    { icon_hdd,    "SD CARD", W - ICON_W - 10, MENU_H + 8 },
    { icon_trash,  "TRASH",   W - ICON_W - 10, H - ICON_H - 14 },
    { icon_notes,  "NOTES",   12, MENU_H + 8 },
    { icon_camera, "CAMERA",  12, MENU_H + 36 },
    { icon_paint,  "PAINT",   12, MENU_H + 64 },
    { icon_sound,  "SOUND",   12, MENU_H + 92 },
};
#define NUM_ICONS ((int)(sizeof(icons) / sizeof(icons[0])))

static int icon_hit(int i, int x, int y)
{
    return in_rect(x, y, icons[i].x - 2, icons[i].y - 2, ICON_W + 4, ICON_H + 12);
}

static void draw_icon_with_label(const Icon *ic, int selected)
{
    blit_icon(ic->bits, ic->x, ic->y, selected);

    int w = text_w(ic->name);
    int lx = ic->x + ICON_W / 2 - w / 2;
    int ly = ic->y + ICON_H + 3;
    rect(lx - 1, ly - 1, w + 2, 7, selected ? BLACK : WHITE);
    text(lx, ly, ic->name, selected ? WHITE : BLACK);
}

// ---------------------------------------------------------------- state
static int frame = 0;
static int sd_ok = 0;
static char root_path[160] = "";   // where the SD card starts, ends with '/'

// small status message shown in the Notes window
static char status_msg[32] = "";
static int status_until = 0;

static void set_status(const char *s)
{
    clip_copy(status_msg, sizeof(status_msg), s, (int)sizeof(status_msg));
    status_until = frame + 120;
}

// ---------------------------------------------------------------- ARM7 link test
// Stage B test: Y sends a PING over the FIFO and the ARM7 core answers with an
// ack carrying the same counter. The command words are duplicated in
// arm7/source/main.c, so keep the two copies in sync.
#define IPC_CMD_PING 0x01000000u
#define IPC_ACK_FLAG 0x80000000u
#define IPC_CH       FIFO_USER_01

static volatile u32 ping_acked = 0;   // last counter the ARM7 acknowledged
static u32 ping_sent = 0;             // last counter we sent (0 = none yet)
static int ping_sent_frame = -1000;

// Runs in interrupt context: only record the answer.
static void arm7_reply(u32 value, void *userdata)
{
    (void)userdata;
    if (value & IPC_ACK_FLAG)
        ping_acked = value & 0xFFFFu;
}

static void ping_arm7(void)
{
    ping_sent = (ping_sent + 1) & 0xFFFFu;
    if (ping_sent == 0) ping_sent = 1;
    ping_sent_frame = frame;
    fifoSendValue32(IPC_CH, IPC_CMD_PING | ping_sent);
}

// Shown in the top-right of the menu bar so it is obvious which build is
// running. Bump it whenever a step is delivered.
#define BUILD_TAG "C4"

static void draw_link_status(void)
{
    char buf[24];

    text(W - text_w(BUILD_TAG) - 4, 3, BUILD_TAG, BLACK);

    // The latest status message (SAVED, STAGED OK, errors...) is also shown in
    // the menu bar, so it is visible whichever window is open.
    if (frame < status_until) {
        char shown[16];
        size_t n = strlen(status_msg);
        if (n > sizeof(shown) - 1) n = sizeof(shown) - 1;
        memcpy(shown, status_msg, n);
        shown[n] = 0;
        text(120, 3, shown, BLACK);
    }

    if (ping_sent == 0) return;

    if (ping_acked == ping_sent)
        snprintf(buf, sizeof(buf), "ARM7 OK %u", (unsigned)ping_acked);
    else if (frame - ping_sent_frame > 60)
        snprintf(buf, sizeof(buf), "NO REPLY");
    else
        snprintf(buf, sizeof(buf), "PING");

    text(W - text_w(buf) - text_w(BUILD_TAG) - 10, 3, buf, BLACK);
}

// small status message shown in the SD card window
static char finder_msg[32] = "";
static int finder_msg_until = 0;

static void set_finder_msg(const char *s)
{
    clip_copy(finder_msg, sizeof(finder_msg), s, (int)sizeof(finder_msg));
    finder_msg_until = frame + 120;
}

// ---------------------------------------------------------------- notes text
// room for any cwd (255) + "/" + file name (255), so paths are never cut short
#define PATH_LEN 520

// Notes are 16 KB on a DS and 64 KB on a DSi, which has 16 MB of RAM.
// The buffers come from malloc() in mem_init(), which in DSi mode already
// hands out the full 16 MB.
#define NOTE_MAX_DS  16384
#define NOTE_MAX_DSI 65536
static int NOTE_MAX = NOTE_MAX_DS;
static char *note;
static char *note_load_buf;
static int note_len = 0;
static char note_path[PATH_LEN] = "";   // empty = unsaved new note
static int note_scroll = 0;        // first visible line
static int note_follow = 1;        // keep the cursor line in view

static void note_type(char c)
{
    if (c == '\b') {
        if (note_len > 0) note[--note_len] = 0;
    } else if (note_len < NOTE_MAX) {
        note[note_len++] = c;
        note[note_len] = 0;
    } else {
        set_status("NOTE IS FULL");
        sound_beep();
    }
    note_follow = 1;
}

static void note_new(void)
{
    note_len = 0;
    note[0] = 0;
    note_path[0] = 0;
    note_scroll = 0;
    note_follow = 1;
    set_status("NEW NOTE");
}

static void note_save(void)
{
    if (!sd_ok) { set_status("NO SD CARD"); return; }

    if (!note_path[0]) {
        // pick the first free name: note1.txt, note2.txt, ...
        for (int n = 1; n < 100; n++) {
            snprintf(note_path, sizeof(note_path), "%snote%d.txt", root_path, n);
            FILE *t = fopen(note_path, "r");
            if (!t) break;
            fclose(t);
            note_path[0] = 0;
        }
        if (!note_path[0]) { set_status("TOO MANY NOTES"); return; }
    }

    FILE *f = fopen(note_path, "wb");
    if (!f) { set_status("SAVE FAILED"); note_path[0] = 0; return; }
    size_t wrote = fwrite(note, 1, (size_t)note_len, f);
    fclose(f);
    set_status(wrote == (size_t)note_len ? "SAVED" : "SAVE FAILED");
}

static int note_load(const char *path)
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
    note_follow = 0;   // show the top of the file

    clip_copy(note_path, sizeof(note_path), path, (int)sizeof(note_path));
    return 1;
}

// ---------------------------------------------------------------- file browser
// Folder listings hold 128 entries on a DS and 1024 on a DSi.
#define MAX_ENTS_DS  128
#define MAX_ENTS_DSI 1024
static int MAX_ENTS = MAX_ENTS_DS;
#define NAME_MAX_LEN 256

typedef struct {
    char name[NAME_MAX_LEN];
    u8 dir;
} Ent;

static Ent *ents;

// Size the big buffers for the console we are running on.
static void mem_init(void)
{
    if (isDSiMode()) {
        NOTE_MAX = NOTE_MAX_DSI;
        MAX_ENTS = MAX_ENTS_DSI;
    }
    note = calloc(1, NOTE_MAX + 1);
    note_load_buf = malloc(NOTE_MAX + 1);
    ents = calloc(MAX_ENTS, sizeof(Ent));
    if (!note || !note_load_buf || !ents) {
        // fall back to the DS sizes if memory is somehow short
        free(note); free(note_load_buf); free(ents);
        NOTE_MAX = NOTE_MAX_DS;
        MAX_ENTS = MAX_ENTS_DS;
        note = calloc(1, NOTE_MAX + 1);
        note_load_buf = malloc(NOTE_MAX + 1);
        ents = calloc(MAX_ENTS, sizeof(Ent));
    }
}
static int nents = 0;
static int fscroll = 0;
static int fsel = -1;
static char cwd_str[256] = "";

static int at_root(void)
{
    // paths look like "sd:/" or "fat:/" at the root
    const char *colon = strchr(cwd_str, ':');
    if (!colon) return 1;
    return colon[1] == 0 || (colon[1] == '/' && colon[2] == 0);
}

static void add_ent(const char *name, int dir)
{
    if (nents >= MAX_ENTS) return;
    if (strlen(name) > NAME_MAX_LEN - 1) return; // can't hold it, so don't show a wrong name
    strcpy(ents[nents].name, name);
    ents[nents].dir = (u8)dir;
    nents++;
}

static void load_dir(void)
{
    nents = 0;
    fscroll = 0;
    fsel = -1;

    if (!getcwd(cwd_str, sizeof(cwd_str)))
        strcpy(cwd_str, "?");

    if (!at_root())
        add_ent("..", 1);

    DIR *d = opendir(".");
    if (!d) return;

    // pass 0: folders first, pass 1: files
    for (int pass = 0; pass < 2; pass++) {
        rewinddir(d);
        struct dirent *e;
        while ((e = readdir(d)) != NULL) {
            if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0)
                continue;
            int is_dir = (e->d_type == DT_DIR);
            if (is_dir == (pass == 0))
                add_ent(e->d_name, is_dir);
        }
    }
    closedir(d);
}

static void enter_dir(const char *name)
{
    if (chdir(name) == 0)
        load_dir();
}

static int is_txt(const char *name)
{
    size_t n = strlen(name);
    if (n < 5) return 0;
    const char *e = name + n - 4;
    return e[0] == '.' &&
           (e[1] == 't' || e[1] == 'T') &&
           (e[2] == 'x' || e[2] == 'X') &&
           (e[3] == 't' || e[3] == 'T');
}

static int is_nds(const char *name)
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
static void path_in_cwd(char *out, size_t outsz, const char *name)
{
    size_t cl = strlen(cwd_str);
    const char *sep = (cl > 0 && cwd_str[cl - 1] == '/') ? "" : "/";
    snprintf(out, outsz, "%s%s%s", cwd_str, sep, name);
}

// ---------------------------------------------------------------- windows
// Up to MAX_WINS windows. wins[nwins - 1] is the front one.
typedef struct {
    int x, y, w, h;
    const char *title;
} Window;

#define MAX_WINS 2
#define TITLE_H 11
#define ROW_H 8

static Window wins[MAX_WINS];
static int nwins = 0;

static Window *front_win(void) { return nwins ? &wins[nwins - 1] : NULL; }

static int find_win(const char *title)
{
    for (int i = 0; i < nwins; i++)
        if (strcmp(wins[i].title, title) == 0) return i;
    return -1;
}

static int is_finder(const Window *wn) { return strcmp(wn->title, "SD CARD") == 0; }
static int is_notes(const Window *wn)  { return strcmp(wn->title, "NOTES") == 0; }

static void bring_to_front(int i)
{
    Window t = wins[i];
    for (; i < nwins - 1; i++) wins[i] = wins[i + 1];
    wins[nwins - 1] = t;
}

static void close_win(int i)
{
    for (; i < nwins - 1; i++) wins[i] = wins[i + 1];
    nwins--;
}

// Topmost window under (x, y), or -1.
static int win_at(int x, int y)
{
    for (int i = nwins - 1; i >= 0; i--)
        if (in_rect(x, y, wins[i].x, wins[i].y, wins[i].w, wins[i].h))
            return i;
    return -1;
}

static void draw_arrow_box(int bx, int by, int up)
{
    rect(bx, by, 10, 10, BLACK);
    rect(bx + 1, by + 1, 8, 8, WHITE);
    for (int r = 0; r < 4; r++) {
        int row = up ? (by + 3 + r) : (by + 6 - r);
        rect(bx + 4 - r, row, 2 * r + 2, 1, BLACK);
    }
}

// ---- SD card window
static int finder_list_y(const Window *wn) { return wn->y + TITLE_H + 12; }
static int finder_rows(const Window *wn)   { return (wn->h - TITLE_H - 12 - 4) / ROW_H; }

static void finder_clamp_scroll(const Window *wn)
{
    int max = nents - finder_rows(wn);
    if (max < 0) max = 0;
    if (fscroll > max) fscroll = max;
    if (fscroll < 0) fscroll = 0;
}

static void draw_small_file_icon(int x, int y, int dir, u8 fg, u8 bg)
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

static void draw_finder_body(const Window *wn)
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
    int name_chars = (w - 16 - 15) / 4;

    for (int i = 0; i < rows; i++) {
        int idx = fscroll + i;
        if (idx >= nents) break;
        int ry = list_y + i * ROW_H;
        int sel = (idx == fsel);
        u8 fg = sel ? WHITE : BLACK;
        u8 bg = sel ? BLACK : WHITE;

        rect(x + 2, ry, w - 16, ROW_H, bg);
        draw_small_file_icon(x + 5, ry + 1, ents[idx].dir, fg, bg);

        char buf[64];
        clip_copy(buf, sizeof(buf), ents[idx].name, name_chars);
        text(x + 15, ry + 1, buf, fg);
    }

    if (nents == 0)
        text(x + 8, list_y + 2, "EMPTY", BLACK);

    draw_arrow_box(x + w - 12, list_y, 1);
    draw_arrow_box(x + w - 12, list_y + rows * ROW_H - 10, 0);
}

// ---- Notes window
// Buttons (positions relative to the window)
#define NB_Y_FROM_BOTTOM 12
#define NB_H 9
#define NB_SAVE_X 6
#define NB_SAVE_W 26
#define NB_NEW_X 36
#define NB_NEW_W 22

#define NOTE_ROW_H 7

static int notes_cols(const Window *wn) { return (wn->w - 16 - 12) / 4; }
static int notes_rows(const Window *wn) { return (wn->h - TITLE_H - 22) / NOTE_ROW_H; }
static int notes_text_y(const Window *wn) { return wn->y + TITLE_H + 4; }

// Line number that character i (or the cursor, when i == note_len) is on.
static int note_line_of(int upto, int cols)
{
    int col = 0, row = 0;
    for (int i = 0; i < upto; i++) {
        if (note[i] == '\n') { col = 0; row++; continue; }
        if (col >= cols) { col = 0; row++; }
        col++;
    }
    if (col >= cols) row++; // cursor wraps after a full line
    return row;
}

static void notes_clamp_scroll(const Window *wn)
{
    int rows = notes_rows(wn);
    int last = note_line_of(note_len, notes_cols(wn));
    if (note_follow) {
        int want = last - rows + 1;
        if (note_scroll < want) note_scroll = want;
        if (note_scroll > last) note_scroll = last;
    }
    int max = last - rows + 1;
    if (max < 0) max = 0;
    if (note_scroll > max) note_scroll = max;
    if (note_scroll < 0) note_scroll = 0;
}

static void draw_button(int x, int y, int w, const char *label)
{
    rect(x, y, w, NB_H, BLACK);
    rect(x + 1, y + 1, w - 2, NB_H - 2, WHITE);
    text(x + (w - text_w(label)) / 2, y + 2, label, BLACK);
}

static const char *file_name_of(const char *path)
{
    const char *s = strrchr(path, '/');
    return s ? s + 1 : path;
}

static void draw_notes_body(const Window *wn)
{
    int cols = notes_cols(wn);
    int rows = notes_rows(wn);
    int bx = wn->x + 6;
    int by = notes_text_y(wn);

    notes_clamp_scroll(wn);

    int col = 0, row = 0;
    for (int i = 0; i <= note_len; i++) {
        char c = (i < note_len) ? note[i] : 0;
        if (c == '\n') { col = 0; row++; continue; }
        if (col >= cols) { col = 0; row++; }
        int vr = row - note_scroll;
        if (vr >= rows) break;
        if (vr >= 0) {
            if (i == note_len) {
                if ((frame >> 4) & 1)
                    rect(bx + col * 4, by + vr * NOTE_ROW_H, 1, 6, BLACK);
            } else {
                char_s(bx + col * 4, by + vr * NOTE_ROW_H, c, BLACK, 1);
            }
        }
        col++;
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

    // status text: message if recent, otherwise the file name
    const char *msg = (frame < status_until) ? status_msg
                    : (note_path[0] ? file_name_of(note_path) : "UNSAVED");
    char shown[24];
    clip_copy(shown, sizeof(shown), msg, (wn->w - (NB_NEW_X + NB_NEW_W + 12)) / 4);
    text(wn->x + NB_NEW_X + NB_NEW_W + 6, ty + 2, shown, BLACK);
}

static void draw_trash_body(const Window *wn)
{
    text(wn->x + 8, wn->y + TITLE_H + 8, "DRAG A FILE FROM", BLACK);
    text(wn->x + 8, wn->y + TITLE_H + 16, "SD CARD ONTO THE", BLACK);
    text(wn->x + 8, wn->y + TITLE_H + 24, "TRASH TO DELETE IT.", BLACK);
}

static void draw_window(const Window *wn, int active)
{
    int x = wn->x, y = wn->y, w = wn->w, h = wn->h;

    rect(x + 2, y + 2, w, h, BLACK);
    rect(x, y, w, h, WHITE);
    frame_rect(x, y, w, h, BLACK);
    rect(x, y + TITLE_H - 1, w, 1, BLACK);

    // only the front window gets stripes and a close box, like the Mac
    if (active) {
        for (int s = 2; s <= 8; s += 2)
            rect(x + 1, y + s, w - 2, 1, BLACK);
        rect(x + 5, y + 1, 9, 9, WHITE);
        rect(x + 6, y + 2, 7, 7, BLACK);
        rect(x + 7, y + 3, 5, 5, WHITE);
    }

    int tw = text_w(wn->title);
    int tx = x + (w - tw) / 2;
    rect(tx - 3, y + 1, tw + 6, 9, WHITE);
    text(tx, y + 3, wn->title, BLACK);

    if (is_notes(wn))
        draw_notes_body(wn);
    else if (is_finder(wn))
        draw_finder_body(wn);
    else if (strcmp(wn->title, "TRASH") == 0)
        draw_trash_body(wn);
    else
        text(x + 8, y + TITLE_H + 8, "COMING SOON", BLACK);
}

// Open (or bring forward) the window with this title. When MAX_WINS are
// already open, the back one closes to make room.
static Window *open_window(const char *title)
{
    int i = find_win(title);
    if (i >= 0) {
        bring_to_front(i);
        return front_win();
    }

    if (nwins == MAX_WINS) close_win(0);

    // place a new window offset from the one already open
    Window *wn = &wins[nwins++];
    wn->title = title;
    wn->x = (nwins == 1) ? 40 : 56;
    wn->y = (nwins == 1) ? 30 : 44;
    if (is_finder(wn)) {
        wn->w = 170;
        wn->h = 120;
        if (sd_ok) load_dir();
    } else if (is_notes(wn)) {
        wn->w = 150;
        wn->h = 100;
    } else {
        wn->w = 130;
        wn->h = 90;
    }
    if (wn->x + wn->w > W) wn->x = W - wn->w;
    if (wn->y + wn->h > H) wn->y = H - wn->h;
    return wn;
}

static void open_text_file(const char *name)
{
    char path[PATH_LEN];
    path_in_cwd(path, sizeof(path), name);
    if (note_load(path))
        open_window("NOTES");
    else
        set_finder_msg(status_msg); // say why it didn't open
}

// ---------------------------------------------------------------- launcher staging
// Double-click an .nds to see its header in Notes. X then stages it (launch.c
// copies its binaries into a staging area at the top of the DSi's RAM, nothing
// runs), and R, or X a second time, hands off to it.

typedef struct {
    u32 a9_off, a9_ent, a9_ram, a9_sz;
    u32 a7_off, a7_ent, a7_ram, a7_sz;
} NdsInfo;

static char nds_path[PATH_LEN] = "";
static NdsInfo nds_info;
static int nds_valid = 0;    // a header was read and nds_info/nds_path are set
static int nds_staged = 0;   // launch.c holds this program in staging

static u32 rd32(const u8 *b, int off)
{
    return (u32)b[off] | ((u32)b[off + 1] << 8) |
           ((u32)b[off + 2] << 16) | ((u32)b[off + 3] << 24);
}

// Read the header of an .nds file and show a short report in the Notes window.
// Read-only: nothing is loaded or run. This is the first step of the launcher.
static void show_nds_info(const char *name)
{
    char path[PATH_LEN];
    path_in_cwd(path, sizeof(path), name);

    nds_valid = 0;
    nds_staged = 0;

    u8 h[0x40];
    FILE *f = fopen(path, "rb");
    if (!f) { set_status("OPEN FAILED"); return; }
    size_t n = fread(h, 1, sizeof(h), f);
    fclose(f);
    if (n < sizeof(h)) { set_status("NOT AN NDS"); return; }

    unsigned unit = h[0x12];
    const char *unit_s = unit == 0x00 ? "DS" :
                         unit == 0x02 ? "DS/DSI" :
                         unit == 0x03 ? "DSI ONLY" : "?";

    u32 a9_ent = rd32(h, 0x24), a9_ram = rd32(h, 0x28), a9_sz = rd32(h, 0x2C);
    u32 a7_ent = rd32(h, 0x34), a7_ram = rd32(h, 0x38), a7_sz = rd32(h, 0x3C);

    const char *a7_where = (a7_ram >= 0x02000000u && a7_ram < 0x03000000u) ? "MAIN" :
                           (a7_ram >= 0x03000000u && a7_ram < 0x04000000u) ? "IWRAM" :
                           "OTHER";

    clip_copy(nds_path, sizeof(nds_path), path, (int)sizeof(nds_path));
    nds_info = (NdsInfo){ rd32(h, 0x20), a9_ent, a9_ram, a9_sz,
                          rd32(h, 0x30), a7_ent, a7_ram, a7_sz };
    nds_valid = 1;

    open_window("NOTES");
    note_path[0] = 0;
    int len = snprintf(note, NOTE_MAX + 1,
                       "%.27s\nUNIT %02X %s\nA9 %08lX ENT %08lX\nA9 SIZE %08lX\n"
                       "A7 %08lX ENT %08lX\nA7 SIZE %08lX\nA7 RAM: %s\n",
                       name, unit, unit_s,
                       (unsigned long)a9_ram, (unsigned long)a9_ent,
                       (unsigned long)a9_sz,
                       (unsigned long)a7_ram, (unsigned long)a7_ent,
                       (unsigned long)a7_sz, a7_where);
    if (len < 0) len = 0;
    if (len > NOTE_MAX) len = NOTE_MAX;
    note_len = len;
    note_scroll = 0;
    note_follow = 0;
    set_status("NDS INFO");
}

// Stage the last inspected .nds. Returns NULL on success, or a short message.
static const char *stage_nds(void)
{
    nds_staged = 0;
    if (!nds_valid) return "NO NDS SELECTED";
    launch_result_t r = launch_stage(nds_path);
    if (r != LAUNCH_OK) return launch_result_str(r);
    nds_staged = 1;
    return NULL;
}

// ---------------------------------------------------------------- launcher hand-off
// launch_go() does not return on success. While it runs, the white of both
// screens changes colour to show how far it got (see launch.h):
// red, yellow, green, cyan, blue, magenta. The colour it stops on is the step
// that failed.
static const char *launch_staged(void)
{
    if (!nds_staged) return "STAGE FIRST";
    sound_stop_all();                 // the new program starts in silence
    launch_result_t r = launch_go(NULL);
    soundEnable();                    // still here, so the launch failed
    return launch_result_str(r);
}

// ---------------------------------------------------------------- trash
static int confirm_open = 0;        // "delete this?" dialog is showing
static char confirm_name[NAME_MAX_LEN];
static int confirm_dir = 0;

#define DLG_W 200
#define DLG_H 60
#define DLG_X ((W - DLG_W) / 2)
#define DLG_Y ((H - DLG_H) / 2 + 4)
#define DLG_BTN_W 40
#define DLG_BTN_Y (DLG_Y + DLG_H - 15)
#define DLG_CANCEL_X (DLG_X + DLG_W - 2 * DLG_BTN_W - 16)
#define DLG_DELETE_X (DLG_X + DLG_W - DLG_BTN_W - 8)

static void ask_delete(int idx)
{
    strcpy(confirm_name, ents[idx].name);
    confirm_dir = ents[idx].dir;
    confirm_open = 1;
}

static void do_delete(void)
{
    char path[PATH_LEN];
    path_in_cwd(path, sizeof(path), confirm_name);

    int ok = confirm_dir ? (rmdir(confirm_name) == 0) : (unlink(confirm_name) == 0);
    if (!ok) {
        set_finder_msg(confirm_dir ? "FOLDER NOT EMPTY" : "DELETE FAILED");
        sound_beep();
        return;
    }
    sound_trash();

    // the open note no longer has a file behind it
    if (note_path[0] && strcmp(note_path, path) == 0) {
        note_path[0] = 0;
        set_status("FILE DELETED");
    }

    int keep = fscroll;
    load_dir();
    fscroll = keep;
    int f = find_win("SD CARD");
    if (f >= 0) finder_clamp_scroll(&wins[f]);
    set_finder_msg("DELETED");
}

static void draw_confirm(void)
{
    rect(DLG_X + 2, DLG_Y + 2, DLG_W, DLG_H, BLACK);
    rect(DLG_X, DLG_Y, DLG_W, DLG_H, WHITE);
    frame_rect(DLG_X, DLG_Y, DLG_W, DLG_H, BLACK);
    frame_rect(DLG_X + 2, DLG_Y + 2, DLG_W - 4, DLG_H - 4, BLACK);

    // trash icon on the left, like an alert box
    blit_icon(icon_trash, DLG_X + 10, DLG_Y + 10, 0);

    char line[72];
    int fit = (DLG_W - 40) / 4;
    snprintf(line, sizeof(line), "DELETE %s", confirm_dir ? "THE FOLDER" : "THE FILE");
    text(DLG_X + 30, DLG_Y + 10, line, BLACK);

    char nm[64];
    clip_copy(nm, sizeof(nm), confirm_name, fit - 3);
    snprintf(line, sizeof(line), "\"%s\"?", nm);
    text(DLG_X + 30, DLG_Y + 18, line, BLACK);
    text(DLG_X + 30, DLG_Y + 28, "THIS CAN'T BE UNDONE.", BLACK);

    draw_button(DLG_CANCEL_X, DLG_BTN_Y, DLG_BTN_W, "CANCEL");
    draw_button(DLG_DELETE_X, DLG_BTN_Y, DLG_BTN_W, "DELETE");
    frame_rect(DLG_DELETE_X - 2, DLG_BTN_Y - 2, DLG_BTN_W + 4, NB_H + 4, BLACK);
}

// ---------------------------------------------------------------- cursor
static const u8 cursor_mask[11] = {
    0x80, 0xC0, 0xE0, 0xF0, 0xF8, 0xFC, 0xFE, 0xF0, 0xD0, 0x88, 0x08
};

// The pointer is a hardware sprite on the top screen, so moving it costs
// nothing and the desktop doesn't have to be redrawn. The sprite image is made
// from cursor_mask: black arrow, 1-pixel white outline, transparent elsewhere.
#define CUR_SPR_W 16
static u16 *cursor_gfx;

static void cursor_init(void)
{
    vramSetBankB(VRAM_B_MAIN_SPRITE);
    oamInit(&oamMain, SpriteMapping_1D_32, false);
    cursor_gfx = oamAllocateGfx(&oamMain, SpriteSize_16x16, SpriteColorFormat_256Color);
    SPRITE_PALETTE[1] = RGB15(31, 31, 31);
    SPRITE_PALETTE[2] = RGB15(0, 0, 0);

    // pixel (x, y) of the 16x16 image is cursor pixel (x - 1, y - 1)
    u8 img[16][16];
    memset(img, 0, sizeof(img));
    for (int j = 0; j < 11; j++)
        for (int i = 0; i < 8; i++)
            if ((cursor_mask[j] >> (7 - i)) & 1)
                for (int oy = 0; oy <= 2; oy++)
                    for (int ox = 0; ox <= 2; ox++)
                        img[j + oy][i + ox] = 1;
    for (int j = 0; j < 11; j++)
        for (int i = 0; i < 8; i++)
            if ((cursor_mask[j] >> (7 - i)) & 1)
                img[j + 1][i + 1] = 2;

    // 256-colour sprites are stored as 8x8 tiles, 64 bytes each, row-major
    // tiles; VRAM needs 16-bit writes, so pack two pixels per write.
    for (int ty = 0; ty < 2; ty++)
        for (int tx = 0; tx < 2; tx++)
            for (int y = 0; y < 8; y++)
                for (int x = 0; x < 8; x += 2) {
                    int t = ty * 2 + tx;
                    u8 a = img[ty * 8 + y][tx * 8 + x];
                    u8 b = img[ty * 8 + y][tx * 8 + x + 1];
                    cursor_gfx[t * 32 + y * 4 + x / 2] = a | (b << 8);
                }
}

static void cursor_place(int cx, int cy, int show)
{
    oamSet(&oamMain, 0, cx - 1, cy - 1, 0, 0, SpriteSize_16x16,
           SpriteColorFormat_256Color, cursor_gfx, -1, false, !show,
           false, false, false);
}

// Old software cursor, kept for reference; the sprite replaces it.
static __attribute__((unused)) void draw_cursor(int cx, int cy)
{
    for (int oy = -1; oy <= 1; oy++)
        for (int ox = -1; ox <= 1; ox++)
            for (int j = 0; j < 11; j++)
                for (int i = 0; i < 8; i++)
                    if ((cursor_mask[j] >> (7 - i)) & 1)
                        px(cx + i + ox, cy + j + oy, WHITE);
    for (int j = 0; j < 11; j++)
        for (int i = 0; i < 8; i++)
            if ((cursor_mask[j] >> (7 - i)) & 1)
                px(cx + i, cy + j, BLACK);
}

// A file being dragged toward the trash: outline + name next to the cursor.
static void draw_drag_ghost(int cx, int cy, const Ent *e)
{
    char nm[20];
    clip_copy(nm, sizeof(nm), e->name, 16);
    int w = text_w(nm) + 14;
    int x = cx + 6, y = cy + 10;
    if (x + w > W) x = W - w;
    if (y + 9 > H) y = cy - 12;
    rect(x, y, w, 9, WHITE);
    frame_rect(x, y, w, 9, BLACK);
    draw_small_file_icon(x + 2, y + 2, e->dir, BLACK, WHITE);
    text(x + 11, y + 2, nm, BLACK);
}

// ---------------------------------------------------------------- keyboard
typedef struct {
    int x, y, w, h;
    char c;            // character typed ('\b' = delete, '\n' = return, KC_SHIFT)
    char sc;           // character typed with shift
    const char *label; // NULL = draw the character itself
    int scale;
} Key;

#define KC_SHIFT 1

#define MAX_KEYS 64
#define KEY_W 24
#define KEY_H 26
#define KEY_PITCH_X 25
#define KEY_PITCH_Y 29
#define KEY_TOP 14
#define KEY_UNITS(n) ((n) * KEY_PITCH_X - 1)

static Key keys[MAX_KEYS];
static int nkeys = 0;

// shift: 0 = off, 1 = next key only, 2 = locked (tap shift twice quickly)
static int shift_state = 0;
static int shift_tap_frame = -1000;

static void add_key(int x, int y, int w, char c, char sc, const char *label, int scl)
{
    if (nkeys >= MAX_KEYS) return;
    keys[nkeys++] = (Key){ x, y, w, KEY_H, c, sc, label, scl };
}

static void build_keys(void)
{
    static const char *rows[4]  = { "1234567890", "qwertyuiop", "asdfghjkl;", "zxcvbnm,./" };
    static const char *srows[4] = { "!@#$%^&*()", "QWERTYUIOP", "ASDFGHJKL:", "ZXCVBNM<>?" };
    int x0 = (W - KEY_UNITS(10)) / 2;
    nkeys = 0;

    for (int r = 0; r < 4; r++) {
        int y = KEY_TOP + r * KEY_PITCH_Y;
        for (int i = 0; i < 10; i++)
            add_key(x0 + i * KEY_PITCH_X, y, KEY_W, rows[r][i], srows[r][i], NULL, 2);
    }

    {   // SHIFT ' - = [ ] \ DEL
        int y = KEY_TOP + 4 * KEY_PITCH_Y;
        static const char *p = "'-=[]\\", *sp = "\"_+{}|";
        add_key(x0, y, KEY_UNITS(2), KC_SHIFT, KC_SHIFT, "SHIFT", 1);
        for (int i = 0; i < 6; i++)
            add_key(x0 + (2 + i) * KEY_PITCH_X, y, KEY_W, p[i], sp[i], NULL, 2);
        add_key(x0 + 8 * KEY_PITCH_X, y, KEY_UNITS(2), '\b', '\b', "DEL", 1);
    }

    {   // ` SPACE ENTER
        int y = KEY_TOP + 5 * KEY_PITCH_Y;
        add_key(x0, y, KEY_W, '`', '~', NULL, 2);
        add_key(x0 + KEY_PITCH_X, y, KEY_UNITS(6), ' ', ' ', "SPACE", 1);
        add_key(x0 + 7 * KEY_PITCH_X, y, KEY_UNITS(3), '\n', '\n', "ENTER", 1);
    }
}

static int key_at(int tx, int ty)
{
    for (int i = 0; i < nkeys; i++)
        if (in_rect(tx, ty, keys[i].x, keys[i].y, keys[i].w + 1, keys[i].h + 1))
            return i;
    return -1;
}

static void press_key(const Key *k)
{
    if (k->c == KC_SHIFT) {
        if (shift_state == 1 && frame - shift_tap_frame < 25)
            shift_state = 2;
        else
            shift_state = shift_state ? 0 : 1;
        shift_tap_frame = frame;
        return;
    }
    sound_tick();
    note_type(shift_state ? k->sc : k->c);
    if (shift_state == 1) shift_state = 0;
}

static void draw_key(const Key *k, int pressed)
{
    int on = pressed || (k->c == KC_SHIFT && shift_state);
    rect(k->x, k->y, k->w, k->h, BLACK);
    rect(k->x + 1, k->y + 1, k->w - 2, k->h - 2, on ? BLACK : WHITE);

    char b[2] = { shift_state ? k->sc : k->c, 0 };
    const char *label = k->label ? k->label : b;
    if (k->c == KC_SHIFT && shift_state == 2) label = "CAPS LOCK";
    int tw = text_w_s(label, k->scale);
    int th = 5 * k->scale;
    text_s(k->x + (k->w - tw) / 2, k->y + (k->h - th) / 2, label,
           on ? WHITE : BLACK, k->scale);
}

// ---------------------------------------------------------------- modes
#define MODE_KEYS 0
#define MODE_PAD  1

static void draw_tabs(int mode)
{
    rect(0, 0, W, TAB_H - 1, WHITE);
    rect(0, TAB_H - 1, W, 1, BLACK);
    rect(W / 2, 0, 1, TAB_H, BLACK);

    int keys_on = (mode == MODE_KEYS);
    rect(0, 0, W / 2, TAB_H - 1, keys_on ? BLACK : WHITE);
    rect(W / 2 + 1, 0, W / 2 - 1, TAB_H - 1, keys_on ? WHITE : BLACK);

    text(W / 4 - text_w("KEYS") / 2, 3, "KEYS", keys_on ? WHITE : BLACK);
    text(3 * W / 4 - text_w("PAD") / 2, 3, "PAD", keys_on ? BLACK : WHITE);
}

static void render_bottom(int mode, int cx, int cy, int pressed)
{
    dst = back_bot;
    rect(0, 0, W, H, WHITE);

    if (mode == MODE_KEYS) {
        for (int i = 0; i < nkeys; i++)
            draw_key(&keys[i], i == pressed);
    } else {
        for (int y = TAB_H; y < H; y++)
            for (int x = 0; x < W; x++)
                if ((x & 7) == 0 && (y & 7) == 0)
                    px(x, y, BLACK);
        rect(0, TAB_H, W, 1, BLACK);

        rect(cx - 5, cy - 1, 11, 3, WHITE);
        rect(cx - 1, cy - 5, 3, 11, WHITE);
        rect(cx - 4, cy, 9, 1, BLACK);
        rect(cx, cy - 4, 1, 9, BLACK);

        const char *a = "TOUCH TO MOVE CURSOR";
        const char *b = "L = CLICK";
        rect(W / 2 - text_w(a) / 2 - 3, 160, text_w(a) + 6, 9, WHITE);
        text(W / 2 - text_w(a) / 2, 162, a, BLACK);
        rect(W / 2 - text_w(b) / 2 - 3, 172, text_w(b) + 6, 9, WHITE);
        text(W / 2 - text_w(b) / 2, 174, b, BLACK);
    }

    draw_tabs(mode);
}

// file drag toward the trash
static int fdrag_idx = -1;     // row pressed in the SD card list, or -1
static int fdrag_active = 0;   // moved far enough to count as a drag
static int fdrag_sx, fdrag_sy;

// The trash icon counts as a drop target only where no window covers it.
static int over_trash(int x, int y)
{
    return icon_hit(ICON_TRASH, x, y) && win_at(x, y) < 0;
}

static void render_top(int cx, int cy, int sel)
{
    dst = back_top;

    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            back_top[y * W + x] = ((x & 1) && (y & 1)) ? BLACK : WHITE;

    rect(0, 0, W, MENU_H - 1, WHITE);
    rect(0, MENU_H - 1, W, 1, BLACK);
    rect(6, 3, 5, 5, BLACK);
    text(20, 3, "FILE", BLACK);
    text(42, 3, "EDIT", BLACK);
    text(64, 3, "VIEW", BLACK);
    text(86, 3, "SPECIAL", BLACK);
    draw_link_status();

    int trash_hot = fdrag_active && over_trash(cx, cy);
    for (int i = 0; i < NUM_ICONS; i++)
        draw_icon_with_label(&icons[i], i == sel || (i == ICON_TRASH && trash_hot));

    for (int i = 0; i < nwins; i++)
        draw_window(&wins[i], i == nwins - 1);

    if (fdrag_active && fdrag_idx >= 0 && fdrag_idx < nents)
        draw_drag_ghost(cx, cy, &ents[fdrag_idx]);

    if (confirm_open)
        draw_confirm();
}

// ---------------------------------------------------------------- input
static int dragging = 0, drag_dx = 0, drag_dy = 0;
static int last_icon = -1, last_click_frame = -1000;
static int last_row = -1, last_row_frame = -1000;

static void click_finder(Window *wn, int cx, int cy)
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
            char name[NAME_MAX_LEN];
            strcpy(name, ents[idx].name);
            last_row = -1;
            if (ents[idx].dir)
                enter_dir(name);
            else if (is_txt(name))
                open_text_file(name);  // may change wins[], so return now
            else if (is_nds(name))
                show_nds_info(name);
            return;
        }
        fsel = idx;
        last_row = idx;
        last_row_frame = frame;
        if (strcmp(ents[idx].name, "..") != 0) {
            fdrag_idx = idx;           // might become a drag to the trash
            fdrag_active = 0;
            fdrag_sx = cx;
            fdrag_sy = cy;
        }
    }
}

static void click_notes(Window *wn, int cx, int cy)
{
    int ty = wn->y + wn->h - NB_Y_FROM_BOTTOM;
    int ay = wn->y + TITLE_H + 2;
    int ah = notes_rows(wn) * NOTE_ROW_H;

    if (in_rect(cx, cy, wn->x + NB_SAVE_X, ty, NB_SAVE_W, NB_H))
        note_save();
    else if (in_rect(cx, cy, wn->x + NB_NEW_X, ty, NB_NEW_W, NB_H))
        note_new();
    else if (in_rect(cx, cy, wn->x + wn->w - 12, ay, 10, 10)) {
        note_follow = 0;
        note_scroll--;
    } else if (in_rect(cx, cy, wn->x + wn->w - 12, ay + ah - 10, 10, 10)) {
        note_follow = 0;
        note_scroll++;
    }
}

static void click(int cx, int cy, int *sel)
{
    if (confirm_open) {
        if (in_rect(cx, cy, DLG_DELETE_X, DLG_BTN_Y, DLG_BTN_W, NB_H)) {
            confirm_open = 0;
            do_delete();
        } else if (in_rect(cx, cy, DLG_CANCEL_X, DLG_BTN_Y, DLG_BTN_W, NB_H)) {
            confirm_open = 0;
        }
        return;
    }

    int wi = win_at(cx, cy);
    if (wi >= 0) {
        int was_front = (wi == nwins - 1);
        bring_to_front(wi);
        Window *wn = front_win();
        // a back window has no close box drawn, so a click there only raises it
        if (was_front && in_rect(cx, cy, wn->x + 5, wn->y + 1, 9, 9)) {
            close_win(nwins - 1);
        } else if (cy < wn->y + TITLE_H) {
            dragging = 1;
            drag_dx = cx - wn->x;
            drag_dy = cy - wn->y;
        } else if (is_notes(wn)) {
            click_notes(wn, cx, cy);
        } else if (is_finder(wn)) {
            click_finder(wn, cx, cy);
        }
        return;
    }

    int hit = -1;
    for (int i = 0; i < NUM_ICONS; i++)
        if (icon_hit(i, cx, cy)) hit = i;

    if (hit >= 0 && hit == last_icon && frame - last_click_frame < 25)
        open_window(icons[hit].name);
    last_icon = hit;
    last_click_frame = frame;
    *sel = hit;
}

// ---------------------------------------------------------------- main
int main(void)
{
    mem_init();

    // top screen
    videoSetMode(MODE_5_2D);
    vramSetBankA(VRAM_A_MAIN_BG);
    int bg_top = bgInit(3, BgType_Bmp8, BgSize_B8_256x256, 0, 0);
    u8 *fb_top = (u8 *)bgGetGfxPtr(bg_top);
    BG_PALETTE[WHITE] = RGB15(31, 31, 31);
    BG_PALETTE[BLACK] = RGB15(0, 0, 0);

    // bottom screen
    videoSetModeSub(MODE_5_2D);
    vramSetBankC(VRAM_C_SUB_BG);
    int bg_bot = bgInitSub(3, BgType_Bmp8, BgSize_B8_256x256, 0, 0);
    u8 *fb_bot = (u8 *)bgGetGfxPtr(bg_bot);
    BG_PALETTE_SUB[WHITE] = RGB15(31, 31, 31);
    BG_PALETTE_SUB[BLACK] = RGB15(0, 0, 0);

    sd_ok = fatInitDefault();
    if (sd_ok && getcwd(root_path, sizeof(root_path) - 2)) {
        size_t rl = strlen(root_path);
        if (rl > 0 && root_path[rl - 1] != '/') {
            root_path[rl] = '/';
            root_path[rl + 1] = 0;
        }
    }
    build_keys();
    fifoSetValue32Handler(IPC_CH, arm7_reply, NULL);
    cursor_init();
    sound_init();
    sound_startup();

    int mode = MODE_KEYS;
    int cx = W / 2, cy = H / 2;
    int sel = -1;
    int touch_started_in_tabs = 0;
    int held_key = -1, held_frames = 0;
    int launch_wait = 0;   // frames to wait after R so "LAUNCHING" is seen

    // Redraw a screen only when something on it may have changed. Nothing
    // animates except the Notes text cursor (which blinks every 16 frames)
    // and status messages that time out, so a top-screen refresh every 16
    // frames covers those.
    int redraw_top = 1, redraw_bot = 1;
    int prev_cx = -1, prev_cy = -1, prev_pressed = -1;

    while (1) {
        frame++;
        scanKeys();
        u32 held = keysHeld();
        u32 down = keysDown();

        if (down & KEY_SELECT)
            mode = (mode == MODE_KEYS) ? MODE_PAD : MODE_KEYS;
        if (down & KEY_START) exit(0);
        if (down & KEY_Y) ping_arm7();
        // X stages the inspected .nds; once it is staged, X or R launches it
        // (X as well because some worn R buttons don't always register).
        int want_launch = (down & KEY_R) || ((down & KEY_X) && nds_staged);
        if ((down & KEY_X) && !want_launch) {
            const char *e = stage_nds();
            set_status(e ? e : "READY: X OR R");
            if (e) sound_beep();
        }
        if (want_launch && launch_wait == 0) {
            if (!nds_staged) {
                set_status("STAGE FIRST");
                sound_beep();
            } else {
                set_status("LAUNCHING");
                launch_wait = 3;
            }
        }
        if (launch_wait > 0 && --launch_wait == 0) {
            const char *e = launch_staged();   // does not return on success
            if (e) { set_status(e); sound_beep(); }
        }


        // ---- stylus
        int pressed_key = -1;
        if (held & KEY_TOUCH) {
            touchPosition t;
            touchRead(&t);

            if (down & KEY_TOUCH) {
                touch_started_in_tabs = (t.py < TAB_H);
                if (touch_started_in_tabs)
                    mode = (t.px < W / 2) ? MODE_KEYS : MODE_PAD;
            }

            if (!touch_started_in_tabs) {
                if (mode == MODE_PAD) {
                    cx = t.px;
                    cy = t.py;
                } else {
                    pressed_key = key_at(t.px, t.py);
                    if ((down & KEY_TOUCH) && pressed_key >= 0)
                        press_key(&keys[pressed_key]);
                }
            }
        }

        // ---- hold DEL to keep deleting
        if (pressed_key >= 0 && pressed_key == held_key && keys[pressed_key].c == '\b') {
            held_frames++;
            if (held_frames > 30 && (held_frames & 3) == 0)
                note_type('\b');
        } else {
            held_frames = 0;
        }
        held_key = pressed_key;

        // ---- d-pad nudge
        if (held & KEY_LEFT)  cx -= 2;
        if (held & KEY_RIGHT) cx += 2;
        if (held & KEY_UP)    cy -= 2;
        if (held & KEY_DOWN)  cy += 2;
        if (cx < 0) cx = 0;
        if (cx > W - 1) cx = W - 1;
        if (cy < 0) cy = 0;
        if (cy > H - 1) cy = H - 1;

        // ---- B cancels the delete dialog; otherwise A / B scroll the front window
        Window *fw = front_win();
        if (confirm_open) {
            if (down & KEY_B) confirm_open = 0;
        } else if (fw && is_finder(fw)) {
            if (down & KEY_A) { fscroll++; finder_clamp_scroll(fw); }
            if (down & KEY_B) { fscroll--; finder_clamp_scroll(fw); }
        } else if (fw && is_notes(fw)) {
            if (down & KEY_A) { note_follow = 0; note_scroll++; }
            if (down & KEY_B) { note_follow = 0; note_scroll--; }
        }

        // ---- click (L)
        if (down & KEY_L)
            click(cx, cy, &sel);

        // ---- dragging a window
        if (dragging) {
            Window *wn = front_win();
            if ((held & KEY_L) && wn) {
                wn->x = cx - drag_dx;
                wn->y = cy - drag_dy;
                if (wn->y < MENU_H) wn->y = MENU_H;
                if (wn->x < 0) wn->x = 0;
                if (wn->x > W - 20) wn->x = W - 20;
                if (wn->y > H - TITLE_H) wn->y = H - TITLE_H;
            } else {
                dragging = 0;
            }
        }

        // ---- dragging a file to the trash
        if (fdrag_idx >= 0) {
            if (held & KEY_L) {
                int dx = cx - fdrag_sx, dy = cy - fdrag_sy;
                if (dx * dx + dy * dy > 16) fdrag_active = 1;
            } else {
                if (fdrag_active && fdrag_idx < nents && over_trash(cx, cy))
                    ask_delete(fdrag_idx);
                fdrag_idx = -1;
                fdrag_active = 0;
            }
        }

        // ---- work out what needs redrawing
        u32 up = keysUp();
        int moved = (cx != prev_cx || cy != prev_cy);
        if (down || up) redraw_top = redraw_bot = 1;
        if (moved && (dragging || fdrag_idx >= 0)) redraw_top = 1;
        if (moved && mode == MODE_PAD) redraw_bot = 1;
        if (pressed_key != prev_pressed) redraw_bot = 1;
        if (held_frames > 30) redraw_top = 1;          // DEL repeat edits the note
        if ((frame & 15) == 0 || launch_wait) redraw_top = 1;
        prev_cx = cx;
        prev_cy = cy;
        prev_pressed = pressed_key;

        if (redraw_top) {
            render_top(cx, cy, sel);
            // The DMA copy below reads main RAM directly and can't see what
            // is still sitting in the ARM9's data cache, so write it out first.
            DC_FlushRange(back_top, W * H);
        }
        if (redraw_bot) {
            render_bottom(mode, cx, cy, pressed_key);
            DC_FlushRange(back_bot, W * H);
        }
        cursor_place(cx, cy, 1);

        swiWaitForVBlank();
        oamUpdate(&oamMain);
        if (redraw_top) dmaCopy(back_top, fb_top, W * H);
        if (redraw_bot) dmaCopy(back_bot, fb_bot, W * H);
        redraw_top = redraw_bot = 0;
    }

    return 0;
}
