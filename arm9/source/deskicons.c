// SPDX-License-Identifier: MIT
//
// Icons on the desktop: the apps, shortcuts, moving them and cleaning up.

#include "desktop.h"

// Every icon sits in a cell of a 6 x 6 grid, numbered row by row, so the
// desktop always looks neat. The apps come first in the list, shortcuts after.
static const Icon app_icons[NUM_APP_ICONS] = {
    { icon_hdd,    "DRIVES",    NULL,  5 },
    { icon_trash,  "TRASH",     NULL, 35 },
    { icon_notes,  "NOTEBOOK",  NULL,  0 },
    { icon_arcade, "ARCADE",    NULL, 11 },
    { icon_gear,   "SETTINGS",  NULL, 17 },
    { icon_clock,  "TIME",      NULL, 23 },
    { icon_camera, "CAMERA",    NULL,  6 },
    { icon_tools,  "UTILITIES", NULL, 12 },
    { icon_listen, "LISTEN",    NULL, 18 },
    { icon_globe,  "WEB",       NULL, 24 },
};
Icon icons[MAX_ICONS];
int nicons = 0;
int desk_ver = 0;                    // goes up when any icon changes

#define CELL_W 42
#define CELL_CHARS 10                // letters of a name that fit in a cell

int idrag = -1;                      // the icon that is held, or -1
static int idrag_active = 0;         // moved far enough to count
static int idrag_sx, idrag_sy, idrag_dx, idrag_dy;

static int cell_x(int cell) { return 2 + CELL_W * (cell % GRID_COLS) + CELL_W / 2 - ICON_W / 2; }
static int cell_y(int cell) { return MENU_H + 8 + (cell / GRID_COLS) * 148 / (GRID_ROWS - 1); }

static int icon_in_cell(int cell)
{
    for (int i = 0; i < nicons; i++)
        if (icons[i].cell == cell) return i;
    return -1;
}

// The nearest cell to (x, y) that is free, or that icon `mine` is in; -1
// when the desktop is full.
static int free_cell_near(int x, int y, int mine)
{
    int best = -1, bd = 0;
    for (int c = 0; c < MAX_ICONS; c++) {
        int o = icon_in_cell(c);
        if (o >= 0 && o != mine) continue;
        int dx = cell_x(c) - x, dy = cell_y(c) - y, d = dx * dx + dy * dy;
        // one behind a window only when there is no other
        if (!gdrag_active && win_at(cell_x(c) + ICON_W / 2, cell_y(c) + ICON_H / 2) >= 0) d += 4 * W * W;
        if (best < 0 || d < bd) { best = c; bd = d; }
    }
    return best;
}

// Where shortcuts go when nobody picked a place: down the middle columns
// first, then the two places left beside the apps.
static int nth_shortcut_cell(int n)
{
    if (n < 4 * GRID_ROWS) return (n % GRID_ROWS) * GRID_COLS + 1 + n / GRID_ROWS;
    return n == 4 * GRID_ROWS ? 30 : 29;
}

// ---- the file: _nds/dsi-desktop-icons.txt, one icon a line. An app that has
// been moved is "cell @NAME", a shortcut is "cell sd:/its/file".
static void icons_path(char *out, size_t n)
{
    find_card_root();
    snprintf(out, n, "%s_nds/dsi-desktop-icons.txt", card_root);
}

static void icons_save(void)
{
    desk_ver++;
    if (!sd_ok) return;
    char p[64];
    icons_path(p, sizeof(p));
    FILE *f = safe_open_w(p);
    if (!f) return;
    for (int i = 0; i < nicons; i++) {
        if (icons[i].path) fprintf(f, "%d %s\n", icons[i].cell, icons[i].path);
        else if (icons[i].cell != app_icons[i].cell) fprintf(f, "%d @%s\n", icons[i].cell, icons[i].name);
    }
    safe_commit(f, p);
}

// The name under a shortcut: the file's, without the ending.
static char *short_name(const char *path)
{
    const char *base = file_name_of(path), *dot = strrchr(base, '.');
    size_t n = (dot && dot != base) ? (size_t)(dot - base) : strlen(base);
    char *s = malloc(n + 1);
    if (s) { memcpy(s, base, n); s[n] = 0; }
    return s;
}

