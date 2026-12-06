// SPDX-License-Identifier: MIT
//
// PopPol, stage 1: fact file, rules and typo fixing. See poppol.h.

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "poppol.h"

// ---------------------------------------------------------------- built-in facts
// Written to facts.txt the first time, so it can be edited in Notebook.
static const char default_facts[] =
"# PopPol facts. Edit me in Notebook!\n"
"# Each entry starts with @name. ask: lines are ways people ask, split by |.\n"
"# say: is the exact answer. do: is an action PopPol asks about first.\n"
"# {app} is any app name, {game} is any game in Arcade.\n"
"# {time} and {date} are filled in when PopPol answers.\n"
"\n"
"@open-app\n"
"ask: open {app} | start {app} | launch {app} | go to {app} | show {app} | {app}\n"
"do: open {app}\n"
"confirm: Open {app}?\n"
"\n"
"@play-game\n"
"ask: play {game} | start {game} | launch {game} | run {game} | {game}\n"
"do: play {game}\n"
"confirm: Play {game}?\n"
"\n"
"@music-toggle\n"
"ask: play music | pause music | stop music | resume music | pause the song | play pause\n"
"do: music toggle\n"
"confirm: Play or pause the music?\n"
"\n"
"@music-next\n"
"ask: next song | skip song | skip this song | next track\n"
"do: music next\n"
"confirm: Skip to the next song?\n"
"\n"
"@new-note\n"
"ask: new note | write a note | start a note | make a note\n"
"do: new note\n"
"confirm: Start a new note?\n"
"\n"
"@save-note\n"
"ask: save a note | save my note | how to save | where are notes saved\n"
"say: Press SAVE at the bottom of Notebook, or pick FILE then SAVE NOTE. Notes go on the SD card as note1.txt, note2.txt and so on.\n"
"\n"
"@delete-file\n"
"ask: delete a note | delete a file | remove a file | throw away a note | trash a file | how do i delete\n"
"say: Open Drives, hold L on the file and drag it onto the Trash, then press DELETE. It can't be undone.\n"
"\n"
"@cursor\n"
"ask: move the cursor | move the pointer | cursor | mouse | trackpad | how do i click\n"
"say: Move the cursor with the d-pad, or tap PAD and slide the stylus. L clicks. Click twice quickly to open things.\n"
"\n"
"@keyboard\n"
"ask: how do i type | keyboard | capital letters | caps lock\n"
"say: Tap KEYS on the bottom screen to type. SHIFT once gives one capital, twice gives caps lock.\n"
"\n"
"@select\n"
"ask: what does select do | select button | switch keyboard and trackpad\n"
"say: Tap Select to switch between KEYS and PAD. Hold Select to call me.\n"
"\n"
"@music-help\n"
"ask: how do i add music | add songs | where do songs go | no songs found | music not showing\n"
"say: Copy .wav songs into a folder called music on the SD card, then open Listen and press REFRESH. Music keeps playing in other apps.\n"
"\n"
"@games-help\n"
"ask: how do i add games | add a game | where do games go | no games found\n"
"say: Put .nds files in roms/nds, nds, games or the top of the SD card, then open Arcade and press REFRESH.\n"
"\n"
"@play-help\n"
"ask: play a game | want to play a game | play something | how do i play a game | how do i use arcade\n"
"say: Open Arcade, pick a game, then press PLAY. Or tell me: play and the game's name.\n"
"\n"
"@alarm-help\n"
"ask: set an alarm | how do i set an alarm | wake me up | alarm clock\n"
"say: Open Time, tap ALARMS, set the time with - and +, then tap the box to turn it on. Alarms ring every day.\n"
"\n"
"@timer-help\n"
"ask: set a timer | how do i use the timer | countdown | stopwatch\n"
"say: Open Time and tap TIMER or STOPWATCH. Set the time, then tap START.\n"
"\n"
"@what-time\n"
"ask: what time is it | what is the time | time\n"
"say: It's {time}.\n"
"\n"
"@what-date\n"
"ask: what day is it | what is the date | todays date | date\n"
"say: Today is {date}.\n"
"\n"
"@set-clock\n"
"ask: set the clock | change the time | clock is wrong | change the date\n"
"say: Open Settings to set the clock and the date.\n"
"\n"
"@brightness\n"
"ask: brightness | screen brightness | brighter screen | turn the screen down | dim the screen\n"
"say: Open Settings and tap the BRIGHTNESS bar.\n"
"\n"
"@volume\n"
"ask: volume | too loud | too quiet | turn it up | turn it down\n"
"say: Open Settings and tap the VOLUME bar. The DSi's own volume buttons work too.\n"
"\n"
"@paint-help\n"
"ask: how do i draw | save a drawing | change the color | change colour\n"
"say: Open Paint from Utilities. Hold L to draw with the cursor, or tap PAD and draw with the stylus. Drawings save as DRAW1, DRAW2 and so on.\n"
"\n"
"@twilight\n"
"ask: go back to twilight | twilight menu | exit | quit | leave the desktop\n"
"say: Press Start, or pick SPECIAL then BACK TO TWILIGHT.\n"
"\n"
"@shut-down\n"
"ask: turn off | shut down | power off\n"
"say: Pick SPECIAL then SHUT DOWN, or press the power button.\n"
"\n"
"@who\n"
"ask: who are you | what are you | your name | hello | hi | hey\n"
"say: I'm PopPol. Ask me to open an app, start a game, or explain how something works.\n"
"\n"
"@help\n"
"ask: help | what can you do | what can i ask\n"
"say: Try: open Notebook, play and a game's name, set an alarm, or how do I delete a note. Hold Select any time to call me.\n"
"\n"
"@thanks\n"
"ask: thanks | thank you | cool | nice | ok\n"
"say: Any time.\n";

