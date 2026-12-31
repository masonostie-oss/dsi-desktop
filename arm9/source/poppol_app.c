// SPDX-License-Identifier: MIT
//
// PopPol's window and tips on screen (his rules are poppol.c, his brain ppm.arm.c).

#include "desktop.h"

static void pp_say(const char *s);
static void pp_set_start_suggestions(void);
static void pp_show_reply(const char *q);

int menu_clock_x = W - 60;   // where the menu-bar clock starts

// Stage 1: rules only. poppol.c matches what you type against the fact file
// (sd:/_nds/poppol/facts.txt); this part draws the PopPol window on the top
// screen and the POPPOL tab on the bottom one, and does the actions after a
// Yes. Open it from the menu bar icon, VIEW > POPPOL, or by holding Select.

#define PP_IN_MAX   60

enum { PP_FACE_IDLE, PP_FACE_HAPPY, PP_FACE_UNSURE, PP_FACE_THINK };

static char pp_in[PP_IN_MAX + 1];       // what is being typed
static char pp_asked[PP_IN_MAX + 1];    // the last question
static pp_reply_t pp_rep;               // the last answer
static int pp_has_reply = 0;
static char pp_game[ARC_PATH_LEN];   // the game PopPol asked about
int pp_pending = 0;              // an action waits for Yes / No
static int pp_shown = 0;                // letters of the answer shown so far
static int pp_face = PP_FACE_IDLE;
static int pp_ready = 0;
static char pp_sugg[PP_NSUGGEST][PP_LINE_MAX];
static int pp_nsugg = 0;

// ---- past chats: kept in memory for the CHATS view, and appended to
// sd:/_nds/poppol/chats/YYYY-MM-DD.txt so they can be read in Notebook
#define PP_HIST 24
typedef struct {
    char time[6];
    char q[PP_IN_MAX + 1];
    char a[PP_TEXT_MAX];
} PPChat;
static PPChat pp_hist[PP_HIST];
static int pp_nhist = 0;          // total ever added (ring index = n % PP_HIST)
int pp_view = 0;           // 0 = talk, 1 = CHATS
int pp_chat_scroll = 0;    // lines up from the newest

// ---- the talk light: a DSi light that is on while PopPol is talking.
// Which one is kept in profile.txt as light=0 (off), 1 (wireless), 2 (camera),
// 3 (power, blinks). Ask PopPol "light wifi" and so on to change it.
#define IPC_CMD_LED 0x02000000u
static int pp_light_on = 0;

static int pp_game_count(void) { return ngames; }
static const char *pp_game_name(int i) { return (i >= 0 && i < ngames) ? games[i].name : ""; }

// ---- what PopPol knows about you, from his first-run questions
// (sd:/_nds/poppol/owner.txt, key=value). Nothing is built in: every DSi
// starts with a blank PopPol that asks.
enum { ME_NAME, ME_COLOR, ME_GAME, ME_MUSIC, ME_FOOD, ME_PET, ME_FUN, ME_N };
static const char *const me_keys[ME_N] = { "name", "color", "game", "music", "food", "pet", "fun" };
static const char *const me_questions[ME_N] = {
    "What should I call you?",
    "What's your favorite color?",
    "What's your favorite game?",
    "What music or band do you like most?",
    "What's your favorite food?",
    "Do you have a pet? Type its name, or no.",
    "What do you like doing for fun?",
};

static char me_val[ME_N][ME_LEN];
static int me_loaded = 0, me_file = 0;     // me_file: owner.txt exists
static int wiz_step = -1;                  // the question being asked, -1 = none
static int wiz_offered = 0;                // asked once this session already
static int wiz_just_started = 0;

static void me_path(char *out, size_t n)
{
    find_card_root();
    snprintf(out, n, "%s_nds/poppol/owner.txt", card_root);
}

static void me_load(void)
{
    me_loaded = 1;
    me_file = 0;
    memset(me_val, 0, sizeof(me_val));
    if (!sd_ok) return;
    char p[64], line[96];
    me_path(p, sizeof(p));
    FILE *f = safe_open_r(p);
    if (!f) return;
    me_file = 1;
    while (fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\r\n")] = 0;
        char *eq = strchr(line, '=');
        if (!eq || line[0] == '#') continue;
        *eq = 0;
        for (int i = 0; i < ME_N; i++)
            if (!strcmp(line, me_keys[i])) clip_copy(me_val[i], ME_LEN, eq + 1, ME_LEN - 1);
    }
    fclose(f);
}

static void me_save(void)
{
    if (!sd_ok) return;
    char p[64];
    me_path(p, sizeof(p));
    FILE *f = safe_open_w(p);
    if (!f) return;
    fputs("# What PopPol knows about you. Edit or delete this file; say setup to answer again.\n", f);
    for (int i = 0; i < ME_N; i++) fprintf(f, "%s=%s\n", me_keys[i], me_val[i]);
    if (safe_commit(f, p)) me_file = 1;
}

static int me_no_pet(void)
{
    char l[ME_LEN];
    int i = 0;
    for (; me_val[ME_PET][i] && i < ME_LEN - 1; i++) l[i] = (char)tolower((unsigned char)me_val[ME_PET][i]);
    l[i] = 0;
    return !strcmp(l, "no") || !strcmp(l, "none") || !strcmp(l, "nope") || !strncmp(l, "no ", 3);
}

// your name: from the questions, else the DSi's own profile
int me_name(char *out, int n)
{
    if (!me_loaded) me_load();
    if (me_val[ME_NAME][0]) { snprintf(out, n, "%s", me_val[ME_NAME]); return 1; }
    return profile_name_word(out, n);
}

static void me_sentence(int k, char *out, int n)
{
    const char *v = me_val[k];
    if (!v[0]) {
        snprintf(out, n, "You haven't told me that yet. Say setup and I'll ask you.");
        return;
    }
    switch (k) {
        case ME_COLOR: snprintf(out, n, "Your favorite color is %s.", v); break;
        case ME_GAME:  snprintf(out, n, "Your favorite game is %s.", v); break;
        case ME_MUSIC: snprintf(out, n, "You like %s most.", v); break;
        case ME_FOOD:  snprintf(out, n, "Your favorite food is %s.", v); break;
        case ME_PET:
            if (me_no_pet()) snprintf(out, n, "You told me you don't have a pet.");
            else snprintf(out, n, "Your pet is %s!", v);
            break;
        case ME_FUN:   snprintf(out, n, "For fun, you like %s.", v); break;
        default:       snprintf(out, n, "%s", v); break;
    }
}

