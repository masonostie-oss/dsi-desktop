// SPDX-License-Identifier: MIT
//
// Drawing: pixels, boxes, the font, icons and theme colours.

#include "desktop.h"

#define NROLES 13

u8 back_top[W * H] ALIGN(32);
u8 back_bot[W * H] ALIGN(32);
u8 *dst = back_top; // which buffer px() draws into

void rect(int x, int y, int w, int h, u8 c)
{
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++)
            px(x + i, y + j, c);
}

int theme = TH_CLASSIC;
int btn_lights = 1;         // 1 = traffic lights, 0 = the classic close box
const char *const theme_names[TH_N] = { "CLASSIC MAC", "DSI RETRO", "CYBER TERMINAL", "OWL MONO" };
// 0xRRGGBB for each colour role, WHITE..SILVER (ACCENT is the profile's own)
const u32 theme_rgb[TH_N][NROLES] = {
    // paper     ink       red       blue      yellow    -         desk      desk2     hi        gold      coral     mint      silver
    { 0xF5F2EB, 0x1A1A1A, 0xFF0000, 0x0031FF, 0xF5C211, 0, 0x4A6D8C, 0xD5DEE6, 0x2B6CB0, 0xF5C211, 0xD64545, 0x2F855A, 0xC9CED6 },
    { 0xFFFFFF, 0x000000, 0xFF0000, 0x0031FF, 0xFFD100, 0, 0x00A8E8, 0xCCEEFA, 0x00A8E8, 0xFFD100, 0xE63946, 0x4CB648, 0xCBD5DC },
    { 0xF4F6F8, 0x111315, 0xFF0000, 0x0031FF, 0xFFB000, 0, 0x008080, 0xCFE5E5, 0x008080, 0xFFB000, 0xD9534F, 0x3A9D5D, 0xC4CBD1 },
    { 0xFFFFFF, 0x000000, 0xFF0000, 0x0031FF, 0xF8D850, 0, 0x000000, 0x000000, 0x000000, 0xFFFFFF, 0x000000, 0x000000, 0xFFFFFF },
};

static u16 rgb15_of(u32 c)
{
    return RGB15(((c >> 16) & 255) >> 3, ((c >> 8) & 255) >> 3, (c & 255) >> 3);
}

const char *const wp_names[WP_BUILTIN] = { "DOTS", "GRID", "HILLS", "WAVES", "POPPOL" };
int wall = 0;
char wall_pic[48] = "";
u8 *wall_buf = NULL;            // the picture's own pixel indexes
int wall_w, wall_h;
u8 *wall_cache = NULL;
int wall_cache_ok = 0;

void wall_invalidate(void) { wall_cache_ok = 0; }

void theme_apply(void)
{
    for (int i = 0; i < NROLES; i++) {
        if (i == ACCENT) continue;
        BG_PALETTE[i] = BG_PALETTE_SUB[i] = rgb15_of(theme_rgb[theme][i]);
    }
    BG_PALETTE[PGREEN] = BG_PALETTE_SUB[PGREEN] = rgb15_of(0x00A040);
    BG_PALETTE[PYELLOW] = BG_PALETTE_SUB[PYELLOW] = rgb15_of(0xFFD800);
    BG_PALETTE[PPURPLE] = BG_PALETTE_SUB[PPURPLE] = rgb15_of(0x8030C0);
    // 6 x 6 x 6 colour cube for photos (top screen only), entries 40..255
    for (int r = 0; r < 6; r++)
        for (int g = 0; g < 6; g++)
            for (int b = 0; b < 6; b++)
                BG_PALETTE[CUBE0 + r * 36 + g * 6 + b] = RGB15(r * 31 / 5, g * 31 / 5, b * 31 / 5);
    if (wall == WP_PICTURE && wall_pic[0] && sd_ok) wall_load(wall_pic);   // re-match its colours
    wall_invalidate();
}

// Buttons that do something big get a colour of their own: ENTER, ASK and =
// in gold, DEL and CLEAR in coral. Everything else stays paper.
u8 key_fill(const char *label)
{
    if (!colour_ui() || !label) return WHITE;
    if (!strcmp(label, "ENTER") || !strcmp(label, "ASK") || !strcmp(label, "=")) return GOLD;
    if (!strcmp(label, "DEL") || !strcmp(label, "CLEAR")) return CORAL;
    return WHITE;
}
u8 key_ink(u8 fill) { return fill == CORAL ? WHITE : BLACK; }

void frame_rect(int x, int y, int w, int h, u8 c)
{
    rect(x, y, w, 1, c);
    rect(x, y + h - 1, w, 1, c);
    rect(x, y, 1, h, c);
    rect(x + w - 1, y, 1, h, c);
}

int in_rect(int x, int y, int rx, int ry, int rw, int rh)
{
    return x >= rx && x < rx + rw && y >= ry && y < ry + rh;
}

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

int text_w_s(const char *s, int sc)
{
    int n = (int)strlen(s);
    return n ? n * 4 * sc - sc : 0;
}

