// SPDX-License-Identifier: MIT
//
// Voice Memos: recording from the microphone.

#include "desktop.h"

int memo_scanned = 0;       // 0 = read the folder again before drawing
int rec_on = 0;             // the microphone is recording

// Records the microphone to WAV files in <card>/Music/Memos (MEMO001.WAV...),
// 16-bit mono at 8 kHz, about 1 MB a minute. The ARM7 reads the mic one
// sample at a time from a timer interrupt, which is costly on a DSi, so the
// rate stays at 8 kHz like BlocksDS's own example (16 kHz starved the ARM7
// and froze the console). The ARM7 fills a small double buffer (32 ms a
// half); rec_cb, from the FIFO interrupt, copies each full half into a
// 64 KB ring, and memo_tick() in the main loop writes the ring to the card
// in 8 KB pieces. Memos play through Listen's player, but Listen leaves the Memos
// folder out of its song list.

#define MEMO_RATE     8000
#define MEMO_MAX      200
#define MEMO_NAME_LEN 40
#define MEMO_MAX_SECS (30 * 60)        // stop by itself after half an hour

typedef struct { char name[MEMO_NAME_LEN]; u32 secs; } Memo;
static Memo *memos = NULL;
static int nmemos = 0, memo_sel = -1, memo_scroll = 0;
static int memo_playing = -1;          // memo index that Listen's player has
static char memo_msg[40] = "";

#define REC_TMP   1024                 // the ARM7's double buffer, both halves
#define REC_RING  65536                // about 4 s of sound
#define REC_CHUNK 8192                 // written to the card at a time
static u8 *rec_tmp = NULL;             // the ARM7 writes here; read uncached
static u8 *rec_ring = NULL;
static volatile u32 rec_w = 0, rec_r = 0;   // ring positions (bytes, ever growing)
static volatile int rec_lost = 0;      // the ring was full: some sound dropped
static volatile int rec_peak = 0;      // loudest sample since the meter looked
static FILE *rec_f = NULL;
static u32 rec_bytes = 0;              // sample bytes written so far
static int rec_stop_frame = -1;        // frame STOP was pressed, while finishing
static int rec_start_frame = 0;
static int rec_level = 0;              // 0..100 for the meter
static int rec_music_was = 0;          // music was playing: carry on afterwards
static char rec_path[96];

static void memo_dir(char *out, size_t n)
{
    find_card_root();
    snprintf(out, n, "%sMusic/Memos", card_root);
}

static void memo_path(int i, char *out, size_t n)
{
    char d[64];
    memo_dir(d, sizeof(d));
    snprintf(out, n, "%s/%s", d, memos[i].name);
}

static void memo_say(const char *s)
{
    message(memo_msg, sizeof(memo_msg), NULL, 0, "VOICE MEMOS", s);
}

// How long a WAV is, from what its header says about the samples. Ours are 8
// kHz mono, but any song can be put in the Memos folder.
static u32 wav_secs(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    u8 h[44];
    u32 per_sec = 0, size = 0;
    if (fread(h, 1, 44, f) == 44 && !memcmp(h, "RIFF", 4) && !memcmp(h + 12, "fmt ", 4)) per_sec = rd32(h, 28);
    fseek(f, 0, SEEK_END);
    size = (u32)ftell(f);
    fclose(f);
    return per_sec && size > 44 ? (size - 44) / per_sec : 0;
}

static void memo_scan(void)
{
    memo_scanned = 1;
    nmemos = 0;
    if (!sd_ok) return;
    if (!memos) memos = malloc(MEMO_MAX * sizeof(Memo));
    if (!memos) return;
    char d[64];
    memo_dir(d, sizeof(d));
    DIR *dir = opendir(d);
    if (!dir) return;
    struct dirent *e;
    while ((e = readdir(dir)) && nmemos < MEMO_MAX) {
        if (e->d_name[0] == '.' || !is_wav(e->d_name) || strlen(e->d_name) >= MEMO_NAME_LEN) continue;
        Memo *m = &memos[nmemos];
        snprintf(m->name, sizeof(m->name), "%s", e->d_name);
        char p[128];
        snprintf(p, sizeof(p), "%s/%s", d, e->d_name);
        m->secs = wav_secs(p);
        nmemos++;
    }
    closedir(dir);
    // newest first: MEMO003 before MEMO002 (names the user gave sort after)
    for (int i = 1; i < nmemos; i++) {
        Memo t = memos[i];
        int j = i - 1;
        while (j >= 0 && str_icmp(memos[j].name, t.name) < 0) { memos[j + 1] = memos[j]; j--; }
        memos[j + 1] = t;
    }
    if (memo_sel >= nmemos) memo_sel = nmemos - 1;
}

