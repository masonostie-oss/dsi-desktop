// SPDX-License-Identifier: MIT
//
// Web: its window, bookmarks and history (page reading is web.c, loading is net.c).

#include "desktop.h"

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
int web_scroll = 0;
static char web_msg[48] = "";
static int web_msg_until = 0;
int web_hover = 0;                  // link under the cursor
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
    message(web_msg, sizeof(web_msg), &web_msg_until, 180, "WEB", s);
}

static int web_cols(const Window *wn) { return (wn->w - 18) / 4; }
static int web_top(const Window *wn)  { return wn->y + TITLE_H + 14; }
int web_rows(const Window *wn) { return (wn->h - TITLE_H - 14 - 10) / WB_ROW_H; }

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

// What went wrong, in plain words, and what may help.
enum { FIX_WIFI = 1, FIX_SEARCH = 2, FIX_READER = 4, FIX_AGAIN = 8 };
static const struct { const char *says, *title, *why; int fix; } web_errors[] = {
    { "CAN'T FIND THAT SITE", "No site by that name", "Check the spelling of the address, or search for it.", FIX_SEARCH | FIX_AGAIN },
    { "SITE DIDN'T ANSWER", "The site didn't answer", "It may be busy or gone, or only work over https.", FIX_AGAIN | FIX_READER },
    { "SITE IS TOO SLOW", "The site is too slow", "It started to answer and then stopped.", FIX_AGAIN | FIX_READER },
    { "ODD ANSWER FROM SITE", "That didn't make sense", "The site answered with something that isn't a web page.", FIX_READER },
    { "TOO MANY REDIRECTS", "Sent around in circles", "The site keeps pointing to another address.", FIX_READER },
    { "NO KNOWN WI-FI NEARBY", "Not on Wi-Fi", "None of the networks this DSi knows is in range.", FIX_WIFI | FIX_AGAIN },
    { "NO SAVED WI-FI", "Not on Wi-Fi", "This DSi doesn't know a network yet.", FIX_WIFI },
    { "NOT IN RANGE", "Not on Wi-Fi", "That network is out of range.", FIX_WIFI | FIX_AGAIN },
    { "CAN'T JOIN. WRONG PASSWORD?", "Not on Wi-Fi", "The network said no. The password may be wrong.", FIX_WIFI },
    { "CAN'T CONNECT", "Not on Wi-Fi", "The network is there, but it didn't let the DSi in.", FIX_WIFI | FIX_AGAIN },
    { "WI-FI WON'T START", "Wi-Fi won't start", "Restarting the desktop usually helps.", FIX_AGAIN },
};

static void web_build_error(const Window *wn, const char *what)
{
    if (!web_scratch) web_scratch = malloc(WEB_SCRATCH);
    if (!web_scratch) return;
    const char *title = "Couldn't open the page", *why = what;
    int fix = FIX_AGAIN;
    for (unsigned i = 0; i < sizeof(web_errors) / sizeof(web_errors[0]); i++)
        if (!strcmp(what, web_errors[i].says)) {
            title = web_errors[i].title;
            why = web_errors[i].why;
            fix = web_errors[i].fix;
        }
    static char w[160], addr[NET_URL_MAX + 64], enc[NET_URL_MAX * 3];
    html_escape(w, sizeof(w), why);
    html_escape(addr, sizeof(addr), web_cur);
    size_t o = 0;                       // the address, safe to put inside another one
    const char *bare = (fix & FIX_SEARCH) && strstr(web_cur, "://") ? strstr(web_cur, "://") + 3 : web_cur;
    for (const char *s = bare; *s && o + 4 < sizeof(enc); s++) {
        if (isalnum((unsigned char)*s) || strchr("-._~", *s)) enc[o++] = *s;
        else o += (size_t)snprintf(enc + o, 4, "%%%02X", (unsigned char)*s);
    }
    enc[o] = 0;
    char *h = web_scratch;
    size_t n = WEB_SCRATCH;
    o = (size_t)snprintf(h, n, "<h1>%s</h1><p>%s</p><p>%s</p><ul>", title, addr, w);
    if (fix & FIX_WIFI) o += (size_t)snprintf(h + o, n - o, "<li><a href=\"about:wifi\">Open Settings &gt; WI-FI</a></li>");
    if (fix & FIX_AGAIN) o += (size_t)snprintf(h + o, n - o, "<li><a href=\"%s\">Try again</a></li>", addr);
    if (fix & FIX_SEARCH) o += (size_t)snprintf(h + o, n - o, "<li><a href=\"http://frogfind.com/?q=%s\">Search for it</a></li>", enc);
    if ((fix & FIX_READER) && !strstr(web_cur, "frogfind.com"))
        o += (size_t)snprintf(h + o, n - o, "<li><a href=\"http://frogfind.com/read.php?a=%s\">Open it through FrogFind's reader</a></li>", enc);
    snprintf(h + o, n - o, "<li><a href=\"about:home\">Back to DSi Web</a></li></ul>");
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

static int book_going = -1;
static void book_remove(void)
{
    int i = book_going;
    if (i < 0 || i >= web_nbooks) return;
    for (int k = i; k < web_nbooks - 1; k++) {
        memcpy(web_books[k], web_books[k + 1], NET_URL_MAX);
        memcpy(web_book_names[k], web_book_names[k + 1], WEB_TITLE_MAX);
    }
    web_nbooks--;
    set_web_msg("BOOKMARK REMOVED");
    books_save();
    int keep = web_scroll;
    web_build_home(web_win());
    web_scroll = keep;
    if (web_win()) web_clamp_scroll(web_win());
}

// Go to an address (or "about:..." page). push = remember the current page
// for BACK.
void web_go(const char *typed, int push)
{
    Window *wn = web_win();
    web_editing = 0;
    while (*typed == ' ') typed++;
    if (!*typed) return;

    if (strncmp(typed, "about:del?", 10) == 0) {
        int i = atoi(typed + 10);
        if (i >= 0 && i < web_nbooks) {
            book_going = i;
            ask_first("REMOVE BOOKMARK?", web_book_names[i], web_books[i], "REMOVE", book_remove);
        }
        return;
    }
    if (strcmp(typed, "about:wifi") == 0) {
        set_tab = SET_WIFI;
        open_window("SETTINGS");
        net_scan_start();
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

void web_add_bookmark(void)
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

void web_open(void)
{
    Window *wn = open_window("WEB");
    wn->x = 0;
    wn->y = MENU_H;
    if (web_state == WS_HOME) web_build_home(wn);
}

// Every frame. Returns 1 when the Web window should be redrawn.
int web_tick(void)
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
                char m[48];
                snprintf(m, sizeof(m), "%s (%d)", r == 404 || r == 410 ? "THE SITE HAS NO SUCH PAGE" :
                         r == 401 || r == 403 ? "THE SITE WON'T SHOW THIS PAGE" :
                         r == 429 ? "THE SITE SAYS: NOT SO FAST" :
                         r >= 500 ? "THE SITE HAS A PROBLEM" : "THE SITE SAID NO", r);
                set_web_msg(m);
            }
        } else {
            web_build_error(wn, net_fetch_error());
        }
        return 1;
    }
    return 0;
}