const char *const pp_start_suggestions[PP_NSUGGEST] = {
    "WHAT CAN YOU DO", "SET AN ALARM", "OPEN NOTEBOOK",
};

// ---------------------------------------------------------------- apps
// Words that name an app, and the window title that opens it.
static const struct { const char *word; const char *title; } apps[] = {
    { "drives", "DRIVES" }, { "drive", "DRIVES" }, { "files", "DRIVES" }, { "finder", "DRIVES" },
    { "notebook", "NOTEBOOK" }, { "notes", "NOTEBOOK" }, { "notepad", "NOTEBOOK" },
    { "arcade", "ARCADE" }, { "games", "ARCADE" },
    { "settings", "SETTINGS" }, { "options", "SETTINGS" },
    { "time", "TIME" }, { "clock", "TIME" }, { "alarms", "TIME" }, { "alarm", "TIME" }, { "timer", "TIME" },
    { "listen", "LISTEN" }, { "music", "LISTEN" }, { "songs", "LISTEN" },
    { "utilities", "UTILITIES" }, { "tools", "UTILITIES" },
    { "calculator", "CALCULATOR" }, { "calc", "CALCULATOR" },
    { "paint", "PAINT" },
    { "trash", "TRASH" },
    { "about", "ABOUT" },
};
#define NAPPS ((int)(sizeof(apps) / sizeof(apps[0])))

// Words that carry no meaning for matching.
static const char *const fillers[] = {
    "a", "an", "the", "please", "pls", "plz", "me", "my", "can", "could", "would",
    "will", "you", "u", "i", "do", "does", "how", "to", "is", "it", "its", "of",
    "for", "some", "this", "that", "just", "up", "now", "poppol", "hey",
};
#define NFILLERS ((int)(sizeof(fillers) / sizeof(fillers[0])))

// ---------------------------------------------------------------- entries
#define MAX_ENTRIES 128
#define MAX_ASKS    768
#define MAX_TOK     24
#define TOK_LEN     24
#define MAX_DICT    1200

typedef struct {
    const char *id, *say, *doo, *confirm;
    int ask0, nask;
} Entry;

