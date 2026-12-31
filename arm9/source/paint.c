// SPDX-License-Identifier: MIT
//
// Paint.

#include "desktop.h"

#define PT_CX 5
#define PT_CY (TITLE_H + 2)
u8 *paint_buf = NULL;       // PAINT_W * PAINT_H, 1 = black
static int paint_tool = 0;         // 0 pen, 1 eraser, 2 fill
static int paint_color = BLACK;    // BLACK, RED or BLUE
static int paint_size = 1;         // 1 or 3 pixels
static int paint_pen = 0;          // the press that is down began on the canvas
static int paint_down = 0;         // a stroke is in progress
static int paint_lx, paint_ly;     // last stroke point (canvas coords)
static char paint_msg[24] = "";
char paint_file[PATH_LEN] = "";   // the drawing that's open, "" = a new one
static int paint_msg_until = 0;
static u32 paint_saved_sum = 0;   // the drawing as it was last opened or saved

void paint_is_saved(void) { paint_saved_sum = paint_buf ? sum_of(paint_buf, PAINT_W * PAINT_H) : 0; }

// Is there a drawing that isn't on the card?
int paint_changed(void)
{
    if (!paint_buf) return 0;
    if (paint_file[0]) return sum_of(paint_buf, PAINT_W * PAINT_H) != paint_saved_sum;
    for (int i = 0; i < PAINT_W * PAINT_H; i++)
        if (paint_buf[i] != WHITE) return 1;
    return 0;
}

static void paint_new_now(void) { paint_action(PB_CLEAR); open_window("PAINT"); }
void paint_ask_new(void) { before_losing(LOSE_DRAWING, paint_new_now); }

int paint_ensure(void)
{
    if (!paint_buf) paint_buf = calloc(PAINT_W, PAINT_H);
    return paint_buf != NULL;
}

static void paint_dot(int px_, int py_)
{
    int r = paint_size / 2;
    for (int dy = -r; dy <= r; dy++)
        for (int dx = -r; dx <= r; dx++) {
            int x = px_ + dx, y = py_ + dy;
            if (x >= 0 && y >= 0 && x < PAINT_W && y < PAINT_H)
                paint_buf[y * PAINT_W + x] = (paint_tool == 1) ? WHITE : (u8)paint_color;
        }
}

