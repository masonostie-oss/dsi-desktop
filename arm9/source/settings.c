// SPDX-License-Identifier: MIT
//
// Settings and About.

#include "desktop.h"

static void draw_settings_battery(int x, int y);

int set_bright = 4;     // 1..5
int dim_secs = 60;      // battery saver: dim after this many idle seconds (0 = never)
int wifi_idle_off = 1;  // battery saver: Wi-Fi off after two idle minutes
static int ui_sounds = 1;      // clicks and beeps
int startup_chime = 1;       // 0 off, 1 a different one each time, 2.. always that one

static const char *chime_word(void)
{
    return startup_chime == 0 ? "OFF" : startup_chime == 1 ? "SURPRISE ME" : tune_name(startup_chime - 2);
}

int set_volume = 3;     // 0 (off)..4 (max)
int clock24 = 0;        // 0: 12-hour clock with AM/PM, 1: 24-hour
static int ed_year, ed_mon, ed_day, ed_hour, ed_min;
int ed_touched = 0;     // the user changed a clock field (declared above)
void apply_volume(void)
{
    soundSetMasterVolume((u32)(set_volume * 127 / 4));
}

Alarm alarms[NALARMS] = { { 7, 0, 0 }, { 8, 0, 0 }, { 12, 0, 0 }, { 18, 0, 0 } };

static void settings_path(char *out, size_t n)
{
    find_card_root();
    snprintf(out, n, "%s_nds/dsi-desktop.cfg", card_root);
}

void settings_load(void)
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
            if (sscanf(line, "CHIME=%d", &v) == 1 && v >= 0 && v < 2 + TUNE_N) startup_chime = v;
            if (sscanf(line, "POINTER=%d", &v) == 1 && v >= 0 && v < POINTER_N) pointer = v;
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
    cursor_set();
}

void settings_save(void)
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
    fprintf(f, "THEME=%d\nBUTTONS=%d\nWALL=%d\nARCVIEW=%d\nPOINTER=%d\n", theme, btn_lights, wall, arc_view,
            pointer);
    if (wall == WP_PICTURE) fprintf(f, "WALLPIC=%s\n", wall_pic);
    for (int i = 0; i < NALARMS; i++)
        fprintf(f, "ALARM%d=%02d:%02d,%d\n", i + 1, alarms[i].h, alarms[i].m, alarms[i].on);
    safe_commit(f, p);
}

// "9:05 PM" (or "21:05" with the 24-hour clock)
void fmt_hm(char *out, size_t n, int h, int m)
{
    if (clock24) snprintf(out, n, "%02d:%02d", h, m);
    else snprintf(out, n, "%d:%02d %s", (h % 12) ? h % 12 : 12, m, h < 12 ? "AM" : "PM");
}

// just the hour, for small fields: "9A", "12P" (or "21")
void fmt_hour(char *out, size_t n, int h)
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
int weekday_of(int y, int m, int d)
{
    static const u8 t[12] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
    if (m < 3) y--;
    return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7;
}

void clock_fields_from_now(void)
{
    struct tm t;
    now_tm(&t);
    ed_year = t.tm_year + 1900;
    ed_mon = t.tm_mon + 1;
    ed_day = t.tm_mday;
    ed_hour = t.tm_hour;
    ed_min = t.tm_min;
}

void clock_apply(void)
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

#define SR(i) (WT_BODY_Y + 7 + (i) * 17)    // settings row i
#define ST_OPT_X 116                         // option buttons start here
#define ST_OPT_W 100

// ---- tabs along the top of a window (Settings, PopPol), all the same width
#define WT_TAB_Y (TITLE_H + 1)

#define WT_BODY_Y (TITLE_H + WT_TAB_H + 2)

void draw_win_tabs(const Window *wn, const char *const *names, int n, int sel)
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
int win_tab_at(const Window *wn, int n, int cx, int cy)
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
void draw_clock_fields(int x, int fy)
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

int click_clock_fields(int x, int fy, int cx, int cy)
{
    for (int i = 0; i < 5; i++) {
        int fx = x + st_field_x[i];
        int bw = st_field_w(i);
        if (in_rect(cx, cy, fx + (bw - 10) / 2, fy, 10, 10)) { st_field_step(i, +1); return 1; }
        if (in_rect(cx, cy, fx + (bw - 10) / 2, fy + 23, 10, 10)) { st_field_step(i, -1); return 1; }
    }
    return 0;
}

#define ST_BAR_X (ST_OPT_X + 12)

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

static const char *const set_tab_names[SET_NTABS] = { "DISPLAY", "LOOK", "SOUND", "CLOCK", "WI-FI",
                                                      "POPPOL", "SYSTEM" };
int set_tab = SET_DISPLAY;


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
#define WF_ROWS 6
#define WF_ROW_H 10
#define WF_TOP (SR(0) + 13)
#define WF_BTN_Y (WF_TOP + WF_ROWS * WF_ROW_H + 3)
static net_ap_t wf_list[16];
int wf_n = 0, wf_scroll = 0;
static char wf_sel[33] = "";
static char wf_msg[40] = "";
static int wf_msg_until = 0;
static int wf_last_row = -1, wf_last_frame = -1000;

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
        if (on) rect(x + 7, ry, wn->w - 24, WF_ROW_H, HI);
        int lv = wf_level(a->rssi);                      // signal bars
        for (int b = 0; b < 3; b++)
            rect(x + 10 + b * 3, ry + 7 - b * 2, 2, 2 + b * 2, b < lv ? fg : (on ? HI : WHITE));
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

void draw_settings_body(const Window *wn)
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
        clip_copy(wn_, sizeof(wn_), wall_name(), 19);
        st_row(x, y + SR(2), "WALLPAPER", wn_);
        st_row(x, y + SR(3), "POINTER", pointer_name());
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
        st_row(x, y + SR(2), "STARTUP TUNE", chime_word());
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

void click_settings(Window *wn, int cx, int cy)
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
        } else if (st_row_hit(wn, 3, cx, cy)) {
            pointer = (pointer + 1) % POINTER_N;
            cursor_set();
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
            startup_chime = (startup_chime + 1) % (2 + TUNE_N);
            if (startup_chime >= 2) sound_startup(startup_chime - 2);      // hear it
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
            note_open(p);
        }
        break;
    case SET_SYSTEM:
        if (in_rect(cx, cy, x + 8, y + SR(2), 60, NB_H)) go_twilight();
        else if (in_rect(cx, cy, x + 74, y + SR(2), 50, NB_H)) {
            ask_shut_down();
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

void draw_about_body(const Window *wn)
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

// ---- the apps: Settings, and About
static void settings_opened(Window *wn) { (void)wn; ed_touched = 0; battery_frame = -1000; }
static int settings_scroll(Window *wn, int dir)
{
    (void)wn;
    if (set_tab != SET_WIFI) return 0;
    wf_scroll += dir;                   // clamped when drawn
    return 1;
}
static int settings_tick(void)
{
    if (set_tab == SET_WIFI && find_win("SETTINGS") >= 0) net_poll();
    return 0;
}

const App app_settings = {
    .title = "SETTINGS", .icon = icon_gear, .w = 244, .h = 122, .space = 10,
    .opened = settings_opened, .draw = draw_settings_body, .click = click_settings,
    .scroll = settings_scroll, .tick = settings_tick,
};

const App app_about = {
    .title = "ABOUT", .w = 160, .h = 134, .hidden = 1,
    .draw = draw_about_body,
};