static Entry entries[MAX_ENTRIES];
static int nentries;
static char *asks[MAX_ASKS];
static int nasks;
static char *text_buf;          // the fact file, parsed in place
static const char *source = "BUILT-IN";
static const pp_host_t *host;

// word list for typo fixing
static const char *dict[MAX_DICT];
static int ndict, ndict_fixed;  // words [0, ndict_fixed) come from facts and apps
static char *game_words;        // game-name words, rebuilt on refresh

static int is_filler(const char *w)
{
    for (int i = 0; i < NFILLERS; i++)
        if (strcmp(w, fillers[i]) == 0) return 1;
    return 0;
}

// lower case; letters, digits and {} kept; apostrophes dropped; the rest
// becomes single spaces. Works in place.
static void normalize(char *s)
{
    char *o = s;
    int space = 1;
    for (char *p = s; *p; p++) {
        char c = (char)tolower((unsigned char)*p);
        if (c == '\'') continue;
        if (isalnum((unsigned char)c) || c == '{' || c == '}') {
            *o++ = c;
            space = 0;
        } else if (!space) {
            *o++ = ' ';
            space = 1;
        }
    }
    if (o > s && o[-1] == ' ') o--;
    *o = 0;
}

typedef struct {
    int n;
    char w[MAX_TOK][TOK_LEN];
} Toks;

static void tokenize(const char *s, Toks *t, int drop_fillers)
{
    t->n = 0;
    while (*s && t->n < MAX_TOK) {
        while (*s == ' ') s++;
        if (!*s) break;
        int len = 0;
        char buf[TOK_LEN];
        while (*s && *s != ' ') {
            if (len < TOK_LEN - 1) buf[len++] = *s;
            s++;
        }
        buf[len] = 0;
        if (drop_fillers && is_filler(buf)) continue;
        strcpy(t->w[t->n++], buf);
    }
}

static int dict_has(const char *w)
{
    for (int i = 0; i < ndict; i++)
        if (strcmp(dict[i], w) == 0) return 1;
    return 0;
}

static void dict_add(const char *w)
{
    if (ndict < MAX_DICT && w[0] && w[0] != '{' && !dict_has(w))
        dict[ndict++] = w;
}

static char *trim(char *s)
{
    while (*s == ' ' || *s == '\t') s++;
    char *e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r')) e--;
    *e = 0;
    return s;
}

// Parse text_buf in place into entries[] and asks[].
static void parse(void)
{
    nentries = 0;
    nasks = 0;
    Entry *cur = NULL;
    char *line = text_buf;
    while (line && *line) {
        char *nl = strchr(line, '\n');
        if (nl) *nl = 0;
        char *l = trim(line);
        if (l[0] == '@' && nentries < MAX_ENTRIES) {
            cur = &entries[nentries++];
            memset(cur, 0, sizeof(*cur));
            cur->id = l + 1;
            cur->ask0 = nasks;
        } else if (cur && strncmp(l, "ask:", 4) == 0) {
            char *p = l + 4;
            while (p && nasks < MAX_ASKS) {
                char *bar = strchr(p, '|');
                if (bar) *bar = 0;
                char *a = trim(p);
                normalize(a);
                if (a[0]) {
                    asks[nasks++] = a;
                    cur->nask++;
                }
                p = bar ? bar + 1 : NULL;
            }
        } else if (cur && strncmp(l, "say:", 4) == 0) {
            cur->say = trim(l + 4);
        } else if (cur && strncmp(l, "do:", 3) == 0) {
            cur->doo = trim(l + 3);
        } else if (cur && strncmp(l, "confirm:", 8) == 0) {
            cur->confirm = trim(l + 8);
        }
        line = nl ? nl + 1 : NULL;
    }
    // drop entries that can neither answer nor act
    int k = 0;
    for (int i = 0; i < nentries; i++)
        if ((entries[i].say || entries[i].doo) && entries[i].nask > 0)
            entries[k++] = entries[i];
    nentries = k;
}

