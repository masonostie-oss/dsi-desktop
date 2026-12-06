// SPDX-License-Identifier: MIT
//
// Wi-Fi and the little bit of internet the desktop uses: fetching a web page
// over plain HTTP, and asking a time server for the time (SNTP).
//
// DSWiFi runs its network stack in cooperative threads, so the slow parts
// here (looking up names, connecting, reading) run in a thread of their own
// too. The main loop must use cothread_yield_irq(IRQ_VBLANK) instead of
// swiWaitForVBlank() so these threads get a turn. The desktop keeps drawing
// and music keeps playing while a page loads.
//
// Wi-Fi uses the connections saved in the console's own settings (on a DSi,
// the DSi settings too, which can be WPA2).

#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#include <nds.h>
#include <dswifi9.h>

#include "net.h"
#include "web.h"

// ---------------------------------------------------------------- Wi-Fi

static int wifi_inited = 0;
static net_state_t state = NET_OFF;
static char state_msg[40] = "WI-FI OFF";

net_state_t net_state(void) { return state; }

void net_connect(void)
{
    if (state == NET_CONNECTING || state == NET_ONLINE) return;
    if (!wifi_inited) {
        if (!Wifi_InitDefault(INIT_ONLY | WIFI_ATTEMPT_DSI_MODE)) {
            state = NET_FAILED;
            snprintf(state_msg, sizeof(state_msg), "WI-FI WON'T START");
            return;
        }
        wifi_inited = 1;
    }
    Wifi_EnableWifi();
    if (Wifi_GetData(WIFIGETDATA_NUMWFCAPS, 0, NULL) <= 0) {
        state = NET_FAILED;
        snprintf(state_msg, sizeof(state_msg), "NO SAVED WI-FI");
        return;
    }
    Wifi_SetIP(0, 0, 0, 0, 0);      // the saved settings or DHCP decide
    Wifi_AutoConnect();
    state = NET_CONNECTING;
    snprintf(state_msg, sizeof(state_msg), "CONNECTING");
}

net_state_t net_poll(void)
{
    if (state != NET_CONNECTING && state != NET_ONLINE) return state;
    int st = Wifi_AssocStatus();     // also moves the connection along
    if (st == ASSOCSTATUS_ASSOCIATED) {
        if (state != NET_ONLINE) {
            state = NET_ONLINE;
            snprintf(state_msg, sizeof(state_msg), "ONLINE");
        }
    } else if (st == ASSOCSTATUS_CANNOTCONNECT) {
        state = NET_FAILED;
        snprintf(state_msg, sizeof(state_msg), "CAN'T CONNECT");
    } else if (state == NET_ONLINE) {
        state = NET_CONNECTING;      // dropped: DSWiFi tries again
        snprintf(state_msg, sizeof(state_msg), "RECONNECTING");
    } else {
        static const char *const words[] = {
            "DISCONNECTED", "SEARCHING", "AUTHENTICATING", "ASSOCIATING",
            "GETTING ADDRESS", "ONLINE", "CAN'T CONNECT",
        };
        if (st >= 0 && st < (int)(sizeof(words) / sizeof(words[0])))
            snprintf(state_msg, sizeof(state_msg), "%s", words[st]);
    }
    return state;
}

const char *net_state_text(void) { return state_msg; }

void net_off(void)
{
    net_fetch_cancel();
    if (!wifi_inited) return;
    if (state == NET_ONLINE || state == NET_CONNECTING) Wifi_DisconnectAP();
    Wifi_DisableWifi();
    state = NET_OFF;
    snprintf(state_msg, sizeof(state_msg), "WI-FI OFF");
}

// ---------------------------------------------------------------- HTTP

#define URL_MAX NET_URL_MAX

static volatile int fetch_running = 0;
static volatile int fetch_cancel = 0;
static volatile int fetch_result = 0;        // 0 running, >0 HTTP code, <0 error
static volatile u32 fetch_got = 0;
static char fetch_err[40];
static char fetch_url[URL_MAX];
static char final_url[URL_MAX];
static char content_type[48];
static char *buf = NULL;
static u32 buf_max = 0;
static u32 body_off = 0, body_len = 0;
static int sock = -1;