static int me_var(const char *name, char *out, int n)
{
    if (strncmp(name, "me.", 3) != 0) return 0;
    if (!me_loaded) me_load();
    const char *k = name + 3;
    char nm[ME_LEN];
    if (!strcmp(k, "comma")) {
        if (me_name(nm, sizeof(nm))) snprintf(out, n, ", %s", nm);
        else out[0] = 0;
        return 1;
    }
    if (!strcmp(k, "name")) {
        if (me_val[ME_NAME][0]) snprintf(out, n, "You're %s!", me_val[ME_NAME]);
        else if (me_name(nm, sizeof(nm))) snprintf(out, n, "You're %s! That's the name on this DSi.", nm);
        else snprintf(out, n, "I don't know your name yet. Say setup and I'll ask.");
        return 1;
    }
    if (!strcmp(k, "all")) {
        int o = 0, any = 0;
        out[0] = 0;
        if (me_name(nm, sizeof(nm))) { o += snprintf(out + o, n - o, "You're %s.", nm); any = 1; }
        for (int i = ME_COLOR; i < ME_N && o < n - 1; i++)
            if (me_val[i][0]) {
                char t[96];
                me_sentence(i, t, sizeof(t));
                o += snprintf(out + o, n - o, "%s%s", any ? " " : "", t);
                any = 1;
            }
        if (!any) snprintf(out, n, "Not much yet! Say setup and I'll ask you a few questions.");
        return 1;
    }
    for (int i = ME_COLOR; i < ME_N; i++)
        if (!strcmp(k, me_keys[i])) { me_sentence(i, out, n); return 1; }
    return 0;
}

static void wiz_ask(void)
{
    char t[PP_TEXT_MAX], nm[ME_LEN];
    if (wiz_step == ME_NAME && me_name(nm, sizeof(nm)))
        snprintf(t, sizeof(t), "Question 1 of %d: %s (ENTER keeps %s.)", ME_N, me_questions[0], nm);
    else
        snprintf(t, sizeof(t), "Question %d of %d: %s", wiz_step + 1, ME_N, me_questions[wiz_step]);
    pp_say(t);
    snprintf(pp_sugg[0], PP_LINE_MAX, "SKIP");
    snprintf(pp_sugg[1], PP_LINE_MAX, "STOP QUESTIONS");
    pp_nsugg = 2;
}

static void wiz_start(int first)
{
    if (!me_loaded) me_load();
    wiz_offered = 1;
    wiz_step = 0;
    wiz_just_started = 1;
    if (first) {
        pp_say("Hi, I'm PopPol! Let's get to know each other: 7 quick questions. "
               "Type an answer and press ENTER. ENTER alone skips one.");
        pp_asked[0] = 0;
        snprintf(pp_sugg[0], PP_LINE_MAX, "OK, ASK ME");
        snprintf(pp_sugg[1], PP_LINE_MAX, "NOT NOW");
        pp_nsugg = 2;
        wiz_step = -2;                       // waiting for OK
        return;
    }
    wiz_ask();
}

static void wiz_finish(void)
{
    wiz_step = -1;
    me_save();
    char t[PP_TEXT_MAX], nm[ME_LEN];
    if (me_name(nm, sizeof(nm)))
        snprintf(t, sizeof(t), "Thanks, %s! I'll remember. Ask me what do you know about me, "
                 "or say setup to change your answers.", nm);
    else
        snprintf(t, sizeof(t), "Thanks! I'll remember. Ask me what do you know about me, "
                 "or say setup to change your answers.");
    pp_say(t);
    pp_set_start_suggestions();
}

// An answer typed (or tapped) while PopPol asks his questions.
static void wiz_answer(const char *q)
{
    char a[ME_LEN];
    while (*q == ' ') q++;
    clip_copy(a, sizeof(a), q, ME_LEN - 1);
    size_t n = strlen(a);
    while (n && (a[n - 1] == ' ' || a[n - 1] == '.' || a[n - 1] == '!')) a[--n] = 0;
    char l[ME_LEN];
    for (size_t i = 0; i <= n; i++) l[i] = (char)tolower((unsigned char)a[i]);
    snprintf(pp_asked, sizeof(pp_asked), "%s", a);
    if (wiz_step == -2) {                    // the first-run offer
        if (!strcmp(l, "not now") || !strcmp(l, "no") || !strcmp(l, "later")) {
            wiz_step = -1;
            me_save();                       // don't ask again; setup still works
            pp_say("Okay! Say setup whenever you like.");
            pp_set_start_suggestions();
            return;
        }
        wiz_step = 0;
        wiz_ask();
        return;
    }
    if (!strcmp(l, "stop questions") || !strcmp(l, "stop") || !strcmp(l, "cancel")) {
        wiz_finish();
        return;
    }
    if (n && strcmp(l, "skip")) clip_copy(me_val[wiz_step], ME_LEN, a, ME_LEN - 1);
    if (++wiz_step >= ME_N) { wiz_finish(); return; }
    wiz_ask();
}

static int pp_var(const char *name, char *out, int n)
{
    if (me_var(name, out, n)) return 1;
    static const char *const days[7] = { "Sunday", "Monday", "Tuesday", "Wednesday",
                                         "Thursday", "Friday", "Saturday" };
    static const char *const months[12] = { "January", "February", "March", "April", "May",
                                            "June", "July", "August", "September", "October",
                                            "November", "December" };
    struct tm t;
    now_tm(&t);
    if (strcmp(name, "time") == 0) {
        fmt_hm(out, (size_t)n, t.tm_hour, t.tm_min);
        return 1;
    }
    if (strcmp(name, "date") == 0) {
        snprintf(out, n, "%s, %s %d", days[t.tm_wday % 7], months[t.tm_mon % 12], t.tm_mday);
        return 1;
    }
    return 0;
}

static const pp_host_t pp_host = { pp_game_count, pp_game_name, pp_var };

// ---- PopPol's tips: a speech bubble at the bottom of the top screen that
// slides in, stays a few seconds and slides away. A click on it closes it.
#define TIP_SHOW   (60 * 7)       // frames on screen
#define TIP_SLIDE  10
#define TIP_GAP    (60 * 20)      // quiet time between two tips
static char tip_text[TIP_TEXT_MAX] = "";
static char tip_wait[TIP_TEXT_MAX] = "";
static int tip_start = -10000, tip_wait_from = 0, tip_wait_until = 0;
static int tip_word_at = 0;       // next word to bip as it appears

static u32 tip_battery = 15;
static int tip_low = 0;           // the battery is low right now

static int tips_var(const char *name, int *v)
{
    struct tm t;
    if (strcmp(name, "battery") == 0) { *v = (int)(tip_battery & BATTERY_LEVEL_MASK); return 1; }
    if (strcmp(name, "charging") == 0) { *v = (tip_battery & BATTERY_CHARGER_CONNECTED) ? 1 : 0; return 1; }
    if (strcmp(name, "hour") == 0) { now_tm(&t); *v = t.tm_hour; return 1; }
    if (strcmp(name, "uptime") == 0) { *v = frame / 3600; return 1; }
    return 0;
}

// Queue a tip to show after delay frames (if nothing is in the way by then).
void tip_offer(const char *text, int delay)
{
    if (!text || !text[0]) return;
    snprintf(tip_wait, sizeof(tip_wait), "%s", text);
    tip_wait_from = frame + delay;
    tip_wait_until = frame + delay + 60 * 15;
}

void tip_note_open(const char *title)
{
    char key[32], ev[32];
    snprintf(key, sizeof(key), "open.%s", title);
    snprintf(ev, sizeof(ev), "open %s", title);
    prof_add(key, 1);
    tip_offer(tips_event(ev), 30);
}

static int tip_visible(void) { return tip_text[0] && frame - tip_start < TIP_SHOW; }

static void pp_set_start_suggestions(void)
{
    for (int i = 0; i < PP_NSUGGEST; i++)
        snprintf(pp_sugg[i], PP_LINE_MAX, "%s", pp_start_suggestions[i]);
    pp_nsugg = PP_NSUGGEST;
}

