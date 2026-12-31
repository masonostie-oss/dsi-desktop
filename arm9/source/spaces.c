// SPDX-License-Identifier: MIT
//
// Spaces: shortcuts ranked by use.

#include "desktop.h"

// Spaces: a mini desk of shortcuts on the bottom screen, ranked by how often
// each app or game is opened. Every app window the user opens and every game
// started from Arcade adds one to its count. Pinned shortcuts stay first.
// Counts live in <card>/_nds/dsi-desktop-spaces.txt, one line each:
//   A|count|last|pin|NAME          an app (NAME = its window title)
//   G|count|last|pin|name|path     a game started from Arcade
// "last" is a running number, so ties go to the one used most recently.

#define SP_NAME_LEN  ARC_NAME_LEN
#define SP_MAX       40              // apps + remembered games
#define SP_COLS      4
#define SP_ROWS      3
#define SP_TILES     (SP_COLS * SP_ROWS)
#define SP_HEAD_H    11              // "MOST USED FIRST" line under the tabs
#define SP_TOP       (TAB_H + SP_HEAD_H)
#define SP_TILE_W    (W / SP_COLS)
#define SP_TILE_H    ((H - SP_TOP) / SP_ROWS)
#define SP_HOLD      40              // frames held on a tile to pin / unpin

typedef struct {
    u8 game;                         // 0 = app, 1 = game
    u8 pin;
    u32 count, last;
    char name[SP_NAME_LEN];
    char path[ARC_PATH_LEN];         // games only
} Space;

// the apps, in the order shown before anything has been used
static const char *const sp_apps[] = {
    "DRIVES", "NOTEBOOK", "ARCADE", "WEB", "LISTEN", "TIME",
    "CALCULATOR", "PAINT", "POPPOL", "SETTINGS", "UTILITIES", "VOICE MEMOS", "FILE TRANSFER",
};
#define SP_NAPPS ((int)(sizeof(sp_apps) / sizeof(sp_apps[0])))

static Space spaces[SP_MAX];
static int nspaces = 0;
static u32 sp_seq = 0;               // the newest "last" handed out
static int sp_order[SP_MAX];         // spaces[] indices, best first
static int sp_press = -1;            // tile under the stylus, or -1
static int sp_press_frames = 0;
static int sp_press_used = 0;        // the hold already pinned / unpinned
static char sp_msg[32] = "";
int sp_msg_until = 0;
static int sp_ready = 0;             // spaces_load() has run

static void set_sp_msg(const char *s)
{
    clip_copy(sp_msg, sizeof(sp_msg), s, (int)sizeof(sp_msg));
    sp_msg_until = frame + 150;
}

static void spaces_path(char *out, size_t n)
{
    find_card_root();
    snprintf(out, n, "%s_nds/dsi-desktop-spaces.txt", card_root);
}

static int sp_find(int game, const char *key)
{
    for (int i = 0; i < nspaces; i++)
        if (spaces[i].game == game && strcmp(game ? spaces[i].path : spaces[i].name, key) == 0)
            return i;
    return -1;
}

// Is a before b on the desk?
static int sp_before(const Space *a, const Space *b, int ia, int ib)
{
    if (a->pin != b->pin) return a->pin > b->pin;
    if (a->count != b->count) return a->count > b->count;
    if (a->last != b->last) return a->last > b->last;
    return ia < ib;                  // apps keep their starting order
}

static void sp_sort(void)
{
    for (int i = 0; i < nspaces; i++) sp_order[i] = i;
    for (int i = 1; i < nspaces; i++) {        // insertion sort, n <= 40
        int v = sp_order[i], j = i - 1;
        while (j >= 0 && sp_before(&spaces[v], &spaces[sp_order[j]], v, sp_order[j])) {
            sp_order[j + 1] = sp_order[j];
            j--;
        }
        sp_order[j + 1] = v;
    }
}

