// SPDX-License-Identifier: MIT
//
// dsi-desktop sounds. Each sound is generated once into a small 8-bit buffer
// in main RAM and then played with libnds' soundPlaySample(), which asks the
// ARM7 to start a hardware channel. Integer maths only (the DS has no FPU).

#include <stdlib.h>
#include <string.h>

#include <nds.h>

#include "sound.h"

#define RATE 16384   // samples per second

typedef struct {
    s8 *data;
    u32 len;         // bytes, a multiple of 4
} Sample;

static Sample s_startup, s_tick, s_trash, s_beep, s_alarm, s_blip;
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

static void build_startup(void)
{
    s_startup = alloc_sample(1400);
    if (!s_startup.len) return;
    u32 n = s_startup.len;
    int *acc = calloc(n, sizeof(int));
    if (!acc) return;

    // a bright, open chord, each note a little after the last
    static const u16 hz[] = { 196, 294, 392, 494, 587 };
    for (int k = 0; k < 5; k++)
        add_note(acc, n, (u32)k * RATE / 50, hz[k], 34, n);
    for (u32 i = 0; i < n; i++)
        s_startup.data[i] = clamp8(acc[i]);
    free(acc);
}

static void build_tick(void)
{
    s_tick = alloc_sample(14);
    for (u32 i = 0; i < s_tick.len; i++) {
        int env = 90 * (int)(s_tick.len - i) / (int)s_tick.len;
        s_tick.data[i] = clamp8(((i / 6) & 1) ? env : -env);
    }
}

static void build_trash(void)
{
    s_trash = alloc_sample(420);
    u32 seed = 0x1234567;
    int lp = 0;
    for (u32 i = 0; i < s_trash.len; i++) {
        seed = seed * 1103515245u + 12345u;
        int noise = (int)(seed >> 24) - 128;
        lp = (lp * 3 + noise) / 4;                 // soften the hiss
        // crinkles: the level jumps around in short bursts
        int burst = ((seed >> 9) & 7) < 3 ? 1 : 0;
        if ((i & 255) == 0) burst = 1;
        int env = 110 * (int)(s_trash.len - i) / (int)s_trash.len;
        s_trash.data[i] = clamp8(lp * env * (burst ? 2 : 1) / 128);
    }
}

static void build_beep(void)
{
    s_beep = alloc_sample(220);
    u32 n = s_beep.len;
    u32 half = n / 2;
    for (u32 i = 0; i < n; i++) {
        u32 hz = (i < half) ? 880 : 660;
        u32 period = RATE / hz;
        int v = ((i % period) < period / 2) ? 50 : -50;
        if (i > half - 200 && i < half) v = 0;      // small gap between tones
        s_beep.data[i] = (s8)v;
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
    build_startup();
    build_tick();
    build_trash();
    build_beep();
    build_alarm();
    build_blip();
    // the ARM7 plays straight from main RAM, past the ARM9's data cache
    DC_FlushAll();
    ready = 1;
}

static void play(const Sample *s, u8 vol)
{
    if (!ready || !s->len) return;
    int id = soundPlaySample(s->data, SoundFormat_8Bit, s->len, RATE, vol, 64,
                             false, 0);
    if (id >= 0) {
        ids[nids % 16] = id;
        nids++;
    }
}

static int ui_on = 1;     // Settings > Sound > CLICKS + BEEPS

void sound_set_ui(int on) { ui_on = on; }
void sound_startup(void) { play(&s_startup, 100); }
void sound_tick(void)    { if (ui_on) play(&s_tick, 50); }
void sound_trash(void)   { if (ui_on) play(&s_trash, 110); }
void sound_beep(void)    { if (ui_on) play(&s_beep, 90); }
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