// ---- PopPol's brain (DSi mode only). When the rules aren't sure, a small
// ternary model reads the question and names the fact entry ("@id") that
// answers it; the answer itself still comes from the fact file. The work is
// spread over frames so music and the cursor keep going.
static PModel pb_model;
static int pb_ok = 0;                   // a brain is loaded
static const char *pb_from = "OFF";     // "SD", "BUILT-IN" or "OFF"
static int pb_first_id = 0;             // first "@" word
int pb_busy = 0;
static int pb_ids[PPM_MAXCTX];
static int pb_n, pb_pos, pb_op;
static int pb_frames;                   // frames the last answer took
static char pb_q[PP_IN_MAX + 1];
static pp_reply_t pb_rules;             // what the rules said, if the brain can't help

static int brain_take(const u8 *buf, u32 len)
{
    if (ppm_load(&pb_model, buf, len)) return 0;
    pb_first_id = -1;
    for (int i = 0; i < pb_model.V; i++)
        if (pb_model.words[i][0] == '@') { pb_first_id = i; break; }
    // an old talking model (PopPol Lab) has no @ words: not a router
    if (pb_first_id < 0 || ppm_find(&pb_model, "@dont-know") < 0) return 0;
    return 1;
}

static void brain_setup(void)
{
    pb_ok = 0;
    pb_from = "OFF";
    if (!isDSiMode()) return;           // DS mode: 4 MB and half the speed; rules only
    if (sd_ok) {
        // a newer brain from the training kit, if one was copied in
        char path[64];
        snprintf(path, sizeof(path), "%s_nds/poppol/brain.ppm", card_root);
        FILE *f = fopen(path, "rb");
        if (f) {
            fseek(f, 0, SEEK_END);
            long n = ftell(f);
            fseek(f, 0, SEEK_SET);
            u8 *b = (n > 40 && n < 2 * 1024 * 1024) ? memalign(32, n) : NULL;
            if (b && fread(b, 1, n, f) == (size_t)n && brain_take(b, (u32)n)) {
                pb_ok = 1;
                pb_from = "SD";
            } else {
                free(b);
            }
            fclose(f);
        }
    }
    if (!pb_ok && brain_take(poppol_brain_bin, poppol_brain_bin_size)) {
        pb_ok = 1;
        pb_from = "BUILT-IN";
    }
}

// What he settled on for the last few questions, so asking again is instant.
static struct { u32 q; int pick; } pb_kept[16];
static int pb_kept_at = 0, pb_known = -1;
static u32 pb_sum = 0;

static int brain_start(const char *q)
{
    if (!pb_ok || pb_busy) return 0;
    snprintf(pb_q, sizeof(pb_q), "%s", q);
    char fixed[PP_TEXT_MAX];
    snprintf(fixed, sizeof(fixed), "%s", q);
    pp_fix_typos(fixed);
    pb_n = ppm_encode_question(&pb_model, fixed, pb_ids, PPM_MAXCTX - 1, NULL, 0);
    if (pb_n < 2) return 0;
    pb_sum = sum_of(pb_ids, (size_t)pb_n * sizeof(pb_ids[0]));
    pb_known = -1;
    for (int i = 0; i < 16; i++)
        if (pb_kept[i].q == pb_sum && pb_kept[i].pick > 0) pb_known = pb_kept[i].pick;
    pb_pos = 0;
    pb_op = 0;
    pb_frames = 0;
    ppm_begin(&pb_model, pb_ids[0], 0, pb_n == 1);
    pb_busy = 1;
    return 1;
}

// Runs the brain for about half a frame, or most of one while he is in front.
// Returns the entry it picked once done, or -1 while still thinking.
int brain_tick(void)
{
    if (!pb_busy) return -1;
    pb_frames++;
    if (pb_known > 0) { pb_busy = 0; return pb_known; }
    Window *fw = front_win();
    int room = fw && is_poppol(fw) ? 200 : 140;      // of the 263 lines in a frame
    int v0 = REG_VCOUNT, ops = ppm_ops(&pb_model);
    for (;;) {
        ppm_op(&pb_model, pb_op);
        if (++pb_op == ops) {
            pb_op = 0;
            if (++pb_pos == pb_n) {
                pb_busy = 0;
                const s32 *lg = ppm_logits();
                int best = -1;
                for (int i = pb_first_id; i < pb_model.V; i++) {
                    if (pb_model.words[i][0] != '@') continue;
                    if (best < 0 || lg[i] > lg[best]) best = i;
                }
                if (best > 0) {
                    pb_kept[pb_kept_at].q = pb_sum;
                    pb_kept[pb_kept_at].pick = best;
                    pb_kept_at = (pb_kept_at + 1) & 15;
                }
                return best;
            }
            ppm_begin(&pb_model, pb_ids[pb_pos], pb_pos, pb_pos == pb_n - 1);
        }
        int used = REG_VCOUNT - v0;
        if (used < 0) used += 263;
        if (used > room) return -1;
    }
}

void pp_setup(void)
{
    char dir[40];
    if (sd_ok) {
        find_card_root();
        snprintf(dir, sizeof(dir), "%s_nds/poppol/", card_root);
    }
    pp_init(&pp_host, sd_ok ? dir : NULL);
    brain_setup();
    tips_init(sd_ok ? dir : NULL, tips_var);
    pp_set_start_suggestions();
    pp_ready = 1;
}

void pp_open(void)
{
    if (!pp_ready) pp_setup();
    // called while a tip shows: start from that tip, so it can be read again
    if (tip_visible() && !pp_has_reply) {
        pp_say(tip_text);
        pp_asked[0] = 0;
        tip_start = frame - TIP_SHOW + TIP_SLIDE;    // and tuck the bubble away
    }
    // PopPol knows the games in Arcade, so make sure the list is read
    if (sd_ok && !arc_scanned) {
        arcade_scan();
        pp_refresh_names();
    }
    open_window("POPPOL");
    // the first time PopPol is opened on this card: his get-to-know-you questions
    if (!me_loaded) me_load();
    if (sd_ok && !me_file && !wiz_offered && wiz_step == -1) wiz_start(1);
}

static int pp_light_kind(void)
{
    int v = prof_get("light");
    if (!prof_get("light.set")) v = 1;        // default: the wireless light
    return v < 0 || v > 3 ? 0 : v;
}

// Light on or off (only sends when it changes). The ARM7 does the work.
void pp_light(int on)
{
    int kind = pp_light_kind();
    if (!kind || !isDSiMode()) on = 0;
    if (on == pp_light_on) return;
    pp_light_on = on;
    fifoSendValue32(IPC_CH, IPC_CMD_LED | ((u32)kind << 8) | (u32)(on ? 1 : 0));
}

// Words and marks, counted the way PopPol's model splits text (tokens).
static int pp_tokens(const char *s)
{
    int n = 0;
    while (*s) {
        unsigned char c = (unsigned char)*s;
        if (isalnum(c) || c == '{' || c == '\'' || c == '/' || c == '+' || c == '-') {
            n++;
            while (*s && (isalnum((unsigned char)*s) || strchr("{}'/+-.", *s)) &&
                   !(*s == '.' && !isalpha((unsigned char)s[1])))
                s++;
        } else {
            if (strchr(".,!?:", c)) n++;
            s++;
        }
    }
    return n;
}

