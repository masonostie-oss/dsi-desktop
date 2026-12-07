// SPDX-License-Identifier: MIT
//
// File Transfer: a tiny web server on the DSi, so a PC (or phone) on the same
// Wi-Fi can open http://<the DSi's address>/ in a browser to see the SD card,
// download files and send files to it.
//
//   GET  /folder/        a page listing the folder, with an upload box
//   GET  /folder/file    the file itself
//   PUT  /folder/name    a new file (the page's script sends these)
//   MKCOL /folder/name/  a new folder
//
// Nothing is ever deleted or overwritten: a file sent with a name already in
// use gets "NAME (2).EXT". Only the SD card is reachable, never the DSi's own
// memory. One connection at a time, in a cooperative thread like net.c's, so
// the desktop keeps running.

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include <nds.h>
#include <dswifi9.h>

#include "xfer.h"

static volatile int running = 0;      // the thread is alive
static volatile int stop_req = 0;
static char root[16] = "sd:/";        // the card, with its slash
static int lsock = -1;

static volatile xfer_info_t info;

#define BUF_SZ 16384
static char *buf = NULL;              // file data in and out
static char req[4096];                // request line and headers
static char path[512];                // the file on the card

const volatile xfer_info_t *xfer_info(void) { return &info; }
int xfer_running(void) { return running; }

static void say(const char *s)
{
    snprintf((char *)info.last, sizeof(info.last), "%s", s);
    info.changes++;
}

// ---- socket helpers: non-blocking, giving the desktop a turn while waiting

static void pause_a_bit(void) { cothread_yield_irq(IRQ_VBLANK); }

// Read up to n bytes. >0 bytes, 0 closed, -1 error or 20 s of nothing.
static int rd(int s, void *p, int n)
{
    int idle = 0;
    while (!stop_req) {
        int r = recv(s, p, n, 0);
        if (r >= 0) return r;
        if (errno != EWOULDBLOCK && errno != EAGAIN) return -1;
        if (++idle > 60 * 20) return -1;
        pause_a_bit();
    }
    return -1;
}

static int wr(int s, const void *p, int n)
{
    const char *c = p;
    int idle = 0;
    while (n > 0 && !stop_req) {
        int r = send(s, c, n, 0);
        if (r > 0) { c += r; n -= r; idle = 0; continue; }
        if (r < 0 && errno != EWOULDBLOCK && errno != EAGAIN) return -1;
        if (++idle > 60 * 20) return -1;
        pause_a_bit();
    }
    return n == 0 ? 0 : -1;
}

static int wrs(int s, const char *str) { return wr(s, str, (int)strlen(str)); }

static void reply(int s, int code, const char *what, const char *msg)
{
    char h[256];
    snprintf(h, sizeof(h), "HTTP/1.0 %d %s\r\nContent-Type: text/plain\r\nConnection: close\r\n\r\n%s\n",
             code, what, msg);
    wrs(s, h);
}

// ---- paths

