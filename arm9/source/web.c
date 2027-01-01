// SPDX-License-Identifier: MIT
//
// The Web app's page reader: turns HTML (or plain text) into lines of plain
// text that fit the window, remembering which letters belong to which link.
// It reads just enough HTML for simple sites: paragraphs, headings, lists,
// line breaks, preformatted text and links. Scripts, styles and pictures are
// skipped. Letters outside plain ASCII become their closest ASCII look-alike.
//
// Nothing here draws or touches the network.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <nds.h>

#include "web.h"

static char *txt = NULL;        // the page's text, before wrapping
static u16 *att = NULL;         // per letter: link number and style bits
static u32 tmax = 0, tn = 0;

typedef struct { u32 start; u16 len; } Line;
static Line *lines = NULL;
static int nlines = 0, lmax = 0;

static char *link_pool = NULL;  // link addresses, one after the other
static u32 pool_max = 0, pool_n = 0;
static u32 link_off[WEB_MAX_LINKS + 1];
static int nlinks = 0;

static char title[WEB_TITLE_MAX];

static int isalpha_ascii(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '!'; }

static int ensure(void)
{
    if (txt) return 1;
    int q = isDSiMode() ? 1 : 4;      // a DS has a quarter of the memory
    tmax = WEB_TEXT_MAX / (u32)q;
    txt = malloc(tmax);
    att = malloc(tmax * sizeof(u16));
    lmax = WEB_LINES_MAX / q;
    lines = malloc(sizeof(Line) * (size_t)lmax);
    pool_max = WEB_POOL_MAX / (u32)q;
    link_pool = malloc(pool_max);
    if (!txt || !att || !lines || !link_pool) {
        free(txt); free(att); free(lines); free(link_pool);
        txt = NULL;
        return 0;
    }
    return 1;
}

// ---------------------------------------------------------------- output

static u16 cur_attr = 0;
static int pre = 0;             // inside <pre>: keep spaces and line breaks
static int at_line_start = 1;
static int pending_space = 0;
static int blank_lines = 0;     // newlines in a row already written

static void put_raw(char c, u16 a)
{
    if (tn + 1 >= tmax) return;
    txt[tn] = c;
    att[tn] = a;
    tn++;
}

static void newline(void)
{
    if (blank_lines >= 2) return;
    put_raw('\n', 0);
    blank_lines++;
    at_line_start = 1;
    pending_space = 0;
}

// Start a new block: a line break unless we're already at a line start.
static void block(int blank)
{
    if (!at_line_start) newline();
    if (blank && blank_lines < 2 && tn > 0) newline();
}

static void put_char(char c)
{
    if (!pre && (c == ' ' || c == '\t' || c == '\n' || c == '\r')) {
        if (!at_line_start) pending_space = 1;
        return;
    }
    if (pre && c == '\r') return;
    if (pre && c == '\n') {
        put_raw('\n', 0);
        at_line_start = 1;
        blank_lines = 1;
        return;
    }
    if (pre && c == '\t') {
        for (int i = 0; i < 4; i++) put_raw(' ', cur_attr);
        at_line_start = 0;
        return;
    }
    if (pending_space) {
        // a space inside a link or heading counts as part of it, not one before it
        put_raw(' ', (tn && att[tn - 1] == cur_attr) ? cur_attr : 0);
        pending_space = 0;
    }
    put_raw(c, cur_attr);
    at_line_start = 0;
    blank_lines = 0;
}

static void put_str(const char *s)
{
    while (*s) put_char(*s++);
}

// ---------------------------------------------------------------- letters

// Latin-1 letters 0xC0..0xFF without their accents.
static const char latin1[65] =
    "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTs"
    "aaaaaaaceeeeiiiidnooooo/ouuuuyty";

