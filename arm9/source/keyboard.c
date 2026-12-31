// SPDX-License-Identifier: MIT
//
// The bottom screen: tabs, the keyboard and the pad.

#include "desktop.h"

#define KC_SHIFT 1

#define MAX_KEYS 64
#define KEY_W 24
#define KEY_H 26
#define KEY_PITCH_X 25
#define KEY_PITCH_Y 29
#define KEY_TOP 14
#define KEY_UNITS(n) ((n) * KEY_PITCH_X - 1)

Key keys[MAX_KEYS];
static int nkeys = 0;

// shift: 0 = off, 1 = next key only, 2 = locked (tap shift twice quickly)
static int shift_state = 0;
static int shift_tap_frame = -1000;

// The layout follows a phone keyboard: letters on the first page, 123 for
// numbers and common punctuation, #+= for the rest, with a strip of cursor
// arrows above (where a phone shows its word suggestions). Every character
// the old six-row keyboard had is still on one of the pages.
#define KC_PAGE_ABC 16
#define KC_PAGE_123 17
#define KC_PAGE_SYM 18
#define KB_BAR_Y   (TAB_H + 2)
#define KB_BAR_H   17
#define KB_ROW_Y(r) (KB_BAR_Y + KB_BAR_H + 3 + (r) * 37)
#define KB_KEY_H   33
static int kb_page = 0;              // 0 letters, 1 numbers, 2 symbols

static void add_key_h(int x, int y, int w, int h, char c, char sc, const char *label, int scl)
{
    if (nkeys >= MAX_KEYS) return;
    keys[nkeys++] = (Key){ x, y, w, h, c, sc, label, scl };
}

static void add_row(int y, int x0, const char *row, const char *srow)
{
    for (int i = 0; row[i]; i++)
        add_key_h(x0 + i * 25, y, 23, KB_KEY_H, row[i], srow ? srow[i] : row[i], NULL, 2);
}

void build_keys(void)
{
    nkeys = 0;
    // the arrow strip
    static const char arrows[4] = { KC_LEFT, KC_UP, KC_DOWN, KC_RIGHT };
    static const char *const alab[4] = { "<", "^", "V", ">" };
    for (int i = 0; i < 4; i++)
        add_key_h(W / 2 - 2 * 34 + i * 34 + 2, KB_BAR_Y, 30, KB_BAR_H, arrows[i], arrows[i], alab[i], 1);

    if (kb_page == 0) {
        add_row(KB_ROW_Y(0), 3, "qwertyuiop", "QWERTYUIOP");
        add_row(KB_ROW_Y(1), 15, "asdfghjkl", "ASDFGHJKL");
        add_key_h(3, KB_ROW_Y(2), 33, KB_KEY_H, KC_SHIFT, KC_SHIFT, "SHIFT", 1);
        add_row(KB_ROW_Y(2), 41, "zxcvbnm", "ZXCVBNM");
        add_key_h(217, KB_ROW_Y(2), 36, KB_KEY_H, '\b', '\b', "DEL", 1);
    } else {
        if (kb_page == 1) {
            add_row(KB_ROW_Y(0), 3, "1234567890", NULL);
            add_row(KB_ROW_Y(1), 3, "-/:;()$&@\"", NULL);
        } else {
            add_row(KB_ROW_Y(0), 3, "[]{}#%^*+=", NULL);
            add_row(KB_ROW_Y(1), 3, "_\\|~<>`$&@", NULL);
        }
        add_key_h(3, KB_ROW_Y(2), 33, KB_KEY_H, kb_page == 1 ? KC_PAGE_SYM : KC_PAGE_123,
                  kb_page == 1 ? KC_PAGE_SYM : KC_PAGE_123, kb_page == 1 ? "#+=" : "123", 1);
        static const char *punct = ".,?!'";
        for (int i = 0; i < 5; i++)
            add_key_h(46 + i * 33, KB_ROW_Y(2), 31, KB_KEY_H, punct[i], punct[i], NULL, 2);
        add_key_h(217, KB_ROW_Y(2), 36, KB_KEY_H, '\b', '\b', "DEL", 1);
    }
    add_key_h(3, KB_ROW_Y(3), 48, KB_KEY_H, kb_page ? KC_PAGE_ABC : KC_PAGE_123,
              kb_page ? KC_PAGE_ABC : KC_PAGE_123, kb_page ? "ABC" : "123", 1);
    add_key_h(54, KB_ROW_Y(3), 132, KB_KEY_H, ' ', ' ', "SPACE", 1);
    add_key_h(189, KB_ROW_Y(3), 64, KB_KEY_H, '\n', '\n', "ENTER", 1);
}

