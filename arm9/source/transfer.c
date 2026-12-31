// SPDX-License-Identifier: MIT
//
// File Transfer: its window (the server is xfer.c).

#include "desktop.h"

int xf_state = 0;           // File Transfer: 0 off, 1 waiting for Wi-Fi, 2 on, 3 failed

// ---- File Transfer
// Turns on Wi-Fi and starts the little web server in xfer.c. The window
// shows the address to type into a browser on a PC on the same Wi-Fi.
// It keeps running with the window closed (arrows in the menu bar) until
// STOP; closing the lid keeps it going too.

static char xf_msg[64] = "";
static u32 xf_seen_card = 0, xf_seen_changes = 0;
static int xf_last_draw = 0;

static void xf_say(const char *s) { message(xf_msg, sizeof(xf_msg), NULL, 0, "FILE TRANSFER", s); }

static void xfer_begin(void)
{
    if (!sd_ok) { xf_say("NO SD CARD"); xf_state = 3; return; }
    xf_msg[0] = 0;
    xf_state = 1;
    if (net_poll() != NET_ONLINE) net_connect();
}

static void xfer_end(void)
{
    xfer_stop();
    xf_state = 0;
    xf_say("STOPPED");
}

static void xfer_addr(char *out, size_t n)
{
    u32 ip = xfer_ip();
    snprintf(out, n, "%lu.%lu.%lu.%lu", (unsigned long)(ip & 255), (unsigned long)((ip >> 8) & 255),
             (unsigned long)((ip >> 16) & 255), (unsigned long)(ip >> 24));
}

// Once a frame. Returns 1 when the window needs drawing again.
int xfer_tick(void)
{
    if (xf_state == 0) return 0;
    int open = find_win("FILE TRANSFER") >= 0;
    if (xf_state == 1) {
        net_state_t ns = net_poll();
        if (ns == NET_ONLINE) {
            find_card_root();
            if (xfer_start(card_root) == 0) { xf_state = 2; sound_tick(); }
            else { xf_state = 3; xf_say("COULDN'T START THE SERVER"); }
            return 1;
        }
        if (ns == NET_FAILED || ns == NET_OFF) {
            xf_state = 3;
            xf_say(net_state_text());
            return 1;
        }
        return open && (frame & 15) == 0;
    }
    if (xf_state == 2) {
        net_state_t ns = net_poll();
        if (ns != NET_ONLINE || !xfer_running()) {
            xfer_stop();
            xf_state = 3;
            xf_say("WI-FI DROPPED. PRESS START AGAIN");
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

void draw_xfer_body(const Window *wn)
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

void click_xfer(Window *wn, int cx, int cy)
{
    int by = wn->y + wn->h - NB_Y_FROM_BOTTOM;
    if (in_rect(cx, cy, wn->x + 6, by, XF_BTN_W, NB_H)) {
        if (xf_state == 0 || xf_state == 3) xfer_begin();
        else xfer_end();
    }
}

// ---- the app
static int xfer_every_frame(void) { return xfer_tick() ? 2 : 0; }     // the menu bar shows it too

static int transfer_job(char *out, size_t n)
{
    if (xf_state != 1 && xf_state != 2) return 0;
    int d = xf_state == 2 ? xfer_info()->dir : XFER_IDLE;
    snprintf(out, n, d == XFER_RECEIVING ? "A FILE IS ARRIVING" : d != XFER_IDLE ? "SENDING A FILE" : "FILE TRANSFER IS ON");
    return 1;
}

const App app_transfer = {
    .title = "FILE TRANSFER", .icon = icon_xfer, .w = 210, .h = 118, .space = 13,
    .draw = draw_xfer_body, .click = click_xfer, .tick = xfer_every_frame,
    .job = transfer_job, .stop = xfer_end,
};