static void put_le32(u8 *b, u32 v) { b[0] = v; b[1] = v >> 8; b[2] = v >> 16; b[3] = v >> 24; }

static void wav_header(u8 *h, u32 data_bytes)
{
    memcpy(h, "RIFF", 4); put_le32(h + 4, 36 + data_bytes); memcpy(h + 8, "WAVEfmt ", 8);
    put_le32(h + 16, 16);
    h[20] = 1; h[21] = 0;                  // PCM
    h[22] = 1; h[23] = 0;                  // mono
    put_le32(h + 24, MEMO_RATE);
    put_le32(h + 28, MEMO_RATE * 2);
    h[32] = 2; h[33] = 0;                  // block align
    h[34] = 16; h[35] = 0;                 // bits
    memcpy(h + 36, "data", 4); put_le32(h + 40, data_bytes);
}

// Keep the sizes in the header right as we go, so a memo cut short by the
// power button still plays.
static void rec_fix_header(void)
{
    if (!rec_f) return;
    u8 h[44];
    wav_header(h, rec_bytes);
    long here = ftell(rec_f);
    fseek(rec_f, 0, SEEK_SET);
    fwrite(h, 1, 44, rec_f);
    fseek(rec_f, here, SEEK_SET);
    fflush(rec_f);
    fsync(fileno(rec_f));                  // the card knows how long it is, too
}

// From the FIFO interrupt: copy the finished half into the ring.
#define MEMO_GAIN 4                    // the DSi mic is quiet: about +12 dB
static s32 rec_dc = 0;                 // running DC offset, x 256
static int rec_dc_new = 1;             // take the first sample as the offset

static void rec_cb(void *buf, int len)
{
    if (!rec_ring || len <= 0) return;
    if (len > REC_TMP / 2) len = REC_TMP / 2;
    const s16 *src = (const s16 *)memUncached(buf);
    int n = len / 2, peak = rec_peak;
    u32 w = rec_w;
    if (w + len - rec_r > REC_RING) { rec_lost = 1; return; }
    for (int i = 0; i < n; i++) {
        // take out the mic's DC offset, then boost x MEMO_GAIN (clamped)
        int raw = src[i];
        if (rec_dc_new) { rec_dc = raw * 256; rec_dc_new = 0; }
        rec_dc += (raw * 256 - rec_dc) / 512;
        int g = (raw - (rec_dc >> 8)) * MEMO_GAIN;
        if (g > 32767) g = 32767;
        if (g < -32768) g = -32768;
        s16 v = (s16)g;
        int a = v < 0 ? -v : v;
        if (a > peak) peak = a;
        u32 at = (w + i * 2) & (REC_RING - 1);
        rec_ring[at] = (u8)v;
        rec_ring[at + 1] = (u8)(v >> 8);
    }
    rec_peak = peak;
    rec_w = w + n * 2;
}

// Write what the ring holds: whole chunks, or everything when finishing.
static void rec_write_queued(int all)
{
    while (rec_f) {
        u32 have = rec_w - rec_r;
        if (have == 0 || (!all && have < REC_CHUNK)) break;
        u32 len = have > REC_CHUNK ? REC_CHUNK : have;
        u32 at = rec_r & (REC_RING - 1);
        if (at + len > REC_RING) len = REC_RING - at;   // up to the end of the ring
        if (fwrite(rec_ring + at, 1, len, rec_f) != len) {
            memo_say(not_saved());
            if (rec_stop_frame < 0) soundMicOff();
            rec_stop_frame = frame - 100;   // finish now
            rec_r = rec_w;
            return;
        }
        rec_r += len;
        rec_bytes += len;
        music_keepalive();
        if (rec_bytes % (MEMO_RATE * 2 * 4) < len) rec_fix_header();   // every ~4 s
    }
}

static void rec_meter(void)
{
    int peak = rec_peak;
    rec_peak = 0;
    int lvl = peak * 100 / 20000;
    if (lvl > 100) lvl = 100;
    rec_level = lvl > rec_level ? lvl : (rec_level * 3 + lvl) / 4;
}