static const u16 *short_bits(const char *path)
{
    if (path_is_dir(path)) return icon_folder;
    if (is_nds(path)) return icon_cart;
    if (is_gba(path)) return icon_gba;
    if (is_txt(path)) return icon_notes;
    if (is_wav(path)) return icon_listen;
    if (name_is_bmp(path)) return icon_picture;
    return icon_file;
}

static int shortcut_put(const char *path, int cell)
{
    if (nicons >= MAX_ICONS || cell < 0) return -1;
    Icon *ic = &icons[nicons];
    ic->path = strdup(path);
    ic->name = short_name(path);
    if (!ic->path || !ic->name) { free(ic->path); free((char *)ic->name); return -1; }
    ic->bits = short_bits(path);
    ic->pic = is_nds(path) ? game_pic(path) : NULL;
    ic->cell = cell;
    return nicons++;
}

static void shortcut_remove(int i)
{
    if (i < NUM_APP_ICONS || i >= nicons) return;
    free(icons[i].path);
    free(icons[i].pic);
    free((char *)icons[i].name);
    memmove(&icons[i], &icons[i + 1], (nicons - i - 1) * sizeof(Icon));
    nicons--;
}

void icons_load(void)
{
    desk_ver++;
    memcpy(icons, app_icons, sizeof(app_icons));
    nicons = NUM_APP_ICONS;
    if (!sd_ok) return;
    char p[64];
    static char line[PATH_LEN + 16];
    icons_path(p, sizeof(p));
    FILE *f = safe_open_r(p);
    if (!f) return;
    // the apps first, so a shortcut can never take an app's place
    for (int pass = 0; pass < 2; pass++) {
        rewind(f);
        while (fgets(line, sizeof(line), f)) {
            line[strcspn(line, "\r\n")] = 0;
            char *what = strchr(line, ' ');
            int cell = atoi(line);
            if (!what++ || cell < 0 || cell >= MAX_ICONS) continue;
            if (pass == 0 && *what == '@') {
                for (int i = 0; i < NUM_APP_ICONS; i++)
                    if (!strcmp(icons[i].name, what + 1)) icons[i].cell = cell;
            } else if (pass == 1 && *what != '@' && strchr(what, ':')) {
                if (icon_in_cell(cell) >= 0) cell = free_cell_near(cell_x(cell), cell_y(cell), -1);
                shortcut_put(what, cell);
            }
        }
        if (pass) continue;
        for (int i = 0; i < NUM_APP_ICONS; i++)          // two in one place: move the second
            for (int k = 0; k < i; k++)
                if (icons[k].cell == icons[i].cell) {
                    int c = icons[i].cell;
                    icons[i].cell = -1;
                    icons[i].cell = free_cell_near(cell_x(c), cell_y(c), -1);
                }
    }
    fclose(f);
}

static int by_kind_and_name(const void *a, const void *b)
{
    const Icon *x = a, *y = b;
    int fx = x->bits == icon_folder, fy = y->bits == icon_folder;
    return fx != fy ? fy - fx : strcasecmp(x->name, y->name);
}

// VIEW > CLEAN UP DESKTOP: the apps go back to the sides, and shortcuts line
// up between them, folders first and then by name.
void icons_clean_up(void)
{
    for (int i = 0; i < NUM_APP_ICONS; i++) icons[i].cell = app_icons[i].cell;
    qsort(icons + NUM_APP_ICONS, nicons - NUM_APP_ICONS, sizeof(Icon), by_kind_and_name);
    for (int i = NUM_APP_ICONS; i < nicons; i++) icons[i].cell = nth_shortcut_cell(i - NUM_APP_ICONS);
    icons_save();
    sound_tick();
}

// A file or folder was renamed or moved from the desktop: its shortcuts, and
// those to things inside it, follow.
void icons_follow(const char *from, const char *to)
{
    size_t fl = strlen(from);
    int changed = 0;
    for (int i = NUM_APP_ICONS; i < nicons; i++) {
        char *p = icons[i].path, t[PATH_LEN];
        if (strncmp(p, from, fl) || (p[fl] && p[fl] != '/')) continue;
        snprintf(t, sizeof(t), "%s%s", to, p + fl);
        char *np = strdup(t), *nn = short_name(t);
        if (!np || !nn) { free(np); free(nn); continue; }
        free(p);
        free((char *)icons[i].name);
        icons[i].path = np;
        icons[i].name = nn;
        icons[i].bits = short_bits(np);
        changed = 1;
    }
    if (changed) icons_save();
}