static void set_err(const char *s)
{
    snprintf(fetch_err, sizeof(fetch_err), "%s", s);
}

// Splits "http://host:port/path". Returns 0 if it isn't a plain http URL.
static int split_url(const char *url, char *host, size_t hn, char *port, size_t pn,
                     char *path, size_t pathn)
{
    if (strncmp(url, "http://", 7) != 0) return 0;
    const char *h = url + 7;
    const char *slash = strchr(h, '/');
    size_t hl = slash ? (size_t)(slash - h) : strlen(h);
    if (hl == 0 || hl >= hn) return 0;
    memcpy(host, h, hl);
    host[hl] = 0;
    snprintf(port, pn, "80");
    char *colon = strchr(host, ':');
    if (colon) {
        snprintf(port, pn, "%s", colon + 1);
        *colon = 0;
    }
    snprintf(path, pathn, "%s", slash ? slash : "/");
    return 1;
}

static int header_value(const char *hdr, const char *name, char *out, size_t n)
{
    size_t nl = strlen(name);
    const char *p = hdr;
    while ((p = strchr(p, '\n')) != NULL) {
        p++;
        if (strncasecmp(p, name, nl) == 0 && p[nl] == ':') {
            p += nl + 1;
            while (*p == ' ') p++;
            size_t i = 0;
            while (p[i] && p[i] != '\r' && p[i] != '\n' && i + 1 < n) {
                out[i] = p[i];
                i++;
            }
            out[i] = 0;
            return 1;
        }
    }
    return 0;
}

static void close_sock(void)
{
    if (sock >= 0) {
        shutdown(sock, 0);
        close(sock);
    }
    sock = -1;
}

// One request. Returns the HTTP code, or <0 on error. Sets body_off/len.
static int get_once(const char *url)
{
    char host[128], port[8], path[URL_MAX];
    if (!split_url(url, host, sizeof(host), port, sizeof(port), path, sizeof(path))) {
        set_err("ONLY HTTP:// ADDRESSES");
        return -1;
    }

    struct addrinfo hint, *res = NULL;
    memset(&hint, 0, sizeof(hint));
    hint.ai_family = AF_INET;
    hint.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host, port, &hint, &res) != 0 || !res) {
        set_err("CAN'T FIND THAT SITE");
        return -1;
    }
    if (fetch_cancel) { freeaddrinfo(res); return -2; }

    sock = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (sock < 0) {
        freeaddrinfo(res);
        set_err("NO SOCKET");
        return -1;
    }
    if (connect(sock, res->ai_addr, res->ai_addrlen) != 0) {
        freeaddrinfo(res);
        close_sock();
        set_err("SITE DIDN'T ANSWER");
        return -1;
    }
    freeaddrinfo(res);

    // HTTP/1.0 so the server sends the page plainly and then hangs up
    char req[URL_MAX + 256];
    int n = snprintf(req, sizeof(req),
                     "GET %s HTTP/1.0\r\n"
                     "Host: %s\r\n"
                     "User-Agent: Mozilla/2.0 (compatible; DSi Desktop)\r\n"
                     "Accept: text/html, text/plain, text/gemini, */*\r\n"
                     "Connection: close\r\n\r\n",
                     path, host);
    if (n <= 0 || n >= (int)sizeof(req) || write(sock, req, (size_t)n) != n) {
        close_sock();
        set_err("COULDN'T ASK THE SITE");
        return -1;
    }

    int opt = 1;
    ioctl(sock, FIONBIO, (char *)&opt);

    u32 got = 0;
    int idle = 0;
    while (!fetch_cancel) {
        if (got + 1 >= buf_max) break;               // page is cut short
        int r = read(sock, buf + got, buf_max - 1 - got);
        if (r > 0) {
            got += (u32)r;
            fetch_got = got;
            idle = 0;
        } else if (r == 0) {
            break;                                    // finished
        } else if (errno == EWOULDBLOCK || errno == EAGAIN) {
            if (++idle > 60 * 20) {                   // 20 s with nothing
                if (got == 0) { close_sock(); set_err("SITE IS TOO SLOW"); return -1; }
                break;
            }
            cothread_yield_irq(IRQ_VBLANK);
        } else {
            break;
        }
    }
    close_sock();
    if (fetch_cancel) return -2;
    buf[got] = 0;

    // status line and headers
    char *hend = strstr(buf, "\r\n\r\n");
    int hskip = 4;
    if (!hend) { hend = strstr(buf, "\n\n"); hskip = 2; }
    if (!hend || strncmp(buf, "HTTP/", 5) != 0) {
        set_err("ODD ANSWER FROM SITE");
        return -1;
    }
    int code = 0;
    const char *sp = strchr(buf, ' ');
    if (sp) code = atoi(sp + 1);
    *hend = 0;                                       // headers end here
    if (!header_value(buf, "Content-Type", content_type, sizeof(content_type)))
        snprintf(content_type, sizeof(content_type), "text/html");
    body_off = (u32)(hend - buf) + (u32)hskip;
    body_len = got - body_off;

    if (code >= 300 && code < 400) {
        char loc[URL_MAX];
        if (header_value(buf, "Location", loc, sizeof(loc))) {
            // the caller follows it; keep it in final_url for now
            web_join(final_url, sizeof(final_url), url, loc);
            return code;
        }
    }
    snprintf(final_url, sizeof(final_url), "%s", url);
    return code ? code : -1;
}

