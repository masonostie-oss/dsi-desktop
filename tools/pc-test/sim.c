// Runs the real desktop code on a PC: a pretend screen, card, clock and
// buttons. Reads what to press from a script on stdin and saves PNG-ready
// pictures of both screens. No network, sound or camera.
#include <nds.h>
#include <fat.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>
#include <errno.h>
#include <setjmp.h>
#include "sound.h"
#include "music.h"
#include "net.h"
#include "xfer.h"
#include "launch.h"

int app_main(int argc, char **argv);
u16 sim_pal[256], sim_pal_sub[256], sim_spr_pal[256];
u32 sim_reg; vu16 sim_vcount; OamState oamMain;
PERSONAL_DATA sim_personal = { 4, 3, 14, { 'S','A','M' }, 3 };
static u16 vram_a[256 * 256], vram_c[256 * 256], spr[128];
static int sx, sy, shide = 1, bmp16;
static u32 held, prev, touch_x, touch_y; static int finger;
static long nframe;
static time_t now0 = 1798730820;    // Thu Dec 31 2026, 3:27 PM
static int dsimode = 1, writes_fail_after = -1;
static void (*vbl)(void);
static const char *outdir = "out", *card = "card";
static unsigned long long pxcount;

// ---- script: one command a line
static char cmd[32]; static int a1, a2, a3, step, have; static char sarg[128];
static void die(const char *w) { fprintf(stderr, "sim: %s (frame %ld)\n", w, nframe); exit(0); }

static void shot(const char *name)
{
    char p[300]; snprintf(p, sizeof p, "%s/%s.ppm", outdir, name);
    FILE *__real_fopen(const char *, const char *);
    FILE *f = __real_fopen(p, "wb"); if (!f) die("can't save picture");
    fprintf(f, "P6\n256 384\n255\n");
    for (int y = 0; y < 384; y++) for (int x = 0; x < 256; x++) {
        u16 c;
        if (y < 192) {
            c = bmp16 ? vram_a[y * 256 + x] : sim_pal[((u8 *)vram_a)[y * 256 + x]];
            int i = x - sx, j = y - sy;
            if (!shide && i >= 0 && i < 16 && j >= 0 && j < 16) {
                int t = (j / 8) * 2 + i / 8; u8 v = ((u8 *)spr)[t * 64 + (j & 7) * 8 + (i & 7)];
                if (v) c = sim_spr_pal[v];
            }
        } else c = sim_pal_sub[((u8 *)vram_c)[(y - 192) * 256 + x]];
        int r = c & 31, g = (c >> 5) & 31, b = (c >> 10) & 31;
        fputc(r << 3 | r >> 2, f); fputc(g << 3 | g >> 2, f); fputc(b << 3 | b >> 2, f);
    }
    fclose(f);
}
static const char *kn[] = { "A","B","SELECT","START","RIGHT","LEFT","UP","DOWN","R","L","X","Y","TOUCH","LID" };
static u32 keybit(const char *s) { u32 m = 0; char t[64]; snprintf(t, 64, "%s", s);
    for (char *q = strtok(t, "+"); q; q = strtok(NULL, "+")) for (int i = 0; i < 14; i++) if (!strcmp(q, kn[i])) m |= 1u << i; return m; }
