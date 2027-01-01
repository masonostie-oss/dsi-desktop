// SPDX-License-Identifier: MIT
//
// Wallpapers and BMP pictures.

#ifndef WALLPAPER_H__
#define WALLPAPER_H__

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

void bmp_close(Bmp *b);
int bmp_open(Bmp *b, const char *path);
int bmp_seek_row(Bmp *b, int y);
u32 bmp_rgb(const Bmp *b, int x);
u8 photo_px(u32 c, int x, int y);
int wall_load(const char *name);
int name_is_bmp(const char *n);
void wall_next(void);
const char *wall_name(void);
void draw_wallpaper(void);

#endif // WALLPAPER_H__
