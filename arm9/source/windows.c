// SPDX-License-Identifier: MIT
//
// Windows: the list, opening, stacking and their frames.

#include "desktop.h"

#define MAX_WINS 3

Window wins[MAX_WINS];
int nwins = 0;

Window *front_win(void) { return nwins ? &wins[nwins - 1] : NULL; }

int find_win(const char *title)
{
    for (int i = 0; i < nwins; i++)
        if (strcmp(wins[i].title, title) == 0) return i;
    return -1;
}

int is_finder(const Window *wn) { return strcmp(wn->title, "DRIVES") == 0; }
int is_notes(const Window *wn)  { return strcmp(wn->title, "NOTEBOOK") == 0; }
int is_arcade(const Window *wn) { return strcmp(wn->title, "ARCADE") == 0; }
int is_listen(const Window *wn) { return strcmp(wn->title, "LISTEN") == 0; }
int is_time(const Window *wn)   { return strcmp(wn->title, "TIME") == 0; }
int is_poppol(const Window *wn) { return strcmp(wn->title, "POPPOL") == 0; }
int is_web(const Window *wn)    { return strcmp(wn->title, "WEB") == 0; }
int is_camera(const Window *wn) { return strcmp(wn->title, "CAMERA") == 0; }

void bring_to_front(int i)
{
    Window t = wins[i];
    for (; i < nwins - 1; i++) wins[i] = wins[i + 1];
    wins[nwins - 1] = t;
}

void send_to_back(int i)
{
    Window t = wins[i];
    for (; i > 0; i--) wins[i] = wins[i - 1];
    wins[0] = t;
}

void close_win(int i)
{
    for (; i < nwins - 1; i++) wins[i] = wins[i + 1];
    nwins--;
}

// Topmost window under (x, y), or -1.
int win_at(int x, int y)
{
    for (int i = nwins - 1; i >= 0; i--)
        if (in_rect(x, y, wins[i].x, wins[i].y, wins[i].w, wins[i].h))
            return i;
    return -1;
}

void draw_arrow_box(int bx, int by, int up)
{
    rect(bx, by, 10, 10, BLACK);
    rect(bx + 1, by + 1, 8, 8, WHITE);
    for (int r = 0; r < 4; r++) {
        int row = up ? (by + 3 + r) : (by + 6 - r);
        rect(bx + 4 - r, row, 2 * r + 2, 1, BLACK);
    }
}

void draw_button(int x, int y, int w, const char *label)
{
    u8 f = key_fill(label);
    rect(x, y, w, NB_H, BLACK);
    rect(x + 1, y + 1, w - 2, NB_H - 2, f);
    px(x, y, WHITE);                       // soft corners
    px(x + w - 1, y, WHITE);
    px(x, y + NB_H - 1, WHITE);
    px(x + w - 1, y + NB_H - 1, WHITE);
    text(x + (w - text_w(label)) / 2, y + 2, label, key_ink(f));
}

const char *file_name_of(const char *path)
{
    const char *s = strrchr(path, '/');
    return s ? s + 1 : path;
}

int is_settings(const Window *wn) { return strcmp(wn->title, "SETTINGS") == 0; }
int is_utilities(const Window *wn) { return strcmp(wn->title, "UTILITIES") == 0; }
int is_calc(const Window *wn)      { return strcmp(wn->title, "CALCULATOR") == 0; }
int is_paint(const Window *wn)     { return strcmp(wn->title, "PAINT") == 0; }

static int is_about(const Window *wn)    { return strcmp(wn->title, "ABOUT") == 0; }

int is_memos(const Window *wn)    { return strcmp(wn->title, "VOICE MEMOS") == 0; }
int is_xfer(const Window *wn)     { return strcmp(wn->title, "FILE TRANSFER") == 0; }

// Is this window, shadow and all, behind another one?
int win_hidden(int i)
{
    const Window *a = &wins[i];
    int r = a->x + a->w + 2, b = a->y + a->h + 2;
    if (r > W) r = W;
    if (b > H) b = H;
    for (int k = i + 1; k < nwins; k++) {
        const Window *f = &wins[k];
        if (f->x <= a->x && f->y <= a->y && f->x + f->w >= r && f->y + f->h >= b) return 1;
    }
    return 0;
}

