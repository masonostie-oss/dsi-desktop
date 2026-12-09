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
// the DSi settings too, which can be WPA2), and networks added in the
// desktop's Settings > Wi-Fi, which are kept on the SD card.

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
#include "safefile.h"
#include "web.h"

// ---------------------------------------------------------------- Wi-Fi

static int wifi_inited = 0;
static net_state_t state = NET_OFF;
static char state_msg[40] = "WI-FI OFF";

net_state_t net_state(void) { return state; }

// ---- networks the desktop remembers itself (Settings > Wi-Fi), kept on the
// SD card as "name<TAB>password" lines, newest first. The console's own saved
// networks are used as well. Nothing is ever written to the console.
static struct { char ssid[33]; char key[NET_KEY_MAX + 1]; } saved[NET_SAVED_MAX];
static int nsaved = 0;
static char saved_path[96];

void net_saved_load(const char *path)
{
    snprintf(saved_path, sizeof(saved_path), "%s", path ? path : "");
    nsaved = 0;
    if (!saved_path[0]) return;
    FILE *f = safe_open_r(saved_path);
    if (!f) return;
    char line[128];
    while (nsaved < NET_SAVED_MAX && fgets(line, sizeof(line), f)) {
        if (line[0] == '#') continue;
        line[strcspn(line, "\r\n")] = 0;
        char *tab = strchr(line, '\t');
        if (!tab || tab == line) continue;
        *tab = 0;
        snprintf(saved[nsaved].ssid, sizeof(saved[nsaved].ssid), "%.32s", line);
        snprintf(saved[nsaved].key, sizeof(saved[nsaved].key), "%.64s", tab + 1);
        nsaved++;
    }
    fclose(f);
}

static void saved_write(void)
{
    if (!saved_path[0]) return;
    FILE *f = safe_open_w(saved_path);
    if (!f) return;
    fputs("# Wi-Fi networks added in dsi-desktop's Settings: name<TAB>password\n", f);
    for (int i = 0; i < nsaved; i++) fprintf(f, "%s\t%s\n", saved[i].ssid, saved[i].key);
    safe_commit(f, saved_path);
}

static int saved_find(const char *ssid)
{
    for (int i = 0; i < nsaved; i++)
        if (strcmp(saved[i].ssid, ssid) == 0) return i;
    return -1;
}

static void saved_add(const char *ssid, const char *key)
{
    int i = saved_find(ssid);
    if (i < 0) i = nsaved < NET_SAVED_MAX ? nsaved++ : NET_SAVED_MAX - 1;
    for (; i > 0; i--) saved[i] = saved[i - 1];     // newest first
    snprintf(saved[0].ssid, sizeof(saved[0].ssid), "%s", ssid);
    snprintf(saved[0].key, sizeof(saved[0].key), "%s", key ? key : "");
    saved_write();
}

void net_forget(const char *ssid)
{
    int i = saved_find(ssid);
    if (i < 0) return;
    for (; i < nsaved - 1; i++) saved[i] = saved[i + 1];
    nsaved--;
    saved_write();
}

int net_is_saved(const char *ssid) { return saved_find(ssid) >= 0; }

// ---- connecting
// 1: scanning for a remembered network, 2: joining one
static int phase = 0, phase_frames = 0;
static int join_new = 0;                 // typed in Settings: remember once it works
static char join_ssid[33], join_key[NET_KEY_MAX + 1];

static int wifi_start(void)
{
    if (!wifi_inited) {
        if (!Wifi_InitDefault(INIT_ONLY | WIFI_ATTEMPT_DSI_MODE)) {
            state = NET_FAILED;
            snprintf(state_msg, sizeof(state_msg), "WI-FI WON'T START");
            return 0;
        }
        wifi_inited = 1;
    }
    Wifi_EnableWifi();
    return 1;
}

static int is_hex(const char *k, size_t n)
{
    for (size_t i = 0; i < n; i++)
        if (!((k[i] >= '0' && k[i] <= '9') || ((k[i] | 32) >= 'a' && (k[i] | 32) <= 'f'))) return 0;
    return 1;
}