static void memo_record_start(void)
{
    if (!sd_ok) { memo_say("NO SD CARD"); sound_beep(); return; }
    char d[64];
    find_card_root();
    snprintf(d, sizeof(d), "%sMusic", card_root);
    mkdir(d, 0777);
    memo_dir(d, sizeof(d));
    mkdir(d, 0777);
    int n;
    for (n = 1; n < 1000; n++) {
        snprintf(rec_path, sizeof(rec_path), "%s/MEMO%03d.WAV", d, n);
        if (!file_exists(rec_path)) break;
    }
    if (n >= 1000) { memo_say("TOO MANY MEMOS"); sound_beep(); return; }
    if (!rec_tmp) rec_tmp = memalign(32, REC_TMP);
    if (!rec_ring) rec_ring = malloc(REC_RING);
    if (!rec_tmp || !rec_ring) { memo_say("NOT ENOUGH MEMORY"); sound_beep(); return; }
    rec_f = fopen(rec_path, "wb");
    if (!rec_f) { memo_say(not_saved()); sound_beep(); return; }
    u8 h[44];
    wav_header(h, 0);
    fwrite(h, 1, 44, rec_f);
    rec_bytes = 0;
    rec_w = rec_r = 0;
    rec_lost = 0;
    rec_level = 0;
    rec_peak = 0;
    rec_dc_new = 1;
    memset(rec_tmp, 0, REC_TMP);
    DC_FlushRange(rec_tmp, REC_TMP);   // from now on only read through memUncached
    // the player and the mic don't mix: pause any music while recording
    rec_music_was = music_state() == MUSIC_PLAYING;
    if (rec_music_was) music_pause();
    if (memo_playing >= 0) { listen_stop(); memo_playing = -1; }
    if (!soundMicRecord(rec_tmp, REC_TMP, MicFormat_12Bit, MEMO_RATE, rec_cb)) {
        fclose(rec_f);
        rec_f = NULL;
        unlink(rec_path);
        memo_say("THE MICROPHONE DIDN'T START");
        sound_beep();
        return;
    }
    rec_on = 1;
    rec_stop_frame = -1;
    rec_start_frame = frame;
    memo_say("RECORDING...");
}

static void memo_record_stop(void)
{
    if (!rec_on || rec_stop_frame >= 0) return;
    soundMicOff();                      // the ARM7 sends the last part half
    rec_stop_frame = frame;
}

// Close the file once the last part has come in.
static void rec_finish(void)
{
    rec_write_queued(1);
    rec_fix_header();
    int ok = rec_f && fclose(rec_f) == 0;
    rec_f = NULL;
    rec_on = 0;
    rec_stop_frame = -1;
    rec_level = 0;
    if (rec_music_was) music_resume();
    rec_music_was = 0;
    char m[128];
    u32 secs = rec_bytes / (MEMO_RATE * 2);
    if (!ok) snprintf(m, sizeof(m), "%s", not_saved());
    else snprintf(m, sizeof(m), "SAVED %s (%lu:%02lu)", file_name_of(rec_path),
                  (unsigned long)(secs / 60), (unsigned long)(secs % 60));
    memo_say(m);
    set_status(m);
    sound_tick();
    memo_scan();
    memo_sel = 0;
    for (int i = 0; i < nmemos; i++)
        if (!strcmp(memos[i].name, file_name_of(rec_path))) memo_sel = i;
    memo_scroll = 0;
}

// Leaving the desktop: stop, take in the last part and close the file.
void memo_finish_now(void)
{
    if (!rec_on) return;
    memo_record_stop();
    for (int i = 0; i < 10; i++) { cothread_yield_irq(IRQ_VBLANK); rec_write_queued(0); }
    rec_finish();
}

const char *memo_recording_to(void) { return rec_on ? rec_path : NULL; }

void memo_record_toggle(void)
{
    if (rec_on) memo_record_stop();
    else { open_window("VOICE MEMOS"); memo_record_start(); }
}

// Once a frame. Returns 1 when the window needs drawing again.
int memo_tick(void)
{
    if (!rec_on) {
        if (memo_playing >= 0 && music_state() == MUSIC_STOPPED) { memo_playing = -1; return find_win("VOICE MEMOS") >= 0; }
        return memo_playing >= 0 && find_win("VOICE MEMOS") >= 0 && frame % 15 == 0;
    }
    rec_write_queued(0);
    if (rec_stop_frame < 0 && (frame - rec_start_frame) / 60 >= MEMO_MAX_SECS) memo_record_stop();
    // the part-full last half arrives soon after STOP; wait a little for it
    if (rec_stop_frame >= 0 && frame - rec_stop_frame >= 10) { rec_finish(); return 1; }
    if (rec_stop_frame < 0) rec_meter();
    return find_win("VOICE MEMOS") >= 0 && (frame & 1);
}