static int goto_xy(int x, int y)      // like a thumb on the d-pad
{
    int cx = sx, cy = sy; held &= ~0xF0u;
    if (step > 200) return 1;           // the pointer is not free (the camera is on)
    if (cx < x - 1) held |= KEY_RIGHT; else if (cx > x + 1) held |= KEY_LEFT;
    if (cy < y - 1) held |= KEY_DOWN; else if (cy > y + 1) held |= KEY_UP;
    return !(held & 0xF0);
}
static int card_full;
static void (*crash_handler)(void);
static void next_line(void)
{
    char line[256];
    for (;;) {
        if (!fgets(line, sizeof line, stdin)) exit(0);
        cmd[0] = sarg[0] = 0; a1 = a2 = a3 = 0;
        if (sscanf(line, "%31s", cmd) != 1 || cmd[0] == '#') continue;
        char *r = line + strspn(line, " ") + strlen(cmd); while (*r == ' ') r++;
        r[strcspn(r, "\n")] = 0;
        snprintf(sarg, sizeof sarg, "%s", r);
        if (sscanf(r, "%d %d %d", &a1, &a2, &a3) < 1) { char w[64]; sscanf(r, "%63s %d", w, &a1); }
        if (!strcmp(cmd, "shot")) { int cf = card_full; card_full = 0; shot(sarg); card_full = cf; continue; }
        if (!strcmp(cmd, "finger")) { finger = 1; touch_x = a1; touch_y = a2; continue; }   // stays down
        if (!strcmp(cmd, "lift")) { finger = 0; continue; }
        if (!strcmp(cmd, "fail_writes")) { writes_fail_after = a1; continue; }
        if (!strcmp(cmd, "card_full")) { card_full = a1; continue; }
        if (!strcmp(cmd, "crash")) { have = 0; crash_handler(); }           // as if the program broke
        break;
    }
    have = 1; step = 0;
}
static void run_script(void)
{
    if (!have) { held = 0; next_line(); }
    int s = step++;
    if (!strcmp(cmd, "wait")) { held = 0; if (s + 1 >= a1) have = 0; }
    else if (!strcmp(cmd, "key")) { char w[64]; int n = 2; sscanf(sarg, "%63s %d", w, &n); held = keybit(w); if (s + 1 >= n) { held = s + 1 > n ? 0 : held; if (s + 1 > n) have = 0; } }
    else if (!strcmp(cmd, "tap") || !strcmp(cmd, "press")) { int n = a3 ? a3 : 2; if (s < n) { held = KEY_TOUCH; touch_x = a1; touch_y = a2; } else { held = 0; have = 0; } }
    else if (!strcmp(cmd, "move")) { if (goto_xy(a1, a2)) have = 0; }
    else if (!strcmp(cmd, "click")) { static int d; if (!s) d = 0; if (!d) { if (goto_xy(a1, a2)) { d = 1; held = KEY_L; } } else if (d++ < 2) held = KEY_L; else { held = 0; have = 0; } }
    else if (!strcmp(cmd, "down")) { held = KEY_L; have = 0; }
    else if (!strcmp(cmd, "dragto")) { int r = goto_xy(a1, a2); held |= KEY_L; if (r) have = 0; }
    else if (!strcmp(cmd, "up")) { held = 0; have = 0; }
    else die("unknown command");
}
static u32 rpt; static int rptn;
void scanKeys(void) { prev = held; if (nframe > 400000) die("too long"); run_script(); if (finger) held |= KEY_TOUCH; if (held != prev) rptn = 0; else rptn++;
    rpt = (held & ~prev) | (held && rptn >= 20 && (rptn - 20) % 4 == 0 ? held : 0); }
u32 keysHeld(void) { return held; } u32 keysDown(void) { return held & ~prev; }
u32 keysUp(void) { return prev & ~held; } u32 keysDownRepeat(void) { return rpt; }
void keysSetRepeat(u8 d, u8 r) {}
void touchRead(touchPosition *t) { memset(t, 0, sizeof *t); t->px = touch_x; t->py = touch_y; }

