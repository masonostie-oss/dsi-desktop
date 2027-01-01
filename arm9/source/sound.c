// SPDX-License-Identifier: MIT
//
// dsi-desktop sounds. Each sound is generated once into a small buffer in
// main RAM and then played with libnds' soundPlaySample(), which asks the
// ARM7 to start a hardware channel. Integer maths only (the DS has no FPU).

#include <stdlib.h>
#include <string.h>

#include <nds.h>

#include "desk.h"
#include "sound.h"
#include "tunes.h"
#include "trash_sound_bin.h"

#define RATE 16384        // samples per second
#define TUNE_RATE 32768   // the tunes are 16-bit, at this rate
#define TRASH_RATE 24000

typedef struct {
    s8 *data;
    u32 len;         // bytes, a multiple of 4
} Sample;

static Sample s_startup, s_tick, s_done, s_beep, s_alarm, s_blip;
static int ready = 0;
static int ids[16];
static int nids = 0;

static Sample alloc_sample(u32 ms)
{
    Sample s;
    s.len = ((RATE * ms / 1000) + 3) & ~3u;
    s.data = calloc(1, s.len);
    if (!s.data) s.len = 0;
    return s;
}

// Triangle wave, -127..127, from a 16.16 phase accumulator.
static int tri(u32 phase)
{
    u32 p = phase >> 16 & 0xFFFF;      // 0..65535 over one period
    int v = (p < 32768) ? (int)(p >> 7) : (int)((65535 - p) >> 7); // 0..255
    return v - 128;
}

static s8 clamp8(int v)
{
    if (v > 127) return 127;
    if (v < -127) return -127;
    return (s8)v;
}

// Add a decaying triangle note into an int accumulator buffer.
static void add_note(int *acc, u32 n, u32 start, u32 hz, int amp, u32 decay_len)
{
    u32 step = (u32)(((u64)hz << 32) / RATE);   // phase step, 32-bit wrap
    u32 phase = 0;
    for (u32 i = start; i < n; i++) {
        u32 t = i - start;
        if (t >= decay_len) break;
        int env = amp * (int)(decay_len - t) / (int)decay_len;   // linear fade
        // a short attack so notes don't click on
        if (t < 64) env = env * (int)t / 64;
        acc[i] += tri(phase) * env / 128;
        phase += step;
    }
}

// Play the sound chip's part for a list from tunes.h. Two square waves that
// fade a step at a time, 64 times a second, and one that loops a drawn shape.
static Sample build_tune(const u8 (*row)[3], const u8 *shape)
{
    static const u32 width[4] = { 1u << 29, 1u << 30, 1u << 31, 3u << 30 };    // 1/8, 1/4, 1/2, 3/4
    Sample s = { NULL, 0 };
    int end = 0;
    while (row[end][1]) end++;
    int frames = row[end][0];
    u32 n = (u32)frames * TUNE_RATE / 60;
    s16 *out = malloc((n * 2 + 3) & ~3u);
    if (!out) return s;
    u8 reg[16] = { 0 };                        // registers 32..47
    u32 ph[3] = { 0 }, step[3] = { 0 }, wide[2] = { 0 };
    int vol[2] = { 0 }, count[2] = { 0 }, low = 0;
    u32 i = 0;
    for (int f = 0; f < frames; f++) {
        for (; row[0][1] && row[0][0] == f; row++) {
            int r = row[0][1] - 32;
            reg[r] = row[0][2];
            int v = r >> 2;                    // which voice
            if ((r & 3) == 1 && v < 2 && (reg[r] & 128)) { vol[v] = reg[r + 1] >> 4; count[v] = 0; }
            if (r == 9 && (reg[r] & 128)) ph[2] = 0;
            if ((r & 3) == 2) continue;
            u32 pitch = (u32)(reg[v * 4] | (reg[v * 4 + 1] & 7) << 8) + 1;
            // 500,000 / pitch times a second (a quarter of that for the shape)
            u64 st = ((u64)(v < 2 ? 500000 : 125000) << 32) / (TUNE_RATE * 2) / pitch;
            step[v] = (u32)st;
            if (v < 2) wide[v] = width[reg[v * 4 + 1] >> 5 & 3];
        }
        int quiet = reg[10] & 3;               // the shape at full, half or a quarter
        for (u32 to = (u32)(f + 1) * TUNE_RATE / 60; i < to && i < n; i++) {
            if ((i & 511) == 0)
                for (int v = 0; v < 2; v++) {
                    int fade = reg[v * 4 + 2] & 7;
                    if (fade && ++count[v] >= fade) { count[v] = 0; if (vol[v]) vol[v]--; }
                }
            int x = 0;
            for (int k = 0; k < 2; k++) {      // twice as fine as the output: smoother
                if ((ph[0] += step[0]) < wide[0]) x += vol[0];
                if ((ph[1] += step[1]) < wide[1]) x += vol[1];
                ph[2] += step[2];
                if (quiet) {
                    u32 at = ph[2] >> 27;
                    x += (at & 1 ? shape[at >> 1] & 15 : shape[at >> 1] >> 4) >> (quiet - 1);
                }
            }
            int y = x * 480 - (low >> 9);      // take out the constant part
            low += y;
            out[i] = (s16)(y > 32767 ? 32767 : y < -32767 ? -32767 : y);
        }
    }
    s.data = (s8 *)out;
    s.len = (n * 2) & ~3u;
    DC_FlushRange(out, (n * 2 + 3) & ~3u);     // the ARM7 reads main RAM, past our cache
    return s;
}