static void pp_log(const char *q, const char *a)
{
    struct tm t;
    now_tm(&t);
    PPChat *c = &pp_hist[pp_nhist % PP_HIST];
    snprintf(c->time, sizeof(c->time), "%02d:%02d", t.tm_hour, t.tm_min);
    snprintf(c->q, sizeof(c->q), "%s", q);
    snprintf(c->a, sizeof(c->a), "%s", a);
    pp_nhist++;
    pp_chat_scroll = 0;
    if (!sd_ok) return;
    char dir[64], path[96];
    find_card_root();
    snprintf(dir, sizeof(dir), "%s_nds/poppol/chats", card_root);
    mkdir(dir, 0777);
    snprintf(path, sizeof(path), "%s/%04d-%02d-%02d.txt", dir, t.tm_year + 1900, t.tm_mon + 1,
             t.tm_mday);
    FILE *f = fopen(path, "ab");
    if (!f) return;
    if (q[0]) fprintf(f, "%s you: %s\n", c->time, q);
    fprintf(f, "%s poppol: %s\n", c->time, a);
    fclose(f);
}

// "tips off", "voice on" and so on: switches kept in PopPol's profile.
static int pp_switch(const char *q)
{
    static const struct { const char *ask, *key, *say; int v; } sw[] = {
        { "tips off", "tips", "Okay, no more tips. Say tips on to bring them back.", 0 },
        { "tips on", "tips", "Tips are back on.", 1 },
        { "voice off", "voice", "Okay, I'll talk quietly.", 0 },
        { "voice on", "voice", "Bip bop! My voice is back.", 1 },
        { "light off", "light", "Okay, no light when I talk.", 0 },
        { "light wifi", "light", "I'll light the wireless light when I talk.", 1 },
        { "light camera", "light", "I'll light the camera light when I talk.", 2 },
        { "light power", "light", "I'll blink the power light when I talk.", 3 },
        { "test on", "test", "Okay, I'll show how I found each answer.", 1 },
        { "test off", "test", "Okay, just the answers.", 0 },
    };
    char l[PP_IN_MAX + 1];
    int n = 0;
    for (const char *c = q; *c && n < PP_IN_MAX; c++)
        if (*c != '!' && *c != '.') l[n++] = (char)(*c >= 'A' && *c <= 'Z' ? *c + 32 : *c);
    l[n] = 0;
    if (strcmp(l, "saver off") == 0 || strcmp(l, "saver on") == 0) {
        int on = l[7] == 'n';
        dim_secs = on ? 60 : 0;
        wifi_idle_off = on;
        settings_save();
        pp_say(on ? "Battery saver is on: dim screens after a minute, Wi-Fi off when unused."
                  : "Okay, the screens stay bright and Wi-Fi stays on.");
        pp_face = PP_FACE_HAPPY;
        return 1;
    }
    if (!strcmp(l, "setup") || !strcmp(l, "set up") || !strcmp(l, "get to know me") ||
        !strcmp(l, "ask me your questions") || !strcmp(l, "redo setup")) {
        wiz_start(0);
        return 1;
    }
    // when is my birthday: from the console's own settings
    if (strstr(l, "my birthday")) {
        char nm[ME_LEN], say[120];
        int has = me_name(nm, sizeof(nm));
        if (strstr(l, "birthday")) {
            static const char *const mon[12] = { "January", "February", "March", "April", "May",
                "June", "July", "August", "September", "October", "November", "December" };
            if (!profile_bday_ok())
                snprintf(say, sizeof(say), "Your DSi doesn't know your birthday. Set it in the DSi's System Settings.");
            else if (profile_is_birthday())
                snprintf(say, sizeof(say), "It's today! Happy birthday%s%s!", has ? ", " : "", has ? nm : "");
            else
                snprintf(say, sizeof(say), "Your birthday is %s %d.",
                         mon[PersonalData->birthMonth - 1], PersonalData->birthDay);
        } else if (has) {
            snprintf(say, sizeof(say), "You're %s! That's the name on this DSi.", nm);
        } else {
            snprintf(say, sizeof(say), "This DSi has no name set. Add one in the DSi's System Settings.");
        }
        pp_say(say);
        pp_face = PP_FACE_HAPPY;
        return 1;
    }
    for (unsigned i = 0; i < sizeof(sw) / sizeof(sw[0]); i++)
        if (strcmp(l, sw[i].ask) == 0) {
            prof_set(sw[i].key, sw[i].v);
            if (strcmp(sw[i].key, "light") == 0) prof_set("light.set", 1);
            pp_say(sw[i].say);
            pp_face = PP_FACE_HAPPY;
            return 1;
        }
    return 0;
}

static void pp_submit(const char *q)
{
    if (pb_busy) return;
    if (wiz_step != -1) { wiz_answer(q); pp_in[0] = 0; return; }
    if (!q[0]) return;
    snprintf(pp_asked, sizeof(pp_asked), "%s", q);
    if (pp_switch(q)) {
        pp_set_start_suggestions();
        pp_in[0] = 0;
        return;
    }
    prof_add("ask.count", 1);
    tip_offer(tips_event("ask"), 150);
    pp_ask(q, &pp_rep);
    if (pp_rep.score < PP_BRAIN_BELOW && brain_start(q)) {
        // the rules aren't sure: let the brain read it too (brain_done finishes)
        pb_rules = pp_rep;
        memset(&pp_rep, 0, sizeof(pp_rep));
        pp_view = 0;
        pp_has_reply = 1;
        pp_shown = 0;
        pp_pending = 0;
        pp_face = PP_FACE_THINK;
        pp_in[0] = 0;
        return;
    }
    pp_show_reply(q);
}

// The brain picked entry `best` (a word index), or gave up (-1).
void brain_done(int best)
{
    const char *id = best >= 0 ? pb_model.words[best] + 1 : "dont-know";
    pp_reply_t r = pb_rules;
    if (strcmp(id, "dont-know") != 0 && pp_answer_id(pb_q, id, &r))
        r.score = -1;                  // marks a brain answer in the info line
    else
        r = pb_rules;
    pp_rep = r;
    pp_show_reply(pb_q);
}

static void pp_show_reply(const char *q)
{
    pp_log(q, pp_rep.text);
    pp_view = 0;
    pp_has_reply = 1;
    pp_shown = 0;
    pp_pending = (pp_rep.kind == PP_ACT);
    // hold on to the game itself: its place in the list can change before Yes
    pp_game[0] = 0;
    if (pp_pending && pp_rep.act == PP_DO_PLAY && pp_rep.game >= 0 && pp_rep.game < ngames)
        snprintf(pp_game, sizeof(pp_game), "%s", games[pp_rep.game].path);
    pp_face = (pp_rep.kind == PP_UNSURE) ? PP_FACE_UNSURE : PP_FACE_HAPPY;
    if (pp_rep.kind == PP_UNSURE && pp_rep.nsuggest > 0) {
        for (int i = 0; i < pp_rep.nsuggest; i++)
            snprintf(pp_sugg[i], PP_LINE_MAX, "%s", pp_rep.suggest[i]);
        pp_nsugg = pp_rep.nsuggest;
    } else {
        pp_set_start_suggestions();
    }
    pp_in[0] = 0;
}