int bgInit(int l, BgType t, BgSize s, int a, int b) { bmp16 = t == BgType_Bmp16; return 0; }
int bgInitSub(int l, BgType t, BgSize s, int a, int b) { return 1; }
u16 *bgGetGfxPtr(int id) { return id ? vram_c : vram_a; }
void oamInit(OamState *o, int m, bool e) {}
u16 *oamAllocateGfx(OamState *o, int s, int f) { return spr; }
void oamSet(OamState *o, int id, int x, int y, int pr, int pal, int sz, int fmt, const void *g, int aff, bool dbl, bool hide, bool hf, bool vf, bool mos) { sx = x; sy = y; shide = hide; }
void oamUpdate(OamState *o) {}
void irqSet(u32 m, void (*f)(void)) { vbl = f; } void irqEnable(u32 m) {}
static void mic_frame(void);
void swiWaitForVBlank(void) { nframe++; if (vbl) vbl(); mic_frame(); }
int cothread_yield_irq(u32 f) { swiWaitForVBlank(); return 0; }
void dmaCopy(const void *s, void *d, u32 n) { memcpy(d, s, n); }
bool isDSiMode(void) { return dsimode; }
void systemShutDown(void) { die("SHUT DOWN"); __builtin_unreachable(); }
void systemReboot(void) { die("REBOOT"); }
bool systemSetBacklightLevel(u32 l) { return true; }
void powerOn(int b) {} void powerOff(int b) {} void enableSleep(void) {} void disableSleep(void) {}
u32 getBatteryLevel(void) { return 13; }
bool fifoSendDatamsg(int c, int n, u8 *d) { return true; } bool fifoSendValue32(int c, u32 v) { return true; }
static struct { s16 *b; int n, got, half; void (*cb)(void *, int); } mic;    // hums a 250 Hz tone
int soundMicRecord(void *b, u32 n, int f, int q, void (*cb)(void *, int)) { mic.b = b; mic.n = n; mic.got = mic.half = 0; mic.cb = cb; return 1; }
void soundMicOff(void) { mic.cb = NULL; }
static void mic_frame(void)
{
    if (!mic.cb) return;
    mic.got += 8000 * 2 / 60;
    if (mic.got < mic.n / 2) return;
    s16 *h = mic.b + (mic.half ? mic.n / 4 : 0);
    for (int i = 0; i < mic.n / 4; i++) h[i] = i % 32 < 16 ? 1500 : -1500;
    mic.got -= mic.n / 2; mic.half ^= 1;
    mic.cb(h, mic.n / 2);
}
bool cameraInit(void) { return false; } void cameraDeinit(void) {} bool cameraSelect(CameraDevice d) { return false; }
bool cameraStartTransfer(void *a, u8 m, u8 n) { return false; } void cameraStopTransfer(void) {} bool cameraTransferActive(void) { return false; }
static void say(const char *w) { if (getenv("SIM_LOG")) fprintf(stderr, "%6ld %s\n", nframe, w); }
void sound_init(void) {} void sound_startup(int t) { say(tune_name(t)); } void sound_tick(void) {} void sound_trash(void) {}
void sound_done(void) { say("done"); }
const char *tune_name(int i) { static const char *const n[] = { "SUNRISE", "NIGHT OWL", "FIRST CHIME" }; return n[i]; }
void sound_beep(void) { say("beep"); } void sound_alarm(void) { say("alarm"); } void sound_blip(int n) {} void sound_stop_all(void) {} void sound_set_ui(int on) {}

// a pretend song that is 3:20 long
static int mst; static long mfrom, mstart;
static char mpath[600];
const char *music_open(const char *p) { mst = 0; snprintf(mpath, sizeof mpath, "%s", p); return NULL; }
void music_play_from(u32 f) { mst = 1; mfrom = f; mstart = nframe; }
u32 music_pos(void) { return mst == 1 ? mfrom + (nframe - mstart) * 533 : mfrom; }
void music_pause(void) { mfrom = music_pos(); mst = 2; } void music_resume(void) { mst = 1; mstart = nframe; }
void music_stop(void) { mst = 0; } void music_close(void) { mst = 0; } int music_update(void) { return 0; } void music_keepalive(void) {}
int music_state(void) { return mst; } const char *music_path(void) { return mst ? mpath : ""; } u32 music_len(void) { return 200 * 32000; } u32 music_rate(void) { return 32000; } int music_stereo(void) { return 1; }