static int fetch_thread(void *arg)
{
    (void)arg;
    char url[URL_MAX];
    snprintf(url, sizeof(url), "%s", fetch_url);
    int code = -1;
    for (int hops = 0; hops < 6; hops++) {
        code = get_once(url);
        if (code < 300 || code >= 400) break;
        // a redirect: plain HTTP is followed, HTTPS goes through the reader
        char next[URL_MAX];
        net_route_url(next, sizeof(next), final_url);
        if (strcmp(next, url) == 0) break;
        snprintf(url, sizeof(url), "%s", next);
        code = -1;
        set_err("TOO MANY REDIRECTS");
    }
    if (code == -2) set_err("STOPPED");
    fetch_result = code;
    fetch_running = 0;
    return 0;
}

int net_fetch(const char *url)
{
    if (fetch_running) return -1;
    if (!buf) {
        buf_max = isDSiMode() ? 512 * 1024 : 96 * 1024;
        buf = malloc(buf_max);
        if (!buf) { buf_max = 0; return -1; }
    }
    snprintf(fetch_url, sizeof(fetch_url), "%s", url);
    final_url[0] = 0;
    fetch_err[0] = 0;
    fetch_got = 0;
    body_len = 0;
    fetch_cancel = 0;
    fetch_result = 0;
    fetch_running = 1;
    if (cothread_create(fetch_thread, NULL, 16 * 1024, COTHREAD_DETACHED) < 0) {
        fetch_running = 0;
        fetch_result = -1;
        set_err("NO THREAD");
        return -1;
    }
    return 0;
}

int net_fetch_busy(void) { return fetch_running; }
int net_fetch_result(void) { return fetch_running ? 0 : fetch_result; }
u32 net_fetch_bytes(void) { return fetch_got; }
const char *net_fetch_error(void) { return fetch_err; }
const char *net_final_url(void) { return final_url[0] ? final_url : fetch_url; }
const char *net_content_type(void) { return content_type; }

char *net_body(u32 *len)
{
    if (len) *len = body_len;
    return buf ? buf + body_off : NULL;
}

void net_fetch_cancel(void)
{
    if (!fetch_running) return;
    fetch_cancel = 1;
    // the thread notices at its next read; wait a little for it to finish
    for (int i = 0; i < 120 && fetch_running; i++)
        cothread_yield_irq(IRQ_VBLANK);
}