// ---- shortcuts
// Make one near (x, y), or in the next neat place when x < 0. A file only
// gets one shortcut; asking again moves the one it has.
int shortcut_add(const char *path, int x, int y)
{
    int i, had = -1;
    for (i = NUM_APP_ICONS; i < nicons; i++)
        if (!strcasecmp(icons[i].path, path)) had = i;
    int cell = -1;
    if (x >= 0) {
        cell = free_cell_near(x, y, had);
    } else if (had >= 0) {
        cell = icons[had].cell;
    } else {
        for (int n = 0; n < MAX_ICONS - NUM_APP_ICONS && cell < 0; n++)
            if (icon_in_cell(nth_shortcut_cell(n)) < 0) cell = nth_shortcut_cell(n);
        if (cell < 0) cell = free_cell_near(W / 2, H / 2, -1);
    }
    if (cell < 0) { set_status("THE DESKTOP IS FULL"); sound_beep(); return 0; }
    if (had >= 0) icons[had].cell = cell;
    else if (shortcut_put(path, cell) < 0) { set_status("NOT ENOUGH MEMORY"); sound_beep(); return 0; }
    icons_save();
    set_status(had >= 0 ? "IT'S ALREADY THERE" : "SHORTCUT MADE");
    sound_tick();
    return 1;
}

// Drives' FILE > MAKE SHORTCUT, for the row picked there.
void shortcut_selected(void)
{
    if (fsel < 0 || fsel >= nents || !strcmp(ents[fsel].name, "..")) { set_finder_msg("PICK A FILE FIRST"); sound_beep(); return; }
    char path[PATH_LEN];
    path_in_cwd(path, sizeof(path), ents[fsel].name);
    if (shortcut_add(path, -1, 0)) set_finder_msg("IT'S ON THE DESKTOP");
}

void icon_open(int i)
{
    if (i < 0 || i >= nicons) return;
    const Icon *ic = &icons[i];
    if (!ic->path) { app_open(app_find(ic->name)); return; }
    const char *err = file_exists(ic->path) ? open_path(ic->path) : "ITS FILE ISN'T THERE ANY MORE.";
    if (!err) return;
    // say why, and where it pointed
    memset(dlg_info, 0, sizeof(dlg_info));
    clip_copy(dlg_info[0], sizeof(dlg_info[0]), ic->name, (DLG_W - 20) / 4);
    snprintf(dlg_info[1], sizeof(dlg_info[1]), "%s", err);
    int len = (int)strlen(ic->path), fit = (DLG_W - 20) / 4 - 5;
    snprintf(dlg_info[2], sizeof(dlg_info[2]), "FILE: %s", len > fit ? ic->path + len - fit : ic->path);
    snprintf(dlg_info[3], sizeof(dlg_info[3]), "DRAG THE SHORTCUT TO THE TRASH TO REMOVE IT.");
    dlg_kind = DLGK_INFO;
    sound_beep();
}

// ---- drawing
// How light the wallpaper under this box is, 0 (black) to 31 (white). It asks
// the screen's own palette, so it is right for every theme and for photos.
static int light_under(int x, int y, int w, int h)
{
    int sum = 0, n = 0;
    for (int j = y; j < y + h; j += 2)
        for (int i = x; i < x + w; i++) {
            if (i < 0 || i >= W || j < 0 || j >= H) continue;
            u16 c = BG_PALETTE[dst[j * W + i]];
            sum += 5 * (c & 31) + 9 * ((c >> 5) & 31) + 2 * ((c >> 10) & 31);
            n++;
        }
    return n ? sum / (16 * n) : 31;
}