void char_s(int x, int y, char ch, u8 c, int sc)
{
    int g = glyph_index(ch);
    if (g <= 0) return; // unknown or space
    for (int j = 0; j < FONT_ROWS; j++)
        for (int i = 0; i < 3; i++)
            if ((font[g][j] >> (2 - i)) & 1)
                rect(x + i * sc, y + j * sc, sc, sc, c);
}

void text_s(int x, int y, const char *s, u8 c, int sc)
{
    for (; *s; s++, x += 4 * sc)
        char_s(x, y, *s, c, sc);
}

int  text_w(const char *s)                   { return text_w_s(s, 1); }
void text(int x, int y, const char *s, u8 c) { text_s(x, y, s, c, 1); }

// Copy at most max_chars of s into out (size outsz).
void clip_copy(char *out, size_t outsz, const char *s, int max_chars)
{
    size_t n = strlen(s);
    if (max_chars < 0) max_chars = 0;
    if (n > (size_t)max_chars) n = (size_t)max_chars;
    if (n > outsz - 1) n = outsz - 1;
    memcpy(out, s, n);
    out[n] = 0;
}

// One colour detail per icon: either the white pixels inside a box are filled,
// or the black pixels inside it are recoloured. Outlines stay black.
typedef struct { const u16 *bits; u8 x0, y0, x1, y1, black, c; } IconAccent;
static const IconAccent icon_accents[] = {
    { icon_hdd,    1, 2, 9, 4, 0, SILVER },  // a silver drive...
    { icon_hdd,    8, 7, 8, 7, 1, MINT },    // ...with a green light
    { icon_trash,  3, 3, 7, 9, 0, SILVER },
    { icon_notes,  3, 5, 6, 9, 1, HI },      // blue writing
    { icon_camera, 4, 5, 6, 7, 0, HI },      // the lens
    { icon_listen, 1, 6, 9, 9, 1, HI },      // the notes
    { icon_clock,  4, 2, 7, 5, 1, CORAL },   // the hands
    { icon_globe,  1, 5, 9, 6, 0, HI },      // the sea band
    { icon_arcade, 7, 3, 7, 3, 1, CORAL },   // red and blue buttons
    { icon_arcade, 7, 5, 7, 5, 1, CORAL },
    { icon_arcade, 6, 4, 6, 4, 1, HI },
    { icon_arcade, 8, 4, 8, 4, 1, HI },
    { icon_gear,   3, 3, 7, 7, 0, GOLD },
    { icon_tools,  6, 0, 10, 3, 1, CORAL },
    { icon_calc,   3, 2, 7, 2, 1, MINT },    // the display
    { icon_paint,  0, 8, 3, 9, 1, CORAL },   // paint on the tip
    { icon_mic,    4, 1, 6, 4, 0, SILVER },  // the grille
    { icon_mic,    3, 0, 7, 0, 1, CORAL },   // the red top
    { icon_xfer,   0, 0, 4, 10, 1, HI },     // the arrow going up
};

u8 icon_px(const u16 *icon, int i, int j)
{
    int bit = (icon[j] >> (ICON_W - 1 - i)) & 1;
    if (colour_ui())
        for (unsigned k = 0; k < sizeof(icon_accents) / sizeof(icon_accents[0]); k++) {
            const IconAccent *a = &icon_accents[k];
            if (a->bits == icon && i >= a->x0 && i <= a->x1 && j >= a->y0 && j <= a->y1 &&
                bit == a->black)
                return a->c;
        }
    return bit ? BLACK : WHITE;
}

void blit_icon(const u16 *icon, int x, int y, int invert)
{
    for (int j = 0; j < ICON_H; j++)
        for (int i = 0; i < ICON_W; i++) {
            if (invert) px(x + i, y + j, (u8)(((icon[j] >> (ICON_W - 1 - i)) & 1) ^ 1));
            else px(x + i, y + j, icon_px(icon, i, j));
        }
}

// Where the desktop icons live until they are moved.
static const Icon icon_home[NUM_ICONS] = {
    { icon_hdd,    "DRIVES",  W - ICON_W - 12, MENU_H + 8 },
    { icon_trash,  "TRASH",   W - ICON_W - 12, H - ICON_H - 14 },
    { icon_notes,  "NOTEBOOK", 14, MENU_H + 8 },
    { icon_arcade, "ARCADE",  W - ICON_W - 12, MENU_H + 36 },
    { icon_gear,   "SETTINGS", W - ICON_W - 12, MENU_H + 64 },
    { icon_clock,  "TIME",    W - ICON_W - 12, MENU_H + 92 },
    { icon_camera, "CAMERA",  14, MENU_H + 36 },
    { icon_tools,  "UTILITIES", 14, MENU_H + 64 },
    { icon_listen, "LISTEN",  14, MENU_H + 92 },
    { icon_globe,  "WEB",     14, MENU_H + 120 },
};
Icon icons[NUM_ICONS];