static void pp_say(const char *s)
{
    memset(&pp_rep, 0, sizeof(pp_rep));
    pp_rep.kind = PP_SAY;
    snprintf(pp_rep.text, sizeof(pp_rep.text), "%s", s);
    pp_log(pp_asked, s);
    pp_asked[0] = 0;
    pp_view = 0;
    pp_has_reply = 1;
    pp_shown = 0;
    pp_pending = 0;
}

void pp_answer(int yes)
{
    if (!pp_pending) return;
    pp_pending = 0;
    pp_asked[0] = 0;               // the question is already in the chat log
    if (!yes) {
        pp_say("Okay, I won't.");
        return;
    }
    switch (pp_rep.act) {
        case PP_DO_OPEN: {
            const App *t = app_find(pp_rep.arg);
            if (t) {
                pp_say("Done.");
                app_open(t);
            }
            break;
        }
        case PP_DO_PLAY:
            open_window("ARCADE");
            pp_say(arcade_play_path(pp_game) ? "Starting it now. Have fun!"
                                             : "Hmm, it didn't start. Arcade says why.");
            break;
        case PP_DO_MUSIC_TOGGLE:
            listen_toggle();
            pp_say("Done.");
            break;
        case PP_DO_MUSIC_NEXT:
            listen_skip(1);
            pp_say("Next song.");
            break;
        case PP_DO_NEW_NOTE:
            pp_say("Here's a fresh note.");
            note_ask_new();
            break;
        default:
            break;
    }
}

void pp_type(char c)
{
    int n = (int)strlen(pp_in);
    if (c == '\b') {
        if (n > 0) pp_in[n - 1] = 0;
    } else if (c == '\n') {
        pp_submit(pp_in);
    } else if (c >= 32 && c < 127 && n < PP_IN_MAX) {
        pp_in[n] = c;
        pp_in[n + 1] = 0;
    }
}

// One bip for a word. The note comes from the word's letters, so the same
// word always sounds the same, and a question goes up at the end.
static int pp_last_blip = -100;
static void pp_blip_word(const char *w)
{
    if (!voice_on() || frame - pp_last_blip < 3) return;
    pp_last_blip = frame;
    unsigned h = 0;
    int n = 0;
    while (w[n] && w[n] != ' ') h = h * 31 + (unsigned char)w[n++];
    int note = 1 + (int)(h % 5);
    if (n > 0 && w[n - 1] == '?') note = 7;
    else if (n > 0 && (w[n - 1] == '.' || w[n - 1] == '!')) note = 0;
    sound_blip(note);
}

// Advance the word-by-word reveal; returns 1 while it is still going.
int pp_tick(void)
{
    static int quiet_since = 0;
    int len = pp_has_reply ? (int)strlen(pp_rep.text) : 0;
    if (pp_shown >= len) {
        // the talk light stays on a moment after the last word
        if (pp_light_on && frame - quiet_since > 20) pp_light(0);
        return 0;
    }
    quiet_since = frame;
    pp_light(1);
    int before = pp_shown;
    pp_shown += 2;
    if (pp_shown > len) pp_shown = len;
    // PopPol's voice: a bip for each word, its note picked from the word
    for (int i = before; i < pp_shown; i++)
        if (i == 0 || pp_rep.text[i - 1] == ' ') { pp_blip_word(pp_rep.text + i); break; }
    return 1;
}

// PopPol himself: a small robot head with a visor, 24 x 26.
void draw_pp_face(int x, int y, int face, int sc)
{
    rect(x + 11 * sc, y, 2 * sc, 3 * sc, BLACK);                // antenna
    rect(x + 10 * sc, y - 2 * sc, 4 * sc, 2 * sc, BLACK);
    rect(x, y + 3 * sc, 24 * sc, 23 * sc, BLACK);               // head
    rect(x + 1 * sc, y + 4 * sc, 22 * sc, 21 * sc, YELLOW);
    rect(x + 3 * sc, y + 8 * sc, 18 * sc, 8 * sc, BLACK);       // visor
    switch (face) {
        case PP_FACE_HAPPY:                                     // ^ ^
            for (int e = 0; e < 2; e++) {
                int ex = x + (6 + e * 9) * sc, ey = y + 10 * sc;
                rect(ex, ey + 2 * sc, sc, sc, WHITE);
                rect(ex + sc, ey + sc, sc, sc, WHITE);
                rect(ex + 2 * sc, ey, sc, sc, WHITE);
                rect(ex + 3 * sc, ey + sc, sc, sc, WHITE);
                rect(ex + 4 * sc, ey + 2 * sc, sc, sc, WHITE);
            }
            break;
        case PP_FACE_THINK:                                     // eyes look up, a dot runs
            rect(x + 7 * sc, y + 9 * sc, 3 * sc, 2 * sc, WHITE);
            rect(x + 15 * sc, y + 9 * sc, 3 * sc, 2 * sc, WHITE);
            rect(x + (5 + ((frame / 6) % 5) * 3) * sc, y + 14 * sc, 2 * sc, sc, WHITE);
            break;
        case PP_FACE_UNSURE:                                    // one eye up
            rect(x + 6 * sc, y + 9 * sc, 3 * sc, 3 * sc, WHITE);
            rect(x + 15 * sc, y + 12 * sc, 4 * sc, 2 * sc, WHITE);
            break;
        default:                                                // two eyes
            rect(x + 6 * sc, y + 10 * sc, 3 * sc, 4 * sc, WHITE);
            rect(x + 15 * sc, y + 10 * sc, 3 * sc, 4 * sc, WHITE);
            break;
    }
    for (int i = 0; i < 3; i++)                                 // mouth grille
        rect(x + (8 + i * 3) * sc, y + 19 * sc, 2 * sc, 3 * sc, BLACK);
    rect(x + 2 * sc, y + 20 * sc, sc, sc, BLACK);               // bolts
    rect(x + 21 * sc, y + 20 * sc, sc, sc, BLACK);
}

// Word-wrap s (only its first n letters) into lines at most maxw pixels wide.
static int pp_wrap(const char *s, int n, int maxw, char lines[][PP_TEXT_MAX], int maxlines)
{
    int nl = 0, i = 0;
    int slen = (int)strlen(s);
    if (n > slen) n = slen;
    while (i < n && nl < maxlines) {
        while (i < n && s[i] == ' ') i++;
        int start = i, last_fit = -1;
        char buf[PP_TEXT_MAX];
        while (i <= n) {
            int len = i - start;
            if (len >= PP_TEXT_MAX - 1) break;
            memcpy(buf, s + start, len);
            buf[len] = 0;
            if (text_w(buf) > maxw) break;
            if (i == n || s[i] == ' ') last_fit = i;
            if (i == n) break;
            i++;
        }
        if (last_fit < 0) last_fit = (i > start) ? i - 1 : start + 1;   // one long word
        int len = last_fit - start;
        if (len > PP_TEXT_MAX - 1) len = PP_TEXT_MAX - 1;
        memcpy(lines[nl], s + start, len);
        lines[nl][len] = 0;
        nl++;
        i = last_fit;
    }
    return nl;
}

