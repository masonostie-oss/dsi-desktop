// SPDX-License-Identifier: MIT
//
// Wallpapers and BMP pictures.

#include "desktop.h"

static u32 le32(const u8 *b) { return b[0] | (b[1] << 8) | (b[2] << 16) | ((u32)b[3] << 24); }

void bmp_close(Bmp *b)
{
    if (b->f) fclose(b->f);
    free(b->line);
    b->f = NULL;
    b->line = NULL;
}

int bmp_open(Bmp *b, const char *path)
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
int bmp_seek_row(Bmp *b, int y)
{
    if (y == b->cur) return 1;
    int fr = b->flip ? b->h - 1 - y : y;
    if (fseek(b->f, b->off + (u32)fr * b->row, SEEK_SET) || fread(b->line, 1, b->row, b->f) != b->row)
        return 0;
    b->cur = y;
    return 1;
}

u32 bmp_rgb(const Bmp *b, int x)   // 0xRRGGBB of pixel x in the current row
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

u8 photo_px(u32 c, int x, int y)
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
int wall_load(const char *name)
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

int name_is_bmp(const char *n)
{
    size_t l = strlen(n);
    return l > 4 && n[0] != '.' && !strcasecmp(n + l - 4, ".bmp");
}

// Step to the next wallpaper: the built-in ones, then each picture by name.
void wall_next(void)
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

const char *wall_name(void)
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

void draw_wallpaper(void)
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