static void put_codepoint(u32 cp)
{
    if (cp < 0x80) { put_char((char)cp); return; }
    if (cp == 0xA0) { put_char(' '); return; }
    if (cp >= 0xC0 && cp <= 0xFF) { put_char(latin1[cp - 0xC0]); return; }
    switch (cp) {
        case 0x2018: case 0x2019: case 0x201A: case 0x2032: case 0xB4: put_char('\''); return;
        case 0x201C: case 0x201D: case 0x201E: case 0x2033: case 0xAB: case 0xBB: put_char('"'); return;
        case 0x2010: case 0x2011: case 0x2012: case 0x2013: case 0x2014: case 0x2015:
        case 0x2212: case 0x2500: put_char('-'); return;
        case 0x2026: put_str("..."); return;
        case 0x2022: case 0xB7: case 0x25CF: case 0x2219: put_char('*'); return;
        case 0xA9: put_str("(C)"); return;
        case 0xAE: put_str("(R)"); return;
        case 0x2122: put_str("TM"); return;
        case 0xB0: put_char('o'); return;
        case 0xD7: put_char('x'); return;
        case 0x2190: case 0x2196: case 0x2199: put_char('<'); return;
        case 0x2192: case 0x2197: case 0x2198: put_char('>'); return;
        case 0x2191: put_char('^'); return;
        case 0x2193: put_char('v'); return;
        case 0x2502: case 0x2503: put_char('|'); return;
        case 0x20AC: put_str("EUR"); return;
        case 0xA3: put_str("GBP"); return;
        case 0x200B: case 0x200C: case 0x200D: case 0xFEFF: case 0xAD: return;
    }
    if (cp >= 0x2500 && cp <= 0x257F) { put_char('+'); return; }   // box drawing
    put_char('?');
}

// Reads one UTF-8 letter at s; returns how many bytes it used.
static int utf8(const unsigned char *s, const unsigned char *end, u32 *cp)
{
    unsigned c = s[0];
    if (c < 0x80) { *cp = c; return 1; }
    int n = (c >= 0xF0) ? 4 : (c >= 0xE0) ? 3 : (c >= 0xC0) ? 2 : 0;
    if (n == 0 || s + n > end) { *cp = c; return 1; }   // Latin-1 byte, most likely
    u32 v = c & (0x3F >> (n - 1));
    for (int i = 1; i < n; i++) {
        if ((s[i] & 0xC0) != 0x80) { *cp = c; return 1; }
        v = v << 6 | (s[i] & 0x3F);
    }
    *cp = v;
    return n;
}

static const struct { const char *name; u16 cp; } entities[] = {
    { "amp", '&' }, { "lt", '<' }, { "gt", '>' }, { "quot", '"' }, { "apos", '\'' },
    { "nbsp", 0xA0 }, { "mdash", 0x2014 }, { "ndash", 0x2013 }, { "hellip", 0x2026 },
    { "rsquo", 0x2019 }, { "lsquo", 0x2018 }, { "rdquo", 0x201D }, { "ldquo", 0x201C },
    { "copy", 0xA9 }, { "reg", 0xAE }, { "trade", 0x2122 }, { "laquo", 0xAB }, { "raquo", 0xBB },
    { "bull", 0x2022 }, { "middot", 0xB7 }, { "deg", 0xB0 }, { "times", 0xD7 },
    { "eacute", 0xE9 }, { "egrave", 0xE8 }, { "aacute", 0xE1 }, { "agrave", 0xE0 },
    { "oacute", 0xF3 }, { "uuml", 0xFC }, { "ouml", 0xF6 }, { "auml", 0xE4 }, { "ntilde", 0xF1 },
    { "ccedil", 0xE7 }, { "iacute", 0xED }, { "uacute", 0xFA }, { "szlig", 0xDF },
    { "larr", 0x2190 }, { "rarr", 0x2192 }, { "uarr", 0x2191 }, { "darr", 0x2193 },
    { "euro", 0x20AC }, { "pound", 0xA3 }, { "shy", 0xAD }, { "zwj", 0x200D },
};

// Decodes "&...;" at s. Returns the bytes used (0 if it isn't one).
static int entity(const char *s, const char *end, u32 *cp)
{
    char name[12];
    int i = 1;
    while (s + i < end && i < 11 && s[i] != ';' && s[i] != '<' && s[i] != ' ') {
        name[i - 1] = s[i];
        i++;
    }
    if (s + i >= end || s[i] != ';') return 0;
    name[i - 1] = 0;
    if (name[0] == '#') {
        *cp = (name[1] == 'x' || name[1] == 'X') ? (u32)strtoul(name + 2, NULL, 16)
                                                 : (u32)strtoul(name + 1, NULL, 10);
        return i + 1;
    }
    for (unsigned k = 0; k < sizeof(entities) / sizeof(entities[0]); k++)
        if (strcmp(name, entities[k].name) == 0) {
            *cp = entities[k].cp;
            return i + 1;
        }
    return 0;
}