void memo_play_toggle(void)
{
    if (rec_on) return;
    if (memo_playing >= 0) { listen_stop(); memo_playing = -1; memo_say("STOPPED"); return; }
    if (memo_sel < 0 || memo_sel >= nmemos) { memo_say("PICK A MEMO FIRST"); sound_beep(); return; }
    char p[128];
    memo_path(memo_sel, p, sizeof(p));
    if (listen_play_path(p, memos[memo_sel].name)) { memo_playing = memo_sel; memo_say("PLAYING"); }
    else memo_say("COULDN'T PLAY IT");
}

void memo_rename(void)
{
    if (rec_on || memo_sel < 0 || memo_sel >= nmemos) { memo_say("PICK A MEMO FIRST"); sound_beep(); return; }
    if (memo_playing == memo_sel) { listen_stop(); memo_playing = -1; }
    char p[128];
    memo_path(memo_sel, p, sizeof(p));
    ask_rename(p);
}

void memo_trash(void)
{
    if (rec_on || memo_sel < 0 || memo_sel >= nmemos) { memo_say("PICK A MEMO FIRST"); sound_beep(); return; }
    if (memo_playing >= 0) { listen_stop(); memo_playing = -1; }
    char p[128];
    memo_path(memo_sel, p, sizeof(p));
    const char *busy = file_busy(p);
    if (!busy && trash_move(p)) { sound_trash(); memo_say("MOVED TO THE TRASH"); }
    else { sound_beep(); memo_say(busy ? busy : "COULDN'T MOVE IT"); }
    memo_scan();
}

#define MM_ROWS 7
#define MM_BTN_Y(wn) ((wn)->y + (wn)->h - NB_Y_FROM_BOTTOM)
static const struct { int dx, w; const char *label; } memo_btns[4] = {
    { 6, 44, "RECORD" }, { 54, 34, "PLAY" }, { 92, 40, "RENAME" }, { 136, 38, "TRASH" },
};

