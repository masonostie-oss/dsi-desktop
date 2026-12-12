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
#include <malloc.h>
#include <sys/stat.h>
#include <time.h>
#include <ctype.h>
#include "icons.h"
#include "launch.h"        // .nds staging and hand-off (launch.c)
#include "sound.h"
#include "music.h"
#include "net.h"
#include "web.h"         // generated sounds (sound.c)
#include "poppol.h"        // PopPol helper: fact file and rules (poppol.c)
#include "xfer.h"          // File Transfer web server (xfer.c)
#include "tips.h"          // PopPol tips and usage counters (tips.c)
#include "safefile.h"      // power-cut-safe saves
#include "ppm.h"           // PopPol's brain: the ternary model engine (ppm.arm.c)
#include "poppol_brain_bin.h"  // the built-in brain (arm9/data/poppol_brain.bin)

#define W 256
#define H 192
#define MENU_H 11
#define TAB_H 11

// L and A both click (and hold to drag or paint)
#define CLICK_KEYS (KEY_L | KEY_A)

#define WHITE 0
#define BLACK 1
#define RED 2      // Paint only: the desktop itself stays black and white
#define BLUE 3
#define YELLOW 4   // PopPol only
#define ACCENT 5   // the owner's favourite colour (About only)
// Theme colours (Settings > LOOK). Text and thin frames stay WHITE/BLACK;
// these only fill icons, badges, tabs, keys and the desktop backdrop.
#define DESK   6   // desktop dots and wallpapers
#define DESK2  7   // a light tint of DESK
#define HI     8   // main accent: the chosen tab, icon details
#define GOLD   9   // ENTER / ASK / =, PopPol
#define CORAL  10  // close light, DEL / CLEAR, low battery
#define MINT   11  // zoom light, full battery
#define SILVER 12  // light grey-blue fills
#define NROLES 13
#define CUBE0  40  // photo colours (see theme_apply)
#define PGREEN 13  // Paint's extra colours, the same in every theme
#define PYELLOW 14
#define PPURPLE 15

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

// ---------------------------------------------------------------- themes
enum { TH_CLASSIC, TH_RETRO, TH_CYBER, TH_MONO, TH_N };
static int theme = TH_CLASSIC;
static int btn_lights = 1;         // 1 = traffic lights, 0 = the classic close box
static const char *const theme_names[TH_N] = { "CLASSIC MAC", "DSI RETRO", "CYBER TERMINAL", "OWL MONO" };
// 0xRRGGBB for each colour role, WHITE..SILVER (ACCENT is the profile's own)
static const u32 theme_rgb[TH_N][NROLES] = {
    // paper     ink       red       blue      yellow    -         desk      desk2     hi        gold      coral     mint      silver
    { 0xF5F2EB, 0x1A1A1A, 0xFF0000, 0x0031FF, 0xF5C211, 0, 0x4A6D8C, 0xD5DEE6, 0x2B6CB0, 0xF5C211, 0xD64545, 0x2F855A, 0xC9CED6 },
    { 0xFFFFFF, 0x000000, 0xFF0000, 0x0031FF, 0xFFD100, 0, 0x00A8E8, 0xCCEEFA, 0x00A8E8, 0xFFD100, 0xE63946, 0x4CB648, 0xCBD5DC },
    { 0xF4F6F8, 0x111315, 0xFF0000, 0x0031FF, 0xFFB000, 0, 0x008080, 0xCFE5E5, 0x008080, 0xFFB000, 0xD9534F, 0x3A9D5D, 0xC4CBD1 },
    { 0xFFFFFF, 0x000000, 0xFF0000, 0x0031FF, 0xF8D850, 0, 0x000000, 0x000000, 0x000000, 0xFFFFFF, 0x000000, 0x000000, 0xFFFFFF },
};

static inline int colour_ui(void) { return theme != TH_MONO; }

static u16 rgb15_of(u32 c)
{
    return RGB15(((c >> 16) & 255) >> 3, ((c >> 8) & 255) >> 3, (c & 255) >> 3);
}

#define WP_BUILTIN 5
#define WP_PICTURE WP_BUILTIN
static const char *const wp_names[WP_BUILTIN] = { "DOTS", "GRID", "HILLS", "WAVES", "POPPOL" };
static int wall = 0;
static char wall_pic[48] = "";
static u8 *wall_buf = NULL;            // the picture's own pixel indexes
static int wall_w, wall_h;
static u8 *wall_cache = NULL;
static int wall_cache_ok = 0;

static void wall_invalidate(void) { wall_cache_ok = 0; }
static void wall_next(void);
static const char *wall_name(void);
static int wall_load(const char *name);

static int sd_ok;
static void theme_apply(void)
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
static u8 key_fill(const char *label)
{
    if (!colour_ui() || !label) return WHITE;
    if (!strcmp(label, "ENTER") || !strcmp(label, "ASK") || !strcmp(label, "=")) return GOLD;
    if (!strcmp(label, "DEL") || !strcmp(label, "CLEAR")) return CORAL;
    return WHITE;
}
static u8 key_ink(u8 fill) { return fill == CORAL ? WHITE : BLACK; }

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

static u8 icon_px(const u16 *icon, int i, int j)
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

static void blit_icon(const u16 *icon, int x, int y, int invert)
{
    for (int j = 0; j < ICON_H; j++)
        for (int i = 0; i < ICON_W; i++) {
            if (invert) px(x + i, y + j, (u8)(((icon[j] >> (ICON_W - 1 - i)) & 1) ^ 1));
            else px(x + i, y + j, icon_px(icon, i, j));
        }
}

typedef struct {
    const u16 *bits;
    const char *name;
    int x, y;
} Icon;

#define ICON_TRASH 1
static const Icon icons[] = {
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

// FIFO channel shared with arm7/source/main.c (keep the two in sync)
#define IPC_CMD_PING 0x01000000u
#define IPC_ACK_FLAG 0x80000000u
#define IPC_CH       FIFO_USER_01

// Shown in the About box so it is obvious which build is running. Bump it
// whenever a step is delivered.
#define BUILD_TAG "C28"

// ---------------------------------------------------------------- battery
// The ARM7 is asked every 2 seconds. On a DSi the level is 0..15; a DS only
// says "fine" (15) or "low" (1).
static u32 battery = 0;
static int battery_frame = -1000;

static void battery_poll(void)
{
    if (frame - battery_frame > 120 || battery_frame < 0) {
        battery = getBatteryLevel();
        battery_frame = frame;
    }
}

static int battery_level(void)   // 0..15
{
    battery_poll();
    return (int)(battery & BATTERY_LEVEL_MASK);
}

static int battery_charging(void) { return (battery & BATTERY_CHARGER_CONNECTED) != 0; }

// 0..4 bars: the DSi's own battery icon only has 4 steps too
static int battery_bars(void)
{
    int l = battery_level();
    if (!isDSiMode()) return l >= 12 ? 4 : 1;
    return l >= 12 ? 4 : l >= 8 ? 3 : l >= 4 ? 2 : l >= 1 ? 1 : 0;
}

#define BATT_W 15   // menu-bar battery, with its nub

static void draw_battery(int x, int y)
{
    int bars = battery_bars();
    frame_rect(x, y, 13, 7, BLACK);
    rect(x + 13, y + 2, 2, 3, BLACK);
    u8 bc = !colour_ui() ? BLACK : bars >= 3 ? MINT : bars == 2 ? GOLD : CORAL;
    for (int i = 0; i < bars; i++)
        rect(x + 2 + i * 2 + i / 2 * 0, y + 2, 2, 3, bc);
    if (bars < 4) rect(x + 2 + bars * 2, y + 2, 9 - bars * 2, 3, WHITE);
    if (battery_charging()) {       // a small bolt over the bars
        rect(x + 6, y + 1, 2, 2, BLACK);
        rect(x + 5, y + 3, 3, 1, BLACK);
        rect(x + 5, y + 4, 2, 2, BLACK);
        px(x + 8, y + 2, WHITE);
        px(x + 4, y + 4, WHITE);
    }
}

static void draw_link_status(void)
{
    draw_battery(W - BATT_W - 3, 2);

    // The latest status message (SAVED, STAGED OK, errors...) is also shown in
    // the menu bar, so it is visible whichever window is open.
    // It sits right of PopPol's icon and covers the clock while it shows.
    if (frame < status_until) {
        int x0 = 137, x1 = W - BATT_W - 6;
        char shown[32];
        clip_copy(shown, sizeof(shown), status_msg, (x1 - x0) / 4);
        rect(x0 - 1, 0, x1 - x0 + 2, MENU_H - 1, WHITE);
        text(x1 - text_w(shown), 3, shown, BLACK);
    }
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

// ---- editing: a text cursor, a selection, a clipboard and one step of undo
// note_cur is where typing goes; note_anchor is the other end of the
// selection (-1 = nothing selected).
#define KC_LEFT  2         // arrow keys on the keyboard (see build_keys)
#define KC_RIGHT 3
#define KC_UP    4
#define KC_DOWN  5
static int note_cur = 0, note_anchor = -1;
static int note_cols = 40;                 // the Notebook's width, set when drawn
static char *text_clip = NULL;             // EDIT > COPY / CUT
static int text_clip_len = 0;
static char *note_undo = NULL;             // EDIT > UNDO: the note before the last change
static int note_undo_len = -1, note_undo_cur = 0;
static int note_last_edit = -1000, note_edit_kind = 0;

static void note_set_cursor(int i)
{
    if (i < 0) i = 0;
    if (i > note_len) i = note_len;
    note_cur = i;
    note_anchor = -1;
    note_follow = 1;
}

static int note_sel(int *a, int *b)
{
    if (note_anchor < 0 || note_anchor == note_cur) return 0;
    *a = note_anchor < note_cur ? note_anchor : note_cur;
    *b = note_anchor < note_cur ? note_cur : note_anchor;
    return 1;
}

// Keep a copy for UNDO: before a cut, paste or clear, and before typing that
// starts after a pause or after the cursor moved.
static void note_snapshot(int kind)
{
    if (kind && kind == note_edit_kind && frame - note_last_edit < 90) { note_last_edit = frame; return; }
    if (!note_undo) note_undo = malloc(NOTE_MAX + 1);
    if (!note_undo) return;
    memcpy(note_undo, note, note_len + 1);
    note_undo_len = note_len;
    note_undo_cur = note_cur;
    note_edit_kind = kind;
    note_last_edit = frame;
}

static void note_undo_do(void)
{
    if (!note_undo || note_undo_len < 0) { set_status("NOTHING TO UNDO"); sound_beep(); return; }
    // swap, so UNDO again puts it back
    char *t = note_load_buf;
    memcpy(t, note, note_len + 1);
    int tl = note_len, tc = note_cur;
    memcpy(note, note_undo, note_undo_len + 1);
    note_len = note_undo_len;
    memcpy(note_undo, t, tl + 1);
    note_undo_len = tl;
    note_set_cursor(note_undo_cur);
    note_undo_cur = tc;
    note_edit_kind = 0;
    set_status("UNDONE");
}

static void note_delete_range(int a, int b)
{
    memmove(note + a, note + b, note_len - b + 1);
    note_len -= b - a;
    note_set_cursor(a);
}

static int note_insert(const char *t, int n)
{
    int a, b;
    if (note_sel(&a, &b)) note_delete_range(a, b);
    if (note_len + n > NOTE_MAX) { set_status("NOTE IS FULL"); sound_beep(); return 0; }
    memmove(note + note_cur + n, note + note_cur, note_len - note_cur + 1);
    memcpy(note + note_cur, t, n);
    note_len += n;
    note_set_cursor(note_cur + n);
    return 1;
}

static void note_copy_sel(int cut)
{
    int a, b;
    if (!note_sel(&a, &b)) { set_status("SELECT SOME TEXT FIRST"); sound_beep(); return; }
    if (!text_clip) text_clip = malloc(NOTE_MAX + 1);
    if (!text_clip) return;
    memcpy(text_clip, note + a, b - a);
    text_clip_len = b - a;
    if (cut) { note_snapshot(0); note_delete_range(a, b); set_status("CUT"); }
    else set_status("COPIED");
}

static void note_paste(void)
{
    if (!text_clip_len) { set_status("COPY SOME TEXT FIRST"); sound_beep(); return; }
    note_snapshot(0);
    note_insert(text_clip, text_clip_len);
}

static void note_select_all(void)
{
    note_anchor = 0;
    note_cur = note_len;
    note_follow = 1;
}

static int note_index_at(int row, int col, int cols);
static void note_rowcol(int idx, int cols, int *row, int *col);

static void note_move(int key, int extend)
{
    int keep = note_anchor;
    if (extend && keep < 0) keep = note_cur;
    int a, b;
    int had = note_sel(&a, &b);
    int to = note_cur;
    if (key == KC_LEFT)  to = (!extend && had) ? a : note_cur - 1;
    if (key == KC_RIGHT) to = (!extend && had) ? b : note_cur + 1;
    if (key == KC_UP || key == KC_DOWN) {
        int r, c;
        note_rowcol(note_cur, note_cols, &r, &c);
        r += key == KC_UP ? -1 : 1;
        to = r < 0 ? 0 : note_index_at(r, c, note_cols);
    }
    note_set_cursor(to);
    if (extend) note_anchor = keep;
    note_edit_kind = 0;
}

static void note_type(char c)
{
    if (c >= KC_LEFT && c <= KC_DOWN) return;          // see note_key
    int a, b;
    if (c == '\b') {
        if (note_sel(&a, &b)) { note_snapshot(0); note_delete_range(a, b); }
        else if (note_cur > 0) { note_snapshot(2); note_delete_range(note_cur - 1, note_cur); }
    } else {
        note_snapshot(note_sel(&a, &b) ? 0 : 1);
        note_insert(&c, 1);
    }
    note_follow = 1;
}

static void note_new(void)
{
    note_len = 0;
    note[0] = 0;
    note_path[0] = 0;
    note_scroll = 0;
    note_set_cursor(0);
    note_undo_len = -1;
    set_status("NEW NOTE");
}

static void find_card_root(void);
static char card_root[8];

static void note_save(void)
{
    if (!sd_ok) { set_status("NO SD CARD"); return; }

    if (!note_path[0]) {
        // new notes go in <card>/Documents: note1.txt, note2.txt, ...
        char dir[64];
        find_card_root();
        snprintf(dir, sizeof(dir), "%sDocuments", card_root);
        mkdir(dir, 0777);
        for (int n = 1; n < 1000; n++) {
            snprintf(note_path, sizeof(note_path), "%s/note%d.txt", dir, n);
            FILE *t = fopen(note_path, "r");
            if (!t) break;
            fclose(t);
            note_path[0] = 0;
        }
        if (!note_path[0]) { set_status("TOO MANY NOTES"); return; }
    }

    FILE *f = safe_open_w(note_path);
    if (!f) { set_status("SAVE FAILED"); note_path[0] = 0; return; }
    size_t wrote = fwrite(note, 1, (size_t)note_len, f);
    int ok = safe_commit(f, note_path);
    set_status(wrote == (size_t)note_len && ok ? "SAVED" : "SAVE FAILED");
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
    note_cur = 0;
    note_anchor = -1;
    note_undo_len = -1;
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
    u32 size;
    u32 mtime;
} Ent;
static int fsort = 0;            // Drives: 0 by name, 1 by size, 2 by date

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
    ents[nents].size = 0;
    ents[nents].mtime = 0;
    struct stat st;
    if (strcmp(name, "..") && stat(name, &st) == 0) {
        ents[nents].size = (u32)st.st_size;
        ents[nents].mtime = (u32)st.st_mtime;
    }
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
            music_keepalive();
            if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0)
                continue;
            int is_dir = (e->d_type == DT_DIR);
            if (is_dir == (pass == 0))
                add_ent(e->d_name, is_dir);
        }
    }
    closedir(d);

    // folders stay first; each group is sorted the chosen way
    int first = (nents && !strcmp(ents[0].name, "..")) ? 1 : 0;
    for (int i = first + 1; i < nents; i++) {          // insertion sort: lists are short
        Ent t = ents[i];
        int j = i;
        while (j > first) {
            Ent *e = &ents[j - 1];
            int before;
            if (e->dir != t.dir) before = t.dir > e->dir;
            else if (fsort == 1) before = t.size > e->size;
            else if (fsort == 2) before = t.mtime > e->mtime;
            else before = strcasecmp(t.name, e->name) < 0;
            if (!before) break;
            ents[j] = ents[j - 1];
            j--;
        }
        ents[j] = t;
    }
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

#define MAX_WINS 3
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

static int is_finder(const Window *wn) { return strcmp(wn->title, "DRIVES") == 0; }
static int is_notes(const Window *wn)  { return strcmp(wn->title, "NOTEBOOK") == 0; }
static int is_arcade(const Window *wn) { return strcmp(wn->title, "ARCADE") == 0; }
static int is_listen(const Window *wn) { return strcmp(wn->title, "LISTEN") == 0; }
static int is_time(const Window *wn)   { return strcmp(wn->title, "TIME") == 0; }
static int is_poppol(const Window *wn) { return strcmp(wn->title, "POPPOL") == 0; }
static int is_web(const Window *wn)    { return strcmp(wn->title, "WEB") == 0; }
static int is_camera(const Window *wn) { return strcmp(wn->title, "CAMERA") == 0; }
static void draw_camera_body(const Window *wn);
static void click_camera(Window *wn, int cx, int cy);
static int cam_pending, cam_view;
static int name_is_bmp(const char *n);
static void open_picture(const char *dir, const char *name);
static void clip_take(int cut);
static void clip_paste(void);
static void new_folder(void);
static void drives_undo(void);
static int copy_tick(void);
static void finder_open_sel(void);
static void album_in_pictures(void);
static void get_info(void);
static void drives_sort_next(void);
static int shot_pending;
static void take_screenshot(void);
static void restart_desktop(void);
static void ask_empty_trash(void);
static void paint_undo(void);
static void draw_poppol_body(const Window *wn);   // PopPol section, near the menus
static void click_poppol(Window *wn, int cx, int cy);
static void pp_type(char c);
static void pp_open(void);
#define PP_ICON_X   122     // PopPol's menu bar icon, right of SPECIAL
#define PP_ICON_W   11

static void spaces_note_app(const char *title);                     // Spaces section
static void tip_note_open(const char *title);                       // PopPol tips
static void pp_light(int on);                                       // PopPol's talk light
static void spaces_note_game(const char *name, const char *path);

static void bring_to_front(int i)
{
    Window t = wins[i];
    for (; i < nwins - 1; i++) wins[i] = wins[i + 1];
    wins[nwins - 1] = t;
}

static void send_to_back(int i)
{
    Window t = wins[i];
    for (; i > 0; i--) wins[i] = wins[i - 1];
    wins[0] = t;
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
    int name_chars = (w - 16 - 15) / 4 - 6;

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
        // a size (or, sorted by date, the date) on the right
        char sz[12] = "";
        const Ent *e = &ents[idx];
        if (fsort == 2 && e->mtime) {
            time_t tt = (time_t)e->mtime;
            struct tm *g = gmtime(&tt);
            if (g) snprintf(sz, sizeof(sz), "%02d-%02d", g->tm_mon + 1, g->tm_mday);
        } else if (!e->dir) {
            u32 b = e->size;
            if (b < 1000) snprintf(sz, sizeof(sz), "%luB", (unsigned long)b);
            else if (b < 1000000) snprintf(sz, sizeof(sz), "%luK", (unsigned long)((b + 1023) / 1024));
            else if (b < 100000000) snprintf(sz, sizeof(sz), "%lu.%luM", (unsigned long)(b >> 20), (unsigned long)(((b & 0xFFFFF) * 10) >> 20));
            else snprintf(sz, sizeof(sz), "%luM", (unsigned long)(b >> 20));
        }
        if (sz[0]) text(x + w - 16 - text_w(sz), ry + 1, sz, fg);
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
#define NB_REN_X 62
#define NB_REN_W 30

#define NOTE_ROW_H 7

static int notes_cols(const Window *wn) { return (wn->w - 16 - 12) / 4; }
static int notes_rows(const Window *wn) { return (wn->h - TITLE_H - 22) / NOTE_ROW_H; }
static int notes_text_y(const Window *wn) { return wn->y + TITLE_H + 4; }

// Word wrap: walk the note one character at a time, knowing the row and
// column each one is drawn at. A word that doesn't fit on the rest of a line
// moves to the next one (unless it is longer than a whole line).
typedef struct { int i, row, col; } NPos;

static void np_wrap(NPos *p, int cols)
{
    if (p->i >= note_len) { if (p->col >= cols) { p->row++; p->col = 0; } return; }
    char c = note[p->i];
    if (c == '\n') return;
    if (p->col >= cols) { p->row++; p->col = 0; return; }
    if (p->col > 0 && c != ' ' && note[p->i - 1] == ' ') {
        int wl = 0;
        while (p->i + wl < note_len && note[p->i + wl] != ' ' && note[p->i + wl] != '\n' && wl <= cols) wl++;
        if (p->col + wl > cols && wl <= cols) { p->row++; p->col = 0; }
    }
}
static void np_begin(NPos *p, int cols) { p->i = 0; p->row = 0; p->col = 0; np_wrap(p, cols); }
static void np_next(NPos *p, int cols)
{
    if (note[p->i] == '\n') { p->row++; p->col = 0; } else p->col++;
    p->i++;
    np_wrap(p, cols);
}

static void note_rowcol(int idx, int cols, int *row, int *col)
{
    NPos p;
    np_begin(&p, cols);
    while (p.i < idx && p.i < note_len) np_next(&p, cols);
    *row = p.row;
    *col = p.col;
}

// The character position nearest to (row, col).
static int note_index_at(int row, int col, int cols)
{
    NPos p;
    np_begin(&p, cols);
    int best = -1;
    while (1) {
        if (p.row > row) break;
        if (p.row == row) {
            if (p.col <= col) best = p.i;
            if (p.i < note_len && note[p.i] == '\n') { if (best < 0) best = p.i; break; }
        }
        if (p.i >= note_len) break;
        np_next(&p, cols);
    }
    return best < 0 ? note_len : best;
}

static int note_line_of(int upto, int cols)
{
    int r, c;
    note_rowcol(upto, cols, &r, &c);
    return r;
}

static void notes_clamp_scroll(const Window *wn)
{
    int rows = notes_rows(wn);
    int last = note_line_of(note_len, notes_cols(wn));
    if (note_follow) {
        int cr = note_line_of(note_cur, notes_cols(wn));
        if (note_scroll > cr) note_scroll = cr;
        if (note_scroll < cr - rows + 1) note_scroll = cr - rows + 1;
    }
    int max = last - rows + 1;
    if (max < 0) max = 0;
    if (note_scroll > max) note_scroll = max;
    if (note_scroll < 0) note_scroll = 0;
}

static void draw_button(int x, int y, int w, const char *label)
{
    u8 f = key_fill(label);
    rect(x, y, w, NB_H, BLACK);
    rect(x + 1, y + 1, w - 2, NB_H - 2, f);
    text(x + (w - text_w(label)) / 2, y + 2, label, key_ink(f));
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

    note_cols = cols;
    if (note_cur > note_len) note_cur = note_len;
    notes_clamp_scroll(wn);

    int sa = -1, sb = -1;
    note_sel(&sa, &sb);
    int active = (wn == front_win());
    NPos p;
    np_begin(&p, cols);
    while (1) {
        int vr = p.row - note_scroll;
        if (vr >= rows) break;
        int cx = bx + p.col * 4, cy = by + vr * NOTE_ROW_H;
        if (vr >= 0) {
            char c = p.i < note_len ? note[p.i] : 0;
            int in_sel = p.i >= sa && p.i < sb;
            if (in_sel) rect(cx - 1, cy - 1, (c == '\n' ? 2 : 4), NOTE_ROW_H, colour_ui() ? HI : BLACK);
            if (c && c != '\n') char_s(cx, cy, c, in_sel ? WHITE : BLACK, 1);
            if (p.i == note_cur && sa < 0 && active && ((frame >> 4) & 1))
                rect(cx - 1, cy - 1, 1, 7, BLACK);
        }
        if (p.i >= note_len) break;
        np_next(&p, cols);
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
    draw_button(wn->x + NB_REN_X, ty, NB_REN_W, "RENAME");

    // status text: message if recent, otherwise the file name
    const char *msg = (frame < status_until) ? status_msg
                    : (note_path[0] ? file_name_of(note_path) : "UNSAVED");
    char shown[24];
    clip_copy(shown, sizeof(shown), msg, (wn->w - (NB_REN_X + NB_REN_W + 12)) / 4);
    text(wn->x + NB_REN_X + NB_REN_W + 6, ty + 2, shown, BLACK);
}

static void trash_scan(void);
static char (*tr_names)[256];
static int tr_n, tr_sel, tr_scroll;
#define TRW_ROWS 7

static void draw_trash_body(const Window *wn)
{
    int x = wn->x, y = wn->y;
    if (!tr_names) trash_scan();
    if (tr_scroll > tr_n - TRW_ROWS) tr_scroll = tr_n - TRW_ROWS;
    if (tr_scroll < 0) tr_scroll = 0;
    text(x + 6, y + TITLE_H + 3, tr_n ? "DELETED THINGS WAIT HERE." : "THE TRASH IS EMPTY.", BLACK);
    rect(x, y + TITLE_H + 10, wn->w, 1, BLACK);
    int ly = y + TITLE_H + 12;
    int more = tr_n > TRW_ROWS;              // room for the scroll arrows
    for (int i = 0; i < TRW_ROWS && tr_scroll + i < tr_n; i++) {
        int k = tr_scroll + i;
        int on = (k == tr_sel);
        rect(x + 2, ly + i * ROW_H, wn->w - (more ? 16 : 4), ROW_H, on ? BLACK : WHITE);
        char nm[64];
        clip_copy(nm, sizeof(nm), tr_names[k], (wn->w - (more ? 24 : 12)) / 4);
        text(x + 6, ly + i * ROW_H + 1, nm, on ? WHITE : BLACK);
    }
    if (more) {
        draw_arrow_box(x + wn->w - 12, ly, 1);
        draw_arrow_box(x + wn->w - 12, ly + TRW_ROWS * ROW_H - 10, 0);
        char cnt[24];
        snprintf(cnt, sizeof(cnt), "%d ITEMS", tr_n);
        text(x + wn->w - 6 - text_w(cnt), y + TITLE_H + 3, cnt, BLACK);
    }
    int by = y + wn->h - NB_Y_FROM_BOTTOM;
    rect(x, by - 3, wn->w, 1, BLACK);
    draw_button(x + 6, by, 48, "PUT BACK");
    draw_button(x + 58, by, 60, "EMPTY TRASH");
}

static void trash_put_back(void);
static void ask_empty_trash(void);

static void click_trash(Window *wn, int cx, int cy)
{
    int x = wn->x, y = wn->y;
    int by = y + wn->h - NB_Y_FROM_BOTTOM;
    if (in_rect(cx, cy, x + 6, by, 48, NB_H)) { trash_put_back(); return; }
    if (in_rect(cx, cy, x + 58, by, 60, NB_H)) { ask_empty_trash(); return; }
    int ly = y + TITLE_H + 12;
    if (tr_n > TRW_ROWS && in_rect(cx, cy, x + wn->w - 12, ly, 10, 10)) { tr_scroll--; return; }
    if (tr_n > TRW_ROWS && in_rect(cx, cy, x + wn->w - 12, ly + TRW_ROWS * ROW_H - 10, 10, 10)) { tr_scroll++; return; }
    if (cy >= ly && cy < ly + TRW_ROWS * ROW_H) {
        int k = tr_scroll + (cy - ly) / ROW_H;
        tr_sel = k < tr_n ? k : -1;
    }
}

static void draw_arcade_body(const Window *wn);
static void draw_listen_body(const Window *wn);
static void draw_time_body(const Window *wn);
static void click_time(Window *wn, int cx, int cy);
static void draw_web_body(const Window *wn);
static void click_web(Window *wn, int cx, int cy);
static void web_type(char c);
static void web_open(void);
static void click_listen(Window *wn, int cx, int cy);
static void listen_scan(void);
static void click_arcade(Window *wn, int cx, int cy);
static void draw_settings_body(const Window *wn);
static void click_settings(Window *wn, int cx, int cy);
static void draw_about_body(const Window *wn);
static int ed_touched;
static int is_settings(const Window *wn) { return strcmp(wn->title, "SETTINGS") == 0; }
static int is_utilities(const Window *wn) { return strcmp(wn->title, "UTILITIES") == 0; }
static int is_calc(const Window *wn)      { return strcmp(wn->title, "CALCULATOR") == 0; }
static int is_paint(const Window *wn)     { return strcmp(wn->title, "PAINT") == 0; }
static void draw_utilities_body(const Window *wn);
static void click_utilities(Window *wn, int cx, int cy);
static void draw_calculator_body(const Window *wn);
static void click_calculator(Window *wn, int cx, int cy);
static void calc_key(char c);
static void draw_paint_body(const Window *wn);
static void click_paint(Window *wn, int cx, int cy);
static void paint_track(const Window *wn, int cx, int cy, int drawing);
static int is_about(const Window *wn)    { return strcmp(wn->title, "ABOUT") == 0; }
static int arc_view = 0;           // Arcade: 0 list, 1 tiles (ARCVIEW= in the settings file)
static int is_memos(const Window *wn)    { return strcmp(wn->title, "VOICE MEMOS") == 0; }
static int is_xfer(const Window *wn)     { return strcmp(wn->title, "FILE TRANSFER") == 0; }
static void draw_xfer_body(const Window *wn);
static void click_xfer(Window *wn, int cx, int cy);
static int xf_state = 0;           // File Transfer: 0 off, 1 waiting for Wi-Fi, 2 on, 3 failed
static void draw_memos_body(const Window *wn);
static void click_memos(Window *wn, int cx, int cy);
static void memo_scan(void);
static int memo_scanned = 0;       // 0 = read the folder again before drawing
static int rec_on = 0;             // the microphone is recording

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
static Window *open_window(const char *title)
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

static void open_text_file(const char *name)
{
    char path[PATH_LEN];
    path_in_cwd(path, sizeof(path), name);
    if (note_load(path))
        open_window("NOTEBOOK");
    else
        set_finder_msg(status_msg); // say why it didn't open
}

// ---------------------------------------------------------------- launcher staging
// Double-click an .nds in Drives: a box says what it is, and PLAY starts it
// the same way Arcade does (see nds_box_open below). Nothing in Notebook is
// touched.

static int nds_staged = 0;   // launch.c holds a program in staging, ready to go

static u32 rd32(const u8 *b, int off)
{
    return (u32)b[off] | ((u32)b[off + 1] << 8) |
           ((u32)b[off + 2] << 16) | ((u32)b[off + 3] << 24);
}

static void nds_box_open(const char *name);

// ---------------------------------------------------------------- launcher hand-off
// launch_go() does not return on success. While it runs, the white of both
// screens changes colour to show how far it got (see launch.h):
// red, yellow, green, cyan, blue, magenta. The colour it stops on is the step
// that failed.
static const char *launch_staged(void)
{
    if (!nds_staged) return "STAGE FIRST";
    music_stop();
    net_off();
    sound_stop_all();                 // the new program starts in silence
    pp_light(0);                      // and with PopPol's talk light off
    launch_result_t r = launch_go(NULL);
    soundEnable();                    // still here, so the launch failed
    return launch_result_str(r);
}

// ---------------------------------------------------------------- arcade
// Arcade lists the .nds files on the SD card and launches one with a
// double-click (or the PLAY button). Homebrew goes straight through our own
// launcher. Retail games are handed to nds-bootstrap, the same way TWiLight
// Menu++ does it: we write the game's path into sd:/_nds/nds-bootstrap.ini and
// launch nds-bootstrap itself. QUIT_PATH points back at the desktop, so
// quitting a game returns here.

#define ARC_MAX       300
#define ARC_PATH_LEN  260
#define ARC_NAME_LEN  64
#define ARC_KIND_APP  0
#define ARC_KIND_GAME 1
#define ARC_KIND_DSIWARE 2
#define ARC_KIND_UNKNOWN 3
#define ARC_KIND_GBA  4

// The two tabs at the top of the window
#define ARC_TAB_NDS 0
#define ARC_TAB_GBA 1

typedef struct {
    char name[ARC_NAME_LEN];   // file name without .nds
    char path[ARC_PATH_LEN];   // full path, "sd:/..."
    u8 kind;                   // ARC_KIND_*, worked out when first shown
} Game;

static void icache_clear(void);     // Arcade tiles' icon cache
static Game *games = NULL;          // .nds files (DS and DSi tab)
static int ngames = 0;
static Game *gbas = NULL;           // .gba files (GBA tab)
static int ngbas = 0;
static int arc_tab = ARC_TAB_NDS;
static Game *scan_list;             // where arc_add() puts what it finds
static int *scan_n;
static int arc_scanned = 0;
static int arc_scroll = 0;
static int arc_sel = -1;
static int arc_last_row = -1, arc_last_frame = -1000;
static char arc_msg[32] = "";
static int arc_msg_until = 0;
static int arcade_go = 0;           // main loop: start the hand-off
static char own_path[ARC_PATH_LEN] = "";   // where the desktop's .nds lives

// The top of the card, e.g. "sd:/". root_path is the folder the desktop was
// started from (libnds starts a program in its own folder), so it can't be
// used for card-wide paths like sd:/_nds/.
static char card_root[8] = "sd:/";
static void find_card_root(void)
{
    const char *src = own_path[0] ? own_path : root_path;
    const char *c = strstr(src, ":/");
    if (c && c - src > 0 && c - src < 5) {
        size_t n = (size_t)(c - src) + 2;
        memcpy(card_root, src, n);
        card_root[n] = 0;
    }
}

static void set_arc_msg(const char *s)
{
    clip_copy(arc_msg, sizeof(arc_msg), s, (int)sizeof(arc_msg) - 1);
    arc_msg_until = frame + 180;
}

static int str_ieq_n(const char *a, const char *b, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        char ca = a[i], cb = b[i];
        if (ca >= 'a' && ca <= 'z') ca -= 32;
        if (cb >= 'a' && cb <= 'z') cb -= 32;
        if (ca != cb) return 0;
        if (!ca) return 1;
    }
    return 1;
}

static int str_icmp(const char *a, const char *b)
{
    for (;; a++, b++) {
        char ca = *a, cb = *b;
        if (ca >= 'a' && ca <= 'z') ca -= 32;
        if (cb >= 'a' && cb <= 'z') cb -= 32;
        if (ca != cb || !ca) return (unsigned char)ca - (unsigned char)cb;
    }
}

// Files that are part of the system, not something to play.
static int arc_skip_file(const char *path, const char *name)
{
    if (own_path[0] && str_icmp(path, own_path) == 0) return 1;
    if (str_ieq_n(name, "nds-bootstrap", 13)) return 1;
    if (str_ieq_n(name, "boot.nds", 9)) return 1;
    return 0;
}

static void arc_add(const char *dir, const char *name)
{
    if (*scan_n >= ARC_MAX) return;
    Game *g = &scan_list[*scan_n];
    size_t dl = strlen(dir);
    const char *sep = (dl > 0 && dir[dl - 1] == '/') ? "" : "/";
    int n = snprintf(g->path, sizeof(g->path), "%s%s%s", dir, sep, name);
    if (n < 0 || n >= (int)sizeof(g->path)) return;   // path too long to launch
    if (arc_skip_file(g->path, name)) return;
    for (int i = 0; i < *scan_n; i++)
        if (str_icmp(scan_list[i].path, g->path) == 0) return;   // seen already
    size_t nl = strlen(name) - 4;                     // drop ".nds" / ".gba"
    if (nl >= sizeof(g->name)) nl = sizeof(g->name) - 1;
    memcpy(g->name, name, nl);
    g->name[nl] = 0;
    g->kind = (scan_list == gbas) ? ARC_KIND_GBA : 0xFF;   // .nds: not checked yet
    (*scan_n)++;
}

static int is_dsi_file(const char *name)
{
    size_t n = strlen(name);
    return n >= 5 && str_icmp(name + n - 4, ".dsi") == 0;
}

static int is_gba(const char *name)
{
    size_t n = strlen(name);
    return n >= 5 && str_icmp(name + n - 4, ".gba") == 0;
}

static void arc_scan_dir(const char *dir, int depth)
{
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) != NULL && *scan_n < ARC_MAX) {
        music_keepalive();
        const char *nm = e->d_name;
        if (nm[0] == '.') continue;
        if (e->d_type == DT_DIR) {
            // "_nds" holds TWiLight and nds-bootstrap themselves, "saves" holds saves
            if (depth <= 0 || nm[0] == '_' || str_icmp(nm, "saves") == 0) continue;
            char sub[ARC_PATH_LEN];
            size_t dl = strlen(dir);
            const char *sep = (dl > 0 && dir[dl - 1] == '/') ? "" : "/";
            int n = snprintf(sub, sizeof(sub), "%s%s%s", dir, sep, nm);
            if (n > 0 && n < (int)sizeof(sub))
                arc_scan_dir(sub, depth - 1);
        } else if (scan_list == gbas ? is_gba(nm) : (is_nds(nm) || is_dsi_file(nm))) {
            arc_add(dir, nm);
        }
    }
    closedir(d);
}

// alphabetical, ignoring case (insertion sort: small lists, rare runs)
static void arc_sort(Game *list, int n)
{
    for (int i = 1; i < n; i++) {
        Game t = list[i];
        int j = i - 1;
        while (j >= 0 && str_icmp(list[j].name, t.name) > 0) {
            list[j + 1] = list[j];
            j--;
        }
        list[j + 1] = t;
    }
}

static void arcade_scan(void)
{
    if (!games) games = calloc(ARC_MAX, sizeof(Game));
    if (!gbas) gbas = calloc(ARC_MAX, sizeof(Game));
    ngames = ngbas = 0;
    arc_scroll = 0;
    arc_sel = -1;
    arc_scanned = 1;
    icache_clear();
    if (!games || !gbas || !sd_ok) return;
    find_card_root();

    // TWiLight's usual folders first, then the root of the card (files only)
    static const char *const dirs[] = { "roms/nds", "roms/dsi", "nds", "games", "homebrew", "roms" };
    static const char *const gdirs[] = { "roms/gba", "gba", "roms" };
    char path[ARC_PATH_LEN];
    scan_list = games;
    scan_n = &ngames;
    for (unsigned i = 0; i < sizeof(dirs) / sizeof(dirs[0]); i++) {
        snprintf(path, sizeof(path), "%s%s", card_root, dirs[i]);
        arc_scan_dir(path, 2);
    }
    arc_scan_dir(card_root, 0);
    arc_sort(games, ngames);

    scan_list = gbas;
    scan_n = &ngbas;
    for (unsigned i = 0; i < sizeof(gdirs) / sizeof(gdirs[0]); i++) {
        snprintf(path, sizeof(path), "%s%s", card_root, gdirs[i]);
        arc_scan_dir(path, 2);
    }
    arc_scan_dir(card_root, 0);
    arc_sort(gbas, ngbas);
}

// the list the window shows now
static Game *arc_list(void) { return arc_tab == ARC_TAB_GBA ? gbas : games; }
static int arc_count(void)  { return arc_tab == ARC_TAB_GBA ? ngbas : ngames; }

// Retail games are built with Nintendo's SDK, whose ARM9 startup code begins
// by switching interrupts off: "mov r12, #0x04000000" then
// "str r12, [r12, #0x208]". Homebrew toolchains start differently. DSiWare
// has a title ID with the high word 0x00030004 (or 0x00030005/0x0003000F for
// system titles).
static u8 arc_kind_of(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return ARC_KIND_UNKNOWN;
    u8 h[0x240];
    size_t got = fread(h, 1, sizeof(h), f);
    if (got < 0x40) { fclose(f); return ARC_KIND_UNKNOWN; }

    u32 a9_off = rd32(h, 0x20), a9_ent = rd32(h, 0x24), a9_ram = rd32(h, 0x28);
    int sdk = 0;
    if (a9_ent >= a9_ram && a9_ent - a9_ram < 0x100000u) {
        u32 w[2] = { 0, 0 };
        if (fseek(f, (long)(a9_off + (a9_ent - a9_ram)), SEEK_SET) == 0 &&
            fread(w, 4, 2, f) == 2 && w[0] == 0xE3A0C301u && w[1] == 0xE58CC208u)
            sdk = 1;
    }
    // DSi homebrew often carries a DSiWare-style title ID too, so only an
    // SDK-built file counts as DSiWare.
    u8 kind = sdk ? ARC_KIND_GAME : ARC_KIND_APP;
    if (sdk && got >= 0x238 && (h[0x12] & 0x02)) {
        u32 tid_hi = rd32(h, 0x234);
        if (tid_hi == 0x00030004u || tid_hi == 0x00030005u || tid_hi == 0x0003000Fu)
            kind = ARC_KIND_DSIWARE;
    }
    fclose(f);
    return kind;
}

static u8 arc_kind(int i)
{
    Game *g = &arc_list()[i];
    if (g->kind == 0xFF) g->kind = arc_kind_of(g->path);
    return g->kind;
}

// ---- nds-bootstrap hand-off for retail games
// Is anything there by that name, file or folder? (fopen can't open a
// folder, so a folder used to look free and a rename onto it then failed.)
static int file_exists(const char *p)
{
    struct stat st;
    return stat(p, &st) == 0;
}

// Set "KEY = value" lines in sd:/_nds/nds-bootstrap.ini, keeping every other
// line (TWiLight's settings) as it was. Returns 0 on failure.
#define INI_MAX 16384
static int ini_set_keys(const char *ini_path, const char *const *keys,
                        const char *const *vals, int nkeys)
{
    char *in = malloc(INI_MAX), *out = malloc(INI_MAX + 4096);
    if (!in || !out) { free(in); free(out); return 0; }
    size_t n = 0;
    FILE *f = fopen(ini_path, "rb");
    if (f) {
        n = fread(in, 1, INI_MAX - 1, f);
        fclose(f);
    }
    in[n] = 0;
    if (n == 0) { strcpy(in, "[NDS-BOOTSTRAP]\n"); n = strlen(in); }

    int done[32] = { 0 };
    size_t o = 0;
    const char *p = in;
    while (*p) {
        const char *eol = strchr(p, '\n');
        size_t len = eol ? (size_t)(eol - p + 1) : strlen(p);
        // which key, if any, does this line set?
        const char *q = p;
        while (*q == ' ' || *q == '\t') q++;
        int hit = -1;
        for (int k = 0; k < nkeys; k++) {
            size_t kl = strlen(keys[k]);
            if (strncmp(q, keys[k], kl) == 0) {
                const char *r = q + kl;
                while (*r == ' ' || *r == '\t') r++;
                if (*r == '=') { hit = k; break; }
            }
        }
        if (hit >= 0 && !done[hit]) {
            o += snprintf(out + o, INI_MAX + 4096 - o, "%s = %s\n", keys[hit], vals[hit]);
            done[hit] = 1;
        } else if (hit < 0) {
            if (o + len >= INI_MAX + 4096) break;
            memcpy(out + o, p, len);
            o += len;
            if (!eol) out[o++] = '\n';
        }
        p += len;
    }
    for (int k = 0; k < nkeys; k++)
        if (!done[k])
            o += snprintf(out + o, INI_MAX + 4096 - o, "%s = %s\n", keys[k], vals[k]);

    int ok = 0;
    f = fopen(ini_path, "wb");
    if (f) {
        ok = fwrite(out, 1, o, f) == o;
        fclose(f);
    }
    free(in);
    free(out);
    return ok;
}

// ---- save sizes
// Most DS games keep their progress in 512 KB or less, and a save file that
// is bigger than the game needs works fine, so 512 KB is the default (as in
// TWiLight). These games need more; without enough room they can't save.
// Lists of 4-letter game codes (from the header at 0x0C), demos included.
static const char sav_1mb[] =
    "A2YJAZLEAZLJAZLKAZLPBKIEBKIJBKIPC6PEC6PJC6PPIMWEIMWJIMWPTC4JTFQJTPPJVAAE"
    "VANJVEBJVETPVOSJYBNDYBNEYBNFYBNJYBNP";
static const char sav_8mb[] =
    "A23EA26EA26PA27PA29EA29PA32EA36CA36EA36PA39EA43EA43PA45PA55EA57EA57PA58E"
    "A58PA59EA62PA63EA74PA76EA79PA85EA85PA95EAAREAEBEAIPEAIPPAJ2PALCPANDUATIE"
    "ATIJATIPAXBJAZDEBLXNBLXQBLYNBLYQBT4PBT4XCIOECM7ECPKPCPNPCQFJCQWHTDTEUAMA"
    "UXBPVAAJVAAKVAAVY23EY28EY28PY2FPY2JEY2JPY2MEY2WEY2WPY2YPY36EY49EY49PY4AP"
    "Y4CEY4CPY4GEY4GPY4IEY4REY4RPY4SEY4UEY4UPY4YEY52EY54PY56EY56XY5REY5RPY5RX"
    "Y5SEY5TEY5VEY5XPY5YEY6DEY6PPY6REY6SPY6UPY6XPY6ZFY6ZIY73EY7DEY7GPY7SEY7SP"
    "Y7YEY85ZY8CEY8CPY8FEY8KPY8PEY9HEY9JZYC5EYC5PYDLEYEWJYHUPYK6EYK6PYP3PYPUP";
static const char sav_16mb[] = "UOREUORJUORP";      // WarioWare D.I.Y.
static const char sav_64mb[] = "USKV";

static int code_in(const char *list, const char *code)
{
    for (const char *c = list; c[0]; c += 4)
        if (memcmp(c, code, 4) == 0) return 1;
    return 0;
}

// How big the save for this game should be.
static u32 arc_save_size(const char *rom)
{
    char code[4] = { 0 };
    FILE *f = fopen(rom, "rb");
    if (f) {
        if (fseek(f, 0x0C, SEEK_SET) != 0 || fread(code, 1, 4, f) != 4) memset(code, 0, 4);
        fclose(f);
    }
    if (code_in(sav_64mb, code)) return 64u << 20;
    if (code_in(sav_16mb, code)) return 16u << 20;
    if (code_in(sav_8mb, code))  return 8u << 20;
    if (code_in(sav_1mb, code))  return 1u << 20;
    return 512u << 10;
}

// <rom folder>/saves/<rom name>.sav, the same place TWiLight keeps saves, so
// progress carries over between the two. A missing save is created at the
// size the game needs (see above), filled with zeros. A save that is too
// small for its game (Arcade used to make every save 512 KB) is made longer;
// what is already in it is never changed, and a save is never shortened.
static int arc_prepare_save(const char *rom, char *sav, size_t savsz)
{
    const char *slash = strrchr(rom, '/');
    if (!slash) return 0;
    size_t dl = (size_t)(slash - rom);
    const char *base = slash + 1;
    size_t bl = strlen(base);
    if (bl > 4) bl -= 4;   // drop ".nds"
    char dir[ARC_PATH_LEN];
    if (snprintf(dir, sizeof(dir), "%.*s/saves", (int)dl, rom) >= (int)sizeof(dir)) return 0;
    mkdir(dir, 0777);
    if (snprintf(sav, savsz, "%s/%.*s.sav", dir, (int)bl, base) >= (int)savsz) return 0;

    u32 want = arc_save_size(rom);
    u32 have = 0;
    struct stat st;
    if (stat(sav, &st) == 0) have = (u32)st.st_size;
    if (have >= want) return 1;

    FILE *f = fopen(sav, have ? "r+b" : "wb");
    if (!f) return 0;
    if (have && fseek(f, 0, SEEK_END) != 0) { fclose(f); return 0; }
    static u8 zeros[4096];
    int ok = 1;
    for (u32 at = have; at < want && ok; at += sizeof(zeros)) {
        u32 n = want - at < sizeof(zeros) ? want - at : sizeof(zeros);
        ok = fwrite(zeros, 1, n, f) == n;
        if ((at & 0x3FFFF) == 0) music_keepalive();
    }
    fclose(f);
    return ok;
}

// ---- per-game options (Arcade > INFO), kept in sd:/_nds/dsi-desktop-games.txt
// as "cpu|vram|dsimode|language|path" lines. Games without a line use the
// defaults below, the same ones TWiLight Menu++ starts from.
typedef struct { s8 cpu, vram, dsi, lang; } GameOpts;
static const GameOpts opts_default = { 0, 0, 1, -1 };

static void opts_path(char *out, size_t n)
{
    find_card_root();
    snprintf(out, n, "%s_nds/dsi-desktop-games.txt", card_root);
}

static GameOpts opts_get(const char *game)
{
    GameOpts o = opts_default;
    char p[64], line[ARC_PATH_LEN + 32];
    opts_path(p, sizeof(p));
    FILE *f = fopen(p, "rb");
    if (!f) return o;
    while (fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\r\n")] = 0;
        int c, v, d, l, at = 0;
        if (sscanf(line, "%d|%d|%d|%d|%n", &c, &v, &d, &l, &at) == 4 && at > 0 &&
            str_icmp(line + at, game) == 0) {
            o.cpu = (s8)(c != 0); o.vram = (s8)(v != 0); o.dsi = (s8)(d != 0);
            o.lang = (s8)(l < -1 || l > 7 ? -1 : l);
            break;
        }
    }
    fclose(f);
    return o;
}

static void opts_set(const char *game, GameOpts o)
{
    char p[64], tmp[72];
    opts_path(p, sizeof(p));
    snprintf(tmp, sizeof(tmp), "%s.new", p);
    FILE *in = fopen(p, "rb"), *out = fopen(tmp, "wb");
    if (!out) { if (in) fclose(in); return; }
    char line[ARC_PATH_LEN + 32];
    if (in) {
        while (fgets(line, sizeof(line), in)) {
            int c, v, d, l, at = 0;
            char t[ARC_PATH_LEN + 32];
            snprintf(t, sizeof(t), "%s", line);
            t[strcspn(t, "\r\n")] = 0;
            if (sscanf(t, "%d|%d|%d|%d|%n", &c, &v, &d, &l, &at) == 4 && at > 0 &&
                str_icmp(t + at, game) == 0)
                continue;                          // replaced below
            fputs(line, out);
        }
        fclose(in);
    }
    fprintf(out, "%d|%d|%d|%d|%s\n", o.cpu, o.vram, o.dsi, o.lang, game);
    fclose(out);
    remove(p);
    rename(tmp, p);
}

static const char *const lang_names[8] = { "JAPANESE", "ENGLISH", "FRENCH", "GERMAN",
                                           "ITALIAN", "SPANISH", "CHINESE", "KOREAN" };

// ---- DSiWare from the SD card, through nds-bootstrap
// A DSiWare game keeps its data in up to three files next to its saves:
// .pub (public save), .prv (private save) and .bnr (banner save), the same
// names TWiLight uses. Public and private saves are small FAT12 disks, the
// way the DSi formats them. A missing one is made empty; an existing one is
// never touched.

static void wr16(u8 *b, int o, u32 v) { b[o] = (u8)v; b[o + 1] = (u8)(v >> 8); }
static void wr32(u8 *b, int o, u32 v) { wr16(b, o, v); wr16(b, o + 2, v >> 16); }

// An empty FAT12 file system of `size` bytes. The disk geometry is chosen so
// that sectors = sectors_per_track * heads * heads fills as much as fits,
// growing heads and sectors per track in turn.
static int make_fat12_image(const char *path, u32 size)
{
    if (size < 0x200 * 8) return 0;
    u32 maxsec = size / 0x200;
    u32 spt = 1, heads = 1, total = 1;
    for (;;) {
        if ((spt) * (heads + 1) * (heads + 1) <= maxsec) {
            heads++;
            total = spt * heads * heads;
        } else break;
        if ((spt + 1) * heads * heads <= maxsec) {
            spt++;
            total = spt * heads * heads;
        }
    }
    if ((spt + 1) * heads * heads <= maxsec) { spt++; total = spt * heads * heads; }

    u32 spc = total > 8192 ? 8 : total > 1024 ? 4 : 1;
    u32 root_ents = size < 0x8C000 ? 32 : 512;
    u32 clusters = (total + spc - 1) / spc;
    u32 fat_bytes = ((clusters + 2) * 3 + 1) / 2;
    u32 fat_secs = (fat_bytes + 0x1FF) / 0x200;

    static u8 sec[0x200];
    memset(sec, 0, sizeof(sec));
    sec[0] = 0xE9;                              // jump
    memcpy(sec + 3, "MSWIN4.1", 8);
    wr16(sec, 0x0B, 0x200);                     // bytes per sector
    sec[0x0D] = (u8)spc;
    wr16(sec, 0x0E, 1);                         // reserved sectors
    sec[0x10] = 2;                              // FATs
    wr16(sec, 0x11, root_ents);
    wr16(sec, 0x13, total);
    sec[0x15] = 0xF8;                           // media: fixed disk
    wr16(sec, 0x16, fat_secs);
    wr16(sec, 0x18, spt);
    wr16(sec, 0x1A, heads);
    sec[0x24] = 0x05;                           // drive number
    sec[0x26] = 0x29;                           // extended boot signature
    wr32(sec, 0x27, 0x12345678);                // volume id
    memcpy(sec + 0x2B, "VOLUMELABEL", 11);
    memcpy(sec + 0x36, "FAT12   ", 8);
    sec[0x1FE] = 0x55;
    sec[0x1FF] = 0xAA;

    FILE *f = fopen(path, "wb");
    if (!f) return 0;
    int ok = fwrite(sec, 1, 0x200, f) == 0x200;
    memset(sec, 0, sizeof(sec));
    for (u32 at = 0x200; at < size && ok; at += 0x200) {
        u32 s_no = at / 0x200;
        int fat_start = (s_no == 1 || s_no == 1 + fat_secs);
        if (fat_start) { sec[0] = 0xF8; sec[1] = 0xFF; sec[2] = 0xFF; }
        u32 n = size - at < 0x200 ? size - at : 0x200;
        ok = fwrite(sec, 1, n, f) == n;
        if (fat_start) { sec[0] = sec[1] = sec[2] = 0; }
        if ((at & 0xFFFF) == 0) music_keepalive();
    }
    fclose(f);
    return ok;
}

// <rom folder>/saves/<name><ext>
static int dsiware_save_path(const char *rom, const char *ext, char *out, size_t n)
{
    const char *slash = strrchr(rom, '/');
    if (!slash) return 0;
    const char *base = slash + 1;
    size_t bl = strlen(base);
    if (bl > 4) bl -= 4;
    char dir[ARC_PATH_LEN];
    if (snprintf(dir, sizeof(dir), "%.*s/saves", (int)(slash - rom), rom) >= (int)sizeof(dir)) return 0;
    mkdir(dir, 0777);
    return snprintf(out, n, "%s/%.*s%s", dir, (int)bl, base, ext) < (int)n;
}

static const char *nbs_path(char *out, size_t n)
{
    find_card_root();
    snprintf(out, n, "%s_nds/nds-bootstrap-release.nds", card_root);
    if (!file_exists(out)) snprintf(out, n, "%s_nds/nds-bootstrap-nightly.nds", card_root);
    return file_exists(out) ? out : NULL;
}

static void guess_own_path(void)
{
    if (own_path[0]) return;
    char guess[ARC_PATH_LEN];
    snprintf(guess, sizeof(guess), "%sdsi-desktop.nds", root_path);
    if (file_exists(guess)) clip_copy(own_path, sizeof(own_path), guess, (int)sizeof(own_path) - 1);
}

static const char *arc_start_dsiware(const Game *g)
{
    char nbs[ARC_PATH_LEN], ini[ARC_PATH_LEN];
    if (!nbs_path(nbs, sizeof(nbs))) return "NO NDS-BOOTSTRAP IN _NDS";
    snprintf(ini, sizeof(ini), "%s_nds/nds-bootstrap.ini", card_root);

    u8 h[0x240];
    FILE *f = fopen(g->path, "rb");
    if (!f) return "CAN'T OPEN GAME";
    size_t got = fread(h, 1, sizeof(h), f);
    fclose(f);
    if (got < sizeof(h)) return "BAD DSIWARE FILE";
    u32 pub = rd32(h, 0x238), prv = rd32(h, 0x23C);
    int bnr_save = (h[0x1BF] & 0x04) != 0;

    char pubp[ARC_PATH_LEN], prvp[ARC_PATH_LEN], bnrp[ARC_PATH_LEN];
    if (!dsiware_save_path(g->path, ".pub", pubp, sizeof(pubp)) ||
        !dsiware_save_path(g->path, ".prv", prvp, sizeof(prvp)) ||
        !dsiware_save_path(g->path, ".bnr", bnrp, sizeof(bnrp)))
        return "PATH TOO LONG";
    if (pub && !file_exists(pubp) && !make_fat12_image(pubp, pub)) return "SAVE FILE FAILED";
    if (prv && !file_exists(prvp) && !make_fat12_image(prvp, prv)) return "SAVE FILE FAILED";
    if (bnr_save && !file_exists(bnrp)) {
        FILE *b = fopen(bnrp, "wb");
        if (!b) return "SAVE FILE FAILED";
        static u8 zero[0x400];
        memset(zero, 0, sizeof(zero));
        zero[0] = 0x03; zero[1] = 0x01;          // banner version 0x0103 (DSi)
        int ok = 1;
        for (int i = 0; i < 0x4000 / 0x400 && ok; i++) {
            ok = fwrite(zero, 1, sizeof(zero), b) == sizeof(zero);
            zero[0] = zero[1] = 0;
        }
        fclose(b);
        if (!ok) return "SAVE FILE FAILED";
    }

    guess_own_path();
    GameOpts o = opts_get(g->path);
    char lang[8];
    snprintf(lang, sizeof(lang), "%d", o.lang);
    const char *keys[] = { "NDS_PATH", "APP_PATH", "SAV_PATH", "PRV_PATH", "BNR_PATH",
                           "MANUAL_PATH", "HOMEBREW_ARG", "LANGUAGE", "DSI_MODE", "BOOST_CPU",
                           "BOOST_VRAM", "DONOR_SDK_VER", "PATCH_MPU_REGION", "PATCH_MPU_SIZE",
                           "DSIWARE_SLOT1_MODE", "GAME_SOFT_RESET", "QUIT_PATH" };
    const char *vals[] = { g->path, g->path, pubp, prvp, bnrp,
                           "", "", lang, "1", "1",
                           "1", "5", "0", "0",
                           "0", "1", own_path };
    int nk = own_path[0] ? 17 : 16;
    if (!ini_set_keys(ini, keys, vals, nk)) return "INI WRITE FAILED";

    launch_result_t r = launch_stage(nbs);
    if (r != LAUNCH_OK) return launch_result_str(r);
    return NULL;
}

static const char *arc_start_retail(const Game *g)
{
    char nbs[ARC_PATH_LEN], ini[ARC_PATH_LEN], sav[ARC_PATH_LEN];
    find_card_root();
    snprintf(nbs, sizeof(nbs), "%s_nds/nds-bootstrap-release.nds", card_root);
    if (!file_exists(nbs))
        snprintf(nbs, sizeof(nbs), "%s_nds/nds-bootstrap-nightly.nds", card_root);
    if (!file_exists(nbs)) return "NO NDS-BOOTSTRAP IN _NDS";
    snprintf(ini, sizeof(ini), "%s_nds/nds-bootstrap.ini", card_root);

    if (!arc_prepare_save(g->path, sav, sizeof(sav))) return "SAVE FILE FAILED";

    // Per-game settings TWiLight may have left from the last game go back to
    // their automatic values. QUIT_PATH is only set when we know our path.
    // Where "Quit Game" in nds-bootstrap's in-game menu goes. If the loader
    // didn't tell us our own path, guess the usual file name in our folder.
    if (!own_path[0]) {
        char guess[ARC_PATH_LEN];
        snprintf(guess, sizeof(guess), "%sdsi-desktop.nds", root_path);
        if (file_exists(guess)) clip_copy(own_path, sizeof(own_path), guess, (int)sizeof(own_path) - 1);
    }

    GameOpts o = opts_get(g->path);
    char lang[8];
    snprintf(lang, sizeof(lang), "%d", o.lang);
    const char *keys[] = { "NDS_PATH", "SAV_PATH", "DONOR_SDK_VER",
                           "PATCH_MPU_REGION", "PATCH_MPU_SIZE", "MANUAL_PATH",
                           "HOMEBREW_ARG", "LANGUAGE", "DSI_MODE", "BOOST_CPU",
                           "BOOST_VRAM", "QUIT_PATH" };
    const char *vals[] = { g->path, sav, "0", "0", "0", "", "", lang,
                           o.dsi ? "1" : "0", o.cpu ? "1" : "0", o.vram ? "1" : "0", own_path };
    int nk = own_path[0] ? 12 : 11;
    if (!ini_set_keys(ini, keys, vals, nk)) return "INI WRITE FAILED";

    launch_result_t r = launch_stage(nbs);
    if (r != LAUNCH_OK) return launch_result_str(r);
    return NULL;
}

// ---- GBA games
// A DSi has no GBA slot, so GBA games run in an emulator, found where
// TWiLight Menu++ keeps it:
//  - GBARunner3, if it is installed, started with the game as argv[1];
//  - otherwise GBARunner2 for the DSi, started through nds-bootstrap-hb with
//    the game as HOMEBREW_ARG (TWiLight's own way). GBARunner2 needs the GBA
//    BIOS as bios.bin at the top of the card, in gba/ or in _gba/.
static const char *arc_find(char *out, size_t n, const char *const *names, int count)
{
    for (int i = 0; i < count; i++) {
        snprintf(out, n, "%s%s", card_root, names[i]);
        if (file_exists(out)) return out;
    }
    return NULL;
}

// GBARunner2 only opens bios.bin at the top of the card, in gba/ or in _gba/.
// A BIOS dump is often named something else (gba_bios.bin, GBA BIOS.bin, or
// bios.bin.bin when Windows hides extensions), so look for any 16 KB .bin
// file with "bios" in its name in those folders (and roms/gba) and copy it
// to sd:/bios.bin.
#define GBA_BIOS_SIZE 16384
static long file_size(const char *p)
{
    struct stat st;
    return stat(p, &st) == 0 ? (long)st.st_size : -1;
}

static int str_icontains(const char *s, const char *w)
{
    size_t n = strlen(w);
    for (; *s; s++)
        if (str_ieq_n(s, w, n)) return 1;
    return 0;
}

static int copy_file(const char *from, const char *to)
{
    FILE *in = fopen(from, "rb");
    if (!in) return 0;
    FILE *out = fopen(to, "wb");
    if (!out) { fclose(in); return 0; }
    char buf[2048];
    size_t n;
    int ok = 1;
    while ((n = fread(buf, 1, sizeof(buf), in)) > 0)
        if (fwrite(buf, 1, n, out) != n) { ok = 0; break; }
    fclose(in);
    if (fclose(out) != 0) ok = 0;
    return ok;
}

static const char *arc_find_bios(char *out, size_t n)
{
    static const char *const dirs[] = { "", "gba/", "_gba/", "roms/gba/" };
    int wrong_size = 0;
    for (int i = 0; i < 3; i++) {     // where GBARunner2 itself looks
        snprintf(out, n, "%s%sbios.bin", card_root, dirs[i]);
        long sz = file_size(out);
        if (sz == GBA_BIOS_SIZE) return NULL;
        if (sz >= 0) wrong_size = 1;
    }
    for (int i = 0; i < 4; i++) {
        char dir[ARC_PATH_LEN];
        snprintf(dir, sizeof(dir), "%s%s", card_root, dirs[i]);
        DIR *d = opendir(dir);
        if (!d) continue;
        struct dirent *e;
        while ((e = readdir(d)) != NULL) {
            const char *nm = e->d_name;
            size_t l = strlen(nm);
            if (e->d_type == DT_DIR || l < 5 || !str_icontains(nm, "bios")) continue;
            if (str_icmp(nm + l - 4, ".bin") != 0 && str_icmp(nm + l - 4, ".gba") != 0) continue;
            char src[ARC_PATH_LEN];
            if (snprintf(src, sizeof(src), "%s%s", dir, nm) >= (int)sizeof(src)) continue;
            if (file_size(src) != GBA_BIOS_SIZE) { wrong_size = 1; continue; }
            closedir(d);
            snprintf(out, n, "%sbios.bin", card_root);
            if (file_size(out) >= 0) return "BIOS.BIN IS NOT 16 KB";   // don't overwrite
            return copy_file(src, out) ? NULL : "COULDN'T COPY THE BIOS";
        }
        closedir(d);
    }
    return wrong_size ? "BIOS FILE IS NOT 16 KB" : "NEEDS GBA BIOS.BIN";
}

static const char *arc_start_gba(const Game *g)
{
    char emu[ARC_PATH_LEN], nbs[ARC_PATH_LEN], ini[ARC_PATH_LEN], bios[ARC_PATH_LEN];
    find_card_root();

    static const char *const gbar3[] = { "_nds/TWiLightMenu/emulators/GBARunner3.nds" };
    if (arc_find(emu, sizeof(emu), gbar3, 1)) {
        launch_result_t r = launch_stage_arg(emu, g->path);
        return r == LAUNCH_OK ? NULL : launch_result_str(r);
    }

    static const char *const gbar2[] = { "_nds/GBARunner2_arm7dldi_dsi.nds",
                                         "_nds/GBARunner2_arm7dldi_nodsp_dsi.nds" };
    if (!arc_find(emu, sizeof(emu), gbar2, 2)) return "NO GBARUNNER IN _NDS";
    const char *berr = arc_find_bios(bios, sizeof(bios));
    if (berr) return berr;
    static const char *const hb[] = { "_nds/nds-bootstrap-hb-release.nds",
                                      "_nds/nds-bootstrap-hb-nightly.nds" };
    if (!arc_find(nbs, sizeof(nbs), hb, 2)) return "NO NDS-BOOTSTRAP-HB";

    snprintf(ini, sizeof(ini), "%s_nds/nds-bootstrap.ini", card_root);
    const char *keys[] = { "NDS_PATH", "HOMEBREW_ARG", "RAM_DRIVE_PATH",
                           "DSI_MODE", "BOOST_CPU", "BOOST_VRAM" };
    const char *vals[] = { emu, g->path, "", "0", "1", "0" };
    if (!ini_set_keys(ini, keys, vals, 6)) return "INI WRITE FAILED";

    launch_result_t r = launch_stage_arg(nbs, g->path);
    return r == LAUNCH_OK ? NULL : launch_result_str(r);
}

// Stage a game or app and ask the main loop to hand off to it. Returns NULL
// when it's on its way, or a short reason it can't start.
static const char *arc_play_game(Game *g, u8 k)
{
    const char *err = NULL;
    nds_staged = 0;
    if (k == ARC_KIND_GBA) {
        err = arc_start_gba(g);
    } else if (k == ARC_KIND_DSIWARE) {
        err = arc_start_dsiware(g);
    } else if (k == ARC_KIND_GAME) {
        err = arc_start_retail(g);
    } else {
        launch_result_t r = launch_stage(g->path);
        if (r != LAUNCH_OK) err = launch_result_str(r);
    }
    if (err) return err;
    nds_staged = 1;
    spaces_note_game(g->name, g->path);
    prof_add("play.count", 1);
    arcade_go = 1;
    return NULL;
}

// Stage entry i of the list shown and ask the main loop to hand off to it.
static void arcade_play(int i)
{
    if (i < 0 || i >= arc_count()) return;
    const char *err = arc_play_game(&arc_list()[i], arc_kind(i));
    if (err) { set_arc_msg(err); sound_beep(); return; }
    set_arc_msg("STARTING...");
}

// ---- Arcade window
#define AB_PLAY_W 30
#define ARC_TAB_W 40
#define ARC_TAB_X(t) (4 + (t) * (ARC_TAB_W - 1))
static int arc_list_y(const Window *wn) { return wn->y + TITLE_H + 12; }
static int arc_rows(const Window *wn)   { return (wn->h - TITLE_H - 12 - 16) / ROW_H; }

static void arc_clamp_scroll(const Window *wn)
{
    int max = arc_count() - arc_rows(wn);
    if (max < 0) max = 0;
    if (arc_scroll > max) arc_scroll = max;
    if (arc_scroll < 0) arc_scroll = 0;
}

static void draw_small_cart_icon(int x, int y, int game, u8 fg, u8 bg)
{
    if (game == 2) {     // a GBA cartridge: wide, with a ridge on top
        rect(x, y + 1, 8, 5, fg);
        rect(x + 1, y + 2, 6, 3, bg);
        rect(x + 1, y, 6, 1, fg);
        rect(x + 2, y + 3, 4, 1, fg);
    } else if (game) {   // a game card with a notch          // a game card with a notch
        rect(x, y, 7, 6, fg);
        rect(x + 1, y + 1, 5, 4, bg);
        rect(x + 5, y, 2, 1, bg);
        rect(x + 2, y + 2, 3, 1, fg);
    } else {             // an app: a small window
        rect(x, y, 7, 6, fg);
        rect(x + 1, y + 2, 5, 3, bg);
    }
}

// ---- INFO: the selected game's icon, title and options
#define ICON_PAL 16                  // top-screen palette entries 16..31
static int arc_info = 0;             // the INFO view is showing
static int info_idx = -1;            // which game it was read for
static u8 info_icon[32 * 32];        // palette indexes 0..15
static int info_has_icon = 0;
static char info_title[3][40];
static char info_code[5];
static GameOpts info_opts;

static void info_load(int i)
{
    Game *g = &arc_list()[i];
    info_idx = i;
    info_has_icon = 0;
    memset(info_title, 0, sizeof(info_title));
    clip_copy(info_title[0], sizeof(info_title[0]), g->name, 36);
    info_code[0] = 0;
    info_opts = opts_get(g->path);
    FILE *f = fopen(g->path, "rb");
    if (!f) return;
    u8 h[0x70];
    if (fread(h, 1, sizeof(h), f) == sizeof(h)) {
        memcpy(info_code, h + 0x0C, 4);
        info_code[4] = 0;
        for (int c = 0; c < 4; c++) if (info_code[c] < 32 || info_code[c] > 126) info_code[c] = '?';
        u32 bo = rd32(h, 0x68);
        static u8 b[0x440];
        if (bo && fseek(f, (long)bo, SEEK_SET) == 0 && fread(b, 1, sizeof(b), f) == sizeof(b)) {
            // 32x32 icon: 4x4 tiles of 8x8, 4 bits a pixel, then 16 colours
            for (int ty = 0; ty < 4; ty++)
                for (int tx = 0; tx < 4; tx++)
                    for (int py = 0; py < 8; py++)
                        for (int px = 0; px < 8; px++) {
                            u8 v = b[0x20 + (ty * 4 + tx) * 32 + py * 4 + px / 2];
                            info_icon[(ty * 8 + py) * 32 + tx * 8 + px] = (px & 1) ? v >> 4 : v & 15;
                        }
            for (int c = 0; c < 16; c++)
                BG_PALETTE[ICON_PAL + c] = b[0x220 + c * 2] | (b[0x221 + c * 2] << 8);
            info_has_icon = 1;
            // English title (up to three lines)
            int line = 0, o = 0;
            for (int c = 0; c < 128 && line < 3; c++) {
                u16 ch = b[0x340 + c * 2] | (b[0x341 + c * 2] << 8);
                if (!ch) break;
                if (ch == '\n') { info_title[line][o] = 0; line++; o = 0; continue; }
                if (o < 36) {
                    if (ch >= 'a' && ch <= 'z') ch -= 32;
                    info_title[line][o++] = (ch >= 32 && ch < 127) ? (char)ch : '?';
                }
            }
            if (line < 3) info_title[line][o] = 0;
        }
    }
    fclose(f);
}

#define AI_ROW(i) (TITLE_H + 50 + (i) * 12)
#define AI_BTN_X 90
#define AI_BTN_W 70

static void draw_arcade_info(const Window *wn)
{
    int x = wn->x, y = wn->y;
    char buf[48];
    if (info_has_icon) {
        for (int py = 0; py < 32; py++)
            for (int px = 0; px < 32; px++) {
                u8 v = info_icon[py * 32 + px];
                rect(x + 6 + px, y + TITLE_H + 6 + py, 1, 1, v ? ICON_PAL + v : WHITE);
            }
    } else {
        frame_rect(x + 6, y + TITLE_H + 6, 32, 32, BLACK);
    }
    for (int l = 0; l < 3; l++) text(x + 44, y + TITLE_H + 6 + l * 8, info_title[l], BLACK);
    u8 k = arc_kind(info_idx);
    snprintf(buf, sizeof(buf), "%s  %s", info_code[0] ? info_code : "",
             k == ARC_KIND_DSIWARE ? "DSIWARE" : k == ARC_KIND_GAME ? "DS GAME" : "HOMEBREW");
    text(x + 44, y + TITLE_H + 32, buf, BLACK);
    rect(x, y + TITLE_H + 42, wn->w, 1, BLACK);

    if (k == ARC_KIND_GAME) {
        text(x + 8, y + AI_ROW(0) + 2, "CPU SPEED", BLACK);
        draw_button(x + AI_BTN_X, y + AI_ROW(0), AI_BTN_W, info_opts.cpu ? "FAST (133 MHZ)" : "NORMAL");
        text(x + 8, y + AI_ROW(1) + 2, "VRAM BOOST", BLACK);
        draw_button(x + AI_BTN_X, y + AI_ROW(1), AI_BTN_W, info_opts.vram ? "ON" : "OFF");
        text(x + 8, y + AI_ROW(2) + 2, "DSI MODE", BLACK);
        draw_button(x + AI_BTN_X, y + AI_ROW(2), AI_BTN_W, info_opts.dsi ? "ON" : "OFF (DS ONLY)");
    } else if (k == ARC_KIND_DSIWARE) {
        text(x + 8, y + AI_ROW(0) + 2, "DSIWARE ALWAYS RUNS FAST, IN DSI MODE.", BLACK);
        text(x + 8, y + AI_ROW(1) + 2, "SAVES: .PUB/.PRV IN THE SAVES FOLDER.", BLACK);
    } else {
        text(x + 8, y + AI_ROW(0) + 2, "HOMEBREW STARTS DIRECTLY:", BLACK);
        text(x + 8, y + AI_ROW(1) + 2, "NO OPTIONS NEEDED.", BLACK);
    }
    if (k == ARC_KIND_GAME || k == ARC_KIND_DSIWARE) {
        text(x + 8, y + AI_ROW(3) + 2, "LANGUAGE", BLACK);
        draw_button(x + AI_BTN_X, y + AI_ROW(3), AI_BTN_W,
                    info_opts.lang < 0 ? "SAME AS DSI" : lang_names[info_opts.lang & 7]);
    }
    int by = wn->y + wn->h - NB_Y_FROM_BOTTOM;
    rect(x, by - 3, wn->w, 1, BLACK);
    draw_button(x + 6, by, AB_PLAY_W, "PLAY");
    draw_button(x + 6 + AB_PLAY_W + 4, by, 30, "BACK");
}

static void click_arcade_info(Window *wn, int cx, int cy)
{
    int x = wn->x, y = wn->y;
    int by = wn->y + wn->h - NB_Y_FROM_BOTTOM;
    if (in_rect(cx, cy, x + 6, by, AB_PLAY_W, NB_H)) { arc_info = 0; arcade_play(info_idx); return; }
    if (in_rect(cx, cy, x + 6 + AB_PLAY_W + 4, by, 30, NB_H)) { arc_info = 0; return; }
    u8 k = arc_kind(info_idx);
    GameOpts o = info_opts;
    if (k == ARC_KIND_GAME && in_rect(cx, cy, x + AI_BTN_X, y + AI_ROW(0), AI_BTN_W, NB_H)) o.cpu = !o.cpu;
    else if (k == ARC_KIND_GAME && in_rect(cx, cy, x + AI_BTN_X, y + AI_ROW(1), AI_BTN_W, NB_H)) o.vram = !o.vram;
    else if (k == ARC_KIND_GAME && in_rect(cx, cy, x + AI_BTN_X, y + AI_ROW(2), AI_BTN_W, NB_H)) o.dsi = !o.dsi;
    else if ((k == ARC_KIND_GAME || k == ARC_KIND_DSIWARE) &&
             in_rect(cx, cy, x + AI_BTN_X, y + AI_ROW(3), AI_BTN_W, NB_H))
        o.lang = (s8)(o.lang >= 5 ? -1 : o.lang + 1);      // console, then JP..ES
    else return;
    info_opts = o;
    opts_set(arc_list()[info_idx].path, o);
    sound_tick();
}

// ---- Arcade tiles: big icons in a row, like a games console's home screen
// Each DS/DSi game's own 32x32 icon and title come from the banner inside
// the .nds file. GBA games carry no icon, so they get a drawn cartridge with
// their initials. Icons are matched to the top screen's 216-colour cube, so
// any number of them can show at once. A few are kept in memory.

static u8 photo_px(u32 c, int x, int y);
static void settings_save(void);

#define IC_N 16
typedef struct {
    int tab, idx;                    // which game (-1 = empty slot)
    u8 has;                          // 1 = it has an icon
    u8 px[32 * 32];                  // 0..15, 0 = see-through
    u32 rgb[16];
    char title[40];                  // first line of the banner title, or ""
    char code[5];
} IconCache;
static IconCache *icache = NULL;
static int ic_next = 0;

static void icache_clear(void)
{
    if (!icache) return;
    for (int i = 0; i < IC_N; i++) icache[i].idx = -1;
}

static IconCache *icon_get(int i)
{
    if (!icache) {
        icache = malloc(IC_N * sizeof(IconCache));
        if (!icache) return NULL;
        icache_clear();
    }
    for (int k = 0; k < IC_N; k++)
        if (icache[k].idx == i && icache[k].tab == arc_tab) return &icache[k];
    IconCache *c = &icache[ic_next];
    ic_next = (ic_next + 1) % IC_N;
    c->tab = arc_tab;
    c->idx = i;
    c->has = 0;
    c->title[0] = 0;
    c->code[0] = 0;
    Game *g = &arc_list()[i];
    FILE *f = fopen(g->path, "rb");
    if (!f) return c;
    static u8 h[0xB0];
    if (fread(h, 1, sizeof(h), f) == sizeof(h)) {
        if (arc_tab == ARC_TAB_GBA) {
            memcpy(c->code, h + 0xAC, 4);
        } else {
            memcpy(c->code, h + 0x0C, 4);
            u32 bo = rd32(h, 0x68);
            static u8 b[0x440];
            if (bo && fseek(f, (long)bo, SEEK_SET) == 0 && fread(b, 1, sizeof(b), f) == sizeof(b)) {
                for (int ty = 0; ty < 4; ty++)
                    for (int tx = 0; tx < 4; tx++)
                        for (int py = 0; py < 8; py++)
                            for (int px = 0; px < 8; px++) {
                                u8 v = b[0x20 + (ty * 4 + tx) * 32 + py * 4 + px / 2];
                                c->px[(ty * 8 + py) * 32 + tx * 8 + px] = (px & 1) ? v >> 4 : v & 15;
                            }
                for (int k = 0; k < 16; k++) {
                    u16 v = b[0x220 + k * 2] | (b[0x221 + k * 2] << 8);
                    int r = (v & 31) * 255 / 31, gg = ((v >> 5) & 31) * 255 / 31, bl = ((v >> 10) & 31) * 255 / 31;
                    c->rgb[k] = (u32)(r << 16 | gg << 8 | bl);
                }
                c->has = 1;
                int o = 0;
                for (int k = 0; k < 128 && o < 38; k++) {
                    u16 ch = b[0x340 + k * 2] | (b[0x341 + k * 2] << 8);
                    if (!ch || ch == '\n') break;
                    if (ch >= 'a' && ch <= 'z') ch -= 32;
                    c->title[o++] = (ch >= 32 && ch < 127) ? (char)ch : '?';
                }
                c->title[o] = 0;
            }
        }
        for (int k = 0; k < 4; k++) if (c->code[k] < 32 || c->code[k] > 126) c->code[k] = 0;
        c->code[4] = 0;
    }
    fclose(f);
    return c;
}

static u8 icon_colour(u32 rgb, int x, int y)
{
    if (!colour_ui()) return photo_px(rgb, x, y);
    int r = (int)((rgb >> 16) & 255), g = (int)((rgb >> 8) & 255), b = (int)(rgb & 255);
    return (u8)(CUBE0 + ((r * 5 + 127) / 255) * 36 + ((g * 5 + 127) / 255) * 6 + (b * 5 + 127) / 255);
}

// The icon at 2x (64 x 64).
static void draw_game_icon(const IconCache *c, int x, int y, u8 bg)
{
    u8 map[16];
    if (colour_ui()) for (int k = 0; k < 16; k++) map[k] = icon_colour(c->rgb[k], 0, 0);
    for (int iy = 0; iy < 32; iy++)
        for (int ix = 0; ix < 32; ix++) {
            u8 v = c->px[iy * 32 + ix];
            if (!v) { rect(x + ix * 2, y + iy * 2, 2, 2, bg); continue; }
            if (colour_ui()) rect(x + ix * 2, y + iy * 2, 2, 2, map[v]);
            else
                for (int k = 0; k < 4; k++)
                    px(x + ix * 2 + (k & 1), y + iy * 2 + (k >> 1),
                       icon_colour(c->rgb[v], ix * 2 + (k & 1), iy * 2 + (k >> 1)));
        }
}

// No icon: a big drawn cartridge (GBA) or card/window (others) with initials.
static void draw_plain_tile(const Game *g, u8 kind, int x, int y)
{
    static const u8 fills[5] = { GOLD, CORAL, MINT, HI, SILVER };
    u32 hsh = 5381;
    for (const char *s = g->name; *s; s++) hsh = hsh * 33 + (u8)*s;
    u8 fill = colour_ui() ? fills[hsh % 5] : WHITE;
    if (kind == ARC_KIND_GBA) {
        rect(x + 4, y + 14, 56, 40, BLACK);
        rect(x + 6, y + 16, 52, 36, fill);
        rect(x + 10, y + 10, 44, 6, BLACK);
        rect(x + 12, y + 20, 40, 18, WHITE);
        frame_rect(x + 12, y + 20, 40, 18, BLACK);
    } else {
        rect(x + 10, y + 6, 44, 52, BLACK);
        rect(x + 12, y + 8, 40, 48, fill);
        rect(x + 44, y + 6, 10, 4, WHITE);
        rect(x + 16, y + 20, 32, 18, WHITE);
        frame_rect(x + 16, y + 20, 32, 18, BLACK);
    }
    char ini[3] = { 0, 0, 0 };
    int n = 0;
    for (const char *s = g->name; *s && n < 2; s++)
        if (isalnum((unsigned char)*s) && (s == g->name || s[-1] == ' ' || s[-1] == '_' || s[-1] == '-'))
            ini[n++] = (char)toupper((unsigned char)*s);
    if (n == 0) ini[0] = '?';
    text_s(x + 32 - text_w_s(ini, 2) / 2, kind == ARC_KIND_GBA ? y + 23 : y + 23, ini, BLACK, 2);
}

#define AT_SIZE 64
#define AT_STEP 76
#define AT_Y(wn) ((wn)->y + TITLE_H + 20)
static int at_visible(const Window *wn) { return (wn->w - 12) / AT_STEP; }
static int at_x0(const Window *wn)
{
    int v = at_visible(wn);
    return wn->x + (wn->w - (v * AT_STEP - (AT_STEP - AT_SIZE))) / 2;
}

static void at_keep_visible(const Window *wn)
{
    int v = at_visible(wn), n = arc_count();
    if (arc_sel < 0 && n > 0) arc_sel = 0;
    if (arc_sel >= n) arc_sel = n - 1;
    if (arc_sel < arc_scroll) arc_scroll = arc_sel;
    if (arc_sel >= arc_scroll + v) arc_scroll = arc_sel - v + 1;
    if (arc_scroll > n - v) arc_scroll = n - v;
    if (arc_scroll < 0) arc_scroll = 0;
}

static void arc_set_view(Window *wn, int v)
{
    arc_view = v;
    if (v) { wn->x = 0; wn->y = MENU_H; wn->w = W; wn->h = H - MENU_H; at_keep_visible(wn); }
    else { wn->x = 34; wn->y = 30; wn->w = 190; wn->h = 140; arc_clamp_scroll(wn); }
    settings_save();
}

#define AT_BTN_Y(wn) ((wn)->y + (wn)->h - NB_Y_FROM_BOTTOM)
static const struct { int dx, w; const char *label; } at_btns[5] = {
    { 6, 30, "PLAY" }, { 40, 26, "INFO" }, { 70, 40, "REFRESH" }, { 114, 30, "LIST" },
};

static void draw_arcade_tiles(const Window *wn, int ngot)
{
    int x = wn->x, w = wn->w;
    at_keep_visible(wn);
    int ty = AT_Y(wn), x0 = at_x0(wn), v = at_visible(wn);
    Game *list = arc_list();
    // edge hints: more games either side
    if (arc_scroll > 0) text(x + 3, ty + AT_SIZE / 2 - 3, "<", BLACK);
    if (arc_scroll + v < ngot) text(x + w - 7, ty + AT_SIZE / 2 - 3, ">", BLACK);
    for (int i = 0; i < v && arc_scroll + i < ngot; i++) {
        int idx = arc_scroll + i, tx = x0 + i * AT_STEP;
        int sel = idx == arc_sel;
        if (sel) {                             // a thick outline, like a console's cursor
            u8 c = colour_ui() ? HI : BLACK;
            rect(tx - 5, ty - 5, AT_SIZE + 10, AT_SIZE + 10, c);
            rect(tx - 2, ty - 2, AT_SIZE + 4, AT_SIZE + 4, WHITE);
        }
        rect(tx - 1, ty - 1, AT_SIZE + 2, AT_SIZE + 2, BLACK);
        rect(tx, ty, AT_SIZE, AT_SIZE, WHITE);
        IconCache *c = icon_get(idx);
        u8 k = arc_kind(idx);
        if (c && c->has) draw_game_icon(c, tx, ty, WHITE);
        else draw_plain_tile(&list[idx], k, tx, ty);
    }
    // the chosen game's name, big, then what it is
    if (arc_sel >= 0 && arc_sel < ngot) {
        IconCache *c = icon_get(arc_sel);
        char nm[48];
        const char *src = (c && c->title[0]) ? c->title : list[arc_sel].name;
        clip_copy(nm, sizeof(nm), src, (w - 12) / 8);
        for (char *p = nm; *p; p++) if (*p >= 'a' && *p <= 'z') *p -= 32;
        int ny = ty + AT_SIZE + 12;
        text_s(x + (w - text_w_s(nm, 2)) / 2, ny, nm, BLACK, 2);
        u8 k = arc_kind(arc_sel);
        char sub[64];
        snprintf(sub, sizeof(sub), "%s%s%s   %d OF %d",
                 k == ARC_KIND_GBA ? "GBA GAME" : k == ARC_KIND_GAME ? "DS GAME" :
                 k == ARC_KIND_DSIWARE ? "DSIWARE" : "HOMEBREW",
                 c && c->code[0] ? "  " : "", c ? c->code : "", arc_sel + 1, ngot);
        text(x + (w - text_w(sub)) / 2, ny + 20, sub, BLACK);
    }
    int by = AT_BTN_Y(wn);
    rect(x, by - 3, w, 1, BLACK);
    for (int b = 0; b < 4; b++) {
        if (b == 1 && arc_tab != ARC_TAB_NDS) continue;
        draw_button(x + at_btns[b].dx, by, at_btns[b].w, at_btns[b].label);
    }
    text(x + w - 6 - text_w("Y/B: MOVE  TAP TWICE: PLAY"), by + 2, "Y/B: MOVE  TAP TWICE: PLAY", BLACK);
}

static void click_arcade_tiles(Window *wn, int cx, int cy)
{
    int by = AT_BTN_Y(wn);
    for (int b = 0; b < 4; b++)
        if (in_rect(cx, cy, wn->x + at_btns[b].dx, by, at_btns[b].w, NB_H)) {
            if (b == 0) { if (arc_sel >= 0) arcade_play(arc_sel); else set_arc_msg("PICK ONE FIRST"); }
            else if (b == 1 && arc_tab == ARC_TAB_NDS) {
                if (arc_sel >= 0 && arc_sel < arc_count()) { info_load(arc_sel); arc_info = 1; }
            } else if (b == 2) { arcade_scan(); icache_clear(); set_arc_msg("REFRESHED"); }
            else if (b == 3) arc_set_view(wn, 0);
            return;
        }
    int ty = AT_Y(wn), x0 = at_x0(wn), v = at_visible(wn);
    if (cy >= ty - 5 && cy < ty + AT_SIZE + 5) {
        if (cx < x0 - 4 && arc_scroll > 0) { arc_sel = arc_scroll - 1; sound_tick(); return; }
        if (cx >= x0 + v * AT_STEP - 8 && arc_scroll + v < arc_count()) { arc_sel = arc_scroll + v; sound_tick(); return; }
        for (int i = 0; i < v; i++) {
            int idx = arc_scroll + i;
            if (idx >= arc_count()) break;
            if (in_rect(cx, cy, x0 + i * AT_STEP - 4, ty - 4, AT_SIZE + 8, AT_SIZE + 8)) {
                if (idx == arc_sel && idx == arc_last_row && frame - arc_last_frame < 25) {
                    arc_last_row = -1;
                    arcade_play(idx);
                    return;
                }
                arc_sel = idx;
                arc_last_row = idx;
                arc_last_frame = frame;
                sound_tick();
                return;
            }
        }
    }
}

static void draw_arcade_body(const Window *wn)
{
    int x = wn->x, y = wn->y, w = wn->w;
    if (!sd_ok) {
        text(x + 8, y + TITLE_H + 8, "NO SD CARD", BLACK);
        return;
    }
    if (arc_info && info_idx >= 0 && info_idx < arc_count()) {
        draw_arcade_info(wn);
        return;
    }
    arc_info = 0;
    if (!arc_scanned) arcade_scan();

    // tabs: DS AND DSI / GBA, then the count or the latest message
    for (int t = 0; t < 2; t++) {
        int tx = x + ARC_TAB_X(t), on = (t == arc_tab);
        rect(tx, y + TITLE_H + 1, ARC_TAB_W, 9, on ? BLACK : WHITE);
        frame_rect(tx, y + TITLE_H + 1, ARC_TAB_W, 9, BLACK);
        const char *lb = t ? "GBA" : "DS + DSI";
        text(tx + (ARC_TAB_W - text_w(lb)) / 2, y + TITLE_H + 3, lb, on ? WHITE : BLACK);
    }
    char line[48];
    int msg_x = x + ARC_TAB_X(2) + 2;
    int ngot = arc_count();
    if (frame < arc_msg_until)
        clip_copy(line, sizeof(line), arc_msg, (x + w - 4 - msg_x) / 4);
    else
        snprintf(line, sizeof(line), "%d %s", ngot, ngot == 1 ? "FILE" : "FILES");
    text(x + w - 4 - text_w(line) < msg_x ? msg_x : x + w - 4 - text_w(line), y + TITLE_H + 3, line, BLACK);
    rect(x, y + TITLE_H + 10, w, 1, BLACK);
    if (arc_view && ngot > 0) { draw_arcade_tiles(wn, ngot); return; }

    int ly = arc_list_y(wn);
    int rows = arc_rows(wn);
    int name_chars = (w - 16 - 15 - 18) / 4;
    Game *list = arc_list();
    for (int i = 0; i < rows; i++) {
        int idx = arc_scroll + i;
        if (idx >= ngot) break;
        int ry = ly + i * ROW_H;
        int sel = (idx == arc_sel);
        u8 fg = sel ? WHITE : BLACK, bg = sel ? BLACK : WHITE;
        rect(x + 2, ry, w - 16, ROW_H, bg);
        u8 k = arc_kind(idx);
        draw_small_cart_icon(x + 5, ry + 1, k == ARC_KIND_GBA ? 2 : k == ARC_KIND_GAME, fg, bg);
        char buf[48];
        clip_copy(buf, sizeof(buf), list[idx].name, name_chars);
        text(x + 15, ry + 1, buf, fg);
        const char *tag = (k == ARC_KIND_GBA) ? "GBA" : (k == ARC_KIND_GAME) ? "GAME" :
                          (k == ARC_KIND_DSIWARE) ? "DSIW" : "APP";
        text(x + w - 16 - text_w(tag), ry + 1, tag, fg);
    }
    if (ngot == 0 && arc_tab == ARC_TAB_GBA) {
        text(x + 8, ly + 2, "NO .GBA FILES FOUND", BLACK);
        text(x + 8, ly + 10, "PUT THEM IN ROMS/GBA", BLACK);
        text(x + 8, ly + 18, "THEN PRESS REFRESH", BLACK);
    } else if (ngot == 0) {
        text(x + 8, ly + 2, "NO .NDS FILES FOUND", BLACK);
        text(x + 8, ly + 10, "LOOKED IN ROMS/DSI, ROMS/NDS,", BLACK);
        text(x + 8, ly + 18, "NDS, GAMES AND THE TOP", BLACK);
    }
    draw_arrow_box(x + w - 12, ly, 1);
    draw_arrow_box(x + w - 12, ly + rows * ROW_H - 10, 0);

    int by = wn->y + wn->h - NB_Y_FROM_BOTTOM;
    rect(x, by - 3, w, 1, BLACK);
    draw_button(x + 6, by, AB_PLAY_W, "PLAY");
    draw_button(x + 6 + AB_PLAY_W + 4, by, 40, "REFRESH");
    if (arc_tab == ARC_TAB_NDS) draw_button(x + 6 + AB_PLAY_W + 48, by, 26, "INFO");
    draw_button(x + 6 + AB_PLAY_W + 78, by, 30, "TILES");
}

static void click_arcade(Window *wn, int cx, int cy)
{
    if (!sd_ok) return;
    if (arc_info) { click_arcade_info(wn, cx, cy); return; }
    int ly = arc_list_y(wn);
    int rows = arc_rows(wn);
    int by = wn->y + wn->h - NB_Y_FROM_BOTTOM;

    for (int t = 0; t < 2; t++)
        if (in_rect(cx, cy, wn->x + ARC_TAB_X(t), wn->y + TITLE_H + 1, ARC_TAB_W, 9)) {
            if (arc_tab != t) {
                arc_tab = t;
                arc_scroll = 0;
                arc_sel = -1;
                arc_last_row = -1;
                arc_msg_until = 0;
                sound_tick();
            }
            return;
        }
    if (arc_view && arc_count() > 0) { click_arcade_tiles(wn, cx, cy); return; }
    if (in_rect(cx, cy, wn->x + 6 + AB_PLAY_W + 78, by, 30, NB_H)) { arc_set_view(wn, 1); sound_tick(); return; }
    if (in_rect(cx, cy, wn->x + 6, by, AB_PLAY_W, NB_H)) {
        if (arc_sel >= 0) arcade_play(arc_sel);
        else set_arc_msg("PICK ONE FIRST");
    } else if (in_rect(cx, cy, wn->x + 6 + AB_PLAY_W + 4, by, 40, NB_H)) {
        arcade_scan();
        set_arc_msg("REFRESHED");
    } else if (arc_tab == ARC_TAB_NDS && in_rect(cx, cy, wn->x + 6 + AB_PLAY_W + 48, by, 26, NB_H)) {
        if (arc_sel >= 0 && arc_sel < arc_count()) { info_load(arc_sel); arc_info = 1; }
        else set_arc_msg("PICK ONE FIRST");
    } else if (in_rect(cx, cy, wn->x + wn->w - 12, ly, 10, 10)) {
        arc_scroll--;
        arc_clamp_scroll(wn);
    } else if (in_rect(cx, cy, wn->x + wn->w - 12, ly + rows * ROW_H - 10, 10, 10)) {
        arc_scroll++;
        arc_clamp_scroll(wn);
    } else if (in_rect(cx, cy, wn->x + 2, ly, wn->w - 16, rows * ROW_H)) {
        int idx = arc_scroll + (cy - ly) / ROW_H;
        if (idx >= arc_count()) return;
        if (idx == arc_last_row && frame - arc_last_frame < 25) {
            arc_last_row = -1;
            arcade_play(idx);
            return;
        }
        arc_sel = idx;
        arc_last_row = idx;
        arc_last_frame = frame;
    }
}

// ---------------------------------------------------------------- Listen
// A music player. It finds WAV files in the card's "music" folder (and its
// subfolders, two levels down) and in the card root, and plays them one
// after another. The list is read again each time the window opens.
// music.c streams the file, and listen_tick() in the main
// loop keeps it going, so songs carry on while other windows are used and
// after the Listen window is closed.

#define LIS_MAX 300
typedef struct {
    char path[ARC_PATH_LEN];
    char name[ARC_NAME_LEN];
} Song;

static Song *songs = NULL;
static int nsongs = 0;
static int lis_scanned = 0;
static int lis_scroll = 0;
static int lis_sel = -1;
static int lis_cur = -1;            // song in the list that is playing, or -1
static char lis_now[ARC_NAME_LEN] = "";   // its name (also for files from Drives)
static int lis_shuffle = 0;
static int lis_last_row = -1, lis_last_frame = -1000;
static char lis_msg[32] = "";
static int lis_msg_until = 0;
static u32 lis_seed = 12345;

static void set_lis_msg(const char *s)
{
    clip_copy(lis_msg, sizeof(lis_msg), s, (int)sizeof(lis_msg) - 1);
    lis_msg_until = frame + 150;
}

static int is_wav(const char *name)
{
    size_t n = strlen(name);
    return n > 4 && str_icmp(name + n - 4, ".wav") == 0;
}

static void lis_add(const char *dir, const char *name)
{
    Song *s = &songs[nsongs];
    size_t dl = strlen(dir);
    const char *sep = (dl > 0 && dir[dl - 1] == '/') ? "" : "/";
    int n = snprintf(s->path, sizeof(s->path), "%s%s%s", dir, sep, name);
    if (n <= 0 || n >= (int)sizeof(s->path)) return;
    // the name without ".wav"
    clip_copy(s->name, sizeof(s->name), name, (int)sizeof(s->name) - 1);
    size_t nl = strlen(s->name);
    if (nl > 4 && is_wav(s->name)) s->name[nl - 4] = 0;
    for (char *c = s->name; *c; c++)
        if (*c >= 'a' && *c <= 'z') *c -= 32;   // the font is upper case
    nsongs++;
}

static void lis_scan_dir(const char *dir, int depth)
{
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) != NULL && nsongs < LIS_MAX) {
        music_keepalive();
        const char *nm = e->d_name;
        if (nm[0] == '.') continue;
        if (e->d_type == DT_DIR) {
            if (depth <= 0 || nm[0] == '_' || str_icmp(nm, "Memos") == 0) continue;   // voice memos stay out of the playlist
            char sub[ARC_PATH_LEN];
            size_t dl = strlen(dir);
            const char *sep = (dl > 0 && dir[dl - 1] == '/') ? "" : "/";
            int n = snprintf(sub, sizeof(sub), "%s%s%s", dir, sep, nm);
            if (n > 0 && n < (int)sizeof(sub))
                lis_scan_dir(sub, depth - 1);
        } else if (is_wav(nm)) {
            lis_add(dir, nm);
        }
    }
    closedir(d);
}

static void listen_scan(void)
{
    if (!songs) songs = calloc(LIS_MAX, sizeof(Song));
    nsongs = 0;
    lis_scroll = 0;
    lis_sel = -1;
    lis_cur = -1;
    lis_scanned = 1;
    if (!songs || !sd_ok) return;
    find_card_root();
    char path[ARC_PATH_LEN];
    snprintf(path, sizeof(path), "%smusic", card_root);
    lis_scan_dir(path, 2);
    lis_scan_dir(card_root, 0);

    for (int i = 1; i < nsongs; i++) {        // alphabetical
        Song t = songs[i];
        int j = i - 1;
        while (j >= 0 && str_icmp(songs[j].name, t.name) > 0) {
            songs[j + 1] = songs[j];
            j--;
        }
        songs[j + 1] = t;
    }
    // the song that is playing keeps its place in the new list
    if (music_state() != MUSIC_STOPPED)
        for (int i = 0; i < nsongs; i++)
            if (strcmp(songs[i].name, lis_now) == 0) lis_cur = i;
}

// Play a file by path. name is shown while it plays.
static int listen_play_path(const char *path, const char *name)
{
    const char *e = music_open(path);
    if (e) {
        set_lis_msg(e);
        sound_beep();
        lis_now[0] = 0;
        lis_cur = -1;
        return 0;
    }
    clip_copy(lis_now, sizeof(lis_now), name, (int)sizeof(lis_now) - 1);
    size_t nl = strlen(lis_now);
    if (nl > 4 && is_wav(lis_now)) lis_now[nl - 4] = 0;
    for (char *c = lis_now; *c; c++)
        if (*c >= 'a' && *c <= 'z') *c -= 32;
    lis_cur = -1;
    music_play_from(0);
    return 1;
}

static void listen_play(int i)
{
    if (i < 0 || i >= nsongs) return;
    if (listen_play_path(songs[i].path, songs[i].name)) {
        lis_cur = i;
        lis_sel = i;
    }
}

// Next (dir 1) or previous (dir -1) song. Shuffle picks any other song.
static void listen_skip(int dir)
{
    if (!lis_scanned) listen_scan();
    if (nsongs == 0) { set_lis_msg("NO SONGS FOUND"); return; }
    int i;
    if (lis_shuffle && nsongs > 1) {
        do {
            lis_seed = lis_seed * 1103515245u + 12345u + (u32)frame;
            i = (int)((lis_seed >> 16) % (u32)nsongs);
        } while (i == lis_cur);
    } else if (lis_cur < 0) {
        i = (dir > 0) ? 0 : nsongs - 1;
    } else {
        i = (lis_cur + dir + nsongs) % nsongs;
    }
    listen_play(i);
}

// Play, or pause and carry on.
static void listen_toggle(void)
{
    int st = music_state();
    if (st == MUSIC_PLAYING) music_pause();
    else if (st == MUSIC_PAUSED) music_resume();
    else if (lis_sel >= 0) listen_play(lis_sel);
    else listen_skip(1);
}

static void listen_stop(void)
{
    music_stop();
    lis_cur = -1;
    lis_now[0] = 0;
}

// Called every frame. Returns 1 when a new song started.
static int listen_tick(void)
{
    if (!music_update()) return 0;
    // the song ended: on to the next one in the list (it goes round). A file
    // played from Drives isn't in the list, so it just stops.
    if (nsongs > 0 && lis_cur >= 0) {
        listen_skip(1);
        return 1;
    }
    lis_now[0] = 0;
    return 1;
}

#define LB_Y_FROM_BOTTOM 12
#define LB_N 5
enum { LB_PREV, LB_PLAY, LB_NEXT, LB_STOP, LB_SHUF };
static const u8 lb_w[LB_N] = { 18, 34, 18, 28, 32 };

static int lb_x(int i)
{
    int x = 6;
    for (int k = 0; k < i; k++) x += lb_w[k] + 4;
    return x;
}

static int lis_list_y(const Window *wn) { return wn->y + TITLE_H + 12; }
static int lis_rows(const Window *wn)   { return (wn->h - TITLE_H - 12 - 40) / ROW_H; }
static int lis_bar_y(const Window *wn)  { return wn->y + wn->h - 23; }
#define LIS_BAR_X 6

static void lis_clamp_scroll(const Window *wn)
{
    int max = nsongs - lis_rows(wn);
    if (max < 0) max = 0;
    if (lis_scroll > max) lis_scroll = max;
    if (lis_scroll < 0) lis_scroll = 0;
}

static void fmt_time(char *out, size_t n, u32 secs)
{
    snprintf(out, n, "%lu:%02lu", (unsigned long)(secs / 60), (unsigned long)(secs % 60));
}

static void draw_listen_body(const Window *wn)
{
    int x = wn->x, y = wn->y, w = wn->w;
    if (!sd_ok) {
        text(x + 8, y + TITLE_H + 8, "NO SD CARD", BLACK);
        return;
    }
    if (!lis_scanned) listen_scan();

    char line[48];
    if (frame < lis_msg_until)
        clip_copy(line, sizeof(line), lis_msg, (w - 12) / 4);
    else
        snprintf(line, sizeof(line), "%d SONG%s", nsongs, nsongs == 1 ? "" : "S");
    text(x + 6, y + TITLE_H + 3, line, BLACK);
    rect(x, y + TITLE_H + 10, w, 1, BLACK);

    int ly = lis_list_y(wn);
    int rows = lis_rows(wn);
    int name_chars = (w - 16 - 13) / 4;
    for (int i = 0; i < rows; i++) {
        int idx = lis_scroll + i;
        if (idx >= nsongs) break;
        int ry = ly + i * ROW_H;
        int sel = (idx == lis_sel);
        u8 fg = sel ? WHITE : BLACK, bg = sel ? BLACK : WHITE;
        rect(x + 2, ry, w - 16, ROW_H, bg);
        if (idx == lis_cur && music_state() != MUSIC_STOPPED) {
            // a small speaker-ish triangle marks the song that is playing
            for (int r = 0; r < 5; r++) rect(x + 5, ry + 1 + r, r < 3 ? r + 1 : 5 - r, 1, fg);
        }
        char buf[48];
        clip_copy(buf, sizeof(buf), songs[idx].name, name_chars);
        text(x + 13, ry + 1, buf, fg);
    }
    if (nsongs == 0) {
        text(x + 8, ly + 2, "NO .WAV FILES FOUND", BLACK);
        text(x + 8, ly + 10, "PUT SONGS IN A FOLDER", BLACK);
        text(x + 8, ly + 18, "CALLED MUSIC ON THE", BLACK);
        text(x + 8, ly + 26, "SD CARD, THEN REFRESH", BLACK);
    }
    draw_arrow_box(x + w - 12, ly, 1);
    draw_arrow_box(x + w - 12, ly + rows * ROW_H - 10, 0);

    // now playing: name and time, then a progress bar you can tap
    int ny = wn->y + wn->h - 36;
    rect(x, ny - 3, w, 1, BLACK);
    int st = music_state();
    char tbuf[40] = "";
    if (st != MUSIC_STOPPED) {
        char a[16], b[16];
        fmt_time(a, sizeof(a), music_pos() / music_rate());
        fmt_time(b, sizeof(b), music_len() / music_rate());
        snprintf(tbuf, sizeof(tbuf), "%s/%s", a, b);
    }
    int tw = text_w(tbuf);
    const char *nm = (st == MUSIC_STOPPED) ? "NOT PLAYING" : lis_now;
    char nbuf[48];
    clip_copy(nbuf, sizeof(nbuf), nm, (w - 12 - tw - 6) / 4);
    text(x + 6, ny, nbuf, BLACK);
    text(x + w - 6 - tw, ny, tbuf, BLACK);

    int bx = x + LIS_BAR_X, by = lis_bar_y(wn), bw = w - 2 * LIS_BAR_X;
    frame_rect(bx, by, bw, 6, BLACK);
    if (st != MUSIC_STOPPED && music_len()) {
        int fill = (int)((u64)(bw - 2) * music_pos() / music_len());
        rect(bx + 1, by + 1, fill, 4, BLACK);
    }

    int bty = wn->y + wn->h - LB_Y_FROM_BOTTOM;
    for (int i = 0; i < LB_N; i++) {
        int bxx = x + lb_x(i);
        const char *lab = "";
        switch (i) {
            case LB_PREV: lab = "|<"; break;
            case LB_PLAY: lab = (st == MUSIC_PLAYING) ? "PAUSE" : "PLAY"; break;
            case LB_NEXT: lab = ">|"; break;
            case LB_STOP: lab = "STOP"; break;
            case LB_SHUF: lab = "SHUF"; break;
        }
        draw_button(bxx, bty, lb_w[i], lab);
        if (i == LB_SHUF && lis_shuffle) {        // on: shown inverted
            rect(bxx + 1, bty + 1, lb_w[i] - 2, NB_H - 2, BLACK);
            text(bxx + (lb_w[i] - text_w(lab)) / 2, bty + 2, lab, WHITE);
        }
    }
}

static void click_listen(Window *wn, int cx, int cy)
{
    if (!sd_ok) return;
    int ly = lis_list_y(wn);
    int rows = lis_rows(wn);
    int bty = wn->y + wn->h - LB_Y_FROM_BOTTOM;
    int bx = wn->x + LIS_BAR_X, by = lis_bar_y(wn), bw = wn->w - 2 * LIS_BAR_X;

    for (int i = 0; i < LB_N; i++) {
        if (!in_rect(cx, cy, wn->x + lb_x(i), bty, lb_w[i], NB_H)) continue;
        switch (i) {
            case LB_PREV:
                // like a CD player: back to the start first, then the song before
                if (music_state() != MUSIC_STOPPED && music_pos() > 3 * music_rate())
                    music_play_from(0);
                else
                    listen_skip(-1);
                break;
            case LB_PLAY: listen_toggle(); break;
            case LB_NEXT: listen_skip(1); break;
            case LB_STOP: listen_stop(); break;
            case LB_SHUF:
                lis_shuffle = !lis_shuffle;
                set_lis_msg(lis_shuffle ? "SHUFFLE ON" : "SHUFFLE OFF");
                break;
        }
        return;
    }
    if (in_rect(cx, cy, bx, by - 2, bw, 10)) {
        // jump to that point in the song
        if (music_state() != MUSIC_STOPPED && music_len()) {
            int off = cx - bx - 1;
            if (off < 0) off = 0;
            u32 f = (u32)((u64)music_len() * (u32)off / (u32)(bw - 2));
            if (music_state() == MUSIC_PAUSED) {
                music_play_from(f);
                music_pause();
            } else {
                music_play_from(f);
            }
        }
    } else if (in_rect(cx, cy, wn->x + wn->w - 12, ly, 10, 10)) {
        lis_scroll--;
        lis_clamp_scroll(wn);
    } else if (in_rect(cx, cy, wn->x + wn->w - 12, ly + rows * ROW_H - 10, 10, 10)) {
        lis_scroll++;
        lis_clamp_scroll(wn);
    } else if (in_rect(cx, cy, wn->x + 2, ly, wn->w - 16, rows * ROW_H)) {
        int idx = lis_scroll + (cy - ly) / ROW_H;
        if (idx >= nsongs) return;
        if (idx == lis_last_row && frame - lis_last_frame < 25) {
            lis_last_row = -1;
            listen_play(idx);
            return;
        }
        lis_sel = idx;
        lis_last_row = idx;
        lis_last_frame = frame;
    }
}

// ---------------------------------------------------------------- trash
static int confirm_open = 0;        // "delete this?" dialog is showing
static int menu_clock_x = W - 60;   // where the menu-bar clock starts
static int cam_mirror = 1;        // show the inside camera like a mirror
static int cam_timer = 0;         // self-timer seconds: 0, 3 or 10
static int cam_count = 0;         // frames left on the self-timer

#define DLG_W 200
#define DLG_H 60
#define DLG_X ((W - DLG_W) / 2)
#define DLG_Y ((H - DLG_H) / 2 + 4)
#define DLG_BTN_W 40
#define DLG_BTN_Y (DLG_Y + DLG_H - 15)
#define DLG_CANCEL_X (DLG_X + DLG_W - 2 * DLG_BTN_W - 16)
#define DLG_DELETE_X (DLG_X + DLG_W - DLG_BTN_W - 8)

// ---- the Trash: deleting moves things to <card>/_trash (the same card the
// file is on). _trash/.where.txt remembers where each came from, so the
// Trash window can PUT BACK. EMPTY TRASH deletes them for good.
static void trash_dir_for(const char *path, char *out, size_t n)
{
    const char *c = strstr(path, ":/");
    if (c && c - path < 6) snprintf(out, n, "%.*s_trash", (int)(c - path + 2), path);
    else { find_card_root(); snprintf(out, n, "%s_trash", card_root); }
}

static void free_name(char *out, size_t n, const char *dir, const char *name);
static void finder_clamp_scroll(const Window *wn);
static int path_is_dir(const char *p);

// ---- Drives undo: the last thing done to a file, and how to take it back
enum { DU_NONE, DU_TRASH, DU_RENAME, DU_MOVE, DU_COPY, DU_FOLDER };
static int du_kind = DU_NONE;
static char du_a[PATH_LEN], du_b[PATH_LEN];   // TRASH/RENAME/MOVE: from, to; COPY/FOLDER: made
static void du_set(int kind, const char *a, const char *b)
{
    du_kind = kind;
    snprintf(du_a, sizeof(du_a), "%s", a ? a : "");
    snprintf(du_b, sizeof(du_b), "%s", b ? b : "");
}

static char trash_last[PATH_LEN];   // where trash_move put the last thing
static char paint_file[PATH_LEN];   // (Paint) the drawing that's open
static void path_fix_after_move(const char *from, const char *to);

// Is this the Trash folder itself? Moving it into itself would rename it
// into its own inside, and everything in it would be out of reach.
static int is_trash_dir(const char *path)
{
    char td[64];
    trash_dir_for(path, td, sizeof(td));
    size_t tl = strlen(td), pl = strlen(path);
    while (pl > tl && path[pl - 1] == '/') pl--;
    return pl == tl && strncasecmp(path, td, tl) == 0;
}

static int trash_move(const char *path)
{
    char td[64], to[PATH_LEN], idx[96];
    if (is_trash_dir(path)) return 0;
    trash_dir_for(path, td, sizeof(td));
    mkdir(td, 0777);
    free_name(to, sizeof(to), td, file_name_of(path));
    if (rename(path, to) != 0) return 0;
    snprintf(trash_last, sizeof(trash_last), "%s", to);
    snprintf(idx, sizeof(idx), "%s/.where.txt", td);
    FILE *f = fopen(idx, "ab");
    if (f) { fprintf(f, "%s\t%s\n", file_name_of(to), path); fclose(f); }
    return 1;
}

static void ask_delete(int idx)
{
    char path[PATH_LEN];
    path_in_cwd(path, sizeof(path), ents[idx].name);
    if (is_trash_dir(path)) { set_finder_msg("THE TRASH CAN'T GO IN THE TRASH"); sound_beep(); return; }
    if (!trash_move(path)) { set_finder_msg("COULDN'T MOVE IT TO THE TRASH"); sound_beep(); return; }
    du_set(DU_TRASH, path, trash_last);
    sound_trash();
    // the open note or drawing (or the folder it's in) went: it's unsaved now
    size_t pl = strlen(path);
    if (note_path[0] && !strncmp(note_path, path, pl) && (!note_path[pl] || note_path[pl] == '/')) note_path[0] = 0;
    if (paint_file[0] && !strncmp(paint_file, path, pl) && (!paint_file[pl] || paint_file[pl] == '/')) paint_file[0] = 0;
    int keep = fscroll;
    load_dir();
    fscroll = keep;
    int f = find_win("DRIVES");
    if (f >= 0) finder_clamp_scroll(&wins[f]);
    set_finder_msg("MOVED TO THE TRASH");
}

// Delete a file or a whole folder, for good. Only used on the Trash.
static int rm_tree(const char *path, int depth)
{
    struct stat st;
    if (stat(path, &st) != 0) return 0;
    if (!S_ISDIR(st.st_mode)) return unlink(path) == 0;
    if (depth > 12) return 0;
    DIR *d = opendir(path);
    if (d) {
        struct dirent *e;
        char sub[PATH_LEN];
        while ((e = readdir(d))) {
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
            snprintf(sub, sizeof(sub), "%s/%s", path, e->d_name);
            rm_tree(sub, depth + 1);
            music_keepalive();
        }
        closedir(d);
    }
    return rmdir(path) == 0;
}

// Everything in _trash is listed (long names and names starting with a dot
// too), so PUT BACK can reach it all. Only our own index file is left out.
#define TR_MAX 1024
static char (*tr_names)[256] = NULL;
static int tr_n = 0, tr_sel = -1, tr_scroll = 0, tr_cap = 0;

static void trash_scan(void)
{
    tr_n = 0;
    if (!sd_ok) return;
    if (!tr_names) {
        tr_cap = 64;
        tr_names = malloc(tr_cap * sizeof(*tr_names));
        if (!tr_names) { tr_cap = 0; return; }
    }
    char td[64];
    find_card_root();
    snprintf(td, sizeof(td), "%s_trash", card_root);
    DIR *d = opendir(td);
    if (!d) { tr_sel = -1; return; }
    struct dirent *e;
    while ((e = readdir(d)) && tr_n < TR_MAX) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") ||
            !strcasecmp(e->d_name, ".where.txt") || !strcasecmp(e->d_name, ".where.txt.new")) continue;
        if (tr_n >= tr_cap) {
            int nc = tr_cap * 2 > TR_MAX ? TR_MAX : tr_cap * 2;
            void *nb = realloc(tr_names, nc * sizeof(*tr_names));
            if (!nb) break;
            tr_names = nb;
            tr_cap = nc;
        }
        snprintf(tr_names[tr_n++], sizeof(tr_names[0]), "%s", e->d_name);
        music_keepalive();
    }
    closedir(d);
    if (tr_sel >= tr_n) tr_sel = -1;
}

static void trash_empty(void)
{
    char td[64];
    find_card_root();
    snprintf(td, sizeof(td), "%s_trash", card_root);
    trash_scan();
    int gone = 0;
    for (int i = 0; i < tr_n; i++) {
        char p[PATH_LEN];
        snprintf(p, sizeof(p), "%s/%s", td, tr_names[i]);
        gone += rm_tree(p, 0);
    }
    char idx[96];
    snprintf(idx, sizeof(idx), "%s/.where.txt", td);
    unlink(idx);
    trash_scan();
    sound_trash();
    set_status(tr_n ? "SOME COULDN'T BE DELETED" : "TRASH EMPTIED");
    (void)gone;
    if (find_win("DRIVES") >= 0) load_dir();
}

// Put the selected item back where it came from (or at the top of the card
// if that folder is gone).
static void trash_put_back(void)
{
    if (tr_sel < 0 || tr_sel >= tr_n) { set_status("PICK SOMETHING FIRST"); sound_beep(); return; }
    char td[64], idx[96], from[PATH_LEN], back[PATH_LEN] = "";
    find_card_root();
    snprintf(td, sizeof(td), "%s_trash", card_root);
    snprintf(idx, sizeof(idx), "%s/.where.txt", td);
    snprintf(from, sizeof(from), "%s/%s", td, tr_names[tr_sel]);
    // read the index, keep every line except this item's
    FILE *f = fopen(idx, "rb");
    char *keep = NULL;
    size_t kl = 0;
    if (f) {
        fseek(f, 0, SEEK_END);
        long sz = ftell(f);
        fseek(f, 0, SEEK_SET);
        keep = malloc(sz + 1);
        char line[PATH_LEN + 80];
        while (keep && fgets(line, sizeof(line), f)) {
            char *tab = strchr(line, '\t');
            size_t nl = tab ? (size_t)(tab - line) : 0;
            if (tab && nl == strlen(tr_names[tr_sel]) && !strncmp(line, tr_names[tr_sel], nl)) {
                snprintf(back, sizeof(back), "%s", tab + 1);
                back[strcspn(back, "\r\n")] = 0;
                continue;
            }
            size_t l = strlen(line);
            memcpy(keep + kl, line, l);
            kl += l;
        }
        fclose(f);
    }
    char dir[PATH_LEN], to[PATH_LEN];
    const char *slash = back[0] ? strrchr(back, '/') : NULL;
    if (slash) snprintf(dir, sizeof(dir), "%.*s", (int)(slash - back), back);
    if (!slash || !path_is_dir(dir)) snprintf(dir, sizeof(dir), "%.*s", (int)strlen(card_root) - 1, card_root);
    free_name(to, sizeof(to), dir, back[0] ? file_name_of(back) : tr_names[tr_sel]);
    if (rename(from, to) != 0) { free(keep); set_status("COULDN'T PUT IT BACK"); sound_beep(); return; }
    f = fopen(idx, "wb");
    if (f) { if (keep) fwrite(keep, 1, kl, f); fclose(f); }
    free(keep);
    trash_scan();
    tr_sel = -1;
    set_status("PUT BACK");
    sound_tick();
    if (find_win("DRIVES") >= 0) load_dir();
}

static void ask_empty_trash(void)
{
    trash_scan();
    if (!tr_n) { set_status("THE TRASH IS EMPTY"); return; }
    confirm_open = 1;
}

static void do_delete(void)
{
    trash_empty();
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
    snprintf(line, sizeof(line), "EMPTY THE TRASH?");
    text(DLG_X + 30, DLG_Y + 10, line, BLACK);
    snprintf(line, sizeof(line), "%d THING%s WILL BE DELETED FOR GOOD.", tr_n, tr_n == 1 ? "" : "S");
    text(DLG_X + 30, DLG_Y + 18, line, BLACK);
    text(DLG_X + 30, DLG_Y + 28, "THIS CAN'T BE UNDONE.", BLACK);

    draw_button(DLG_CANCEL_X, DLG_BTN_Y, DLG_BTN_W, "CANCEL");
    draw_button(DLG_DELETE_X, DLG_BTN_Y, DLG_BTN_W, "EMPTY");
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

static void build_keys(void)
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

static int key_at(int tx, int ty)
{
    for (int i = 0; i < nkeys; i++)
        if (in_rect(tx, ty, keys[i].x, keys[i].y, keys[i].w + 1, keys[i].h + 1))
            return i;
    return -1;
}

// dialogs over the top screen (they are drawn with the menus)
enum { DLGK_NONE, DLGK_LEAVE, DLGK_RENAME, DLGK_PASSWORD, DLGK_INFO, DLGK_UNLAUNCH, DLGK_NDS };
static int unl_hold = 0;   // frames A and B have been held, while asking for Unlaunch
static char dlg_info[5][56];
static int dlg_kind = DLGK_NONE;
static void ren_type(char c);
static void pw_type(char c);

static void press_key(const Key *k)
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
    if (dlg_kind == DLGK_RENAME || dlg_kind == DLGK_PASSWORD) {
        if (dlg_kind == DLGK_RENAME) ren_type(ch);
        else pw_type(ch);
        if (shift_state == 1) shift_state = 0;
        return;
    }
    Window *fw = front_win();
    if (fw && is_web(fw)) {
        web_type(ch);
        if (shift_state == 1) shift_state = 0;
        return;
    }
    if (fw && is_poppol(fw)) {
        pp_type(ch);
        if (shift_state == 1) shift_state = 0;
        return;
    }
    if (fw && is_calc(fw)) {
        if (ch == 'c' || ch == 'C') ch = 'C';
        else if (ch == 'x' || ch == 'X') ch = '*';
        calc_key(ch);
        if (shift_state == 1) shift_state = 0;
        return;
    }
    note_type(ch);
    if (shift_state == 1) shift_state = 0;
}

static int key_is_fn(const Key *k)
{
    return k->c == KC_SHIFT || k->c == '\b' || k->c == '\n' || k->c == KC_PAGE_ABC ||
           k->c == KC_PAGE_123 || k->c == KC_PAGE_SYM || (k->c >= KC_LEFT && k->c <= KC_DOWN);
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

// ---------------------------------------------------------------- modes
#define MODE_KEYS 0
#define MODE_PAD  1
#define MODE_SPACES 2    // Spaces: shortcuts ranked by use
#define MODE_POP  3      // PopPol's buttons
#define NTABS     4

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

static void render_pop_tab(void);      // PopPol section
static void render_spaces_tab(void);   // Spaces section

static int paint_on_pad(int mode);
static void render_paint_pad(void);

static void render_bottom(int mode, int cx, int cy, int pressed)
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

// file drag toward the trash
static int fdrag_idx = -1;     // row pressed in the SD card list, or -1
static int fdrag_active = 0;   // moved far enough to count as a drag
static int fdrag_sx, fdrag_sy;

// The trash icon counts as a drop target only where no window covers it.
static int over_trash(int x, int y)
{
    return icon_hit(ICON_TRASH, x, y) && win_at(x, y) < 0;
}

// ---------------------------------------------------------------- utilities
// The Utilities window is a small folder holding Calculator, Paint and
// Voice Memos.

#define UT_ICON_Y (TITLE_H + 10)
#define UT_N 4
static const char *const ut_names[UT_N] = { "CALCULATOR", "PAINT", "VOICE MEMOS", "FILE TRANSFER" };
static void draw_utilities_body(const Window *wn)
{
    const char *const *names = ut_names;
    const u16 *bits[UT_N] = { icon_calc, icon_paint, icon_mic, icon_xfer };
    for (int i = 0; i < UT_N; i++) {
        int ix = wn->x + 26 + i * 56, iy = wn->y + UT_ICON_Y;
        blit_icon(bits[i], ix, iy, 0);
        int w = text_w(names[i]);
        text(ix + ICON_W / 2 - w / 2, iy + ICON_H + 3, names[i], BLACK);
    }
    text(wn->x + 8, wn->y + wn->h - 10, "DOUBLE-CLICK TO OPEN", BLACK);
}

static int ut_last = -1, ut_last_frame = -1000;
static void click_utilities(Window *wn, int cx, int cy)
{
    for (int i = 0; i < UT_N; i++) {
        int ix = wn->x + 26 + i * 56, iy = wn->y + UT_ICON_Y;
        if (in_rect(cx, cy, ix - 20, iy - 2, ICON_W + 40, ICON_H + 12)) {
            if (ut_last == i && frame - ut_last_frame < 25) {
                ut_last = -1;
                open_window(ut_names[i]);
            } else {
                ut_last = i;
                ut_last_frame = frame;
            }
            return;
        }
    }
}

// ---- Voice Memos
static void ask_rename(const char *path);
// Records the microphone to WAV files in <card>/Music/Memos (MEMO001.WAV...),
// 16-bit mono at 8 kHz, about 1 MB a minute. The ARM7 reads the mic one
// sample at a time from a timer interrupt, which is costly on a DSi, so the
// rate stays at 8 kHz like BlocksDS's own example (16 kHz starved the ARM7
// and froze the console). The ARM7 fills a small double buffer (32 ms a
// half); rec_cb, from the FIFO interrupt, copies each full half into a
// 64 KB ring, and memo_tick() in the main loop writes the ring to the card
// in 8 KB pieces. Memos play through Listen's player, but Listen leaves the Memos
// folder out of its song list.

#define MEMO_RATE     8000
#define MEMO_MAX      200
#define MEMO_NAME_LEN 40
#define MEMO_MAX_SECS (30 * 60)        // stop by itself after half an hour

typedef struct { char name[MEMO_NAME_LEN]; u32 secs; } Memo;
static Memo *memos = NULL;
static int nmemos = 0, memo_sel = -1, memo_scroll = 0;
static int memo_playing = -1;          // memo index that Listen's player has
static char memo_msg[40] = "";

#define REC_TMP   1024                 // the ARM7's double buffer, both halves
#define REC_RING  65536                // about 4 s of sound
#define REC_CHUNK 8192                 // written to the card at a time
static u8 *rec_tmp = NULL;             // the ARM7 writes here; read uncached
static u8 *rec_ring = NULL;
static volatile u32 rec_w = 0, rec_r = 0;   // ring positions (bytes, ever growing)
static volatile int rec_lost = 0;      // the ring was full: some sound dropped
static volatile int rec_peak = 0;      // loudest sample since the meter looked
static FILE *rec_f = NULL;
static u32 rec_bytes = 0;              // sample bytes written so far
static int rec_stop_frame = -1;        // frame STOP was pressed, while finishing
static int rec_start_frame = 0;
static int rec_level = 0;              // 0..100 for the meter
static int rec_music_was = 0;          // music was playing: carry on afterwards
static char rec_path[96];

static void memo_dir(char *out, size_t n)
{
    find_card_root();
    snprintf(out, n, "%sMusic/Memos", card_root);
}

static void memo_path(int i, char *out, size_t n)
{
    char d[64];
    memo_dir(d, sizeof(d));
    snprintf(out, n, "%s/%s", d, memos[i].name);
}

static void memo_say(const char *s) { clip_copy(memo_msg, sizeof(memo_msg), s, (int)sizeof(memo_msg) - 1); }

static void memo_scan(void)
{
    memo_scanned = 1;
    nmemos = 0;
    if (!sd_ok) return;
    if (!memos) memos = malloc(MEMO_MAX * sizeof(Memo));
    if (!memos) return;
    char d[64];
    memo_dir(d, sizeof(d));
    DIR *dir = opendir(d);
    if (!dir) return;
    struct dirent *e;
    while ((e = readdir(dir)) && nmemos < MEMO_MAX) {
        if (e->d_name[0] == '.' || !is_wav(e->d_name) || strlen(e->d_name) >= MEMO_NAME_LEN) continue;
        Memo *m = &memos[nmemos];
        snprintf(m->name, sizeof(m->name), "%s", e->d_name);
        char p[128];
        snprintf(p, sizeof(p), "%s/%s", d, e->d_name);
        struct stat st;
        m->secs = (stat(p, &st) == 0 && st.st_size > 44) ? (u32)((st.st_size - 44) / (MEMO_RATE * 2)) : 0;
        nmemos++;
    }
    closedir(dir);
    // newest first: MEMO003 before MEMO002 (names the user gave sort after)
    for (int i = 1; i < nmemos; i++) {
        Memo t = memos[i];
        int j = i - 1;
        while (j >= 0 && str_icmp(memos[j].name, t.name) < 0) { memos[j + 1] = memos[j]; j--; }
        memos[j + 1] = t;
    }
    if (memo_sel >= nmemos) memo_sel = nmemos - 1;
}

static void put_le32(u8 *b, u32 v) { b[0] = v; b[1] = v >> 8; b[2] = v >> 16; b[3] = v >> 24; }

static void wav_header(u8 *h, u32 data_bytes)
{
    memcpy(h, "RIFF", 4); put_le32(h + 4, 36 + data_bytes); memcpy(h + 8, "WAVEfmt ", 8);
    put_le32(h + 16, 16);
    h[20] = 1; h[21] = 0;                  // PCM
    h[22] = 1; h[23] = 0;                  // mono
    put_le32(h + 24, MEMO_RATE);
    put_le32(h + 28, MEMO_RATE * 2);
    h[32] = 2; h[33] = 0;                  // block align
    h[34] = 16; h[35] = 0;                 // bits
    memcpy(h + 36, "data", 4); put_le32(h + 40, data_bytes);
}

// Keep the sizes in the header right as we go, so a memo cut short by the
// power button still plays.
static void rec_fix_header(void)
{
    if (!rec_f) return;
    u8 h[44];
    wav_header(h, rec_bytes);
    long here = ftell(rec_f);
    fseek(rec_f, 0, SEEK_SET);
    fwrite(h, 1, 44, rec_f);
    fseek(rec_f, here, SEEK_SET);
}

// From the FIFO interrupt: copy the finished half into the ring.
#define MEMO_GAIN 4                    // the DSi mic is quiet: about +12 dB
static s32 rec_dc = 0;                 // running DC offset, x 256
static int rec_dc_new = 1;             // take the first sample as the offset

static void rec_cb(void *buf, int len)
{
    if (!rec_ring || len <= 0) return;
    if (len > REC_TMP / 2) len = REC_TMP / 2;
    const s16 *src = (const s16 *)memUncached(buf);
    int n = len / 2, peak = rec_peak;
    u32 w = rec_w;
    if (w + len - rec_r > REC_RING) { rec_lost = 1; return; }
    for (int i = 0; i < n; i++) {
        // take out the mic's DC offset, then boost x MEMO_GAIN (clamped)
        int raw = src[i];
        if (rec_dc_new) { rec_dc = raw * 256; rec_dc_new = 0; }
        rec_dc += (raw * 256 - rec_dc) / 512;
        int g = (raw - (rec_dc >> 8)) * MEMO_GAIN;
        if (g > 32767) g = 32767;
        if (g < -32768) g = -32768;
        s16 v = (s16)g;
        int a = v < 0 ? -v : v;
        if (a > peak) peak = a;
        u32 at = (w + i * 2) & (REC_RING - 1);
        rec_ring[at] = (u8)v;
        rec_ring[at + 1] = (u8)(v >> 8);
    }
    rec_peak = peak;
    rec_w = w + n * 2;
}

// Write what the ring holds: whole chunks, or everything when finishing.
static void rec_write_queued(int all)
{
    while (rec_f) {
        u32 have = rec_w - rec_r;
        if (have == 0 || (!all && have < REC_CHUNK)) break;
        u32 len = have > REC_CHUNK ? REC_CHUNK : have;
        u32 at = rec_r & (REC_RING - 1);
        if (at + len > REC_RING) len = REC_RING - at;   // up to the end of the ring
        if (fwrite(rec_ring + at, 1, len, rec_f) != len) {
            memo_say("THE CARD IS FULL");
            if (rec_stop_frame < 0) soundMicOff();
            rec_stop_frame = frame - 100;   // finish now
            rec_r = rec_w;
            return;
        }
        rec_r += len;
        rec_bytes += len;
        music_keepalive();
        if (rec_bytes % (MEMO_RATE * 2 * 4) < len) rec_fix_header();   // every ~4 s
    }
}

static void rec_meter(void)
{
    int peak = rec_peak;
    rec_peak = 0;
    int lvl = peak * 100 / 20000;
    if (lvl > 100) lvl = 100;
    rec_level = lvl > rec_level ? lvl : (rec_level * 3 + lvl) / 4;
}

static void memo_record_start(void)
{
    if (!sd_ok) { memo_say("NO SD CARD"); sound_beep(); return; }
    char d[64];
    find_card_root();
    snprintf(d, sizeof(d), "%sMusic", card_root);
    mkdir(d, 0777);
    memo_dir(d, sizeof(d));
    mkdir(d, 0777);
    int n;
    for (n = 1; n < 1000; n++) {
        snprintf(rec_path, sizeof(rec_path), "%s/MEMO%03d.WAV", d, n);
        if (!file_exists(rec_path)) break;
    }
    if (n >= 1000) { memo_say("TOO MANY MEMOS"); sound_beep(); return; }
    if (!rec_tmp) rec_tmp = memalign(32, REC_TMP);
    if (!rec_ring) rec_ring = malloc(REC_RING);
    if (!rec_tmp || !rec_ring) { memo_say("NOT ENOUGH MEMORY"); sound_beep(); return; }
    rec_f = fopen(rec_path, "wb");
    if (!rec_f) { memo_say("COULDN'T MAKE THE FILE"); sound_beep(); return; }
    u8 h[44];
    wav_header(h, 0);
    fwrite(h, 1, 44, rec_f);
    rec_bytes = 0;
    rec_w = rec_r = 0;
    rec_lost = 0;
    rec_level = 0;
    rec_peak = 0;
    rec_dc_new = 1;
    memset(rec_tmp, 0, REC_TMP);
    DC_FlushRange(rec_tmp, REC_TMP);   // from now on only read through memUncached
    // the player and the mic don't mix: pause any music while recording
    rec_music_was = music_state() == MUSIC_PLAYING;
    if (rec_music_was) music_pause();
    if (memo_playing >= 0) { listen_stop(); memo_playing = -1; }
    if (!soundMicRecord(rec_tmp, REC_TMP, MicFormat_12Bit, MEMO_RATE, rec_cb)) {
        fclose(rec_f);
        rec_f = NULL;
        unlink(rec_path);
        memo_say("THE MICROPHONE DIDN'T START");
        sound_beep();
        return;
    }
    rec_on = 1;
    rec_stop_frame = -1;
    rec_start_frame = frame;
    memo_say("RECORDING...");
}

static void memo_record_stop(void)
{
    if (!rec_on || rec_stop_frame >= 0) return;
    soundMicOff();                      // the ARM7 sends the last part half
    rec_stop_frame = frame;
}

// Close the file once the last part has come in.
static void rec_finish(void)
{
    rec_write_queued(1);
    rec_fix_header();
    int ok = rec_f && fclose(rec_f) == 0;
    rec_f = NULL;
    rec_on = 0;
    rec_stop_frame = -1;
    rec_level = 0;
    if (rec_music_was) music_resume();
    rec_music_was = 0;
    char m[128];
    u32 secs = rec_bytes / (MEMO_RATE * 2);
    if (!ok) snprintf(m, sizeof(m), "SAVE FAILED");
    else snprintf(m, sizeof(m), "SAVED %s (%lu:%02lu)", file_name_of(rec_path),
                  (unsigned long)(secs / 60), (unsigned long)(secs % 60));
    memo_say(m);
    set_status(m);
    sound_tick();
    memo_scan();
    memo_sel = 0;
    for (int i = 0; i < nmemos; i++)
        if (!strcmp(memos[i].name, file_name_of(rec_path))) memo_sel = i;
    memo_scroll = 0;
}

static void memo_record_toggle(void)
{
    if (rec_on) memo_record_stop();
    else { open_window("VOICE MEMOS"); memo_record_start(); }
}

// Once a frame. Returns 1 when the window needs drawing again.
static int memo_tick(void)
{
    if (!rec_on) {
        if (memo_playing >= 0 && music_state() == MUSIC_STOPPED) { memo_playing = -1; return find_win("VOICE MEMOS") >= 0; }
        return memo_playing >= 0 && find_win("VOICE MEMOS") >= 0 && frame % 15 == 0;
    }
    rec_write_queued(0);
    if (rec_stop_frame < 0 && (frame - rec_start_frame) / 60 >= MEMO_MAX_SECS) memo_record_stop();
    // the part-full last half arrives soon after STOP; wait a little for it
    if (rec_stop_frame >= 0 && frame - rec_stop_frame >= 10) { rec_finish(); return 1; }
    if (rec_stop_frame < 0) rec_meter();
    return find_win("VOICE MEMOS") >= 0 && (frame & 1);
}

static void memo_play_toggle(void)
{
    if (rec_on) return;
    if (memo_playing >= 0) { listen_stop(); memo_playing = -1; memo_say("STOPPED"); return; }
    if (memo_sel < 0 || memo_sel >= nmemos) { memo_say("PICK A MEMO FIRST"); sound_beep(); return; }
    char p[128];
    memo_path(memo_sel, p, sizeof(p));
    if (listen_play_path(p, memos[memo_sel].name)) { memo_playing = memo_sel; memo_say("PLAYING"); }
    else memo_say("COULDN'T PLAY IT");
}

static void memo_rename(void)
{
    if (rec_on || memo_sel < 0 || memo_sel >= nmemos) { memo_say("PICK A MEMO FIRST"); sound_beep(); return; }
    if (memo_playing == memo_sel) { listen_stop(); memo_playing = -1; }
    char p[128];
    memo_path(memo_sel, p, sizeof(p));
    ask_rename(p);
}

static void memo_trash(void)
{
    if (rec_on || memo_sel < 0 || memo_sel >= nmemos) { memo_say("PICK A MEMO FIRST"); sound_beep(); return; }
    if (memo_playing >= 0) { listen_stop(); memo_playing = -1; }
    char p[128];
    memo_path(memo_sel, p, sizeof(p));
    if (trash_move(p)) { sound_trash(); memo_say("MOVED TO THE TRASH"); }
    else { sound_beep(); memo_say("COULDN'T MOVE IT"); }
    memo_scan();
}

#define MM_ROWS 7
#define MM_BTN_Y(wn) ((wn)->y + (wn)->h - NB_Y_FROM_BOTTOM)
static const struct { int dx, w; const char *label; } memo_btns[4] = {
    { 6, 44, "RECORD" }, { 54, 34, "PLAY" }, { 92, 40, "RENAME" }, { 136, 38, "TRASH" },
};

static void draw_memos_body(const Window *wn)
{
    int x = wn->x, y = wn->y, w = wn->w;
    if (!memo_scanned && !rec_on) memo_scan();
    // the top strip: what is happening
    int ty = y + TITLE_H + 3;
    char line[48];
    if (rec_on) {
        u32 secs = rec_stop_frame >= 0 ? rec_bytes / (MEMO_RATE * 2) : (u32)((frame - rec_start_frame) / 60);
        int blink = (frame / 30) & 1;
        if (blink || rec_stop_frame >= 0) {
            rect(x + 6, ty, 5, 5, colour_ui() ? CORAL : BLACK);
        }
        snprintf(line, sizeof(line), "%s %lu:%02lu", rec_stop_frame >= 0 ? "SAVING" : "REC",
                 (unsigned long)(secs / 60), (unsigned long)(secs % 60));
        text(x + 14, ty, line, BLACK);
        // the level meter
        int mx = x + 60, mw = w - 66;
        frame_rect(mx, ty - 1, mw, 7, BLACK);
        int fill = (mw - 2) * rec_level / 100;
        rect(mx + 1, ty, fill, 5, colour_ui() ? (rec_level > 85 ? CORAL : MINT) : BLACK);
    } else if (memo_playing >= 0 && memo_playing < nmemos) {
        u32 pos = music_rate() ? music_pos() / music_rate() : 0;
        snprintf(line, sizeof(line), "PLAYING %lu:%02lu / %lu:%02lu",
                 (unsigned long)(pos / 60), (unsigned long)(pos % 60),
                 (unsigned long)(memos[memo_playing].secs / 60), (unsigned long)(memos[memo_playing].secs % 60));
        text(x + 6, ty, line, BLACK);
        int mx = x + 6, mw = w - 12;
        u32 len = music_len() ? music_len() : 1;
        rect(mx, ty + 7, mw, 1, BLACK);
        rect(mx, ty + 6, (int)((u64)mw * music_pos() / len), 3, colour_ui() ? HI : BLACK);
    } else {
        text(x + 6, ty, memo_msg[0] ? memo_msg : (nmemos ? "PICK A MEMO, OR RECORD" : "PRESS RECORD AND TALK"), BLACK);
    }
    rect(x, y + TITLE_H + 12, w, 1, BLACK);
    // the list
    if (memo_scroll > nmemos - MM_ROWS) memo_scroll = nmemos - MM_ROWS;
    if (memo_scroll < 0) memo_scroll = 0;
    int ly = y + TITLE_H + 14;
    if (!nmemos) text(x + 6, ly + 2, sd_ok ? "NO MEMOS YET." : "NO SD CARD.", BLACK);
    for (int i = 0; i < MM_ROWS && memo_scroll + i < nmemos; i++) {
        int k = memo_scroll + i;
        int on = (k == memo_sel);
        rect(x + 2, ly + i * ROW_H, w - 4, ROW_H, on ? BLACK : WHITE);
        char nm[MEMO_NAME_LEN];
        clip_copy(nm, sizeof(nm), memos[k].name, (w - 40) / 4);
        size_t nl = strlen(nm);
        if (nl > 4 && is_wav(nm)) nm[nl - 4] = 0;
        for (char *c = nm; *c; c++) if (*c >= 'a' && *c <= 'z') *c -= 32;
        text(x + 6, ly + i * ROW_H + 1, nm, on ? WHITE : BLACK);
        if (k == memo_playing) text(x + w - 40, ly + i * ROW_H + 1, ">", on ? WHITE : BLACK);
        char t[12];
        snprintf(t, sizeof(t), "%lu:%02lu", (unsigned long)(memos[k].secs / 60), (unsigned long)(memos[k].secs % 60));
        text(x + w - 6 - text_w(t), ly + i * ROW_H + 1, t, on ? WHITE : BLACK);
    }
    // the buttons
    int by = MM_BTN_Y(wn);
    rect(x, by - 3, w, 1, BLACK);
    for (int b = 0; b < 4; b++) {
        const char *lb = memo_btns[b].label;
        if (b == 0 && rec_on) lb = "STOP";
        if (b == 1 && memo_playing >= 0) lb = "STOP";
        draw_button(x + memo_btns[b].dx, by, memo_btns[b].w, lb);
        if (b == 0 && !rec_on && colour_ui()) {   // a red dot on RECORD
            rect(x + memo_btns[b].dx + 3, by + 3, 3, 3, CORAL);
        }
    }
}

static int memo_last_row = -1, memo_last_frame = -1000;
static void click_memos(Window *wn, int cx, int cy)
{
    int x = wn->x, y = wn->y;
    int by = MM_BTN_Y(wn);
    for (int b = 0; b < 4; b++)
        if (in_rect(cx, cy, x + memo_btns[b].dx, by, memo_btns[b].w, NB_H)) {
            memo_msg[0] = 0;
            if (b == 0) memo_record_toggle();
            else if (b == 1) memo_play_toggle();
            else if (b == 2) memo_rename();
            else memo_trash();
            return;
        }
    int ly = y + TITLE_H + 14;
    if (!rec_on && cy >= ly && cy < ly + MM_ROWS * ROW_H) {
        int k = memo_scroll + (cy - ly) / ROW_H;
        if (k >= nmemos) { memo_sel = -1; return; }
        if (k == memo_last_row && frame - memo_last_frame < 25) {   // double-click plays it
            memo_sel = k;
            if (memo_playing >= 0) { listen_stop(); memo_playing = -1; }
            memo_play_toggle();
            memo_last_row = -1;
            return;
        }
        memo_sel = k;
        memo_last_row = k;
        memo_last_frame = frame;
    }
}

// ---- File Transfer
// Turns on Wi-Fi and starts the little web server in xfer.c. The window
// shows the address to type into a browser on a PC on the same Wi-Fi.
// It keeps running with the window closed (arrows in the menu bar) until
// STOP; closing the lid keeps it going too.

static char xf_msg[64] = "";
static u32 xf_seen_card = 0, xf_seen_changes = 0;
static int xf_last_draw = 0;

static void xfer_begin(void)
{
    if (!sd_ok) { snprintf(xf_msg, sizeof(xf_msg), "NO SD CARD"); xf_state = 3; return; }
    xf_msg[0] = 0;
    xf_state = 1;
    if (net_poll() != NET_ONLINE) net_connect();
}

static void xfer_end(void)
{
    xfer_stop();
    xf_state = 0;
    snprintf(xf_msg, sizeof(xf_msg), "STOPPED");
}

static void xfer_addr(char *out, size_t n)
{
    u32 ip = xfer_ip();
    snprintf(out, n, "%lu.%lu.%lu.%lu", (unsigned long)(ip & 255), (unsigned long)((ip >> 8) & 255),
             (unsigned long)((ip >> 16) & 255), (unsigned long)(ip >> 24));
}

// Once a frame. Returns 1 when the window needs drawing again.
static int xfer_tick(void)
{
    if (xf_state == 0) return 0;
    int open = find_win("FILE TRANSFER") >= 0;
    if (xf_state == 1) {
        net_state_t ns = net_poll();
        if (ns == NET_ONLINE) {
            find_card_root();
            if (xfer_start(card_root) == 0) { xf_state = 2; sound_tick(); }
            else { xf_state = 3; snprintf(xf_msg, sizeof(xf_msg), "COULDN'T START THE SERVER"); }
            return 1;
        }
        if (ns == NET_FAILED || ns == NET_OFF) {
            xf_state = 3;
            snprintf(xf_msg, sizeof(xf_msg), "%s", net_state_text());
            return 1;
        }
        return open && (frame & 15) == 0;
    }
    if (xf_state == 2) {
        net_state_t ns = net_poll();
        if (ns != NET_ONLINE || !xfer_running()) {
            xfer_stop();
            xf_state = 3;
            snprintf(xf_msg, sizeof(xf_msg), "WI-FI DROPPED. PRESS START AGAIN");
            return 1;
        }
        const volatile xfer_info_t *in = xfer_info();
        int redraw = 0;
        if (in->card_changed != xf_seen_card && in->dir == XFER_IDLE) {
            xf_seen_card = in->card_changed;
            if (find_win("DRIVES") >= 0) { int keep = fscroll; load_dir(); fscroll = keep; }
            memo_scanned = 0;
            redraw = 1;
        }
        if (in->changes != xf_seen_changes) { xf_seen_changes = in->changes; redraw = 1; }
        if (in->dir != XFER_IDLE && frame - xf_last_draw >= 10) redraw = 1;
        if (redraw) xf_last_draw = frame;
        return open && redraw;
    }
    return 0;
}

#define XF_BTN_W 50

static void draw_xfer_body(const Window *wn)
{
    int x = wn->x, y = wn->y, w = wn->w;
    int ty = y + TITLE_H + 4;
    char line[80];
    if (xf_state == 2) {
        text(x + 6, ty, "ON YOUR PC OR PHONE, ON THE SAME", BLACK);
        text(x + 6, ty + 8, "WI-FI, OPEN THIS IN A WEB BROWSER:", BLACK);
        char a[24];
        xfer_addr(a, sizeof(a));
        snprintf(line, sizeof(line), "%s", a);
        int bw = w - 12;
        rect(x + 6, ty + 18, bw, 20, colour_ui() ? HI : BLACK);
        text_s(x + 6 + (bw - text_w_s(line, 2)) / 2, ty + 21, line, WHITE, 2);
        const volatile xfer_info_t *in = xfer_info();
        int sy = ty + 44;
        if (in->dir != XFER_IDLE) {
            char nm[40];
            clip_copy(nm, sizeof(nm), (const char *)in->name, 26);
            for (char *c = nm; *c; c++) if (*c >= 'a' && *c <= 'z') *c -= 32;
            snprintf(line, sizeof(line), "%s %s", in->dir == XFER_RECEIVING ? "GETTING" : "SENDING", nm);
            text(x + 6, sy, line, BLACK);
            int pw = w - 12;
            frame_rect(x + 6, sy + 9, pw, 7, BLACK);
            u32 pct = in->total ? (u32)((u64)in->done * 100 / in->total) : 0;
            rect(x + 7, sy + 10, (int)((pw - 2) * pct / 100), 5, colour_ui() ? MINT : BLACK);
        } else {
            char last[40];
            clip_copy(last, sizeof(last), (const char *)in->last, 34);
            for (char *c = last; *c; c++) if (*c >= 'a' && *c <= 'z') *c -= 32;
            text(x + 6, sy, in->clients ? last : "WAITING FOR YOUR PC...", BLACK);
            snprintf(line, sizeof(line), "%lu IN, %lu OUT", (unsigned long)in->files_in, (unsigned long)in->files_out);
            text(x + 6, sy + 9, line, BLACK);
        }
    } else if (xf_state == 1) {
        text(x + 6, ty, "TURNING WI-FI ON...", BLACK);
        text(x + 6, ty + 10, net_state_text(), BLACK);
    } else {
        text(x + 6, ty, "SEND FILES BETWEEN A PC AND THIS", BLACK);
        text(x + 6, ty + 8, "SD CARD OVER WI-FI. PRESS START,", BLACK);
        text(x + 6, ty + 16, "THEN TYPE THE ADDRESS IT SHOWS", BLACK);
        text(x + 6, ty + 24, "INTO A BROWSER ON YOUR PC.", BLACK);
        text(x + 6, ty + 36, "NOTHING ON THE CARD IS REPLACED", BLACK);
        text(x + 6, ty + 44, "OR DELETED FROM THE PC.", BLACK);
        if (xf_msg[0]) {
            char m[64];
            clip_copy(m, sizeof(m), xf_msg, (w - 12) / 4);
            text(x + 6, ty + 56, m, BLACK);
        }
    }
    int by = y + wn->h - NB_Y_FROM_BOTTOM;
    rect(x, by - 3, w, 1, BLACK);
    draw_button(x + 6, by, XF_BTN_W, xf_state == 0 || xf_state == 3 ? "START" : "STOP");
    if (xf_state == 3) {
        text(x + XF_BTN_W + 12, by + 2, "SET UP WI-FI IN SETTINGS", BLACK);
    }
}

static void click_xfer(Window *wn, int cx, int cy)
{
    int by = wn->y + wn->h - NB_Y_FROM_BOTTOM;
    if (in_rect(cx, cy, wn->x + 6, by, XF_BTN_W, NB_H)) {
        if (xf_state == 0 || xf_state == 3) xfer_begin();
        else xfer_end();
    }
}

// ---- Calculator
// Works in fixed point: values are 64-bit integers counting millionths, so
// 0.1 + 0.2 is exactly 0.3 and nothing needs the (slow, software) floats.
#define CALC_SCALE 1000000LL
static long long calc_acc = 0;       // left-hand value
static long long calc_cur = 0;       // number being typed
static int calc_op = 0;              // pending + - * / or 0
static int calc_typing = 0;          // calc_cur is being typed
static int calc_decimals = -1;       // digits typed after '.', -1 = no point yet
static int calc_error = 0;

static long long calc_apply(long long a, long long b, int op)
{
    switch (op) {
        case '+': return a + b;
        case '-': return a - b;
        case '*': return (a / 1000) * (b / 1000) + (a / 1000) * (b % 1000) / 1000
                         + (a % 1000) * (b / 1000) / 1000;
        case '/':
            if (b == 0 || a > 9000000000000000LL || a < -9000000000000000LL) { calc_error = 1; return 0; }
            return (a * 1000 / b) * 1000 + ((a * 1000 % b) * 1000) / b;
    }
    return b;
}

static void calc_key(char c)
{
    if (calc_error && c != 'C') return;
    if (c >= '0' && c <= '9') {
        if (!calc_typing) { calc_cur = 0; calc_decimals = -1; calc_typing = 1; }
        if (calc_decimals >= 6) return;
        if (calc_cur > 99999999999LL * CALC_SCALE / 10) return;   // too many digits
        int d = c - '0';
        if (calc_decimals < 0) {
            calc_cur = calc_cur * 10 + d * CALC_SCALE;
        } else {
            long long place = CALC_SCALE;
            for (int i = 0; i <= calc_decimals; i++) place /= 10;
            calc_cur += d * place;
            calc_decimals++;
        }
    } else if (c == '.') {
        if (!calc_typing) { calc_cur = 0; calc_typing = 1; }
        if (calc_decimals < 0) calc_decimals = 0;
    } else if (c == '+' || c == '-' || c == '*' || c == '/') {
        if (calc_typing || calc_op == 0) {
            calc_acc = calc_op ? calc_apply(calc_acc, calc_cur, calc_op) : calc_cur;
            calc_cur = calc_acc;
        }
        calc_op = c;
        calc_typing = 0;
    } else if (c == '=' || c == '\n') {
        if (calc_op) calc_acc = calc_apply(calc_acc, calc_cur, calc_op);
        else calc_acc = calc_cur;
        calc_cur = calc_acc;
        calc_op = 0;
        calc_typing = 0;
    } else if (c == 'C') {
        calc_acc = calc_cur = 0;
        calc_op = 0;
        calc_typing = 0;
        calc_decimals = -1;
        calc_error = 0;
    } else if (c == '\b') {
        if (calc_typing) {
            if (calc_decimals > 0) {
                long long place = CALC_SCALE;      // value of the last typed digit
                for (int i = 0; i < calc_decimals; i++) place /= 10;
                calc_cur -= ((calc_cur / place) % 10) * place;
                calc_decimals--;
            } else if (calc_decimals == 0) {
                calc_decimals = -1;
            } else {
                calc_cur = (calc_cur / CALC_SCALE / 10) * CALC_SCALE;
            }
        }
    }
    long long lim = 999999999999LL * CALC_SCALE;
    if (calc_acc > lim || calc_acc < -lim || calc_cur > lim || calc_cur < -lim) calc_error = 1;
}

static void calc_format(char *out, size_t n, long long v)
{
    if (calc_error) { snprintf(out, n, "ERROR"); return; }
    int neg = v < 0;
    if (neg) v = -v;
    long long ip = v / CALC_SCALE, fp = v % CALC_SCALE;
    char frac[8] = "";
    if (fp) {
        snprintf(frac, sizeof(frac), "%06lld", fp);
        for (int i = 5; i >= 0 && frac[i] == '0'; i--) frac[i] = 0;
    }
    if (calc_typing && calc_decimals >= 0 && v == calc_cur) {
        // while typing, show exactly the digits typed, including zeros
        snprintf(frac, sizeof(frac), "%06lld", fp);
        frac[calc_decimals] = 0;
        snprintf(out, n, "%s%lld.%s", neg ? "-" : "", ip, frac);
        return;
    }
    snprintf(out, n, "%s%lld%s%s", neg ? "-" : "", ip, frac[0] ? "." : "", frac);
}

static const char calc_keys[5][4] = {
    { 'C', '\b', '/', '*' },
    { '7', '8', '9', '-' },
    { '4', '5', '6', '+' },
    { '1', '2', '3', '=' },
    { '0', '0', '.', '=' },
};
#define CK_W 20
#define CK_H 13
#define CK_X 6
#define CK_Y (TITLE_H + 22)

static void draw_calculator_body(const Window *wn)
{
    int x = wn->x, y = wn->y;
    rect(x + 6, y + TITLE_H + 4, wn->w - 12, 13, BLACK);
    rect(x + 7, y + TITLE_H + 5, wn->w - 14, 11, WHITE);
    char buf[32];
    calc_format(buf, sizeof(buf), calc_typing ? calc_cur : calc_acc);
    text(x + wn->w - 9 - text_w(buf), y + TITLE_H + 8, buf, BLACK);
    if (calc_op) {
        char o[2] = { (char)calc_op, 0 };
        text(x + 9, y + TITLE_H + 8, o, BLACK);
    }

    for (int r = 0; r < 5; r++)
        for (int c = 0; c < 4; c++) {
            char k = calc_keys[r][c];
            // the 0 key is two wide and = is two tall: draw them once
            if (r == 4 && c == 1) continue;
            if (r == 4 && c == 3) continue;
            int kw = (r == 4 && c == 0) ? CK_W * 2 + 2 : CK_W;
            int kh = (r == 3 && c == 3) ? CK_H * 2 + 2 : CK_H;
            int kx = x + CK_X + c * (CK_W + 2), ky = y + CK_Y + r * (CK_H + 2);
            char lbl[4] = { k, 0 };
            const char *l = lbl;
            if (k == '\b') l = "DEL";
            if (k == '*') l = "X";
            u8 f = key_fill(k == 'C' ? "CLEAR" : l);
            rect(kx, ky, kw, kh, BLACK);
            rect(kx + 1, ky + 1, kw - 2, kh - 2, f);
            text(kx + (kw - text_w(l)) / 2, ky + (kh - 5) / 2, l, key_ink(f));
        }
}

static void click_calculator(Window *wn, int cx, int cy)
{
    int lx = cx - (wn->x + CK_X), ly = cy - (wn->y + CK_Y);
    if (lx < 0 || ly < 0) return;
    int c = lx / (CK_W + 2), r = ly / (CK_H + 2);
    if (c > 3 || r > 4) return;
    calc_key(calc_keys[r][c]);
    sound_tick();
}

// ---- Paint
// A 1-bit canvas kept in its own buffer. Draw by holding L, or in PAD mode
// by drawing on the bottom screen with the stylus. SAVE writes a 1-bit BMP
// to <card>/Pictures/, which opens on any computer.
#define PAINT_W 200
#define PAINT_H 110
#define PT_CX 5
#define PT_CY (TITLE_H + 2)
static u8 *paint_buf = NULL;       // PAINT_W * PAINT_H, 1 = black
static int paint_tool = 0;         // 0 pen, 1 eraser, 2 fill
static int paint_color = BLACK;    // BLACK, RED or BLUE
static int paint_size = 1;         // 1 or 3 pixels
static int paint_down = 0;         // a stroke is in progress
static int paint_lx, paint_ly;     // last stroke point (canvas coords)
static char paint_msg[24] = "";
static char paint_file[PATH_LEN] = "";   // the drawing that's open, "" = a new one
static int paint_msg_until = 0;

static int paint_ensure(void)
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
static int paint_hist_n = 0;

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

static void set_paint_msg(const char *s);
static void paint_undo(void)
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

static void paint_track(const Window *wn, int cx, int cy, int drawing)
{
    paint_track_xy(cx - (wn->x + PT_CX), cy - (wn->y + PT_CY), drawing);
}

static void set_paint_msg(const char *s)
{
    clip_copy(paint_msg, sizeof(paint_msg), s, (int)sizeof(paint_msg) - 1);
    paint_msg_until = frame + 150;
    set_status(s);                       // also in the menu bar
}

static void put16(FILE *f, unsigned v) { fputc(v & 255, f); fputc(v >> 8, f); }
static void put32(FILE *f, u32 v)      { put16(f, v & 0xFFFF); put16(f, v >> 16); }

static void paint_save(void)
{
    if (!sd_ok || !paint_ensure()) { set_paint_msg("NO SD CARD"); return; }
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
        if (n >= 1000) { set_paint_msg("999 DRAWINGS: TIDY PICTURES"); sound_beep(); return; }
    }
    // a safe save: DRAWn.BMP.new first, then swapped in, so a power cut
    // or a full card never leaves half a drawing over the old one
    FILE *f = safe_open_w(path);
    if (!f) { set_paint_msg("SAVE FAILED"); sound_beep(); return; }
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
    set_paint_msg(msg);
}

// toolbar under the canvas
#define PB_Y_FROM_BOTTOM 12
// Toolbar under the canvas: six colour swatches (choosing one also picks
// the pen), then ERASE, FILL, THIN/THICK, UNDO, CLEAR and SAVE. The same
// actions are used by the big buttons on the bottom screen.
#define PB_N 12
enum { PB_BLACK, PB_RED, PB_BLUE, PB_GREEN, PB_YELLOW, PB_PURPLE,
       PB_ERASE, PB_FILL, PB_SIZE, PB_UNDO, PB_CLEAR, PB_SAVE };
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

static void paint_action(int i)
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
    for (int y = 0; y < PAINT_H; y++) {
        const u8 *row = paint_buf + y * PAINT_W;
        u8 *out = dst + (oy + y) * W + ox;
        if (oy + y < 0 || oy + y >= H) continue;
        memcpy(out, row, PAINT_W);     // canvas pixels are palette indexes
    }
}

static void draw_paint_body(const Window *wn)
{
    if (!paint_ensure()) return;
    draw_canvas(wn->x + PT_CX, wn->y + PT_CY);
    int by = wn->y + wn->h - PB_Y_FROM_BOTTOM;
    for (int i = 0; i < PB_N; i++)
        draw_pb(i, wn->x + pb_x(i), by, pb_w[i], NB_H);
}

static void click_paint(Window *wn, int cx, int cy)
{
    int by = wn->y + wn->h - PB_Y_FROM_BOTTOM;
    for (int i = 0; i < PB_N; i++)
        if (in_rect(cx, cy, wn->x + pb_x(i), by, pb_w[i], NB_H)) {
            paint_action(i);
            return;
        }
}

// ---- Paint on the bottom screen
// In PAD mode, while Paint is the front window, the bottom screen shows the
// canvas at full size with big buttons, and the stylus draws straight on it.
#define PP_CX ((W - PAINT_W) / 2)
#define PP_CY (TAB_H + 5)
#define PP_BY (PP_CY + PAINT_H + 8)     // first button row
#define PP_BH 20

static int paint_on_pad(int mode)
{
    Window *fw = front_win();
    return mode == MODE_PAD && fw && is_paint(fw) && !confirm_open;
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

static void render_paint_pad(void)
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
static void paint_pad_touch(int tx, int ty, int first)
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

// ---------------------------------------------------------------- settings
// Settings: clock, screen brightness, sound volume and battery. Brightness
// and volume are kept in <card>/_nds/dsi-desktop.cfg so they survive a
// restart (the DSi also remembers brightness by itself).

#define TIME_CH FIFO_USER_02   // same as arm7/source/main.c

static int set_bright = 4;     // 1..5
static int dim_secs = 60;      // battery saver: dim after this many idle seconds (0 = never)
static int wifi_idle_off = 1;  // battery saver: Wi-Fi off after two idle minutes
static int ui_sounds = 1;      // clicks and beeps
static int startup_chime = 1;
static int set_volume = 3;     // 0 (off)..4 (max)
static int clock24 = 0;        // 0: 12-hour clock with AM/PM, 1: 24-hour
static int ed_year, ed_mon, ed_day, ed_hour, ed_min;
static int ed_touched = 0;     // the user changed a clock field (declared above)
static void apply_volume(void)
{
    soundSetMasterVolume((u32)(set_volume * 127 / 4));
}

#define NALARMS 4
static struct { u8 h, m, on; } alarms[NALARMS] = { { 7, 0, 0 }, { 8, 0, 0 }, { 12, 0, 0 }, { 18, 0, 0 } };

static int tz_min, tz_known;

static void settings_path(char *out, size_t n)
{
    find_card_root();
    snprintf(out, n, "%s_nds/dsi-desktop.cfg", card_root);
}

static void settings_load(void)
{
    char p[64];
    settings_path(p, sizeof(p));
    FILE *f = safe_open_r(p);
    if (f) {
        char line[96];
        while (fgets(line, sizeof(line), f)) {
            int v;
            if (sscanf(line, "THEME=%d", &v) == 1 && v >= 0 && v < TH_N) theme = v;
            if (sscanf(line, "BUTTONS=%d", &v) == 1) btn_lights = v ? 1 : 0;
            if (sscanf(line, "WALL=%d", &v) == 1 && v >= 0 && v <= WP_PICTURE) wall = v;
            if (sscanf(line, "ARCVIEW=%d", &v) == 1) arc_view = v ? 1 : 0;
            if (!strncmp(line, "WALLPIC=", 8)) {
                clip_copy(wall_pic, sizeof(wall_pic), line + 8, (int)sizeof(wall_pic) - 1);
                wall_pic[strcspn(wall_pic, "\r\n")] = 0;
            }
            if (sscanf(line, "VOLUME=%d", &v) == 1 && v >= 0 && v <= 4) set_volume = v;
            if (sscanf(line, "BRIGHTNESS=%d", &v) == 1 && v >= 1 && v <= 5) set_bright = v;
            if (sscanf(line, "CLOCK24=%d", &v) == 1) clock24 = v ? 1 : 0;
            if (sscanf(line, "DIM=%d", &v) == 1 && v >= 0 && v <= 3600) dim_secs = v;
            if (sscanf(line, "WIFIIDLE=%d", &v) == 1) wifi_idle_off = v ? 1 : 0;
            if (sscanf(line, "UISOUNDS=%d", &v) == 1) ui_sounds = v ? 1 : 0;
            if (sscanf(line, "CHIME=%d", &v) == 1) startup_chime = v ? 1 : 0;
            if (sscanf(line, "TZ=%d", &v) == 1 && v >= -12 * 60 && v <= 14 * 60) { tz_min = v; tz_known = 1; }
            int a, h, m, on;
            if (sscanf(line, "ALARM%d=%d:%d,%d", &a, &h, &m, &on) == 4 && a >= 1 && a <= NALARMS &&
                h >= 0 && h < 24 && m >= 0 && m < 60) {
                alarms[a - 1].h = (u8)h;
                alarms[a - 1].m = (u8)m;
                alarms[a - 1].on = on ? 1 : 0;
            }
        }
        fclose(f);
    }
    apply_volume();
    sound_set_ui(ui_sounds);
}

static void settings_save(void)
{
    if (!sd_ok) return;
    char p[64];
    settings_path(p, sizeof(p));
    FILE *f = safe_open_w(p);
    if (!f) return;
    fprintf(f, "VOLUME=%d\nBRIGHTNESS=%d\nCLOCK24=%d\n", set_volume, set_bright, clock24);
    fprintf(f, "DIM=%d\nWIFIIDLE=%d\nUISOUNDS=%d\nCHIME=%d\n", dim_secs, wifi_idle_off,
            ui_sounds, startup_chime);
    if (tz_known) fprintf(f, "TZ=%d\n", tz_min);
    fprintf(f, "THEME=%d\nBUTTONS=%d\nWALL=%d\nARCVIEW=%d\n", theme, btn_lights, wall, arc_view);
    if (wall == WP_PICTURE) fprintf(f, "WALLPIC=%s\n", wall_pic);
    for (int i = 0; i < NALARMS; i++)
        fprintf(f, "ALARM%d=%02d:%02d,%d\n", i + 1, alarms[i].h, alarms[i].m, alarms[i].on);
    safe_commit(f, p);
}

static void now_tm(struct tm *out)
{
    time_t t = time(NULL);
    struct tm *g = gmtime(&t);   // the RTC holds local time, so no zone maths
    if (g) *out = *g;
    else memset(out, 0, sizeof(*out));
}

// "9:05 PM" (or "21:05" with the 24-hour clock)
static void fmt_hm(char *out, size_t n, int h, int m)
{
    if (clock24) snprintf(out, n, "%02d:%02d", h, m);
    else snprintf(out, n, "%d:%02d %s", (h % 12) ? h % 12 : 12, m, h < 12 ? "AM" : "PM");
}

// just the hour, for small fields: "9A", "12P" (or "21")
static void fmt_hour(char *out, size_t n, int h)
{
    if (clock24) snprintf(out, n, "%02d", h);
    else snprintf(out, n, "%d%c", (h % 12) ? h % 12 : 12, h < 12 ? 'A' : 'P');
}

static int days_in(int year, int mon)
{
    static const u8 d[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    int leap = (year % 4 == 0 && (year % 100 != 0 || year % 400 == 0));
    return d[mon - 1] + (mon == 2 && leap);
}

// 0 = Sunday (Sakamoto's method)
static int weekday_of(int y, int m, int d)
{
    static const u8 t[12] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
    if (m < 3) y--;
    return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7;
}

static void clock_fields_from_now(void)
{
    struct tm t;
    now_tm(&t);
    ed_year = t.tm_year + 1900;
    ed_mon = t.tm_mon + 1;
    ed_day = t.tm_mday;
    ed_hour = t.tm_hour;
    ed_min = t.tm_min;
}

static void clock_apply(void)
{
    if (ed_year < 2000) ed_year = 2000;
    if (ed_year > 2099) ed_year = 2099;
    rtcTimeAndDate r = {
        .year = (u8)(ed_year - 2000), .month = (u8)ed_mon, .day = (u8)ed_day,
        .weekday = (u8)weekday_of(ed_year, ed_mon, ed_day),
        .hours = (u8)ed_hour, .minutes = (u8)ed_min, .seconds = 0,
    };
    fifoSendDatamsg(TIME_CH, sizeof(r), (u8 *)&r);
    ed_touched = 0;
    set_status("CLOCK SET");
}

// ---- tabs along the top of a window (Settings, PopPol), all the same width
#define WT_TAB_Y (TITLE_H + 1)
#define WT_TAB_H 11
#define WT_BODY_Y (TITLE_H + WT_TAB_H + 2)

static void draw_win_tabs(const Window *wn, const char *const *names, int n, int sel)
{
    int x = wn->x + 1, w = wn->w - 2, y = wn->y + WT_TAB_Y;
    for (int i = 0; i < n; i++) {
        int x0 = x + i * w / n, x1 = x + (i + 1) * w / n;
        int on = (i == sel);
        rect(x0, y, x1 - x0, WT_TAB_H, on ? (colour_ui() ? HI : BLACK) : WHITE);
        if (i > 0) rect(x0, y, 1, WT_TAB_H, BLACK);
        text((x0 + x1) / 2 - text_w(names[i]) / 2, y + 3, names[i], on ? WHITE : BLACK);
    }
    rect(wn->x, y + WT_TAB_H, wn->w, 1, BLACK);
}

// Which tab is under (cx, cy), or -1.
static int win_tab_at(const Window *wn, int n, int cx, int cy)
{
    if (cy < wn->y + WT_TAB_Y || cy >= wn->y + WT_TAB_Y + WT_TAB_H) return -1;
    int x = wn->x + 1, w = wn->w - 2;
    for (int i = 0; i < n; i++)
        if (cx >= x + i * w / n && cx < x + (i + 1) * w / n) return i;
    return -1;
}

// ---- the date and time fields (Time > Clock > SET)
static const u8 st_field_x[5] = { 8, 46, 72, 106, 134 };

static int st_field_w(int i) { return i == 0 ? 20 : i == 3 ? 14 : 12; }

static int *st_field(int i)
{
    switch (i) {
        case 0: return &ed_year;
        case 1: return &ed_mon;
        case 2: return &ed_day;
        case 3: return &ed_hour;
        default: return &ed_min;
    }
}

static void st_field_step(int i, int dir)
{
    int *v = st_field(i);
    static const short lo[5] = { 2000, 1, 1, 0, 0 };
    short hi[5] = { 2099, 12, (short)days_in(ed_year, ed_mon), 23, 59 };
    *v += dir;
    if (*v > hi[i]) *v = lo[i];
    if (*v < lo[i]) *v = hi[i];
    int dmax = days_in(ed_year, ed_mon);
    if (ed_day > dmax) ed_day = dmax;
    ed_touched = 1;
}

// Year, month, day, hour, minute with arrows above and below, at (x, fy).
static void draw_clock_fields(int x, int fy)
{
    char buf[16];
    if (!ed_touched) clock_fields_from_now();
    for (int i = 0; i < 5; i++) {
        int fx = x + st_field_x[i];
        int v = *st_field(i);
        if (i == 3) fmt_hour(buf, sizeof(buf), v);
        else snprintf(buf, sizeof(buf), i == 0 ? "%04d" : "%02d", v);
        int tw = text_w(buf);
        int bw = st_field_w(i);
        draw_arrow_box(fx + (bw - 10) / 2, fy, 1);
        rect(fx, fy + 12, bw, 9, BLACK);
        rect(fx + 1, fy + 13, bw - 2, 7, WHITE);
        text(fx + (bw - tw) / 2, fy + 14, buf, BLACK);
        draw_arrow_box(fx + (bw - 10) / 2, fy + 23, 0);
        if (i == 0 || i == 1) text(fx + bw + 2, fy + 14, "-", BLACK);
        if (i == 3) text(fx + bw + 4, fy + 14, ":", BLACK);
    }
}

static int click_clock_fields(int x, int fy, int cx, int cy)
{
    for (int i = 0; i < 5; i++) {
        int fx = x + st_field_x[i];
        int bw = st_field_w(i);
        if (in_rect(cx, cy, fx + (bw - 10) / 2, fy, 10, 10)) { st_field_step(i, +1); return 1; }
        if (in_rect(cx, cy, fx + (bw - 10) / 2, fy + 23, 10, 10)) { st_field_step(i, -1); return 1; }
    }
    return 0;
}

#define ST_BAR_X 70

static void draw_level_bar(int x, int y, int n, int level, const char *label)
{
    text(x - ST_BAR_X + 8, y + 2, label, BLACK);
    draw_button(x - 12, y, 10, "-");
    for (int i = 0; i < n; i++) {
        rect(x + i * 12, y, 10, 9, BLACK);
        if (i >= level) rect(x + i * 12 + 1, y + 1, 8, 7, WHITE);
    }
    draw_button(x + n * 12, y, 10, "+");
}

static int level_click(int bx, int by, int n, int *level, int lo, int cx, int cy)
{
    if (in_rect(cx, cy, bx - 12, by, 10, NB_H)) {
        if (*level > lo) (*level)--;
        return 1;
    }
    if (in_rect(cx, cy, bx + n * 12, by, 10, NB_H)) {
        if (*level < n) (*level)++;
        return 1;
    }
    for (int i = 0; i < n; i++)
        if (in_rect(cx, cy, bx + i * 12, by, 10, 9)) {
            *level = (i + 1 == *level && lo == 0) ? i : i + 1;   // tap the top box again to lower
            if (*level < lo) *level = lo;
            return 1;
        }
    return 0;
}

// ---- Settings: six tabs, like the DSi's own System Settings. Whole-DSi
// options live here; options for one app live in that app. The clock itself
// is set in Time (Settings links to it).
enum { SET_DISPLAY, SET_LOOK, SET_SOUND, SET_CLOCK, SET_WIFI, SET_POPPOL, SET_SYSTEM, SET_NTABS };
static const char *const set_tab_names[SET_NTABS] = { "DISPLAY", "LOOK", "SOUND", "CLOCK", "WI-FI",
                                                      "POPPOL", "SYSTEM" };
static int set_tab = SET_DISPLAY;

#define SR(i) (WT_BODY_Y + 5 + (i) * 15)    // settings row i
#define ST_OPT_X 92                          // option buttons start here
#define ST_OPT_W 64

static int profile_name(char *out, int n);
static int profile_bday_ok(void);
static int profile_is_birthday(void);
static u16 profile_colour(void);
static void profile_line(char *buf, size_t n);
static void go_twilight(void);
static void time_open_clock(void);
static void tz_text(char *out, size_t n);
static int tz_known;
static void draw_settings_battery(int x, int y);

static const char *dim_word(void)
{
    switch (dim_secs) {
        case 0:   return "NEVER";
        case 30:  return "AFTER 30 SEC";
        case 60:  return "AFTER 1 MIN";
        default:  return "AFTER 5 MIN";
    }
}

static const char *light_word(void)
{
    int v = prof_get("light");
    if (!prof_get("light.set")) v = 1;
    static const char *const w[4] = { "OFF", "WIRELESS", "CAMERA", "POWER" };
    return w[v & 3];
}

// One labelled row with an option button on the right.
static void st_row(int x, int y, const char *label, const char *value)
{
    text(x + 8, y + 2, label, BLACK);
    draw_button(x + ST_OPT_X, y, ST_OPT_W, value);
}

static int st_row_hit(const Window *wn, int row, int cx, int cy)
{
    return in_rect(cx, cy, wn->x + ST_OPT_X, wn->y + SR(row), ST_OPT_W, NB_H);
}

// ---- Settings > Wi-Fi: networks in range, strongest first. Tap one, then
// JOIN (or tap it twice). A network that needs a password the desktop and
// the console don't know asks for it; once it works it is remembered in
// sd:/_nds/dsi-desktop-wifi.txt. FORGET drops a remembered one.
#define WF_ROWS 5
#define WF_ROW_H 10
#define WF_TOP (SR(0) + 13)
#define WF_BTN_Y (WF_TOP + WF_ROWS * WF_ROW_H + 3)
static net_ap_t wf_list[16];
static int wf_n = 0, wf_scroll = 0;
static char wf_sel[33] = "";
static char wf_msg[40] = "";
static int wf_msg_until = 0;
static int wf_last_row = -1, wf_last_frame = -1000;
static void ask_password(const char *ssid);

static void wf_say(const char *m)
{
    snprintf(wf_msg, sizeof(wf_msg), "%s", m);
    wf_msg_until = frame + 180;
}

static int wf_level(int rssi)
{
    if (rssi < 0) return rssi >= -55 ? 3 : rssi >= -70 ? 2 : 1;
    return rssi >= 30 ? 3 : rssi >= 15 ? 2 : 1;
}

static void draw_wifi_tab(const Window *wn)
{
    int x = wn->x, y = wn->y;
    char buf[64];
    wf_n = net_scan_list(wf_list, 16);
    if (wf_scroll > wf_n - WF_ROWS) wf_scroll = wf_n - WF_ROWS;
    if (wf_scroll < 0) wf_scroll = 0;

    if (frame < wf_msg_until) snprintf(buf, sizeof(buf), "%s", wf_msg);
    else if (net_state() == NET_ONLINE && net_joined_name()[0])
        snprintf(buf, sizeof(buf), "ON %s", net_joined_name());
    else snprintf(buf, sizeof(buf), "%s", net_state_text());
    for (char *c = buf; *c; c++) *c = (char)toupper((unsigned char)*c);
    char clip[48];
    clip_copy(clip, sizeof(clip), buf, (wn->w - 50) / 4);
    text(x + 8, y + SR(0) + 2, clip, BLACK);
    draw_button(x + wn->w - 36, y + SR(0), 30, "SCAN");

    int top = y + WF_TOP;
    frame_rect(x + 6, top - 1, wn->w - 22, WF_ROWS * WF_ROW_H + 2, BLACK);
    if (wf_n == 0)
        text(x + 12, top + 12, net_state() == NET_SCANNING ? "LOOKING FOR NETWORKS..." :
                               "TAP SCAN TO LOOK FOR NETWORKS", BLACK);
    for (int r = 0; r < WF_ROWS && wf_scroll + r < wf_n; r++) {
        const net_ap_t *a = &wf_list[wf_scroll + r];
        int ry = top + r * WF_ROW_H;
        int on = strcmp(a->ssid, wf_sel) == 0;
        u8 fg = on ? WHITE : BLACK;
        if (on) rect(x + 7, ry, wn->w - 24, WF_ROW_H, BLACK);
        int lv = wf_level(a->rssi);                      // signal bars
        for (int b = 0; b < 3; b++)
            rect(x + 10 + b * 3, ry + 7 - b * 2, 2, 2 + b * 2, b < lv ? fg : (on ? BLACK : WHITE));
        for (int b = lv; b < 3; b++)
            rect(x + 10 + b * 3, ry + 7, 2, 1, fg);
        static const char *const sec[4] = { "OPEN", "WEP", "WPA!", "WPA2" };
        const char *tag = a->saved ? "SAVED" : a->in_console ? "DSI" : sec[a->security & 3];
        clip_copy(clip, sizeof(clip), a->ssid, (wn->w - 72) / 4);
        for (char *c = clip; *c; c++) *c = (char)toupper((unsigned char)*c);
        text(x + 22, ry + 2, clip, fg);
        text(x + wn->w - 20 - text_w(tag), ry + 2, tag, fg);
    }
    if (wf_n > WF_ROWS) {
        draw_arrow_box(x + wn->w - 14, top, 1);
        draw_arrow_box(x + wn->w - 14, top + WF_ROWS * WF_ROW_H - 10, 0);
    }
    draw_button(x + 8, y + WF_BTN_Y, 30, "JOIN");
    draw_button(x + 42, y + WF_BTN_Y, 34, "FORGET");
    text(x + 82, y + WF_BTN_Y + 2, "WEP, WPA2 OR OPEN", BLACK);
}

static const net_ap_t *wf_selected(void)
{
    for (int i = 0; i < wf_n; i++)
        if (strcmp(wf_list[i].ssid, wf_sel) == 0) return &wf_list[i];
    return NULL;
}

static void wf_join(void)
{
    const net_ap_t *a = wf_selected();
    if (!a) { wf_say("PICK A NETWORK FIRST"); sound_beep(); return; }
    if (a->security == 2) { wf_say("OLD WPA ISN'T SUPPORTED: USE WPA2"); sound_beep(); return; }
    if (a->security == 3 && !isDSiMode()) { wf_say("WPA2 NEEDS DSI MODE"); sound_beep(); return; }
    if (a->saved || a->in_console) net_join(a->ssid, NULL);
    else if (a->security == 0) net_join(a->ssid, "");
    else ask_password(a->ssid);
}

static void click_wifi_tab(Window *wn, int cx, int cy)
{
    int x = wn->x, y = wn->y, top = y + WF_TOP;
    if (in_rect(cx, cy, x + wn->w - 36, y + SR(0), 30, NB_H)) { net_scan_start(); return; }
    if (wf_n > WF_ROWS && in_rect(cx, cy, x + wn->w - 14, top, 10, 10)) { wf_scroll--; return; }
    if (wf_n > WF_ROWS && in_rect(cx, cy, x + wn->w - 14, top + WF_ROWS * WF_ROW_H - 10, 10, 10)) {
        wf_scroll++;
        return;
    }
    if (in_rect(cx, cy, x + 7, top, wn->w - 24, WF_ROWS * WF_ROW_H)) {
        int i = wf_scroll + (cy - top) / WF_ROW_H;
        if (i >= wf_n) return;
        snprintf(wf_sel, sizeof(wf_sel), "%s", wf_list[i].ssid);
        if (i == wf_last_row && frame - wf_last_frame < 25) { wf_last_row = -1; wf_join(); return; }
        wf_last_row = i;
        wf_last_frame = frame;
        return;
    }
    if (in_rect(cx, cy, x + 8, y + WF_BTN_Y, 30, NB_H)) wf_join();
    else if (in_rect(cx, cy, x + 42, y + WF_BTN_Y, 34, NB_H)) {
        const net_ap_t *a = wf_selected();
        if (a && a->saved) { net_forget(a->ssid); wf_say("FORGOTTEN"); }
        else { wf_say(a ? "ONLY ONES ADDED HERE CAN BE FORGOTTEN" : "PICK A NETWORK FIRST"); sound_beep(); }
    }
}

static void draw_settings_body(const Window *wn)
{
    int x = wn->x, y = wn->y;
    char buf[64];
    draw_win_tabs(wn, set_tab_names, SET_NTABS, set_tab);
    switch (set_tab) {
    case SET_DISPLAY:
        draw_level_bar(x + ST_BAR_X, y + SR(0), 5, set_bright, "BRIGHTNESS");
        st_row(x, y + SR(1), "DIM SCREENS", dim_word());
        st_row(x, y + SR(2), "IDLE WI-FI", wifi_idle_off ? "TURN OFF" : "KEEP ON");
        text(x + 8, y + SR(3) + 2, "DIMMING AND WI-FI OFF SAVE BATTERY.", BLACK);
        draw_settings_battery(x, y + SR(4) + 4);
        break;
    case SET_LOOK: {
        st_row(x, y + SR(0), "THEME", theme_names[theme]);
        st_row(x, y + SR(1), "WINDOW BUTTONS", btn_lights ? "TRAFFIC LIGHTS" : "CLASSIC BOX");
        char wn_[20];
        clip_copy(wn_, sizeof(wn_), wall_name(), 15);
        st_row(x, y + SR(2), "WALLPAPER", wn_);
        text(x + 8, y + SR(3) + 2, "TAP FOR THE NEXT. DRAWINGS COME LAST.", BLACK);
        static const u8 sw[8] = { WHITE, BLACK, DESK, DESK2, HI, GOLD, CORAL, MINT };
        for (int i = 0; i < 8 && colour_ui(); i++) {
            frame_rect(x + 8 + i * 12, y + SR(4), 10, 9, BLACK);
            rect(x + 9 + i * 12, y + SR(4) + 1, 8, 7, sw[i]);
        }
        break;
    }
    case SET_SOUND:
        draw_level_bar(x + ST_BAR_X, y + SR(0), 4, set_volume, "VOLUME");
        if (set_volume == 0) text(x + ST_BAR_X + 4 * 12 + 14, y + SR(0) + 2, "OFF", BLACK);
        st_row(x, y + SR(1), "CLICKS + BEEPS", ui_sounds ? "ON" : "OFF");
        st_row(x, y + SR(2), "STARTUP CHIME", startup_chime ? "ON" : "OFF");
        text(x + 8, y + SR(3) + 2, "VOLUME SETS MUSIC AND ALARMS TOO.", BLACK);
        break;
    case SET_CLOCK: {
        struct tm t;
        now_tm(&t);
        char hm[12];
        fmt_hm(hm, sizeof(hm), t.tm_hour, t.tm_min);
        snprintf(buf, sizeof(buf), "NOW  %04d-%02d-%02d  %s", t.tm_year + 1900, t.tm_mon + 1,
                 t.tm_mday, hm);
        text(x + 8, y + SR(0) + 2, buf, BLACK);
        st_row(x, y + SR(1), "CLOCK STYLE", clock24 ? "24 HOUR" : "12 HOUR");
        if (tz_known) { char z[16]; tz_text(z, sizeof(z)); snprintf(buf, sizeof(buf), "TIME ZONE  %s", z); }
        else snprintf(buf, sizeof(buf), "TIME ZONE  NOT SET (USE SYNC)");
        text(x + 8, y + SR(2) + 2, buf, BLACK);
        st_row(x, y + SR(3), "SET OR SYNC", "OPEN TIME");
        text(x + 8, y + SR(4) + 2, "THE CLOCK IS SET IN TIME > CLOCK.", BLACK);
        break;
    }
    case SET_WIFI:
        draw_wifi_tab(wn);
        break;
    case SET_POPPOL:
        st_row(x, y + SR(0), "TIPS", tips_on() ? "ON" : "OFF");
        st_row(x, y + SR(1), "VOICE BIPS", voice_on() ? "ON" : "OFF");
        st_row(x, y + SR(2), "TALK LIGHT", light_word());
        st_row(x, y + SR(3), "HIS ANSWERS", "EDIT");
        text(x + 8, y + SR(4) + 2, "YOU CAN ALSO TELL POPPOL \"TIPS OFF\".", BLACK);
        break;
    default: {
        char nm[16];
        BG_PALETTE[ACCENT] = profile_colour();
        rect(x + 8, y + SR(0) + 1, 6, 6, BLACK);
        rect(x + 9, y + SR(0) + 2, 4, 4, ACCENT);
        profile_line(buf, sizeof(buf));
        text(x + 17, y + SR(0) + 1, buf, BLACK);
        snprintf(buf, sizeof(buf), "BUILD %s  -  %s", BUILD_TAG, isDSiMode() ? "DSI MODE" : "DS MODE");
        text(x + 8, y + SR(1) + 2, buf, BLACK);
        (void)nm;
        draw_button(x + 8, y + SR(2), 60, "RESCUE MENU");
        draw_button(x + 74, y + SR(2), 50, "SHUT DOWN");
        text(x + 8, y + SR(3) + 2, "RESCUE MENU STARTS TWILIGHT MENU++.", BLACK);
        text(x + 8, y + SR(4) + 2, "NAME AND BIRTHDAY: DSI SETTINGS.", BLACK);
        break;
    }
    }
}

static void click_settings(Window *wn, int cx, int cy)
{
    int t = win_tab_at(wn, SET_NTABS, cx, cy);
    if (t >= 0) {
        // opening WI-FI looks for networks, unless we're already on one
        if (t == SET_WIFI && set_tab != SET_WIFI &&
            (net_state() == NET_OFF || net_state() == NET_FAILED))
            net_scan_start();
        set_tab = t;
        return;
    }
    int x = wn->x, y = wn->y;
    switch (set_tab) {
    case SET_DISPLAY:
        if (level_click(x + ST_BAR_X, y + SR(0), 5, &set_bright, 1, cx, cy)) {
            systemSetBacklightLevel((u32)set_bright);
            settings_save();
        } else if (st_row_hit(wn, 1, cx, cy)) {
            dim_secs = dim_secs == 30 ? 60 : dim_secs == 60 ? 300 : dim_secs == 0 ? 30 : 0;
            settings_save();
        } else if (st_row_hit(wn, 2, cx, cy)) {
            wifi_idle_off = !wifi_idle_off;
            settings_save();
        }
        break;
    case SET_LOOK:
        if (st_row_hit(wn, 0, cx, cy)) {
            theme = (theme + 1) % TH_N;
            theme_apply();
            settings_save();
        } else if (st_row_hit(wn, 1, cx, cy)) {
            btn_lights = !btn_lights;
            settings_save();
        } else if (st_row_hit(wn, 2, cx, cy)) {
            wall_next();
            settings_save();
        }
        break;
    case SET_SOUND:
        if (level_click(x + ST_BAR_X, y + SR(0), 4, &set_volume, 0, cx, cy)) {
            apply_volume();
            sound_tick();
            settings_save();
        } else if (st_row_hit(wn, 1, cx, cy)) {
            ui_sounds = !ui_sounds;
            sound_set_ui(ui_sounds);
            sound_tick();
            settings_save();
        } else if (st_row_hit(wn, 2, cx, cy)) {
            startup_chime = !startup_chime;
            settings_save();
        }
        break;
    case SET_CLOCK:
        if (st_row_hit(wn, 1, cx, cy)) {
            clock24 = !clock24;
            settings_save();
        } else if (st_row_hit(wn, 3, cx, cy)) {
            time_open_clock();
        }
        break;
    case SET_WIFI:
        click_wifi_tab(wn, cx, cy);
        break;
    case SET_POPPOL:
        if (st_row_hit(wn, 0, cx, cy)) prof_set("tips", !tips_on());
        else if (st_row_hit(wn, 1, cx, cy)) prof_set("voice", !voice_on());
        else if (st_row_hit(wn, 2, cx, cy)) {
            int v = prof_get("light");
            if (!prof_get("light.set")) v = 1;
            prof_set("light", (v + 1) & 3);
            prof_set("light.set", 1);
        } else if (st_row_hit(wn, 3, cx, cy)) {
            char p[96];
            find_card_root();
            snprintf(p, sizeof(p), "%s_nds/poppol/facts.txt", card_root);
            if (note_load(p)) open_window("NOTEBOOK");
        }
        break;
    case SET_SYSTEM:
        if (in_rect(cx, cy, x + 8, y + SR(2), 60, NB_H)) go_twilight();
        else if (in_rect(cx, cy, x + 74, y + SR(2), 50, NB_H)) {
            music_stop();
            net_off();
            systemShutDown();
        }
        break;
    }
}

static void draw_settings_battery(int x, int y)
{
    char buf[48];
    unsigned lvl = (unsigned)battery_level();
    const char *word = lvl >= 12 ? "FULL" : lvl >= 7 ? "GOOD" : lvl >= 3 ? "LOW" : "EMPTY";
    snprintf(buf, sizeof(buf), "BATTERY  %s%s", isDSiMode() ? word : (lvl >= 12 ? "OK" : "LOW"),
             battery_charging() ? "  CHARGING" : "");
    draw_battery(x + 8, y - 1);
    text(x + 8 + BATT_W + 6, y, buf, BLACK);
}

// ---------------------------------------------------------------- profile
// The owner's name, birthday and favourite colour, from the console's own
// user settings (the ARM7 reads them at startup). Read only: changing them
// is left to the DSi's System Settings, so nothing here writes to the console.

// The name in capitals (letters the font lacks become '?'). Returns its
// length, 0 if no name is set.
static int profile_name(char *out, int n)
{
    int len = PersonalData->nameLen;
    if (len > 10) len = 10;
    int o = 0;
    for (int i = 0; i < len && o < n - 1; i++) {
        int c = (u16)PersonalData->name[i];
        if (c >= 'a' && c <= 'z') c -= 32;
        out[o++] = (c >= 32 && c < 127) ? (char)c : '?';
    }
    while (o > 0 && out[o - 1] == ' ') o--;
    out[o] = 0;
    return o;
}

// The same with only the first letter a capital ("MASON" -> "Mason"), for
// PopPol, who writes in mixed case.
static int profile_name_word(char *out, int n)
{
    int l = profile_name(out, n);
    for (int i = 1; i < l; i++)
        if (out[i] >= 'A' && out[i] <= 'Z' && out[i - 1] != ' ') out[i] += 32;
    return l;
}

static int profile_bday_ok(void)
{
    int m = PersonalData->birthMonth, d = PersonalData->birthDay;
    return m >= 1 && m <= 12 && d >= 1 && d <= 31;
}

static void now_tm(struct tm *out);
static int profile_is_birthday(void)
{
    if (!profile_bday_ok()) return 0;
    struct tm t;
    now_tm(&t);
    return t.tm_mon + 1 == PersonalData->birthMonth && t.tm_mday == PersonalData->birthDay;
}

static const char *const month_abbr[12] = { "JAN", "FEB", "MAR", "APR", "MAY", "JUN",
                                            "JUL", "AUG", "SEP", "OCT", "NOV", "DEC" };

// The 16 colours System Settings offers, in its order.
static u16 profile_colour(void)
{
    static const u16 col[16] = {
        RGB15(12, 16, 19), RGB15(23, 10, 2),  RGB15(31, 0, 3),   RGB15(31, 17, 25),
        RGB15(31, 18, 0),  RGB15(30, 28, 0),  RGB15(21, 31, 0),  RGB15(0, 31, 0),
        RGB15(0, 20, 7),   RGB15(9, 27, 17),  RGB15(6, 23, 30),  RGB15(0, 11, 30),
        RGB15(0, 0, 18),   RGB15(17, 0, 26),  RGB15(26, 0, 29),  RGB15(31, 0, 18),
    };
    return col[PersonalData->theme & 15];
}

// "MASON'S DSI - BIRTHDAY MAR 4" (or a birthday greeting)
static void profile_line(char *buf, size_t n)
{
    char nm[16];
    if (profile_name(nm, sizeof(nm))) {
        if (profile_is_birthday())
            snprintf(buf, n, "HAPPY BIRTHDAY, %s!", nm);
        else if (profile_bday_ok())
            snprintf(buf, n, "%s'S DSI - BIRTHDAY %s %d", nm,
                     month_abbr[PersonalData->birthMonth - 1], PersonalData->birthDay);
        else
            snprintf(buf, n, "%s'S DSI", nm);
    } else {
        snprintf(buf, n, "A CLASSIC-STYLE DESKTOP FOR THE DSI.");
    }
}

// ---------------------------------------------------------------- about
static void draw_about_body(const Window *wn)
{
    int x = wn->x + 8, y = wn->y + TITLE_H + 6;
    char buf[40];
    text_s(x, y, "DSI DESKTOP", BLACK, 2);
    snprintf(buf, sizeof(buf), "BUILD %s  -  %s", BUILD_TAG, isDSiMode() ? "DSI MODE" : "DS MODE");
    text(x, y + 16, buf, BLACK);

    // whose DSi this is, with a swatch of their favourite colour
    BG_PALETTE[ACCENT] = profile_colour();
    profile_line(buf, sizeof(buf));
    rect(x, y + 28, 6, 6, BLACK);
    rect(x + 1, y + 29, 4, 4, ACCENT);
    text(x + 9, y + 28, buf, BLACK);
    static const char *const lines[] = {
        "", "",
        "A OR L  CLICK, HOLD TO DRAG",
        "Y / B   SCROLL UP / DOWN",
        "Y       SPACES (NOTHING TO SCROLL)",
        "SELECT  KEYS/PAD, HOLD FOR POPPOL",
        "START   LEAVE THE DESKTOP", "",
        "MADE WITH BLOCKSDS. LIBNDS: ZLIB.",
        "MAXMOD: ISC, (C) M. JOHNSON,",
        "A. NINO DIAZ, LORENZOOONE.",
    };
    for (unsigned i = 0; i < sizeof(lines) / sizeof(lines[0]); i++)
        text(x, y + 28 + (int)i * 8, lines[i], BLACK);
}

// ---------------------------------------------------------------- Time
// Clock, alarms, a countdown timer and a stopwatch. Alarms and the timer are
// checked every frame from the main loop, so they ring whatever window is in
// front (but only while the desktop is running: a switched-off DSi can't
// ring). Alarms ring every day and are kept in the settings file.
//
// The timer and stopwatch count VBlanks with an interrupt, so they keep
// exact time even when a frame is slow. The DS screen refreshes 59.8261
// times a second.

static volatile u32 vbl_count = 0;
static void vbl_handler(void) { vbl_count++; }
static u32 vbl_to_cs(u32 v) { return (u32)((u64)v * 100000 / 59826); }   // centiseconds
static u32 secs_to_vbl(u32 s) { return (u32)((u64)s * 59826 / 1000); }

#define TM_CLOCK 0
#define TM_ALARMS 1
#define TM_TIMER 2
#define TM_WATCH 3
static int tm_tab = TM_CLOCK;

// alarms (the array itself sits next to the settings code that saves it)
static int alarm_last_min = -1;     // minute of the day we last checked
static int snooze_at = -1;          // minute of the day to ring again, or -1

// countdown timer
static u32 tmr_set = 5 * 60;        // seconds it is set to
static int tmr_state = 0;           // 0 idle, 1 running, 2 paused
static u32 tmr_end = 0;             // vbl_count when it runs out (running)
static u32 tmr_left = 0;            // VBlanks left (paused)

// stopwatch
static int sw_state = 0;            // 0 stopped, 1 running
static u32 sw_start = 0, sw_acc = 0;
static u32 sw_laps[3];
static int sw_nlaps = 0;

// ringing
#define RING_NONE 0
#define RING_ALARM 1
#define RING_TIMER 2
static int ring_kind = RING_NONE;
static char ring_text[32];
static u32 ring_since = 0;
static int ring_music = 0;          // music was playing and is paused for the ring

static int minute_of_day(void)
{
    struct tm t;
    now_tm(&t);
    return t.tm_hour * 60 + t.tm_min;
}

static int any_alarm_on(void)
{
    for (int i = 0; i < NALARMS; i++)
        if (alarms[i].on) return 1;
    return snooze_at >= 0;
}

// Minutes until the next alarm, or -1 if none is on.
static int next_alarm_in(int *which)
{
    int now = minute_of_day(), best = -1;
    for (int i = 0; i < NALARMS; i++) {
        if (!alarms[i].on) continue;
        int d = (alarms[i].h * 60 + alarms[i].m - now + 1440) % 1440;
        if (d == 0) d = 1440;
        if (best < 0 || d < best) { best = d; if (which) *which = i; }
    }
    return best;
}

static void ring_start(int kind, const char *msg)
{
    if (ring_kind == RING_NONE && music_state() == MUSIC_PLAYING) {
        music_pause();
        ring_music = 1;
    }
    ring_kind = kind;
    clip_copy(ring_text, sizeof(ring_text), msg, (int)sizeof(ring_text) - 1);
    ring_since = vbl_count;
    // ring even if Settings has the sounds turned down
    if (set_volume < 3) soundSetMasterVolume(127 * 3 / 4);
    sound_alarm();
}

static void ring_stop(int snooze)
{
    if (ring_kind == RING_ALARM && snooze)
        snooze_at = (minute_of_day() + 5) % 1440;
    ring_kind = RING_NONE;
    apply_volume();
    if (ring_music) music_resume();
    ring_music = 0;
}

// For other parts of the desktop (and PopPol later): turn on an alarm for
// h:m, using a free slot or the first one. Returns the slot.
static __attribute__((unused)) int time_set_alarm(int h, int m)
{
    int slot = 0;
    for (int i = 0; i < NALARMS; i++)
        if (alarms[i].on && alarms[i].h == h && alarms[i].m == m) return i;
    for (int i = 0; i < NALARMS; i++)
        if (!alarms[i].on) { slot = i; break; }
    alarms[slot].h = (u8)h;
    alarms[slot].m = (u8)m;
    alarms[slot].on = 1;
    settings_save();
    return slot;
}

static void time_start_timer(u32 secs)
{
    tmr_set = secs;
    tmr_end = vbl_count + secs_to_vbl(secs);
    tmr_state = 1;
}

// Every frame. Returns 1 when something on screen should change.
static int time_tick(void)
{
    int changed = 0;
    if (ring_kind != RING_NONE) {
        u32 t = vbl_count - ring_since;
        // ding every 1.5 s for two minutes, then wait quietly to be stopped
        if (t < secs_to_vbl(120) && t % 90 == 0 && t) sound_alarm();
    }

    int now = minute_of_day();
    if (now != alarm_last_min) {
        if (alarm_last_min >= 0) {       // not on the first frame after starting
            for (int i = 0; i < NALARMS; i++)
                if (alarms[i].on && alarms[i].h * 60 + alarms[i].m == now) {
                    char b[32];
                    char hm[12];
                    fmt_hm(hm, sizeof(hm), alarms[i].h, alarms[i].m);
                    snprintf(b, sizeof(b), "ALARM  %s", hm);
                    ring_start(RING_ALARM, b);
                    changed = 1;
                }
            if (snooze_at == now) {
                snooze_at = -1;
                ring_start(RING_ALARM, "SNOOZE IS OVER");
                changed = 1;
            }
        }
        alarm_last_min = now;
        changed = 1;                     // the menu-bar clock moved on
    }

    if (tmr_state == 1 && (int)(vbl_count - tmr_end) >= 0) {
        tmr_state = 0;
        ring_start(RING_TIMER, "TIME'S UP");
        changed = 1;
    }
    return changed;
}

static u32 tmr_left_vbl(void)
{
    if (tmr_state == 1) return (int)(tmr_end - vbl_count) > 0 ? tmr_end - vbl_count : 0;
    if (tmr_state == 2) return tmr_left;
    return secs_to_vbl(tmr_set);
}

static u32 sw_elapsed(void)
{
    return sw_acc + (sw_state ? vbl_count - sw_start : 0);
}

// ---- drawing
static void draw_line(int x0, int y0, int x1, int y1, u8 c)
{
    int dx = abs(x1 - x0), dy = -abs(y1 - y0);
    int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx + dy;
    for (;;) {
        px(x0, y0, c);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

static void draw_circle(int cx, int cy, int r, u8 c)
{
    int x = r, y = 0, err = 1 - r;
    while (x >= y) {
        px(cx + x, cy + y, c); px(cx - x, cy + y, c);
        px(cx + x, cy - y, c); px(cx - x, cy - y, c);
        px(cx + y, cy + x, c); px(cx - y, cy + x, c);
        px(cx + y, cy - x, c); px(cx - y, cy - x, c);
        y++;
        if (err < 0) err += 2 * y + 1;
        else { x--; err += 2 * (y - x) + 1; }
    }
}

static const s16 sin60[60] = {
    0, 107, 213, 316, 416, 512, 602, 685, 761, 828, 887, 935, 974, 1002, 1018,
    1024, 1018, 1002, 974, 935, 887, 828, 761, 685, 602, 512, 416, 316, 213, 107,
    0, -107, -213, -316, -416, -512, -602, -685, -761, -828, -887, -935, -974, -1002, -1018,
    -1024, -1018, -1002, -974, -935, -887, -828, -761, -685, -602, -512, -416, -316, -213, -107,
};

// a hand pointing at step (0..59) of the dial, len pixels long
static void draw_hand(int cx, int cy, int step, int len, int thick)
{
    int s = sin60[step % 60], c = sin60[(step + 15) % 60];
    int ex = cx + s * len / 1024, ey = cy - c * len / 1024;
    draw_line(cx, cy, ex, ey, BLACK);
    if (thick) {
        draw_line(cx + 1, cy, ex + 1, ey, BLACK);
        draw_line(cx, cy + 1, ex, ey + 1, BLACK);
    }
}

static void fmt_mmss(char *out, size_t n, u32 secs)
{
    if (secs >= 3600)
        snprintf(out, n, "%lu:%02lu:%02lu", (unsigned long)(secs / 3600),
                 (unsigned long)(secs / 60 % 60), (unsigned long)(secs % 60));
    else
        snprintf(out, n, "%02lu:%02lu", (unsigned long)(secs / 60), (unsigned long)(secs % 60));
}

static void text_center(int cx, int y, const char *s, int sc)
{
    text_s(cx - text_w_s(s, sc) / 2, y, s, BLACK, sc);
}

#define TM_TAB_Y (TITLE_H + 1)
#define TM_TAB_H 11
#define TM_BODY_Y (TITLE_H + TM_TAB_H + 2)
static const char *const tm_tab_names[4] = { "CLOCK", "ALARMS", "TIMER", "STOPWATCH" };
static const u8 tm_tab_x[5] = { 1, 40, 87, 129, 199 };    // edges, for a 200-wide window

// alarm rows
#define AL_Y0 (TM_BODY_Y + 6)
#define AL_PITCH 17
#define AL_BOX_X 8
#define AL_H_X 24      // [-] at x, value at x+12, [+] at x+28
#define AL_M_X 70

// timer and stopwatch buttons
#define TB_Y1 (TM_BODY_Y + 38)
#define TB_Y2 (TM_BODY_Y + 52)
static const u8 tb_step_x[4] = { 14, 58, 102, 146 };
static const char *const tb_step_lab[4] = { "-1 MIN", "+1 MIN", "-10 SEC", "+10 SEC" };

#define TC_ROW_Y 72
#define TC_SYNC_X 80
#define TC_TZ_X 114
static int tz_min, tz_known, sync_msg_until;
static char sync_msg[32];
static void tz_text(char *out, size_t n);
static void clock_sync_start(void);
static void tz_step(int dir);

// SET on the clock tab: the date and time fields, OK and CANCEL.
static int tc_edit = 0;
#define TC_ED_BTN_X 162

static void draw_time_clock(const Window *wn)
{
    int x = wn->x, y = wn->y + TM_BODY_Y;
    if (tc_edit) {
        draw_clock_fields(x, y + 6);
        draw_button(x + TC_ED_BTN_X, y + 18, 30, "OK");
        draw_button(x + TC_ED_BTN_X, y + 30, 30, "CANCEL");
        text(x + 8, y + 44, "CHANGE THE DATE AND TIME, THEN OK.", BLACK);
        draw_button(x + 8, y + TC_ROW_Y, 40, clock24 ? "24 HOUR" : "12 HOUR");
        return;
    }
    struct tm t;
    now_tm(&t);

    // dial
    int ccx = x + 38, ccy = y + 38, r = 32;
    draw_circle(ccx, ccy, r, BLACK);
    draw_circle(ccx, ccy, r - 1, BLACK);
    for (int i = 0; i < 60; i += 5) {
        int s = sin60[i], c = sin60[(i + 15) % 60];
        int len = (i % 15 == 0) ? 5 : 3;
        draw_line(ccx + s * (r - 2) / 1024, ccy - c * (r - 2) / 1024,
                  ccx + s * (r - 2 - len) / 1024, ccy - c * (r - 2 - len) / 1024, BLACK);
    }
    draw_hand(ccx, ccy, (t.tm_hour % 12) * 5 + t.tm_min / 12, 16, 1);
    draw_hand(ccx, ccy, t.tm_min, 24, 1);
    draw_hand(ccx, ccy, t.tm_sec, 26, 0);
    rect(ccx - 1, ccy - 1, 3, 3, BLACK);

    // digital time and date
    char buf[40];
    int rx = x + 136;
    if (clock24) {
        snprintf(buf, sizeof(buf), "%02d:%02d", t.tm_hour, t.tm_min);
        text_center(rx, y + 12, buf, 3);
        snprintf(buf, sizeof(buf), ":%02d", t.tm_sec);
    } else {
        fmt_hm(buf, sizeof(buf), t.tm_hour, t.tm_min);     // "9:05 PM"
        text_center(rx, y + 12, buf, 3);
        snprintf(buf, sizeof(buf), ":%02d", t.tm_sec);
    }
    text_center(rx, y + 34, buf, 2);
    static const char *const wd[7] = { "SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT" };
    static const char *const mn[12] = { "JAN", "FEB", "MAR", "APR", "MAY", "JUN",
                                        "JUL", "AUG", "SEP", "OCT", "NOV", "DEC" };
    int wdi = weekday_of(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
    snprintf(buf, sizeof(buf), "%s %d %s %d", wd[wdi], t.tm_mday, mn[t.tm_mon], t.tm_year + 1900);
    text_center(rx, y + 50, buf, 1);

    int which = 0, in = next_alarm_in(&which);
    if (in >= 0)
    {
        char hm[12];
        fmt_hm(hm, sizeof(hm), alarms[which].h, alarms[which].m);
        snprintf(buf, sizeof(buf), "NEXT ALARM %s", hm);
    }
    else
        snprintf(buf, sizeof(buf), "NO ALARMS ON");
    text_center(rx, y + 62, buf, 1);

    // set it by hand, or from the internet; the zone shows once it is known
    draw_button(x + 8, y + TC_ROW_Y, 28, "SET");
    draw_button(x + TC_SYNC_X, y + TC_ROW_Y, 28, "SYNC");
    if (frame < sync_msg_until) {
        text(x + TC_SYNC_X + 32, y + TC_ROW_Y + 2, sync_msg, BLACK);
    } else if (tz_known) {
        draw_button(x + TC_TZ_X, y + TC_ROW_Y, 10, "-");
        tz_text(buf, sizeof(buf));
        text_center(x + TC_TZ_X + 33, y + TC_ROW_Y + 2, buf, 1);
        draw_button(x + TC_TZ_X + 56, y + TC_ROW_Y, 10, "+");
    } else {
        text(x + TC_SYNC_X + 32, y + TC_ROW_Y + 2, "SET FROM THE INTERNET", BLACK);
    }
}

static void draw_time_alarms(const Window *wn)
{
    int x = wn->x, y = wn->y;
    char buf[32];
    for (int i = 0; i < NALARMS; i++) {
        int ry = y + AL_Y0 + i * AL_PITCH;
        // on/off box
        rect(x + AL_BOX_X, ry, 9, 9, BLACK);
        rect(x + AL_BOX_X + 1, ry + 1, 7, 7, alarms[i].on ? BLACK : WHITE);
        if (alarms[i].on) rect(x + AL_BOX_X + 3, ry + 3, 3, 3, WHITE);
        // hour and minute with - and + on each side
        for (int f = 0; f < 2; f++) {
            int fx = x + (f ? AL_M_X : AL_H_X);
            draw_button(fx, ry, 10, "-");
            if (f) snprintf(buf, sizeof(buf), "%02d", alarms[i].m);
            else fmt_hour(buf, sizeof(buf), alarms[i].h);
            rect(fx + 12, ry, 14, 9, BLACK);
            rect(fx + 13, ry + 1, 12, 7, WHITE);
            text(fx + 13 + (12 - text_w(buf)) / 2, ry + 2, buf, BLACK);
            draw_button(fx + 28, ry, 10, "+");
        }
        text(x + AL_M_X - 6, ry + 2, ":", BLACK);
        if (alarms[i].on) {
            int d = (alarms[i].h * 60 + alarms[i].m - minute_of_day() + 1440) % 1440;
            if (d == 0) d = 1440;
            snprintf(buf, sizeof(buf), "IN %dH %02dM", d / 60, d % 60);
        } else {
            snprintf(buf, sizeof(buf), "OFF");
        }
        text(x + 120, ry + 2, buf, BLACK);
    }
    int by = y + AL_Y0 + NALARMS * AL_PITCH + 1;
    if (snooze_at >= 0) {
        char hm[12];
        fmt_hm(hm, sizeof(hm), snooze_at / 60, snooze_at % 60);
        snprintf(buf, sizeof(buf), "SNOOZING UNTIL %s", hm);
        text(x + 8, by, buf, BLACK);
    } else {
        text(x + 8, by, "TAP A BOX TO TURN AN ALARM ON. DAILY.", BLACK);
    }
}

static void draw_time_timer(const Window *wn)
{
    int x = wn->x, y = wn->y;
    char buf[24];
    u32 left = tmr_left_vbl();
    u32 secs = (vbl_to_cs(left) + 99) / 100;     // round up, like a kitchen timer
    fmt_mmss(buf, sizeof(buf), secs);
    text_center(x + wn->w / 2, y + TM_BODY_Y + 8, buf, 4);
    const char *st = tmr_state == 1 ? "RUNNING" : tmr_state == 2 ? "STOPPED - START GOES ON" : "SET THE TIME, THEN START";
    text_center(x + wn->w / 2, y + TM_BODY_Y + 30, st, 1);
    for (int i = 0; i < 4; i++)
        draw_button(x + tb_step_x[i], y + TB_Y1, 40, tb_step_lab[i]);
    draw_button(x + 36, y + TB_Y2, 60, tmr_state == 1 ? "STOP" : "START");
    draw_button(x + 104, y + TB_Y2, 60, "RESET");
}

static void draw_time_watch(const Window *wn)
{
    int x = wn->x, y = wn->y;
    char buf[40];
    u32 cs = vbl_to_cs(sw_elapsed());
    snprintf(buf, sizeof(buf), "%02lu:%02lu.%02lu", (unsigned long)(cs / 6000 % 100),
             (unsigned long)(cs / 100 % 60), (unsigned long)(cs % 100));
    text_center(x + wn->w / 2, y + TM_BODY_Y + 8, buf, 3);
    for (int i = 0; i < sw_nlaps; i++) {
        u32 l = vbl_to_cs(sw_laps[i]);
        snprintf(buf, sizeof(buf), "LAP %d  %02lu:%02lu.%02lu", i + 1, (unsigned long)(l / 6000 % 100),
                 (unsigned long)(l / 100 % 60), (unsigned long)(l % 100));
        text(x + 60, y + TM_BODY_Y + 28 + i * 7, buf, BLACK);
    }
    if (sw_nlaps == 0) text_center(x + wn->w / 2, y + TM_BODY_Y + 30, "TAP START", 1);
    draw_button(x + 20, y + TB_Y2, 50, sw_state ? "STOP" : "START");
    draw_button(x + 75, y + TB_Y2, 50, "LAP");
    draw_button(x + 130, y + TB_Y2, 50, "RESET");
}

static void draw_time_body(const Window *wn)
{
    int x = wn->x, y = wn->y;
    for (int i = 0; i < 4; i++) {
        int tx = x + tm_tab_x[i], tw = tm_tab_x[i + 1] - tm_tab_x[i];
        int on = (i == tm_tab);
        rect(tx, y + TM_TAB_Y, tw, TM_TAB_H, on ? BLACK : WHITE);
        if (i > 0) rect(tx, y + TM_TAB_Y, 1, TM_TAB_H, BLACK);
        text(tx + (tw - text_w(tm_tab_names[i])) / 2, y + TM_TAB_Y + 3, tm_tab_names[i], on ? WHITE : BLACK);
    }
    rect(x, y + TM_TAB_Y + TM_TAB_H, wn->w, 1, BLACK);
    switch (tm_tab) {
        case TM_CLOCK:  draw_time_clock(wn); break;
        case TM_ALARMS: draw_time_alarms(wn); break;
        case TM_TIMER:  draw_time_timer(wn); break;
        default:        draw_time_watch(wn); break;
    }
}

// Settings > Clock > OPEN TIME
static void time_open_clock(void)
{
    open_window("TIME");
    tm_tab = TM_CLOCK;
}

// ---- clicks
static void tmr_adjust(int delta)
{
    if (tmr_state != 0) return;            // reset first to change it
    int v = (int)tmr_set + delta;
    if (v < 10) v = 10;
    if (v > 99 * 60) v = 99 * 60;
    tmr_set = (u32)v;
}

// Which step button is under the cursor (for click-and-hold repeat), or -1.
static int time_step_at(const Window *wn, int cx, int cy)
{
    if (tm_tab == TM_ALARMS) {
        for (int i = 0; i < NALARMS; i++) {
            int ry = wn->y + AL_Y0 + i * AL_PITCH;
            for (int f = 0; f < 2; f++) {
                int fx = wn->x + (f ? AL_M_X : AL_H_X);
                if (in_rect(cx, cy, fx, ry, 10, 9))      return i * 4 + f * 2;
                if (in_rect(cx, cy, fx + 28, ry, 10, 9)) return i * 4 + f * 2 + 1;
            }
        }
    } else if (tm_tab == TM_TIMER) {
        for (int i = 0; i < 4; i++)
            if (in_rect(cx, cy, wn->x + tb_step_x[i], wn->y + TB_Y1, 40, NB_H)) return 100 + i;
    }
    return -1;
}

static void time_step(int s)
{
    if (s >= 100) {
        static const short d[4] = { -60, 60, -10, 10 };
        tmr_adjust(d[s - 100]);
        return;
    }
    int i = s / 4, f = (s / 2) & 1, up = s & 1;
    if (f == 0) alarms[i].h = (u8)((alarms[i].h + (up ? 1 : 23)) % 24);
    else        alarms[i].m = (u8)((alarms[i].m + (up ? 1 : 59)) % 60);
    alarms[i].on = 1;                       // changing an alarm turns it on
    snooze_at = -1;
}

static int time_dirty = 0;                  // alarms changed: save when L is let go

static void click_time(Window *wn, int cx, int cy)
{
    int x = wn->x, y = wn->y;
    if (cy < y + TM_TAB_Y + TM_TAB_H) {
        for (int i = 0; i < 4; i++)
            if (cx >= x + tm_tab_x[i] && cx < x + tm_tab_x[i + 1]) { tm_tab = i; tc_edit = 0; }
        return;
    }
    int s = time_step_at(wn, cx, cy);
    if (s >= 0) {
        time_step(s);
        if (s < 100) time_dirty = 1;
        return;
    }
    if (tm_tab == TM_CLOCK) {
        int ry = y + TM_BODY_Y + TC_ROW_Y;
        if (tc_edit) {
            int by = y + TM_BODY_Y;
            if (click_clock_fields(x, by + 6, cx, cy)) return;
            if (in_rect(cx, cy, x + TC_ED_BTN_X, by + 18, 30, NB_H)) { clock_apply(); tc_edit = 0; }
            else if (in_rect(cx, cy, x + TC_ED_BTN_X, by + 30, 30, NB_H)) { ed_touched = 0; tc_edit = 0; }
            else if (in_rect(cx, cy, x + 8, ry, 40, NB_H)) { clock24 = !clock24; settings_save(); }
            return;
        }
        if (in_rect(cx, cy, x + 8, ry, 28, NB_H)) { ed_touched = 0; clock_fields_from_now(); tc_edit = 1; }
        else if (in_rect(cx, cy, x + TC_SYNC_X, ry, 28, NB_H)) clock_sync_start();
        else if (tz_known && in_rect(cx, cy, x + TC_TZ_X, ry, 10, NB_H)) tz_step(-1);
        else if (tz_known && in_rect(cx, cy, x + TC_TZ_X + 56, ry, 10, NB_H)) tz_step(1);
        return;
    }
    if (tm_tab == TM_ALARMS) {
        for (int i = 0; i < NALARMS; i++)
            if (in_rect(cx, cy, x + AL_BOX_X - 2, y + AL_Y0 + i * AL_PITCH - 2, 13, 13)) {
                alarms[i].on = !alarms[i].on;
                if (!any_alarm_on()) snooze_at = -1;
                time_dirty = 1;
            }
    } else if (tm_tab == TM_TIMER) {
        if (in_rect(cx, cy, x + 36, y + TB_Y2, 60, NB_H)) {
            if (tmr_state == 1) { tmr_left = tmr_left_vbl(); tmr_state = 2; }
            else if (tmr_state == 2) { tmr_end = vbl_count + tmr_left; tmr_state = 1; }
            else time_start_timer(tmr_set);
        } else if (in_rect(cx, cy, x + 104, y + TB_Y2, 60, NB_H)) {
            tmr_state = 0;
        }
    } else if (tm_tab == TM_WATCH) {
        if (in_rect(cx, cy, x + 20, y + TB_Y2, 50, NB_H)) {
            if (sw_state) { sw_acc = sw_elapsed(); sw_state = 0; }
            else { sw_start = vbl_count; sw_state = 1; }
        } else if (in_rect(cx, cy, x + 75, y + TB_Y2, 50, NB_H)) {
            if (sw_state || sw_acc) {
                if (sw_nlaps == 3) { sw_laps[0] = sw_laps[1]; sw_laps[1] = sw_laps[2]; sw_nlaps = 2; }
                sw_laps[sw_nlaps++] = sw_elapsed();
            }
        } else if (in_rect(cx, cy, x + 130, y + TB_Y2, 50, NB_H)) {
            sw_state = 0; sw_acc = 0; sw_nlaps = 0;
        }
    }
}

// ---- the ringing dialog
#define RD_STOP_X (DLG_X + DLG_W - DLG_BTN_W - 8)
#define RD_SNOOZE_X (DLG_X + DLG_W - 2 * DLG_BTN_W - 16)

static void draw_ring(void)
{
    rect(DLG_X + 2, DLG_Y + 2, DLG_W, DLG_H, BLACK);
    rect(DLG_X, DLG_Y, DLG_W, DLG_H, WHITE);
    frame_rect(DLG_X, DLG_Y, DLG_W, DLG_H, BLACK);
    frame_rect(DLG_X + 2, DLG_Y + 2, DLG_W - 4, DLG_H - 4, BLACK);
    // the clock icon wobbles while it rings
    int wob = ((vbl_count / 8) & 1) ? 1 : -1;
    blit_icon(icon_clock, DLG_X + 12 + wob, DLG_Y + 12, 0);
    text_s(DLG_X + 32, DLG_Y + 10, ring_text, BLACK, 2);
    text(DLG_X + 32, DLG_Y + 28, ring_kind == RING_ALARM ? "SNOOZE GIVES YOU 5 MINUTES" : "THE TIMER HAS FINISHED", BLACK);
    if (ring_kind == RING_ALARM) draw_button(RD_SNOOZE_X, DLG_BTN_Y, DLG_BTN_W, "SNOOZE");
    draw_button(RD_STOP_X, DLG_BTN_Y, DLG_BTN_W, "OK");
    frame_rect(RD_STOP_X - 2, DLG_BTN_Y - 2, DLG_BTN_W + 4, NB_H + 4, BLACK);
}

static int click_ring(int cx, int cy)
{
    if (ring_kind == RING_NONE) return 0;
    if (in_rect(cx, cy, RD_STOP_X, DLG_BTN_Y, DLG_BTN_W, NB_H)) ring_stop(0);
    else if (ring_kind == RING_ALARM && in_rect(cx, cy, RD_SNOOZE_X, DLG_BTN_Y, DLG_BTN_W, NB_H)) ring_stop(1);
    return 1;                               // the dialog takes every click while it shows
}

// ---------------------------------------------------------------- Web
// A simple text web browser. It speaks plain HTTP only: addresses that start
// with https:// open through FrogFind's reader (frogfind.com, made for old
// computers), which fetches the page and sends it back as simple HTML, and
// words typed in the address bar search with FrogFind. The home page lists
// "DSi Web" sites that work well, and your own bookmarks, which are kept in
// sd:/_nds/dsi-desktop-bookmarks.txt as "address|name" lines.
//
// Wi-Fi switches on the first time a page is asked for, using the console's
// saved connections. Pages load in the background (see net.c).

#define WB_ROW_H 8
#define WB_HIST 16
#define WB_BOOK_MAX 32

enum { WS_HOME, WS_WAIT_WIFI, WS_LOADING, WS_PAGE, WS_ERROR };
static int web_state = WS_HOME;
static int web_used = 0;                   // Wi-Fi has been switched on
static char web_addr[NET_URL_MAX] = "";    // what the address bar shows
static int web_editing = 0;                // the address bar is being typed in
static char web_cur[NET_URL_MAX] = "about:home";   // the page shown
static char web_req[NET_URL_MAX] = "";     // what is being fetched
static char web_hist[WB_HIST][NET_URL_MAX];
static int web_nhist = 0;
static int web_scroll = 0;
static char web_msg[48] = "";
static int web_msg_until = 0;
static int web_hover = 0;                  // link under the cursor
static char web_books[WB_BOOK_MAX][NET_URL_MAX];
static char web_book_names[WB_BOOK_MAX][WEB_TITLE_MAX];
static int web_nbooks = 0, web_books_loaded = 0;

static const struct { const char *name, *url, *about; } dsi_web[] = {
    { "FrogFind", "http://frogfind.com/", "search the whole web, made simple" },
    { "68k.news", "http://68k.news/", "today's headlines, plain and fast" },
    { "Wiby", "http://wiby.me/", "a search engine for the small, simple web" },
    { "Weather (wttr.in)", "http://wttr.in/?0T", "the weather where you are" },
    { "NPR text news", "https://text.npr.org/", "news in plain text" },
    { "CNN Lite", "https://lite.cnn.com/", "news headlines, text only" },
    { "Wikipedia", "https://en.m.wikipedia.org/wiki/Special:Random", "a random article" },
};
#define N_DSI_WEB ((int)(sizeof(dsi_web) / sizeof(dsi_web[0])))

static void set_web_msg(const char *s)
{
    clip_copy(web_msg, sizeof(web_msg), s, (int)sizeof(web_msg) - 1);
    web_msg_until = frame + 180;
}

static int web_cols(const Window *wn) { return (wn->w - 18) / 4; }
static int web_top(const Window *wn)  { return wn->y + TITLE_H + 14; }
static int web_rows(const Window *wn) { return (wn->h - TITLE_H - 14 - 10) / WB_ROW_H; }

// toolbar: BACK, HOME, ADD, the address bar, GO
#define WT_Y (TITLE_H + 2)
static int wt_addr_x(void) { return 76; }
static int wt_go_x(const Window *wn) { return wn->w - 24; }

static void books_path(char *out, size_t n)
{
    find_card_root();
    snprintf(out, n, "%s_nds/dsi-desktop-bookmarks.txt", card_root);
}

static void books_load(void)
{
    web_books_loaded = 1;
    web_nbooks = 0;
    if (!sd_ok) return;
    char p[80];
    books_path(p, sizeof(p));
    FILE *f = safe_open_r(p);
    if (!f) return;
    char line[NET_URL_MAX + WEB_TITLE_MAX + 4];
    while (web_nbooks < WB_BOOK_MAX && fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\r\n")] = 0;
        char *bar = strchr(line, '|');
        if (bar) *bar = 0;
        if (!line[0]) continue;
        snprintf(web_books[web_nbooks], NET_URL_MAX, "%.*s", NET_URL_MAX - 1, line);
        snprintf(web_book_names[web_nbooks], WEB_TITLE_MAX, "%.*s", WEB_TITLE_MAX - 1, bar ? bar + 1 : line);
        web_nbooks++;
    }
    fclose(f);
}

static void books_save(void)
{
    if (!sd_ok) return;
    char p[80];
    books_path(p, sizeof(p));
    FILE *f = safe_open_w(p);
    if (!f) { set_web_msg("COULDN'T SAVE BOOKMARKS"); return; }
    for (int i = 0; i < web_nbooks; i++)
        fprintf(f, "%s|%s\n", web_books[i], web_book_names[i]);
    if (!safe_commit(f, p)) set_web_msg("COULDN'T SAVE BOOKMARKS");
}

// Builds a page from HTML made here (home and error pages).
static char *web_scratch = NULL;
#define WEB_SCRATCH 8192

static void web_show_html(const char *html, const Window *wn)
{
    web_parse(html, (u32)strlen(html), 1, "about:home", wn ? web_cols(wn) : 59);
    web_scroll = 0;
}

static void html_escape(char *out, size_t n, const char *s)
{
    size_t o = 0;
    for (; *s && o + 6 < n; s++) {
        if (*s == '<') { memcpy(out + o, "&lt;", 4); o += 4; }
        else if (*s == '&') { memcpy(out + o, "&amp;", 5); o += 5; }
        else if (*s == '"') { memcpy(out + o, "&quot;", 6); o += 6; }
        else out[o++] = *s;
    }
    out[o] = 0;
}

static void web_build_home(const Window *wn)
{
    if (!web_scratch) web_scratch = malloc(WEB_SCRATCH);
    if (!web_scratch) return;
    if (!web_books_loaded) books_load();
    char *h = web_scratch;
    size_t n = WEB_SCRATCH, o = 0;
    o += (size_t)snprintf(h + o, n - o,
        "<h1>DSi Web</h1><p>Sites that work well on a DSi. Point at one and press A or L. "
        "Or type an address, or a few words to search, then press ENTER. "
        "https:// pages open through FrogFind's reader.</p><ul>");
    for (int i = 0; i < N_DSI_WEB && o < n; i++)
        o += (size_t)snprintf(h + o, n - o, "<li><a href=\"%s\">%s</a> - %s</li>",
                              dsi_web[i].url, dsi_web[i].name, dsi_web[i].about);
    o += (size_t)snprintf(h + o, n - o, "</ul><h2>My bookmarks</h2><ul>");
    if (web_nbooks == 0 && o < n)
        o += (size_t)snprintf(h + o, n - o, "<li>None yet. Open a page and press ADD.</li>");
    for (int i = 0; i < web_nbooks && o + 600 < n; i++) {
        char nm[WEB_TITLE_MAX * 2], url[NET_URL_MAX + 64];
        html_escape(nm, sizeof(nm), web_book_names[i]);
        html_escape(url, sizeof(url), web_books[i]);
        o += (size_t)snprintf(h + o, n - o, "<li><a href=\"%s\">%s</a> <a href=\"about:del?%d\">[remove]</a></li>",
                              url, nm, i);
    }
    if (o < n) snprintf(h + o, n - o, "</ul>");
    web_show_html(h, wn);
    web_state = WS_HOME;
    snprintf(web_cur, sizeof(web_cur), "about:home");
    web_addr[0] = 0;
}

static void web_build_error(const Window *wn, const char *what)
{
    if (!web_scratch) web_scratch = malloc(WEB_SCRATCH);
    if (!web_scratch) return;
    char w[64], addr[NET_URL_MAX + 64];
    html_escape(w, sizeof(w), what);
    html_escape(addr, sizeof(addr), web_cur);
    snprintf(web_scratch, WEB_SCRATCH,
             "<h1>Couldn't open the page</h1><p>%s</p><p>%s</p>"
             "<p>Some things to try: check the address, try again in a moment, "
             "or open it through <a href=\"http://frogfind.com/\">FrogFind</a>. "
             "If Wi-Fi didn't connect, check that a connection is saved in the "
             "DSi's own Internet settings.</p><p><a href=\"about:home\">Back to DSi Web</a></p>",
             w, addr);
    web_show_html(web_scratch, wn);
    web_state = WS_ERROR;
}

// What to show in the address bar for a fetched address: the page itself,
// not FrogFind's reader wrapped around it.
static void web_addr_from(const char *url)
{
    const char *pre = "http://frogfind.com/read.php?a=";
    size_t pl = strlen(pre);
    if (strncmp(url, pre, pl) == 0) {
        // undo the %xx coding
        const char *s = url + pl;
        size_t o = 0;
        while (*s && o + 1 < sizeof(web_addr)) {
            if (*s == '%' && s[1] && s[2]) {
                char hx[3] = { s[1], s[2], 0 };
                web_addr[o++] = (char)strtol(hx, NULL, 16);
                s += 3;
            } else {
                web_addr[o++] = (*s == '+') ? ' ' : *s;
                s++;
            }
        }
        web_addr[o] = 0;
    } else {
        snprintf(web_addr, sizeof(web_addr), "%s", url);
    }
}

static Window *web_win(void)
{
    int i = find_win("WEB");
    return i >= 0 ? &wins[i] : NULL;
}

// Go to an address (or "about:..." page). push = remember the current page
// for BACK.
static void web_go(const char *typed, int push)
{
    Window *wn = web_win();
    web_editing = 0;
    while (*typed == ' ') typed++;
    if (!*typed) return;

    if (strncmp(typed, "about:del?", 10) == 0) {
        int i = atoi(typed + 10);
        if (i >= 0 && i < web_nbooks) {
            for (int k = i; k < web_nbooks - 1; k++) {
                memcpy(web_books[k], web_books[k + 1], NET_URL_MAX);
                memcpy(web_book_names[k], web_book_names[k + 1], WEB_TITLE_MAX);
            }
            web_nbooks--;
            books_save();
            set_web_msg("BOOKMARK REMOVED");
        }
        web_build_home(wn);
        return;
    }
    if (push && strcmp(web_cur, typed) != 0) {
        if (web_nhist == WB_HIST) {
            memmove(web_hist[0], web_hist[1], (WB_HIST - 1) * NET_URL_MAX);
            web_nhist--;
        }
        snprintf(web_hist[web_nhist++], NET_URL_MAX, "%s", web_cur);
    }
    if (strcmp(typed, "about:home") == 0) {
        net_fetch_cancel();
        web_build_home(wn);
        return;
    }
    if (strncmp(typed, "gemini://", 9) == 0) {
        snprintf(web_cur, sizeof(web_cur), "%s", typed);
        web_build_error(wn, "Gemini pages need a secure connection, which isn't in this version yet.");
        return;
    }
    net_fetch_cancel();
    snprintf(web_cur, sizeof(web_cur), "%s", typed);
    net_route_url(web_req, sizeof(web_req), typed);
    web_addr_from(web_req);
    web_scroll = 0;
    web_used = 1;
    if (net_poll() == NET_ONLINE) {
        if (net_fetch(web_req) == 0) web_state = WS_LOADING;
        else web_build_error(wn, "The browser is busy. Try again.");
    } else {
        net_connect();
        web_state = WS_WAIT_WIFI;
    }
}

static void web_back(void)
{
    if (web_nhist == 0) { set_web_msg("NOTHING TO GO BACK TO"); return; }
    char u[NET_URL_MAX];
    snprintf(u, sizeof(u), "%s", web_hist[--web_nhist]);
    web_go(u, 0);
}

static void web_add_bookmark(void)
{
    if (web_state != WS_PAGE) { set_web_msg("OPEN A PAGE FIRST"); return; }
    if (!web_books_loaded) books_load();
    for (int i = 0; i < web_nbooks; i++)
        if (strcmp(web_books[i], web_cur) == 0) { set_web_msg("ALREADY A BOOKMARK"); return; }
    if (web_nbooks == WB_BOOK_MAX) { set_web_msg("BOOKMARKS ARE FULL"); return; }
    snprintf(web_books[web_nbooks], NET_URL_MAX, "%s", web_cur);
    const char *t = web_title();
    snprintf(web_book_names[web_nbooks], WEB_TITLE_MAX, "%.*s", WEB_TITLE_MAX - 1, t[0] ? t : web_cur);
    for (char *c = web_book_names[web_nbooks]; *c; c++) if (*c == '|') *c = '/';
    web_nbooks++;
    books_save();
    set_web_msg("ADDED TO MY BOOKMARKS");
}

static void web_open(void)
{
    Window *wn = open_window("WEB");
    wn->x = 0;
    wn->y = MENU_H;
    if (web_state == WS_HOME) web_build_home(wn);
}

// Every frame. Returns 1 when the Web window should be redrawn.
static int web_tick(void)
{
    if (!web_used) return 0;
    Window *wn = web_win();
    net_state_t ns = net_poll();
    if (web_state == WS_WAIT_WIFI) {
        if (ns == NET_ONLINE) {
            if (net_fetch(web_req) == 0) web_state = WS_LOADING;
            return 1;
        }
        if (ns == NET_FAILED) {
            web_build_error(wn, net_state_text());
            return 1;
        }
        return (frame & 15) == 0;
    }
    if (web_state == WS_LOADING) {
        int r = net_fetch_result();
        if (r == 0) return (frame & 7) == 0;
        if (r > 0) {
            u32 len = 0;
            char *body = net_body(&len);
            const char *ct = net_content_type();
            int html = strstr(ct, "html") != NULL || (len > 0 && body[0] == '<');
            if (strstr(ct, "text/plain")) html = 0;
            if (!html && strncmp(ct, "text", 4) != 0 && len > 0 &&
                memchr(body, 0, len < 512 ? len : 512)) {
                web_build_error(wn, "That's a file, not a page, so it can't be shown.");
                return 1;
            }
            if (!web_parse(body, len, html, net_final_url(), wn ? web_cols(wn) : 59)) {
                web_build_error(wn, "Not enough memory for that page.");
                return 1;
            }
            web_addr_from(net_final_url());
            web_scroll = 0;
            web_state = WS_PAGE;
            if (r >= 400) {
                char m[32];
                snprintf(m, sizeof(m), "THE SITE SAID %d", r);
                set_web_msg(m);
            }
        } else {
            web_build_error(wn, net_fetch_error());
        }
        return 1;
    }
    return 0;
}

static void web_type(char c)
{
    if (!web_editing) {
        web_editing = 1;
        web_addr[0] = 0;
    }
    size_t n = strlen(web_addr);
    if (c == '\b') {
        if (n) web_addr[n - 1] = 0;
    } else if (c == '\n') {
        char u[NET_URL_MAX];
        snprintf(u, sizeof(u), "%s", web_addr);
        web_go(u, 1);
    } else if (c >= 32 && c < 127 && n + 1 < sizeof(web_addr)) {
        web_addr[n] = c;
        web_addr[n + 1] = 0;
    }
}

static void web_clamp_scroll(const Window *wn)
{
    int max = web_line_count() - web_rows(wn);
    if (max < 0) max = 0;
    if (web_scroll > max) web_scroll = max;
    if (web_scroll < 0) web_scroll = 0;
}

// The link under (cx, cy), or 0.
static int web_link_at(const Window *wn, int cx, int cy)
{
    int top = web_top(wn), rows = web_rows(wn);
    if (cx < wn->x + 3 || cx >= wn->x + wn->w - 14 || cy < top || cy >= top + rows * WB_ROW_H) return 0;
    int li = web_scroll + (cy - top) / WB_ROW_H;
    int col = (cx - wn->x - 3) / 4;
    int len;
    const u16 *a;
    web_line(li, &len, &a);
    if (col < 0 || col >= len) return 0;
    return a[col] & WEB_ATTR_LINKMASK;
}

static void draw_web_body(const Window *wn)
{
    int x = wn->x, y = wn->y, w = wn->w;
    if (web_state == WS_HOME && web_line_count() == 0) web_build_home(wn);

    // toolbar
    int ty = y + WT_Y;
    draw_button(x + 4, ty, 22, "BACK");
    draw_button(x + 28, ty, 24, "HOME");
    draw_button(x + 54, ty, 20, "ADD");
    int ax = x + wt_addr_x(), aw = wt_go_x(wn) - wt_addr_x() - 3;
    rect(ax, ty, aw, NB_H, BLACK);
    rect(ax + 1, ty + 1, aw - 2, NB_H - 2, WHITE);
    {
        int fit = (aw - 6) / 4;
        const char *s = web_addr;
        char shown[NET_URL_MAX + 2];
        snprintf(shown, sizeof(shown), "%s%s", s, (web_editing && (frame & 16)) ? "_" : "");
        int sl = (int)strlen(shown);
        const char *from = sl > fit ? shown + (web_editing ? sl - fit : 0) : shown;
        char clip[80];
        clip_copy(clip, sizeof(clip), from, fit);
        if (!web_addr[0] && !web_editing) {
            text(ax + 3, ty + 2, "TYPE AN ADDRESS OR WORDS", BLACK);
        } else {
            text(ax + 3, ty + 2, clip, BLACK);
        }
    }
    draw_button(x + wt_go_x(wn), ty, 20, "GO");
    rect(x, y + TITLE_H + 12, w, 1, BLACK);

    // the page
    int top = web_top(wn), rows = web_rows(wn);
    for (int r = 0; r < rows; r++) {
        int len;
        const u16 *a;
        const char *t = web_line(web_scroll + r, &len, &a);
        int ly = top + r * WB_ROW_H;
        for (int c = 0; c < len; c++) {
            int cx0 = x + 3 + c * 4;
            u16 at = a[c];
            int link = at & WEB_ATTR_LINKMASK;
            if (at & WEB_ATTR_HEAD) {
                rect(cx0 - 1, ly - 1, 4, WB_ROW_H - 1, BLACK);
                char_s(cx0, ly, t[c], WHITE, 1);
            } else {
                char_s(cx0, ly, t[c], BLACK, 1);
            }
            if (link) {
                rect(cx0 - 1, ly + 6, 4, 1, link == web_hover ? BLACK : BLACK);
                if (link == web_hover) rect(cx0 - 1, ly + 7, 4, 1, BLACK);
            }
        }
    }
    draw_arrow_box(x + w - 12, top, 1);
    draw_arrow_box(x + w - 12, top + rows * WB_ROW_H - 10, 0);
    // where we are in the page
    int total = web_line_count();
    if (total > rows) {
        int track = rows * WB_ROW_H - 24;
        int pos = (int)((long long)track * web_scroll / (total - rows));
        rect(x + w - 9, top + 12 + pos, 4, 3, BLACK);
    }

    // status line
    int sy = y + wn->h - 9;
    rect(x, sy - 2, w, 1, BLACK);
    char st[80];
    if (frame < web_msg_until) {
        snprintf(st, sizeof(st), "%s", web_msg);
    } else if (web_state == WS_WAIT_WIFI) {
        snprintf(st, sizeof(st), "WI-FI: %s", net_state_text());
    } else if (web_state == WS_LOADING) {
        snprintf(st, sizeof(st), "LOADING... %lu KB", (unsigned long)(net_fetch_bytes() / 1024));
    } else if (web_hover && web_link(web_hover)) {
        snprintf(st, sizeof(st), "%s", web_link(web_hover));
    } else if (web_state == WS_PAGE && web_title()[0]) {
        snprintf(st, sizeof(st), "%s", web_title());
    } else {
        snprintf(st, sizeof(st), "%s", web_state == WS_HOME ? "DSI WEB" : "");
    }
    char clip[80];
    clip_copy(clip, sizeof(clip), st, (w - 10) / 4);
    text(x + 4, sy, clip, BLACK);
}

static void click_web(Window *wn, int cx, int cy)
{
    int ty = wn->y + WT_Y;
    if (in_rect(cx, cy, wn->x + 4, ty, 22, NB_H)) { web_back(); return; }
    if (in_rect(cx, cy, wn->x + 28, ty, 24, NB_H)) { web_go("about:home", 1); return; }
    if (in_rect(cx, cy, wn->x + 54, ty, 20, NB_H)) { web_add_bookmark(); return; }
    if (in_rect(cx, cy, wn->x + wt_addr_x(), ty, wt_go_x(wn) - wt_addr_x() - 3, NB_H)) {
        web_editing = 1;                     // type a new address
        web_addr[0] = 0;
        return;
    }
    if (in_rect(cx, cy, wn->x + wt_go_x(wn), ty, 20, NB_H)) {
        char u[NET_URL_MAX];
        snprintf(u, sizeof(u), "%s", web_editing ? web_addr : web_cur);
        web_go(u, web_editing);
        return;
    }
    int top = web_top(wn), rows = web_rows(wn);
    if (in_rect(cx, cy, wn->x + wn->w - 12, top, 10, 10)) {
        web_scroll -= rows / 2;
        web_clamp_scroll(wn);
        return;
    }
    if (in_rect(cx, cy, wn->x + wn->w - 12, top + rows * WB_ROW_H - 10, 10, 10)) {
        web_scroll += rows / 2;
        web_clamp_scroll(wn);
        return;
    }
    int link = web_link_at(wn, cx, cy);
    if (link) {
        const char *u = web_link(link);
        if (u) {
            char copy[NET_URL_MAX];
            snprintf(copy, sizeof(copy), "%s", u);
            web_go(copy, 1);
        }
    }
}

// ---- setting the clock from the internet (Time > Clock > SYNC)
static int tz_min = 0;              // minutes from UTC
static int tz_known = 0;            // tz_min was set (saved as TZ= in the settings)
static int sync_state = 0;          // 0 idle, 1 waiting for Wi-Fi, 2 asking
static char sync_msg[32] = "";
static int sync_msg_until = 0;

static void set_sync_msg(const char *s)
{
    snprintf(sync_msg, sizeof(sync_msg), "%s", s);
    sync_msg_until = frame + 300;
}

// Write a local time (as seconds, read with gmtime) to the clock chip.
static void rtc_write(time_t local)
{
    struct tm *g = gmtime(&local);
    if (!g) return;
    int y = g->tm_year + 1900;
    if (y < 2000 || y > 2099) return;
    rtcTimeAndDate r = {
        .year = (u8)(y - 2000), .month = (u8)(g->tm_mon + 1), .day = (u8)g->tm_mday,
        .weekday = (u8)weekday_of(y, g->tm_mon + 1, g->tm_mday),
        .hours = (u8)g->tm_hour, .minutes = (u8)g->tm_min, .seconds = (u8)g->tm_sec,
    };
    fifoSendDatamsg(TIME_CH, sizeof(r), (u8 *)&r);
}

static void clock_sync_start(void)
{
    if (sync_state) return;
    web_used = 1;
    if (net_poll() == NET_ONLINE) {
        net_time_start();
        sync_state = 2;
        set_sync_msg("ASKING THE TIME...");
    } else {
        net_connect();
        sync_state = 1;
        set_sync_msg("CONNECTING...");
    }
}

static void clock_sync_tick(void)
{
    if (!sync_state) return;
    net_state_t ns = net_poll();
    if (sync_state == 1) {
        if (ns == NET_ONLINE) {
            net_time_start();
            sync_state = 2;
            set_sync_msg("ASKING THE TIME...");
        } else if (ns == NET_FAILED) {
            sync_state = 0;
            set_sync_msg(net_state_text());
        }
        return;
    }
    time_t utc;
    int r = net_time_result(&utc);
    if (r == 0) return;
    sync_state = 0;
    if (r < 0) { set_sync_msg("NO ANSWER, TRY AGAIN"); return; }
    if (!tz_known) {
        // first time: guess the zone from the clock as it is now, to the
        // nearest 15 minutes
        time_t now = time(NULL);
        long diff = (long)(now - utc);
        long q = (diff >= 0 ? diff + 450 : diff - 450) / 900;
        tz_min = (int)(q * 15);
        if (tz_min < -12 * 60 || tz_min > 14 * 60) tz_min = 0;
        tz_known = 1;
        settings_save();
    }
    rtc_write(utc + tz_min * 60);
    set_sync_msg("CLOCK SET FROM THE INTERNET");
}

// - and + next to the zone move the clock an hour (for summer time too)
static void tz_step(int dir)
{
    tz_min += dir * 60;
    if (tz_min < -12 * 60) tz_min = -12 * 60;
    if (tz_min > 14 * 60) tz_min = 14 * 60;
    if (tz_known) rtc_write(time(NULL) + dir * 3600);
    tz_known = 1;
    settings_save();
}

static void tz_text(char *out, size_t n)
{
    int a = tz_min < 0 ? -tz_min : tz_min;
    if (a % 60) snprintf(out, n, "UTC%c%d:%02d", tz_min < 0 ? '-' : '+', a / 60, a % 60);
    else snprintf(out, n, "UTC%c%d", tz_min < 0 ? '-' : '+', a / 60);
}

// ---------------------------------------------------------------- menus
// Drop-down menus in the menu bar. Click a title with L to open it, then
// click an item; clicking anywhere else closes it.

enum {
    MA_ABOUT, MA_SETTINGS, MA_NEW_NOTE, MA_SAVE_NOTE, MA_CLOSE_WIN,
    MA_INSERT_DATE, MA_CLEAR_NOTE, MA_DRIVES, MA_NOTEBOOK, MA_ARCADE,
    MA_REFRESH, MA_TWILIGHT, MA_SHUTDOWN, MA_CALC, MA_PAINT,
    MA_LISTEN, MA_MUSIC_PAUSE, MA_MUSIC_NEXT, MA_TIME, MA_POPPOL, MA_WEB,
    MA_RENAME_NOTE, MA_RENAME_FILE, MA_SAVE_DRAWING, MA_CLEAR_DRAWING,
    MA_ADD_BOOKMARK, MA_WEB_HOME, MA_LEAVE, MA_UTILITIES, MA_NONE,
    MA_UNDO_DRIVES, MA_CUT, MA_COPY, MA_PASTE, MA_NEW_FOLDER, MA_DELETE, MA_OPEN_FILE,
    MA_OPEN_DRAWING, MA_NEW_DRAWING, MA_SAVE_NEW_DRAWING, MA_CAMERA, MA_ALBUM,
    MA_MUSIC_STOP, MA_GET_INFO, MA_SORT, MA_OPEN_NOTE, MA_SAVE_NEW_NOTE, MA_UNDO_NOTE,
    MA_CUT_TEXT, MA_COPY_TEXT, MA_PASTE_TEXT, MA_SELECT_ALL, MA_UNDO_DRAWING,
    MA_EMPTY_TRASH, MA_TRASH, MA_SCREENSHOT, MA_RESTART,
    MA_XFER, MA_MEMOS, MA_MEMO_REC, MA_MEMO_PLAY, MA_MEMO_RENAME, MA_MEMO_TRASH,
};

typedef struct { const char *label; u8 action; } MenuItem;
typedef struct { const char *title; int x; const MenuItem *items; int n; } Menu;

#define NITEMS(a) ((int)(sizeof(a) / sizeof(a[0])))

// OWL, View and Special are always the same. File and Edit follow the front
// window, so they always act on what you are looking at.
static const MenuItem mi_owl[]   = { { "ABOUT DSI DESKTOP", MA_ABOUT }, { "SETTINGS", MA_SETTINGS },
                                     { "RESTART DESKTOP", MA_RESTART } };
static const MenuItem mi_view[]  = { { "DRIVES", MA_DRIVES }, { "NOTEBOOK", MA_NOTEBOOK },
                                     { "ARCADE", MA_ARCADE }, { "LISTEN", MA_LISTEN }, { "TIME", MA_TIME },
                                     { "WEB", MA_WEB }, { "POPPOL", MA_POPPOL },
                                     { "UTILITIES", MA_UTILITIES }, { "CALCULATOR", MA_CALC },
                                     { "PAINT", MA_PAINT }, { "VOICE MEMOS", MA_MEMOS },
                                     { "FILE TRANSFER", MA_XFER },
                                     { "CAMERA", MA_CAMERA },
                                     { "TRASH", MA_TRASH }, { "SETTINGS", MA_SETTINGS } };
static const MenuItem mi_spec[]  = { { "PLAY/PAUSE MUSIC", MA_MUSIC_PAUSE }, { "NEXT SONG", MA_MUSIC_NEXT },
                                     { "EMPTY TRASH...", MA_EMPTY_TRASH }, { "TAKE SCREENSHOT (L+R)", MA_SCREENSHOT },
                                     { "LEAVE DESKTOP...", MA_LEAVE }, { "SHUT DOWN", MA_SHUTDOWN } };

static const MenuItem mf_note[]   = { { "NEW NOTE", MA_NEW_NOTE }, { "OPEN NOTE...", MA_OPEN_NOTE },
                                      { "SAVE NOTE", MA_SAVE_NOTE }, { "SAVE AS NEW", MA_SAVE_NEW_NOTE },
                                      { "RENAME NOTE...", MA_RENAME_NOTE }, { "CLOSE WINDOW", MA_CLOSE_WIN } };
static const MenuItem mf_paint[]  = { { "NEW DRAWING", MA_NEW_DRAWING }, { "OPEN DRAWING...", MA_OPEN_DRAWING },
                                      { "SAVE DRAWING", MA_SAVE_DRAWING }, { "SAVE AS NEW", MA_SAVE_NEW_DRAWING },
                                      { "CLOSE WINDOW", MA_CLOSE_WIN } };
static const MenuItem mf_drives[] = { { "OPEN", MA_OPEN_FILE }, { "GET INFO", MA_GET_INFO },
                                      { "NEW FOLDER", MA_NEW_FOLDER }, { "RENAME...", MA_RENAME_FILE },
                                      { "MOVE TO TRASH", MA_DELETE }, { "SORT: NAME/SIZE/DATE", MA_SORT },
                                      { "CLOSE WINDOW", MA_CLOSE_WIN } };
static const MenuItem me_drives[] = { { "UNDO", MA_UNDO_DRIVES }, { "CUT", MA_CUT }, { "COPY", MA_COPY }, { "PASTE", MA_PASTE } };
static const MenuItem mf_camera[] = { { "TAKE PHOTOS", MA_CAMERA }, { "ALBUM", MA_ALBUM },
                                      { "CLOSE WINDOW", MA_CLOSE_WIN } };
static const MenuItem mf_memos[] = { { "NEW RECORDING", MA_MEMO_REC }, { "PLAY/STOP", MA_MEMO_PLAY },
                                      { "RENAME...", MA_MEMO_RENAME }, { "MOVE TO TRASH", MA_MEMO_TRASH },
                                      { "CLOSE WINDOW", MA_CLOSE_WIN } };
static const MenuItem mf_web[]    = { { "ADD BOOKMARK", MA_ADD_BOOKMARK }, { "HOME PAGE", MA_WEB_HOME },
                                      { "CLOSE WINDOW", MA_CLOSE_WIN } };
static const MenuItem mf_arcade[] = { { "REFRESH GAMES", MA_REFRESH }, { "CLOSE WINDOW", MA_CLOSE_WIN } };
static const MenuItem mf_listen[] = { { "PLAY/PAUSE", MA_MUSIC_PAUSE }, { "NEXT SONG", MA_MUSIC_NEXT },
                                      { "STOP", MA_MUSIC_STOP }, { "CLOSE WINDOW", MA_CLOSE_WIN } };
static const MenuItem mf_other[]  = { { "NEW NOTE", MA_NEW_NOTE }, { "CLOSE WINDOW", MA_CLOSE_WIN } };
static const MenuItem me_note[]   = { { "UNDO", MA_UNDO_NOTE }, { "CUT", MA_CUT_TEXT }, { "COPY", MA_COPY_TEXT },
                                      { "PASTE", MA_PASTE_TEXT }, { "SELECT ALL", MA_SELECT_ALL },
                                      { "INSERT DATE AND TIME", MA_INSERT_DATE }, { "CLEAR NOTE", MA_CLEAR_NOTE } };
static const MenuItem me_paint[]  = { { "UNDO", MA_UNDO_DRAWING }, { "CLEAR DRAWING", MA_CLEAR_DRAWING } };
static const MenuItem me_none[]   = { { "NOTHING TO EDIT HERE", MA_NONE } };

#define NMENUS 5
static Menu menus[NMENUS] = {
    { NULL,      3,  mi_owl,  NITEMS(mi_owl) },     // drawn as the black square
    { "FILE",    18, mf_other, NITEMS(mf_other) },
    { "EDIT",    40, me_none, NITEMS(me_none) },
    { "VIEW",    62, mi_view, NITEMS(mi_view) },
    { "SPECIAL", 84, mi_spec, NITEMS(mi_spec) },
};

#define SETM(m, arr) do { menus[m].items = arr; menus[m].n = NITEMS(arr); } while (0)

static void menus_refresh(void)
{
    Window *fw = front_win();
    if (fw && is_notes(fw))       { SETM(1, mf_note);   SETM(2, me_note); }
    else if (fw && is_paint(fw))  { SETM(1, mf_paint);  SETM(2, me_paint); }
    else if (fw && is_finder(fw)) { SETM(1, mf_drives); SETM(2, me_drives); }
    else if (fw && is_camera(fw)) { SETM(1, mf_camera); SETM(2, me_none); }
    else if (fw && is_web(fw))    { SETM(1, mf_web);    SETM(2, me_none); }
    else if (fw && is_memos(fw))  { SETM(1, mf_memos);  SETM(2, me_none); }
    else if (fw && is_arcade(fw)) { SETM(1, mf_arcade); SETM(2, me_none); }
    else if (fw && is_listen(fw)) { SETM(1, mf_listen); SETM(2, me_none); }
    else                          { SETM(1, mf_other);  SETM(2, me_none); }
}
#define MENU_ITEM_H 10

static int menu_open = -1;

static int menu_title_w(int m) { return menus[m].title ? text_w(menus[m].title) + 4 : 11; }

static int menu_width(int m)
{
    int w = 0;
    for (int i = 0; i < menus[m].n; i++) {
        int tw = text_w(menus[m].items[i].label);
        if (tw > w) w = tw;
    }
    return w + 16;
}

static int menu_item_at(int m, int cx, int cy)
{
    int x = menus[m].x, y = MENU_H - 1, w = menu_width(m);   // as draw_open_menu
    if (cx < x || cx >= x + w || cy < y + 2) return -1;
    int i = (cy - y - 2) / MENU_ITEM_H;
    return (i < menus[m].n) ? i : -1;
}

static void draw_menu_titles(void)
{
    menus_refresh();
    for (int m = 0; m < NMENUS; m++) {
        int x = menus[m].x, w = menu_title_w(m);
        int on = (m == menu_open);
        if (on) rect(x, 0, w, MENU_H - 1, BLACK);
        if (menus[m].title)
            text(x + 2, 3, menus[m].title, on ? WHITE : BLACK);
        else if (colour_ui() && !on) {      // a little striped badge
            static const u8 stripe[5] = { MINT, GOLD, CORAL, HI, DESK };
            for (int r = 0; r < 5; r++) rect(x + 3, 3 + r, 5, 1, stripe[r]);
        } else {
            rect(x + 3, 3, 5, 5, on ? WHITE : BLACK);
        }
    }
}

static void draw_open_menu(int cx, int cy)
{
    if (menu_open < 0) return;
    int m = menu_open;
    int x = menus[m].x, y = MENU_H - 1, w = menu_width(m);
    int h = menus[m].n * MENU_ITEM_H + 4;
    rect(x + 2, y + 2, w, h, BLACK);           // shadow
    rect(x, y, w, h, WHITE);
    frame_rect(x, y, w, h, BLACK);
    int hot = menu_item_at(m, cx, cy);
    for (int i = 0; i < menus[m].n; i++) {
        int iy = y + 2 + i * MENU_ITEM_H;
        if (i == hot) rect(x + 1, iy, w - 2, MENU_ITEM_H, BLACK);
        text(x + 8, iy + 2, menus[m].items[i].label, i == hot ? WHITE : BLACK);
    }
}

// Go to TWiLight Menu++. Its launcher lives at <card>/BOOT.NDS, so start that
// with our own launcher. This works whoever started the desktop (TWiLight,
// or Unlaunch when the desktop is the DSi's startup app). Only if BOOT.NDS
// can't be started do we fall back to exit(), which returns to whatever
// loader started us.
static void go_twilight(void)
{
    char p[ARC_PATH_LEN];
    find_card_root();
    snprintf(p, sizeof(p), "%sBOOT.NDS", card_root);
    if (sd_ok && file_exists(p) && launch_stage(p) == LAUNCH_OK) {
        nds_staged = 1;
        arcade_go = 1;           // the main loop does the hand-off
        set_status("TO TWILIGHT");
        return;
    }
    music_stop();
    net_off();
    exit(0);
}

// Badge menu > RESTART DESKTOP: start our own .nds again.
static void restart_desktop(void)
{
    if (sd_ok && own_path[0] && file_exists(own_path) && launch_stage(own_path) == LAUNCH_OK) {
        nds_staged = 1;
        arcade_go = 1;
        set_status("RESTARTING");
        return;
    }
    set_status("CAN'T RESTART FROM HERE");
    sound_beep();
}

static void insert_date_time(void)
{
    struct tm t;
    now_tm(&t);
    char buf[48];
    char hm[12];
    fmt_hm(hm, sizeof(hm), t.tm_hour, t.tm_min);
    snprintf(buf, sizeof(buf), "%04d-%02d-%02d %s", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, hm);
    open_window("NOTEBOOK");
    for (char *p = buf; *p; p++) note_type(*p);
}

// ---------------------------------------------------------------- dialogs
// "Leave the desktop?" (START, or Special > Leave Desktop) and renaming a
// file (Notebook's RENAME, File > Rename in Notebook or Drives). Both sit in
// the middle of the top screen; B or CANCEL closes them.
static char ren_path[PATH_LEN];   // the file being renamed
static char ren_ext[16];          // its extension, kept as it is (".txt")
static char ren_name[33];         // the new name being typed, without the extension
#define DLG3_W 44
#define DLG3_X(i) (DLG_X + 6 + (i) * (DLG3_W + 4))

static void ask_leave(void) { dlg_kind = DLGK_LEAVE; }

// Wi-Fi password (Settings > Wi-Fi > JOIN)
static char pw_ssid[33];
static char pw_text[NET_KEY_MAX + 1];

static void ask_password(const char *ssid)
{
    snprintf(pw_ssid, sizeof(pw_ssid), "%s", ssid);
    pw_text[0] = 0;
    dlg_kind = DLGK_PASSWORD;
}

static void pw_join(void)
{
    size_t n = strlen(pw_text);
    if (n == 0) { sound_beep(); return; }
    dlg_kind = DLGK_NONE;
    net_join(pw_ssid, pw_text);
}

static void pw_type(char c)
{
    size_t n = strlen(pw_text);
    if (c == '\b') { if (n) pw_text[n - 1] = 0; return; }
    if (c == '\n') { pw_join(); return; }
    if (c < 32 || c > 126) return;
    if (n < NET_KEY_MAX) { pw_text[n] = c; pw_text[n + 1] = 0; }
}

static void ask_rename(const char *path)
{
    snprintf(ren_path, sizeof(ren_path), "%s", path);
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    const char *dot = strrchr(base, '.');
    size_t bl = (dot && dot != base) ? (size_t)(dot - base) : strlen(base);
    snprintf(ren_ext, sizeof(ren_ext), "%s", (dot && dot != base) ? dot : "");
    if (bl > sizeof(ren_name) - 1) bl = sizeof(ren_name) - 1;
    memcpy(ren_name, base, bl);
    ren_name[bl] = 0;
    dlg_kind = DLGK_RENAME;
}

static void rename_note(void)
{
    if (!note_path[0]) note_save();            // a new note needs a file first
    if (note_path[0]) ask_rename(note_path);
}

static void rename_selected(void)
{
    int f = find_win("DRIVES");
    if (f < 0 || fsel < 0 || fsel >= nents || !strcmp(ents[fsel].name, "..")) {
        set_finder_msg("PICK A FILE FIRST");
        sound_beep();
        return;
    }
    char path[PATH_LEN];
    path_in_cwd(path, sizeof(path), ents[fsel].name);
    ask_rename(path);
}

static void do_rename(void)
{
    size_t n = strlen(ren_name);
    while (n && ren_name[n - 1] == ' ') ren_name[--n] = 0;
    char *nm = ren_name;
    while (*nm == ' ') nm++;
    if (!*nm) { sound_beep(); return; }
    char to[PATH_LEN];
    const char *slash = strrchr(ren_path, '/');
    int dl = slash ? (int)(slash - ren_path + 1) : 0;
    snprintf(to, sizeof(to), "%.*s%s%s", dl, ren_path, nm, ren_ext);
    dlg_kind = DLGK_NONE;
    if (strcmp(to, ren_path) == 0) return;
    if (strcasecmp(to, ren_path) != 0 && file_exists(to)) {
        set_status("NAME ALREADY USED");
        set_finder_msg("NAME ALREADY USED");
        sound_beep();
        dlg_kind = DLGK_RENAME;              // try another name
        return;
    }
    if (rename(ren_path, to) != 0) {
        set_status("RENAME FAILED");
        set_finder_msg("RENAME FAILED");
        sound_beep();
        return;
    }
    memo_scanned = 0;
    du_set(DU_RENAME, ren_path, to);
    path_fix_after_move(ren_path, to);         // the open note or drawing follows
    int f = find_win("DRIVES");
    if (f >= 0) {
        int keep = fscroll;
        load_dir();
        fscroll = keep;
        finder_clamp_scroll(&wins[f]);
    }
    set_status("RENAMED");
    set_finder_msg("RENAMED");
}

// A key typed while the rename box is up.
static void ren_type(char c)
{
    size_t n = strlen(ren_name);
    if (c == '\b') { if (n) ren_name[n - 1] = 0; return; }
    if (c == '\n') { do_rename(); return; }
    if (c < 32 || c > 126 || strchr("\\/:*?\"<>|", c)) return;   // not allowed in file names
    if (n < sizeof(ren_name) - 1) { ren_name[n] = c; ren_name[n + 1] = 0; }
}

static void draw_dialog(void)
{
    if (dlg_kind == DLGK_NONE) return;
    rect(DLG_X + 2, DLG_Y + 2, DLG_W, DLG_H, BLACK);
    rect(DLG_X, DLG_Y, DLG_W, DLG_H, WHITE);
    frame_rect(DLG_X, DLG_Y, DLG_W, DLG_H, BLACK);
    frame_rect(DLG_X + 2, DLG_Y + 2, DLG_W - 4, DLG_H - 4, BLACK);
    if (dlg_kind == DLGK_LEAVE) {
        text_s(DLG_X + 10, DLG_Y + 8, "LEAVE THE DESKTOP?", BLACK, 2);
        text(DLG_X + 10, DLG_Y + 25, "TWILIGHT OPENS TWILIGHT MENU++.", BLACK);
        text(DLG_X + 10, DLG_Y + 33, isDSiMode() ? "UNLAUNCH RESTARTS INTO ITS MENU." : "UNLAUNCH NEEDS A DSI.", BLACK);
        draw_button(DLG3_X(0), DLG_BTN_Y, DLG3_W, "CANCEL");
        draw_button(DLG3_X(1), DLG_BTN_Y, DLG3_W, "SHUT DOWN");
        draw_button(DLG3_X(2), DLG_BTN_Y, DLG3_W, "TWILIGHT");
        draw_button(DLG3_X(3), DLG_BTN_Y, DLG3_W, "UNLAUNCH");
        frame_rect(DLG3_X(0) - 2, DLG_BTN_Y - 2, DLG3_W + 4, NB_H + 4, BLACK);
    } else if (dlg_kind == DLGK_UNLAUNCH) {
        text_s(DLG_X + 10, DLG_Y + 8, "HOLD A AND B", BLACK, 2);
        text(DLG_X + 10, DLG_Y + 25, "KEEP HOLDING THEM: THE DSI RESTARTS", BLACK);
        text(DLG_X + 10, DLG_Y + 33, "AND UNLAUNCH'S MENU OPENS.", BLACK);
        int pw = DLG_W - 20;
        frame_rect(DLG_X + 10, DLG_BTN_Y - 2, pw - DLG_BTN_W - 8, 7, BLACK);
        rect(DLG_X + 11, DLG_BTN_Y - 1, (pw - DLG_BTN_W - 10) * unl_hold / 45, 5, colour_ui() ? HI : BLACK);
        draw_button(DLG_DELETE_X, DLG_BTN_Y, DLG_BTN_W, "CANCEL");
    } else if (dlg_kind == DLGK_NDS) {
        for (int i = 0; i < 5; i++) text(DLG_X + 10, DLG_Y + 7 + i * 8, dlg_info[i], BLACK);
        draw_button(DLG_CANCEL_X, DLG_BTN_Y, DLG_BTN_W, "CLOSE");
        draw_button(DLG_DELETE_X, DLG_BTN_Y, DLG_BTN_W, "PLAY");
        frame_rect(DLG_DELETE_X - 2, DLG_BTN_Y - 2, DLG_BTN_W + 4, NB_H + 4, BLACK);
    } else if (dlg_kind == DLGK_INFO) {
        for (int i = 0; i < 5; i++) text(DLG_X + 10, DLG_Y + 7 + i * 8, dlg_info[i], BLACK);
        draw_button(DLG_DELETE_X, DLG_BTN_Y, DLG_BTN_W, "OK");
        frame_rect(DLG_DELETE_X - 2, DLG_BTN_Y - 2, DLG_BTN_W + 4, NB_H + 4, BLACK);
    } else if (dlg_kind == DLGK_PASSWORD) {
        text_s(DLG_X + 10, DLG_Y + 6, "PASSWORD", BLACK, 2);
        char t[48];
        clip_copy(t, sizeof(t), pw_ssid, (DLG_W - 90) / 4);
        for (char *c = t; *c; c++) *c = (char)toupper((unsigned char)*c);
        text(DLG_X + 80, DLG_Y + 9, t, BLACK);
        frame_rect(DLG_X + 8, DLG_Y + 22, DLG_W - 16, 11, BLACK);
        char shown[NET_KEY_MAX + 3];
        snprintf(shown, sizeof(shown), "%s%s", pw_text, (frame & 16) ? "_" : "");
        const char *src = shown;
        while (text_w(src) > DLG_W - 22) src++;
        text(DLG_X + 11, DLG_Y + 25, src, BLACK);
        text(DLG_X + 10, DLG_Y + 36, "TYPE ON KEYS (SHIFT FOR CAPITALS)", BLACK);
        draw_button(DLG_CANCEL_X, DLG_BTN_Y, DLG_BTN_W, "CANCEL");
        draw_button(DLG_DELETE_X, DLG_BTN_Y, DLG_BTN_W, "JOIN");
        frame_rect(DLG_DELETE_X - 2, DLG_BTN_Y - 2, DLG_BTN_W + 4, NB_H + 4, BLACK);
    } else {
        text_s(DLG_X + 10, DLG_Y + 6, "RENAME", BLACK, 2);
        text(DLG_X + 70, DLG_Y + 9, "TYPE ON KEYS, ENTER = OK", BLACK);
        frame_rect(DLG_X + 8, DLG_Y + 22, DLG_W - 16, 11, BLACK);
        char shown[64];
        snprintf(shown, sizeof(shown), "%s%s%s", ren_name, (frame & 16) ? "_" : " ", ren_ext);
        const char *src = shown;
        while (text_w(src) > DLG_W - 22) src++;
        text(DLG_X + 11, DLG_Y + 25, src, BLACK);
        draw_button(DLG_CANCEL_X, DLG_BTN_Y, DLG_BTN_W, "CANCEL");
        draw_button(DLG_DELETE_X, DLG_BTN_Y, DLG_BTN_W, "RENAME");
        frame_rect(DLG_DELETE_X - 2, DLG_BTN_Y - 2, DLG_BTN_W + 4, NB_H + 4, BLACK);
    }
}

static void nds_box_play(void);

static void dialog_click(int cx, int cy)
{
    if (dlg_kind == DLGK_NDS) {
        if (in_rect(cx, cy, DLG_CANCEL_X, DLG_BTN_Y, DLG_BTN_W, NB_H)) dlg_kind = DLGK_NONE;
        else if (in_rect(cx, cy, DLG_DELETE_X, DLG_BTN_Y, DLG_BTN_W, NB_H)) nds_box_play();
        return;
    }
    if (dlg_kind == DLGK_INFO) {
        if (in_rect(cx, cy, DLG_DELETE_X, DLG_BTN_Y, DLG_BTN_W, NB_H)) dlg_kind = DLGK_NONE;
        return;
    }
    if (dlg_kind == DLGK_LEAVE) {
        if (in_rect(cx, cy, DLG3_X(0), DLG_BTN_Y, DLG3_W, NB_H)) dlg_kind = DLGK_NONE;
        else if (in_rect(cx, cy, DLG3_X(1), DLG_BTN_Y, DLG3_W, NB_H)) {
            music_stop();
            net_off();
            systemShutDown();
        } else if (in_rect(cx, cy, DLG3_X(2), DLG_BTN_Y, DLG3_W, NB_H)) {
            dlg_kind = DLGK_NONE;
            go_twilight();
        } else if (in_rect(cx, cy, DLG3_X(3), DLG_BTN_Y, DLG3_W, NB_H)) {
            if (!isDSiMode()) { sound_beep(); return; }
            dlg_kind = DLGK_UNLAUNCH;
            unl_hold = 0;
        }
    } else if (dlg_kind == DLGK_UNLAUNCH) {
        if (in_rect(cx, cy, DLG_DELETE_X, DLG_BTN_Y, DLG_BTN_W, NB_H)) dlg_kind = DLGK_NONE;
    } else if (dlg_kind == DLGK_RENAME) {
        if (in_rect(cx, cy, DLG_CANCEL_X, DLG_BTN_Y, DLG_BTN_W, NB_H)) dlg_kind = DLGK_NONE;
        else if (in_rect(cx, cy, DLG_DELETE_X, DLG_BTN_Y, DLG_BTN_W, NB_H)) do_rename();
    } else if (dlg_kind == DLGK_PASSWORD) {
        if (in_rect(cx, cy, DLG_CANCEL_X, DLG_BTN_Y, DLG_BTN_W, NB_H)) dlg_kind = DLGK_NONE;
        else if (in_rect(cx, cy, DLG_DELETE_X, DLG_BTN_Y, DLG_BTN_W, NB_H)) pw_join();
    }
}

static void menu_do(int action)
{
    switch (action) {
        case MA_ABOUT:       open_window("ABOUT"); break;
        case MA_SETTINGS:    open_window("SETTINGS"); break;
        case MA_NEW_NOTE:    open_window("NOTEBOOK"); note_new(); break;
        case MA_SAVE_NOTE:   note_save(); break;
        case MA_CLOSE_WIN:   if (nwins) close_win(nwins - 1); break;
        case MA_INSERT_DATE: insert_date_time(); break;
        case MA_CLEAR_NOTE:
            note_snapshot(0);
            note_len = 0; note[0] = 0; note_scroll = 0; note_set_cursor(0);
            open_window("NOTEBOOK");
            set_status("NOTE CLEARED");
            break;
        case MA_DRIVES:      open_window("DRIVES"); break;
        case MA_NOTEBOOK:    open_window("NOTEBOOK"); break;
        case MA_ARCADE:      open_window("ARCADE"); break;
        case MA_CALC:        open_window("CALCULATOR"); break;
        case MA_PAINT:       open_window("PAINT"); break;
        case MA_REFRESH:     open_window("ARCADE"); arcade_scan(); set_arc_msg("REFRESHED"); break;
        case MA_TWILIGHT:    go_twilight(); break;
        case MA_LEAVE:       ask_leave(); break;
        case MA_UTILITIES:   open_window("UTILITIES"); break;
        case MA_RENAME_NOTE: rename_note(); break;
        case MA_RENAME_FILE: rename_selected(); break;
        case MA_CUT:         clip_take(1); break;
        case MA_COPY:        clip_take(0); break;
        case MA_PASTE:       clip_paste(); break;
        case MA_UNDO_DRIVES: drives_undo(); break;
        case MA_NEW_FOLDER:  new_folder(); break;
        case MA_DELETE:
            if (fsel >= 0 && fsel < nents && strcmp(ents[fsel].name, "..")) ask_delete(fsel);
            else { set_finder_msg("PICK A FILE FIRST"); sound_beep(); }
            break;
        case MA_OPEN_FILE:
            if (fsel >= 0 && fsel < nents) finder_open_sel();
            else { set_finder_msg("PICK A FILE FIRST"); sound_beep(); }
            break;
        case MA_NEW_DRAWING:  paint_action(PB_CLEAR); open_window("PAINT"); break;
        case MA_SAVE_NEW_DRAWING: paint_file[0] = 0; paint_save(); break;
        case MA_OPEN_DRAWING: {
            char d[64];
            find_card_root();
            snprintf(d, sizeof(d), "%sPictures", card_root);
            mkdir(d, 0777);
            if (chdir(d) == 0) load_dir();
            open_window("DRIVES");
            set_finder_msg("DOUBLE-CLICK A DRAWING");
            break;
        }
        case MA_CAMERA: cam_view = 0; cam_pending = 1; break;
        case MA_ALBUM:  cam_view = 1; cam_pending = 1; album_in_pictures(); break;
        case MA_MUSIC_STOP: music_stop(); break;
        case MA_GET_INFO:   get_info(); break;
        case MA_SORT:       drives_sort_next(); break;
        case MA_OPEN_NOTE: {
            char d[64];
            find_card_root();
            snprintf(d, sizeof(d), "%sDocuments", card_root);
            mkdir(d, 0777);
            if (chdir(d) == 0) load_dir();
            open_window("DRIVES");
            set_finder_msg("DOUBLE-CLICK A NOTE");
            break;
        }
        case MA_SAVE_NEW_NOTE: note_path[0] = 0; note_save(); break;
        case MA_UNDO_NOTE:  note_undo_do(); break;
        case MA_CUT_TEXT:   note_copy_sel(1); break;
        case MA_COPY_TEXT:  note_copy_sel(0); break;
        case MA_PASTE_TEXT: note_paste(); break;
        case MA_SELECT_ALL: note_select_all(); break;
        case MA_UNDO_DRAWING: paint_undo(); break;
        case MA_EMPTY_TRASH: ask_empty_trash(); break;
        case MA_TRASH:      open_window("TRASH"); break;
        case MA_SCREENSHOT: shot_pending = 1; break;
        case MA_RESTART:    restart_desktop(); break;
        case MA_MEMOS:      open_window("VOICE MEMOS"); break;
        case MA_XFER:       open_window("FILE TRANSFER"); break;
        case MA_MEMO_REC:   memo_record_toggle(); break;
        case MA_MEMO_PLAY:  memo_play_toggle(); break;
        case MA_MEMO_RENAME: memo_rename(); break;
        case MA_MEMO_TRASH: memo_trash(); break;
        case MA_SAVE_DRAWING: paint_save(); break;
        case MA_CLEAR_DRAWING: paint_action(PB_CLEAR); break;
        case MA_ADD_BOOKMARK: web_add_bookmark(); break;
        case MA_WEB_HOME:    web_go("about:home", 1); break;
        case MA_SHUTDOWN:    music_stop(); net_off(); systemShutDown(); break;
        case MA_WEB:         web_open(); break;
        case MA_LISTEN:      open_window("LISTEN"); break;
        case MA_TIME:        open_window("TIME"); break;
        case MA_POPPOL:      pp_open(); break;
        case MA_MUSIC_PAUSE: listen_toggle(); break;
        case MA_MUSIC_NEXT:  listen_skip(1); break;
    }
}

// Returns 1 when the click was used by the menus.
static int menu_click(int cx, int cy)
{
    menus_refresh();
    if (menu_open >= 0) {
        int m = menu_open;
        int i = menu_item_at(m, cx, cy);
        menu_open = -1;
        if (i >= 0) {
            menu_do(menus[m].items[i].action);
            return 1;
        }
        if (cy >= MENU_H) return 1;      // a click outside just closes the menu
    }
    if (cy < MENU_H) {
        if (cx >= PP_ICON_X - 1 && cx < PP_ICON_X + PP_ICON_W + 1) {
            pp_open();
            return 1;
        }
        if (cx >= W - BATT_W - 5) {                  // the battery: Settings > Display
            set_tab = SET_DISPLAY;
            open_window("SETTINGS");
            return 1;
        }
        if (cx >= menu_clock_x - 2) {                // the clock: Time
            open_window("TIME");
            return 1;
        }
        for (int m = 0; m < NMENUS; m++)
            if (cx >= menus[m].x && cx < menus[m].x + menu_title_w(m)) {
                menu_open = m;
                return 1;
            }
        return 1;
    }
    return 0;
}

// ---------------------------------------------------------------- PopPol
// Stage 1: rules only. poppol.c matches what you type against the fact file
// (sd:/_nds/poppol/facts.txt); this part draws the PopPol window on the top
// screen and the POPPOL tab on the bottom one, and does the actions after a
// Yes. Open it from the menu bar icon, VIEW > POPPOL, or by holding Select.

#define PP_IN_MAX   60

enum { PP_FACE_IDLE, PP_FACE_HAPPY, PP_FACE_UNSURE, PP_FACE_THINK };

static char pp_in[PP_IN_MAX + 1];       // what is being typed
static char pp_asked[PP_IN_MAX + 1];    // the last question
static pp_reply_t pp_rep;               // the last answer
static int pp_has_reply = 0;
static int pp_pending = 0;              // an action waits for Yes / No
static int pp_shown = 0;                // letters of the answer shown so far
static int pp_face = PP_FACE_IDLE;
static int pp_ready = 0;
static char pp_sugg[PP_NSUGGEST][PP_LINE_MAX];
static int pp_nsugg = 0;

// ---- past chats: kept in memory for the CHATS view, and appended to
// sd:/_nds/poppol/chats/YYYY-MM-DD.txt so they can be read in Notebook
#define PP_HIST 24
typedef struct {
    char time[6];
    char q[PP_IN_MAX + 1];
    char a[PP_TEXT_MAX];
} PPChat;
static PPChat pp_hist[PP_HIST];
static int pp_nhist = 0;          // total ever added (ring index = n % PP_HIST)
static int pp_view = 0;           // 0 = talk, 1 = CHATS
static int pp_chat_scroll = 0;    // lines up from the newest

// ---- the talk light: a DSi light that is on while PopPol is talking.
// Which one is kept in profile.txt as light=0 (off), 1 (wireless), 2 (camera),
// 3 (power, blinks). Ask PopPol "light wifi" and so on to change it.
#define IPC_CMD_LED 0x02000000u
static int pp_light_on = 0;

static int pp_game_count(void) { return ngames; }
static const char *pp_game_name(int i) { return (i >= 0 && i < ngames) ? games[i].name : ""; }

// ---- what PopPol knows about you, from his first-run questions
// (sd:/_nds/poppol/owner.txt, key=value). Nothing is built in: every DSi
// starts with a blank PopPol that asks.
enum { ME_NAME, ME_COLOR, ME_GAME, ME_MUSIC, ME_FOOD, ME_PET, ME_FUN, ME_N };
static const char *const me_keys[ME_N] = { "name", "color", "game", "music", "food", "pet", "fun" };
static const char *const me_questions[ME_N] = {
    "What should I call you?",
    "What's your favorite color?",
    "What's your favorite game?",
    "What music or band do you like most?",
    "What's your favorite food?",
    "Do you have a pet? Type its name, or no.",
    "What do you like doing for fun?",
};
#define ME_LEN 40
static char me_val[ME_N][ME_LEN];
static int me_loaded = 0, me_file = 0;     // me_file: owner.txt exists
static int wiz_step = -1;                  // the question being asked, -1 = none
static int wiz_offered = 0;                // asked once this session already
static int wiz_just_started = 0;

static void me_path(char *out, size_t n)
{
    find_card_root();
    snprintf(out, n, "%s_nds/poppol/owner.txt", card_root);
}

static void me_load(void)
{
    me_loaded = 1;
    me_file = 0;
    memset(me_val, 0, sizeof(me_val));
    if (!sd_ok) return;
    char p[64], line[96];
    me_path(p, sizeof(p));
    FILE *f = safe_open_r(p);
    if (!f) return;
    me_file = 1;
    while (fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\r\n")] = 0;
        char *eq = strchr(line, '=');
        if (!eq || line[0] == '#') continue;
        *eq = 0;
        for (int i = 0; i < ME_N; i++)
            if (!strcmp(line, me_keys[i])) clip_copy(me_val[i], ME_LEN, eq + 1, ME_LEN - 1);
    }
    fclose(f);
}

static void me_save(void)
{
    if (!sd_ok) return;
    char p[64];
    me_path(p, sizeof(p));
    FILE *f = safe_open_w(p);
    if (!f) return;
    fputs("# What PopPol knows about you. Edit or delete this file; say setup to answer again.\n", f);
    for (int i = 0; i < ME_N; i++) fprintf(f, "%s=%s\n", me_keys[i], me_val[i]);
    if (safe_commit(f, p)) me_file = 1;
}

static int me_no_pet(void)
{
    char l[ME_LEN];
    int i = 0;
    for (; me_val[ME_PET][i] && i < ME_LEN - 1; i++) l[i] = (char)tolower((unsigned char)me_val[ME_PET][i]);
    l[i] = 0;
    return !strcmp(l, "no") || !strcmp(l, "none") || !strcmp(l, "nope") || !strncmp(l, "no ", 3);
}

// your name: from the questions, else the DSi's own profile
static int me_name(char *out, int n)
{
    if (!me_loaded) me_load();
    if (me_val[ME_NAME][0]) { snprintf(out, n, "%s", me_val[ME_NAME]); return 1; }
    return profile_name_word(out, n);
}

static void me_sentence(int k, char *out, int n)
{
    const char *v = me_val[k];
    if (!v[0]) {
        snprintf(out, n, "You haven't told me that yet. Say setup and I'll ask you.");
        return;
    }
    switch (k) {
        case ME_COLOR: snprintf(out, n, "Your favorite color is %s.", v); break;
        case ME_GAME:  snprintf(out, n, "Your favorite game is %s.", v); break;
        case ME_MUSIC: snprintf(out, n, "You like %s most.", v); break;
        case ME_FOOD:  snprintf(out, n, "Your favorite food is %s.", v); break;
        case ME_PET:
            if (me_no_pet()) snprintf(out, n, "You told me you don't have a pet.");
            else snprintf(out, n, "Your pet is %s!", v);
            break;
        case ME_FUN:   snprintf(out, n, "For fun, you like %s.", v); break;
        default:       snprintf(out, n, "%s", v); break;
    }
}

static int me_var(const char *name, char *out, int n)
{
    if (strncmp(name, "me.", 3) != 0) return 0;
    if (!me_loaded) me_load();
    const char *k = name + 3;
    char nm[ME_LEN];
    if (!strcmp(k, "comma")) {
        if (me_name(nm, sizeof(nm))) snprintf(out, n, ", %s", nm);
        else out[0] = 0;
        return 1;
    }
    if (!strcmp(k, "name")) {
        if (me_val[ME_NAME][0]) snprintf(out, n, "You're %s!", me_val[ME_NAME]);
        else if (me_name(nm, sizeof(nm))) snprintf(out, n, "You're %s! That's the name on this DSi.", nm);
        else snprintf(out, n, "I don't know your name yet. Say setup and I'll ask.");
        return 1;
    }
    if (!strcmp(k, "all")) {
        int o = 0, any = 0;
        out[0] = 0;
        if (me_name(nm, sizeof(nm))) { o += snprintf(out + o, n - o, "You're %s.", nm); any = 1; }
        for (int i = ME_COLOR; i < ME_N && o < n - 1; i++)
            if (me_val[i][0]) {
                char t[96];
                me_sentence(i, t, sizeof(t));
                o += snprintf(out + o, n - o, "%s%s", any ? " " : "", t);
                any = 1;
            }
        if (!any) snprintf(out, n, "Not much yet! Say setup and I'll ask you a few questions.");
        return 1;
    }
    for (int i = ME_COLOR; i < ME_N; i++)
        if (!strcmp(k, me_keys[i])) { me_sentence(i, out, n); return 1; }
    return 0;
}

static void pp_say(const char *s);
static void pp_set_start_suggestions(void);

static void wiz_ask(void)
{
    char t[PP_TEXT_MAX], nm[ME_LEN];
    if (wiz_step == ME_NAME && me_name(nm, sizeof(nm)))
        snprintf(t, sizeof(t), "Question 1 of %d: %s (ENTER keeps %s.)", ME_N, me_questions[0], nm);
    else
        snprintf(t, sizeof(t), "Question %d of %d: %s", wiz_step + 1, ME_N, me_questions[wiz_step]);
    pp_say(t);
    snprintf(pp_sugg[0], PP_LINE_MAX, "SKIP");
    snprintf(pp_sugg[1], PP_LINE_MAX, "STOP QUESTIONS");
    pp_nsugg = 2;
}

static void wiz_start(int first)
{
    if (!me_loaded) me_load();
    wiz_offered = 1;
    wiz_step = 0;
    wiz_just_started = 1;
    if (first) {
        pp_say("Hi, I'm PopPol! Let's get to know each other: 7 quick questions. "
               "Type an answer and press ENTER. ENTER alone skips one.");
        pp_asked[0] = 0;
        snprintf(pp_sugg[0], PP_LINE_MAX, "OK, ASK ME");
        snprintf(pp_sugg[1], PP_LINE_MAX, "NOT NOW");
        pp_nsugg = 2;
        wiz_step = -2;                       // waiting for OK
        return;
    }
    wiz_ask();
}

static void wiz_finish(void)
{
    wiz_step = -1;
    me_save();
    char t[PP_TEXT_MAX], nm[ME_LEN];
    if (me_name(nm, sizeof(nm)))
        snprintf(t, sizeof(t), "Thanks, %s! I'll remember. Ask me what do you know about me, "
                 "or say setup to change your answers.", nm);
    else
        snprintf(t, sizeof(t), "Thanks! I'll remember. Ask me what do you know about me, "
                 "or say setup to change your answers.");
    pp_say(t);
    pp_set_start_suggestions();
}

// An answer typed (or tapped) while PopPol asks his questions.
static void wiz_answer(const char *q)
{
    char a[ME_LEN];
    while (*q == ' ') q++;
    clip_copy(a, sizeof(a), q, ME_LEN - 1);
    size_t n = strlen(a);
    while (n && (a[n - 1] == ' ' || a[n - 1] == '.' || a[n - 1] == '!')) a[--n] = 0;
    char l[ME_LEN];
    for (size_t i = 0; i <= n; i++) l[i] = (char)tolower((unsigned char)a[i]);
    snprintf(pp_asked, sizeof(pp_asked), "%s", a);
    if (wiz_step == -2) {                    // the first-run offer
        if (!strcmp(l, "not now") || !strcmp(l, "no") || !strcmp(l, "later")) {
            wiz_step = -1;
            me_save();                       // don't ask again; setup still works
            pp_say("Okay! Say setup whenever you like.");
            pp_set_start_suggestions();
            return;
        }
        wiz_step = 0;
        wiz_ask();
        return;
    }
    if (!strcmp(l, "stop questions") || !strcmp(l, "stop") || !strcmp(l, "cancel")) {
        wiz_finish();
        return;
    }
    if (n && strcmp(l, "skip")) clip_copy(me_val[wiz_step], ME_LEN, a, ME_LEN - 1);
    if (++wiz_step >= ME_N) { wiz_finish(); return; }
    wiz_ask();
}

static int pp_var(const char *name, char *out, int n)
{
    if (me_var(name, out, n)) return 1;
    static const char *const days[7] = { "Sunday", "Monday", "Tuesday", "Wednesday",
                                         "Thursday", "Friday", "Saturday" };
    static const char *const months[12] = { "January", "February", "March", "April", "May",
                                            "June", "July", "August", "September", "October",
                                            "November", "December" };
    struct tm t;
    now_tm(&t);
    if (strcmp(name, "time") == 0) {
        fmt_hm(out, (size_t)n, t.tm_hour, t.tm_min);
        return 1;
    }
    if (strcmp(name, "date") == 0) {
        snprintf(out, n, "%s, %s %d", days[t.tm_wday % 7], months[t.tm_mon % 12], t.tm_mday);
        return 1;
    }
    return 0;
}

static const pp_host_t pp_host = { pp_game_count, pp_game_name, pp_var };

// ---- PopPol's tips: a speech bubble at the bottom of the top screen that
// slides in, stays a few seconds and slides away. It never takes clicks.
#define TIP_SHOW   (60 * 7)       // frames on screen
#define TIP_SLIDE  10
#define TIP_GAP    (60 * 20)      // quiet time between two tips
static char tip_text[TIP_TEXT_MAX] = "";
static char tip_wait[TIP_TEXT_MAX] = "";
static int tip_start = -10000, tip_wait_from = 0, tip_wait_until = 0;
static int tip_word_at = 0;       // next word to bip as it appears

static u32 tip_battery = 15;
static int tip_low = 0;           // the battery is low right now

static int tips_var(const char *name, int *v)
{
    struct tm t;
    if (strcmp(name, "battery") == 0) { *v = (int)(tip_battery & BATTERY_LEVEL_MASK); return 1; }
    if (strcmp(name, "charging") == 0) { *v = (tip_battery & BATTERY_CHARGER_CONNECTED) ? 1 : 0; return 1; }
    if (strcmp(name, "hour") == 0) { now_tm(&t); *v = t.tm_hour; return 1; }
    if (strcmp(name, "uptime") == 0) { *v = frame / 3600; return 1; }
    return 0;
}

// Queue a tip to show after delay frames (if nothing is in the way by then).
static void tip_offer(const char *text, int delay)
{
    if (!text || !text[0]) return;
    snprintf(tip_wait, sizeof(tip_wait), "%s", text);
    tip_wait_from = frame + delay;
    tip_wait_until = frame + delay + 60 * 15;
}

static void tip_note_open(const char *title)
{
    char key[32], ev[32];
    snprintf(key, sizeof(key), "open.%s", title);
    snprintf(ev, sizeof(ev), "open %s", title);
    prof_add(key, 1);
    tip_offer(tips_event(ev), 30);
}

static int tip_visible(void) { return tip_text[0] && frame - tip_start < TIP_SHOW; }

static void pp_set_start_suggestions(void)
{
    for (int i = 0; i < PP_NSUGGEST; i++)
        snprintf(pp_sugg[i], PP_LINE_MAX, "%s", pp_start_suggestions[i]);
    pp_nsugg = PP_NSUGGEST;
}

// ---- PopPol's brain (DSi mode only). When the rules aren't sure, a small
// ternary model reads the question and names the fact entry ("@id") that
// answers it; the answer itself still comes from the fact file. The work is
// spread over frames so music and the cursor keep going.
static PModel pb_model;
static int pb_ok = 0;                   // a brain is loaded
static const char *pb_from = "OFF";     // "SD", "BUILT-IN" or "OFF"
static int pb_first_id = 0;             // first "@" word
static int pb_busy = 0;
static int pb_ids[PPM_MAXCTX];
static int pb_n, pb_pos, pb_op;
static int pb_frames;                   // frames the last answer took
static char pb_q[PP_IN_MAX + 1];
static pp_reply_t pb_rules;             // what the rules said, if the brain can't help

static int brain_take(const u8 *buf, u32 len)
{
    if (ppm_load(&pb_model, buf, len)) return 0;
    pb_first_id = -1;
    for (int i = 0; i < pb_model.V; i++)
        if (pb_model.words[i][0] == '@') { pb_first_id = i; break; }
    // an old talking model (PopPol Lab) has no @ words: not a router
    if (pb_first_id < 0 || ppm_find(&pb_model, "@dont-know") < 0) return 0;
    return 1;
}

static void brain_setup(void)
{
    pb_ok = 0;
    pb_from = "OFF";
    if (!isDSiMode()) return;           // DS mode: 4 MB and half the speed; rules only
    if (sd_ok) {
        // a newer brain from the training kit, if one was copied in
        char path[64];
        snprintf(path, sizeof(path), "%s_nds/poppol/brain.ppm", card_root);
        FILE *f = fopen(path, "rb");
        if (f) {
            fseek(f, 0, SEEK_END);
            long n = ftell(f);
            fseek(f, 0, SEEK_SET);
            u8 *b = (n > 40 && n < 2 * 1024 * 1024) ? memalign(32, n) : NULL;
            if (b && fread(b, 1, n, f) == (size_t)n && brain_take(b, (u32)n)) {
                pb_ok = 1;
                pb_from = "SD";
            } else {
                free(b);
            }
            fclose(f);
        }
    }
    if (!pb_ok && brain_take(poppol_brain_bin, poppol_brain_bin_size)) {
        pb_ok = 1;
        pb_from = "BUILT-IN";
    }
}

static int brain_start(const char *q)
{
    if (!pb_ok || pb_busy) return 0;
    snprintf(pb_q, sizeof(pb_q), "%s", q);
    char fixed[PP_TEXT_MAX];
    snprintf(fixed, sizeof(fixed), "%s", q);
    pp_fix_typos(fixed);
    pb_n = ppm_encode_question(&pb_model, fixed, pb_ids, PPM_MAXCTX - 1, NULL, 0);
    if (pb_n < 2) return 0;
    pb_pos = 0;
    pb_op = 0;
    pb_frames = 0;
    ppm_begin(&pb_model, pb_ids[0], 0, pb_n == 1);
    pb_busy = 1;
    return 1;
}

// Runs the brain for about half a frame (or one step at least).
// Returns the entry it picked once done, or -1 while still thinking.
static int brain_tick(void)
{
    if (!pb_busy) return -1;
    pb_frames++;
    int v0 = REG_VCOUNT, ops = ppm_ops(&pb_model);
    for (;;) {
        ppm_op(&pb_model, pb_op);
        if (++pb_op == ops) {
            pb_op = 0;
            if (++pb_pos == pb_n) {
                pb_busy = 0;
                const s32 *lg = ppm_logits();
                int best = -1;
                for (int i = pb_first_id; i < pb_model.V; i++) {
                    if (pb_model.words[i][0] != '@') continue;
                    if (best < 0 || lg[i] > lg[best]) best = i;
                }
                return best;
            }
            ppm_begin(&pb_model, pb_ids[pb_pos], pb_pos, pb_pos == pb_n - 1);
        }
        int used = REG_VCOUNT - v0;
        if (used < 0) used += 263;
        if (used > 140) return -1;
    }
}

static void pp_setup(void)
{
    char dir[40];
    if (sd_ok) {
        find_card_root();
        snprintf(dir, sizeof(dir), "%s_nds/poppol/", card_root);
    }
    pp_init(&pp_host, sd_ok ? dir : NULL);
    brain_setup();
    tips_init(sd_ok ? dir : NULL, tips_var);
    pp_set_start_suggestions();
    pp_ready = 1;
}

static void pp_say(const char *s);
static void pp_open(void)
{
    if (!pp_ready) pp_setup();
    // called while a tip shows: start from that tip, so it can be read again
    if (tip_visible() && !pp_has_reply) {
        pp_say(tip_text);
        pp_asked[0] = 0;
        tip_start = frame - TIP_SHOW + TIP_SLIDE;    // and tuck the bubble away
    }
    // PopPol knows the games in Arcade, so make sure the list is read
    if (sd_ok && !arc_scanned) {
        arcade_scan();
        pp_refresh_names();
    }
    open_window("POPPOL");
    // the first time PopPol is opened on this card: his get-to-know-you questions
    if (!me_loaded) me_load();
    if (sd_ok && !me_file && !wiz_offered && wiz_step == -1) wiz_start(1);
}

static void pp_say(const char *s);

static int pp_light_kind(void)
{
    int v = prof_get("light");
    if (!prof_get("light.set")) v = 1;        // default: the wireless light
    return v < 0 || v > 3 ? 0 : v;
}

// Light on or off (only sends when it changes). The ARM7 does the work.
static void pp_light(int on)
{
    int kind = pp_light_kind();
    if (!kind || !isDSiMode()) on = 0;
    if (on == pp_light_on) return;
    pp_light_on = on;
    fifoSendValue32(IPC_CH, IPC_CMD_LED | ((u32)kind << 8) | (u32)(on ? 1 : 0));
}

// Words and marks, counted the way PopPol's model splits text (tokens).
static int pp_tokens(const char *s)
{
    int n = 0;
    while (*s) {
        unsigned char c = (unsigned char)*s;
        if (isalnum(c) || c == '{' || c == '\'' || c == '/' || c == '+' || c == '-') {
            n++;
            while (*s && (isalnum((unsigned char)*s) || strchr("{}'/+-.", *s)) &&
                   !(*s == '.' && !isalpha((unsigned char)s[1])))
                s++;
        } else {
            if (strchr(".,!?:", c)) n++;
            s++;
        }
    }
    return n;
}

static void pp_log(const char *q, const char *a)
{
    struct tm t;
    now_tm(&t);
    PPChat *c = &pp_hist[pp_nhist % PP_HIST];
    snprintf(c->time, sizeof(c->time), "%02d:%02d", t.tm_hour, t.tm_min);
    snprintf(c->q, sizeof(c->q), "%s", q);
    snprintf(c->a, sizeof(c->a), "%s", a);
    pp_nhist++;
    pp_chat_scroll = 0;
    if (!sd_ok) return;
    char dir[64], path[96];
    find_card_root();
    snprintf(dir, sizeof(dir), "%s_nds/poppol/chats", card_root);
    mkdir(dir, 0777);
    snprintf(path, sizeof(path), "%s/%04d-%02d-%02d.txt", dir, t.tm_year + 1900, t.tm_mon + 1,
             t.tm_mday);
    FILE *f = fopen(path, "ab");
    if (!f) return;
    if (q[0]) fprintf(f, "%s you: %s\n", c->time, q);
    fprintf(f, "%s poppol: %s\n", c->time, a);
    fclose(f);
}

// "tips off", "voice on" and so on: switches kept in PopPol's profile.
static int pp_switch(const char *q)
{
    static const struct { const char *ask, *key, *say; int v; } sw[] = {
        { "tips off", "tips", "Okay, no more tips. Say tips on to bring them back.", 0 },
        { "tips on", "tips", "Tips are back on.", 1 },
        { "voice off", "voice", "Okay, I'll talk quietly.", 0 },
        { "voice on", "voice", "Bip bop! My voice is back.", 1 },
        { "light off", "light", "Okay, no light when I talk.", 0 },
        { "light wifi", "light", "I'll light the wireless light when I talk.", 1 },
        { "light camera", "light", "I'll light the camera light when I talk.", 2 },
        { "light power", "light", "I'll blink the power light when I talk.", 3 },
    };
    char l[PP_IN_MAX + 1];
    int n = 0;
    for (const char *c = q; *c && n < PP_IN_MAX; c++)
        if (*c != '!' && *c != '.') l[n++] = (char)(*c >= 'A' && *c <= 'Z' ? *c + 32 : *c);
    l[n] = 0;
    if (strcmp(l, "saver off") == 0 || strcmp(l, "saver on") == 0) {
        int on = l[7] == 'n';
        dim_secs = on ? 60 : 0;
        wifi_idle_off = on;
        settings_save();
        pp_say(on ? "Battery saver is on: dim screens after a minute, Wi-Fi off when unused."
                  : "Okay, the screens stay bright and Wi-Fi stays on.");
        pp_face = PP_FACE_HAPPY;
        return 1;
    }
    if (!strcmp(l, "setup") || !strcmp(l, "set up") || !strcmp(l, "get to know me") ||
        !strcmp(l, "ask me your questions") || !strcmp(l, "redo setup")) {
        wiz_start(0);
        return 1;
    }
    // when is my birthday: from the console's own settings
    if (strstr(l, "my birthday")) {
        char nm[ME_LEN], say[120];
        int has = me_name(nm, sizeof(nm));
        if (strstr(l, "birthday")) {
            static const char *const mon[12] = { "January", "February", "March", "April", "May",
                "June", "July", "August", "September", "October", "November", "December" };
            if (!profile_bday_ok())
                snprintf(say, sizeof(say), "Your DSi doesn't know your birthday. Set it in the DSi's System Settings.");
            else if (profile_is_birthday())
                snprintf(say, sizeof(say), "It's today! Happy birthday%s%s!", has ? ", " : "", has ? nm : "");
            else
                snprintf(say, sizeof(say), "Your birthday is %s %d.",
                         mon[PersonalData->birthMonth - 1], PersonalData->birthDay);
        } else if (has) {
            snprintf(say, sizeof(say), "You're %s! That's the name on this DSi.", nm);
        } else {
            snprintf(say, sizeof(say), "This DSi has no name set. Add one in the DSi's System Settings.");
        }
        pp_say(say);
        pp_face = PP_FACE_HAPPY;
        return 1;
    }
    for (unsigned i = 0; i < sizeof(sw) / sizeof(sw[0]); i++)
        if (strcmp(l, sw[i].ask) == 0) {
            prof_set(sw[i].key, sw[i].v);
            if (strcmp(sw[i].key, "light") == 0) prof_set("light.set", 1);
            pp_say(sw[i].say);
            pp_face = PP_FACE_HAPPY;
            return 1;
        }
    return 0;
}

static void tip_offer(const char *text, int delay);
static void pp_show_reply(const char *q);

static void pp_submit(const char *q)
{
    if (pb_busy) return;
    if (wiz_step != -1) { wiz_answer(q); pp_in[0] = 0; return; }
    if (!q[0]) return;
    snprintf(pp_asked, sizeof(pp_asked), "%s", q);
    if (pp_switch(q)) {
        pp_set_start_suggestions();
        pp_in[0] = 0;
        return;
    }
    prof_add("ask.count", 1);
    tip_offer(tips_event("ask"), 150);
    pp_ask(q, &pp_rep);
    if (pp_rep.score < PP_BRAIN_BELOW && brain_start(q)) {
        // the rules aren't sure: let the brain read it too (brain_done finishes)
        pb_rules = pp_rep;
        memset(&pp_rep, 0, sizeof(pp_rep));
        pp_view = 0;
        pp_has_reply = 1;
        pp_shown = 0;
        pp_pending = 0;
        pp_face = PP_FACE_THINK;
        pp_in[0] = 0;
        return;
    }
    pp_show_reply(q);
}

// The brain picked entry `best` (a word index), or gave up (-1).
static void brain_done(int best)
{
    const char *id = best >= 0 ? pb_model.words[best] + 1 : "dont-know";
    pp_reply_t r = pb_rules;
    if (strcmp(id, "dont-know") != 0 && pp_answer_id(pb_q, id, &r))
        r.score = -1;                  // marks a brain answer in the info line
    else
        r = pb_rules;
    pp_rep = r;
    pp_show_reply(pb_q);
}

static void pp_show_reply(const char *q)
{
    pp_log(q, pp_rep.text);
    pp_view = 0;
    pp_has_reply = 1;
    pp_shown = 0;
    pp_pending = (pp_rep.kind == PP_ACT);
    pp_face = (pp_rep.kind == PP_UNSURE) ? PP_FACE_UNSURE : PP_FACE_HAPPY;
    if (pp_rep.kind == PP_UNSURE && pp_rep.nsuggest > 0) {
        for (int i = 0; i < pp_rep.nsuggest; i++)
            snprintf(pp_sugg[i], PP_LINE_MAX, "%s", pp_rep.suggest[i]);
        pp_nsugg = pp_rep.nsuggest;
    } else {
        pp_set_start_suggestions();
    }
    pp_in[0] = 0;
}

static void pp_say(const char *s)
{
    memset(&pp_rep, 0, sizeof(pp_rep));
    pp_rep.kind = PP_SAY;
    snprintf(pp_rep.text, sizeof(pp_rep.text), "%s", s);
    pp_log(pp_asked, s);
    pp_asked[0] = 0;
    pp_view = 0;
    pp_has_reply = 1;
    pp_shown = 0;
    pp_pending = 0;
}

// The window titles PopPol may open (open_window keeps the pointer).
static const char *pp_title(const char *t)
{
    static const char *const titles[] = { "DRIVES", "NOTEBOOK", "ARCADE", "SETTINGS", "TIME",
                                          "LISTEN", "UTILITIES", "CALCULATOR", "PAINT",
                                          "TRASH", "ABOUT", "VOICE MEMOS", "FILE TRANSFER" };
    for (unsigned i = 0; i < sizeof(titles) / sizeof(titles[0]); i++)
        if (strcmp(titles[i], t) == 0) return titles[i];
    return NULL;
}

static void pp_answer(int yes)
{
    if (!pp_pending) return;
    pp_pending = 0;
    pp_asked[0] = 0;               // the question is already in the chat log
    if (!yes) {
        pp_say("Okay, I won't.");
        return;
    }
    switch (pp_rep.act) {
        case PP_DO_OPEN: {
            const char *t = pp_title(pp_rep.arg);
            if (t) {
                pp_say("Done.");
                open_window(t);
            }
            break;
        }
        case PP_DO_PLAY:
            pp_say("Starting it now. Have fun!");
            open_window("ARCADE");
            arcade_play(pp_rep.game);
            break;
        case PP_DO_MUSIC_TOGGLE:
            listen_toggle();
            pp_say("Done.");
            break;
        case PP_DO_MUSIC_NEXT:
            listen_skip(1);
            pp_say("Next song.");
            break;
        case PP_DO_NEW_NOTE:
            pp_say("Here's a fresh note.");
            open_window("NOTEBOOK");
            note_new();
            break;
        default:
            break;
    }
}

static void pp_type(char c)
{
    int n = (int)strlen(pp_in);
    if (c == '\b') {
        if (n > 0) pp_in[n - 1] = 0;
    } else if (c == '\n') {
        pp_submit(pp_in);
    } else if (c >= 32 && c < 127 && n < PP_IN_MAX) {
        pp_in[n] = c;
        pp_in[n + 1] = 0;
    }
}

// One bip for a word. The note comes from the word's letters, so the same
// word always sounds the same, and a question goes up at the end.
static int pp_last_blip = -100;
static void pp_blip_word(const char *w)
{
    if (!voice_on() || frame - pp_last_blip < 3) return;
    pp_last_blip = frame;
    unsigned h = 0;
    int n = 0;
    while (w[n] && w[n] != ' ') h = h * 31 + (unsigned char)w[n++];
    int note = 1 + (int)(h % 5);
    if (n > 0 && w[n - 1] == '?') note = 7;
    else if (n > 0 && (w[n - 1] == '.' || w[n - 1] == '!')) note = 0;
    sound_blip(note);
}

// Advance the word-by-word reveal; returns 1 while it is still going.
static int pp_tick(void)
{
    static int quiet_since = 0;
    int len = pp_has_reply ? (int)strlen(pp_rep.text) : 0;
    if (pp_shown >= len) {
        // the talk light stays on a moment after the last word
        if (pp_light_on && frame - quiet_since > 20) pp_light(0);
        return 0;
    }
    quiet_since = frame;
    pp_light(1);
    int before = pp_shown;
    pp_shown += 2;
    if (pp_shown > len) pp_shown = len;
    // PopPol's voice: a bip for each word, its note picked from the word
    for (int i = before; i < pp_shown; i++)
        if (i == 0 || pp_rep.text[i - 1] == ' ') { pp_blip_word(pp_rep.text + i); break; }
    return 1;
}

// PopPol himself: a small robot head with a visor, 24 x 26.
static void draw_pp_face(int x, int y, int face, int sc)
{
    rect(x + 11 * sc, y, 2 * sc, 3 * sc, BLACK);                // antenna
    rect(x + 10 * sc, y - 2 * sc, 4 * sc, 2 * sc, BLACK);
    rect(x, y + 3 * sc, 24 * sc, 23 * sc, BLACK);               // head
    rect(x + 1 * sc, y + 4 * sc, 22 * sc, 21 * sc, YELLOW);
    rect(x + 3 * sc, y + 8 * sc, 18 * sc, 8 * sc, BLACK);       // visor
    switch (face) {
        case PP_FACE_HAPPY:                                     // ^ ^
            for (int e = 0; e < 2; e++) {
                int ex = x + (6 + e * 9) * sc, ey = y + 10 * sc;
                rect(ex, ey + 2 * sc, sc, sc, WHITE);
                rect(ex + sc, ey + sc, sc, sc, WHITE);
                rect(ex + 2 * sc, ey, sc, sc, WHITE);
                rect(ex + 3 * sc, ey + sc, sc, sc, WHITE);
                rect(ex + 4 * sc, ey + 2 * sc, sc, sc, WHITE);
            }
            break;
        case PP_FACE_THINK:                                     // eyes look up, a dot runs
            rect(x + 7 * sc, y + 9 * sc, 3 * sc, 2 * sc, WHITE);
            rect(x + 15 * sc, y + 9 * sc, 3 * sc, 2 * sc, WHITE);
            rect(x + (5 + ((frame / 6) % 5) * 3) * sc, y + 14 * sc, 2 * sc, sc, WHITE);
            break;
        case PP_FACE_UNSURE:                                    // one eye up
            rect(x + 6 * sc, y + 9 * sc, 3 * sc, 3 * sc, WHITE);
            rect(x + 15 * sc, y + 12 * sc, 4 * sc, 2 * sc, WHITE);
            break;
        default:                                                // two eyes
            rect(x + 6 * sc, y + 10 * sc, 3 * sc, 4 * sc, WHITE);
            rect(x + 15 * sc, y + 10 * sc, 3 * sc, 4 * sc, WHITE);
            break;
    }
    for (int i = 0; i < 3; i++)                                 // mouth grille
        rect(x + (8 + i * 3) * sc, y + 19 * sc, 2 * sc, 3 * sc, BLACK);
    rect(x + 2 * sc, y + 20 * sc, sc, sc, BLACK);               // bolts
    rect(x + 21 * sc, y + 20 * sc, sc, sc, BLACK);
}

// Word-wrap s (only its first n letters) into lines at most maxw pixels wide.
static int pp_wrap(const char *s, int n, int maxw, char lines[][PP_TEXT_MAX], int maxlines)
{
    int nl = 0, i = 0;
    int slen = (int)strlen(s);
    if (n > slen) n = slen;
    while (i < n && nl < maxlines) {
        while (i < n && s[i] == ' ') i++;
        int start = i, last_fit = -1;
        char buf[PP_TEXT_MAX];
        while (i <= n) {
            int len = i - start;
            if (len >= PP_TEXT_MAX - 1) break;
            memcpy(buf, s + start, len);
            buf[len] = 0;
            if (text_w(buf) > maxw) break;
            if (i == n || s[i] == ' ') last_fit = i;
            if (i == n) break;
            i++;
        }
        if (last_fit < 0) last_fit = (i > start) ? i - 1 : start + 1;   // one long word
        int len = last_fit - start;
        if (len > PP_TEXT_MAX - 1) len = PP_TEXT_MAX - 1;
        memcpy(lines[nl], s + start, len);
        lines[nl][len] = 0;
        nl++;
        i = last_fit;
    }
    return nl;
}

#define PPW_TEXT_X  34
#define PPW_IN_FROM_BOTTOM 25
#define PPW_BTN_FROM_BOTTOM 13
#define PPW_BTN_W   36

// The CHATS view: past questions and answers, newest at the bottom.
static void draw_pp_chats(const Window *wn, int top, int bottom)
{
    int x = wn->x, tw = wn->w - 16;
    int rows = (bottom - top) / 8;
    if (pp_nhist == 0) {
        text(x + 6, top, "NO CHATS YET. ASK ME SOMETHING!", BLACK);
        return;
    }
    // lay out every remembered chat into lines, then show a window of them
    static char lines[96][PP_TEXT_MAX];
    static u8 is_q[96];
    int n = 0;
    int first = pp_nhist > PP_HIST ? pp_nhist - PP_HIST : 0;
    for (int i = first; i < pp_nhist && n < 96; i++) {
        const PPChat *c = &pp_hist[i % PP_HIST];
        char buf[PP_TEXT_MAX + 16];
        char wl[8][PP_TEXT_MAX];
        if (c->q[0]) {
            snprintf(buf, sizeof(buf), "%s YOU: %s", c->time, c->q);
            int k = pp_wrap(buf, (int)strlen(buf), tw, wl, 3);
            for (int j = 0; j < k && n < 96; j++, n++) { strcpy(lines[n], wl[j]); is_q[n] = 1; }
        }
        snprintf(buf, sizeof(buf), "POPPOL: %s", c->a);
        int k = pp_wrap(buf, (int)strlen(buf), tw, wl, 8);
        for (int j = 0; j < k && n < 96; j++, n++) { strcpy(lines[n], wl[j]); is_q[n] = 0; }
    }
    int max_scroll = n > rows ? n - rows : 0;
    if (pp_chat_scroll > max_scroll) pp_chat_scroll = max_scroll;
    if (pp_chat_scroll < 0) pp_chat_scroll = 0;
    int start = n - rows - pp_chat_scroll;
    if (start < 0) start = 0;
    for (int i = 0; i < rows && start + i < n; i++) {
        int y = top + i * 8;
        if (is_q[start + i]) rect(x + 4, y - 1, 2, 7, YELLOW);
        text(x + 8, y, lines[start + i], BLACK);
    }
    if (max_scroll) text(x + wn->w - 30, bottom - 7, "Y/B", BLACK);
}

static const char *const pp_tab_names[2] = { "TALK", "CHATS" };

static void draw_poppol_body(const Window *wn)
{
    draw_win_tabs(wn, pp_tab_names, 2, pp_view);
    int x = wn->x, y = wn->y + TITLE_H + WT_TAB_H + 1;
    int iy = wn->y + wn->h - PPW_IN_FROM_BOTTOM;
    int by = wn->y + wn->h - PPW_BTN_FROM_BOTTOM;

    if (pp_view == 1) {
        draw_pp_chats(wn, y + 4, iy - 2);
    } else {
        draw_pp_face(x + 5, y + 6, pp_face, 1);
        int tx = x + PPW_TEXT_X, tw = wn->w - PPW_TEXT_X - 6;
        int ty = y + 4;
        char lines[12][PP_TEXT_MAX];
        if (pp_has_reply) {
            if (pp_asked[0]) {
                char q[PP_IN_MAX + 4];
                snprintf(q, sizeof(q), "> %s", pp_asked);
                int n = pp_wrap(q, (int)strlen(q), tw, lines, 2);
                for (int i = 0; i < n; i++, ty += 8) text(tx, ty, lines[i], BLACK);
                ty += 3;
            }
            int room = (iy - 12 - ty) / 8;
            if (room > 12) room = 12;
            if (pb_busy) {
                static const char *const dots[4] = { "Thinking", "Thinking.", "Thinking..", "Thinking..." };
                text(tx, ty, dots[(frame / 10) & 3], BLACK);
            }
            int n = pp_wrap(pp_rep.text, pp_shown, tw, lines, room);
            for (int i = 0; i < n; i++, ty += 8) text(tx, ty, lines[i], BLACK);
            // what's behind the answer: which fact, how sure, how many tokens
            if (!pb_busy && pp_shown >= (int)strlen(pp_rep.text)) {
                char info[64];
                int toks = pp_tokens(pp_asked) + pp_tokens(pp_rep.text) + 3;
                if (wiz_step != -1)
                    snprintf(info, sizeof(info), "ENTER ALONE SKIPS - POPPOL TAB TO STOP");
                else if (pp_rep.id[0] && pp_rep.score < 0)
                    snprintf(info, sizeof(info), "@%s  BRAIN %d.%dS  %d/128 TOKENS", pp_rep.id,
                             pb_frames / 60, (pb_frames % 60) / 6, toks);
                else if (pp_rep.id[0])
                    snprintf(info, sizeof(info), "@%s  %d%%  %d/128 TOKENS", pp_rep.id,
                             pp_rep.score / 10, toks);
                else
                    snprintf(info, sizeof(info), "%d/128 TOKENS", toks);
                for (char *c = info; *c; c++) *c = (char)toupper((unsigned char)*c);
                while (text_w(info) > wn->w - 12 && strlen(info) > 4) info[strlen(info) - 1] = 0;
                rect(x + 4, iy - 11, wn->w - 8, 1, BLACK);
                text(x + 6, iy - 8, info, BLACK);
            }
        } else {
            int n = pp_wrap("Hi, I'm PopPol! Type a question on KEYS and press ENTER, "
                            "or tap the POPPOL tab for ideas.", 200, tw, lines, 6);
            for (int i = 0; i < n; i++, ty += 8) text(tx, ty, lines[i], BLACK);
        }
    }

    // what's being typed
    frame_rect(x + 5, iy, wn->w - 10, 11, BLACK);
    char shown[PP_IN_MAX + 3];
    const char *src = pp_in;
    while (text_w(src) > wn->w - 24) src++;        // keep the end in view
    snprintf(shown, sizeof(shown), "%s%s", src, (frame & 16) ? "_" : "");
    text(x + 8, iy + 3, shown, BLACK);

    if (pp_pending) {
        draw_button(x + 5, by, PPW_BTN_W, "YES");
        draw_button(x + 5 + PPW_BTN_W + 4, by, PPW_BTN_W, "NO");
        text(x + 5 + 2 * PPW_BTN_W + 12, by + 2, "A = YES  B = NO", BLACK);
    } else {
        draw_button(x + 5, by, PPW_BTN_W, "ASK");
        draw_button(x + 5 + PPW_BTN_W + 4, by, PPW_BTN_W, "CLEAR");
    }
}

static void click_poppol(Window *wn, int cx, int cy)
{
    int x = wn->x, by = wn->y + wn->h - PPW_BTN_FROM_BOTTOM;
    int b0 = in_rect(cx, cy, x + 5, by, PPW_BTN_W, NB_H);
    int b1 = in_rect(cx, cy, x + 5 + PPW_BTN_W + 4, by, PPW_BTN_W, NB_H);
    int t = win_tab_at(wn, 2, cx, cy);
    if (t >= 0) {
        if (t != pp_view) { pp_view = t; pp_chat_scroll = 0; }
        return;
    }
    if (pp_pending) {
        if (b0) pp_answer(1);
        else if (b1) pp_answer(0);
    } else {
        if (b0) pp_submit(pp_in);
        else if (b1) pp_in[0] = 0;
    }
}

// ---- the POPPOL tab on the bottom screen
#define PT_SUG_Y   46
#define PT_SUG_H   24
#define PT_SUG_GAP 4
#define PT_BTN_Y   (PT_SUG_Y + 3 * (PT_SUG_H + PT_SUG_GAP) + 4)
#define PT_BTN_H   26

static void big_button(int x, int y, int w, int h, const char *label, int sc)
{
    u8 f = key_fill(label);
    rect(x, y, w, h, BLACK);
    rect(x + 1, y + 1, w - 2, h - 2, f);
    int tw = text_w_s(label, sc);
    if (tw > w - 6 && sc > 1) { sc = 1; tw = text_w_s(label, 1); }
    text_s(x + (w - tw) / 2, y + (h - 5 * sc) / 2, label, key_ink(f), sc);
}

static void render_pop_tab(void)
{
    if (!pp_ready) pp_setup();
    draw_pp_face(6, TAB_H + 4, pp_face, 1);
    // the question box
    frame_rect(36, TAB_H + 6, W - 42, 15, BLACK);
    char shown[PP_IN_MAX + 3];
    const char *src = pp_in;
    while (text_w_s(src, 1) > W - 52) src++;
    snprintf(shown, sizeof(shown), "%s_", src);
    if (!pp_in[0]) text(40, TAB_H + 11, "TYPE ON KEYS, OR TAP AN IDEA:", BLACK);
    else text(40, TAB_H + 11, shown, BLACK);

    for (int i = 0; i < pp_nsugg; i++)
        big_button(8, PT_SUG_Y + i * (PT_SUG_H + PT_SUG_GAP), W - 16, PT_SUG_H, pp_sugg[i], 2);

    int bw = (W - 16 - 8) / 3;
    if (pp_pending) {
        big_button(8, PT_BTN_Y, bw * 3 / 2, PT_BTN_H, "YES", 2);
        big_button(8 + bw * 3 / 2 + 8, PT_BTN_Y, W - 24 - bw * 3 / 2, PT_BTN_H, "NO", 2);
    } else {
        big_button(8, PT_BTN_Y, bw, PT_BTN_H, "KEYS", 2);
        big_button(8 + bw + 4, PT_BTN_Y, bw, PT_BTN_H, "ASK", 2);
        big_button(8 + 2 * (bw + 4), PT_BTN_Y, bw, PT_BTN_H, "CLEAR", 2);
    }
    const char *hint = "HOLD SELECT TO CALL POPPOL";
    text(W / 2 - text_w(hint) / 2, H - 9, hint, BLACK);
}

// A tap on the POPPOL tab. Returns the mode to switch to (or the same one).
static int pop_tab_touch(int tx, int ty, int mode)
{
    for (int i = 0; i < pp_nsugg; i++)
        if (in_rect(tx, ty, 8, PT_SUG_Y + i * (PT_SUG_H + PT_SUG_GAP), W - 16, PT_SUG_H)) {
            sound_tick();
            char q[PP_LINE_MAX];
            snprintf(q, sizeof(q), "%s", pp_sugg[i]);
            wiz_just_started = 0;
            pp_open();
            if (!wiz_just_started) pp_submit(q);
            return mode;
        }
    int bw = (W - 16 - 8) / 3;
    if (!in_rect(tx, ty, 0, PT_BTN_Y, W, PT_BTN_H)) return mode;
    sound_tick();
    if (pp_pending) {
        pp_answer(tx < 8 + bw * 3 / 2 + 4);
        return mode;
    }
    if (tx < 8 + bw + 2) return MODE_KEYS;
    pp_open();
    if (tx < 8 + 2 * bw + 6) pp_submit(pp_in);
    else pp_in[0] = 0;
    return mode;
}

static void draw_pp_menu_icon(void)
{
    // a tiny PopPol head in the menu bar
    int x = PP_ICON_X, y = 1;
    rect(x + 4, y, 2, 1, BLACK);
    rect(x + 1, y + 1, 9, 7, BLACK);
    rect(x + 2, y + 2, 7, 5, YELLOW);
    rect(x + 2, y + 3, 7, 2, BLACK);
    rect(x + 3, y + 3, 1, 1, WHITE);
    rect(x + 7, y + 3, 1, 1, WHITE);
}

static void draw_menu_clock(void)
{
    struct tm t;
    now_tm(&t);
    char buf[12];
    fmt_hm(buf, sizeof(buf), t.tm_hour, t.tm_min);
    int x = W - BATT_W - text_w(buf) - 9;
    menu_clock_x = x;
    text(x, 3, buf, BLACK);
    if (any_alarm_on()) {                     // a small bell: an alarm is set
        x -= 9;
        rect(x + 3, 1, 3, 1, BLACK);
        rect(x + 2, 2, 5, 4, BLACK);
        rect(x + 1, 6, 7, 1, BLACK);
        rect(x + 4, 7, 1, 1, BLACK);
    }
    if (xf_state == 2) {                      // arrows: File Transfer is on
        x -= 9;
        rect(x + 2, 1, 1, 7, BLACK); rect(x + 1, 2, 3, 1, BLACK);
        rect(x + 5, 1, 1, 7, BLACK); rect(x + 4, 6, 3, 1, BLACK);
    }
    if (music_state() == MUSIC_PLAYING) {     // a small note: music is on
        x -= 9;
        rect(x + 3, 1, 1, 6, BLACK);
        rect(x + 4, 1, 2, 1, BLACK);
        rect(x + 5, 2, 1, 1, BLACK);
        rect(x + 1, 6, 3, 2, BLACK);
    }
}

// Runs every frame: starts a waiting tip, checks the battery and the clock,
// bips the words in. Returns 1 when the top screen needs redrawing.
static int tip_tick(void)
{
    if ((frame % 600) == 300) {                  // the battery, every 10 s
        tip_battery = getBatteryLevel();
        int lvl = (int)(tip_battery & BATTERY_LEVEL_MASK);
        int low = lvl <= 3 && !(tip_battery & BATTERY_CHARGER_CONNECTED);
        // low: PopPol's tip (or a plain warning when tips are off), and a beep;
        // nearly empty: a second warning, whatever the tip settings
        static int tip_crit = 0;
        int crit = lvl <= 1 && !(tip_battery & BATTERY_CHARGER_CONNECTED);
        if (low && !tip_low) {
            const char *t = tips_event("battery");
            tip_offer(t ? t : "The battery is getting low. Time to plug in the charger!", 0);
            sound_beep();
        }
        if (crit && !tip_crit) {
            tip_offer("The battery is almost empty! Save your work and plug in now.", 0);
            sound_beep();
        }
        tip_low = low;
        tip_crit = crit;
    }
    if ((frame % 3600) == 1800) tip_offer(tips_event("minute"), 0);

    if (tip_wait[0] && frame >= tip_wait_from) {
        if (frame > tip_wait_until) {
            tip_wait[0] = 0;                     // waited too long: drop it
        } else if (!confirm_open && !dlg_kind && ring_kind == RING_NONE && menu_open < 0 &&
                   frame - tip_start > TIP_SHOW + TIP_GAP / (tip_low ? 4 : 1)) {
            memcpy(tip_text, tip_wait, sizeof(tip_text));
            tip_wait[0] = 0;
            tip_start = frame;
            tip_word_at = 0;
        }
    }
    if (!tip_text[0]) return 0;
    int age = frame - tip_start;
    if (age >= TIP_SHOW) {
        tip_text[0] = 0;
        return 1;
    }
    // bip the first few words as the bubble slides in
    if (age >= TIP_SLIDE && (age - TIP_SLIDE) % 4 == 0 && tip_word_at < 4) {
        const char *w = tip_text;
        for (int i = 0; i < tip_word_at && w; i++) {
            w = strchr(w, ' ');
            if (w) w++;
        }
        if (w && *w) pp_blip_word(w);
        tip_word_at++;
    }
    return age <= TIP_SLIDE || age >= TIP_SHOW - TIP_SLIDE || age == TIP_SLIDE + 1;
}

#define TIP_X   46
#define TIP_W   (W - 2 * TIP_X)
static void draw_tip(void)
{
    if (!tip_visible()) return;
    int age = frame - tip_start;
    int in = age < TIP_SLIDE ? TIP_SLIDE - age : 0;
    int out = age > TIP_SHOW - TIP_SLIDE ? age - (TIP_SHOW - TIP_SLIDE) : 0;
    int off = (in > out ? in : out) * 6;

    char lines[4][PP_TEXT_MAX];
    int bx = TIP_X + 28, bw = TIP_W - 28;
    int n = pp_wrap(tip_text, (int)strlen(tip_text), bw - 10, lines, 4);
    int bh = n * 8 + 8;
    int by = H - 6 - bh + off;
    // PopPol peeking up from the bottom edge, beside his bubble
    draw_pp_face(TIP_X, H - 30 + off, PP_FACE_HAPPY, 1);
    rect(bx, by, bw, bh, BLACK);
    rect(bx + 1, by + 1, bw - 2, bh - 2, WHITE);
    rect(bx + 1, by + bh - 2, bw - 2, 1, YELLOW);
    // the tail, pointing at PopPol
    for (int i = 0; i < 4; i++) {
        rect(bx - 4 + i, by + bh - 12 + i, 1, 8 - 2 * i, BLACK);
        if (i > 0) rect(bx - 4 + i, by + bh - 11 + i, 1, 6 - 2 * i > 0 ? 6 - 2 * i : 1, WHITE);
    }
    rect(bx, by + bh - 11, 1, 6, WHITE);
    for (int i = 0; i < n; i++) text(bx + 5, by + 5 + i * 8, lines[i], BLACK);
}

// ---------------------------------------------------------------- wallpaper
// Built in: DOTS (the classic), GRID, HILLS, WAVES, POPPOL. After those come
// the pictures in <card>/Pictures (BMP, 1/4/8-bit, any size: the middle is
// shown). Colours are matched to the theme's. The backdrop is drawn once
// into wall_cache and copied each frame.

// ---- a small BMP reader (uncompressed 1, 4, 8, 24 or 32-bit), shared by
// the wallpaper and the camera's album
typedef struct {
    FILE *f;
    int w, h, bpp, flip, ncol;
    u32 off, row;
    u32 pal[256];
    u8 *line;
    int cur;                     // which row is in line, or -1
} Bmp;

static u32 le32(const u8 *b) { return b[0] | (b[1] << 8) | (b[2] << 16) | ((u32)b[3] << 24); }

static void bmp_close(Bmp *b)
{
    if (b->f) fclose(b->f);
    free(b->line);
    b->f = NULL;
    b->line = NULL;
}

static int bmp_open(Bmp *b, const char *path)
{
    memset(b, 0, sizeof(*b));
    b->cur = -1;
    b->f = fopen(path, "rb");
    if (!b->f) return 0;
    u8 h[54];
    if (fread(h, 1, 54, b->f) != 54 || h[0] != 'B' || h[1] != 'M') { bmp_close(b); return 0; }
    u32 hsz = le32(h + 14), comp = le32(h + 30), used = le32(h + 46);
    b->off = le32(h + 10);
    b->w = (int)le32(h + 18);
    int ht = (int)le32(h + 22);
    b->bpp = h[28] | (h[29] << 8);
    b->flip = ht > 0;
    b->h = ht < 0 ? -ht : ht;
    int bpp = b->bpp;
    if (!((comp == 0 && (bpp == 1 || bpp == 4 || bpp == 8 || bpp == 24 || bpp == 32)) ||
          (comp == 3 && bpp == 32)) ||
        b->w <= 0 || b->w > 4096 || b->h <= 0 || b->h > 4096) { bmp_close(b); return 0; }
    if (bpp <= 8) {
        b->ncol = used ? (int)used : 1 << bpp;
        if (b->ncol > 256) b->ncol = 256;
        fseek(b->f, 14 + hsz, SEEK_SET);
        for (int i = 0; i < b->ncol; i++) {
            u8 q[4];
            if (fread(q, 1, 4, b->f) != 4) break;
            b->pal[i] = ((u32)q[2] << 16) | (q[1] << 8) | q[0];
        }
    }
    b->row = (u32)((b->w * bpp + 31) / 32 * 4);
    b->line = malloc(b->row);
    if (!b->line) { bmp_close(b); return 0; }
    return 1;
}

// Make row y (0 = top) current. 0 on a read error.
static int bmp_seek_row(Bmp *b, int y)
{
    if (y == b->cur) return 1;
    int fr = b->flip ? b->h - 1 - y : y;
    if (fseek(b->f, b->off + (u32)fr * b->row, SEEK_SET) || fread(b->line, 1, b->row, b->f) != b->row)
        return 0;
    b->cur = y;
    return 1;
}

static u32 bmp_rgb(const Bmp *b, int x)   // 0xRRGGBB of pixel x in the current row
{
    const u8 *l = b->line;
    switch (b->bpp) {
        case 32: return ((u32)l[x * 4 + 2] << 16) | (l[x * 4 + 1] << 8) | l[x * 4];
        case 24: return ((u32)l[x * 3 + 2] << 16) | (l[x * 3 + 1] << 8) | l[x * 3];
        case 8:  return b->pal[l[x]];
        case 4:  return b->pal[(l[x >> 1] >> ((x & 1) ? 0 : 4)) & 15];
        default: return b->pal[(l[x >> 3] >> (7 - (x & 7))) & 1];
    }
}

// Few colours (drawings): the nearest theme colour. Photos: the colour cube
// with an ordered dither, or black and white dots in OWL MONO.
static const u8 bayer4[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };

static u8 nearest_role(u32 c)
{
    static const u8 roles[] = { WHITE, BLACK, RED, BLUE, YELLOW, DESK, DESK2, HI, GOLD, CORAL, MINT, SILVER };
    int r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
    int best = 0, bd = 1 << 30;
    for (unsigned k = 0; k < sizeof(roles); k++) {
        if (!colour_ui() && roles[k] > YELLOW) continue;
        u32 t = theme_rgb[theme][roles[k]];
        int dr = r - (int)((t >> 16) & 255), dg = g - (int)((t >> 8) & 255), db = b - (int)(t & 255);
        int d = dr * dr * 3 + dg * dg * 4 + db * db * 2;
        if (d < bd) { bd = d; best = roles[k]; }
    }
    return (u8)best;
}

static u8 photo_px(u32 c, int x, int y)
{
    int r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
    int t = bayer4[y & 3][x & 3];
    if (!colour_ui()) {
        int l = (r * 3 + g * 6 + b) / 10;
        return (l >> 4) > t ? WHITE : BLACK;
    }
    int q[3] = { r, g, b };
    for (int i = 0; i < 3; i++) {
        q[i] = (q[i] * 5 + t * 16) / 255;
        if (q[i] > 5) q[i] = 5;
    }
    return (u8)(CUBE0 + q[0] * 36 + q[1] * 6 + q[2]);
}

// Load a picture from <card>/Pictures into wall_buf as screen colours.
// Small pictures are shown as they are; bigger ones are shrunk to fill the
// desktop, and whatever sticks out is cut off.
static int wall_load(const char *name)
{
    char p[128];
    find_card_root();
    snprintf(p, sizeof(p), "%sPictures/%s", card_root, name);
    Bmp bm;
    if (!bmp_open(&bm, p)) return 0;
    const int DW = W, DH = H - MENU_H;
    int sw, sh;
    u32 step;                                   // source pixels per screen pixel, 16.16
    if (bm.w <= DW && bm.h <= DH) {
        sw = bm.w; sh = bm.h; step = 1 << 16;
    } else {
        u32 sx = ((u32)bm.w << 16) / DW, sy = ((u32)bm.h << 16) / DH;
        step = sx < sy ? sx : sy;
        if (step < (1 << 16)) step = 1 << 16;
        sw = (int)(((u32)bm.w << 16) / step); if (sw > DW) sw = DW;
        sh = (int)(((u32)bm.h << 16) / step); if (sh > DH) sh = DH;
    }
    int ox = (int)((((u32)bm.w << 16) - (u32)sw * step) >> 17);
    int oy = (int)((((u32)bm.h << 16) - (u32)sh * step) >> 17);
    int few = bm.bpp <= 8 && bm.ncol <= 16;
    u8 map[16];
    if (few) for (int i = 0; i < bm.ncol; i++) map[i] = nearest_role(bm.pal[i]);
    u8 *buf = malloc(sw * sh);
    int ok = buf != NULL;
    for (int y = 0; y < sh && ok; y++) {
        int fy = oy + (int)(((u32)y * step) >> 16);
        if (fy >= bm.h) fy = bm.h - 1;
        if (!bmp_seek_row(&bm, fy)) { ok = 0; break; }
        for (int x = 0; x < sw; x++) {
            int fx = ox + (int)(((u32)x * step) >> 16);
            if (fx >= bm.w) fx = bm.w - 1;
            u8 v;
            if (few) {
                int ix = bm.bpp == 8 ? bm.line[fx] : bm.bpp == 4 ? (bm.line[fx >> 1] >> ((fx & 1) ? 0 : 4)) & 15
                       : (bm.line[fx >> 3] >> (7 - (fx & 7))) & 1;
                v = ix < bm.ncol ? map[ix] : WHITE;
            } else {
                v = photo_px(bmp_rgb(&bm, fx), x, y);
            }
            buf[y * sw + x] = v;
        }
    }
    bmp_close(&bm);
    if (!ok) { free(buf); return 0; }
    free(wall_buf);
    wall_buf = buf;
    wall_w = sw;
    wall_h = sh;
    wall_invalidate();
    return 1;
}

static int name_is_bmp(const char *n)
{
    size_t l = strlen(n);
    return l > 4 && n[0] != '.' && !strcasecmp(n + l - 4, ".bmp");
}

// Step to the next wallpaper: the built-in ones, then each picture by name.
static void wall_next(void)
{
    if (wall < WP_BUILTIN - 1) { wall++; wall_invalidate(); return; }
    const char *after = (wall == WP_PICTURE) ? wall_pic : "";
    for (int tries = 0; tries < 64; tries++) {
        char best[48] = "";
        if (sd_ok) {
            char d[96];
            find_card_root();
            snprintf(d, sizeof(d), "%sPictures", card_root);
            DIR *dir = opendir(d);
            if (dir) {
                struct dirent *e;
                while ((e = readdir(dir))) {
                    if (!name_is_bmp(e->d_name) || strlen(e->d_name) >= sizeof(best)) continue;
                    if (strcasecmp(e->d_name, after) <= 0) continue;
                    if (!best[0] || strcasecmp(e->d_name, best) < 0) strcpy(best, e->d_name);
                }
                closedir(dir);
            }
        }
        if (!best[0]) { wall = 0; wall_pic[0] = 0; wall_invalidate(); return; }
        if (wall_load(best)) {
            wall = WP_PICTURE;
            snprintf(wall_pic, sizeof(wall_pic), "%s", best);
            wall_invalidate();
            return;
        }
        static char skip[48];
        snprintf(skip, sizeof(skip), "%s", best);
        after = skip;                  // can't show this one: try the next
    }
    wall = 0;
    wall_invalidate();
}

static const char *wall_name(void)
{
    return wall == WP_PICTURE ? wall_pic : wp_names[wall];
}

// A light fill: the theme's tint, or sparse dots in OWL MONO.
static inline u8 light_px(int x, int y)
{
    if (colour_ui()) return DESK2;
    return ((x & 1) && (y & 1)) ? BLACK : WHITE;
}
static inline u8 dots_px(int x, int y) { return ((x & 1) && (y & 1)) ? DESK : WHITE; }

static void draw_pp_face(int x, int y, int face, int sc);

static void build_wallpaper(void)
{
    static s8 wave[W];
    static int wave_ok = 0;
    if (!wave_ok) {
        // a cheap sine: a parabola per half-period, 64 pixels long
        for (int x = 0; x < W; x++) {
            int t = x & 63, s = t < 32 ? 1 : -1, u = t & 31;
            wave[x] = (s8)(s * (u * (32 - u)) / 32);   // 0..8
        }
        wave_ok = 1;
    }
    u8 *save = dst;
    dst = wall_cache;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            u8 c;
            switch (wall) {
            case 1:   // GRID
                c = ((x & 7) == 0 || (y & 7) == 0) ? light_px(x, y) : WHITE;
                if ((x & 31) == 0 && (y & 31) == 0) c = DESK;
                break;
            case 2: { // HILLS
                int back = 116 + wave[(x / 2 + 20) & (W - 1)] * 2;
                int front = 148 + wave[(x + 40) & (W - 1)];
                if (y >= front) c = colour_ui() ? DESK : (((x + y) & 1) ? BLACK : WHITE);
                else if (y >= back) c = light_px(x, y);
                else c = ((x & 3) == 0 && (y & 3) == 0) ? light_px(x, y) == WHITE ? BLACK : DESK2 : WHITE;
                if (!colour_ui() && y < back) c = ((x & 3) == 0 && (y & 3) == 0) ? BLACK : WHITE;
                break;
            }
            case 3: { // WAVES
                int band = ((y + wave[x] + 96) / 12) % 3;
                c = band == 0 ? WHITE : band == 1 ? light_px(x, y)
                  : colour_ui() ? DESK : (((x + y) & 1) ? BLACK : WHITE);
                break;
            }
            default:  // DOTS, POPPOL and around a picture
                c = dots_px(x, y);
                break;
            }
            wall_cache[y * W + x] = c;
        }
    if (wall == 2) {           // the sun
        int sx = 128, sy = 52, r = 14;
        for (int j = -r - 1; j <= r + 1; j++)
            for (int i = -r - 1; i <= r + 1; i++) {
                int d = i * i + j * j;
                if (d <= r * r) px(sx + i, sy + j, colour_ui() ? GOLD : WHITE);
                else if (d <= (r + 1) * (r + 1)) px(sx + i, sy + j, BLACK);
            }
    } else if (wall == 4) {
        draw_pp_face(W / 2 - 36, H - 84, 0, 3);
    } else if (wall == WP_PICTURE && wall_buf) {
        int ox = (W - wall_w) / 2, oy = MENU_H + (H - MENU_H - wall_h) / 2;
        for (int y = 0; y < wall_h; y++)
            for (int x = 0; x < wall_w; x++)
                px(ox + x, oy + y, wall_buf[y * wall_w + x]);
        if (wall_w < W || wall_h < H - MENU_H) frame_rect(ox - 1, oy - 1, wall_w + 2, wall_h + 2, BLACK);
    }
    dst = save;
    wall_cache_ok = 1;
}

static void draw_wallpaper(void)
{
    if (!wall_cache) wall_cache = malloc(W * H);
    if (!wall_cache) {            // no memory: the plain dots
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) back_top[y * W + x] = dots_px(x, y);
        return;
    }
    if (!wall_cache_ok) build_wallpaper();
    memcpy(back_top, wall_cache, W * H);
}

// ---------------------------------------------------------------- camera
// CAMERA takes over both screens: the top one becomes a 16-bit picture of
// what the camera sees, the bottom one holds the buttons. Photos are saved
// as 640 x 480 24-bit BMPs in <card>/Pictures (PHOTO001.BMP...), which any
// computer opens and the wallpaper picker can use. ALBUM shows every BMP in
// Pictures, drawings too. DSi mode only.
#define CAM_NDMA 1
static int cam_on = 0, cam_pending = 0;
static int cam_view = 0;               // 0 camera, 1 album
static int cam_dev = CAMERA_OUTER;
static int cam_ready = 0;              // cameraInit() worked
static u16 *cam_fb = NULL;             // the top screen while CAMERA is up
static char cam_msg[40] = "";
static int cam_msg_until = 0;
#define ALB_MAX 128
static char (*alb_names)[40] = NULL;
static int alb_n = 0, alb_i = 0;
static char alb_dir[PATH_LEN] = "";           // "" = <card>/Pictures
static char alb_want[40] = "";                // show this one first

static void album_in_pictures(void) { alb_dir[0] = 0; }

static void alb_dir_path(char *out, size_t n)
{
    if (alb_dir[0]) { snprintf(out, n, "%s", alb_dir); return; }
    find_card_root();
    snprintf(out, n, "%sPictures", card_root);
}

static void cam_say(const char *m)
{
    snprintf(cam_msg, sizeof(cam_msg), "%s", m);
    cam_msg_until = frame + 240;
}

static int clamp255(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }

// Wait for the camera's DMA, but never for ever: if no picture arrives in
// half a second the DMA is stopped by hand. (C20 waited for ever here, and
// after a photo the camera sometimes sent nothing more: that was the freeze.)
static void cam_wait(void)
{
    for (int i = 0; i < 30 && ndmaBusy(CAM_NDMA); i++) swiWaitForVBlank();
    if (ndmaBusy(CAM_NDMA)) REG_NDMA_CR(CAM_NDMA) = 0;
    cameraStopTransfer();
}

// Cut the cameras' power and start them again from scratch, the same way
// opening CAMERA does. Used after every photo and whenever the live view
// stops coming.
static void cam_restart(void)
{
    if (ndmaBusy(CAM_NDMA)) REG_NDMA_CR(CAM_NDMA) = 0;
    REG_CAM_CNT &= ~0x8F00;
    REG_CAM_CNT |= CAM_CNT_TRANSFER_FLUSH;
    REG_SCFG_CLK &= ~SCFG_CLK_CAMERA_EXT;
    swiDelay(30);
    REG_CAM_MCNT = 0;
    REG_SCFG_CLK &= ~SCFG_CLK_CAMERA_IF;
    swiDelay(30);
    cam_ready = cameraInit() && cameraSelect((CameraDevice)cam_dev);
    if (!cam_ready) cam_say("THE CAMERA STOPPED: PRESS B");
}

static int cam_xfer_frame = 0, cam_restarts = 0;

static void cam_preview(void)
{
    if (!cam_ready || cam_view != 0) return;
    if (!ndmaBusy(CAM_NDMA) || !cameraTransferActive()) {
        if (cameraStartTransfer(cam_fb, MCUREG_APT_SEQ_CMD_PREVIEW, CAM_NDMA)) {
            cam_xfer_frame = frame;
            cam_restarts = 0;
        }
    } else if (frame - cam_xfer_frame > 45) {         // the live view stopped
        if (++cam_restarts > 3) { cam_wait(); cam_ready = 0; cam_say("THE CAMERA STOPPED: PRESS B"); return; }
        cam_restart();
        cam_xfer_frame = frame;
    }
}

static void alb_scan(void)
{
    alb_n = 0;
    if (!alb_names) alb_names = malloc(ALB_MAX * sizeof(*alb_names));
    if (!alb_names || !sd_ok) return;
    char d[PATH_LEN];
    alb_dir_path(d, sizeof(d));
    DIR *dir = opendir(d);
    if (!dir) return;
    struct dirent *e;
    while ((e = readdir(dir)) && alb_n < ALB_MAX) {
        if (!name_is_bmp(e->d_name) || strlen(e->d_name) >= sizeof(alb_names[0])) continue;
        // keep them sorted by name as they come in
        int i = alb_n++;
        while (i > 0 && strcasecmp(alb_names[i - 1], e->d_name) > 0) {
            memcpy(alb_names[i], alb_names[i - 1], sizeof(alb_names[0]));
            i--;
        }
        snprintf(alb_names[i], sizeof(alb_names[0]), "%s", e->d_name);
    }
    closedir(dir);
    if (alb_want[0]) {
        for (int i = 0; i < alb_n; i++)
            if (!strcasecmp(alb_names[i], alb_want)) alb_i = i;
        alb_want[0] = 0;
    }
}

// Show picture alb_i on the top screen, shrunk to fit.
static void alb_show(void)
{
    for (int i = 0; i < W * H; i++) cam_fb[i] = BIT(15);          // black
    if (alb_n <= 0) return;
    char d[PATH_LEN], p[PATH_LEN + 48];
    alb_dir_path(d, sizeof(d));
    snprintf(p, sizeof(p), "%s/%s", d, alb_names[alb_i]);
    Bmp bm;
    if (!bmp_open(&bm, p)) { cam_say("CAN'T SHOW THIS ONE"); return; }
    u32 sx = ((u32)bm.w << 16) / W, sy = ((u32)bm.h << 16) / H;
    u32 step = sx > sy ? sx : sy;
    if (step < (1 << 16)) step = 1 << 16;                         // never enlarge
    int sw = (int)(((u32)bm.w << 16) / step), sh = (int)(((u32)bm.h << 16) / step);
    if (sw > W) sw = W;
    if (sh > H) sh = H;
    int ox = (W - sw) / 2, oy = (H - sh) / 2;
    for (int y = 0; y < sh; y++) {
        if (!bmp_seek_row(&bm, (int)(((u32)y * step) >> 16))) break;
        for (int x = 0; x < sw; x++) {
            u32 c = bmp_rgb(&bm, (int)(((u32)x * step) >> 16));
            cam_fb[(oy + y) * W + ox + x] =
                RGB15(((c >> 16) & 255) >> 3, ((c >> 8) & 255) >> 3, (c & 255) >> 3) | BIT(15);
        }
    }
    bmp_close(&bm);
}

static void cam_apply_mirror(int showing_photo);
static void cam_set_view(int v)
{
    if (cam_ready) cam_wait();
    cam_view = v;
    cam_count = 0;
    cam_apply_mirror(0);
    if (v == 1) {
        alb_scan();
        if (alb_i >= alb_n) alb_i = alb_n - 1;
        if (alb_i < 0) alb_i = 0;
        alb_show();
        if (!alb_n) cam_say("NO PICTURES YET");
    } else if (!cam_ready) {
        for (int i = 0; i < W * H; i++) cam_fb[i] = BIT(15);
    }
}

static void cam_enter(void)
{
    if (!isDSiMode()) { set_status("CAMERA: DSI MODE ONLY"); sound_beep(); return; }
    swiWaitForVBlank();
    int bg = bgInit(3, BgType_Bmp16, BgSize_B16_256x256, 0, 0);
    cam_fb = (u16 *)bgGetGfxPtr(bg);
    for (int i = 0; i < W * H; i++) cam_fb[i] = BIT(15);
    cam_on = 1;
    cam_msg[0] = 0;
    cam_ready = cameraInit() && cameraSelect((CameraDevice)cam_dev);
    if (!cam_ready) cam_say("THE CAMERA DIDN'T START");
    cam_count = 0;
    cam_set_view(cam_view);
}

static void cam_leave(void)
{
    if (cam_ready) { cam_wait(); cameraDeinit(); }
    else if (REG_CAM_MCNT) { REG_CAM_MCNT = 0; REG_SCFG_CLK &= ~(SCFG_CLK_CAMERA_IF | SCFG_CLK_CAMERA_EXT); }
    cam_ready = 0;
    cam_on = 0;
    cam_count = 0;
    swiWaitForVBlank();
    bgInit(3, BgType_Bmp8, BgSize_B8_256x256, 0, 0);
    REG_BG3PA = 256;
    REG_BG3X = 0;
}

static void cam_switch(void)
{
    if (!cam_ready) return;
    cam_wait();
    cam_dev = cam_dev == CAMERA_INNER ? CAMERA_OUTER : CAMERA_INNER;
    if (!cameraSelect((CameraDevice)cam_dev)) cam_say("COULDN'T SWITCH");
    cam_apply_mirror(0);
}


// Take a 640 x 480 photo and save it. The top screen shows it while saving.
static void cam_snap(void)
{
    if (!cam_ready) return;
    if (!sd_ok) { cam_say("NO SD CARD"); return; }
    char dir[64], path[96];
    find_card_root();
    snprintf(dir, sizeof(dir), "%sPictures", card_root);
    mkdir(dir, 0777);
    int n;
    for (n = 1; n < 1000; n++) {
        snprintf(path, sizeof(path), "%s/PHOTO%03d.BMP", dir, n);
        if (!file_exists(path)) break;
    }
    if (n >= 1000) { cam_say("999 PHOTOS: TIDY PICTURES"); sound_beep(); return; }
    u16 *yuv = malloc(640 * 480 * 2);
    if (!yuv) { cam_say("NOT ENOUGH MEMORY"); return; }
    cam_wait();
    cam_apply_mirror(1);                         // the photo is shown the right way round
    DC_InvalidateRange(yuv, 640 * 480 * 2);      // no stale cache lines over the photo
    if (!cameraStartTransfer(yuv, MCUREG_APT_SEQ_CMD_CAPTURE, CAM_NDMA)) {
        free(yuv);
        cam_restart();
        cam_apply_mirror(0);
        cam_say("NO PHOTO: TRY AGAIN");
        return;
    }
    for (int i = 0; i < 120 && ndmaBusy(CAM_NDMA); i++) swiWaitForVBlank();
    if (ndmaBusy(CAM_NDMA)) {                    // the photo never came
        REG_NDMA_CR(CAM_NDMA) = 0;
        free(yuv);
        cam_restart();
        cam_apply_mirror(0);
        cam_say("NO PHOTO: TRY AGAIN");
        return;
    }
    cameraStopTransfer();
    DC_InvalidateRange(yuv, 640 * 480 * 2);
    sound_tick();

    FILE *f = fopen(path, "wb");
    if (!f) {
        free(yuv);
        cam_say("SAVE FAILED");
        sound_beep();
        cam_restart();                               // back to the live view
        cam_xfer_frame = frame;
        cam_apply_mirror(0);
        return;
    }
    u32 row = 640 * 3, data = row * 480;
    fputc('B', f); fputc('M', f);
    put32(f, 54 + data); put32(f, 0); put32(f, 54);
    put32(f, 40); put32(f, 640); put32(f, 480);
    put16(f, 1); put16(f, 24); put32(f, 0); put32(f, data);
    put32(f, 2835); put32(f, 2835); put32(f, 0); put32(f, 0);
    u8 *line = malloc(row);
    int ok = line != NULL;
    for (int y = 479; y >= 0 && ok; y--) {          // BMP rows go bottom to top
        const u8 *v = (const u8 *)(yuv + y * 640);
        for (int x = 0; x < 640; x += 2, v += 4) {
            int Y1 = v[0], Cb = v[1] - 128, Y2 = v[2], Cr = v[3] - 128;
            int dr = Cr + (Cr >> 2) + (Cr >> 3) + (Cr >> 5);
            int dg = -((Cb >> 2) + (Cb >> 4) + (Cb >> 5)) - ((Cr >> 1) + (Cr >> 3) + (Cr >> 4) + (Cr >> 5));
            int db = Cb + (Cb >> 1) + (Cb >> 2) + (Cb >> 6);
            u8 *o = line + x * 3;
            o[0] = (u8)clamp255(Y1 + db); o[1] = (u8)clamp255(Y1 + dg); o[2] = (u8)clamp255(Y1 + dr);
            o[3] = (u8)clamp255(Y2 + db); o[4] = (u8)clamp255(Y2 + dg); o[5] = (u8)clamp255(Y2 + dr);
        }
        if (fwrite(line, 1, row, f) != row) ok = 0;
        // the top screen shows the photo at 256 x 192 (every 2.5th pixel)
        if ((y * 2) % 5 < 2) {
            int sy = y * 2 / 5;
            if (sy < H)
                for (int sx = 0; sx < W; sx++) {
                    const u8 *q = line + (sx * 5 / 2) * 3;
                    cam_fb[sy * W + sx] = RGB15(q[2] >> 3, q[1] >> 3, q[0] >> 3) | BIT(15);
                }
        }
    }
    free(line);
    free(yuv);
    if (fclose(f) != 0) ok = 0;
    if (!ok) { unlink(path); sound_beep(); }         // no broken photo left in Album
    char m[40];
    snprintf(m, sizeof(m), ok ? "SAVED PHOTO%03d.BMP" : "SAVE FAILED", n);
    cam_say(m);
    for (int i = 0; i < 40; i++) swiWaitForVBlank();   // let the photo be seen
    cam_restart();                                   // back to the live view, from scratch
    cam_xfer_frame = frame;
    cam_apply_mirror(0);
}

// ---- the bottom screen while CAMERA is up
#define CAM_TABS 3
#define CB_Y  40                  // big button row
#define CB_H  44

// The inside camera is shown flipped, like a mirror (the saved photo isn't).
static void cam_apply_mirror(int showing_photo)
{
    int m = cam_on && cam_view == 0 && cam_mirror && cam_dev == CAMERA_INNER && !showing_photo;
    REG_BG3PA = m ? -256 : 256;
    REG_BG3X = m ? (W - 1) << 8 : 0;
}

static int cam_nbuttons(void) { return cam_view == 0 ? 5 : 3; }

static const char *cam_label(int i)
{
    static char snap[8];
    if (cam_view == 0) {
        switch (i) {
            case 0:
                if (cam_count > 0) { snprintf(snap, sizeof(snap), "%d", (cam_count + 59) / 60); return snap; }
                return "SNAP";
            case 1: return "SWITCH";
            case 2: return cam_mirror ? "MIRROR: ON" : "MIRROR: OFF";
            case 3: return cam_timer == 0 ? "TIMER: OFF" : cam_timer == 3 ? "TIMER: 3S" : "TIMER: 10S";
            default: return "ALBUM";
        }
    }
    static const char *l[3] = { "< PREV", "NEXT >", "WALLPAPER" };
    return l[i];
}

static void cam_button_rect(int i, int *bx, int *by, int *bw, int *bh)
{
    if (cam_view == 0) {
        if (i == 0) { *bx = 8; *by = CB_Y; *bw = 150; *bh = 100; return; }
        *bx = 166; *bw = 82; *bh = 22; *by = CB_Y + (i - 1) * 26;
        return;
    }
    static const int xs[3] = { 8, 132, 8 }, ws[3] = { 116, 116, 240 };
    *bx = xs[i];
    *bw = ws[i];
    *by = i == 2 ? CB_Y + CB_H + 6 : CB_Y;
    *bh = i == 2 ? 24 : CB_H;
}

static void big_button(int x, int y, int w, int h, const char *label, int sc);

static void render_cam_bottom(void)
{
    dst = back_bot;
    rect(0, 0, W, H, WHITE);
    static const char *const names[CAM_TABS] = { "CAMERA", "ALBUM", "DESKTOP" };
    rect(0, TAB_H - 1, W, 1, BLACK);
    for (int t = 0; t < CAM_TABS; t++) {
        int x0 = t * W / CAM_TABS, x1 = (t + 1) * W / CAM_TABS;
        int on = (t == cam_view);
        rect(x0, 0, x1 - x0, TAB_H - 1, on ? (colour_ui() ? HI : BLACK) : WHITE);
        if (t) rect(x0, 0, 1, TAB_H, BLACK);
        text((x0 + x1) / 2 - text_w(names[t]) / 2, 3, names[t], on ? WHITE : BLACK);
    }
    char buf[64];
    if (cam_view == 0) {
        snprintf(buf, sizeof(buf), "%s CAMERA", cam_dev == CAMERA_INNER ? "INSIDE" : "OUTSIDE");
        text(8, TAB_H + 10, cam_ready ? buf : "NO CAMERA", BLACK);
    } else {
        if (alb_n) snprintf(buf, sizeof(buf), "%s   %d OF %d", alb_names[alb_i], alb_i + 1, alb_n);
        else snprintf(buf, sizeof(buf), "NOTHING IN PICTURES YET");
        text(8, TAB_H + 10, buf, BLACK);
    }
    for (int i = 0; i < cam_nbuttons(); i++) {
        int bx, by, bw, bh;
        const char *l = cam_label(i);
        cam_button_rect(i, &bx, &by, &bw, &bh);
        if (cam_view == 0 && i == 0 && colour_ui()) {     // the shutter is the big coral one
            rect(bx, by, bw, bh, BLACK);
            rect(bx + 1, by + 1, bw - 2, bh - 2, CORAL);
            text_s(bx + (bw - text_w_s(l, 3)) / 2, by + (bh - 15) / 2, l, WHITE, 3);
        } else {
            big_button(bx, by, bw, bh, l, cam_view == 0 && i == 0 ? 3 : (cam_view == 0 ? 1 : 2));
        }
    }
    int hy = 150;
    if (cam_view == 0) {
        text(8, hy, "A, L OR R: SNAP   X: SWITCH CAMERA", BLACK);
        text(8, hy + 9, "Y: ALBUM     B: BACK TO THE DESKTOP", BLACK);
    } else {
        text(8, hy, "LEFT / RIGHT: OTHER PICTURES", BLACK);
        text(8, hy + 9, "Y: CAMERA     B: BACK TO THE DESKTOP", BLACK);
    }
    if (frame < cam_msg_until) {
        rect(0, 172, W, 20, colour_ui() ? GOLD : BLACK);
        text(W / 2 - text_w(cam_msg) / 2, 179, cam_msg, colour_ui() ? BLACK : WHITE);
    } else {
        text(8, 180, "PHOTOS GO IN PICTURES ON THE SD CARD.", BLACK);
    }
}

// SNAP: now, or after the self-timer (pressing again stops the countdown)
static void cam_shutter(void)
{
    if (cam_count > 0) { cam_count = 0; cam_say("TIMER STOPPED"); return; }
    if (cam_timer) { cam_count = cam_timer * 60; return; }
    cam_snap();
}

static void cam_action(int i)
{
    if (cam_view == 0) {
        if (i == 0) cam_shutter();
        else if (i == 1) cam_switch();
        else if (i == 2) { cam_mirror = !cam_mirror; cam_apply_mirror(0); }
        else if (i == 3) cam_timer = cam_timer == 0 ? 3 : cam_timer == 3 ? 10 : 0;
        else cam_set_view(1);
    } else if (alb_n) {
        if (i == 0) { alb_i = (alb_i + alb_n - 1) % alb_n; alb_show(); }
        else if (i == 1) { alb_i = (alb_i + 1) % alb_n; alb_show(); }
        else if (alb_dir[0]) {
            cam_say("ONLY PICTURES CAN BE WALLPAPER");
        } else {
            if (wall_load(alb_names[alb_i])) {
                wall = WP_PICTURE;
                snprintf(wall_pic, sizeof(wall_pic), "%s", alb_names[alb_i]);
                settings_save();
                cam_say("SET AS THE WALLPAPER");
            } else {
                cam_say("CAN'T USE THIS ONE");
            }
        }
    }
}

// One frame of CAMERA. Returns 1 when the bottom screen needs redrawing.
static int cam_frame(u32 down, int tx, int ty)
{
    int changed = 0;
    if (tx >= 0) {
        if (ty < TAB_H) {
            int t = tx * CAM_TABS / W;
            if (t == 2) { cam_leave(); return 1; }
            if (t != cam_view) cam_set_view(t);
        } else {
            for (int i = 0; i < cam_nbuttons(); i++) {
                int bx, by, bw, bh;
                cam_button_rect(i, &bx, &by, &bw, &bh);
                if (in_rect(tx, ty, bx, by, bw, bh)) { sound_tick(); cam_action(i); break; }
            }
        }
        changed = 1;
    }
    if (down & KEY_B) { cam_leave(); return 1; }
    if (down & KEY_Y) { cam_set_view(!cam_view); changed = 1; }
    if (cam_view == 0) {
        if (down & (KEY_A | KEY_L | KEY_R)) { cam_shutter(); changed = 1; }
        if (down & KEY_X) { cam_switch(); changed = 1; }
        if (cam_count > 0) {
            if (cam_count % 60 == 0) sound_tick();
            if (cam_count % 60 == 0 || cam_count == 1) changed = 1;
            if (--cam_count == 0) { cam_snap(); changed = 1; }
        }
        cam_preview();
    } else {
        if (down & KEY_LEFT) { cam_action(0); changed = 1; }
        if (down & KEY_RIGHT) { cam_action(1); changed = 1; }
        if (down & KEY_A) { cam_action(2); changed = 1; }
    }
    if (frame == cam_msg_until) changed = 1;
    return changed;
}

// ---------------------------------------------------------------- opening pictures
// A drawing (a BMP the size of Paint's canvas) opens in Paint; SAVE then
// writes back to the same file. Anything else opens in the camera's ALBUM.
static int paint_open(const char *path)
{
    Bmp bm;
    if (!bmp_open(&bm, path)) return 0;
    if (bm.w != PAINT_W || bm.h != PAINT_H || !paint_ensure()) { bmp_close(&bm); return 0; }
    static const u32 pc[7] = { 0xFFFFFF, 0x000000, 0xFF0000, 0x0031FF, 0x00A040, 0xFFD800, 0x8030C0 };
    static const u8 pi[7] = { WHITE, BLACK, RED, BLUE, PGREEN, PYELLOW, PPURPLE };
    for (int y = 0; y < PAINT_H; y++) {
        if (!bmp_seek_row(&bm, y)) break;
        for (int x = 0; x < PAINT_W; x++) {
            u32 c = bmp_rgb(&bm, x);
            int best = 0, bd = 1 << 30;
            for (int k = 0; k < 7; k++) {
                int dr = (int)((c >> 16) & 255) - (int)((pc[k] >> 16) & 255);
                int dg = (int)((c >> 8) & 255) - (int)((pc[k] >> 8) & 255);
                int db = (int)(c & 255) - (int)(pc[k] & 255);
                int d = dr * dr + dg * dg + db * db;
                if (d < bd) { bd = d; best = k; }
            }
            paint_buf[y * PAINT_W + x] = pi[best];
        }
    }
    bmp_close(&bm);
    paint_hist_n = 0;
    snprintf(paint_file, sizeof(paint_file), "%s", path);
    open_window("PAINT");
    char m[24];
    clip_copy(m, sizeof(m), file_name_of(path), 16);
    char mm[32];
    snprintf(mm, sizeof(mm), "OPENED %s", m);
    set_paint_msg(mm);
    return 1;
}

static void open_picture(const char *dir, const char *name)
{
    char p[PATH_LEN];
    size_t dl = strlen(dir);
    snprintf(p, sizeof(p), "%s%s%s", dir, (dl && dir[dl - 1] == '/') ? "" : "/", name);
    if (paint_open(p)) return;
    if (!isDSiMode()) { set_finder_msg("DRAWINGS ONLY IN DS MODE"); sound_beep(); return; }
    snprintf(alb_dir, sizeof(alb_dir), "%.*s", (int)(dl && dir[dl - 1] == '/' ? dl - 1 : dl), dir);
    snprintf(alb_want, sizeof(alb_want), "%s", name);
    cam_view = 1;
    cam_pending = 1;
}

// ---- Drives: double-click an .nds. A box says what it is; PLAY starts it
// the way Arcade would (nds-bootstrap for games, our launcher for apps).
static Game nds_game;
static u8 nds_game_kind;

static void nds_box_open(const char *name)
{
    char path[PATH_LEN];
    path_in_cwd(path, sizeof(path), name);
    u8 h[0x40];
    FILE *f = fopen(path, "rb");
    if (!f) { set_finder_msg("COULDN'T OPEN IT"); sound_beep(); return; }
    size_t n = fread(h, 1, sizeof(h), f);
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fclose(f);
    if (n < sizeof(h)) { set_finder_msg("NOT A DS PROGRAM"); sound_beep(); return; }

    memset(&nds_game, 0, sizeof(nds_game));
    size_t bl = strlen(name) - 4;                       // without ".nds"
    if (bl > sizeof(nds_game.name) - 1) bl = sizeof(nds_game.name) - 1;
    memcpy(nds_game.name, name, bl);
    clip_copy(nds_game.path, sizeof(nds_game.path), path, (int)sizeof(nds_game.path) - 1);
    nds_game_kind = arc_kind_of(path);
    nds_game.kind = nds_game_kind;

    char nm[48];
    clip_copy(nm, sizeof(nm), name, (DLG_W - 20) / 4);
    snprintf(dlg_info[0], sizeof(dlg_info[0]), "%s", nm);
    const char *kind = nds_game_kind == ARC_KIND_GAME ? "DS GAME" :
                       nds_game_kind == ARC_KIND_DSIWARE ? "DSIWARE" :
                       nds_game_kind == ARC_KIND_APP ? "HOMEBREW APP" : "UNKNOWN";
    snprintf(dlg_info[1], sizeof(dlg_info[1]), "KIND: %s", kind);
    unsigned unit = h[0x12];
    snprintf(dlg_info[2], sizeof(dlg_info[2]), "RUNS ON: %s",
             unit == 0x00 ? "DS AND DSI" : unit == 0x02 ? "DS AND DSI (DSI EXTRAS)" :
             unit == 0x03 ? "DSI ONLY" : "?");
    if (size >= 1024 * 1024)
        snprintf(dlg_info[3], sizeof(dlg_info[3]), "SIZE: %ld.%ld MB", size >> 20, ((size & 0xFFFFF) * 10) >> 20);
    else
        snprintf(dlg_info[3], sizeof(dlg_info[3]), "SIZE: %ld KB", (size + 1023) / 1024);
    snprintf(dlg_info[4], sizeof(dlg_info[4]), "PLAY STARTS IT LIKE ARCADE DOES.");
    for (int i = 0; i < 5; i++)
        for (char *c = dlg_info[i]; *c; c++) *c = (char)toupper((unsigned char)*c);
    dlg_kind = DLGK_NDS;
}

static void nds_box_play(void)
{
    dlg_kind = DLGK_NONE;
    const char *err = arc_play_game(&nds_game, nds_game_kind);
    if (err) { set_finder_msg(err); set_status(err); sound_beep(); return; }
    set_status("STARTING...");
}

// FILE > GET INFO on the row picked in Drives
static void get_info(void)
{
    if (fsel < 0 || fsel >= nents || !strcmp(ents[fsel].name, "..")) { set_finder_msg("PICK A FILE FIRST"); sound_beep(); return; }
    const Ent *e = &ents[fsel];
    char nm[48];
    clip_copy(nm, sizeof(nm), e->name, (DLG_W - 20) / 4);
    snprintf(dlg_info[0], sizeof(dlg_info[0]), "%s", nm);
    const char *kind = e->dir ? "FOLDER" : is_txt(e->name) ? "TEXT" : is_nds(e->name) ? "DS PROGRAM OR GAME"
                     : name_is_bmp(e->name) ? "PICTURE" : is_wav(e->name) ? "SOUND" : "FILE";
    snprintf(dlg_info[1], sizeof(dlg_info[1]), "KIND: %s", kind);
    if (e->dir) snprintf(dlg_info[2], sizeof(dlg_info[2]), "SIZE: -");
    else snprintf(dlg_info[2], sizeof(dlg_info[2]), "SIZE: %lu BYTES", (unsigned long)e->size);
    time_t tt = (time_t)e->mtime;
    struct tm *g = e->mtime ? gmtime(&tt) : NULL;
    if (g) snprintf(dlg_info[3], sizeof(dlg_info[3]), "CHANGED: %04d-%02d-%02d %02d:%02d", g->tm_year + 1900,
                    g->tm_mon + 1, g->tm_mday, g->tm_hour, g->tm_min);
    else snprintf(dlg_info[3], sizeof(dlg_info[3]), "CHANGED: ?");
    char where[48];
    int len = (int)strlen(cwd_str), fit = (DLG_W - 50) / 4;
    clip_copy(where, sizeof(where), len > fit ? cwd_str + len - fit : cwd_str, fit);
    snprintf(dlg_info[4], sizeof(dlg_info[4]), "IN: %s", where);
    for (int i = 0; i < 5; i++)
        for (char *c = dlg_info[i]; *c; c++) *c = (char)toupper((unsigned char)*c);
    dlg_kind = DLGK_INFO;
}

static void drives_sort_next(void)
{
    fsort = (fsort + 1) % 3;
    load_dir();
    static const char *const n[3] = { "SORTED BY NAME", "SORTED BY SIZE", "SORTED BY DATE" };
    set_finder_msg(n[fsort]);
}

// ---------------------------------------------------------------- screenshots
// SPECIAL > TAKE SCREENSHOT, or L and R together: both screens, one above the
// other, as a 256 x 384 BMP in Pictures (SHOT001.BMP...).
static int shot_pending = 0;

static void take_screenshot(void)
{
    if (!sd_ok) { set_status("NO SD CARD"); return; }
    char dir[64], path[96];
    find_card_root();
    snprintf(dir, sizeof(dir), "%sPictures", card_root);
    mkdir(dir, 0777);
    int n;
    for (n = 1; n < 1000; n++) {
        snprintf(path, sizeof(path), "%s/SHOT%03d.BMP", dir, n);
        if (!file_exists(path)) break;
    }
    if (n >= 1000) { set_status("999 SHOTS: TIDY PICTURES"); sound_beep(); return; }
    FILE *f = fopen(path, "wb");
    if (!f) { set_status("SCREENSHOT FAILED"); sound_beep(); return; }
    u32 row = W * 3, data = row * H * 2;
    fputc('B', f); fputc('M', f);
    put32(f, 54 + data); put32(f, 0); put32(f, 54);
    put32(f, 40); put32(f, W); put32(f, H * 2);
    put16(f, 1); put16(f, 24); put32(f, 0); put32(f, data);
    put32(f, 2835); put32(f, 2835); put32(f, 0); put32(f, 0);
    u8 line[W * 3];
    int bad = 0;
    for (int y = H * 2 - 1; y >= 0; y--) {          // bottom screen first: BMPs go bottom-up
        const u8 *src = y < H ? back_top + y * W : back_bot + (y - H) * W;
        const u16 *pal = y < H ? BG_PALETTE : BG_PALETTE_SUB;
        for (int x = 0; x < W; x++) {
            u16 c = pal[src[x]];
            line[x * 3 + 0] = (u8)(((c >> 10) & 31) << 3);
            line[x * 3 + 1] = (u8)(((c >> 5) & 31) << 3);
            line[x * 3 + 2] = (u8)((c & 31) << 3);
        }
        if (fwrite(line, 1, sizeof(line), f) != sizeof(line)) bad = 1;
    }
    int ok = !bad && fclose(f) == 0;
    if (bad) fclose(f);
    if (!ok) unlink(path);                          // no half-written shot left behind
    char m[32];
    snprintf(m, sizeof(m), ok ? "SAVED SHOT%03d.BMP" : "SCREENSHOT FAILED", n);
    set_status(m);
    if (ok) sound_tick(); else sound_beep();
}

// ---------------------------------------------------------------- Drives: cut, copy, paste
// EDIT > CUT or COPY remembers the selected file or folder; PASTE puts it in
// the folder Drives is showing. A cut moves it (a rename, so it is quick);
// a copy is done a piece every frame, so big files don't freeze anything.
static char clip_path[PATH_LEN] = "";
static int clip_cut = 0;

typedef struct { char from[PATH_LEN], to[PATH_LEN]; } CopyJob;
static CopyJob *cj = NULL;
static int cj_n = 0, cj_i = 0, cj_max = 0, cj_files = 0;
static FILE *cj_in = NULL, *cj_out = NULL;
static u8 *cj_buf = NULL;
static u32 cj_done = 0, cj_size = 0;

static int path_is_dir(const char *p)
{
    struct stat st;
    return stat(p, &st) == 0 && S_ISDIR(st.st_mode);
}

static void clip_take(int cut)
{
    if (fsel < 0 || fsel >= nents || !strcmp(ents[fsel].name, "..")) {
        set_finder_msg("PICK A FILE FIRST");
        sound_beep();
        return;
    }
    path_in_cwd(clip_path, sizeof(clip_path), ents[fsel].name);
    clip_cut = cut;
    char m[40], nm[24];
    clip_copy(nm, sizeof(nm), ents[fsel].name, 18);
    snprintf(m, sizeof(m), "%s %s", cut ? "CUT" : "COPIED", nm);
    set_finder_msg(m);
}

// A free name for <name> in <dir>: NAME.EXT, NAME COPY.EXT, NAME COPY 2.EXT...
static void free_name(char *out, size_t n, const char *dir, const char *name)
{
    const char *dot = strrchr(name, '.');
    int base = dot && dot != name ? (int)(dot - name) : (int)strlen(name);
    const char *ext = dot && dot != name ? dot : "";
    size_t dl = strlen(dir);
    const char *sep = (dl && dir[dl - 1] == '/') ? "" : "/";
    snprintf(out, n, "%s%s%s", dir, sep, name);
    for (int k = 1; k < 100 && file_exists(out); k++) {
        if (k == 1) snprintf(out, n, "%s%s%.*s COPY%s", dir, sep, base, name, ext);
        else snprintf(out, n, "%s%s%.*s COPY %d%s", dir, sep, base, name, k, ext);
    }
}

static int cj_add(const char *from, const char *to)
{
    if (cj_n >= cj_max) return 0;
    snprintf(cj[cj_n].from, PATH_LEN, "%s", from);
    snprintf(cj[cj_n].to, PATH_LEN, "%s", to);
    cj_n++;
    return 1;
}

// List everything under a folder; folders are made right away.
static int cj_walk(const char *from, const char *to, int depth)
{
    if (depth > 8 || mkdir(to, 0777) != 0) return 0;
    DIR *d = opendir(from);
    if (!d) return 0;
    struct dirent *e;
    int ok = 1;
    while (ok && (e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char f[PATH_LEN], t[PATH_LEN];
        snprintf(f, sizeof(f), "%s/%s", from, e->d_name);
        snprintf(t, sizeof(t), "%s/%s", to, e->d_name);
        if (e->d_type == DT_DIR) ok = cj_walk(f, t, depth + 1);
        else ok = cj_add(f, t);
        music_keepalive();
    }
    closedir(d);
    return ok;
}

static int copy_busy(void) { return cj_n > 0; }

static void clip_paste(void)
{
    if (!clip_path[0]) { set_finder_msg("CUT OR COPY SOMETHING FIRST"); sound_beep(); return; }
    if (copy_busy()) { set_finder_msg("STILL COPYING"); sound_beep(); return; }
    if (!file_exists(clip_path)) { clip_path[0] = 0; set_finder_msg("IT ISN'T THERE ANY MORE"); sound_beep(); return; }
    const char *name = file_name_of(clip_path);
    char to[PATH_LEN];
    size_t sl = strlen(clip_path) - strlen(name);      // the folder it came from, with its '/'
    int same_dir = strlen(cwd_str) + 1 >= sl && !strncmp(clip_path, cwd_str, sl - 1) &&
                   (cwd_str[sl - 1] == 0 || (cwd_str[sl - 1] == '/' && cwd_str[sl] == 0));
    if (clip_cut && same_dir) { set_finder_msg("IT'S ALREADY HERE"); return; }
    free_name(to, sizeof(to), cwd_str, name);
    int isdir = path_is_dir(clip_path);
    size_t cl = strlen(clip_path);
    if (isdir && !strncmp(to, clip_path, cl) && to[cl] == '/') {
        set_finder_msg("CAN'T PUT A FOLDER IN ITSELF");
        sound_beep();
        return;
    }
    if (clip_cut) {
        if (rename(clip_path, to) != 0) { set_finder_msg("COULDN'T MOVE IT"); sound_beep(); return; }
        du_set(DU_MOVE, clip_path, to);
        path_fix_after_move(clip_path, to);
        clip_path[0] = 0;
        load_dir();
        set_finder_msg("MOVED");
        sound_tick();
        return;
    }
    cj_max = isDSiMode() ? 512 : 64;
    if (!cj) cj = malloc(cj_max * sizeof(CopyJob));
    if (!cj_buf) cj_buf = malloc(32 * 1024);
    if (!cj || !cj_buf) { set_finder_msg("NOT ENOUGH MEMORY"); sound_beep(); return; }
    cj_n = cj_i = cj_files = 0;
    int ok = isdir ? cj_walk(clip_path, to, 0) : cj_add(clip_path, to);
    if (!ok && !cj_n) { set_finder_msg("COULDN'T COPY IT"); sound_beep(); return; }
    if (!ok) set_finder_msg("TOO MANY FILES: COPYING SOME");
    du_set(DU_COPY, to, NULL);
    if (isdir) load_dir();
}

// One step of a copy (32 KB). Returns 1 when Drives should redraw.
static int copy_tick(void)
{
    if (!cj_n) return 0;
    if (!cj_in) {
        if (cj_i >= cj_n) {
            cj_n = 0;
            load_dir();
            set_finder_msg(cj_files ? "COPIED" : "COPY FAILED");
            if (cj_files) sound_tick(); else sound_beep();
            return 1;
        }
        cj_in = fopen(cj[cj_i].from, "rb");
        cj_out = cj_in ? fopen(cj[cj_i].to, "wb") : NULL;
        if (!cj_in || !cj_out) {
            if (cj_in) fclose(cj_in);
            cj_in = NULL;
            cj_i++;
            return 0;
        }
        fseek(cj_in, 0, SEEK_END);
        cj_size = (u32)ftell(cj_in);
        fseek(cj_in, 0, SEEK_SET);
        cj_done = 0;
    }
    size_t got = fread(cj_buf, 1, 32 * 1024, cj_in);
    int bad = got && fwrite(cj_buf, 1, got, cj_out) != got;
    cj_done += (u32)got;
    if (got < 32 * 1024 || bad) {
        fclose(cj_in);
        if (fclose(cj_out) != 0) bad = 1;
        cj_in = cj_out = NULL;
        if (bad) unlink(cj[cj_i].to);        // only our own half-made copy
        else cj_files++;
        cj_i++;
    }
    if ((frame & 15) == 0) {
        char m[40];
        int pct = cj_size ? (int)((u64)cj_done * 100 / cj_size) : 100;
        if (cj_n > 1) snprintf(m, sizeof(m), "COPYING %d OF %d", cj_i + 1 > cj_n ? cj_n : cj_i + 1, cj_n);
        else snprintf(m, sizeof(m), "COPYING %d%%", pct);
        set_finder_msg(m);
        return 1;
    }
    return 0;
}

// After a rename or move, the open note and drawing follow it (and follow
// their folder, when it was a folder that moved).
static void path_follow(char *p, size_t n, const char *from, const char *to)
{
    size_t fl = strlen(from);
    if (!p[0] || strncmp(p, from, fl) || (p[fl] != 0 && p[fl] != '/')) return;
    char t[PATH_LEN];
    snprintf(t, sizeof(t), "%s%s", to, p + fl);
    snprintf(p, n, "%s", t);
}

static void path_fix_after_move(const char *from, const char *to)
{
    path_follow(note_path, sizeof(note_path), from, to);
    path_follow(paint_file, sizeof(paint_file), from, to);
}

// EDIT > UNDO in Drives: takes back the last trash, rename, move, copy or
// new folder. A copy is undone by moving the copy to the Trash, so nothing
// is ever deleted for good here.
static void drives_undo(void)
{
    if (copy_busy()) { set_finder_msg("STILL COPYING"); sound_beep(); return; }
    int ok = 0;
    switch (du_kind) {
        case DU_TRASH: {
            // put it back where it was (unless something new took the name)
            if (!file_exists(du_b) || file_exists(du_a)) break;
            if (rename(du_b, du_a) != 0) break;
            // drop its line from the Trash's index
            char td[64], idx[96];
            trash_dir_for(du_a, td, sizeof(td));
            snprintf(idx, sizeof(idx), "%s/.where.txt", td);
            FILE *f = fopen(idx, "rb");
            if (f) {
                fseek(f, 0, SEEK_END);
                long sz = ftell(f);
                fseek(f, 0, SEEK_SET);
                char *keep = malloc(sz + 1), line[PATH_LEN + 80];
                size_t kl = 0;
                const char *nm = file_name_of(du_b);
                while (keep && fgets(line, sizeof(line), f)) {
                    char *tab = strchr(line, '\t');
                    if (tab && (size_t)(tab - line) == strlen(nm) && !strncmp(line, nm, tab - line)) continue;
                    size_t l = strlen(line);
                    memcpy(keep + kl, line, l);
                    kl += l;
                }
                fclose(f);
                if (keep && (f = fopen(idx, "wb"))) { fwrite(keep, 1, kl, f); fclose(f); }
                free(keep);
            }
            ok = 1;
            break;
        }
        case DU_RENAME:
        case DU_MOVE:
            if (!file_exists(du_b) || (strcasecmp(du_a, du_b) && file_exists(du_a))) break;
            ok = rename(du_b, du_a) == 0;
            if (ok) path_fix_after_move(du_b, du_a);
            break;
        case DU_COPY:
            ok = file_exists(du_a) && trash_move(du_a);
            break;
        case DU_FOLDER:
            ok = rmdir(du_a) == 0;        // only if it's still empty
            break;
        default:
            set_finder_msg("NOTHING TO UNDO");
            return;
    }
    du_kind = DU_NONE;
    if (!ok) { set_finder_msg("COULDN'T UNDO THAT"); sound_beep(); return; }
    memo_scanned = 0;
    int keep = fscroll;
    load_dir();
    fscroll = keep;
    int w = find_win("DRIVES");
    if (w >= 0) finder_clamp_scroll(&wins[w]);
    if (find_win("TRASH") >= 0) trash_scan();
    set_finder_msg("UNDONE");
    sound_tick();
}

static void new_folder(void)
{
    char to[PATH_LEN];
    free_name(to, sizeof(to), cwd_str, "NEW FOLDER");
    if (mkdir(to, 0777) != 0) { set_finder_msg("COULDN'T MAKE IT"); sound_beep(); return; }
    du_set(DU_FOLDER, to, NULL);
    load_dir();
    for (int i = 0; i < nents; i++)
        if (!strcmp(ents[i].name, file_name_of(to))) fsel = i;
    set_finder_msg("FILE > RENAME TO NAME IT");
}

// The CAMERA window on the desktop, shown after leaving the camera.
static void draw_camera_body(const Window *wn)
{
    int x = wn->x, y = wn->y;
    text(x + 8, y + TITLE_H + 8, isDSiMode() ? "TAKE PHOTOS OR LOOK AT THEM." : "NEEDS DSI MODE.", BLACK);
    text(x + 8, y + TITLE_H + 17, "THEY ARE SAVED IN PICTURES.", BLACK);
    draw_button(x + 8, y + TITLE_H + 30, 56, "CAMERA");
    draw_button(x + 70, y + TITLE_H + 30, 56, "ALBUM");
}

static void click_camera(Window *wn, int cx, int cy)
{
    int x = wn->x, y = wn->y;
    if (in_rect(cx, cy, x + 8, y + TITLE_H + 30, 56, NB_H)) { cam_view = 0; cam_pending = 1; }
    else if (in_rect(cx, cy, x + 70, y + TITLE_H + 30, 56, NB_H)) { cam_view = 1; cam_pending = 1; alb_dir[0] = 0; }
}

static void render_top(int cx, int cy, int sel)
{
    dst = back_top;

    draw_wallpaper();

    rect(0, 0, W, MENU_H - 1, WHITE);
    rect(0, MENU_H - 1, W, 1, BLACK);
    draw_menu_titles();
    draw_pp_menu_icon();
    draw_menu_clock();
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
    draw_dialog();
    if (ring_kind != RING_NONE)
        draw_ring();

    draw_tip();
    draw_open_menu(cx, cy);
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
            fsel = idx;
            finder_open_sel();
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

// Open the selected row: folders open, files open in their app.
static void finder_open_sel(void)
{
    int idx = fsel;
    if (idx < 0 || idx >= nents) return;
    {
        {
            char name[NAME_MAX_LEN];
            strcpy(name, ents[idx].name);
            last_row = -1;
            if (ents[idx].dir)
                enter_dir(name);
            else if (is_txt(name))
                open_text_file(name);  // may change wins[], so return now
            else if (is_nds(name))
                nds_box_open(name);
            else if (name_is_bmp(name))
                open_picture(cwd_str, name);
            else if (is_wav(name)) {
                char path[PATH_LEN];
                path_in_cwd(path, sizeof(path), name);
                listen_play_path(path, name);
                open_window("LISTEN");
            }
            else {
                set_finder_msg("NOTHING OPENS THIS KIND");
                sound_beep();
            }
            return;
        }
    }
}

static void rename_note(void);
static int note_dragging = 0, note_drag_from = 0;
static int moved_since_click(int cx, int cy)
{
    static int px = -1, py = -1;
    int m = cx != px || cy != py;
    px = cx;
    py = cy;
    return m;
}

static int note_index_at_xy(const Window *wn, int cx, int cy)
{
    int r = note_scroll + (cy - notes_text_y(wn) + 1) / NOTE_ROW_H;
    int c = (cx - (wn->x + 6) + 2) / 4;
    if (c < 0) c = 0;
    if (r < 0) r = 0;
    return note_index_at(r, c, notes_cols(wn));
}

static void click_notes(Window *wn, int cx, int cy)
{
    if (in_rect(cx, cy, wn->x + 2, notes_text_y(wn) - 2, wn->w - 16,
                notes_rows(wn) * NOTE_ROW_H + 2)) {
        int i = note_index_at_xy(wn, cx, cy);
        note_set_cursor(i);
        note_follow = 0;
        note_dragging = 1;
        note_drag_from = i;
        note_edit_kind = 0;
        return;
    }
    int ty = wn->y + wn->h - NB_Y_FROM_BOTTOM;
    int ay = wn->y + TITLE_H + 2;
    int ah = notes_rows(wn) * NOTE_ROW_H;

    if (in_rect(cx, cy, wn->x + NB_SAVE_X, ty, NB_SAVE_W, NB_H))
        note_save();
    else if (in_rect(cx, cy, wn->x + NB_NEW_X, ty, NB_NEW_W, NB_H))
        note_new();
    else if (in_rect(cx, cy, wn->x + NB_REN_X, ty, NB_REN_W, NB_H))
        rename_note();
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
    if (click_ring(cx, cy)) return;
    if (dlg_kind != DLGK_NONE) { dialog_click(cx, cy); return; }
    if (confirm_open) {
        if (in_rect(cx, cy, DLG_DELETE_X, DLG_BTN_Y, DLG_BTN_W, NB_H)) {
            confirm_open = 0;
            do_delete();
        } else if (in_rect(cx, cy, DLG_CANCEL_X, DLG_BTN_Y, DLG_BTN_W, NB_H)) {
            confirm_open = 0;
        }
        return;
    }

    if (menu_click(cx, cy)) return;

    int wi = win_at(cx, cy);
    if (wi >= 0) {
        int was_front = (wi == nwins - 1);
        bring_to_front(wi);
        Window *wn = front_win();
        // a back window has no close box drawn, so a click there only raises it
        if (was_front && btn_lights && cy < wn->y + TITLE_H && cx >= wn->x + 4 && cx < wn->x + 32) {
            int b = (cx - (wn->x + 4)) / 9;
            if (b == 0) close_win(nwins - 1);
            else if (b == 1) send_to_back(nwins - 1);
            else {
                wn->x = (W - wn->w) / 2;
                wn->y = MENU_H + (H - MENU_H - wn->h) / 2;
                if (wn->y < MENU_H) wn->y = MENU_H;
            }
        } else if (was_front && !btn_lights && in_rect(cx, cy, wn->x + 5, wn->y + 1, 9, 9)) {
            close_win(nwins - 1);
        } else if (cy < wn->y + TITLE_H) {
            dragging = 1;
            drag_dx = cx - wn->x;
            drag_dy = cy - wn->y;
        } else if (is_notes(wn)) {
            click_notes(wn, cx, cy);
        } else if (is_finder(wn)) {
            click_finder(wn, cx, cy);
        } else if (is_arcade(wn)) {
            click_arcade(wn, cx, cy);
        } else if (is_listen(wn)) {
            click_listen(wn, cx, cy);
        } else if (is_time(wn)) {
            click_time(wn, cx, cy);
        } else if (is_web(wn)) {
            click_web(wn, cx, cy);
        } else if (is_camera(wn)) {
            click_camera(wn, cx, cy);
        } else if (strcmp(wn->title, "TRASH") == 0) {
            click_trash(wn, cx, cy);
        } else if (is_poppol(wn)) {
            click_poppol(wn, cx, cy);
        } else if (is_settings(wn)) {
            click_settings(wn, cx, cy);
        } else if (is_utilities(wn)) {
            click_utilities(wn, cx, cy);
        } else if (is_calc(wn)) {
            click_calculator(wn, cx, cy);
        } else if (is_paint(wn)) {
            click_paint(wn, cx, cy);
        } else if (is_memos(wn)) {
            click_memos(wn, cx, cy);
        } else if (is_xfer(wn)) {
            click_xfer(wn, cx, cy);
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

// ---------------------------------------------------------------- spaces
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
static int sp_msg_until = 0;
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

static void spaces_load(void)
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
static void spaces_note_app(const char *title)
{
    if (!sp_ready) return;
    int i = sp_find(0, title);
    if (i >= 0) sp_bump(i);
}

// arcade_play() calls this once a game is ready to start
static void spaces_note_game(const char *name, const char *path)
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
    for (int j = 0; j < ICON_H; j++)
        for (int i = 0; i < ICON_W; i++)
        {
            u8 c = icon_px(icon, i, j);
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

static void draw_pp_face(int x, int y, int face, int sc);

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

static void render_spaces_tab(void)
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
static int spaces_touch(int tx, int ty, int first)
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
static int spaces_release(void)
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

// ---------------------------------------------------------------- main
// ---------------------------------------------------------------- power
// Lid: closing it puts the DSi to sleep (libnds does that a third of a second
// later), unless music is playing or the countdown timer is running. Then
// the screens go dark and the desktop keeps going, like DSi Sound does with
// headphones in; once the music stops it sleeps. Wi-Fi is switched off
// before sleeping, because a sleeping DSi loses the connection anyway.
//
// Battery saver (Settings > Display, or PopPol "saver off" / "saver on"):
// after a while with no buttons or stylus the screens dim, and the first
// touch only wakes them. Wi-Fi goes off when nothing has used it for two
// minutes. Alarms only ring
// while the DSi is awake and open, as before.

static int lid_shut = 0, lid_awake = 0;   // lid_awake: shut, but kept running
static int idle_frames = 0, dimmed = 0, net_idle = 0;

static void screens_dark(int dark)
{
    if (dark) {
        powerOff(PM_BACKLIGHT_TOP | PM_BACKLIGHT_BOTTOM);
    } else {
        powerOn(PM_BACKLIGHT_TOP | PM_BACKLIGHT_BOTTOM);
        systemSetBacklightLevel((u32)set_bright);
    }
}

static int keep_running(void)
{
    return music_state() == MUSIC_PLAYING || tmr_state == 1 || ring_kind != RING_NONE || rec_on || xf_state == 2;
}

// Once a frame, right after scanKeys(). Returns 1 when this frame's input
// only woke the screens and should be ignored.
static int power_tick(u32 held, u32 down)
{
    int shut = (held & KEY_LID) != 0;
    if (shut && !lid_shut) {
        lid_shut = 1;
        if (keep_running()) {
            disableSleep();
            lid_awake = 1;
            screens_dark(1);
        } else {
            net_off();
        }
    } else if (shut && lid_awake && !keep_running()) {
        lid_awake = 0;                     // the music ended: sleep now
        net_off();
        enableSleep();
    } else if (!shut && lid_shut) {
        lid_shut = 0;
        if (lid_awake) {
            lid_awake = 0;
            enableSleep();
        }
        screens_dark(0);
        idle_frames = 0;
        dimmed = 0;
    }
    if (lid_shut) return 1;

    int woke = 0;
    if ((held & ~KEY_LID) || down) {
        if (dimmed) {
            systemSetBacklightLevel((u32)set_bright);
            dimmed = 0;
            woke = 1;
        }
        idle_frames = 0;
    } else if (++idle_frames == dim_secs * 60 && dim_secs && set_bright > 1 && ring_kind == RING_NONE) {
        systemSetBacklightLevel(1);
        dimmed = 1;
    }
    if (dimmed && ring_kind != RING_NONE) {       // an alarm lights them again
        systemSetBacklightLevel((u32)set_bright);
        dimmed = 0;
    }

    // Wi-Fi with nothing using it
    if (wifi_idle_off && net_state() != NET_OFF && find_win("WEB") < 0 && xf_state == 0 &&
        find_win("SETTINGS") < 0 && !net_fetch_busy() &&
        sync_state == 0) {
        if (++net_idle >= 2 * 60 * 60) {
            net_off();
            net_idle = 0;
        }
    } else {
        net_idle = 0;
    }
    return woke;
}

int main(int argc, char **argv)
{
    mem_init();

    // Our own path, so Arcade can tell nds-bootstrap where to come back to.
    if (argc > 0 && argv && argv[0] &&
        (strncmp(argv[0], "sd:/", 4) == 0 || strncmp(argv[0], "fat:/", 5) == 0))
        clip_copy(own_path, sizeof(own_path), argv[0], (int)sizeof(own_path) - 1);

    // top screen
    videoSetMode(MODE_5_2D);
    vramSetBankA(VRAM_A_MAIN_BG);
    int bg_top = bgInit(3, BgType_Bmp8, BgSize_B8_256x256, 0, 0);
    u8 *fb_top = (u8 *)bgGetGfxPtr(bg_top);

    // bottom screen
    videoSetModeSub(MODE_5_2D);
    vramSetBankC(VRAM_C_SUB_BG);
    int bg_bot = bgInitSub(3, BgType_Bmp8, BgSize_B8_256x256, 0, 0);
    u8 *fb_bot = (u8 *)bgGetGfxPtr(bg_bot);
    theme_apply();

    sd_ok = fatInitDefault();
    if (sd_ok && getcwd(root_path, sizeof(root_path) - 2)) {
        size_t rl = strlen(root_path);
        if (rl > 0 && root_path[rl - 1] != '/') {
            root_path[rl] = '/';
            root_path[rl + 1] = 0;
        }
    }
    build_keys();
    keysSetRepeat(20, 4);
    cursor_init();
    sound_init();
    settings_load();
    if (wall == WP_PICTURE && !(sd_ok && wall_pic[0] && wall_load(wall_pic))) wall = 0;
    theme_apply();
    {
        char wp[64];
        find_card_root();
        snprintf(wp, sizeof(wp), "%s_nds/dsi-desktop-wifi.txt", card_root);
        net_saved_load(sd_ok ? wp : NULL);
    }
    spaces_load();
    pp_setup();
    prof_add("boot.count", 1);
    if (prof_get("saver.off")) {             // C17 kept "saver off" in PopPol's profile
        dim_secs = 0;
        wifi_idle_off = 0;
        prof_set("saver.off", 0);
        settings_save();
    }
    {
        static char bday_tip[64];
        char nm[ME_LEN];
        if (profile_is_birthday() && me_name(nm, sizeof(nm))) {
            snprintf(bday_tip, sizeof(bday_tip), "Happy birthday, %s!", nm);
            tip_offer(bday_tip, 100);
        } else {
            tip_offer(tips_event("boot"), 100);   // after the startup chime
        }
    }
    irqSet(IRQ_VBLANK, vbl_handler);
    irqEnable(IRQ_VBLANK);
    if (startup_chime) sound_startup();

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
#ifdef PREVIEW_OPEN       // screenshots only: windows to open at boot, e.g. "ARCADE"
    {
        static const char *const pv[] = { PREVIEW_OPEN };
        for (unsigned i = 0; i < sizeof(pv) / sizeof(pv[0]); i++) open_window(pv[i]);
    }
#ifdef PREVIEW_TAB
    arc_tab = PREVIEW_TAB;
#endif
#ifdef PREVIEW_MODE
    mode = PREVIEW_MODE;
#endif
#endif
    int redraw_top = 1, redraw_bot = 1;
    int prev_cx = -1, prev_cy = -1, prev_pressed = -1;

    while (1) {
        frame++;
        scanKeys();
        u32 held = keysHeld();
        u32 down = keysDown();
        if (power_tick(held, down)) down = 0;     // that press only woke the screens
        int a_used = 0;      // A was used for something else this frame

        // Select: a tap switches KEYS / PAD (on release), holding it for
        // half a second calls PopPol.
        {
            static int sel_frames = 0;
            if (held & KEY_SELECT) {
                sel_frames++;
                if (sel_frames == 30) {
                    pp_open();
                    mode = MODE_POP;
                    sound_tick();
                    redraw_top = redraw_bot = 1;
                }
            } else {
                if (sel_frames > 0 && sel_frames < 30)
                    mode = (mode == MODE_KEYS) ? MODE_PAD : MODE_KEYS;
                sel_frames = 0;
            }
        }
        if ((down & KEY_START) && !cam_on)     // ask first: Rescue menu, Shut down or Cancel
            dlg_kind = (dlg_kind == DLGK_LEAVE) ? DLGK_NONE : DLGK_LEAVE;
        if (!cam_on && (held & KEY_L) && (held & KEY_R) && (down & (KEY_L | KEY_R))) {
            shot_pending = 1;                  // L + R: a screenshot
            down &= ~(KEY_L | KEY_R);
        }
        // Arcade, Drives' PLAY and the START menu ask for a hand-off here
        int want_launch = !cam_on && arcade_go;
        arcade_go = 0;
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


        // ---- alarms and the timer, whatever window is in front
        if (time_tick()) redraw_top = 1;
        if (ring_kind != RING_NONE) {
            if (down & KEY_A) { ring_stop(0); a_used = 1; }
            if ((frame & 7) == 0) redraw_top = 1;      // wobble the clock icon
        }
        {
            // the clock, timer and stopwatch tick on screen
            Window *tw = front_win();
            if (tw && is_time(tw) && (frame & 3) == 0) redraw_top = 1;
            // hold L on a - or + to keep stepping
            static int l_frames = 0;
            l_frames = (held & CLICK_KEYS) ? l_frames + 1 : 0;
            if (tw && is_time(tw) && l_frames > 24 && (l_frames & 3) == 0 &&
                win_at(cx, cy) == nwins - 1 && time_step_at(tw, cx, cy) >= 0) {
                time_step(time_step_at(tw, cx, cy));
                if (time_step_at(tw, cx, cy) < 100) time_dirty = 1;
                redraw_top = 1;
            }
            if (time_dirty && !(held & CLICK_KEYS)) { settings_save(); time_dirty = 0; }
        }

        // ---- PopPol's answer appears a few letters at a time
        if (pp_tick() && find_win("POPPOL") >= 0) redraw_top = 1;
        if (pb_busy) {
            int b = brain_tick();
            if (!pb_busy) brain_done(b);
            if (find_win("POPPOL") >= 0) redraw_top = 1;
        }
        if (tip_tick()) redraw_top = 1;

        // ---- Wi-Fi: pages loading in the background, and the internet clock
        if (web_tick() && find_win("WEB") >= 0) redraw_top = 1;
        clock_sync_tick();
        if (set_tab == SET_WIFI && find_win("SETTINGS") >= 0) net_poll();
        {
            Window *ww = front_win();
            int hv = (ww && is_web(ww) && win_at(cx, cy) == nwins - 1) ? web_link_at(ww, cx, cy) : 0;
            if (hv != web_hover) { web_hover = hv; redraw_top = 1; }
        }

        // ---- Drives copies a piece at a time
        if (copy_tick() && find_win("DRIVES") >= 0) redraw_top = 1;

        // ---- Listen keeps playing whatever window is in front
        if (listen_tick() && nwins && find_win("LISTEN") >= 0) redraw_top = 1;
        if (memo_tick()) redraw_top = 1;
        if (xfer_tick()) redraw_top = 1;

        // ---- CAMERA has both screens to itself
        if (cam_pending) {
            cam_pending = 0;
            cam_enter();
            redraw_top = redraw_bot = 1;
        }
        if (cam_on && ring_kind != RING_NONE) cam_leave();      // an alarm wins
        if (cam_on) {
            int tx = -1, ty = -1;
            if (down & KEY_TOUCH) {
                touchPosition t;
                touchRead(&t);
                tx = t.px;
                ty = t.py;
            }
            if (cam_frame(down, tx, ty)) redraw_bot = 1;
            if (cam_on) {
                if (redraw_bot) {
                    render_cam_bottom();
                    DC_FlushRange(back_bot, W * H);
                }
                cursor_place(cx, cy, 0);
                cothread_yield_irq(IRQ_VBLANK);
                oamUpdate(&oamMain);
                if (redraw_bot) dmaCopy(back_bot, fb_bot, W * H);
                redraw_top = redraw_bot = 0;
                continue;
            }
            down = 0;                         // that press closed the camera
            redraw_top = redraw_bot = 1;
        }

        // ---- stylus
        int pressed_key = -1;
        int pad_painting = 0;      // drawing on the bottom-screen Paint canvas
        if (held & KEY_TOUCH) {
            touchPosition t;
            touchRead(&t);

            if (down & KEY_TOUCH) {
                touch_started_in_tabs = (t.py < TAB_H);
                if (touch_started_in_tabs) {
                    mode = t.px * NTABS / W;
                    if (mode >= NTABS) mode = NTABS - 1;
                    if (mode == MODE_POP) pp_open();
                }
            }

            if (!touch_started_in_tabs) {
                if (paint_on_pad(mode)) {
                    paint_pad_touch(t.px, t.py, (down & KEY_TOUCH) != 0);
                    pad_painting = 1;
                } else if (mode == MODE_POP) {
                    if (down & KEY_TOUCH) mode = pop_tab_touch(t.px, t.py, mode);
                } else if (mode == MODE_SPACES) {
                    mode = spaces_touch(t.px, t.py, (down & KEY_TOUCH) != 0);
                    redraw_bot = 1;
                } else if (mode == MODE_PAD) {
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

        // ---- B cancels the delete dialog; otherwise Y / B scroll the front
        // window up / down. Y with nothing to scroll opens Spaces.
        Window *fw = front_win();
        u32 rpt = keysDownRepeat();      // hold Y or B to keep scrolling
        int sdir = (rpt & KEY_B) ? 1 : (rpt & KEY_Y) ? -1 : 0;
        if (dlg_kind == DLGK_UNLAUNCH) {
            // A and B held for 3/4 s: restart with them still down, so
            // Unlaunch opens its menu instead of starting the desktop again
            a_used = 1;                      // A is for holding here, not clicking
            if ((held & (KEY_A | KEY_B)) == (KEY_A | KEY_B)) unl_hold++;
            else unl_hold = 0;
            redraw_top = 1;
            if (unl_hold >= 45) {
                music_stop();
                net_off();
                systemReboot();
                unl_hold = 0;
            }
        } else if (dlg_kind != DLGK_NONE) {
            if (down & KEY_B) dlg_kind = DLGK_NONE;
        } else if (confirm_open) {
            if (down & KEY_B) confirm_open = 0;
        } else if (fw && is_poppol(fw) && pp_pending && (down & (KEY_A | KEY_B))) {
            pp_answer((down & KEY_A) != 0);
            a_used = 1;
        } else if (sdir && fw && is_poppol(fw) && pp_view == 1) {
            pp_chat_scroll -= sdir;                     // Y = newer, B = older
        } else if (sdir && fw && is_settings(fw) && set_tab == SET_WIFI) {
            wf_scroll += sdir;                          // clamped when drawn
        } else if (sdir && fw && is_arcade(fw)) {
            if (arc_view && !arc_info) { arc_sel += sdir; at_keep_visible(fw); }
            else { arc_scroll += sdir; arc_clamp_scroll(fw); }
        } else if (sdir && fw && is_web(fw)) {
            web_scroll += sdir * web_rows(fw) / 2; web_clamp_scroll(fw);
        } else if (sdir && fw && is_listen(fw)) {
            lis_scroll += sdir; lis_clamp_scroll(fw);
        } else if (sdir && fw && is_finder(fw)) {
            fscroll += sdir; finder_clamp_scroll(fw);
        } else if (sdir && fw && !strcmp(fw->title, "TRASH") && tr_n > TRW_ROWS) {
            tr_scroll += sdir;                          // clamped when drawn
        } else if (sdir && fw && is_notes(fw)) {
            note_follow = 0; note_scroll += sdir;
        } else if (sdir && !(down & KEY_Y)) {
            // a held Y over nothing to scroll does nothing more
        } else if (down & KEY_Y) {
            mode = (mode == MODE_SPACES) ? MODE_KEYS : MODE_SPACES;
            sound_tick();
        }

        // ---- click: L or A (A is skipped when it just stopped an alarm or
        // answered PopPol)
        u32 click_down = down & (a_used ? KEY_L : CLICK_KEYS);
        if (click_down)
            click(cx, cy, &sel);

        // ---- painting: hold L, or draw with the stylus in PAD mode
        int painting = 0;
        {
            Window *pw = front_win();
            if (pad_painting) {
                painting = 1;                  // the stroke is handled above
            } else if (pw && is_paint(pw) && !dragging && menu_open < 0 && !confirm_open && !dlg_kind &&
                win_at(cx, cy) == nwins - 1) {
                int pen = (held & CLICK_KEYS) != 0;
                paint_track(pw, cx, cy, pen);
                painting = pen;
            } else if (pw && is_paint(pw)) {
                paint_track(pw, cx, cy, 0);
            }
        }

        // ---- selecting text in the Notebook: hold L (or A) and move
        if (note_dragging) {
            Window *nw = front_win();
            if ((held & CLICK_KEYS) && nw && is_notes(nw)) {
                int i = note_index_at_xy(nw, cx, cy);
                note_cur = i;
                note_anchor = (i == note_drag_from) ? -1 : note_drag_from;
                if (moved_since_click(cx, cy)) redraw_top = 1;
            } else {
                note_dragging = 0;
            }
        }

        // ---- dragging a window
        if (dragging) {
            Window *wn = front_win();
            if ((held & CLICK_KEYS) && wn) {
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
            if (held & CLICK_KEYS) {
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
        if ((up & KEY_TOUCH) && mode == MODE_SPACES && !touch_started_in_tabs) {
            mode = spaces_release();
            redraw_top = 1;
        }
        if (mode == MODE_SPACES && frame == sp_msg_until) redraw_bot = 1;
        int moved = (cx != prev_cx || cy != prev_cy);
        if (down || up) redraw_top = redraw_bot = 1;
        if (moved && (dragging || fdrag_idx >= 0 || menu_open >= 0 || painting)) redraw_top = 1;
        if (pad_painting) redraw_top = redraw_bot = 1;
        if (moved && mode == MODE_PAD) redraw_bot = 1;
        if (pressed_key != prev_pressed) redraw_bot = 1;
        if (held_frames > 30) redraw_top = 1;          // DEL repeat edits the note
        if ((frame & 15) == 0 || launch_wait) redraw_top = 1;
        prev_cx = cx;
        prev_cy = cy;
        prev_pressed = pressed_key;

        if (shot_pending) redraw_top = redraw_bot = 1;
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
        if (shot_pending) {                    // the frame just drawn, without the menu
            shot_pending = 0;
            take_screenshot();
        }

        // like swiWaitForVBlank(), but lets Wi-Fi's threads run while we wait
        cothread_yield_irq(IRQ_VBLANK);
        oamUpdate(&oamMain);
        if (redraw_top) dmaCopy(back_top, fb_top, W * H);
        if (redraw_bot) dmaCopy(back_bot, fb_bot, W * H);
        redraw_top = redraw_bot = 0;
    }

    return 0;
}