// Text with entities and UTF-8 decoded.
static void put_text(const char *s, const char *end)
{
    while (s < end) {
        u32 cp;
        if (*s == '&') {
            int n = entity(s, end, &cp);
            if (n) { put_codepoint(cp); s += n; continue; }
        }
        int n = utf8((const unsigned char *)s, (const unsigned char *)end, &cp);
        put_codepoint(cp);
        s += n;
    }
}

// ---------------------------------------------------------------- tags

static int add_link(const char *url, size_t n)
{
    if (nlinks >= WEB_MAX_LINKS || pool_n + n + 1 > pool_max) return 0;
    link_off[nlinks] = pool_n;
    memcpy(link_pool + pool_n, url, n);
    pool_n += (u32)n;
    link_pool[pool_n++] = 0;
    nlinks++;
    return nlinks;          // numbers start at 1
}

// Finds attribute name="value" inside a tag; returns its length, or -1.
static int tag_attr(const char *tag, const char *tend, const char *name, const char **val)
{
    size_t nl = strlen(name);
    for (const char *p = tag; p + nl < tend; p++) {
        if ((p == tag || p[-1] == ' ' || p[-1] == '\t' || p[-1] == '\n') &&
            strncasecmp(p, name, nl) == 0) {
            const char *q = p + nl;
            while (q < tend && *q == ' ') q++;
            if (q >= tend || *q != '=') continue;
            q++;
            while (q < tend && *q == ' ') q++;
            char quote = (*q == '"' || *q == '\'') ? *q++ : 0;
            const char *v = q;
            while (q < tend && (quote ? *q != quote : (*q != ' ' && *q != '>'))) q++;
            *val = v;
            return (int)(q - v);
        }
    }
    return -1;
}

static int name_is(const char *nm, int nl, const char *want)
{
    return (int)strlen(want) == nl && strncasecmp(nm, want, (size_t)nl) == 0;
}

static int is_heading(const char *nm, int nl)
{
    return nl == 2 && (nm[0] == 'h' || nm[0] == 'H') && nm[1] >= '1' && nm[1] <= '6';
}

static void do_tag(const char *tag, const char *tend, const char *base)
{
    int closing = 0;
    const char *p = tag;
    if (*p == '/') { closing = 1; p++; }
    const char *nm = p;
    while (p < tend && *p != ' ' && *p != '>' && *p != '/' && *p != '\n' && *p != '\t') p++;
    int nl = (int)(p - nm);

    if (name_is(nm, nl, "br")) { put_raw('\n', 0); at_line_start = 1; pending_space = 0; blank_lines = 1; return; }
    if (name_is(nm, nl, "pre")) { block(1); pre = !closing; return; }
    if (is_heading(nm, nl)) {
        block(1);
        if (closing) { cur_attr &= (u16)~WEB_ATTR_HEAD; block(0); }
        else cur_attr |= WEB_ATTR_HEAD;
        return;
    }
    if (name_is(nm, nl, "p") || name_is(nm, nl, "blockquote") || name_is(nm, nl, "table") ||
        name_is(nm, nl, "ul") || name_is(nm, nl, "ol") || name_is(nm, nl, "dl") ||
        name_is(nm, nl, "section") || name_is(nm, nl, "article") || name_is(nm, nl, "header") ||
        name_is(nm, nl, "footer") || name_is(nm, nl, "form") || name_is(nm, nl, "center")) {
        block(1);
        return;
    }
    if (name_is(nm, nl, "div") || name_is(nm, nl, "tr") || name_is(nm, nl, "dt") ||
        name_is(nm, nl, "dd") || name_is(nm, nl, "nav") || name_is(nm, nl, "main") ||
        name_is(nm, nl, "figure") || name_is(nm, nl, "figcaption")) {
        block(0);
        return;
    }
    if (name_is(nm, nl, "li")) {
        block(0);
        if (!closing) { put_str("* "); }
        return;
    }
    if (name_is(nm, nl, "td") || name_is(nm, nl, "th")) {
        if (!closing && !at_line_start) pending_space = 1;
        return;
    }
    if (name_is(nm, nl, "hr")) {
        block(0);
        for (int i = 0; i < 20; i++) put_raw('-', 0);
        blank_lines = 0;
        at_line_start = 0;
        newline();
        return;
    }
    if (name_is(nm, nl, "img")) {
        const char *v;
        int n = tag_attr(p, tend, "alt", &v);
        if (n > 0 && n < 60) {
            put_char('[');
            put_text(v, v + n);
            put_char(']');
        }
        return;
    }
    if (name_is(nm, nl, "a")) {
        if (closing) { cur_attr &= (u16)~WEB_ATTR_LINKMASK; return; }
        const char *v;
        int n = tag_attr(p, tend, "href", &v);
        if (n > 0 && v[0] != '#' && strncasecmp(v, "javascript:", 11) != 0 &&
            strncasecmp(v, "mailto:", 7) != 0) {
            char rel[512], full[512];
            int cut = n < (int)sizeof(rel) - 1 ? n : (int)sizeof(rel) - 1;
            // decode &amp; in the address
            int o = 0;
            for (int i = 0; i < cut; i++) {
                if (v[i] == '&' && strncmp(v + i, "&amp;", 5) == 0) { rel[o++] = '&'; i += 4; }
                else rel[o++] = v[i];
            }
            rel[o] = 0;
            web_join(full, sizeof(full), base, rel);
            int id = add_link(full, strlen(full));
            if (id) cur_attr = (u16)((cur_attr & (u16)~WEB_ATTR_LINKMASK) | (u16)id);
        }
        return;
    }
    if (name_is(nm, nl, "input") && !closing) {
        const char *v;
        int n = tag_attr(p, tend, "type", &v);
        if (n > 0 && (strncasecmp(v, "submit", 6) == 0 || strncasecmp(v, "button", 6) == 0)) {
            n = tag_attr(p, tend, "value", &v);
            if (n > 0 && n < 40) { put_char('['); put_text(v, v + n); put_char(']'); }
        } else if (n < 0 || strncasecmp(v, "text", 4) == 0 || strncasecmp(v, "search", 6) == 0) {
            put_str("[can't type here]");
        }
    }
}

