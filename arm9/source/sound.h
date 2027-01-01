// SPDX-License-Identifier: MIT
//
// dsi-desktop sounds. The startup tunes, "done", "error" and "trash" are the
// Ostie Works 8-bit set (see tunes.h); the rest are made up at startup from
// simple waves. Nothing here is borrowed from anyone else.

#ifndef SOUND_H__
#define SOUND_H__

void sound_init(void);     // build the sounds and switch the sound hardware on
#define TUNE_N 3
const char *tune_name(int i);
void sound_startup(int tune);  // played once when the desktop starts
void sound_tick(void);     // soft tick for keyboard taps
void sound_trash(void);    // crumple when something is deleted
void sound_beep(void);     // it didn't work
void sound_done(void);     // it worked: saved, copied
void sound_alarm(void);    // ding-ding for alarms and timers
void sound_blip(int note);  // PopPol's voice, note 0 (low) to 7 (high)
void sound_stop_all(void); // silence everything (before launching a program)
void sound_set_ui(int on); // 0: no ticks or beeps (alarms still ring)

#endif // SOUND_H__