static void paint_line(int x0, int y0, int x1, int y1)
{
    int dx = abs(x1 - x0), dy = -abs(y1 - y0);
    int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx + dy;
    for (;;) {
        paint_dot(x0, y0);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

// UNDO: copies of the canvas from before each stroke, fill or clear
#define PAINT_UNDO_DSI 8
static u8 *paint_hist[PAINT_UNDO_DSI];
int paint_hist_n = 0;

static void paint_remember(void)
{
    int max = isDSiMode() ? PAINT_UNDO_DSI : 2;
    if (!paint_ensure()) return;
    if (paint_hist_n == max) {                       // drop the oldest
        u8 *old = paint_hist[0];
        memmove(paint_hist, paint_hist + 1, (max - 1) * sizeof(u8 *));
        paint_hist[max - 1] = old;
        paint_hist_n--;
    }
    if (!paint_hist[paint_hist_n]) paint_hist[paint_hist_n] = malloc(PAINT_W * PAINT_H);
    if (!paint_hist[paint_hist_n]) return;
    memcpy(paint_hist[paint_hist_n++], paint_buf, PAINT_W * PAINT_H);
}

void paint_undo(void)
{
    if (!paint_hist_n || !paint_ensure()) { set_paint_msg("NOTHING TO UNDO"); sound_beep(); return; }
    memcpy(paint_buf, paint_hist[--paint_hist_n], PAINT_W * PAINT_H);
}

// Fill the area of one colour around (x, y) with the pen colour.
static void paint_fill(int x0, int y0)
{
    u8 from = paint_buf[y0 * PAINT_W + x0], to = (u8)paint_color;
    if (from == to) return;
    static u16 stack[4096][2];
    int sp = 0;
    stack[sp][0] = (u16)x0; stack[sp][1] = (u16)y0; sp++;
    while (sp) {
        sp--;
        int x = stack[sp][0], y = stack[sp][1];
        while (x > 0 && paint_buf[y * PAINT_W + x - 1] == from) x--;
        int up = 0, dn = 0;
        for (; x < PAINT_W && paint_buf[y * PAINT_W + x] == from; x++) {
            paint_buf[y * PAINT_W + x] = to;
            if (y > 0) {
                int f = paint_buf[(y - 1) * PAINT_W + x] == from;
                if (f && !up && sp < 4096) { stack[sp][0] = (u16)x; stack[sp][1] = (u16)(y - 1); sp++; }
                up = f;
            }
            if (y < PAINT_H - 1) {
                int f = paint_buf[(y + 1) * PAINT_W + x] == from;
                if (f && !dn && sp < 4096) { stack[sp][0] = (u16)x; stack[sp][1] = (u16)(y + 1); sp++; }
                dn = f;
            }
        }
    }
}

// Called every frame while Paint is the front window.
static void paint_track_xy(int px_, int py_, int drawing)
{
    if (!paint_ensure()) return;
    int inside = px_ >= 0 && py_ >= 0 && px_ < PAINT_W && py_ < PAINT_H;
    if (drawing && inside && paint_tool == 2) {          // fill: once per press
        if (!paint_down) { paint_remember(); paint_fill(px_, py_); }
        paint_down = 1;
        return;
    }
    if (drawing && inside) {
        if (paint_down) paint_line(paint_lx, paint_ly, px_, py_);
        else { paint_remember(); paint_dot(px_, py_); }
        paint_down = 1;
        paint_lx = px_;
        paint_ly = py_;
    } else {
        paint_down = 0;
    }
}

void paint_track(const Window *wn, int cx, int cy, int drawing)
{
    paint_track_xy(cx - (wn->x + PT_CX), cy - (wn->y + PT_CY), drawing);
}

static int paint_on_canvas(const Window *wn, int cx, int cy)
{
    return in_rect(cx, cy, wn->x + PT_CX, wn->y + PT_CY, PAINT_W, PAINT_H);
}

void set_paint_msg(const char *s)
{
    clip_copy(paint_msg, sizeof(paint_msg), s, (int)sizeof(paint_msg) - 1);
    paint_msg_until = frame + 150;
    set_status(s);                       // also in the menu bar
}

void put16(FILE *f, unsigned v) { fputc(v & 255, f); fputc(v >> 8, f); }
void put32(FILE *f, u32 v)      { put16(f, v & 0xFFFF); put16(f, v >> 16); }

// Returns 1 when the drawing is safely on the card.
int paint_save(void)
{
    if (!sd_ok || !paint_ensure()) { set_paint_msg("NO SD CARD"); sound_beep(); return 0; }
    if (paint_file[0] && copy_uses(paint_file)) { set_paint_msg("STILL BEING COPIED"); sound_beep(); return 0; }
    char dir[64], path[PATH_LEN];
    int n = 0;
    if (paint_file[0]) {                      // save over the drawing that was opened
        snprintf(path, sizeof(path), "%s", paint_file);
    } else {
        find_card_root();
        snprintf(dir, sizeof(dir), "%sPictures", card_root);
        mkdir(dir, 0777);
        for (n = 1; n < 1000; n++) {
            snprintf(path, sizeof(path), "%s/DRAW%d.BMP", dir, n);
            if (!file_exists(path)) break;
        }
        if (n >= 1000) { set_paint_msg("999 DRAWINGS: TIDY PICTURES"); sound_beep(); return 0; }
    }
    // a safe save: DRAWn.BMP.new first, then swapped in, so a power cut
    // or a full card never leaves half a drawing over the old one
    FILE *f = safe_open_w(path);
    if (!f) { set_paint_msg("SAVE FAILED"); sound_beep(); return 0; }
    u32 row = (PAINT_W + 3) & ~3u;            // 8 bits per pixel, rows padded to 4
    u32 data = row * PAINT_H, off = 14 + 40 + 64;
    fputc('B', f); fputc('M', f);
    put32(f, off + data); put32(f, 0); put32(f, off);
    put32(f, 40); put32(f, PAINT_W); put32(f, PAINT_H);
    put16(f, 1); put16(f, 8); put32(f, 0); put32(f, data);
    put32(f, 2835); put32(f, 2835); put32(f, 16); put32(f, 16);
    put32(f, 0x00FFFFFF);                     // 0 white (each entry is 0x00RRGGBB)
    put32(f, 0x00000000);                     // 1 black
    put32(f, 0x00FF0000);                     // 2 red
    put32(f, 0x000031FF);                     // 3 blue
    for (int k = 4; k < 13; k++) put32(f, 0x00FFFFFF);   // not used
    put32(f, 0x0000A040);                     // 13 green
    put32(f, 0x00FFD800);                     // 14 yellow
    put32(f, 0x008030C0);                     // 15 purple
    u8 line[(PAINT_W + 3) & ~3];
    for (int y = PAINT_H - 1; y >= 0; y--) {  // BMP rows go bottom to top
        memset(line, 0, sizeof(line));
        memcpy(line, paint_buf + y * PAINT_W, PAINT_W);
        fwrite(line, 1, row, f);
    }
    int ok = safe_commit(f, path);
    if (!ok) sound_beep();
    char msg[24];
    if (!ok) snprintf(msg, sizeof(msg), "SAVE FAILED");
    else if (n) snprintf(msg, sizeof(msg), "SAVED DRAW%d", n);
    else snprintf(msg, sizeof(msg), "SAVED");
    if (ok && !paint_file[0]) snprintf(paint_file, sizeof(paint_file), "%s", path);   // SAVE again updates it
    if (ok) { paint_is_saved(); sound_done(); }
    set_paint_msg(msg);
    return ok;
}

// toolbar under the canvas
#define PB_Y_FROM_BOTTOM 12
// Toolbar under the canvas: six colour swatches (choosing one also picks
// the pen), then ERASE, FILL, THIN/THICK, UNDO, CLEAR and SAVE. The same
// actions are used by the big buttons on the bottom screen.
#define PB_N 12

#define PB_LAST_COLOUR PB_PURPLE
static const u8 pb_w[PB_N] = { 8, 8, 8, 8, 8, 8, 24, 18, 24, 18, 24, 20 };
static const u8 pb_color[6] = { BLACK, RED, BLUE, PGREEN, PYELLOW, PPURPLE };

static int pb_x(int i)
{
    int x = 5;
    for (int k = 0; k < i; k++) x += pb_w[k] + 2;
    return x;
}

static const char *pb_label(int i)
{
    switch (i) {
        case PB_ERASE: return "ERASE";
        case PB_FILL:  return "FILL";
        case PB_UNDO:  return "UNDO";
        case PB_SIZE:  return (paint_size == 1) ? "THIN" : "THICK";
        case PB_CLEAR: return "CLEAR";
        case PB_SAVE:  return "SAVE";
    }
    return "";
}

static int pb_selected(int i)
{
    if (i <= PB_LAST_COLOUR) return paint_tool != 1 && paint_color == pb_color[i];
    return (i == PB_ERASE && paint_tool == 1) || (i == PB_FILL && paint_tool == 2);
}

void paint_action(int i)
{
    switch (i) {
        case PB_BLACK: case PB_RED: case PB_BLUE: case PB_GREEN: case PB_YELLOW: case PB_PURPLE:
            if (paint_tool == 1) paint_tool = 0;          // fill stays fill, in the new colour
            paint_color = pb_color[i];
            break;
        case PB_ERASE: paint_tool = 1; break;
        case PB_FILL:  paint_tool = paint_tool == 2 ? 0 : 2; break;
        case PB_UNDO:  paint_undo(); break;
        case PB_SIZE:  paint_size = (paint_size == 1) ? 3 : 1; break;
        case PB_CLEAR:                        // a fresh drawing: SAVE makes a new file
            paint_remember();
            if (paint_ensure()) memset(paint_buf, 0, PAINT_W * PAINT_H);
            paint_file[0] = 0;
            sound_trash();
            break;
        case PB_SAVE:  paint_save(); break;
    }
}

// A button: swatches are a filled colour box, the rest are labelled buttons.
static void draw_pb(int i, int x, int y, int w, int h)
{
    if (i <= PB_LAST_COLOUR) {
        rect(x, y, w, h, BLACK);
        rect(x + 1, y + 1, w - 2, h - 2, pb_color[i]);
    } else {
        const char *l = pb_label(i);
        u8 f = key_fill(l);
        rect(x, y, w, h, BLACK);
        rect(x + 1, y + 1, w - 2, h - 2, f);
        text(x + (w - text_w(l)) / 2, y + (h - 5) / 2, l, key_ink(f));
    }
    if (pb_selected(i)) frame_rect(x - 2, y - 2, w + 4, h + 4, BLACK);
}

static void draw_canvas(int ox, int oy)
{
    frame_rect(ox - 1, oy - 1, PAINT_W + 2, PAINT_H + 2, BLACK);
    int w = ox + PAINT_W > W ? W - ox : PAINT_W;       // the part that is on the screen
    if (ox < 0 || w <= 0) return;
    for (int y = 0; y < PAINT_H; y++) {
        const u8 *row = paint_buf + y * PAINT_W;
        u8 *out = dst + (oy + y) * W + ox;
        if (oy + y < 0 || oy + y >= H) continue;
        memcpy(out, row, (size_t)w);   // canvas pixels are palette indexes
    }
}

void draw_paint_body(const Window *wn)
{
    if (!paint_ensure()) return;
    draw_canvas(wn->x + PT_CX, wn->y + PT_CY);
    int by = wn->y + wn->h - PB_Y_FROM_BOTTOM;
    for (int i = 0; i < PB_N; i++)
        draw_pb(i, wn->x + pb_x(i), by, pb_w[i], NB_H);
}

void click_paint(Window *wn, int cx, int cy)
{
    int by = wn->y + wn->h - PB_Y_FROM_BOTTOM;
    for (int i = 0; i < PB_N; i++)
        if (in_rect(cx, cy, wn->x + pb_x(i), by, pb_w[i], NB_H)) {
            paint_action(i);
            return;
        }
    if (!click_raised && paint_on_canvas(wn, cx, cy)) paint_pen = 1;
}

// ---- Paint on the bottom screen
// In PAD mode, while Paint is the front window, the bottom screen shows the
// canvas at full size with big buttons, and the stylus draws straight on it.
#define PP_CX ((W - PAINT_W) / 2)
#define PP_CY (TAB_H + 5)
#define PP_BY (PP_CY + PAINT_H + 8)     // first button row
#define PP_BH 20

int paint_on_pad(int mode)
{
    Window *fw = front_win();
    return mode == MODE_PAD && fw && is_paint(fw) && !confirm_open && !dlg_kind;
}

// big buttons: x, y, w for each action
static void pp_button_rect(int i, int *x, int *y, int *w)
{
    //                              colours                  ERASE FILL SIZE UNDO CLEAR SAVE
    static const u8 bx[PB_N] = { 8, 32, 56, 80, 104, 128, 154, 204, 8, 68, 128, 188 };
    static const u8 bw[PB_N] = { 20, 20, 20, 20, 20, 20, 46, 44, 56, 56, 56, 60 };
    *x = bx[i];
    *w = bw[i];
    *y = i >= PB_SIZE ? PP_BY + PP_BH + 4 : PP_BY;
}

void render_paint_pad(void)
{
    if (!paint_ensure()) return;
    draw_canvas(PP_CX, PP_CY);
    for (int i = 0; i < PB_N; i++) {
        int x, y, w;
        pp_button_rect(i, &x, &y, &w);
        draw_pb(i, x, y, w, PP_BH);
    }
    (void)paint_msg_until;
}

// Stylus on the bottom screen while the Paint pad is showing.
void paint_pad_touch(int tx, int ty, int first)
{
    if (first)
        for (int i = 0; i < PB_N; i++) {
            int x, y, w;
            pp_button_rect(i, &x, &y, &w);
            if (in_rect(tx, ty, x, y, w, PP_BH)) {
                paint_action(i);
                sound_tick();
                return;
            }
        }
    paint_track_xy(tx - PP_CX, ty - PP_CY, 1);
}

// ---- the app
static void menu_open_drawing(void) { open_folder("Pictures", "DOUBLE-CLICK A DRAWING"); }
static void menu_save(void)         { paint_save(); }
static void menu_save_new(void)     { paint_file[0] = 0; paint_save(); }
static void menu_clear(void)        { paint_action(PB_CLEAR); }

// Hold L and move to draw. Only a press that begins on the canvas is a
// stroke, not the one that opened Paint or closed a box over it.
static int paint_front(Window *wn, const Pointing *p)
{
    if (!p->down) paint_pen = 0;
    int pen = p->over && paint_pen;
    paint_track(wn, p->x, p->y, pen);
    return pen && p->moved;
}

const App app_paint = {
    .title = "PAINT", .icon = icon_paint, .w = 210, .h = 140, .space = 8,
    .file = { { "NEW DRAWING", paint_ask_new }, { "OPEN DRAWING...", menu_open_drawing },
              { "SAVE DRAWING", menu_save }, { "SAVE AS NEW", menu_save_new }, { "CLOSE WINDOW", close_front } },
    .edit = { { "UNDO", paint_undo }, { "CLEAR DRAWING", menu_clear } },
    .draw = draw_paint_body, .click = click_paint, .front = paint_front,
};