// ---------------------------------------------------------------- wrapping

static void wrap(int cols)
{
    nlines = 0;
    u32 i = 0;
    while (i < tn && nlines < lmax) {
        u32 start = i;
        // skip one leading space on wrapped lines
        u32 end = start;
        u32 last_space = 0;
        int have_space = 0;
        while (end < tn && txt[end] != '\n' && (int)(end - start) < cols) {
            if (txt[end] == ' ') { last_space = end; have_space = 1; }
            end++;
        }
        if (end < tn && txt[end] != '\n' && (int)(end - start) >= cols) {
            // too long: break at the last space if there is one
            if (have_space && last_space > start) {
                lines[nlines].start = start;
                lines[nlines].len = (u16)(last_space - start);
                nlines++;
                i = last_space + 1;
                continue;
            }
        }
        lines[nlines].start = start;
        lines[nlines].len = (u16)(end - start);
        nlines++;
        i = (end < tn && txt[end] == '\n') ? end + 1 : end;
    }
}

// Turn a relative link into a full address, using base as the page it was on.
void web_join(char *out, size_t n, const char *base, const char *rel)
{
    while (*rel == ' ') rel++;
    if (strncmp(rel, "http://", 7) == 0 || strncmp(rel, "https://", 8) == 0 ||
        strncmp(rel, "gemini://", 9) == 0 ||
        // the desktop's own links, on its own pages only
        (strncmp(rel, "about:", 6) == 0 && strncmp(base, "about:", 6) == 0)) {
        snprintf(out, n, "%s", rel);
        return;
    }
    if (strncmp(rel, "//", 2) == 0) {
        snprintf(out, n, "http:%s", rel);
        return;
    }
    // scheme and host of the base
    const char *hs = strstr(base, "://");
    hs = hs ? hs + 3 : base;
    const char *pe = strchr(hs, '/');
    size_t root_len = pe ? (size_t)(pe - base) : strlen(base);
    if (rel[0] == '/') {
        snprintf(out, n, "%.*s%s", (int)root_len, base, rel);
        return;
    }
    // same folder as the base page (ignoring any ?query on the base)
    const char *q = strchr(base, '?');
    size_t bl = q ? (size_t)(q - base) : strlen(base);
    size_t dir = bl;
    while (dir > root_len && base[dir - 1] != '/') dir--;
    if (dir <= root_len) {
        snprintf(out, n, "%.*s/%s", (int)root_len, base, rel);
    } else if (rel[0] == '?') {
        snprintf(out, n, "%.*s%s", (int)bl, base, rel);
    } else {
        snprintf(out, n, "%.*s%s", (int)dir, base, rel);
    }
}

// ---------------------------------------------------------------- public

static void reset(void)
{
    tn = 0;
    nlinks = 0;
    pool_n = 0;
    cur_attr = 0;
    pre = 0;
    at_line_start = 1;
    pending_space = 0;
    blank_lines = 2;          // no blank lines at the very top
    title[0] = 0;
}

