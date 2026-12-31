// SPDX-License-Identifier: MIT
//
// Camera, the album, and screenshots.

#include "desktop.h"

static void cam_apply_mirror(int showing_photo);

static int cam_mirror = 1;        // show the inside camera like a mirror
static int cam_timer = 0;         // self-timer seconds: 0, 3 or 10
static int cam_count = 0;         // frames left on the self-timer

// CAMERA takes over both screens: the top one becomes a 16-bit picture of
// what the camera sees, the bottom one holds the buttons. Photos are saved
// as 640 x 480 24-bit BMPs in <card>/Pictures (PHOTO001.BMP...), which any
// computer opens and the wallpaper picker can use. ALBUM shows every BMP in
// Pictures, drawings too. DSi mode only.
#define CAM_NDMA 1
int cam_on = 0, cam_pending = 0;
int cam_view = 0;               // 0 camera, 1 album
static int cam_dev = CAMERA_OUTER;
static int cam_ready = 0;              // cameraInit() worked
static u16 *cam_fb = NULL;             // the top screen while CAMERA is up
static char cam_msg[40] = "";
static int cam_msg_until = 0;
#define ALB_MAX 128
static char (*alb_names)[40] = NULL;
static int alb_n = 0, alb_i = 0;
static int alb_sure = 0;               // TRASH was pressed once: until when a second press counts
static char alb_dir[PATH_LEN] = "";           // "" = <card>/Pictures
static char alb_want[40] = "";                // show this one first

void album_in_pictures(void) { alb_dir[0] = 0; }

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

void cam_enter(void)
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

void cam_leave(void)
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

// SAVING... has to be on the screen before the photo is written, because
// nothing else is drawn until it is.
static void cam_saving(void)
{
    cam_say("SAVING...");
    render_cam_bottom();
    DC_FlushRange(back_bot, W * H);
    swiWaitForVBlank();
    dmaCopy(back_bot, screen_bot, W * H);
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
    cam_saving();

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
    else sound_done();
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

static int cam_nbuttons(void) { return cam_view == 0 ? 5 : 4; }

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
    return i < 3 ? l[i] : frame < alb_sure ? "REALLY?" : "TRASH";
}

static void cam_button_rect(int i, int *bx, int *by, int *bw, int *bh)
{
    if (cam_view == 0) {
        if (i == 0) { *bx = 8; *by = CB_Y; *bw = 150; *bh = 100; return; }
        *bx = 166; *bw = 82; *bh = 22; *by = CB_Y + (i - 1) * 26;
        return;
    }
    static const int xs[4] = { 8, 132, 8, 132 };
    *bx = xs[i];
    *bw = 116;
    *by = i >= 2 ? CB_Y + CB_H + 6 : CB_Y;
    *bh = i >= 2 ? 24 : CB_H;
}

void render_cam_bottom(void)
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
        text(8, hy, "LEFT / RIGHT: OTHER PICTURES   X: TRASH", BLACK);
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

// Put the picture that shows in the Trash. The first press only asks.
static void alb_trash(void)
{
    if (frame >= alb_sure) {
        alb_sure = frame + 180;
        cam_say("PRESS IT AGAIN TO PUT THIS IN THE TRASH");
        return;
    }
    alb_sure = 0;
    char d[PATH_LEN], p[PATH_LEN + 48];
    alb_dir_path(d, sizeof(d));
    snprintf(p, sizeof(p), "%s/%s", d, alb_names[alb_i]);
    const char *busy = file_busy(p);
    if (busy || !trash_move(p)) { cam_say(busy ? busy : "COULDN'T MOVE IT"); sound_beep(); return; }
    sound_trash();
    if (find_win("DRIVES") >= 0) load_dir();
    if (find_win("TRASH") >= 0) trash_scan();
    alb_scan();
    if (alb_i >= alb_n) alb_i = alb_n - 1;
    if (alb_i < 0) alb_i = 0;
    alb_show();
    cam_say("IT'S IN THE TRASH: PUT BACK UNDOES IT");
}