#define PPW_TEXT_X  34
#define PPW_IN_FROM_BOTTOM 25
#define PPW_BTN_FROM_BOTTOM 13
#define PPW_BTN_W   36

// The CHATS view: past questions and answers, newest at the bottom.
static void draw_pp_chats(const Window *wn, int top, int bottom)
{
    int x = wn->x, tw = wn->w - 16;
    int rows = (bottom - top) / 8;
    if (pp_nhist == 0) {
        text(x + 6, top, "NO CHATS YET. ASK ME SOMETHING!", BLACK);
        return;
    }
    // lay out every remembered chat into lines, then show a window of them
    static char lines[96][PP_TEXT_MAX];
    static u8 is_q[96];
    int n = 0;
    int first = pp_nhist > PP_HIST ? pp_nhist - PP_HIST : 0;
    for (int i = first; i < pp_nhist && n < 96; i++) {
        const PPChat *c = &pp_hist[i % PP_HIST];
        char buf[PP_TEXT_MAX + 16];
        char wl[8][PP_TEXT_MAX];
        if (c->q[0]) {
            snprintf(buf, sizeof(buf), "%s YOU: %s", c->time, c->q);
            int k = pp_wrap(buf, (int)strlen(buf), tw, wl, 3);
            for (int j = 0; j < k && n < 96; j++, n++) { strcpy(lines[n], wl[j]); is_q[n] = 1; }
        }
        snprintf(buf, sizeof(buf), "POPPOL: %s", c->a);
        int k = pp_wrap(buf, (int)strlen(buf), tw, wl, 8);
        for (int j = 0; j < k && n < 96; j++, n++) { strcpy(lines[n], wl[j]); is_q[n] = 0; }
    }
    int max_scroll = n > rows ? n - rows : 0;
    if (pp_chat_scroll > max_scroll) pp_chat_scroll = max_scroll;
    if (pp_chat_scroll < 0) pp_chat_scroll = 0;
    int start = n - rows - pp_chat_scroll;
    if (start < 0) start = 0;
    for (int i = 0; i < rows && start + i < n; i++) {
        int y = top + i * 8;
        if (is_q[start + i]) rect(x + 4, y - 1, 2, 7, YELLOW);
        text(x + 8, y, lines[start + i], BLACK);
    }
    if (max_scroll) text(x + wn->w - 30, bottom - 7, "Y/B", BLACK);
}

// The line under an answer: how to skip a question of his, or, after "test
// on", which fact it came from, how sure he was and how many tokens it took.
static int pp_info_line(void) { return wiz_step != -1 || prof_get("test"); }

// The window is as tall as what he says needs, and tall for CHATS.
#define PPW_H     100
#define PPW_H_MAX 150
static int pp_fit(void)                         // 1 = it changed
{
    static int talk_h = 0, info = -1;
    static char fitted[PP_TEXT_MAX];
    int i = find_win("POPPOL");
    if (i < 0) { talk_h = 0; return 0; }
    Window *wn = &wins[i];
    const char *say = pp_has_reply ? pp_rep.text : "";
    if (!talk_h || info != pp_info_line() || strcmp(fitted, say)) {
        info = pp_info_line();
        snprintf(fitted, sizeof(fitted), "%s", say);
        char lines[12][PP_TEXT_MAX], q[PP_IN_MAX + 4];
        int tw = wn->w - PPW_TEXT_X - 6, h = TITLE_H + WT_TAB_H + 5 + PPW_IN_FROM_BOTTOM + (info ? 12 : 3);
        if (say[0] && pp_asked[0]) {
            snprintf(q, sizeof(q), "> %s", pp_asked);
            h += pp_wrap(q, (int)strlen(q), tw, lines, 2) * 8 + 3;
        }
        h += pp_wrap(say, (int)strlen(say), tw, lines, 12) * 8;
        if (h > PPW_H_MAX) h = PPW_H_MAX;
        if (talk_h < PPW_H) talk_h = PPW_H;
        if (h > talk_h) talk_h = h;             // it grows for a long answer, and stays that way
    }
    int was = wn->h;
    wn->h = pp_view == 1 ? PPW_H_MAX : talk_h;
    if (wn->y + wn->h > H) wn->y = H - wn->h;
    return wn->h != was;
}

static const char *const pp_tab_names[2] = { "TALK", "CHATS" };

void draw_poppol_body(const Window *wn)
{
    draw_win_tabs(wn, pp_tab_names, 2, pp_view);
    int x = wn->x, y = wn->y + TITLE_H + WT_TAB_H + 1;
    int iy = wn->y + wn->h - PPW_IN_FROM_BOTTOM;
    int by = wn->y + wn->h - PPW_BTN_FROM_BOTTOM;

    if (pp_view == 1) {
        draw_pp_chats(wn, y + 4, iy - 2);
    } else {
        draw_pp_face(x + 5, y + 6, pp_face, 1);
        int tx = x + PPW_TEXT_X, tw = wn->w - PPW_TEXT_X - 6;
        int ty = y + 4;
        char lines[12][PP_TEXT_MAX];
        if (pp_has_reply) {
            if (pp_asked[0]) {
                char q[PP_IN_MAX + 4];
                snprintf(q, sizeof(q), "> %s", pp_asked);
                int n = pp_wrap(q, (int)strlen(q), tw, lines, 2);
                for (int i = 0; i < n; i++, ty += 8) text(tx, ty, lines[i], BLACK);
                ty += 3;
            }
            int room = (iy - (pp_info_line() ? 12 : 3) - ty) / 8;
            if (room > 12) room = 12;
            if (pb_busy) {
                static const char *const dots[4] = { "Thinking", "Thinking.", "Thinking..", "Thinking..." };
                text(tx, ty, dots[(frame / 10) & 3], BLACK);
            }
            int n = pp_wrap(pp_rep.text, pp_shown, tw, lines, room);
            for (int i = 0; i < n; i++, ty += 8) text(tx, ty, lines[i], BLACK);
            // what's behind the answer: which fact, how sure, how many tokens
            if (pp_info_line() && !pb_busy && pp_shown >= (int)strlen(pp_rep.text)) {
                char info[64];
                int toks = pp_tokens(pp_asked) + pp_tokens(pp_rep.text) + 3;
                if (wiz_step != -1)
                    snprintf(info, sizeof(info), "ENTER ALONE SKIPS - POPPOL TAB TO STOP");
                else if (pp_rep.id[0] && pp_rep.score < 0)
                    snprintf(info, sizeof(info), "@%s  BRAIN %d.%dS  %d/128 TOKENS", pp_rep.id,
                             pb_frames / 60, (pb_frames % 60) / 6, toks);
                else if (pp_rep.id[0])
                    snprintf(info, sizeof(info), "@%s  %d%%  %d/128 TOKENS", pp_rep.id,
                             pp_rep.score / 10, toks);
                else
                    snprintf(info, sizeof(info), "%d/128 TOKENS", toks);
                for (char *c = info; *c; c++) *c = (char)toupper((unsigned char)*c);
                while (text_w(info) > wn->w - 12 && strlen(info) > 4) info[strlen(info) - 1] = 0;
                rect(x + 4, iy - 11, wn->w - 8, 1, BLACK);
                text(x + 6, iy - 8, info, BLACK);
            }
        } else {
            int n = pp_wrap("Hi, I'm PopPol! Type a question on KEYS and press ENTER, "
                            "or tap the POPPOL tab for ideas.", 200, tw, lines, 6);
            for (int i = 0; i < n; i++, ty += 8) text(tx, ty, lines[i], BLACK);
        }
    }

    // what's being typed
    frame_rect(x + 5, iy, wn->w - 10, 11, BLACK);
    char shown[PP_IN_MAX + 3];
    const char *src = pp_in;
    while (text_w(src) > wn->w - 24) src++;        // keep the end in view
    snprintf(shown, sizeof(shown), "%s%s", src, (frame & 16) ? "_" : "");
    text(x + 8, iy + 3, shown, BLACK);

    if (pp_pending) {
        draw_button(x + 5, by, PPW_BTN_W, "YES");
        draw_button(x + 5 + PPW_BTN_W + 4, by, PPW_BTN_W, "NO");
        text(x + 5 + 2 * PPW_BTN_W + 12, by + 2, "A = YES  B = NO", BLACK);
    } else {
        draw_button(x + 5, by, PPW_BTN_W, "ASK");
        draw_button(x + 5 + PPW_BTN_W + 4, by, PPW_BTN_W, "CLEAR");
    }
}