int web_parse(const char *src, u32 len, int html, const char *base, int cols)
{
    if (!ensure()) return 0;
    reset();
    const char *s = src, *end = src + len;

    if (!html) {
        pre = 1;
        put_text(s, end);
        wrap(cols);
        return 1;
    }

    while (s < end) {
        if (*s == '<') {
            // comments
            if (end - s >= 4 && strncmp(s, "<!--", 4) == 0) {
                const char *e = strstr(s + 4, "-->");
                s = e ? e + 3 : end;
                continue;
            }
            const char *gt = memchr(s, '>', (size_t)(end - s));
            if (!gt) break;
            const char *tag = s + 1;
            // things whose insides we skip, or keep only as the title
            static const char *const skip[] = { "script", "style", "head", "noscript", "svg", "select", "textarea" };
            int skipped = 0;
            for (unsigned k = 0; k < sizeof(skip) / sizeof(skip[0]); k++) {
                size_t kl = strlen(skip[k]);
                if (strncasecmp(tag, skip[k], kl) == 0 && (tag[kl] == '>' || tag[kl] == ' ' || tag[kl] == '\n')) {
                    // <head> may hold the title, so look for it first
                    char close[16];
                    snprintf(close, sizeof(close), "</%s", skip[k]);
                    const char *e = gt;
                    while (e < end && strncasecmp(e, close, strlen(close)) != 0) e++;
                    if (k == 2) {
                        const char *t = gt;
                        while (t < e && strncasecmp(t, "<title", 6) != 0) t++;
                        if (t < e) {
                            const char *tg = memchr(t, '>', (size_t)(e - t));
                            const char *te = tg;
                            while (te && te < e && strncasecmp(te, "</title", 7) != 0) te++;
                            if (tg && te && te > tg) {
                                size_t n = (size_t)(te - tg - 1);
                                if (n >= sizeof(title)) n = sizeof(title) - 1;
                                memcpy(title, tg + 1, n);
                                title[n] = 0;
                            }
                        }
                    }
                    const char *ce = (e < end) ? memchr(e, '>', (size_t)(end - e)) : NULL;
                    s = ce ? ce + 1 : end;
                    skipped = 1;
                    break;
                }
            }
            if (skipped) continue;
            if (strncasecmp(tag, "title", 5) == 0 && tag[5] == '>') {
                const char *te = gt;
                while (te < end && strncasecmp(te, "</title", 7) != 0) te++;
                size_t n = (size_t)(te - gt - 1);
                if (n >= sizeof(title)) n = sizeof(title) - 1;
                memcpy(title, gt + 1, n);
                title[n] = 0;
                const char *ce = (te < end) ? memchr(te, '>', (size_t)(end - te)) : NULL;
                s = ce ? ce + 1 : end;
                continue;
            }
            if (tag < gt && (isalpha_ascii(*tag) || *tag == '/'))
                do_tag(tag, gt, base);
            s = gt + 1;
            continue;
        }
        const char *lt = memchr(s, '<', (size_t)(end - s));
        if (!lt) lt = end;
        put_text(s, lt);
        s = lt;
    }
    // tidy the title: entities decoded, no line breaks or runs of spaces
    char *w = title;
    int sp = 1;
    for (char *r = title; *r; r++) {
        char c = (*r == '\n' || *r == '\r' || *r == '\t') ? ' ' : *r;
        u32 cp;
        int n;
        if (c == '&' && (n = entity(r, r + strlen(r), &cp)) > 0) {
            c = (cp < 0x80) ? (char)cp : (cp >= 0xC0 && cp <= 0xFF) ? latin1[cp - 0xC0] : ' ';
            r += n - 1;
        } else if ((unsigned char)c >= 0x80) {
            c = '?';
        }
        if (c == ' ' && sp) continue;
        sp = (c == ' ');
        *w++ = c;
    }
    *w = 0;
    wrap(cols);
    return 1;
}

int web_line_count(void) { return nlines; }

const char *web_line(int i, int *len, const u16 **attr)
{
    if (i < 0 || i >= nlines) { *len = 0; *attr = NULL; return ""; }
    *len = lines[i].len;
    *attr = att + lines[i].start;
    return txt + lines[i].start;
}

const char *web_link(int id)
{
    if (id < 1 || id > nlinks) return NULL;
    return link_pool + link_off[id - 1];
}

const char *web_title(void) { return title; }
