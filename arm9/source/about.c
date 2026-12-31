// SPDX-License-Identifier: MIT
//
// About: whose DSi this is, what is running, and the latest messages.

#include "desktop.h"
#include <sys/statvfs.h>

enum { AB_ABOUT, AB_ACTIVITY, AB_MESSAGES, AB_NTABS };
static const char *const ab_tabs[AB_NTABS] = { "ABOUT", "ACTIVITY", "MESSAGES" };
static int ab_tab = AB_ABOUT, ab_scroll = 0;

#define AB_Y (WT_BODY_Y + 5)
#define AB_JOBS 6                      // rows on the ACTIVITY page
#define AB_ROW 12
#define AB_STOP_W 26
#define AB_MSGS 6                      // two lines each

static void draw_about(const Window *wn)
{
    int x = wn->x + 8, y = wn->y + AB_Y;
    char buf[40];
    text_s(x, y, "DSI DESKTOP", BLACK, 2);
    snprintf(buf, sizeof(buf), "VERSION %s  -  %s", BUILD_TAG, isDSiMode() ? "DSI MODE" : "DS MODE");
    text(x, y + 16, buf, BLACK);

    // whose DSi this is, with a swatch of their favourite colour
    BG_PALETTE[ACCENT] = profile_colour();
    profile_line(buf, sizeof(buf));
    rect(x, y + 28, 6, 6, BLACK);
    rect(x + 1, y + 29, 4, 4, ACCENT);
    text(x + 9, y + 28, buf, BLACK);
    static const char *const lines[] = {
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
        text(x, y + 41 + (int)i * 8, lines[i], BLACK);
}

// ---- ACTIVITY: what is running, with a STOP for each
// Every app says for itself (job and stop in app.h). Wi-Fi has no app.
static int wifi_job(char *out, size_t n)
{
    net_state_t s = net_state();
    if (s == NET_OFF || s == NET_FAILED) return 0;
    if (s == NET_ONLINE && net_joined_name()[0]) snprintf(out, n, "WI-FI: %s", net_joined_name());
    else snprintf(out, n, s == NET_ONLINE ? "WI-FI IS ON" : s == NET_SCANNING ? "LOOKING FOR WI-FI" : "JOINING WI-FI");
    for (char *c = out; *c; c++) *c = (char)toupper((unsigned char)*c);
    return 1;
}
static void wifi_stop(void)
{
    if (xf_state) app_transfer.stop();
    net_off();
}

typedef struct { char what[48]; void (*stop)(void); } Job;
static int jobs_list(Job *j)
{
    int n = 0;
    for (int i = 0; i < napps && n < AB_JOBS; i++)
        if (apps[i]->job && apps[i]->job(j[n].what, sizeof(j[n].what))) j[n++].stop = apps[i]->stop;
    if (n < AB_JOBS && wifi_job(j[n].what, sizeof(j[n].what))) j[n++].stop = wifi_stop;
    return n;
}

// Free space on the card. The first look can take a moment on a big card, so
// it waits until the page has been drawn once.
static u32 card_free, card_size;       // in MB
static int card_known = 0, card_at = 0, page_since = 0;
static void size_text(char *out, size_t n, u32 mb)
{
    if (mb < 1024) snprintf(out, n, "%lu MB", (unsigned long)mb);
    else snprintf(out, n, "%lu.%lu GB", (unsigned long)(mb / 1024), (unsigned long)(mb % 1024 * 10 / 1024));
}

static int about_tick(void)
{
    if (ab_tab != AB_ACTIVITY || find_win("ABOUT") < 0) { page_since = 0; return 0; }
    if (!page_since) page_since = frame;
    if (frame - page_since > 20 && (!card_known || frame - card_at > 600) && sd_ok) {
        struct statvfs v;
        find_card_root();
        card_at = frame;
        card_known = statvfs(card_root, &v) == 0 ? 1 : 2;
        if (card_known == 1) {
            card_free = (u32)((u64)v.f_bavail * v.f_frsize >> 20);
            card_size = (u32)((u64)v.f_blocks * v.f_frsize >> 20);
        }
        return 1;
    }
    return (frame & 15) == 0;
}

static u32 memory_free(void)           // KB
{
    struct mallinfo m = mallinfo();
    return (u32)((getHeapLimit() - getHeapEnd()) + m.fordblks) / 1024;
}

static void draw_activity(const Window *wn)
{
    int x = wn->x + 8, y = wn->y + AB_Y;
    Job j[AB_JOBS];
    int n = jobs_list(j);
    if (!n) text(x, y + 2, "NOTHING IS RUNNING RIGHT NOW.", BLACK);
    for (int i = 0; i < n; i++) {
        char t[48];
        clip_copy(t, sizeof(t), j[i].what, (wn->w - 16 - AB_STOP_W - 6) / 4);
        text(x, y + 2 + i * AB_ROW, t, BLACK);
        draw_button(wn->x + wn->w - 8 - AB_STOP_W, y - 1 + i * AB_ROW, AB_STOP_W, "STOP");
    }
    int by = y + AB_JOBS * AB_ROW + 2;
    rect(wn->x, by, wn->w, 1, BLACK);
    char a[16], b[16], line[48];
    if (!sd_ok || card_known == 2) snprintf(line, sizeof(line), "CARD     NOT FOUND");
    else if (!card_known) snprintf(line, sizeof(line), "CARD     LOOKING...");
    else {
        size_text(a, sizeof(a), card_free);
        size_text(b, sizeof(b), card_size);
        snprintf(line, sizeof(line), "CARD     %s FREE OF %s", a, b);
    }
    text(x, by + 6, line, BLACK);
    u32 kb = memory_free();
    if (kb >= 1024) snprintf(line, sizeof(line), "MEMORY   %lu.%lu MB FREE", (unsigned long)(kb / 1024), (unsigned long)(kb % 1024 * 10 / 1024));
    else snprintf(line, sizeof(line), "MEMORY   %lu KB FREE", (unsigned long)kb);
    text(x, by + 15, line, BLACK);
}

// ---- MESSAGES: the latest ones, so one that went by too fast can be read
static void draw_messages(const Window *wn)
{
    int x = wn->x + 8, y = wn->y + AB_Y - 1;
    if (ab_scroll > msg_n - AB_MSGS) ab_scroll = msg_n - AB_MSGS;
    if (ab_scroll < 0) ab_scroll = 0;
    if (!msg_n) text(x, y + 3, "NO MESSAGES YET.", BLACK);
    for (int i = 0; i < AB_MSGS && ab_scroll + i < msg_n; i++) {
        const Message *m = message_at(ab_scroll + i);
        char hm[12], t[48];
        fmt_hm(hm, sizeof(hm), m->h, m->m);
        int ry = y + i * 18;
        text(x, ry, m->app, colour_ui() ? HI : BLACK);
        text(wn->x + wn->w - (msg_n > AB_MSGS ? 20 : 8) - text_w(hm), ry, hm, BLACK);
        clip_copy(t, sizeof(t), m->text, (wn->w - (msg_n > AB_MSGS ? 28 : 16)) / 4);
        text(x, ry + 8, t, BLACK);
    }
    if (msg_n > AB_MSGS) {
        draw_arrow_box(wn->x + wn->w - 13, wn->y + WT_BODY_Y + 2, 1);
        draw_arrow_box(wn->x + wn->w - 13, wn->y + wn->h - 13, 0);
    }
}

// ---- the app
static void draw_about_body(const Window *wn)
{
    draw_win_tabs(wn, ab_tabs, AB_NTABS, ab_tab);
    if (ab_tab == AB_ABOUT) draw_about(wn);
    else if (ab_tab == AB_ACTIVITY) draw_activity(wn);
    else draw_messages(wn);
}

static void click_about(Window *wn, int cx, int cy)
{
    int t = win_tab_at(wn, AB_NTABS, cx, cy);
    if (t >= 0) { ab_tab = t; ab_scroll = 0; return; }
    if (ab_tab == AB_ACTIVITY) {
        Job j[AB_JOBS];
        int n = jobs_list(j);
        for (int i = 0; i < n; i++)
            if (j[i].stop && in_rect(cx, cy, wn->x + wn->w - 8 - AB_STOP_W, wn->y + AB_Y - 1 + i * AB_ROW, AB_STOP_W, NB_H)) {
                j[i].stop();
                sound_tick();
                return;
            }
    } else if (ab_tab == AB_MESSAGES && msg_n > AB_MSGS) {
        if (in_rect(cx, cy, wn->x + wn->w - 13, wn->y + WT_BODY_Y + 2, 10, 10)) ab_scroll--;
        if (in_rect(cx, cy, wn->x + wn->w - 13, wn->y + wn->h - 13, 10, 10)) ab_scroll++;
    }
}

static int about_scroll(Window *wn, int dir)
{
    (void)wn;
    if (ab_tab != AB_MESSAGES || msg_n <= AB_MSGS) return 0;
    ab_scroll += dir;                  // clamped when drawn
    return 1;
}

static void about_open(void) { ab_tab = AB_ABOUT; open_window("ABOUT"); }
void about_activity(void) { ab_tab = AB_ACTIVITY; open_window("ABOUT"); }

const App app_about = {
    .title = "ABOUT", .w = 176, .h = 147, .hidden = 1, .open = about_open,
    .draw = draw_about_body, .click = click_about, .scroll = about_scroll, .tick = about_tick,
};
