// SPDX-License-Identifier: MIT
//
// PopPol tips and the usage profile. See tips.h.

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "tips.h"
#include "safefile.h"

// ---------------------------------------------------------------- built-in tips
static const char default_tips[] =
"# PopPol tips. Edit me in Notebook!\n"
"# on: when the tip may show (boot, open WINDOW, play, ask, battery, minute)\n"
"# if: counter or value, then = != < <= > >=, then a number. All must hold.\n"
"# Counters are in profile.txt. Values: battery (0-15), charging, hour, uptime.\n"
"# max: how many times it may show (1 if left out).\n"
"\n"
"@hello\n"
"on: boot\n"
"if: boot.count = 1\n"
"say: Hi, I'm PopPol! Hold Select any time to ask me something.\n"
"\n"
"@spaces\n"
"on: boot\n"
"if: boot.count = 3\n"
"say: Tap SPACES on the bottom screen. Your most used apps and games wait there.\n"
"\n"
"@tips-off\n"
"on: boot\n"
"if: boot.count = 6\n"
"say: Don't want tips? Hold Select and tell me: tips off. My voice: voice off.\n"
"\n"
"@games-fan\n"
"on: boot\n"
"if: play.count >= 5\n"
"say: You like games! Hold Select and say play and a game's name to start it fast.\n"
"\n"
"@notebook\n"
"on: open NOTEBOOK\n"
"if: open.NOTEBOOK = 1\n"
"say: Press SAVE at the bottom to keep a note. Notes go on the SD card.\n"
"\n"
"@drives\n"
"on: open DRIVES\n"
"if: open.DRIVES = 1\n"
"say: To delete a file, hold L on it and drag it onto the Trash.\n"
"\n"
"@shortcuts\n"
"on: open DRIVES\n"
"if: open.DRIVES = 3\n"
"say: Drag a file or folder from Drives onto the desktop to make a shortcut to it.\n"
"\n"
"@arcade\n"
"on: open ARCADE\n"
"if: open.ARCADE = 1\n"
"say: Pick a game, then press PLAY. In a DS game, L+Down+Select then Quit Game comes back here.\n"
"\n"
"@listen\n"
"on: open LISTEN\n"
"if: open.LISTEN = 1\n"
"say: Songs keep playing while you use other apps. Put .wav files in the music folder.\n"
"\n"
"@time\n"
"on: open TIME\n"
"if: open.TIME = 1\n"
"say: Tap ALARMS to set a wake-up. Alarms ring every day.\n"
"\n"
"@web\n"
"on: open WEB\n"
"if: open.WEB = 1\n"
"say: Press ADD to bookmark a page. Words typed in the address bar search the web.\n"
"\n"
"@paint\n"
"on: open PAINT\n"
"if: open.PAINT = 1\n"
"say: Hold L to draw with the cursor, or tap PAD and draw with the stylus.\n"
"\n"
"@ask-lots\n"
"on: ask\n"
"if: ask.count = 10\n"
"say: Ten questions! You can teach me more in _nds/poppol/facts.txt with Notebook.\n"
"\n"
"@battery-low\n"
"on: battery\n"
"if: battery <= 3\n"
"if: charging = 0\n"
"max: 1000\n"
"say: The battery is getting low. Time to plug in the charger!\n"
"\n"
"@late\n"
"on: minute\n"
"if: hour >= 23\n"
"if: uptime >= 10\n"
"max: 3\n"
"say: It's getting late. Want an alarm for the morning? Ask me: set an alarm.\n";

// ---------------------------------------------------------------- profile
#define PROF_MAX 64
#define PROF_KEY 24

static struct { char key[PROF_KEY]; int v; } prof[PROF_MAX];
static int nprof;
static char prof_path[160];          // empty = don't save
static tips_var_fn host_var;

static int prof_find(const char *key)
{
    for (int i = 0; i < nprof; i++)
        if (strcmp(prof[i].key, key) == 0) return i;
    return -1;
}

int prof_get(const char *key)
{
    int i = prof_find(key);
    return i < 0 ? 0 : prof[i].v;
}

static void prof_save(void)
{
    if (!prof_path[0]) return;
    FILE *f = safe_open_w(prof_path);
    if (!f) return;
    fputs("# PopPol's counters. Delete this file to start fresh.\n", f);
    for (int i = 0; i < nprof; i++)
        fprintf(f, "%s=%d\n", prof[i].key, prof[i].v);
    safe_commit(f, prof_path);
}

static void prof_put(const char *key, int v)
{
    int i = prof_find(key);
    if (i < 0) {
        if (nprof >= PROF_MAX) return;
        i = nprof++;
        snprintf(prof[i].key, PROF_KEY, "%s", key);
    }
    prof[i].v = v;
}

void prof_set(const char *key, int v)
{
    prof_put(key, v);
    prof_save();
}

void prof_add(const char *key, int delta)
{
    prof_set(key, prof_get(key) + delta);
}

int tips_on(void)  { return prof_find("tips") < 0 || prof_get("tips") != 0; }
int voice_on(void) { return prof_find("voice") < 0 || prof_get("voice") != 0; }

// ---------------------------------------------------------------- tips
#define TIP_MAX 48
#define TIP_CONDS 4

typedef struct {
    char key[PROF_KEY];
    char op[3];
    int v;
} Cond;

typedef struct {
    char id[PROF_KEY - 4];
    char on[PROF_KEY];
    Cond cond[TIP_CONDS];
    int ncond, max;
    char say[TIP_TEXT_MAX];
} Tip;

