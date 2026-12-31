// SPDX-License-Identifier: MIT
//
// Drawing: pixels, boxes, the font, icons and theme colours.

#include "desktop.h"

#define NROLES 13

u8 back_top[W * H] ALIGN(32);
u8 back_bot[W * H] ALIGN(32);
u8 *screen_bot;
u8 *dst = back_top; // which buffer px() draws into

// Nearly everything on screen goes through here, so it runs as ARM code from
// the fast memory. Boxes are cut to the screen once, then filled a row at a time.
ITCM_CODE ARM_CODE void rect(int x, int y, int w, int h, u8 c)
{
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (w > W - x) w = W - x;
    if (h > H - y) h = H - y;
    if (w <= 0 || h <= 0) return;
    u8 *row = dst + y * W + x;
    u32 four = c * 0x01010101u;
    for (; h--; row += W) {
        u8 *p = row, *end = row + w;
        while (((uintptr_t)p & 3) && p < end) *p++ = c;
        for (; end - p >= 16; p += 16) {
            u32 *q = (u32 *)p;
            q[0] = four; q[1] = four; q[2] = four; q[3] = four;
        }
        for (; end - p >= 4; p += 4) *(u32 *)p = four;
        while (p < end) *p++ = c;
    }
}

int theme = TH_CLASSIC;
int btn_lights = 1;         // 1 = traffic lights, 0 = the classic close box
const char *const theme_names[TH_N] = { "CLASSIC MAC", "DSI RETRO", "CYBER TERMINAL", "OWL MONO", "OSTIE WORKS" };
// 0xRRGGBB for each colour role, WHITE..SILVER (ACCENT is the profile's own)
const u32 theme_rgb[TH_N][NROLES] = {
    // paper     ink       red       blue      yellow    -         desk      desk2     hi        gold      coral     mint      silver
    { 0xF5F2EB, 0x1A1A1A, 0xFF0000, 0x0031FF, 0xF5C211, 0, 0x4A6D8C, 0xD5DEE6, 0x2B6CB0, 0xF5C211, 0xD64545, 0x2F855A, 0xC9CED6 },
    { 0xFFFFFF, 0x000000, 0xFF0000, 0x0031FF, 0xFFD100, 0, 0x00A8E8, 0xCCEEFA, 0x00A8E8, 0xFFD100, 0xE63946, 0x4CB648, 0xCBD5DC },
    { 0xF4F6F8, 0x111315, 0xFF0000, 0x0031FF, 0xFFB000, 0, 0x008080, 0xCFE5E5, 0x008080, 0xFFB000, 0xD9534F, 0x3A9D5D, 0xC4CBD1 },
    { 0xFFFFFF, 0x000000, 0xFF0000, 0x0031FF, 0xF8D850, 0, 0x000000, 0x000000, 0x000000, 0xFFFFFF, 0x000000, 0x000000, 0xFFFFFF },
    { 0xF4F4F0, 0x111113, 0xEC3B45, 0x1E5FD9, 0xFACC15, 0, 0x47556A, 0xDCDCD6, 0x1E293B, 0xFACC15, 0xE0243A, 0x15801C, 0xC8C8C0 },
};

u16 rgb15_of(u32 c)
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
    {5,5,5,5,7,0}, {5,5,5,2,2,0}, {5,5,5,7,7,0}, {5,5,2,5,5,0}, // U-X
    {5,5,2,2,2,0}, {7,1,2,4,7,0},                               // Y Z
    {6,4,4,4,6,0}, {4,4,2,1,1,0}, {3,1,1,1,3,0}, {2,5,0,0,0,0}, // [ \ ] ^
    {0,0,0,0,7,0}, {4,2,0,0,0,0},                               // _ `
    {0,6,3,5,7,0}, {4,6,5,5,6,0}, {0,3,4,4,3,0}, {1,3,5,5,3,0}, // a-d
    {0,3,5,6,3,0}, {1,2,7,2,2,0}, {0,3,5,5,3,6}, {4,6,5,5,5,0}, // e-h
    {2,0,2,2,2,0}, {1,0,1,1,1,6}, {4,5,6,6,5,0}, {6,2,2,2,7,0}, // i-l
    {0,7,7,5,5,0}, {0,6,5,5,5,0}, {0,2,5,5,2,0}, {0,6,5,5,6,4}, // m-p
    {0,3,5,5,3,1}, {0,3,4,4,4,0}, {0,3,4,1,6,0}, {2,7,2,2,3,0}, // q-t
    {0,5,5,5,3,0}, {0,5,5,2,2,0}, {0,5,5,7,7,0}, {0,5,2,2,5,0}, // u-x
    {0,5,5,3,1,6}, {0,7,1,4,7,0},                               // y z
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

// One letter at its normal size, all of it on the screen.
ITCM_CODE ARM_CODE static void glyph(u8 *out, const u8 *g, u8 c)
{
    for (int j = 0; j < FONT_ROWS; j++, out += W) {
        int b = g[j];
        if (b & 4) out[0] = c;
        if (b & 2) out[1] = c;
        if (b & 1) out[2] = c;
    }
}

void char_s(int x, int y, char ch, u8 c, int sc)
{
    int g = glyph_index(ch);
    if (g <= 0) return; // unknown or space
    if (sc == 1 && x >= 0 && y >= 0 && x <= W - 3 && y <= H - FONT_ROWS) {
        glyph(dst + y * W + x, font[g], c);
        return;
    }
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
    { icon_folder, 1, 2, 9, 8, 0, GOLD },
    { icon_cart,   3, 2, 6, 5, 1, HI },      // the label
    { icon_gba,    2, 5, 8, 7, 1, MINT },
    { icon_picture, 2, 3, 3, 4, 1, GOLD },   // the sun
};

static u8 icon_colour_of(const u16 *icon, int i, int j)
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

// The coloured dots of an icon, a row after a row. Worked out once and kept.
const u8 *icon_dots(const u16 *icon)
{
    static struct { const u16 *icon; u8 mono, dot[ICON_H * ICON_W]; } kept[32];
    static int next = 0;
    u8 mono = !colour_ui();
    for (int k = 0; k < 32; k++)
        if (kept[k].icon == icon && kept[k].mono == mono) return kept[k].dot;
    int k = next;
    next = (next + 1) & 31;
    kept[k].icon = icon;
    kept[k].mono = mono;
    for (int j = 0; j < ICON_H; j++)
        for (int i = 0; i < ICON_W; i++) kept[k].dot[j * ICON_W + i] = icon_colour_of(icon, i, j);
    return kept[k].dot;
}

void blit_icon(const u16 *icon, int x, int y, int invert)
{
    const u8 *dot = icon_dots(icon);
    for (int j = 0; j < ICON_H; j++)
        for (int i = 0; i < ICON_W; i++) {
            if (invert) px(x + i, y + j, (u8)(((icon[j] >> (ICON_W - 1 - i)) & 1) ^ 1));
            else px(x + i, y + j, dot[j * ICON_W + i]);
        }
}