static void build_dict(void)
{
    ndict = 0;
    for (int i = 0; i < NAPPS; i++) dict_add(apps[i].word);
    for (int i = 0; i < nasks; i++) {
        // asks[] are normalized: split on spaces without copying
        const char *s = asks[i];
        while (*s) {
            while (*s == ' ') s++;
            const char *e = s;
            while (*e && *e != ' ') e++;
            if (e > s && s[0] != '{') {
                // store a copy so dict entries are whole strings
                static char store[8192];
                static int used = 0;
                char tmp[TOK_LEN];
                int len = (int)(e - s) < TOK_LEN - 1 ? (int)(e - s) : TOK_LEN - 1;
                memcpy(tmp, s, len);
                tmp[len] = 0;
                if (!dict_has(tmp) && used + len + 1 < (int)sizeof(store)) {
                    memcpy(store + used, tmp, len + 1);
                    dict_add(store + used);
                    used += len + 1;
                }
            }
            s = e;
        }
    }
    ndict_fixed = ndict;
}

void pp_refresh_names(void)
{
    ndict = ndict_fixed;
    free(game_words);
    game_words = NULL;
    if (!host || !host->game_count) return;
    int n = host->game_count();
    size_t total = 1;
    for (int i = 0; i < n; i++) total += strlen(host->game_name(i)) + 1;
    game_words = malloc(total);
    if (!game_words) return;
    char *o = game_words;
    for (int i = 0; i < n; i++) {
        strcpy(o, host->game_name(i));
        normalize(o);
        char *w = o;
        size_t len = strlen(o);
        // split into words, each its own string
        for (size_t j = 0; j <= len; j++) {
            if (o[j] == ' ' || o[j] == 0) {
                o[j] = 0;
                if (strlen(w) >= 3) dict_add(w);
                w = o + j + 1;
            }
        }
        o += len + 1;
    }
}

int pp_init(const pp_host_t *h, const char *dir)
{
    host = h;
    free(text_buf);
    text_buf = NULL;
    source = "BUILT-IN";

    if (dir) {
        char path[160];
        snprintf(path, sizeof(path), "%sfacts.txt", dir);
        FILE *f = fopen(path, "rb");
        if (!f) {
            // first run: write the built-in facts so they can be edited
            char d[160];
            snprintf(d, sizeof(d), "%s", dir);
            size_t dl = strlen(d);
            if (dl > 1 && d[dl - 1] == '/') d[dl - 1] = 0;
            mkdir(d, 0777);
            FILE *w = fopen(path, "wb");
            if (w) {
                fwrite(default_facts, 1, sizeof(default_facts) - 1, w);
                fclose(w);
            }
        } else {
            fseek(f, 0, SEEK_END);
            long n = ftell(f);
            fseek(f, 0, SEEK_SET);
            if (n > 0 && n < 48 * 1024) {
                text_buf = malloc((size_t)n + 1);
                if (text_buf && fread(text_buf, 1, (size_t)n, f) == (size_t)n) {
                    text_buf[n] = 0;
                    source = "SD";
                } else {
                    free(text_buf);
                    text_buf = NULL;
                }
            }
            fclose(f);
        }
    }
    if (text_buf) {
        parse();
        if (nentries == 0) {          // unusable file: fall back
            free(text_buf);
            text_buf = NULL;
        }
    }
    if (!text_buf) {
        text_buf = malloc(sizeof(default_facts));
        if (!text_buf) return 0;
        memcpy(text_buf, default_facts, sizeof(default_facts));
        source = "BUILT-IN";
        parse();
    }
    build_dict();
    pp_refresh_names();
    return nentries;
}

const char *pp_source(void) { return source; }

// ---------------------------------------------------------------- typos