static void spaces_save(void)
{
    if (!sd_ok) return;
    char p[64];
    spaces_path(p, sizeof(p));
    FILE *f = safe_open_w(p);
    if (!f) return;
    for (int i = 0; i < nspaces; i++) {
        const Space *s = &spaces[i];
        if (s->game)
            fprintf(f, "G|%lu|%lu|%d|%s|%s\n", (unsigned long)s->count,
                    (unsigned long)s->last, s->pin, s->name, s->path);
        else
            fprintf(f, "A|%lu|%lu|%d|%s\n", (unsigned long)s->count,
                    (unsigned long)s->last, s->pin, s->name);
    }
    safe_commit(f, p);
}

// copy the text up to the next '|' (or the line end) and step past it
static const char *sp_field(const char *s, char *out, size_t n)
{
    size_t k = 0;
    while (*s && *s != '|' && *s != '\n' && *s != '\r') {
        if (k + 1 < n) out[k++] = *s;
        s++;
    }
    out[k] = 0;
    return *s == '|' ? s + 1 : s;
}

void spaces_load(void)
{
    nspaces = 0;
    for (int i = 0; i < SP_NAPPS; i++) {
        Space *s = &spaces[nspaces++];
        memset(s, 0, sizeof(*s));
        clip_copy(s->name, sizeof(s->name), sp_apps[i], SP_NAME_LEN);
    }
    sp_ready = 1;

    char p[64];
    spaces_path(p, sizeof(p));
    FILE *f = sd_ok ? safe_open_r(p) : NULL;
    if (f) {
        static char line[ARC_PATH_LEN + SP_NAME_LEN + 40];
        while (fgets(line, sizeof(line), f)) {
            char kind[4], num[3][16], name[SP_NAME_LEN], path[ARC_PATH_LEN];
            const char *q = sp_field(line, kind, sizeof(kind));
            for (int k = 0; k < 3; k++) q = sp_field(q, num[k], sizeof(num[k]));
            q = sp_field(q, name, sizeof(name));
            sp_field(q, path, sizeof(path));
            int game = (kind[0] == 'G');
            if ((kind[0] != 'A' && !game) || !name[0] || (game && !path[0])) continue;

            int i = sp_find(game, game ? path : name);
            if (i < 0) {
                if (!game || nspaces >= SP_MAX) continue;   // unknown app names are dropped
                i = nspaces++;
                memset(&spaces[i], 0, sizeof(spaces[i]));
                spaces[i].game = 1;
                clip_copy(spaces[i].name, sizeof(spaces[i].name), name, SP_NAME_LEN);
                clip_copy(spaces[i].path, sizeof(spaces[i].path), path, ARC_PATH_LEN);
            }
            spaces[i].count = (u32)strtoul(num[0], NULL, 10);
            spaces[i].last = (u32)strtoul(num[1], NULL, 10);
            spaces[i].pin = atoi(num[2]) ? 1 : 0;
            if (spaces[i].last > sp_seq) sp_seq = spaces[i].last;
        }
        fclose(f);
    }
    sp_sort();
}

// The least useful remembered game, to make room for a new one.
static int sp_evict_game(void)
{
    int worst = -1;
    for (int i = 0; i < nspaces; i++)
        if (spaces[i].game && !spaces[i].pin &&
            (worst < 0 || sp_before(&spaces[worst], &spaces[i], worst, i)))
            worst = i;
    return worst;
}

static void sp_bump(int i)
{
    spaces[i].count++;
    spaces[i].last = ++sp_seq;
    sp_sort();
    spaces_save();
}

// open_window() calls this for each new window
void spaces_note_app(const char *title)
{
    if (!sp_ready) return;
    int i = sp_find(0, title);
    if (i >= 0) sp_bump(i);
}