void draw_window(const Window *wn, int active)
{
    int x = wn->x, y = wn->y, w = wn->w, h = wn->h;

    rect(x + 2, y + 2, w, h, BLACK);
    rect(x, y, w, h, WHITE);
    frame_rect(x, y, w, h, BLACK);
    rect(x, y + TITLE_H - 1, w, 1, BLACK);

    // only the front window gets stripes and live buttons, like the Mac
    if (active) {
        for (int s = 2; s <= 8; s += 2)
            rect(x + 1, y + s, w - 2, 1, BLACK);
        if (!btn_lights) {
            rect(x + 5, y + 1, 9, 9, WHITE);
            rect(x + 6, y + 2, 7, 7, BLACK);
            rect(x + 7, y + 3, 5, 5, colour_ui() ? CORAL : WHITE);
        }
    }

    int tw = text_w(wn->title);
    int tx = x + (w - tw) / 2;
    if (btn_lights && tx < x + 36) tx = x + 36;
    rect(tx - 3, y + 1, tw + 6, 9, WHITE);
    text(tx, y + 3, wn->title, BLACK);

    if (btn_lights) {
        // close, send back, centre. A back window shows empty rings.
        static const u8 lit[3] = { CORAL, GOLD, MINT };
        rect(x + 3, y + 1, 30, 9, WHITE);
        for (int b = 0; b < 3; b++) {
            int lx = x + 5 + b * 9, ly = y + 2;
            u8 fill = !active ? WHITE : colour_ui() ? lit[b] : (b == 0 ? BLACK : WHITE);
            rect(lx + 2, ly, 3, 7, BLACK);
            rect(lx, ly + 2, 7, 3, BLACK);
            rect(lx + 1, ly + 1, 5, 5, BLACK);
            rect(lx + 2, ly + 1, 3, 5, fill);
            rect(lx + 1, ly + 2, 5, 3, fill);
        }
    }

    if (is_notes(wn))
        draw_notes_body(wn);
    else if (is_finder(wn))
        draw_finder_body(wn);
    else if (is_arcade(wn))
        draw_arcade_body(wn);
    else if (is_listen(wn))
        draw_listen_body(wn);
    else if (is_time(wn))
        draw_time_body(wn);
    else if (is_web(wn))
        draw_web_body(wn);
    else if (is_poppol(wn))
        draw_poppol_body(wn);
    else if (is_settings(wn))
        draw_settings_body(wn);
    else if (is_about(wn))
        draw_about_body(wn);
    else if (is_utilities(wn))
        draw_utilities_body(wn);
    else if (is_calc(wn))
        draw_calculator_body(wn);
    else if (is_paint(wn))
        draw_paint_body(wn);
    else if (strcmp(wn->title, "TRASH") == 0)
        draw_trash_body(wn);
    else if (is_camera(wn))
        draw_camera_body(wn);
    else if (is_memos(wn))
        draw_memos_body(wn);
    else if (is_xfer(wn))
        draw_xfer_body(wn);
    else
        text(x + 8, y + TITLE_H + 8, "COMING SOON", BLACK);
}

// Open (or bring forward) the window with this title. When MAX_WINS are
// already open, the back one closes to make room.
Window *open_window(const char *title)
{
    int i = find_win(title);
    if (i >= 0) {
        bring_to_front(i);
        return front_win();
    }

    if (nwins == MAX_WINS) close_win(0);
    spaces_note_app(title);
    tip_note_open(title);

    // place a new window offset from the one already open
    Window *wn = &wins[nwins++];
    wn->title = title;
    wn->x = 40 + 16 * (nwins - 1);
    wn->y = 30 + 14 * (nwins - 1);
    if (is_arcade(wn) && arc_view) {
        wn->x = 0;
        wn->y = MENU_H;
        wn->w = W;
        wn->h = H - MENU_H;
    } else if (is_arcade(wn)) {
        wn->w = 190;
        wn->h = 140;
    } else if (is_web(wn)) {
        wn->w = W;
        wn->h = H - MENU_H;
    } else if (is_time(wn)) {
        wn->w = 200;
        wn->h = 112;
    } else if (is_poppol(wn)) {
        wn->x = 24;
        wn->y = MENU_H + 6;
        wn->w = 208;
        wn->h = 150;
    } else if (is_listen(wn)) {
        wn->w = 200;
        wn->h = 140;
        if (sd_ok) listen_scan();     // pick up songs copied since last time
    } else if (is_settings(wn)) {
        wn->w = 216;
        wn->h = 112;
        ed_touched = 0;
        battery_frame = -1000;
    } else if (is_about(wn)) {
        wn->w = 160;
        wn->h = 134;
    } else if (is_utilities(wn)) {
        wn->w = 244;
        wn->h = 60;
    } else if (is_calc(wn)) {
        wn->w = 100;
        wn->h = 112;
    } else if (is_xfer(wn)) {
        wn->w = 210;
        wn->h = 118;
    } else if (is_memos(wn)) {
        wn->w = 180;
        wn->h = 126;
        memo_scanned = 0;
    } else if (is_paint(wn)) {
        wn->w = 210;
        wn->h = 140;
    } else if (is_finder(wn)) {
        wn->w = 170;
        wn->h = 120;
        if (sd_ok) load_dir();
    } else if (is_notes(wn)) {
        wn->w = 150;
        wn->h = 100;
    } else if (strcmp(title, "TRASH") == 0) {
        wn->w = 150;
        wn->h = 92;
        trash_scan();
    } else if (is_camera(wn)) {
        wn->w = 140;
        wn->h = 58;
        cam_view = 0;
        cam_pending = 1;           // opening it goes straight to the camera
    } else {
        wn->w = 130;
        wn->h = 90;
    }
    if (wn->x + wn->w > W) wn->x = W - wn->w;
    if (wn->y + wn->h > H) wn->y = H - wn->h;
    return wn;
}
