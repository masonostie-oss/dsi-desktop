// SPDX-License-Identifier: MIT
//
// Listen's player. Songs are streamed from the SD card, so they can be any
// length and keep playing while other windows are used.
//
// How it works: each output channel (left and right, or one for mono) has a
// ring buffer of 16-bit samples in main RAM. The ARM7 plays the ring on a
// hardware sound channel in repeat mode, so it goes round and round by itself.
// The ARM9 needs to know how far the hardware has got, so it runs its own
// timers from the same bus clock: timer 0 overflows exactly once per sample
// period (two ARM9 timer ticks per sound timer tick), and timer 1 cascades off
// it to count samples played. Timer 1's overflow interrupt adds the top 16
// bits. (Timers 2 and 3 are left alone: libnds and DSWiFi use them.) music_update(), called once a
// frame from the main loop, reads more of the file into the part of the ring
// that has already been played.
//
// Only uncompressed WAV is read: 8, 16 or 24-bit PCM, mono or stereo.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>

#include <nds.h>

#include "music.h"

#define RING_DS   32768        // samples per channel ring: about 0.75 s at 44.1 kHz
#define RING_DSI  131072       // the DSi has 16 MB, so 3 s there
#define GUARD     1024         // never write this close behind the play point
#define CHUNK     2048         // frames read from the card at once
#define CH_LEFT   14           // hardware channels; sound effects take the
#define CH_RIGHT  15           // lowest free ones, so they stay out of the way

static FILE *song_fp = NULL;
static char song_path[520];
static u32 data_start, data_bytes;
static u32 RING;                      // ring length in samples
static u32 rate, nch, bits, block;    // block = bytes per frame
static u32 total;                     // frames in the song
static s16 *ring[2];
static u8 *chunk_buf;
static int state = MUSIC_STOPPED;
static u32 base;                      // song frame where the ring started
static u32 written;                   // frames put in the ring since the start
static u32 paused_at;
static int ids[2] = { -1, -1 };

static u32 le16(const u8 *b) { return b[0] | b[1] << 8; }
static u32 le32(const u8 *b) { return b[0] | b[1] << 8 | b[2] << 16 | (u32)b[3] << 24; }

static volatile u32 count_hi = 0;      // timer 1 overflows since the start

static void count_overflow(void) { count_hi++; }

static void timers_stop(void)
{
    TIMER_CR(0) = 0;
    TIMER_CR(1) = 0;
    irqDisable(IRQ_TIMER1);
}

// Samples played since the stream started, from timers 2 and 3.
static u32 played(void)
{
    int ime = REG_IME;
    REG_IME = 0;
    u32 hi = count_hi;
    u32 lo = TIMER_DATA(1);
    // an overflow that happened just now, before its interrupt could run
    if ((REG_IF & IRQ_TIMER1) && lo < 0x8000) hi++;
    REG_IME = ime;
    return hi << 16 | lo;
}

static void channels_stop(void)
{
    for (int c = 0; c < 2; c++) {
        if (ids[c] >= 0) soundKill(ids[c]);
        ids[c] = -1;
    }
    timers_stop();
}

void music_close(void)
{
    channels_stop();
    if (song_fp) fclose(song_fp);
    song_fp = NULL;
    state = MUSIC_STOPPED;
    total = 0;
}

static int buffers(void)
{
    if (!RING) RING = isDSiMode() ? RING_DSI : RING_DS;
    if (!ring[0]) ring[0] = memalign(32, RING * 2);
    if (!ring[1]) ring[1] = memalign(32, RING * 2);
    if (!chunk_buf) chunk_buf = malloc(CHUNK * 8);
    return ring[0] && ring[1] && chunk_buf;
}

const char *music_path(void) { return song_fp ? song_path : ""; }

const char *music_open(const char *path)
{
    music_close();
    if (!buffers()) return "OUT OF MEMORY";
    song_fp = fopen(path, "rb");
    if (!song_fp) return "CAN'T OPEN FILE";
    snprintf(song_path, sizeof(song_path), "%s", path);

    u8 h[12];
    if (fread(h, 1, 12, song_fp) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) {
        music_close();
        return "NOT A WAV FILE";
    }

    // walk the chunks: "fmt " says what the samples are, "data" holds them
    int have_fmt = 0;
    u32 fmt = 0;
    for (;;) {
        u8 c[8];
        if (fread(c, 1, 8, song_fp) != 8) { music_close(); return "NO SOUND IN FILE"; }
        u32 len = le32(c + 4);
        if (!memcmp(c, "fmt ", 4)) {
            u8 f[40];
            u32 n = len < sizeof(f) ? len : sizeof(f);
            if (n < 16 || fread(f, 1, n, song_fp) != n) { music_close(); return "BAD WAV FILE"; }
            fmt = le16(f);
            nch = le16(f + 2);
            rate = le32(f + 4);
            block = le16(f + 12);
            bits = le16(f + 14);
            if (fmt == 0xFFFE && n >= 26) fmt = le16(f + 24);  // WAVE_FORMAT_EXTENSIBLE
            fseek(song_fp, (long)(len - n + (len & 1)), SEEK_CUR);
            have_fmt = 1;
        } else if (!memcmp(c, "data", 4)) {
            data_start = (u32)ftell(song_fp);
            data_bytes = len;
            break;
        } else {
            fseek(song_fp, (long)(len + (len & 1)), SEEK_CUR);
        }
    }

    if (!have_fmt) { music_close(); return "BAD WAV FILE"; }
    if (fmt != 1) { music_close(); return "WAV MUST BE PCM"; }
    if (nch < 1 || nch > 2) { music_close(); return "ONLY MONO OR STEREO"; }
    if (bits != 8 && bits != 16 && bits != 24) { music_close(); return "ONLY 8/16/24 BIT"; }
    if (rate < 4000 || rate > 48000) { music_close(); return "RATE MUST BE 4-48KHZ"; }
    if (block != nch * bits / 8) { music_close(); return "BAD WAV FILE"; }

    // some programs leave the data length as 0 or too big when they stream
    fseek(song_fp, 0, SEEK_END);
    u32 file_end = (u32)ftell(song_fp);
    if (data_bytes == 0 || data_start + data_bytes > file_end)
        data_bytes = file_end - data_start;
    total = data_bytes / block;
    if (total == 0) { music_close(); return "NO SOUND IN FILE"; }
    return NULL;
}