// Edit distance, giving up early once it is over max.
static int lev(const char *a, const char *b, int max)
{
    int la = (int)strlen(a), lb = (int)strlen(b);
    if (la - lb > max || lb - la > max) return max + 1;
    if (la >= TOK_LEN || lb >= TOK_LEN) return max + 1;
    int prev[TOK_LEN + 1], cur[TOK_LEN + 1];
    for (int j = 0; j <= lb; j++) prev[j] = j;
    for (int i = 1; i <= la; i++) {
        cur[0] = i;
        int best = cur[0];
        for (int j = 1; j <= lb; j++) {
            int c = prev[j - 1] + (a[i - 1] != b[j - 1]);
            if (prev[j] + 1 < c) c = prev[j] + 1;
            if (cur[j - 1] + 1 < c) c = cur[j - 1] + 1;
            cur[j] = c;
            if (c < best) best = c;
        }
        if (best > max) return max + 1;
        memcpy(prev, cur, sizeof(int) * (lb + 1));
    }
    return prev[lb];
}

static void fix_token(char *w)
{
    int len = (int)strlen(w);
    if (len < 3 || is_filler(w) || dict_has(w)) return;
    if (isdigit((unsigned char)w[0])) return;
    int max = len <= 4 ? 1 : 2;
    int best = max + 1;
    const char *pick = NULL;
    for (int i = 0; i < ndict; i++) {
        int d = lev(w, dict[i], max);
        if (d < best) {
            best = d;
            pick = dict[i];
            if (d == 1 && max == 1) break;
        }
    }
    if (pick) {
        strncpy(w, pick, TOK_LEN - 1);
        w[TOK_LEN - 1] = 0;
    }
}

void pp_fix_typos(char *words)
{
    Toks t;
    normalize(words);
    tokenize(words, &t, 0);
    words[0] = 0;
    for (int i = 0; i < t.n; i++) {
        fix_token(t.w[i]);
        if (i) strcat(words, " ");
        strcat(words, t.w[i]);
    }
}

// ---------------------------------------------------------------- matching

typedef struct {
    const char *app;      // window title, or NULL
    int app_tok;          // token index it came from
    int game;             // game index, or -1
    unsigned game_toks;   // bit mask of tokens used by the game name
} Slots;

static void find_slots(const Toks *in, Slots *s)
{
    s->app = NULL;
    s->app_tok = -1;
    s->game = -1;
    s->game_toks = 0;
    for (int i = 0; i < in->n && !s->app; i++)
        for (int a = 0; a < NAPPS; a++)
            if (strcmp(in->w[i], apps[a].word) == 0) {
                s->app = apps[a].title;
                s->app_tok = i;
                break;
            }

    if (!host || !host->game_count) return;
    int n = host->game_count();
    int best_hit = 0, best_words = 1;
    for (int g = 0; g < n; g++) {
        char name[96];
        strncpy(name, host->game_name(g), sizeof(name) - 1);
        name[sizeof(name) - 1] = 0;
        normalize(name);
        Toks gt;
        tokenize(name, &gt, 1);
        if (gt.n == 0) continue;
        int hit = 0;
        unsigned mask = 0;
        for (int j = 0; j < gt.n; j++)
            for (int i = 0; i < in->n; i++)
                if (!(mask & (1u << i)) && strcmp(gt.w[j], in->w[i]) == 0) {
                    hit++;
                    mask |= 1u << i;
                    break;
                }
        // at least half the game's words, and more of them than the best so far
        if (hit * 2 >= gt.n && hit > 0 && hit * best_words > best_hit * gt.n) {
            best_hit = hit;
            best_words = gt.n;
            s->game = g;
            s->game_toks = mask;
        }
    }
}

typedef struct {
    int score;     // 0..1000
    int literal;   // literal words matched, for ties
    int nogame;    // matched a {game} slot without finding a game
} Score;

