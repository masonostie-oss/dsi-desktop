// DSi desktop - step 3: bottom-screen keyboard + pad toggle, typing in Notes.
// Both screens are 256x192 8-bit bitmaps with 2 colors, drawn via back buffers.

#include <nds.h>
#include <string.h>
#include "icons.h"

#define W 256
#define H 192
#define MENU_H 11
#define TAB_H 11

#define WHITE 0
#define BLACK 1

static u8 back_top[W * H];
static u8 back_bot[W * H];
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

static int in_rect(int x, int y, int rx, int ry, int rw, int rh)
{
    return x >= rx && x < rx + rw && y >= ry && y < ry + rh;
}

// ---------------------------------------------------------------- font
// 3x5 font. Each row is 3 bits, bit 2 = left pixel.
// Order: A-Z, 0-9, '.', '-'
static const u8 font[38][5] = {
    {2,5,7,5,5}, {6,5,6,5,6}, {3,4,4,4,3}, {6,5,5,5,6}, {7,4,6,4,7}, // A-E
    {7,4,6,4,4}, {3,4,5,5,3}, {5,5,7,5,5}, {7,2,2,2,7}, {1,1,1,5,2}, // F-J
    {5,5,6,5,5}, {4,4,4,4,7}, {5,7,7,5,5}, {6,5,5,5,5}, {2,5,5,5,2}, // K-O
    {6,5,6,4,4}, {2,5,5,7,3}, {6,5,6,5,5}, {3,4,2,1,6}, {7,2,2,2,2}, // P-T
    {5,5,5,5,7}, {5,5,5,5,2}, {5,5,7,7,5}, {5,5,2,5,5}, {5,5,2,2,2}, // U-Y
    {7,1,2,4,7},                                                      // Z
    {7,5,5,5,7}, {2,6,2,2,7}, {6,1,2,4,7}, {6,1,2,1,6}, {5,5,7,1,1}, // 0-4
    {7,4,6,1,6}, {3,4,7,5,7}, {7,1,2,2,2}, {7,5,7,5,7}, {7,5,7,1,6}, // 5-9
    {0,0,0,0,2}, {0,0,7,0,0},                                         // . -
};

static int text_w_s(const char *s, int sc)
{
    int n = (int)strlen(s);
    return n ? n * 4 * sc - sc : 0;
}

static void text_s(int x, int y, const char *s, u8 c, int sc)
{
    for (; *s; s++, x += 4 * sc) {
        char ch = *s;
        int g = -1;
        if (ch >= 'a' && ch <= 'z') ch -= 32;
        if (ch >= 'A' && ch <= 'Z')      g = ch - 'A';
        else if (ch >= '0' && ch <= '9') g = 26 + (ch - '0');
        else if (ch == '.')              g = 36;
        else if (ch == '-')              g = 37;
        if (g < 0) continue;

        for (int j = 0; j < 5; j++)
            for (int i = 0; i < 3; i++)
                if ((font[g][j] >> (2 - i)) & 1)
                    rect(x + i * sc, y + j * sc, sc, sc, c);
    }
}

static int  text_w(const char *s)                   { return text_w_s(s, 1); }
static void text(int x, int y, const char *s, u8 c) { text_s(x, y, s, c, 1); }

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

static const Icon icons[] = {
    { icon_hdd,    "SD CARD", W - ICON_W - 10, MENU_H + 8 },
    { icon_trash,  "TRASH",   W - ICON_W - 10, H - ICON_H - 14 },
    { icon_notes,  "NOTES",   12, MENU_H + 8 },
    { icon_camera, "CAMERA",  12, MENU_H + 36 },
    { icon_paint,  "PAINT",   12, MENU_H + 64 },
    { icon_sound,  "SOUND",   12, MENU_H + 92 },
};
#define NUM_ICONS ((int)(sizeof(icons) / sizeof(icons[0])))

static void draw_icon_with_label(const Icon *ic, int selected)
{
    blit_icon(ic->bits, ic->x, ic->y, selected);

    int w = text_w(ic->name);
    int lx = ic->x + ICON_W / 2 - w / 2;
    int ly = ic->y + ICON_H + 3;
    rect(lx - 1, ly - 1, w + 2, 7, selected ? BLACK : WHITE);
    text(lx, ly, ic->name, selected ? WHITE : BLACK);
}

// ---------------------------------------------------------------- notes text
#define NOTE_MAX 255
static char note[NOTE_MAX + 1];
static int note_len = 0;

static void note_type(char c)
{
    if (c == '\b') {
        if (note_len > 0) note[--note_len] = 0;
    } else if (note_len < NOTE_MAX) {
        note[note_len++] = c;
        note[note_len] = 0;
    }
}

// ---------------------------------------------------------------- window
typedef struct {
    int open;
    int x, y, w, h;
    const char *title;
} Window;

#define TITLE_H 11

static Window win = { 0, 60, 40, 130, 90, "" };
static int frame = 0;