static void cam_action(int i)
{
    if (cam_view == 1 && i != 3) alb_sure = 0;
    if (cam_view == 0) {
        if (i == 0) cam_shutter();
        else if (i == 1) cam_switch();
        else if (i == 2) { cam_mirror = !cam_mirror; cam_apply_mirror(0); }
        else if (i == 3) cam_timer = cam_timer == 0 ? 3 : cam_timer == 3 ? 10 : 0;
        else cam_set_view(1);
    } else if (alb_n) {
        if (i == 0) { alb_i = (alb_i + alb_n - 1) % alb_n; alb_show(); }
        else if (i == 1) { alb_i = (alb_i + 1) % alb_n; alb_show(); }
        else if (i == 3) alb_trash();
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
int cam_frame(u32 down, int tx, int ty)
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
        if (down & KEY_X) { cam_action(3); changed = 1; }
        if (frame == alb_sure) changed = 1;
    }
    if (frame == cam_msg_until) changed = 1;
    return changed;
}

// A drawing (a BMP the size of Paint's canvas) opens in Paint; SAVE then
// writes back to the same file. Anything else opens in the camera's ALBUM.
static int is_drawing(const char *path)
{
    Bmp bm;
    if (!bmp_open(&bm, path)) return 0;
    int yes = bm.w == PAINT_W && bm.h == PAINT_H;
    bmp_close(&bm);
    return yes;
}

static char paint_next[PATH_LEN];
static void paint_open_next(void)
{
    const char *path = paint_next;
    Bmp bm;
    if (!paint_ensure() || !bmp_open(&bm, path)) { set_finder_msg("COULDN'T OPEN IT"); sound_beep(); return; }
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
    paint_is_saved();
    open_window("PAINT");
    char m[24];
    clip_copy(m, sizeof(m), file_name_of(path), 16);
    char mm[32];
    snprintf(mm, sizeof(mm), "OPENED %s", m);
    set_paint_msg(mm);
}

void open_picture(const char *dir, const char *name)
{
    char p[PATH_LEN];
    size_t dl = strlen(dir);
    snprintf(p, sizeof(p), "%s%s%s", dir, (dl && dir[dl - 1] == '/') ? "" : "/", name);
    if (is_drawing(p)) {
        if (paint_file[0] && !strcasecmp(p, paint_file) && paint_changed()) { open_window("PAINT"); return; }
        snprintf(paint_next, sizeof(paint_next), "%s", p);
        before_losing(LOSE_DRAWING, paint_open_next);
        return;
    }
    if (!isDSiMode()) { set_finder_msg("DRAWINGS ONLY IN DS MODE"); sound_beep(); return; }
    snprintf(alb_dir, sizeof(alb_dir), "%.*s", (int)(dl && dir[dl - 1] == '/' ? dl - 1 : dl), dir);
    snprintf(alb_want, sizeof(alb_want), "%s", name);
    cam_view = 1;
    cam_pending = 1;
}

// SPECIAL > TAKE SCREENSHOT, or L and R together: both screens, one above the
// other, as a 256 x 384 BMP in Pictures (SHOT001.BMP...).
int shot_pending = 0;

void take_screenshot(void)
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

// The CAMERA window on the desktop, shown after leaving the camera.
void draw_camera_body(const Window *wn)
{
    int x = wn->x, y = wn->y;
    text(x + 8, y + TITLE_H + 8, isDSiMode() ? "TAKE PHOTOS OR LOOK AT THEM." : "NEEDS DSI MODE.", BLACK);
    text(x + 8, y + TITLE_H + 17, "THEY ARE SAVED IN PICTURES.", BLACK);
    draw_button(x + 8, y + TITLE_H + 30, 56, "CAMERA");
    draw_button(x + 70, y + TITLE_H + 30, 56, "ALBUM");
}

void click_camera(Window *wn, int cx, int cy)
{
    int x = wn->x, y = wn->y;
    if (in_rect(cx, cy, x + 8, y + TITLE_H + 30, 56, NB_H)) { cam_view = 0; cam_pending = 1; }
    else if (in_rect(cx, cy, x + 70, y + TITLE_H + 30, 56, NB_H)) { cam_view = 1; cam_pending = 1; alb_dir[0] = 0; }
}

// ---- the app
static void camera_go(void) { cam_view = 0; cam_pending = 1; }
static void menu_album(void) { cam_view = 1; cam_pending = 1; album_in_pictures(); }
// Straight to the camera; its window waits behind it, with ALBUM in its menu.
static void camera_open(void) { open_window("CAMERA"); camera_go(); }

const App app_camera = {
    .title = "CAMERA", .icon = icon_camera, .w = 140, .h = 58,
    .file = { { "TAKE PHOTOS", camera_go }, { "ALBUM", menu_album }, { "CLOSE WINDOW", close_front } },
    .open = camera_open, .draw = draw_camera_body, .click = click_camera,
};
