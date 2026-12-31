// SPDX-License-Identifier: MIT
//
// Drawing: pixels, boxes, the font, icons and theme colours.

#ifndef UI_H__
#define UI_H__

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

#define CUBE0  40  // photo colours (see theme_apply)
#define PGREEN 13  // Paint's extra colours, the same in every theme
#define PYELLOW 14
#define PPURPLE 15

enum { TH_CLASSIC, TH_RETRO, TH_CYBER, TH_MONO, TH_N };

#define WP_BUILTIN 5
#define WP_PICTURE WP_BUILTIN

typedef struct {
    const u16 *bits;
    const char *name;
    int x, y;
} Icon;

#define ICON_TRASH 1

#define NUM_ICONS 10

extern u8 back_top[49152];
extern u8 back_bot[49152];
extern u8 *dst;
extern int theme;
extern int btn_lights;
extern const char *const theme_names[4];
extern const u32 theme_rgb[4][13];
extern const char *const wp_names[5];
extern int wall;
extern char wall_pic[48];
extern u8 *wall_buf;
extern int wall_w;
extern int wall_h;
extern u8 *wall_cache;
extern int wall_cache_ok;
extern Icon icons[NUM_ICONS];

void rect(int x, int y, int w, int h, u8 c);
void wall_invalidate(void);
void theme_apply(void);
u8 key_fill(const char *label);
u8 key_ink(u8 fill);
void frame_rect(int x, int y, int w, int h, u8 c);
int in_rect(int x, int y, int rx, int ry, int rw, int rh);
int text_w_s(const char *s, int sc);
void char_s(int x, int y, char ch, u8 c, int sc);
void text_s(int x, int y, const char *s, u8 c, int sc);
int  text_w(const char *s);
void text(int x, int y, const char *s, u8 c);
void clip_copy(char *out, size_t outsz, const char *s, int max_chars);
u8 icon_px(const u16 *icon, int i, int j);
void blit_icon(const u16 *icon, int x, int y, int invert);
int icon_hit(int i, int x, int y);
void draw_icon_with_label(const Icon *ic, int selected);
void icons_tidy(void);
void icons_check(void);
int icon_moved(int i);
void icon_drop(int i, int x, int y);

static inline void px(int x, int y, u8 c)
{
    if ((unsigned)x < W && (unsigned)y < H)
        dst[y * W + x] = c;
}

static inline int colour_ui(void) { return theme != TH_MONO; }

#endif // UI_H__