// Wi-Fi: a pretend network; pages come from <card>/web.html. SIM_NET="SITE DIDN'T ANSWER" or SIM_NET=404 makes them fail
static net_state_t nst; static int nfet; static char *nbody; static u32 nlen; static char nurl[512];
void net_saved_load(const char *p) {} void net_forget(const char *s) {} int net_is_saved(const char *s) { return !strcmp(s, "HOME WIFI"); }
void net_scan_start(void) { nst = NET_SCANNING; }
int net_scan_list(net_ap_t *o, int max) { static const net_ap_t n[3] = { { "HOME WIFI", -45, 3, 1, 1 }, { "NEIGHBOR 5", -70, 3, 0, 0 }, { "COFFEE SHOP", -82, 0, 0, 0 } }; int k = max < 3 ? max : 3; memcpy(o, n, k * sizeof *n); return k; }
void net_join(const char *s, const char *k) { nst = NET_ONLINE; } const char *net_joined_name(void) { return nst == NET_ONLINE ? "HOME WIFI" : ""; }
void net_connect(void) { nst = NET_ONLINE; } net_state_t net_state(void) { return nst; } net_state_t net_poll(void) { return nst; }
const char *net_state_text(void) { return nst == NET_ONLINE ? "ONLINE" : "WI-FI IS OFF"; } void net_off(void) { nst = NET_OFF; }
FILE *__real_fopen(const char *, const char *);
int net_fetch(const char *u) { snprintf(nurl, sizeof nurl, "%s", u); char p[300]; snprintf(p, 300, "%s/web.html", card); FILE *f = __real_fopen(p, "rb"); free(nbody); nbody = calloc(1, 200000); nlen = f ? fread(nbody, 1, 199999, f) : 0; if (f) fclose(f); nfet = 1; if (getenv("SIM_LOG")) fprintf(stderr, "%6ld GET %s\n", nframe, u); return 0; }
int net_fetch_busy(void) { return 0; } int net_fetch_result(void) { const char *e = getenv("SIM_NET"); return !nfet ? 0 : e ? (atoi(e) ? atoi(e) : -1) : 200; } u32 net_fetch_bytes(void) { return nlen; }
const char *net_fetch_error(void) { const char *e = getenv("SIM_NET"); return e ? e : ""; } const char *net_final_url(void) { return nurl; } const char *net_content_type(void) { return "text/html"; }
char *net_body(u32 *l) { *l = nlen; return nbody; } void net_fetch_cancel(void) {} int net_time_start(void) { return 0; } int net_time_result(time_t *u) { return 0; }
void net_route_url(char *o, size_t n, const char *t) { snprintf(o, n, "%s%s", strstr(t, "://") ? "" : "http://", t); }
static xfer_info_t xi; static int xon;
int xfer_start(const char *c) { xon = 1; return 0; } void xfer_stop(void) { xon = 0; } int xfer_running(void) { return xon; }
const volatile xfer_info_t *xfer_info(void) { return &xi; } u32 xfer_ip(void) { return 0x1E01A8C0; }
static launch_info_t li;
const char *launch_result_str(launch_result_t r) { return r ? "COULDN'T OPEN IT" : "READY"; }
static void slog(const char *w, const char *p, const char *a) { if (getenv("SIM_LOG")) fprintf(stderr, "%6ld %s %s %s\n", nframe, w, p, a ? a : ""); }
launch_result_t launch_stage(const char *p) { slog("STAGE", p, 0); return 0; } launch_result_t launch_stage_arg(const char *p, const char *a) { slog("STAGE", p, a); return 0; }
const launch_info_t *launch_staged_info(void) { return &li; } void launch_set_marker_palette(vu16 *a, vu16 *b) {}
launch_result_t launch_go(launch_step_fn s) { die("LAUNCHED"); return 0; }