void web_type(char c)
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

void web_clamp_scroll(const Window *wn)
{
    int max = web_line_count() - web_rows(wn);
    if (max < 0) max = 0;
    if (web_scroll > max) web_scroll = max;
    if (web_scroll < 0) web_scroll = 0;
}

// The link under (cx, cy), or 0.
int web_link_at(const Window *wn, int cx, int cy)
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

void draw_web_body(const Window *wn)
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

void click_web(Window *wn, int cx, int cy)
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
int tz_min = 0;              // minutes from UTC
int tz_known = 0;            // tz_min was set (saved as TZ= in the settings)
int sync_state = 0;          // 0 idle, 1 waiting for Wi-Fi, 2 asking
char sync_msg[32] = "";
int sync_msg_until = 0;

static void set_sync_msg(const char *s)
{
    message(sync_msg, sizeof(sync_msg), &sync_msg_until, 300, "TIME", s);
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

void clock_sync_start(void)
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

void clock_sync_tick(void)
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
void tz_step(int dir)
{
    tz_min += dir * 60;
    if (tz_min < -12 * 60) tz_min = -12 * 60;
    if (tz_min > 14 * 60) tz_min = 14 * 60;
    if (tz_known) rtc_write(time(NULL) + dir * 3600);
    tz_known = 1;
    settings_save();
}

void tz_text(char *out, size_t n)
{
    int a = tz_min < 0 ? -tz_min : tz_min;
    if (a % 60) snprintf(out, n, "UTC%c%d:%02d", tz_min < 0 ? '-' : '+', a / 60, a % 60);
    else snprintf(out, n, "UTC%c%d", tz_min < 0 ? '-' : '+', a / 60);
}

// ---- the app
static void menu_home(void) { web_go("about:home", 1); }
static int web_types(char ch) { web_type(ch); return 1; }
static int web_scrolls(Window *wn, int dir) { web_scroll += dir * web_rows(wn) / 2; web_clamp_scroll(wn); return 1; }
static int web_front(Window *wn, const Pointing *p)
{
    int link = p->over ? web_link_at(wn, p->x, p->y) : 0;
    if (link == web_hover) return 0;
    web_hover = link;
    return 1;
}
static int web_every_frame(void)
{
    const Window *fw = front_win();
    if (web_hover && !(fw && fw->app == &app_web)) { web_hover = 0; web_tick(); return 1; }
    return web_tick();
}

static int web_job(char *out, size_t n)
{
    if (web_state != WS_WAIT_WIFI && web_state != WS_LOADING) return 0;
    snprintf(out, n, "LOADING A PAGE");
    return 1;
}
static void web_job_stop(void)
{
    net_fetch_cancel();
    web_build_error(web_win(), "YOU STOPPED IT");
}

const App app_web = {
    .title = "WEB", .icon = icon_globe, .w = W, .h = H - MENU_H, .space = 4,
    .file = { { "ADD BOOKMARK", web_add_bookmark }, { "HOME PAGE", menu_home }, { "CLOSE WINDOW", close_front } },
    .open = web_open, .draw = draw_web_body, .click = click_web, .type = web_types,
    .scroll = web_scrolls, .front = web_front, .tick = web_every_frame,
    .job = web_job, .stop = web_job_stop,
};