static int hexval(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    c = tolower(c);
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

// URL path -> card path. 0 if it tries to leave the card.
static int card_path(const char *url, char *out, size_t n)
{
    char dec[512];
    size_t k = 0;
    for (const char *u = url; *u && *u != '?' && *u != '#' && k + 1 < sizeof(dec); u++) {
        if (*u == '%' && hexval(u[1]) >= 0 && hexval(u[2]) >= 0) {
            dec[k++] = (char)(hexval(u[1]) * 16 + hexval(u[2]));
            u += 2;
        } else {
            dec[k++] = *u;
        }
    }
    dec[k] = 0;
    if (dec[0] != '/') return 0;
    if (strchr(dec, ':') || strchr(dec, '\\')) return 0;
    for (const char *p = dec; (p = strstr(p, "..")) != NULL; p += 2)
        if ((p == dec || p[-1] == '/') && (p[2] == 0 || p[2] == '/')) return 0;
    for (const unsigned char *p = (const unsigned char *)dec; *p; p++)
        if (*p < 32) return 0;
    int r = snprintf(out, n, "%s%s", root, dec + 1);
    return r > 0 && r < (int)n;
}

static int is_dir(const char *p)
{
    struct stat st;
    return stat(p, &st) == 0 && S_ISDIR(st.st_mode);
}

static int exists(const char *p)
{
    struct stat st;
    return stat(p, &st) == 0;
}

// "dir/NAME.EXT" taken? Try "NAME (2).EXT", "NAME (3).EXT"...
static void free_path(char *p, size_t n)
{
    if (!exists(p)) return;
    char base[512], ext[64] = "";
    snprintf(base, sizeof(base), "%s", p);
    char *slash = strrchr(base, '/');
    char *dot = strrchr(base, '.');
    if (dot && (!slash || dot > slash + 1)) {
        snprintf(ext, sizeof(ext), "%s", dot);
        *dot = 0;
    }
    for (int i = 2; i < 1000; i++) {
        snprintf(p, n, "%s (%d)%s", base, i, ext);
        if (!exists(p)) return;
    }
}

static const char *base_name(const char *p)
{
    const char *s = strrchr(p, '/');
    return s ? s + 1 : p;
}

// ---- the folder page

typedef struct { char name[256]; u8 dir; u32 size; } Ent;

static int ent_cmp(const void *a, const void *b)
{
    const Ent *x = a, *y = b;
    if (x->dir != y->dir) return y->dir - x->dir;
    return strcasecmp(x->name, y->name);
}

static void html_esc(char *out, size_t n, const char *s)
{
    size_t k = 0;
    for (; *s && k + 7 < n; s++) {
        const char *e = NULL;
        if (*s == '&') e = "&amp;";
        else if (*s == '<') e = "&lt;";
        else if (*s == '>') e = "&gt;";
        else if (*s == '"') e = "&quot;";
        if (e) { size_t l = strlen(e); memcpy(out + k, e, l); k += l; }
        else out[k++] = *s;
    }
    out[k] = 0;
}

static void url_esc(char *out, size_t n, const char *s)
{
    static const char hex[] = "0123456789ABCDEF";
    size_t k = 0;
    for (const unsigned char *c = (const unsigned char *)s; *c && k + 4 < n; c++) {
        if (isalnum(*c) || strchr("-_.~", *c)) out[k++] = (char)*c;
        else { out[k++] = '%'; out[k++] = hex[*c >> 4]; out[k++] = hex[*c & 15]; }
    }
    out[k] = 0;
}

static const char page_top[] =
    "<!doctype html><html><head><meta charset=utf-8>"
    "<meta name=viewport content='width=device-width,initial-scale=1'>"
    "<title>DSi Desktop</title><style>"
    "body{font:15px/1.4 -apple-system,Segoe UI,Helvetica,sans-serif;background:#f3efe4;color:#111;margin:0}"
    "header{background:#111;color:#f3efe4;padding:10px 16px;font-weight:600}"
    "main{max-width:760px;margin:0 auto;padding:16px}"
    "#drop{border:2px dashed #111;border-radius:8px;padding:18px;text-align:center;background:#fff;margin-bottom:10px}"
    "#drop.on{background:#e3f0ff}"
    "table{width:100%;border-collapse:collapse;background:#fff;border:1px solid #111}"
    "td{padding:6px 10px;border-top:1px solid #ddd}td.s{text-align:right;color:#555;white-space:nowrap}"
    "a{color:#1a56c4;text-decoration:none}a:hover{text-decoration:underline}"
    "button{font:inherit;padding:4px 12px;border:1px solid #111;border-radius:6px;background:#fff;cursor:pointer}"
    "#bar{height:8px;background:#ddd;border-radius:4px;overflow:hidden;margin:6px 0;display:none}"
    "#bar div{height:100%;width:0;background:#2b8a3e}"
    ".p{margin:8px 0 12px;color:#333}"
    "</style></head><body><header>DSi Desktop &middot; File Transfer</header><main>";

static const char page_script[] =
    "<script>"
    "const dir=location.pathname.endsWith('/')?location.pathname:location.pathname+'/';"
    "const st=document.getElementById('st'),bar=document.getElementById('bar'),fill=bar.firstChild;"
    "function put(f){return new Promise((ok,no)=>{const x=new XMLHttpRequest();"
    "x.open('PUT',dir+encodeURIComponent(f.name));"
    "x.upload.onprogress=e=>{if(e.lengthComputable)fill.style.width=(100*e.loaded/e.total)+'%'};"
    "x.onload=()=>x.status<300?ok():no(x.responseText);x.onerror=()=>no('the DSi stopped answering');x.send(f)})}"
    "async function up(fs){bar.style.display='block';let i=0;for(const f of fs){i++;"
    "st.textContent='Sending '+f.name+' ('+i+' of '+fs.length+')...';fill.style.width='0';"
    "try{await put(f)}catch(e){st.textContent='Could not send '+f.name+': '+e;return}}"
    "st.textContent='Done.';location.reload()}"
    "document.getElementById('f').onchange=e=>up([...e.target.files]);"
    "const d=document.getElementById('drop');"
    "d.ondragover=e=>{e.preventDefault();d.className='on'};d.ondragleave=()=>d.className='';"
    "d.ondrop=e=>{e.preventDefault();d.className='';up([...e.dataTransfer.files])};"
    "function mk(){const n=prompt('New folder name');if(!n)return;"
    "fetch(dir+encodeURIComponent(n)+'/',{method:'MKCOL'}).then(r=>r.ok?location.reload():r.text().then(alert))}"
    "</script></main></body></html>";

static void send_folder(int s, const char *url_path, const char *dirpath)
{
    wrs(s, "HTTP/1.0 200 OK\r\nContent-Type: text/html; charset=utf-8\r\n"
           "Cache-Control: no-store\r\nConnection: close\r\n\r\n");
    wrs(s, page_top);
    char t[600], e[600];
    // where we are, as links back up
    char shown[512];
    snprintf(shown, sizeof(shown), "%s", url_path);
    html_esc(e, sizeof(e), shown);
    snprintf(t, sizeof(t), "<p class=p><b>SD card%s</b> &nbsp; ", e);
    wrs(s, t);
    if (strcmp(url_path, "/") != 0) wrs(s, "<a href='../'>&larr; Up one folder</a> &nbsp; ");
    wrs(s, "<button onclick='mk()'>New folder</button></p>"
           "<div id=drop>Drop files here, or <input type=file id=f multiple>"
           "<div id=bar><div></div></div><div id=st></div></div><table>");

    int max = isDSiMode() ? 1024 : 256;
    Ent *ents = malloc(sizeof(Ent) * max);
    int n = 0;
    DIR *d = ents ? opendir(dirpath) : NULL;
    if (d) {
        struct dirent *de;
        while ((de = readdir(d)) && n < max) {
            if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..")) continue;
            if (strlen(de->d_name) >= sizeof(ents[0].name)) continue;
            Ent *x = &ents[n++];
            snprintf(x->name, sizeof(x->name), "%s", de->d_name);
            char full[800];
            snprintf(full, sizeof(full), "%s/%s", dirpath, de->d_name);
            struct stat st;
            x->dir = (de->d_type == DT_DIR);
            x->size = 0;
            if (!x->dir && stat(full, &st) == 0) x->size = (u32)st.st_size;
            if ((n & 15) == 0) pause_a_bit();
        }
        closedir(d);
    }
    qsort(ents, n, sizeof(Ent), ent_cmp);
    if (n == 0) wrs(s, "<tr><td>This folder is empty.</td></tr>");
    for (int i = 0; i < n && !stop_req; i++) {
        char u[800], h[600], sz[24];
        url_esc(u, sizeof(u), ents[i].name);
        html_esc(h, sizeof(h), ents[i].name);
        if (ents[i].dir) sz[0] = 0;
        else if (ents[i].size >= 1024 * 1024) snprintf(sz, sizeof(sz), "%lu.%lu MB",
                     (unsigned long)(ents[i].size >> 20), (unsigned long)((ents[i].size % (1 << 20)) * 10 >> 20));
        else if (ents[i].size >= 1024) snprintf(sz, sizeof(sz), "%lu KB", (unsigned long)(ents[i].size >> 10));
        else snprintf(sz, sizeof(sz), "%lu B", (unsigned long)ents[i].size);
        char row[2100];
        snprintf(row, sizeof(row), "<tr><td>%s<a href='%s%s'%s>%s%s</a></td><td class=s>%s</td></tr>",
                 ents[i].dir ? "&#128193; " : "", u, ents[i].dir ? "/" : "",
                 ents[i].dir ? "" : " download", h, ents[i].dir ? "/" : "", sz);
        if (wrs(s, row) < 0) break;
    }
    free(ents);
    wrs(s, "</table><p class=p>Files you send never replace one that's already here: "
           "a second copy gets a number, like NAME (2).EXT.</p>");
    wrs(s, page_script);
}

static const char *mime_of(const char *p)
{
    const char *dot = strrchr(p, '.');
    if (!dot) return "application/octet-stream";
    if (!strcasecmp(dot, ".txt") || !strcasecmp(dot, ".ini") || !strcasecmp(dot, ".cfg")) return "text/plain; charset=utf-8";
    if (!strcasecmp(dot, ".bmp")) return "image/bmp";
    if (!strcasecmp(dot, ".png")) return "image/png";
    if (!strcasecmp(dot, ".jpg") || !strcasecmp(dot, ".jpeg")) return "image/jpeg";
    if (!strcasecmp(dot, ".wav")) return "audio/wav";
    return "application/octet-stream";
}

static void send_file(int s, const char *p)
{
    FILE *f = fopen(p, "rb");
    if (!f) { reply(s, 404, "Not Found", "That file isn't on the card."); return; }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    char h[256];
    snprintf(h, sizeof(h), "HTTP/1.0 200 OK\r\nContent-Type: %s\r\nContent-Length: %ld\r\nConnection: close\r\n\r\n",
             mime_of(p), size);
    if (wrs(s, h) < 0) { fclose(f); return; }
    snprintf((char *)info.name, sizeof(info.name), "%s", base_name(p));
    info.dir = XFER_SENDING;
    info.total = (u32)size;
    info.done = 0;
    info.changes++;
    long left = size;
    while (left > 0 && !stop_req) {
        int n = (int)fread(buf, 1, BUF_SZ, f);
        if (n <= 0) break;
        if (wr(s, buf, n) < 0) break;
        left -= n;
        info.done += (u32)n;
        cothread_yield();
    }
    fclose(f);
    info.dir = XFER_IDLE;
    char m[96];
    if (left == 0) { info.files_out++; snprintf(m, sizeof(m), "SENT %s", base_name(p)); }
    else snprintf(m, sizeof(m), "STOPPED SENDING %s", base_name(p));
    say(m);
}

// The body of a PUT: `have` bytes of it are already in `extra`.
static void receive_file(int s, const char *p, long len, const char *extra, int have)
{
    char to[512];
    snprintf(to, sizeof(to), "%s", p);
    char parent[512];
    snprintf(parent, sizeof(parent), "%s", to);
    char *sl = strrchr(parent, '/');
    if (sl) *sl = 0;
    if (!sl || !is_dir(parent)) { reply(s, 404, "Not Found", "That folder isn't on the card."); return; }
    if (len < 0) { reply(s, 411, "Length Required", "Send the size first."); return; }
    free_path(to, sizeof(to));
    FILE *f = fopen(to, "wb");
    if (!f) { reply(s, 500, "Error", "Couldn't make the file. Is the card locked or full?"); return; }
    snprintf((char *)info.name, sizeof(info.name), "%s", base_name(to));
    info.dir = XFER_RECEIVING;
    info.total = (u32)len;
    info.done = 0;
    info.changes++;
    long left = len;
    int ok = 1;
    if (have > 0) {
        int n = have > left ? (int)left : have;
        if (fwrite(extra, 1, n, f) != (size_t)n) ok = 0;
        left -= n;
        info.done += (u32)n;
    }
    while (ok && left > 0 && !stop_req) {
        int want = left > BUF_SZ ? BUF_SZ : (int)left;
        int r = rd(s, buf, want);
        if (r <= 0) { ok = 0; break; }
        if (fwrite(buf, 1, r, f) != (size_t)r) { ok = 0; break; }
        left -= r;
        info.done += (u32)r;
    }
    if (fclose(f) != 0) ok = 0;
    info.dir = XFER_IDLE;
    char m[96];
    if (ok && left == 0) {
        info.files_in++;
        info.card_changed++;
        snprintf(m, sizeof(m), "GOT %s", base_name(to));
        say(m);
        char body[600];
        snprintf(body, sizeof(body), "Saved as %s", base_name(to));
        reply(s, 201, "Created", body);
    } else {
        unlink(to);                    // half a file is no use to anyone
        snprintf(m, sizeof(m), "%s DIDN'T ARRIVE", base_name(to));
        say(m);
        reply(s, 500, "Error", "The file didn't arrive whole, so it wasn't kept. Is the card full?");
    }
}

static void handle(int s)
{
    int opt = 1;
    ioctl(s, FIONBIO, (char *)&opt);
    int got = 0;
    char *end = NULL;
    while (got < (int)sizeof(req) - 1) {
        int r = rd(s, req + got, (int)sizeof(req) - 1 - got);
        if (r <= 0) return;
        got += r;
        req[got] = 0;
        if ((end = strstr(req, "\r\n\r\n")) != NULL) break;
    }
    if (!end) { reply(s, 431, "Too Large", "Request too large."); return; }
    *end = 0;
    char *body = end + 4;
    int have = got - (int)(body - req);

    char method[12] = "", url[512] = "";
    if (sscanf(req, "%11s %511s", method, url) != 2) { reply(s, 400, "Bad Request", "?"); return; }
    long len = -1;
    for (char *h = strstr(req, "\r\n"); h; h = strstr(h + 2, "\r\n"))
        if (!strncasecmp(h + 2, "Content-Length:", 15)) len = atol(h + 17);

    if (!card_path(url, path, sizeof(path))) { reply(s, 403, "Forbidden", "Only the SD card can be reached."); return; }
    size_t pl = strlen(path);
    int trailing = pl > 0 && path[pl - 1] == '/';

    if (!strcmp(method, "GET") || !strcmp(method, "HEAD")) {
        char dp[512];
        snprintf(dp, sizeof(dp), "%s", path);
        if (trailing && pl > strlen(root)) dp[pl - 1] = 0;
        if (trailing || is_dir(dp)) {
            if (!is_dir(dp) && strcmp(path, root) != 0) { reply(s, 404, "Not Found", "No such folder."); return; }
            if (!trailing) {        // send the browser to the address with the slash
                char h[700];
                snprintf(h, sizeof(h), "HTTP/1.0 301 Moved\r\nLocation: %s/\r\nConnection: close\r\n\r\n", url);
                wrs(s, h);
                return;
            }
            say("YOUR PC IS LOOKING");
            send_folder(s, url, dp);
        } else {
            send_file(s, path);
        }
    } else if (!strcmp(method, "PUT")) {
        if (trailing) { reply(s, 400, "Bad Request", "Pick a file to send."); return; }
        receive_file(s, path, len, body, have);
    } else if (!strcmp(method, "MKCOL")) {
        if (trailing) path[pl - 1] = 0;
        if (exists(path)) { reply(s, 409, "Exists", "There's already something with that name."); return; }
        if (mkdir(path, 0777) != 0) { reply(s, 500, "Error", "Couldn't make the folder."); return; }
        info.card_changed++;
        char m[96];
        snprintf(m, sizeof(m), "NEW FOLDER %s", base_name(path));
        say(m);
        reply(s, 201, "Created", "OK");
    } else {
        reply(s, 405, "Not Allowed", "Not something the DSi does.");
    }
}

static int server_thread(void *arg)
{
    (void)arg;
    while (!stop_req) {
        struct sockaddr_in from;
        socklen_t fl = sizeof(from);
        int c = accept(lsock, (struct sockaddr *)&from, &fl);
        if (c < 0) { pause_a_bit(); continue; }
        info.clients++;
        handle(c);
        shutdown(c, 0);
        close(c);
    }
    close(lsock);
    lsock = -1;
    running = 0;
    return 0;
}

int xfer_start(const char *card_root)
{
    if (running) return 0;
    if (!buf) buf = malloc(BUF_SZ);
    if (!buf) return -1;
    snprintf(root, sizeof(root), "%s", card_root);
    lsock = socket(AF_INET, SOCK_STREAM, 0);
    if (lsock < 0) return -1;
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons(80);
    a.sin_addr.s_addr = INADDR_ANY;
    if (bind(lsock, (struct sockaddr *)&a, sizeof(a)) != 0 || listen(lsock, 2) != 0) {
        close(lsock);
        lsock = -1;
        return -1;
    }
    int opt = 1;
    ioctl(lsock, FIONBIO, (char *)&opt);
    stop_req = 0;
    running = 1;
    memset((void *)&info, 0, sizeof(info));
    if (cothread_create(server_thread, NULL, 24 * 1024, COTHREAD_DETACHED) < 0) {
        close(lsock);
        lsock = -1;
        running = 0;
        return -1;
    }
    say("READY");
    return 0;
}

void xfer_stop(void)
{
    if (!running) return;
    stop_req = 1;
    for (int i = 0; i < 180 && running; i++)
        cothread_yield_irq(IRQ_VBLANK);
}

u32 xfer_ip(void) { return Wifi_GetIP(); }