// arcade_play() calls this once a game is ready to start
void spaces_note_game(const char *name, const char *path)
{
    if (!sp_ready) return;
    int i = sp_find(1, path);
    if (i < 0) {
        if (nspaces < SP_MAX) i = nspaces++;
        else if ((i = sp_evict_game()) < 0) return;
        memset(&spaces[i], 0, sizeof(spaces[i]));
        spaces[i].game = 1;
        clip_copy(spaces[i].name, sizeof(spaces[i].name), name, SP_NAME_LEN);
        clip_copy(spaces[i].path, sizeof(spaces[i].path), path, ARC_PATH_LEN);
    }
    sp_bump(i);
}

static const u16 *sp_icon_of(const char *name)
{
    static const struct { const char *name; const u16 *bits; } map[] = {
        { "DRIVES", icon_hdd }, { "NOTEBOOK", icon_notes }, { "ARCADE", icon_arcade },
        { "WEB", icon_globe }, { "LISTEN", icon_listen }, { "TIME", icon_clock },
        { "CALCULATOR", icon_calc }, { "PAINT", icon_paint }, { "SETTINGS", icon_gear },
        { "UTILITIES", icon_tools }, { "VOICE MEMOS", icon_mic }, { "FILE TRANSFER", icon_xfer },
    };
    for (int i = 0; i < (int)(sizeof(map) / sizeof(map[0])); i++)
        if (strcmp(map[i].name, name) == 0) return map[i].bits;
    return NULL;
}

static void blit_icon_2x(const u16 *icon, int x, int y)
{
    const u8 *dot = icon_dots(icon);
    for (int j = 0; j < ICON_H; j++)
        for (int i = 0; i < ICON_W; i++)
        {
            u8 c = dot[j * ICON_W + i];
            if (c != WHITE) rect(x + i * 2, y + j * 2, 2, 2, c);
        }
}

// a game card, 22 x 22, the size of a doubled icon
static void sp_draw_cart(int x, int y)
{
    rect(x + 2, y, 18, 22, BLACK);
    rect(x + 3, y + 1, 16, 20, WHITE);
    rect(x + 15, y, 5, 3, WHITE);                // the cut corner
    rect(x + 15, y + 2, 1, 1, BLACK);
    rect(x + 16, y + 3, 3, 1, BLACK);
    rect(x + 19, y + 3, 1, 18, BLACK);
    rect(x + 5, y + 4, 9, 9, BLACK);             // label
    rect(x + 6, y + 5, 7, 7, WHITE);
    for (int k = 0; k < 4; k++) rect(x + 5 + k * 3, y + 16, 2, 4, BLACK);   // contacts
}

static void sp_tile_rect(int slot, int *x, int *y)
{
    *x = (slot % SP_COLS) * SP_TILE_W;
    *y = SP_TOP + (slot / SP_COLS) * SP_TILE_H;
}

static int sp_slot_at(int tx, int ty)
{
    if (ty < SP_TOP || ty >= SP_TOP + SP_ROWS * SP_TILE_H) return -1;
    int slot = (ty - SP_TOP) / SP_TILE_H * SP_COLS + tx / SP_TILE_W;
    return (slot < SP_TILES && slot < nspaces) ? slot : -1;
}