void icons_tidy(void) { memcpy(icons, icon_home, sizeof(icons)); }
int icon_moved(int i) { return icons[i].x != icon_home[i].x || icons[i].y != icon_home[i].y; }

int icon_hit(int i, int x, int y)
{
    const Icon *ic = &icons[i];
    int w = text_w(ic->name) + 2;
    return in_rect(x, y, ic->x - 2, ic->y - 2, ICON_W + 4, ICON_H + 12) ||
           in_rect(x, y, ic->x + ICON_W / 2 - w / 2, ic->y + ICON_H + 2, w, 8);
}

// How much of the screen an icon and its name take up.
static void icon_box(const Icon *ic, int *x0, int *x1)
{
    int half = text_w(ic->name) / 2 + 2;
    if (half < ICON_W / 2 + 1) half = ICON_W / 2 + 1;
    *x0 = ic->x + ICON_W / 2 - half;
    *x1 = ic->x + ICON_W / 2 + half;
}
#define ICON_BOX_H (ICON_H + 10)

// Would icon i at (x, y) be on the screen, below the menu bar and clear of
// the others?
static int icon_fits(int i, int x, int y)
{
    Icon me = icons[i];
    int a0, a1, b0, b1;
    me.x = x; me.y = y;
    icon_box(&me, &a0, &a1);
    if (a0 < 0 || a1 >= W || y < MENU_H + 2 || y + ICON_BOX_H > H) return 0;
    for (int k = 0; k < NUM_ICONS; k++) {
        if (k == i) continue;
        icon_box(&icons[k], &b0, &b1);
        if (a0 <= b1 && b0 <= a1 && y < icons[k].y + ICON_BOX_H && icons[k].y < y + ICON_BOX_H) return 0;
    }
    return 1;
}

// Put icon i down at (x, y), or at the nearest free place to it.
void icon_drop(int i, int x, int y)
{
    if (x < 0) x = 0;
    if (x > W) x = W;
    if (y < 0) y = 0;
    if (y > H) y = H;
    for (int r = 0; r <= W; r++) {             // rings around it, growing
        int best = 1 << 30, bx = 0, by = 0;
        for (int dy = -r; dy <= r; dy++)
            for (int dx = -r; dx <= r; dx += (dy == -r || dy == r || !r) ? 1 : 2 * r) {
                int d = dx * dx + dy * dy;
                if (d < best && icon_fits(i, x + dx, y + dy)) { best = d; bx = x + dx; by = y + dy; }
            }
        if (best < 1 << 30) { icons[i].x = bx; icons[i].y = by; return; }
    }
}

// After reading saved places: anything off the screen or on top of another
// icon goes to the nearest free place.
void icons_check(void)
{
    for (int i = 0; i < NUM_ICONS; i++)
        if (!icon_fits(i, icons[i].x, icons[i].y)) icon_drop(i, icons[i].x, icons[i].y);
}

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
    for (int j = 0; j < ICON_H + 2; j++) {
        u16 near = m[j] | (m[j] << 1) | (m[j] >> 1);
        u16 up = j ? m[j - 1] : 0, dn = j <= ICON_H ? m[j + 1] : 0;
        near |= up | dn;
        for (int i = 0; i < ICON_W + 2; i++) {
            if ((m[j] >> i) & 1) {
                u8 c = icon_px(bits, i - 1, j - 1);
                if (invert && colour_ui()) c = c == WHITE ? HI : c == HI ? WHITE : c;
                else if (invert) c = c == BLACK ? WHITE : BLACK;
                px(x + i - 1, y + j - 1, c);
            } else if ((rim || (invert && !colour_ui())) && ((near >> i) & 1)) {
                px(x + i - 1, y + j - 1, invert && !colour_ui() && !rim ? BLACK : WHITE);
            }
        }
    }
}

void draw_icon_with_label(const Icon *ic, int selected)
{
    int w = text_w(ic->name);
    int lx = ic->x + ICON_W / 2 - w / 2;
    int ly = ic->y + ICON_H + 3;
    int rim = light_under(ic->x, ic->y, ICON_W, ICON_H) < 21;
    // white letters on a dark wallpaper; photos turn dark sooner, their
    // colours are busier than a pattern's
    int dark = light_under(lx, ly, w, 5) < (wall == WP_PICTURE ? 18 : 12);

    blit_icon_clear(ic->bits, ic->x, ic->y, selected, rim);
    if (selected) {
        rect(lx - 1, ly - 1, w + 2, 7, colour_ui() ? HI : dark ? WHITE : BLACK);
        text(lx, ly, ic->name, !colour_ui() && dark ? BLACK : WHITE);
        return;
    }
    // the letters with a thin edge of the other colour, and nothing else
    u8 ink = dark ? WHITE : BLACK, edge = dark ? BLACK : WHITE;
    text(lx + 1, ly, ic->name, edge);
    text(lx - 1, ly, ic->name, edge);
    text(lx, ly + 1, ic->name, edge);
    text(lx, ly - 1, ic->name, edge);
    text(lx, ly, ic->name, ink);
}