// Connect to this access point with this password ("" for none). A WEP key
// typed as 10 or 26 hex digits is turned into its 5 or 13 bytes.
static void join_ap(Wifi_AccessPoint *ap, const char *key)
{
    size_t n = strlen(key);
    u8 wep[16];
    Wifi_SetIP(0, 0, 0, 0, 0);
    if (n == 0) {
        Wifi_ConnectSecureAP(ap, NULL, 0);
    } else if (ap->security_type == AP_SECURITY_WEP && (n == 10 || n == 26) && is_hex(key, n)) {
        for (size_t i = 0; i < n / 2; i++) {
            char hx[3] = { key[2 * i], key[2 * i + 1], 0 };
            wep[i] = (u8)strtol(hx, NULL, 16);
        }
        Wifi_ConnectSecureAP(ap, wep, n / 2);
    } else {
        Wifi_ConnectSecureAP(ap, key, n);
    }
    snprintf(join_ssid, sizeof(join_ssid), "%s", ap->ssid);
    phase = 2;
    state = NET_CONNECTING;
    snprintf(state_msg, sizeof(state_msg), "JOINING %.24s", ap->ssid);
}

// The strongest access point in range with this name, or -1.
static int find_ap(const char *ssid, Wifi_AccessPoint *out)
{
    int n = Wifi_GetNumAP(), best = -1;
    Wifi_AccessPoint ap;
    for (int i = 0; i < n; i++) {
        if (Wifi_GetAPData(i, &ap) != WIFI_RETURN_OK) continue;
        if (!(ap.flags & WFLAG_APDATA_ACTIVE) || strcmp(ap.ssid, ssid) != 0) continue;
        if (best < 0 || ap.rssi > out->rssi) { *out = ap; best = i; }
    }
    return best;
}

void net_connect(void)
{
    if (state == NET_CONNECTING || state == NET_ONLINE) return;
    if (!wifi_start()) return;
    join_new = 0;
    if (nsaved == 0) {
        // only the console's own networks: let DSWiFi pick one, as before
        if (Wifi_GetData(WIFIGETDATA_NUMWFCAPS, 0, NULL) <= 0) {
            state = NET_FAILED;
            snprintf(state_msg, sizeof(state_msg), "NO SAVED WI-FI");
            return;
        }
        Wifi_SetIP(0, 0, 0, 0, 0);
        Wifi_AutoConnect();
        phase = 2;
        state = NET_CONNECTING;
        snprintf(state_msg, sizeof(state_msg), "CONNECTING");
        return;
    }
    Wifi_ScanMode();                     // look for one we know
    phase = 1;
    phase_frames = 0;
    state = NET_CONNECTING;
    snprintf(state_msg, sizeof(state_msg), "LOOKING FOR WI-FI");
}

void net_scan_start(void)
{
    if (!wifi_start()) return;
    if (state == NET_ONLINE || state == NET_CONNECTING) Wifi_DisconnectAP();
    net_fetch_cancel();
    Wifi_ScanMode();
    phase = 0;
    join_new = 0;
    state = NET_SCANNING;
    snprintf(state_msg, sizeof(state_msg), "SCANNING");
}

void net_join(const char *ssid, const char *key)
{
    if (!wifi_start()) return;
    if (state == NET_ONLINE || (state == NET_CONNECTING && phase == 2)) Wifi_DisconnectAP();
    Wifi_AccessPoint ap;
    if (find_ap(ssid, &ap) < 0) {
        state = NET_FAILED;
        snprintf(state_msg, sizeof(state_msg), "NOT IN RANGE");
        return;
    }
    if (key) {
        join_new = 1;
        snprintf(join_key, sizeof(join_key), "%s", key);
        join_ap(&ap, key);
    } else if (saved_find(ssid) >= 0) {
        join_new = 0;
        join_ap(&ap, saved[saved_find(ssid)].key);
    } else {
        join_new = 0;                    // one the console already knows
        Wifi_SetIP(0, 0, 0, 0, 0);
        Wifi_ConnectWfcAP(&ap);
        snprintf(join_ssid, sizeof(join_ssid), "%s", ssid);
        phase = 2;
        state = NET_CONNECTING;
        snprintf(state_msg, sizeof(state_msg), "JOINING %.24s", ssid);
    }
}

const char *net_joined_name(void) { return state == NET_ONLINE ? join_ssid : ""; }