int key_at(int tx, int ty)
{
    for (int i = 0; i < nkeys; i++)
        if (in_rect(tx, ty, keys[i].x, keys[i].y, keys[i].w + 1, keys[i].h + 1))
            return i;
    return -1;
}

int unl_hold = 0;   // frames A and B have been held, while asking for Unlaunch
char dlg_info[5][56];
int dlg_kind = DLGK_NONE;

// Send one typed character to whatever is in front. Returns 0 when nothing
// there takes typing, so it never ends up in a note that can't be seen.
int type_char(char ch)
{
    if (dlg_kind == DLGK_RENAME) { ren_type(ch); return 1; }
    if (dlg_kind == DLGK_PASSWORD) { pw_type(ch); return 1; }
    if (dlg_kind == DLGK_SAVE && ch == '\n') { save_yes(); return 1; }
    if (dlg_kind != DLGK_NONE || confirm_open) return 0;
    Window *fw = front_win();
    if (!fw) return 0;
    if (is_notes(fw)) { note_type(ch); return 1; }
    if (is_web(fw)) { web_type(ch); return 1; }
    if (is_poppol(fw)) { pp_type(ch); return 1; }
    if (is_calc(fw)) {
        if (ch == 'c' || ch == 'C') ch = 'C';
        else if (ch == 'x' || ch == 'X') ch = '*';
        calc_key(ch);
        return 1;
    }
    return 0;
}

void press_key(const Key *k)
{
    if (k->c == KC_PAGE_ABC || k->c == KC_PAGE_123 || k->c == KC_PAGE_SYM) {
        kb_page = k->c == KC_PAGE_ABC ? 0 : k->c == KC_PAGE_123 ? 1 : 2;
        if (kb_page) shift_state = 0;
        sound_tick();
        build_keys();
        return;
    }
    if (k->c == KC_SHIFT) {
        if (shift_state == 1 && frame - shift_tap_frame < 25)
            shift_state = 2;
        else
            shift_state = shift_state ? 0 : 1;
        shift_tap_frame = frame;
        return;
    }
    sound_tick();
    char ch = shift_state ? k->sc : k->c;
    if (ch >= KC_LEFT && ch <= KC_DOWN) {           // arrows: the Notebook only
        Window *aw = front_win();
        if (dlg_kind == DLGK_NONE && aw && is_notes(aw)) note_move(ch, shift_state != 0);
        if (shift_state == 1) shift_state = 0;
        return;
    }
    if (!type_char(ch)) sound_beep();               // nothing here takes typing
    if (shift_state == 1) shift_state = 0;
}

static int key_is_fn(const Key *k)
{
    return k->c == KC_SHIFT || k->c == '\b' || k->c == '\n' || k->c == KC_PAGE_ABC ||
           k->c == KC_PAGE_123 || k->c == KC_PAGE_SYM || (k->c >= KC_LEFT && k->c <= KC_DOWN);
}

// A solid arrow for the arrow keys, centred on (x, y).
static void draw_key_arrow(int x, int y, char c, u8 ink)
{
    for (int r = 0; r < 4; r++) {
        if (c == KC_UP)    rect(x - 1 - r, y - 2 + r, 2 * r + 2, 1, ink);
        if (c == KC_DOWN)  rect(x - 1 - r, y + 1 - r, 2 * r + 2, 1, ink);
        if (c == KC_LEFT)  rect(x - 2 + r, y - 1 - r, 1, 2 * r + 2, ink);
        if (c == KC_RIGHT) rect(x + 1 - r, y - 1 - r, 1, 2 * r + 2, ink);
    }
}