void render_spaces_tab(void)
{
    if (!sp_ready) spaces_load();

    // header: what this is, or a short message
    const char *head = (frame < sp_msg_until) ? sp_msg : "SPACES: MOST USED FIRST. HOLD TO PIN";
    text(4, TAB_H + 3, head, BLACK);
    rect(0, SP_TOP - 1, W, 1, BLACK);

    for (int slot = 0; slot < SP_TILES && slot < nspaces; slot++) {
        const Space *s = &spaces[sp_order[slot]];
        int x, y;
        sp_tile_rect(slot, &x, &y);
        int on = (slot == sp_press);
        if (on) rect(x + 2, y + 2, SP_TILE_W - 4, SP_TILE_H - 4, BLACK);
        else frame_rect(x + 2, y + 2, SP_TILE_W - 4, SP_TILE_H - 4, BLACK);
        u8 fg = on ? WHITE : BLACK;

        int ix = x + SP_TILE_W / 2 - 11, iy = y + 8;
        if (s->game) {
            sp_draw_cart(ix, iy);
        } else if (strcmp(s->name, "POPPOL") == 0) {
            draw_pp_face(ix - 1, iy - 1, 0, 1);
        } else {
            const u16 *ic = sp_icon_of(s->name);
            if (ic) {
                rect(ix - 1, iy - 1, 24, 24, WHITE);
                blit_icon_2x(ic, ix, iy);
            }
        }
        if (on) frame_rect(ix - 2, iy - 2, 26, 26, WHITE);

        char label[16];
        clip_copy(label, sizeof(label), s->name, (SP_TILE_W - 8) / 4);
        text(x + SP_TILE_W / 2 - text_w(label) / 2, y + SP_TILE_H - 15, label, fg);

        if (s->count) {                          // uses, top right
            char n[8];
            snprintf(n, sizeof(n), "%lu", (unsigned long)(s->count > 999 ? 999 : s->count));
            text(x + SP_TILE_W - 5 - text_w(n), y + 5, n, fg);
        }
        if (s->pin) {                            // a pin, top left
            rect(x + 5, y + 5, 5, 3, fg);
            rect(x + 7, y + 8, 1, 4, fg);
        }
    }
}

static void spaces_open(int slot)
{
    const Space *s = &spaces[sp_order[slot]];
    if (s->game) {
        if (!arc_scanned) arcade_scan();
        for (int t = 0; t < 2; t++) {
            arc_tab = t;
            for (int i = 0; i < arc_count(); i++)
                if (strcmp(arc_list()[i].path, s->path) == 0) {
                    arc_sel = -1;
                    arcade_play(i);
                    set_sp_msg(arc_msg);
                    return;
                }
        }
        arc_tab = ARC_TAB_NDS;
        set_sp_msg("GAME NOT FOUND ON SD");
        sound_beep();
    } else if (strcmp(s->name, "WEB") == 0) {
        web_open();
    } else if (strcmp(s->name, "POPPOL") == 0) {
        pp_open();
    } else {
        // open_window() keeps the title pointer, so hand it the constant
        for (int k = 0; k < SP_NAPPS; k++)
            if (strcmp(sp_apps[k], s->name) == 0) open_window(sp_apps[k]);
    }
}

// Stylus on the Spaces tab, every frame it is down. Returns the new mode.
int spaces_touch(int tx, int ty, int first)
{
    int slot = sp_slot_at(tx, ty);
    if (first) {
        sp_press = slot;
        sp_press_frames = 0;
        sp_press_used = 0;
        return MODE_SPACES;
    }
    if (slot != sp_press) {          // slid off the tile: nothing happens
        sp_press = -1;
        return MODE_SPACES;
    }
    if (sp_press >= 0 && !sp_press_used && ++sp_press_frames == SP_HOLD) {
        Space *s = &spaces[sp_order[sp_press]];
        s->pin = !s->pin;
        set_sp_msg(s->pin ? "PINNED" : "UNPINNED");
        sound_tick();
        sp_press_used = 1;
        sp_sort();
        spaces_save();
        sp_press = -1;
    }
    return MODE_SPACES;
}

// Stylus lifted on the Spaces tab: a short tap opens the shortcut.
int spaces_release(void)
{
    int slot = sp_press;
    sp_press = -1;
    if (slot < 0 || sp_press_used) return MODE_SPACES;
    sound_tick();
    const Space *s = &spaces[sp_order[slot]];
    int notebook = !s->game && strcmp(s->name, "NOTEBOOK") == 0;
    spaces_open(slot);
    return notebook ? MODE_KEYS : MODE_SPACES;   // Notebook wants the keyboard
}