// Which dots of an icon belong to it: everything the white around it can't
// reach. Row j, column i is bit i + 1 of mask[j + 1]; the rim is empty.
static void icon_shape(const u16 *bits, u16 mask[ICON_H + 2])
{
    u16 out[ICON_H + 2], ink[ICON_H + 2] = { 0 };
    const u16 all = (1 << (ICON_W + 2)) - 1;
    for (int j = 0; j < ICON_H; j++)
        for (int i = 0; i < ICON_W; i++)
            if ((bits[j] >> (ICON_W - 1 - i)) & 1) ink[j + 1] |= 2 << i;
    for (int j = 0; j < ICON_H + 2; j++) out[j] = (j == 0 || j == ICON_H + 1) ? all : 1 | (2 << ICON_W);
    for (int again = 1; again;) {
        again = 0;
        for (int j = 0; j < ICON_H + 2; j++) {
            u16 v = out[j] | (out[j] << 1) | (out[j] >> 1);
            if (j) v |= out[j - 1];
            if (j <= ICON_H) v |= out[j + 1];
            v &= all & ~ink[j];
            if (v & ~out[j]) { out[j] |= v; again = 1; }
        }
    }
    for (int j = 0; j < ICON_H + 2; j++) mask[j] = all & ~out[j];
}

// An icon with nothing behind it: only its own dots, with a thin rim where
// the wallpaper is too dark for a black outline.
static void blit_icon_clear(const u16 *bits, int x, int y, int invert, int rim)
{
    u16 m[ICON_H + 2];
    icon_shape(bits, m);
    const u8 *dot = icon_dots(bits);
    for (int j = 0; j < ICON_H + 2; j++) {
        u16 near = m[j] | (m[j] << 1) | (m[j] >> 1);
        u16 up = j ? m[j - 1] : 0, dn = j <= ICON_H ? m[j + 1] : 0;
        near |= up | dn;
        for (int i = 0; i < ICON_W + 2; i++) {
            if ((m[j] >> i) & 1) {
                u8 c = dot[(j - 1) * ICON_W + i - 1];
                if (invert && colour_ui()) c = c == WHITE ? HI : c == HI ? WHITE : c;
                else if (invert) c = c == BLACK ? WHITE : BLACK;
                px(x + i - 1, y + j - 1, c);
            } else if ((rim || (invert && !colour_ui())) && ((near >> i) & 1)) {
                px(x + i - 1, y + j - 1, invert && !colour_ui() && !rim ? BLACK : WHITE);
            }
        }
    }
}

// The little arrow in the corner that says "this is a shortcut".
static void draw_badge(int x, int y)
{
    static const u8 arrow[5] = { 7, 3, 5, 8, 16 };
    rect(x + 1, y + 1, 5, 5, WHITE);
    frame_rect(x, y, 7, 7, BLACK);
    for (int j = 0; j < 5; j++)
        for (int i = 0; i < 5; i++)
            if ((arrow[j] >> (4 - i)) & 1) px(x + 1 + i, y + 1 + j, BLACK);
}

// What is written under an icon. A long name is cut to fit its cell, and
// shown in full while the icon is picked.
static void icon_label(const Icon *ic, int selected, char *out, size_t n)
{
    int len = (int)strlen(ic->name);
    if (len <= CELL_CHARS || selected) clip_copy(out, n, ic->name, 40);
    else snprintf(out, n, "%.*s..", CELL_CHARS - 3, ic->name);
}

static void draw_icon_at(const Icon *ic, int x, int y, int selected)
{
    char name[48];
    icon_label(ic, selected, name, sizeof(name));
    int w = text_w(name);
    int lx = x + ICON_W / 2 - w / 2;
    int ly = y + ICON_H + 3;
    if (lx + w > W - 1) lx = W - 1 - w;
    if (lx < 1) lx = 1;
    int rim = light_under(x, y, ICON_W, ICON_H) < 21;
    // white letters on a dark wallpaper; photos turn dark sooner, their
    // colours are busier than a pattern's
    int dark = light_under(lx, ly, w, 5) < (wall == WP_PICTURE ? 18 : 12);

    if (ic->pic) {                   // a game's own picture, a little bigger
        for (int j = 0; j < 16; j++)
            for (int i = 0; i < 16; i++) {
                u32 c = ic->pic[j * 16 + i];
                if (c != NO_DOT) px(x - 3 + i, y - 4 + j, icon_colour(c, i, j));
            }
        if (selected) frame_rect(x - 4, y - 5, 18, 18, colour_ui() ? HI : BLACK);
    } else {
        blit_icon_clear(ic->bits, x, y, selected, rim);
    }
    if (ic->path) draw_badge(x - 4, y + ICON_H - 6);
    if (selected) {
        rect(lx - 1, ly - 1, w + 2, 7, colour_ui() ? HI : dark ? WHITE : BLACK);
        text(lx, ly, name, !colour_ui() && dark ? BLACK : WHITE);
        return;
    }
    // the letters with a thin edge of the other colour, and nothing else
    u8 ink = dark ? WHITE : BLACK, edge = dark ? BLACK : WHITE;
    text(lx + 1, ly, name, edge);
    text(lx - 1, ly, name, edge);
    text(lx, ly + 1, name, edge);
    text(lx, ly - 1, name, edge);
    text(lx, ly, name, ink);
}