static void draw_key(const Key *k, int pressed)
{
    int on = pressed || (k->c == KC_SHIFT && shift_state);
    u8 f = on ? BLACK : key_fill(k->label);
    if (!on && f == WHITE && key_is_fn(k) && colour_ui()) f = SILVER;
    rect(k->x, k->y, k->w, k->h, BLACK);
    rect(k->x + 1, k->y + 1, k->w - 2, k->h - 2, f);
    // round the corners, like a phone's keys
    u8 bg = WHITE;
    px(k->x, k->y, bg); px(k->x + k->w - 1, k->y, bg);
    px(k->x, k->y + k->h - 1, bg); px(k->x + k->w - 1, k->y + k->h - 1, bg);
    px(k->x + 1, k->y + 1, BLACK); px(k->x + k->w - 2, k->y + 1, BLACK);
    px(k->x + 1, k->y + k->h - 2, BLACK); px(k->x + k->w - 2, k->y + k->h - 2, BLACK);

    if (k->c >= KC_LEFT && k->c <= KC_DOWN) {
        draw_key_arrow(k->x + k->w / 2, k->y + k->h / 2, k->c, on ? WHITE : BLACK);
        return;
    }
    char b[2] = { shift_state ? k->sc : k->c, 0 };
    const char *label = k->label ? k->label : b;
    if (k->c == KC_SHIFT && shift_state == 2) label = "CAPS";
    int tw = text_w_s(label, k->scale);
    int th = 5 * k->scale;
    text_s(k->x + (k->w - tw) / 2, k->y + (k->h - th) / 2, label,
           on ? WHITE : key_ink(f), k->scale);
}

// While a character key is held, show it big above the finger.
static void draw_key_bubble(const Key *k)
{
    if (k->label || key_is_fn(k)) return;
    char b[2] = { shift_state ? k->sc : k->c, 0 };
    int bw = 30, bh = 30;
    int bx = k->x + k->w / 2 - bw / 2, by = k->y - bh + 4;
    if (bx < 1) bx = 1;
    if (bx + bw > W - 1) bx = W - 1 - bw;
    if (by < TAB_H) by = TAB_H;
    rect(bx, by, bw, bh, BLACK);
    rect(bx + 1, by + 1, bw - 2, bh - 2, WHITE);
    text_s(bx + (bw - text_w_s(b, 3)) / 2, by + (bh - 15) / 2, b, BLACK, 3);
}

static void draw_tabs(int mode)
{
    static const char *const names[NTABS] = { "KEYS", "PAD", "SPACES", "POPPOL" };
    rect(0, 0, W, TAB_H - 1, WHITE);
    rect(0, TAB_H - 1, W, 1, BLACK);
    for (int t = 0; t < NTABS; t++) {
        int x0 = t * W / NTABS, x1 = (t + 1) * W / NTABS;
        int on = (mode == t);
        rect(x0, 0, x1 - x0, TAB_H - 1, on ? (colour_ui() ? HI : BLACK) : WHITE);
        if (t) rect(x0, 0, 1, TAB_H, BLACK);
        text((x0 + x1) / 2 - text_w(names[t]) / 2, 3, names[t], on ? WHITE : BLACK);
    }
}

void render_bottom(int mode, int cx, int cy, int pressed)
{
    dst = back_bot;
    rect(0, 0, W, H, WHITE);

    if (paint_on_pad(mode)) {
        render_paint_pad();
        draw_tabs(mode);
        return;
    }

    if (mode == MODE_POP) {
        render_pop_tab();
    } else if (mode == MODE_SPACES) {
        render_spaces_tab();
    } else if (mode == MODE_KEYS) {
        rect(0, KB_BAR_Y + KB_BAR_H + 1, W, 1, BLACK);   // under the arrow strip
        for (int i = 0; i < nkeys; i++)
            draw_key(&keys[i], i == pressed);
        if (pressed >= 0 && pressed < nkeys) draw_key_bubble(&keys[pressed]);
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
