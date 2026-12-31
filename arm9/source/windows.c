// SPDX-License-Identifier: MIT
//
// Windows: the list, opening, stacking and their frames.

#include "desktop.h"

Window wins[MAX_WINS];
int nwins = 0;

Window *front_win(void) { return nwins ? &wins[nwins - 1] : NULL; }

int find_win(const char *title)
{
    for (int i = 0; i < nwins; i++)
        if (strcmp(wins[i].title, title) == 0) return i;
    return -1;
}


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

static void draw_window(const Window *wn, int active)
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

    wn->app->draw(wn);
}

// ---- the outline that grows out of an icon when a window opens, and shrinks
// back when it closes, like the old Mac's
#define ZOOM_T 9
static int zoom_from = -1000, zoom_in;       // zoom_in: opening
static int zs_x, zs_y, zb_x, zb_y, zb_w, zb_h;       // the small end, and the window that closed

static void zoom_start(const Window *wn, int opening)
{
    if (!icon_spot(wn->title, &zs_x, &zs_y)) { zs_x = wn->x + wn->w / 2; zs_y = wn->y + wn->h / 2; }
    if (opening && frame - click_at < 3) { zs_x = click_px; zs_y = click_py; }
    zoom_in = opening;
    zoom_from = frame;
    zb_x = wn->x; zb_y = wn->y; zb_w = wn->w; zb_h = wn->h;
}

// 1 while there is something to draw, and once more to take the last one away.
int zoom_running(void) { return frame - zoom_from <= ZOOM_T; }
static int zoom_hides_front(void) { return zoom_in && frame - zoom_from < ZOOM_T; }

static void draw_zoom(void)
{
    int age = frame - zoom_from;
    if (age < 0 || age >= ZOOM_T) return;
    const Window *f = front_win();
    if (zoom_in && f) { zb_x = f->x; zb_y = f->y; zb_w = f->w; zb_h = f->h; }
    for (int k = 0; k < 3; k++) {                        // three at a time, one inside the other
        int t = age - k + 1;
        if (t < 0 || t > ZOOM_T) continue;
        if (!zoom_in) t = ZOOM_T - t;
        int w = 12 + (zb_w - 12) * t / ZOOM_T, h = 8 + (zb_h - 8) * t / ZOOM_T;
        int x = zs_x - 6 + (zb_x - zs_x + 6) * t / ZOOM_T, y = zs_y - 4 + (zb_y - zs_y + 4) * t / ZOOM_T;
        frame_rect(x + 1, y + 1, w - 2, h - 2, WHITE);
        frame_rect(x, y, w, h, BLACK);
    }
}

void draw_windows(void)
{
    int hide = zoom_hides_front();
    for (int i = 0; i < nwins - hide; i++)
        if (hide || !win_hidden(i)) draw_window(&wins[i], i == nwins - 1);
    draw_zoom();
}

void close_front(void)
{
    if (!nwins) return;
    zoom_start(front_win(), 0);
    close_win(nwins - 1);
}

// A new window goes a little down and right of the others, in the first of
// these places where no other window's title bar would be covered.
static void place_window(Window *wn)
{
    static const u8 at[MAX_WINS][2] = { { 40, 30 }, { 56, 44 }, { 72, 58 }, { 8, 20 }, { 24, 72 }, { 88, 16 } };
    int best = 0, most = -1;
    for (int i = 0; i < MAX_WINS && most < 14; i++) {
        int x = at[i][0], y = at[i][1], room = 100;
        if (x + wn->w > W) x = W - wn->w;
        if (y + wn->h > H) y = H - wn->h;
        for (int k = 0; k < nwins - 1; k++) {
            int dx = abs(wins[k].x - x), dy = abs(wins[k].y - y), far = dx > dy ? dx : dy;
            if (far < room) room = far;
        }
        if (room > most) { most = room; best = i; }
    }
    wn->x = at[best][0];
    wn->y = at[best][1];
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
    const App *a = app_find(title);
    if (!a) return front_win();

    if (nwins == MAX_WINS) {                // the one at the back makes room
        char m[24];
        snprintf(m, sizeof(m), "CLOSED %s", wins[0].title);
        set_status(m);
        close_win(0);
    }
    spaces_note_app(a->title);
    tip_note_open(a->title);

    Window *wn = &wins[nwins++];
    wn->app = a;
    wn->title = a->title;
    wn->w = a->w;
    wn->h = a->h;
    if (a->x || a->y) { wn->x = a->x; wn->y = a->y; }
    else place_window(wn);
    if (a->opened) a->opened(wn);
    int sw = wn->w < W - 4 ? 2 : 0, sh = wn->h < H - MENU_H - 4 ? 2 : 0;      // the shadow shows too
    if (wn->x + wn->w + sw > W) wn->x = W - wn->w - sw;
    if (wn->y + wn->h + sh > H) wn->y = H - wn->h - sh;
    zoom_start(wn, 1);
    return wn;
}