// Read up to n frames at song position pos into the rings at ring frame r.
// Past the end of the song it writes silence.
static void fill(u32 r, u32 n)
{
    u32 pos = base + written;
    u32 have = pos < total ? total - pos : 0;
    u32 got = 0;
    if (have) {
        u32 want = n < have ? n : have;
        got = (u32)fread(chunk_buf, block, want, song_fp);
    }
    const u8 *p = chunk_buf;
    for (u32 i = 0; i < n; i++) {
        u32 k = (r + i) % RING;
        for (u32 c = 0; c < nch; c++) {
            s16 v = 0;
            if (i < got) {
                if (bits == 16)      { v = (s16)(p[0] | p[1] << 8); p += 2; }
                else if (bits == 8)  { v = (s16)(((int)p[0] - 128) << 8); p += 1; }
                else                 { v = (s16)(p[1] | p[2] << 8); p += 3; }
            }
            ring[c][k] = v;
        }
    }
    // the ARM7 reads main RAM directly, so push the new samples out of the cache
    for (u32 c = 0; c < nch; c++) {
        u32 a = r % RING, e = a + n;
        if (e <= RING) {
            DC_FlushRange(&ring[c][a], n * 2);
        } else {
            DC_FlushRange(&ring[c][a], (RING - a) * 2);
            DC_FlushRange(&ring[c][0], (e - RING) * 2);
        }
    }
    written += n;
}

static void top_up(void)
{
    u32 limit = played() + RING - GUARD;     // furthest frame we may write
    while ((int)(limit - written) >= CHUNK)
        fill(written, CHUNK);
}

static void start_at(u32 frame)
{
    channels_stop();
    if (!song_fp) return;
    if (frame >= total) frame = total ? total - 1 : 0;
    base = frame;
    written = 0;
    fseek(song_fp, (long)(data_start + frame * block), SEEK_SET);

    // fill the whole ring before the hardware starts
    for (u32 r = 0; r < RING - GUARD; r += CHUNK)
        fill(r, CHUNK);

    // one sample period in ARM9 timer ticks: twice the sound timer's period
    // (the same sum libnds' SOUNDXTMR_FREQ() uses for the sound channel)
    u32 snd_period = ((BUS_CLOCK >> 1) + (rate + 1) / 2) / rate;
    u32 ticks = 2 * snd_period;

    timers_stop();
    TIMER_DATA(0) = (u16)(0x10000u - ticks);
    TIMER_DATA(1) = 0;
    count_hi = 0;
    irqSet(IRQ_TIMER1, count_overflow);
    irqEnable(IRQ_TIMER1);
    TIMER_CR(1) = TIMER_ENABLE | TIMER_CASCADE | TIMER_IRQ_REQ;

    if (nch == 1) {
        ids[0] = soundPlaySampleChannel(CH_LEFT, ring[0], SoundFormat_16Bit,
                                        RING * 2, (u16)rate, 127, 64, true, 0);
    } else {
        ids[0] = soundPlaySampleChannel(CH_LEFT, ring[0], SoundFormat_16Bit,
                                        RING * 2, (u16)rate, 127, 0, true, 0);
        ids[1] = soundPlaySampleChannel(CH_RIGHT, ring[1], SoundFormat_16Bit,
                                        RING * 2, (u16)rate, 127, 127, true, 0);
    }
    TIMER_CR(0) = TIMER_ENABLE | TIMER_DIV_1;
    state = MUSIC_PLAYING;
}

void music_play_from(u32 frame) { start_at(frame); }

void music_pause(void)
{
    if (state != MUSIC_PLAYING) return;
    paused_at = music_pos();
    channels_stop();
    state = MUSIC_PAUSED;
}

void music_resume(void)
{
    if (state == MUSIC_PAUSED) start_at(paused_at);
}

void music_stop(void)
{
    music_close();
}

// For long jobs (reading a big folder): keep the ring topped up so the music
// doesn't run dry. Safe to call as often as you like.
void music_keepalive(void)
{
    if (state != MUSIC_PLAYING) return;
    u32 p = played();
    if (base + p < total && (int)(written - p) >= 256) top_up();
}

int music_update(void)
{
    if (state != MUSIC_PLAYING) return 0;
    u32 p = played();
    if (base + p >= total) {          // the last sample has been played
        channels_stop();
        state = MUSIC_STOPPED;
        return 1;
    }
    // the main loop was held up long enough that the hardware caught up with
    // the data: start again from where the good data ended
    if ((int)(written - p) < 256) {
        start_at(base + written);
        return 0;
    }
    top_up();
    return 0;
}

int music_state(void) { return state; }

u32 music_pos(void)
{
    if (state == MUSIC_PAUSED) return paused_at;
    if (state != MUSIC_PLAYING) return 0;
    u32 p = base + played();
    return p < total ? p : total;
}

u32 music_len(void)  { return total; }
u32 music_rate(void) { return rate ? rate : 1; }
int music_stereo(void) { return nch == 2; }