// ---- the card: "sd:/x" is <card>/x
static char vcwd[300] = "/";
static const char *mp(const char *p, char *o) { if (!strncmp(p, "sd:/", 4)) snprintf(o, 600, "%s/%s", card, p + 4); else if (p[0] == '/') snprintf(o, 600, "%s%s", card, p); else snprintf(o, 600, "%s%s%s", card, vcwd, p); return o; }
#define M(p) mp(p, (char[600]){0})
bool fatInitDefault(void) { return true; }
FILE *__wrap_fopen(const char *p, const char *m) { if (writes_fail_after >= 0 && strpbrk(m, "wa") && writes_fail_after-- == 0) { errno = EIO; writes_fail_after = 0; return NULL; } return __real_fopen(M(p), m); }
DIR *__real_opendir(const char *); DIR *__wrap_opendir(const char *p) { return __real_opendir(M(p)); }
int __real_stat(const char *, struct stat *); int __wrap_stat(const char *p, struct stat *s) { return __real_stat(M(p), s); }
int __real_rename(const char *, const char *);
int __wrap_rename(const char *a, const char *b) { struct stat s; if (!__real_stat(M(b), &s)) { errno = EEXIST; return -1; } return __real_rename(M(a), M(b)); }   // FAT won't replace
int __real_remove(const char *); int __wrap_remove(const char *p) { return __real_remove(M(p)); }
int __real_unlink(const char *); int __wrap_unlink(const char *p) { return __real_unlink(M(p)); }
int __real_rmdir(const char *); int __wrap_rmdir(const char *p) { return __real_rmdir(M(p)); }
int __real_mkdir(const char *, mode_t); int __wrap_mkdir(const char *p, mode_t m) { return __real_mkdir(M(p), m); }
char *__wrap_getcwd(char *b, size_t n) { snprintf(b, n, "sd:%s", vcwd); size_t l = strlen(b); if (l > 4 && b[l - 1] == '/') b[l - 1] = 0; return b; }
int __wrap_chdir(const char *p)
{
    char t[300], full[600]; struct stat s;
    if (!strcmp(p, "..")) { snprintf(t, 300, "%s", vcwd); size_t l = strlen(t); if (l > 1) { t[l - 1] = 0; *(strrchr(t, '/') + 1) = 0; } }
    else { snprintf(t, 300, "%s%s", !strncmp(p, "sd:/", 4) || p[0] == '/' ? "" : vcwd, !strncmp(p, "sd:", 3) ? p + 3 : p); if (t[strlen(t) - 1] != '/') strcat(t, "/"); }
    snprintf(full, 600, "%s%s", card, t);
    if (__real_stat(full, &s) || !S_ISDIR(s.st_mode)) return -1;
    strcpy(vcwd, t); return 0;
}
time_t __wrap_time(time_t *t) { time_t v = now0 + nframe / 60; if (t) *t = v; return v; }

int main(int argc, char **argv)
{
    if (argc > 1) card = argv[1];
    if (argc > 2) outdir = argv[2];
    if (getenv("SIM_DS")) dsimode = 0;
    if (getenv("SIM_NOW")) now0 = atol(getenv("SIM_NOW"));
    setenv("TZ", "UTC", 1); srand(1);
    char *av[] = { "sd:/dsi-desktop.nds", 0 };
    return app_main(1, av);
}

// the crash screen
#include <nds/exceptions.h>
s32 exceptionRegisters[17] = { 1, 2, 3, 0x02345678, [13] = 0x02FF3F00, 0x0201ABCD, 0x02012344 };
u32 sim_ime;
void setExceptionHandler(VoidFn h) { crash_handler = h; }
u16 sim_keyinput(void) { nframe++; scanKeys(); return (u16)~held; }

u8 *getHeapLimit(void) { return (u8 *)0x02FF0000; } u8 *getHeapEnd(void) { return (u8 *)0x02200000; }
#include <sys/statvfs.h>
int __wrap_statvfs(const char *p, struct statvfs *v)
{
    memset(v, 0, sizeof *v);
    v->f_bsize = v->f_frsize = 32768; v->f_blocks = 975000; v->f_bfree = v->f_bavail = card_full ? 0 : 421000;
    return 0;
}
size_t __real_fwrite(const void *, size_t, size_t, FILE *);
size_t __wrap_fwrite(const void *b, size_t s, size_t n, FILE *f) { return card_full ? 0 : __real_fwrite(b, s, n, f); }