static Tip tips[TIP_MAX];
static int ntips;

static char *trim(char *s)
{
    while (*s == ' ' || *s == '\t') s++;
    char *e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n')) *--e = 0;
    return s;
}

static void parse_cond(Tip *t, char *s)
{
    if (t->ncond >= TIP_CONDS) return;
    Cond *c = &t->cond[t->ncond];
    int k = 0;
    while (*s && !strchr("=!<> ", *s) && k < PROF_KEY - 1) c->key[k++] = *s++;
    c->key[k] = 0;
    while (*s == ' ') s++;
    int o = 0;
    while (*s && strchr("=!<>", *s) && o < 2) c->op[o++] = *s++;
    c->op[o] = 0;
    if (!k || !o) return;
    c->v = atoi(s);
    t->ncond++;
}

static void parse(char *text)
{
    ntips = 0;
    Tip *t = NULL;
    char *line = text;
    while (line && *line) {
        char *nl = strchr(line, '\n');
        if (nl) *nl = 0;
        char *s = trim(line);
        if (s[0] == '@') {
            if (ntips < TIP_MAX) {
                t = &tips[ntips++];
                memset(t, 0, sizeof(*t));
                t->max = 1;
                snprintf(t->id, sizeof(t->id), "%s", trim(s + 1));
            } else {
                t = NULL;
            }
        } else if (t && strncmp(s, "on:", 3) == 0) {
            snprintf(t->on, sizeof(t->on), "%s", trim(s + 3));
        } else if (t && strncmp(s, "if:", 3) == 0) {
            parse_cond(t, trim(s + 3));
        } else if (t && strncmp(s, "max:", 4) == 0) {
            t->max = atoi(s + 4);
        } else if (t && strncmp(s, "say:", 4) == 0) {
            snprintf(t->say, sizeof(t->say), "%s", trim(s + 4));
        }
        line = nl ? nl + 1 : NULL;
    }
    // drop entries that can never show
    int n = 0;
    for (int i = 0; i < ntips; i++)
        if (tips[i].on[0] && tips[i].say[0]) tips[n++] = tips[i];
    ntips = n;
}

static char *read_file(const char *path, long maxn)
{
    FILE *f = safe_open_r(path);
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *b = NULL;
    if (n > 0 && n < maxn) {
        b = malloc((size_t)n + 1);
        if (b && fread(b, 1, (size_t)n, f) == (size_t)n) {
            b[n] = 0;
        } else {
            free(b);
            b = NULL;
        }
    }
    fclose(f);
    return b;
}

void tips_init(const char *dir, tips_var_fn var)
{
    host_var = var;
    nprof = 0;
    prof_path[0] = 0;
    char *text = NULL;
    if (dir) {
        char path[160];
        snprintf(prof_path, sizeof(prof_path), "%sprofile.txt", dir);
        char *p = read_file(prof_path, 8 * 1024);
        if (p) {
            char *line = p;
            while (line && *line) {
                char *nl = strchr(line, '\n');
                if (nl) *nl = 0;
                char *s = trim(line);
                char *eq = strchr(s, '=');
                if (s[0] != '#' && eq && eq > s) {
                    *eq = 0;
                    prof_put(trim(s), atoi(eq + 1));
                }
                line = nl ? nl + 1 : NULL;
            }
            free(p);
        }
        snprintf(path, sizeof(path), "%stips.txt", dir);
        text = read_file(path, 32 * 1024);
        if (!text) {
            // first run: write the built-in tips so they can be edited
            // (pp_init has already made the folder)
            FILE *w = safe_open_w(path);
            if (w) {
                fwrite(default_tips, 1, sizeof(default_tips) - 1, w);
                safe_commit(w, path);
            }
        }
    }
    if (text) {
        parse(text);
        free(text);
    }
    if (!ntips) {
        char *b = malloc(sizeof(default_tips));
        if (!b) return;
        memcpy(b, default_tips, sizeof(default_tips));
        parse(b);
        free(b);
    }
}

static int value_of(const char *key)
{
    int v;
    if (host_var && host_var(key, &v)) return v;
    return prof_get(key);
}

static int holds(const Cond *c)
{
    int a = value_of(c->key), b = c->v;
    if (!strcmp(c->op, "=") || !strcmp(c->op, "==")) return a == b;
    if (!strcmp(c->op, "!=")) return a != b;
    if (!strcmp(c->op, "<")) return a < b;
    if (!strcmp(c->op, "<=")) return a <= b;
    if (!strcmp(c->op, ">")) return a > b;
    if (!strcmp(c->op, ">=")) return a >= b;
    return 0;
}

static int same_event(const char *a, const char *b)
{
    for (; *a && *b; a++, b++)
        if (toupper((unsigned char)*a) != toupper((unsigned char)*b)) return 0;
    return *a == *b;
}

const char *tips_event(const char *event)
{
    if (!tips_on()) return NULL;
    for (int i = 0; i < ntips; i++) {
        Tip *t = &tips[i];
        if (!same_event(t->on, event)) continue;
        char key[PROF_KEY];
        snprintf(key, sizeof(key), "tip.%s", t->id);
        if (prof_get(key) >= t->max) continue;
        int ok = 1;
        for (int c = 0; c < t->ncond && ok; c++) ok = holds(&t->cond[c]);
        if (!ok) continue;
        prof_add(key, 1);
        return t->say;
    }
    return NULL;
}