static const struct { const char *name; const u8 (*row)[3]; int shape; } tunes[TUNE_N] = {
    { "SUNRISE",     tune_sunrise,     0 },
    { "NIGHT OWL",   tune_night_owl,   1 },
    { "FIRST CHIME", tune_first_chime, 0 },
};

const char *tune_name(int i) { return tunes[i].name; }

static void build_tick(void)
{
    s_tick = alloc_sample(14);
    for (u32 i = 0; i < s_tick.len; i++) {
        int env = 90 * (int)(s_tick.len - i) / (int)s_tick.len;
        s_tick.data[i] = clamp8(((i / 6) & 1) ? env : -env);
    }
}

// Two bright "ding-ding" pairs, for alarms and timers.
static void build_alarm(void)
{
    s_alarm = alloc_sample(900);
    if (!s_alarm.len) return;
    u32 n = s_alarm.len;
    int *acc = calloc(n, sizeof(int));
    if (!acc) return;
    for (int k = 0; k < 4; k++)
        add_note(acc, n, (u32)k * RATE * 18 / 100 + (k >= 2 ? RATE / 10 : 0),
                 (k & 1) ? 1319 : 1047, 70, RATE / 4);
    for (u32 i = 0; i < n; i++)
        s_alarm.data[i] = clamp8(acc[i]);
    free(acc);
}

// PopPol's voice: one short robot "bip". Played faster or slower for the
// different notes, so it only needs to be built once.
static void build_blip(void)
{
    s_blip = alloc_sample(55);
    u32 n = s_blip.len;
    u32 phase = 0;
    for (u32 i = 0; i < n; i++) {
        // 600 Hz sliding down to 480 Hz: a little droop sounds like talking
        u32 hz = 600 - 120 * i / n;
        phase += (u32)(((u64)hz << 32) / RATE);
        int sq = (phase >> 31) ? 60 : -60;            // square: buzzy, robot-ish
        int tr = tri(phase) / 3;                      // triangle: rounds it off
        int env = (int)(n - i) * 128 / (int)n;
        if (i < 48) env = env * (int)i / 48;
        s_blip.data[i] = clamp8((sq + tr) * env / 128);
    }
}

void sound_init(void)
{
    soundEnable();
    build_tick();
    s_done = build_tune(tune_done, tune_waves[0]);
    s_beep = build_tune(tune_error, tune_waves[0]);
    build_alarm();
    build_blip();
    // the ARM7 plays straight from main RAM, past the ARM9's data cache
    DC_FlushAll();
    ready = 1;
}

static int play_raw(const void *data, u32 len, SoundFormat fmt, u16 rate, u8 vol)
{
    if (!ready || !data || !len) return -1;
    int id = soundPlaySample(data, fmt, len, rate, vol, 64, false, 0);
    if (id >= 0) {
        ids[nids % 16] = id;
        nids++;
    }
    return id;
}
static int play(const Sample *s, u8 vol) { return play_raw(s->data, s->len, SoundFormat_8Bit, RATE, vol); }
static int play_tune(const Sample *s, u8 vol) { return play_raw(s->data, s->len, SoundFormat_16Bit, TUNE_RATE, vol); }

static int ui_on = 1;     // Settings > Sound > CLICKS + BEEPS

void sound_set_ui(int on) { ui_on = on; }
void sound_startup(int tune)
{
    static int at = -1000, id = -1;
    if (id >= 0 && frame - at < 130) soundKill(id);    // the one before, when trying them in Settings
    free(s_startup.data);
    s_startup = build_tune(tunes[tune].row, tune_waves[tunes[tune].shape]);
    id = play_tune(&s_startup, 100);
    at = frame;
}
void sound_tick(void)    { if (ui_on) play(&s_tick, 50); }
void sound_trash(void)   { if (ui_on) play_raw(trash_sound_bin, trash_sound_bin_size & ~3u, SoundFormat_8Bit, TRASH_RATE, 80); }
void sound_done(void)    { if (ui_on) play_tune(&s_done, 80); }
void sound_beep(void)
{
    // a key held down can ask for this many times a second: one at a time
    static int at = -1000, id = -1;
    if (!ui_on) return;
    if (id >= 0 && frame - at < 40) {
        if (frame - at < 8) return;
        soundKill(id);
    }
    id = play_tune(&s_beep, 90);
    at = frame;
}
void sound_alarm(void)   { play(&s_alarm, 127); }

void sound_blip(int note)
{
    // a pentatonic scale, so any run of notes sounds friendly
    static const u16 ratio[8] = { 256, 288, 320, 384, 427, 512, 576, 640 };  // x/256
    if (!ready || !s_blip.len) return;
    if (note < 0) note = 0;
    if (note > 7) note = 7;
    int id = soundPlaySample(s_blip.data, SoundFormat_8Bit, s_blip.len,
                             (u16)(RATE * ratio[note] / 256), 70, 64, false, 0);
    if (id >= 0) {
        ids[nids % 16] = id;
        nids++;
    }
}

void sound_stop_all(void)
{
    int n = nids < 16 ? nids : 16;
    for (int i = 0; i < n; i++)
        soundKill(ids[i]);
    nids = 0;
    soundDisable();
}