void click_poppol(Window *wn, int cx, int cy)
{
    int x = wn->x, by = wn->y + wn->h - PPW_BTN_FROM_BOTTOM;
    int b0 = in_rect(cx, cy, x + 5, by, PPW_BTN_W, NB_H);
    int b1 = in_rect(cx, cy, x + 5 + PPW_BTN_W + 4, by, PPW_BTN_W, NB_H);
    int t = win_tab_at(wn, 2, cx, cy);
    if (t >= 0) {
        if (t != pp_view) { pp_view = t; pp_chat_scroll = 0; }
        return;
    }
    if (pp_pending) {
        if (b0) pp_answer(1);
        else if (b1) pp_answer(0);
    } else {
        if (b0) pp_submit(pp_in);
        else if (b1) pp_in[0] = 0;
    }
}

// ---- the POPPOL tab on the bottom screen
#define PT_SUG_Y   46
#define PT_SUG_H   24
#define PT_SUG_GAP 4
#define PT_BTN_Y   (PT_SUG_Y + 3 * (PT_SUG_H + PT_SUG_GAP) + 4)
#define PT_BTN_H   26

void big_button(int x, int y, int w, int h, const char *label, int sc)
{
    u8 f = key_fill(label);
    rect(x, y, w, h, BLACK);
    rect(x + 1, y + 1, w - 2, h - 2, f);
    int tw = text_w_s(label, sc);
    if (tw > w - 6 && sc > 1) { sc = 1; tw = text_w_s(label, 1); }
    text_s(x + (w - tw) / 2, y + (h - 5 * sc) / 2, label, key_ink(f), sc);
}

void render_pop_tab(void)
{
    if (!pp_ready) pp_setup();
    draw_pp_face(6, TAB_H + 4, pp_face, 1);
    // the question box
    frame_rect(36, TAB_H + 6, W - 42, 15, BLACK);
    char shown[PP_IN_MAX + 3];
    const char *src = pp_in;
    while (text_w_s(src, 1) > W - 52) src++;
    snprintf(shown, sizeof(shown), "%s_", src);
    if (!pp_in[0]) text(40, TAB_H + 11, "TYPE ON KEYS, OR TAP AN IDEA:", BLACK);
    else text(40, TAB_H + 11, shown, BLACK);

    for (int i = 0; i < pp_nsugg; i++)
        big_button(8, PT_SUG_Y + i * (PT_SUG_H + PT_SUG_GAP), W - 16, PT_SUG_H, pp_sugg[i], 2);

    int bw = (W - 16 - 8) / 3;
    if (pp_pending) {
        big_button(8, PT_BTN_Y, bw * 3 / 2, PT_BTN_H, "YES", 2);
        big_button(8 + bw * 3 / 2 + 8, PT_BTN_Y, W - 24 - bw * 3 / 2, PT_BTN_H, "NO", 2);
    } else {
        big_button(8, PT_BTN_Y, bw, PT_BTN_H, "KEYS", 2);
        big_button(8 + bw + 4, PT_BTN_Y, bw, PT_BTN_H, "ASK", 2);
        big_button(8 + 2 * (bw + 4), PT_BTN_Y, bw, PT_BTN_H, "CLEAR", 2);
    }
    const char *hint = "HOLD SELECT TO CALL POPPOL";
    text(W / 2 - text_w(hint) / 2, H - 9, hint, BLACK);
}

// A tap on the POPPOL tab. Returns the mode to switch to (or the same one).
int pop_tab_touch(int tx, int ty, int mode)
{
    for (int i = 0; i < pp_nsugg; i++)
        if (in_rect(tx, ty, 8, PT_SUG_Y + i * (PT_SUG_H + PT_SUG_GAP), W - 16, PT_SUG_H)) {
            sound_tick();
            char q[PP_LINE_MAX];
            snprintf(q, sizeof(q), "%s", pp_sugg[i]);
            wiz_just_started = 0;
            pp_open();
            if (!wiz_just_started) pp_submit(q);
            return mode;
        }
    int bw = (W - 16 - 8) / 3;
    if (!in_rect(tx, ty, 0, PT_BTN_Y, W, PT_BTN_H)) return mode;
    sound_tick();
    if (pp_pending) {
        pp_answer(tx < 8 + bw * 3 / 2 + 4);
        return mode;
    }
    if (tx < 8 + bw + 2) return MODE_KEYS;
    pp_open();
    if (tx < 8 + 2 * bw + 6) pp_submit(pp_in);
    else pp_in[0] = 0;
    return mode;
}

void draw_pp_menu_icon(void)
{
    // a tiny PopPol head in the menu bar
    int x = PP_ICON_X, y = 1;
    rect(x + 4, y, 2, 1, BLACK);
    rect(x + 1, y + 1, 9, 7, BLACK);
    rect(x + 2, y + 2, 7, 5, YELLOW);
    rect(x + 2, y + 3, 7, 2, BLACK);
    rect(x + 3, y + 3, 1, 1, WHITE);
    rect(x + 7, y + 3, 1, 1, WHITE);
}

void draw_menu_clock(void)
{
    struct tm t;
    now_tm(&t);
    char buf[12];
    fmt_hm(buf, sizeof(buf), t.tm_hour, t.tm_min);
    int x = W - BATT_W - text_w(buf) - 9;
    menu_clock_x = x;
    text(x, 3, buf, BLACK);
    if (any_alarm_on()) {                     // a small bell: an alarm is set
        x -= 9;
        rect(x + 3, 1, 3, 1, BLACK);
        rect(x + 2, 2, 5, 4, BLACK);
        rect(x + 1, 6, 7, 1, BLACK);
        rect(x + 4, 7, 1, 1, BLACK);
    }
    if (xf_state == 2) {                      // arrows: File Transfer is on
        x -= 9;
        rect(x + 2, 1, 1, 7, BLACK); rect(x + 1, 2, 3, 1, BLACK);
        rect(x + 5, 1, 1, 7, BLACK); rect(x + 4, 6, 3, 1, BLACK);
    }
    if (music_state() == MUSIC_PLAYING) {     // a small note: music is on
        x -= 9;
        rect(x + 3, 1, 1, 6, BLACK);
        rect(x + 4, 1, 2, 1, BLACK);
        rect(x + 5, 2, 1, 1, BLACK);
        rect(x + 1, 6, 3, 2, BLACK);
    }
}