static void draw_desk_icons(int sel, int trash_hot)
{
    for (int i = 0; i < nicons; i++)
        if (i != sel && i != idrag)
            draw_icon_at(&icons[i], cell_x(icons[i].cell), cell_y(icons[i].cell), i == ICON_TRASH && trash_hot);
    if (sel >= 0 && sel < nicons && (sel != idrag || !idrag_active))      // its name may cover others
        draw_icon_at(&icons[sel], cell_x(icons[sel].cell), cell_y(icons[sel].cell), 1);
}

// The wallpaper with every icon on it. It only changes when an icon does, so
// a picture of it is kept and the usual redraw is one copy.
void draw_desktop(int cx, int cy, int sel, int trash_hot)
{
    static u8 *kept = NULL;
    static int was[6];
    if (idrag >= NUM_APP_ICONS && over_trash(cx, cy)) trash_hot = 1;
    int now[6] = { desk_ver, sel, idrag, idrag_active, trash_hot, 1 };
    if (kept && wall_cache_ok && !memcmp(now, was, sizeof(now))) {
        memcpy(dst, kept, W * H);
        return;
    }
    draw_wallpaper();
    draw_desk_icons(sel, trash_hot);
    if (!kept) kept = malloc(W * H);
    if (!kept) return;                       // short of memory: drawn each time
    memcpy(kept, dst, W * H);
    memcpy(was, now, sizeof(was));
}

// The middle of an app's icon. 0 when it has none on the desktop.
int icon_spot(const char *app, int *x, int *y)
{
    for (int i = 0; i < nicons; i++)
        if (!icons[i].path && !strcmp(icons[i].name, app)) {
            *x = cell_x(icons[i].cell) + ICON_W / 2;
            *y = cell_y(icons[i].cell) + ICON_H / 2;
            return 1;
        }
    return 0;
}

int icon_hit(int i, int x, int y)
{
    char name[48];
    int ix = cell_x(icons[i].cell), iy = cell_y(icons[i].cell);
    icon_label(&icons[i], 0, name, sizeof(name));
    int w = text_w(name) + 2;
    return in_rect(x, y, ix - 3, iy - 2, ICON_W + 5, ICON_H + 12) ||
           in_rect(x, y, ix + ICON_W / 2 - w / 2, iy + ICON_H + 2, w, 8);
}

// ---- moving: hold L (or A) on an icon and move the pointer. A file dragged
// out of Drives lands the same way.

// A game pressed in Arcade, and dragged out of it onto the desktop. The
// windows step aside while it moves, since Arcade can fill the screen.
static Icon gdrag;
static Game gdrag_game;
static int gdrag_idx = -1, gdrag_play, gdrag_sx, gdrag_sy;
int gdrag_active = 0;

// Could something dropped here land on the desktop?
static int bare_desktop(int x, int y) { return y >= MENU_H && win_at(x, y) < 0; }

// Dots round the cell a drop would land in.
static void draw_target(int cell)
{
    if (cell < 0) return;
    int x = cell_x(cell) + ICON_W / 2 - CELL_W / 2, y = cell_y(cell) - 3;
    for (int k = 0; k < CELL_W; k++) {
        u8 c = (k >> 1) & 1 ? WHITE : BLACK;
        px(x + k, y, c);
        px(x + k, y + 26, c);
    }
    for (int k = 0; k <= 26; k++) {
        u8 c = (k >> 1) & 1 ? WHITE : BLACK;
        px(x, y + k, c);
        px(x + CELL_W - 1, y + k, c);
    }
}