int net_scan_list(net_ap_t *out, int max)
{
    if (!wifi_inited) return 0;
    int n = Wifi_GetNumAP(), k = 0;
    Wifi_AccessPoint ap;
    for (int i = 0; i < n; i++) {
        if (Wifi_GetAPData(i, &ap) != WIFI_RETURN_OK) continue;
        if (!(ap.flags & WFLAG_APDATA_ACTIVE) || ap.ssid_len == 0) continue;
        if (ap.flags & WFLAG_APDATA_NINTENDO_TAG) continue;     // other DS consoles
        int j;
        for (j = 0; j < k; j++)
            if (strcmp(out[j].ssid, ap.ssid) == 0) break;
        if (j < k) {                     // the same network on another access point
            if (ap.rssi > out[j].rssi) out[j].rssi = ap.rssi;
            continue;
        }
        if (k >= max) continue;
        snprintf(out[k].ssid, sizeof(out[k].ssid), "%s", ap.ssid);
        out[k].rssi = ap.rssi;
        out[k].security = (u8)ap.security_type;
        out[k].saved = saved_find(ap.ssid) >= 0;
        out[k].in_console = (ap.flags & WFLAG_APDATA_CONFIG_IN_WFC) != 0;
        k++;
    }
    for (int i = 1; i < k; i++)          // strongest first
        for (int j = i; j > 0 && out[j].rssi > out[j - 1].rssi; j--) {
            net_ap_t t = out[j]; out[j] = out[j - 1]; out[j - 1] = t;
        }
    return k;
}

// Every half second while scanning for a remembered network: the first
// remembered one in range wins, then any the console knows. After 8 seconds
// with neither, the console's own choice (if it has any saved).
static void scan_for_known(void)
{
    phase_frames++;
    if (phase_frames % 30 != 0) return;
    Wifi_AccessPoint ap;
    for (int i = 0; i < nsaved; i++)
        if (find_ap(saved[i].ssid, &ap) >= 0) { join_ap(&ap, saved[i].key); return; }
    int n = Wifi_GetNumAP();
    for (int i = 0; i < n; i++) {
        if (Wifi_GetAPData(i, &ap) != WIFI_RETURN_OK) continue;
        if ((ap.flags & WFLAG_APDATA_ACTIVE) && (ap.flags & WFLAG_APDATA_CONFIG_IN_WFC)) {
            Wifi_SetIP(0, 0, 0, 0, 0);
            Wifi_ConnectWfcAP(&ap);
            snprintf(join_ssid, sizeof(join_ssid), "%s", ap.ssid);
            phase = 2;
            snprintf(state_msg, sizeof(state_msg), "JOINING %.24s", ap.ssid);
            return;
        }
    }
    if (phase_frames >= 8 * 60) {
        if (Wifi_GetData(WIFIGETDATA_NUMWFCAPS, 0, NULL) > 0) {
            Wifi_SetIP(0, 0, 0, 0, 0);
            Wifi_AutoConnect();
            join_ssid[0] = 0;
            phase = 2;
            snprintf(state_msg, sizeof(state_msg), "CONNECTING");
        } else {
            state = NET_FAILED;
            snprintf(state_msg, sizeof(state_msg), "NO KNOWN WI-FI NEARBY");
        }
    }
}

net_state_t net_poll(void)
{
    if (state != NET_CONNECTING && state != NET_ONLINE) return state;
    if (phase == 1) {
        scan_for_known();
        return state;
    }
    int st = Wifi_AssocStatus();     // also moves the connection along
    if (st == ASSOCSTATUS_ASSOCIATED) {
        if (state != NET_ONLINE) {
            state = NET_ONLINE;
            snprintf(state_msg, sizeof(state_msg), "ONLINE");
            if (join_new) {              // it worked: remember it
                saved_add(join_ssid, join_key);
                join_new = 0;
            }
        }
    } else if (st == ASSOCSTATUS_CANNOTCONNECT) {
        state = NET_FAILED;
        snprintf(state_msg, sizeof(state_msg), join_new ? "CAN'T JOIN. WRONG PASSWORD?" : "CAN'T CONNECT");
        join_new = 0;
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
    phase = 0;
    join_new = 0;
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