// Runs every frame: starts a waiting tip, checks the battery and the clock,
// bips the words in. Returns 1 when the top screen needs redrawing.
int tip_tick(void)
{
    if ((frame % 600) == 300) {                  // the battery, every 10 s
        tip_battery = getBatteryLevel();
        int lvl = (int)(tip_battery & BATTERY_LEVEL_MASK);
        int low = lvl <= 3 && !(tip_battery & BATTERY_CHARGER_CONNECTED);
        // low: PopPol's tip (or a plain warning when tips are off), and a beep;
        // nearly empty: a second warning, whatever the tip settings
        static int tip_crit = 0;
        int crit = lvl <= 1 && !(tip_battery & BATTERY_CHARGER_CONNECTED);
        if (low && !tip_low) {
            const char *t = tips_event("battery");
            tip_offer(t ? t : "The battery is getting low. Time to plug in the charger!", 0);
            sound_beep();
        }
        if (crit && !tip_crit) {
            tip_offer("The battery is almost empty! Save your work and plug in now.", 0);
            sound_beep();
        }
        tip_low = low;
        tip_crit = crit;
    }
    if ((frame % 3600) == 1800) tip_offer(tips_event("minute"), 0);

    if (tip_wait[0] && frame >= tip_wait_from) {
        if (frame > tip_wait_until) {
            tip_wait[0] = 0;                     // waited too long: drop it
        } else if (!confirm_open && !dlg_kind && ring_kind == RING_NONE && menu_open < 0 &&
                   frame - tip_start > TIP_SHOW + TIP_GAP / (tip_low ? 4 : 1)) {
            memcpy(tip_text, tip_wait, sizeof(tip_text));
            tip_wait[0] = 0;
            tip_start = frame;
            tip_word_at = 0;
        }
    }
    if (!tip_text[0]) return 0;
    int age = frame - tip_start;
    if (age >= TIP_SHOW) {
        tip_text[0] = 0;
        return 1;
    }
    // bip the first few words as the bubble slides in
    if (age >= TIP_SLIDE && (age - TIP_SLIDE) % 4 == 0 && tip_word_at < 4) {
        const char *w = tip_text;
        for (int i = 0; i < tip_word_at && w; i++) {
            w = strchr(w, ' ');
            if (w) w++;
        }
        if (w && *w) pp_blip_word(w);
        tip_word_at++;
    }
    return age <= TIP_SLIDE || age >= TIP_SHOW - TIP_SLIDE || age == TIP_SLIDE + 1;
}

#define TIP_X   46
#define TIP_W   (W - 2 * TIP_X)

// Where the bubble's bottom edge is. It sits at the bottom of the screen,
// or under the menu bar when that keeps it off the front window's buttons
// (About has its tabs there, and only words at the bottom).
static int tip_bottom(int bh)
{
    const Window *f = front_win();
    if (f && f->app != &app_about && f->y > MENU_H && f->y + f->h + 2 > H - 6 - bh && f->x < W - TIP_X && f->x + f->w > TIP_X)
        return MENU_H + 4 + (bh > 28 ? bh : 28);
    if (f && f->y <= MENU_H && f->y + f->h > H - 6 && f->x < W - TIP_X && f->x + f->w > TIP_X)
        return H - 18;                          // a window as tall as the screen: above its last row
    return H - 6;
}

static int tip_lines(char lines[4][PP_TEXT_MAX])
{
    return pp_wrap(tip_text, (int)strlen(tip_text), TIP_W - 38, lines, 4);
}

// A click on the bubble or on PopPol puts it away, and goes no further.
int tip_click(int cx, int cy)
{
    if (!tip_visible()) return 0;
    char lines[4][PP_TEXT_MAX];
    int bh = tip_lines(lines) * 8 + 8, bot = tip_bottom(bh), top = bh > 26 ? bot - bh : bot - 26;
    if (!in_rect(cx, cy, TIP_X, top, TIP_W, H - top) || cy >= bot + 6) return 0;
    if (frame - tip_start < TIP_SHOW - TIP_SLIDE) tip_start = frame - (TIP_SHOW - TIP_SLIDE);
    return 1;
}

void draw_tip(void)
{
    if (!tip_visible()) return;
    int age = frame - tip_start;
    int in = age < TIP_SLIDE ? TIP_SLIDE - age : 0;
    int out = age > TIP_SHOW - TIP_SLIDE ? age - (TIP_SHOW - TIP_SLIDE) : 0;
    int off = (in > out ? in : out) * 6;

    char lines[4][PP_TEXT_MAX];
    int bx = TIP_X + 28, bw = TIP_W - 28;
    int n = tip_lines(lines);
    int bh = n * 8 + 8, bot = tip_bottom(bh);
    if (bot < H / 2) off = 0;                   // it would slide over the menu bar
    int by = bot - bh + off;
    // PopPol beside his bubble, peeking up from the bottom edge
    draw_pp_face(TIP_X, bot - 24 + off, PP_FACE_HAPPY, 1);
    rect(bx, by, bw, bh, BLACK);
    rect(bx + 1, by + 1, bw - 2, bh - 2, WHITE);
    rect(bx + 1, by + bh - 2, bw - 2, 1, YELLOW);
    // the tail, pointing at PopPol
    for (int i = 0; i < 4; i++) {
        rect(bx - 4 + i, by + bh - 12 + i, 1, 8 - 2 * i, BLACK);
        if (i > 0) rect(bx - 4 + i, by + bh - 11 + i, 1, 6 - 2 * i > 0 ? 6 - 2 * i : 1, WHITE);
    }
    rect(bx, by + bh - 11, 1, 6, WHITE);
    for (int i = 0; i < n; i++) text(bx + 5, by + 5 + i * 8, lines[i], BLACK);
}

// ---- the app
static int pp_types(char ch) { pp_type(ch); return 1; }
static int pp_answers(u32 down)
{
    if (!pp_pending) return 0;
    pp_answer((down & KEY_A) != 0);
    return 1;
}
static int pp_scrolls(Window *wn, int dir)
{
    (void)wn;
    if (pp_view != 1) return 0;
    pp_chat_scroll -= dir;              // Y = newer, B = older
    return 1;
}
// His answer appears a few letters at a time, and he thinks a bit each frame.
static int pp_every_frame(void)
{
    int redraw = pp_tick() | pp_fit();
    if (pb_busy) {
        int b = brain_tick();
        if (!pb_busy) brain_done(b);
        // the time is better spent thinking than drawing the same picture
        if (!pb_busy || (frame & 7) == 0) redraw = 1;
    }
    return redraw;
}

const App app_poppol = {
    .title = "POPPOL", .w = 192, .h = PPW_H, .x = 32, .y = MENU_H + 14, .space = 9,
    .open = pp_open, .draw = draw_poppol_body, .click = click_poppol, .type = pp_types,
    .scroll = pp_scrolls, .answer = pp_answers, .tick = pp_every_frame,
};
