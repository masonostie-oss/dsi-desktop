// SPDX-License-Identifier: MIT
//
// Time: clock, alarms, timer and stopwatch.

#include "desktop.h"

void now_tm(struct tm *out)
{
    time_t t = time(NULL);
    struct tm *g = gmtime(&t);   // the RTC holds local time, so no zone maths
    if (g) *out = *g;
    else memset(out, 0, sizeof(*out));
}

// Clock, alarms, a countdown timer and a stopwatch. Alarms and the timer are
// checked every frame from the main loop, so they ring whatever window is in
// front (but only while the desktop is running: a switched-off DSi can't
// ring). Alarms ring every day and are kept in the settings file.
//
// The timer and stopwatch count VBlanks with an interrupt, so they keep
// exact time even when a frame is slow. The DS screen refreshes 59.8261
// times a second.

static volatile u32 vbl_count = 0;
void vbl_handler(void) { vbl_count++; }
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
int tmr_state = 0;           // 0 idle, 1 running, 2 paused
static u32 tmr_end = 0;             // vbl_count when it runs out (running)
static u32 tmr_left = 0;            // VBlanks left (paused)

// stopwatch
static int sw_state = 0;            // 0 stopped, 1 running
static u32 sw_start = 0, sw_acc = 0;
static u32 sw_laps[3];
static int sw_nlaps = 0;

#define RING_ALARM 1
#define RING_TIMER 2
int ring_kind = RING_NONE;
static char ring_text[32];
static u32 ring_since = 0;
static int ring_music = 0;          // music was playing and is paused for the ring

static int minute_of_day(void)
{
    struct tm t;
    now_tm(&t);
    return t.tm_hour * 60 + t.tm_min;
}

int any_alarm_on(void)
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

void ring_stop(int snooze)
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
int time_tick(void)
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

void draw_time_body(const Window *wn)
{
    int x = wn->x, y = wn->y;
    for (int i = 0; i < 4; i++) {
        int tx = x + tm_tab_x[i], tw = tm_tab_x[i + 1] - tm_tab_x[i];
        int on = (i == tm_tab);
        rect(tx, y + TM_TAB_Y, tw, TM_TAB_H, on ? HI : WHITE);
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
void time_open_clock(void)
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
int time_step_at(const Window *wn, int cx, int cy)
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

void time_step(int s)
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

int time_dirty = 0;                  // alarms changed: save when L is let go

static int time_held = 0;               // frames a press that began in this window has lasted

void click_time(Window *wn, int cx, int cy)
{
    time_held = 1;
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

void draw_ring(void)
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

int click_ring(int cx, int cy)
{
    if (ring_kind == RING_NONE) return 0;
    if (in_rect(cx, cy, RD_STOP_X, DLG_BTN_Y, DLG_BTN_W, NB_H)) ring_stop(0);
    else if (ring_kind == RING_ALARM && in_rect(cx, cy, RD_SNOOZE_X, DLG_BTN_Y, DLG_BTN_W, NB_H)) ring_stop(1);
    return 1;                               // the dialog takes every click while it shows
}

// ---- the app
static int time_front(Window *wn, const Pointing *p)
{
    int redraw = (frame & 3) == 0;      // the clock, timer and stopwatch tick on screen
    // hold L on a - or + to keep stepping
    if (!p->down) time_held = 0;
    else if (time_held) time_held++;
    int s = p->over && time_held > 24 && (time_held & 3) == 0 ? time_step_at(wn, p->x, p->y) : -1;
    if (s >= 0) {
        time_step(s);
        if (s < 100) time_dirty = 1;
        redraw = 1;
    }
    if (time_dirty && !p->down) { settings_save(); time_dirty = 0; }
    return redraw;
}

// Alarms and the timer, whatever window is in front, and the internet clock.
static int time_every_frame(void)
{
    clock_sync_tick();
    return time_tick() ? 2 : 0;
}

static int timer_job(char *out, size_t n)
{
    if (tmr_state != 1) return 0;
    u32 s = (tmr_left_vbl() + 59) / 60;
    if (s >= 3600) snprintf(out, n, "TIMER: %lu:%02lu:%02lu LEFT", (unsigned long)(s / 3600), (unsigned long)(s / 60 % 60), (unsigned long)(s % 60));
    else snprintf(out, n, "TIMER: %lu:%02lu LEFT", (unsigned long)(s / 60), (unsigned long)(s % 60));
    return 1;
}
static void timer_stop(void) { tmr_left = tmr_left_vbl(); tmr_state = 2; }

const App app_time = {
    .title = "TIME", .icon = icon_clock, .w = 200, .h = 112, .space = 6,
    .draw = draw_time_body, .click = click_time, .front = time_front, .tick = time_every_frame,
    .job = timer_job, .stop = timer_stop,
};