static Score score_ask(const char *ask, const Toks *in, const Slots *s)
{
    Score r = { 0, 0, 0 };
    Toks p;
    tokenize(ask, &p, 1);
    if (p.n == 0 || in->n == 0) return r;

    unsigned used = 0;
    int matched = 0;
    int has_app = 0, has_game = 0;
    for (int j = 0; j < p.n; j++) {
        if (strcmp(p.w[j], "{app}") == 0) has_app = 1;
        else if (strcmp(p.w[j], "{game}") == 0) has_game = 1;
    }
    if (has_app) {
        if (!s->app) return r;
        used |= 1u << s->app_tok;
        matched++;
    }
    if (has_game && s->game >= 0) {
        used |= s->game_toks;
        matched++;
    }
    for (int j = 0; j < p.n; j++) {
        if (p.w[j][0] == '{') continue;
        for (int i = 0; i < in->n; i++)
            if (!(used & (1u << i)) && strcmp(p.w[j], in->w[i]) == 0) {
                used |= 1u << i;
                matched++;
                r.literal++;
                break;
            }
    }
    if (has_game && s->game < 0) {
        // no known game: the leftover words could be one we can't find
        int left = 0;
        for (int i = 0; i < in->n; i++)
            if (!(used & (1u << i))) { left++; used |= 1u << i; }
        if (left == 0 || r.literal == 0) return r;
        r.nogame = 1;              // counts as half a match, below
    }
    int in_used = 0;
    for (int i = 0; i < in->n; i++)
        if (used & (1u << i)) in_used++;
    r.score = (1200 * matched + 600 * r.nogame) / (2 * p.n) + 400 * in_used / in->n;
    return r;
}

static void title_case(char *out, int n, const char *s)
{
    int i = 0, start = 1;
    for (; s[i] && i < n - 1; i++) {
        char c = s[i];
        out[i] = start ? (char)toupper((unsigned char)c) : (char)tolower((unsigned char)c);
        start = (c == ' ');
    }
    out[i] = 0;
}

// Copy src into out, filling in {app}, {game}, {time}, {date}.
static void fill(char *out, int n, const char *src, const Slots *s)
{
    int o = 0;
    while (*src && o < n - 1) {
        if (*src == '{') {
            const char *e = strchr(src, '}');
            if (e) {
                char name[16] = "", val[PP_LINE_MAX] = "";
                int nl = (int)(e - src - 1);
                if (nl > 0 && nl < (int)sizeof(name)) {
                    memcpy(name, src + 1, nl);
                    name[nl] = 0;
                }
                if (strcmp(name, "app") == 0 && s->app)
                    title_case(val, sizeof(val), s->app);
                else if (strcmp(name, "game") == 0 && s->game >= 0 && host)
                    snprintf(val, sizeof(val), "%s", host->game_name(s->game));
                else if (!(host && host->var && host->var(name, val, sizeof(val))))
                    snprintf(val, sizeof(val), "?");
                for (const char *v = val; *v && o < n - 1; v++) out[o++] = *v;
                src = e + 1;
                continue;
            }
        }
        out[o++] = *src++;
    }
    out[o] = 0;
}

static void upper_copy(char *out, int n, const char *s)
{
    int i = 0;
    for (; s[i] && i < n - 1; i++) out[i] = (char)toupper((unsigned char)s[i]);
    out[i] = 0;
}

// A tappable phrase for an entry: its first ask, with slots filled if we can.
static int suggestion_for(const Entry *e, const Slots *s, char *out, int n)
{
    for (int k = 0; k < e->nask; k++) {
        const char *a = asks[e->ask0 + k];
        if (strstr(a, "{game}") && s->game < 0) continue;
        if (strstr(a, "{app}") && !s->app) continue;
        char tmp[PP_LINE_MAX];
        fill(tmp, sizeof(tmp), a, s);
        upper_copy(out, n, tmp);
        return 1;
    }
    return 0;
}