void draw_desk_drag(int cx, int cy)
{
    if (idrag >= 0 && idrag_active) {
        int x = cx - idrag_dx, y = cy - idrag_dy;
        if (bare_desktop(cx, cy) && !(idrag >= NUM_APP_ICONS && over_trash(cx, cy)))
            draw_target(free_cell_near(x, y, idrag));
        draw_icon_at(&icons[idrag], x, y, 1);
    } else if (gdrag_active) {
        int x = cx - ICON_W / 2, y = cy - ICON_H / 2;
        if (cy >= MENU_H && !icon_hit(ICON_TRASH, cx, cy)) draw_target(free_cell_near(x, y, -1));
        draw_icon_at(&gdrag, x, y, 1);
    } else if (fdrag_active && bare_desktop(cx, cy) && !over_trash(cx, cy)) {
        draw_target(free_cell_near(cx - ICON_W / 2, cy - ICON_H / 2, -1));
    }
}

void idrag_start(int i, int cx, int cy)
{
    idrag = i;                       // might become a drag
    idrag_active = 0;
    idrag_sx = cx;
    idrag_sy = cy;
    idrag_dx = cx - cell_x(icons[i].cell);
    idrag_dy = cy - cell_y(icons[i].cell);
}

// Once a frame while an icon is held; returns 1 when the desktop should
// redraw. *sel is the picked icon.
int idrag_tick(int cx, int cy, int held, int *sel)
{
    int dx = cx - idrag_sx, dy = cy - idrag_sy;
    if (held) {
        if (!idrag_active && dx * dx + dy * dy <= 16) return 0;
        idrag_active = 1;
        return 1;
    }
    int i = idrag, was = idrag_active;
    idrag = -1;
    idrag_active = 0;
    if (!was) return 0;
    last_icon = -1;                  // letting go is not half of a double click
    if (icons[i].path && over_trash(cx, cy)) {
        // only the shortcut goes. The file it points to is never touched
        shortcut_remove(i);
        *sel = -1;
        icons_save();
        set_status("SHORTCUT REMOVED");
        sound_trash();
    } else if (!bare_desktop(cx, cy)) {
        sound_beep();                // it would be lost behind that window
    } else {
        icons[i].cell = free_cell_near(cx - idrag_dx, cy - idrag_dy, i);
        icons_save();
        sound_tick();
    }
    return 1;
}

void gdrag_start(const Game *g, int idx, int play, int cx, int cy)
{
    gdrag_idx = idx;
    gdrag_play = play;               // the second press of a double click
    gdrag_active = 0;
    gdrag_game = *g;
    gdrag_sx = cx;
    gdrag_sy = cy;
}

// As idrag_tick(), for a game. A double click starts it when the button comes
// up without moving, so a drag never starts a game by mistake.
int gdrag_tick(int cx, int cy, int held)
{
    if (gdrag_idx < 0) return 0;
    int dx = cx - gdrag_sx, dy = cy - gdrag_sy;
    if (held) {
        if (gdrag_active) return 1;
        if (dx * dx + dy * dy <= 16) return 0;
        gdrag.bits = short_bits(gdrag_game.path);
        gdrag.name = gdrag_game.name;
        gdrag.path = gdrag_game.path;
        gdrag.pic = is_nds(gdrag_game.path) ? game_pic(gdrag_game.path) : NULL;
        gdrag_active = 1;
        return 1;
    }
    int idx = gdrag_idx, was = gdrag_active;
    gdrag_idx = -1;
    gdrag_active = 0;
    free(gdrag.pic);
    gdrag.pic = NULL;
    if (!was) {
        if (!gdrag_play) return 0;
        arcade_double(idx);
        return 1;
    }
    if (cy < MENU_H || icon_hit(ICON_TRASH, cx, cy)) sound_beep();   // games aren't thrown away from here
    else if (shortcut_add(gdrag_game.path, cx - ICON_W / 2, cy - ICON_H / 2)) set_arc_msg("IT'S ON THE DESKTOP");
    return 1;
}