void draw_memos_body(const Window *wn)
{
    int x = wn->x, y = wn->y, w = wn->w;
    if (!memo_scanned && !rec_on) memo_scan();
    // the top strip: what is happening
    int ty = y + TITLE_H + 3;
    char line[48];
    if (rec_on) {
        u32 secs = rec_stop_frame >= 0 ? rec_bytes / (MEMO_RATE * 2) : (u32)((frame - rec_start_frame) / 60);
        int blink = (frame / 30) & 1;
        if (blink || rec_stop_frame >= 0) {
            rect(x + 6, ty, 5, 5, colour_ui() ? CORAL : BLACK);
        }
        snprintf(line, sizeof(line), "%s %lu:%02lu", rec_stop_frame >= 0 ? "SAVING" : "REC",
                 (unsigned long)(secs / 60), (unsigned long)(secs % 60));
        text(x + 14, ty, line, BLACK);
        // the level meter
        int mx = x + 60, mw = w - 66;
        frame_rect(mx, ty - 1, mw, 7, BLACK);
        int fill = (mw - 2) * rec_level / 100;
        rect(mx + 1, ty, fill, 5, colour_ui() ? (rec_level > 85 ? CORAL : MINT) : BLACK);
    } else if (memo_playing >= 0 && memo_playing < nmemos) {
        u32 pos = music_rate() ? music_pos() / music_rate() : 0;
        snprintf(line, sizeof(line), "PLAYING %lu:%02lu / %lu:%02lu",
                 (unsigned long)(pos / 60), (unsigned long)(pos % 60),
                 (unsigned long)(memos[memo_playing].secs / 60), (unsigned long)(memos[memo_playing].secs % 60));
        text(x + 6, ty, line, BLACK);
        int mx = x + 6, mw = w - 12;
        u32 len = music_len() ? music_len() : 1;
        rect(mx, ty + 7, mw, 1, BLACK);
        rect(mx, ty + 6, (int)((u64)mw * music_pos() / len), 3, colour_ui() ? HI : BLACK);
    } else {
        text(x + 6, ty, memo_msg[0] ? memo_msg : (nmemos ? "PICK A MEMO, OR RECORD" : "PRESS RECORD AND TALK"), BLACK);
    }
    rect(x, y + TITLE_H + 12, w, 1, BLACK);
    // the list
    if (memo_scroll > nmemos - MM_ROWS) memo_scroll = nmemos - MM_ROWS;
    if (memo_scroll < 0) memo_scroll = 0;
    int ly = y + TITLE_H + 14;
    if (!nmemos) text(x + 6, ly + 2, sd_ok ? "NO MEMOS YET." : "NO SD CARD.", BLACK);
    for (int i = 0; i < MM_ROWS && memo_scroll + i < nmemos; i++) {
        int k = memo_scroll + i;
        int on = (k == memo_sel);
        rect(x + 2, ly + i * ROW_H, w - 4, ROW_H, on ? HI : WHITE);
        char nm[MEMO_NAME_LEN];
        clip_copy(nm, sizeof(nm), memos[k].name, (w - 40) / 4);
        size_t nl = strlen(nm);
        if (nl > 4 && is_wav(nm)) nm[nl - 4] = 0;
        for (char *c = nm; *c; c++) if (*c >= 'a' && *c <= 'z') *c -= 32;
        text(x + 6, ly + i * ROW_H + 1, nm, on ? WHITE : BLACK);
        if (k == memo_playing) text(x + w - 40, ly + i * ROW_H + 1, ">", on ? WHITE : BLACK);
        char t[12];
        snprintf(t, sizeof(t), "%lu:%02lu", (unsigned long)(memos[k].secs / 60), (unsigned long)(memos[k].secs % 60));
        text(x + w - 6 - text_w(t), ly + i * ROW_H + 1, t, on ? WHITE : BLACK);
    }
    // the buttons
    int by = MM_BTN_Y(wn);
    rect(x, by - 3, w, 1, BLACK);
    for (int b = 0; b < 4; b++) {
        const char *lb = memo_btns[b].label;
        if (b == 0 && rec_on) lb = "STOP";
        if (b == 1 && memo_playing >= 0) lb = "STOP";
        draw_button(x + memo_btns[b].dx, by, memo_btns[b].w, lb);
        if (b == 0 && !rec_on && colour_ui()) {   // a red dot on RECORD
            rect(x + memo_btns[b].dx + 3, by + 3, 3, 3, CORAL);
        }
    }
}

static int memo_last_row = -1, memo_last_frame = -1000;
void click_memos(Window *wn, int cx, int cy)
{
    int x = wn->x, y = wn->y;
    int by = MM_BTN_Y(wn);
    for (int b = 0; b < 4; b++)
        if (in_rect(cx, cy, x + memo_btns[b].dx, by, memo_btns[b].w, NB_H)) {
            memo_msg[0] = 0;
            if (b == 0) memo_record_toggle();
            else if (b == 1) memo_play_toggle();
            else if (b == 2) memo_rename();
            else memo_trash();
            return;
        }
    int ly = y + TITLE_H + 14;
    if (!rec_on && cy >= ly && cy < ly + MM_ROWS * ROW_H) {
        int k = memo_scroll + (cy - ly) / ROW_H;
        if (k >= nmemos) { memo_sel = -1; return; }
        if (k == memo_last_row && frame - memo_last_frame < 25) {   // double-click plays it
            memo_sel = k;
            if (memo_playing >= 0) { listen_stop(); memo_playing = -1; }
            memo_play_toggle();
            memo_last_row = -1;
            return;
        }
        memo_sel = k;
        memo_last_row = k;
        memo_last_frame = frame;
    }
}

// ---- the app
static void memos_opened(Window *wn) { (void)wn; memo_scanned = 0; }

static int memo_job(char *out, size_t n)
{
    if (!rec_on) return 0;
    u32 s = rec_bytes / (MEMO_RATE * 2);
    snprintf(out, n, "RECORDING A MEMO %lu:%02lu", (unsigned long)(s / 60), (unsigned long)(s % 60));
    return 1;
}

const App app_memos = {
    .title = "VOICE MEMOS", .icon = icon_mic, .w = 180, .h = 126, .space = 12,
    .file = { { "NEW RECORDING", memo_record_toggle }, { "PLAY/STOP", memo_play_toggle },
              { "RENAME...", memo_rename }, { "MOVE TO TRASH", memo_trash }, { "CLOSE WINDOW", close_front } },
    .opened = memos_opened, .draw = draw_memos_body, .click = click_memos, .tick = memo_tick,
    .job = memo_job, .stop = memo_record_stop,
};