static void do_action(const Entry *e, const Slots *s, pp_reply_t *r)
{
    char d[PP_LINE_MAX];
    snprintf(d, sizeof(d), "%s", e->doo);
    normalize(d);
    r->act = PP_DO_NONE;
    if (strncmp(d, "open ", 5) == 0) {
        const char *what = d + 5;
        if (strcmp(what, "{app}") == 0) {
            if (s->app) snprintf(r->arg, sizeof(r->arg), "%s", s->app);
        } else {
            for (int a = 0; a < NAPPS; a++)
                if (strcmp(what, apps[a].word) == 0)
                    snprintf(r->arg, sizeof(r->arg), "%s", apps[a].title);
        }
        if (r->arg[0]) r->act = PP_DO_OPEN;
    } else if (strcmp(d, "play {game}") == 0 && s->game >= 0) {
        r->act = PP_DO_PLAY;
        r->game = s->game;
    } else if (strcmp(d, "music toggle") == 0) {
        r->act = PP_DO_MUSIC_TOGGLE;
    } else if (strcmp(d, "music next") == 0) {
        r->act = PP_DO_MUSIC_NEXT;
    } else if (strcmp(d, "new note") == 0) {
        r->act = PP_DO_NEW_NOTE;
    }
}

#define SURE   720     // act or answer at or above this score
#define MAYBE  300     // offer suggestions at or above this

void pp_ask(const char *question, pp_reply_t *r)
{
    memset(r, 0, sizeof(*r));
    r->game = -1;

    char q[PP_TEXT_MAX];
    snprintf(q, sizeof(q), "%s", question);
    pp_fix_typos(q);
    Toks in;
    tokenize(q, &in, 1);
    Slots s;
    find_slots(&in, &s);

    // best score for each entry
    int best_e[PP_NSUGGEST + 1] = { -1, -1, -1, -1 };
    Score best_s[PP_NSUGGEST + 1];
    memset(best_s, 0, sizeof(best_s));
    for (int i = 0; i < nentries; i++) {
        Score es = { 0, 0, 0 };
        for (int k = 0; k < entries[i].nask; k++) {
            Score sc = score_ask(asks[entries[i].ask0 + k], &in, &s);
            if (sc.score > es.score || (sc.score == es.score && sc.literal > es.literal))
                es = sc;
        }
        if (es.score == 0) continue;
        // insert into the top list
        for (int t = 0; t <= PP_NSUGGEST; t++) {
            if (best_e[t] < 0 || es.score > best_s[t].score ||
                (es.score == best_s[t].score && es.literal > best_s[t].literal)) {
                for (int u = PP_NSUGGEST; u > t; u--) {
                    best_e[u] = best_e[u - 1];
                    best_s[u] = best_s[u - 1];
                }
                best_e[t] = i;
                best_s[t] = es;
                break;
            }
        }
    }

    if (best_e[0] >= 0 && best_s[0].score >= SURE) {
        const Entry *e = &entries[best_e[0]];
        if (best_s[0].nogame) {
            r->kind = PP_SAY;
            snprintf(r->text, sizeof(r->text),
                     "I can't find that game in Arcade. Put its .nds in roms/nds, then press REFRESH in Arcade.");
            return;
        }
        if (e->doo) {
            do_action(e, &s, r);
            if (r->act != PP_DO_NONE) {
                r->kind = PP_ACT;
                fill(r->text, sizeof(r->text), e->confirm ? e->confirm : "Do it?", &s);
                return;
            }
        }
        if (e->say) {
            r->kind = PP_SAY;
            fill(r->text, sizeof(r->text), e->say, &s);
            return;
        }
    }

    r->kind = PP_UNSURE;
    if (best_e[0] >= 0 && best_s[0].score >= MAYBE) {
        snprintf(r->text, sizeof(r->text), "Not sure I got that. Did you mean one of these?");
        for (int t = 0; t <= PP_NSUGGEST && r->nsuggest < PP_NSUGGEST; t++) {
            if (best_e[t] < 0 || best_s[t].score < MAYBE) break;
            if (suggestion_for(&entries[best_e[t]], &s, r->suggest[r->nsuggest], PP_LINE_MAX))
                r->nsuggest++;
        }
    }
    if (r->nsuggest == 0) {
        snprintf(r->text, sizeof(r->text), "I don't know that one yet. Try one of these.");
        for (int i = 0; i < PP_NSUGGEST; i++)
            snprintf(r->suggest[i], PP_LINE_MAX, "%s", pp_start_suggestions[i]);
        r->nsuggest = PP_NSUGGEST;
    }
}