static void draw_notes_body(const Window *wn)
{
    int cols = (wn->w - 16) / 4;
    int rows = (wn->h - TITLE_H - 12) / 7;
    int bx = wn->x + 8;
    int by = wn->y + TITLE_H + 6;

    int col = 0, row = 0;
    for (int i = 0; i <= note_len; i++) {
        if (i == note_len) {
            // blinking caret
            if ((frame >> 4) & 1)
                rect(bx + col * 4, by + row * 7 + 5, 3, 1, BLACK);
            break;
        }
        char c = note[i];
        if (c == '\n') { col = 0; row++; continue; }
        if (col >= cols) { col = 0; row++; }
        if (row >= rows) break;
        char s[2] = { c, 0 };
        text(bx + col * 4, by + row * 7, s, BLACK);
        col++;
    }
}

static void draw_window(const Window *wn)
{
    if (!wn->open) return;
    int x = wn->x, y = wn->y, w = wn->w, h = wn->h;

    // shadow, body, 1px border
    rect(x + 2, y + 2, w, h, BLACK);
    rect(x, y, w, h, WHITE);
    rect(x, y, w, 1, BLACK);
    rect(x, y + h - 1, w, 1, BLACK);
    rect(x, y, 1, h, BLACK);
    rect(x + w - 1, y, 1, h, BLACK);

    // title bar: stripes + line underneath
    for (int s = 2; s <= 8; s += 2)
        rect(x + 1, y + s, w - 2, 1, BLACK);
    rect(x, y + TITLE_H - 1, w, 1, BLACK);

    // close box (7x7, hollow) with a white gap around it
    rect(x + 5, y + 1, 9, 9, WHITE);
    rect(x + 6, y + 2, 7, 7, BLACK);
    rect(x + 7, y + 3, 5, 5, WHITE);

    // centered title on a white patch
    int tw = text_w(wn->title);
    int tx = x + (w - tw) / 2;
    rect(tx - 3, y + 1, tw + 6, 9, WHITE);
    text(tx, y + 3, wn->title, BLACK);

    // body
    if (strcmp(wn->title, "NOTES") == 0)
        draw_notes_body(wn);
    else
        text(x + 8, y + TITLE_H + 8, "COMING SOON", BLACK);
}

// ---------------------------------------------------------------- cursor
static const u8 cursor_mask[11] = {
    0x80, 0xC0, 0xE0, 0xF0, 0xF8, 0xFC, 0xFE, 0xF0, 0xD0, 0x88, 0x08
};

static void draw_cursor(int cx, int cy)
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

// ---------------------------------------------------------------- keyboard
typedef struct {
    int x, y, w, h;
    char c;            // character typed ('\b' = delete, '\n' = return)
    const char *label; // NULL = draw c itself
    int scale;
} Key;

#define MAX_KEYS 48
#define KEY_W 24
#define KEY_H 26
#define KEY_PITCH_X 25
#define KEY_PITCH_Y 28
#define KEY_TOP 18

static Key keys[MAX_KEYS];
static int nkeys = 0;

static void add_key(int x, int y, int w, char c, const char *label, int sc)
{
    if (nkeys >= MAX_KEYS) return;
    keys[nkeys++] = (Key){ x, y, w, KEY_H, c, label, sc };
}

static void build_keys(void)
{
    static const char *rows[3] = { "1234567890", "QWERTYUIOP", "ASDFGHJKL" };
    nkeys = 0;

    for (int r = 0; r < 3; r++) {
        int n = (int)strlen(rows[r]);
        int x0 = (W - (n * KEY_PITCH_X - 1)) / 2;
        int y = KEY_TOP + r * KEY_PITCH_Y;
        for (int i = 0; i < n; i++)
            add_key(x0 + i * KEY_PITCH_X, y, KEY_W, rows[r][i], NULL, 2);
    }

    // row 4: ZXCVBNM + DEL
    {
        const char *z = "ZXCVBNM";
        int y = KEY_TOP + 3 * KEY_PITCH_Y;
        int total = 7 * KEY_PITCH_X + (2 * KEY_PITCH_X - 1);
        int x0 = (W - total) / 2;
        for (int i = 0; i < 7; i++)
            add_key(x0 + i * KEY_PITCH_X, y, KEY_W, z[i], NULL, 2);
        add_key(x0 + 7 * KEY_PITCH_X, y, 2 * KEY_PITCH_X - 1, '\b', "DEL", 1);
    }

    // row 5: SPACE + RETURN
    {
        int y = KEY_TOP + 4 * KEY_PITCH_Y;
        int sp_w = 6 * KEY_PITCH_X - 1;
        int rt_w = 2 * KEY_PITCH_X - 1;
        int x0 = (W - (sp_w + 1 + rt_w)) / 2;
        add_key(x0, y, sp_w, ' ', "SPACE", 1);
        add_key(x0 + sp_w + 1, y, rt_w, '\n', "ENTER", 1);
    }
}