// ---------------------------------------------------------------- URLs

static void url_encode(char *out, size_t n, const char *s)
{
    size_t o = 0;
    static const char hex[] = "0123456789ABCDEF";
    for (; *s && o + 4 < n; s++) {
        unsigned char c = (unsigned char)*s;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~' || c == '/' || c == ':') {
            out[o++] = (char)c;
        } else if (c == ' ') {
            out[o++] = '+';
        } else {
            out[o++] = '%';
            out[o++] = hex[c >> 4];
            out[o++] = hex[c & 15];
        }
    }
    out[o] = 0;
}

// What the browser actually asks for: http:// stays as it is, https:// goes
// through FrogFind's reader (which fetches the page and sends back plain
// HTML over http), and words that aren't an address become a FrogFind search.
void net_route_url(char *out, size_t n, const char *typed)
{
    while (*typed == ' ') typed++;
    if (strncmp(typed, "http://", 7) == 0) {
        snprintf(out, n, "%s", typed);
    } else if (strncmp(typed, "https://", 8) == 0) {
        char enc[URL_MAX];
        url_encode(enc, sizeof(enc), typed);
        snprintf(out, n, "http://frogfind.com/read.php?a=%s", enc);
    } else if (strchr(typed, '.') && !strchr(typed, ' ')) {
        // looks like "example.com": try it as a plain http site
        snprintf(out, n, "http://%s", typed);
    } else {
        char enc[URL_MAX];
        url_encode(enc, sizeof(enc), typed);
        snprintf(out, n, "http://frogfind.com/?q=%s", enc);
    }
}

// ---------------------------------------------------------------- time (SNTP)

static volatile int ntp_state = 0;   // 0 idle, 1 asking, 2 got it, -1 failed
static volatile time_t ntp_utc = 0;

static int ntp_thread(void *arg)
{
    (void)arg;
    struct addrinfo hint, *res = NULL;
    memset(&hint, 0, sizeof(hint));
    hint.ai_family = AF_INET;
    hint.ai_socktype = SOCK_DGRAM;
    if (getaddrinfo("pool.ntp.org", "123", &hint, &res) != 0 || !res) {
        ntp_state = -1;
        return 0;
    }
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0) { freeaddrinfo(res); ntp_state = -1; return 0; }
    int opt = 1;
    ioctl(s, FIONBIO, (char *)&opt);

    for (int attempt = 0; attempt < 3 && ntp_state == 1; attempt++) {
        u8 pkt[48];
        memset(pkt, 0, sizeof(pkt));
        pkt[0] = 0x23;                       // version 4, client
        sendto(s, pkt, sizeof(pkt), 0, res->ai_addr, res->ai_addrlen);
        for (int t = 0; t < 60 * 3; t++) {   // 3 s per try
            int r = recv(s, pkt, sizeof(pkt), 0);
            if (r >= 48 && (pkt[0] & 7) == 4) {
                u32 secs = (u32)pkt[40] << 24 | (u32)pkt[41] << 16 | (u32)pkt[42] << 8 | pkt[43];
                // seconds since 1900; round using the fraction
                if (pkt[44] & 0x80) secs++;
                ntp_utc = (time_t)(secs - 2208988800u);
                ntp_state = 2;
                break;
            }
            cothread_yield_irq(IRQ_VBLANK);
        }
    }
    close(s);
    freeaddrinfo(res);
    if (ntp_state == 1) ntp_state = -1;
    return 0;
}

int net_time_start(void)
{
    if (ntp_state == 1) return 0;
    ntp_state = 1;
    if (cothread_create(ntp_thread, NULL, 8 * 1024, COTHREAD_DETACHED) < 0) {
        ntp_state = -1;
        return -1;
    }
    return 0;
}

int net_time_result(time_t *utc)
{
    int s = ntp_state;
    if (s == 2) {
        if (utc) *utc = ntp_utc;
        ntp_state = 0;
        return 1;
    }
    if (s == -1) {
        ntp_state = 0;
        return -1;
    }
    return 0;
}