static int key_at(int tx, int ty)
{
    for (int i = 0; i < nkeys; i++)
        if (in_rect(tx, ty, keys[i].x, keys[i].y, keys[i].w + 1, keys[i].h + 1))
            return i;
    return -1;
}

static void draw_key(const Key *k, int pressed)
{
    rect(k->x, k->y, k->w, k->h, BLACK);
    rect(k->x + 1, k->y + 1, k->w - 2, k->h - 2, pressed ? BLACK : WHITE);

    char b[2] = { k->c, 0 };
    const char *label = k->label ? k->label : b;
    int tw = text_w_s(label, k->scale);
    int th = 5 * k->scale;
    text_s(k->x + (k->w - tw) / 2, k->y + (k->h - th) / 2, label,
           pressed ? WHITE : BLACK, k->scale);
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
        // trackpad area: border + faint dots
        for (int y = TAB_H; y < H; y++)
            for (int x = 0; x < W; x++)
                if ((x & 7) == 0 && (y & 7) == 0)
                    px(x, y, BLACK);
        rect(0, TAB_H, W, 1, BLACK);

        // crosshair mirrors the cursor position on the top screen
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

static void render_top(int cx, int cy, int sel)
{
    dst = back_top;

    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            back_top[y * W + x] = ((x & 1) && (y & 1)) ? BLACK : WHITE;

    // menu bar
    rect(0, 0, W, MENU_H - 1, WHITE);
    rect(0, MENU_H - 1, W, 1, BLACK);
    rect(6, 3, 5, 5, BLACK);
    text(20, 3, "FILE", BLACK);
    text(42, 3, "EDIT", BLACK);
    text(64, 3, "VIEW", BLACK);
    text(86, 3, "SPECIAL", BLACK);

    for (int i = 0; i < NUM_ICONS; i++)
        draw_icon_with_label(&icons[i], i == sel);

    draw_window(&win);
    draw_cursor(cx, cy);
}

// ---------------------------------------------------------------- main
int main(void)
{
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

    build_keys();

    int mode = MODE_KEYS;
    int cx = W / 2, cy = H / 2;
    int sel = -1;

    int dragging = 0, drag_dx = 0, drag_dy = 0;
    int last_icon = -1, last_click_frame = -1000;
    int touch_started_in_tabs = 0;

    while (1) {
        frame++;
        scanKeys();
        u32 held = keysHeld();
        u32 down = keysDown();

        if (down & KEY_SELECT)
            mode = (mode == MODE_KEYS) ? MODE_PAD : MODE_KEYS;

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
                        note_type(keys[pressed_key].c);
                }
            }
        }

        // ---- d-pad nudge
        if (held & KEY_LEFT)  cx -= 2;
        if (held & KEY_RIGHT) cx += 2;
        if (held & KEY_UP)    cy -= 2;
        if (held & KEY_DOWN)  cy += 2;
        if (cx < 0) cx = 0;
        if (cx > W - 1) cx = W - 1;
        if (cy < 0) cy = 0;
        if (cy > H - 1) cy = H - 1;

        // ---- click (L)
        if (down & KEY_L) {
            int handled = 0;

            if (win.open && in_rect(cx, cy, win.x, win.y, win.w, win.h)) {
                handled = 1;
                if (in_rect(cx, cy, win.x + 6, win.y + 2, 7, 7)) {
                    win.open = 0;
                } else if (cy < win.y + TITLE_H) {
                    dragging = 1;
                    drag_dx = cx - win.x;
                    drag_dy = cy - win.y;
                }
            }

            if (!handled) {
                int hit = -1;
                for (int i = 0; i < NUM_ICONS; i++)
                    if (in_rect(cx, cy, icons[i].x - 2, icons[i].y - 2,
                                ICON_W + 4, ICON_H + 12))
                        hit = i;

                if (hit >= 0 && hit == last_icon &&
                    frame - last_click_frame < 25) {
                    win.open = 1;
                    win.title = icons[hit].name;
                    win.x = 60;
                    win.y = 40;
                }
                last_icon = hit;
                last_click_frame = frame;
                sel = hit;
            }
        }

        // ---- dragging
        if (dragging) {
            if (held & KEY_L) {
                win.x = cx - drag_dx;
                win.y = cy - drag_dy;
                if (win.y < MENU_H) win.y = MENU_H;
                if (win.x < 0) win.x = 0;
                if (win.x > W - 20) win.x = W - 20;
                if (win.y > H - TITLE_H) win.y = H - TITLE_H;
            } else {
                dragging = 0;
            }
        }

        render_top(cx, cy, sel);
        render_bottom(mode, cx, cy, pressed_key);

        swiWaitForVBlank();
        dmaCopy(back_top, fb_top, W * H);
        dmaCopy(back_bot, fb_bot, W * H);
    }

    return 0;
}
