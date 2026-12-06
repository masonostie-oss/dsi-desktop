// SPDX-License-Identifier: MIT
//
// dsi-desktop sounds. All of them are made up at startup from simple waves,
// so there are no sound files to ship and nothing borrowed from anyone else.

#ifndef SOUND_H__
#define SOUND_H__

void sound_init(void);     // build the sounds and switch the sound hardware on
void sound_startup(void);  // chord played once when the desktop starts
void sound_tick(void);     // soft tick for keyboard taps
void sound_trash(void);    // crumple when something is deleted
void sound_beep(void);     // short two-tone alert for errors
void sound_alarm(void);    // ding-ding for alarms and timers
void sound_blip(int note);  // PopPol's voice, note 0 (low) to 7 (high)
void sound_stop_all(void);
void sound_set_ui(int on); // 0: no ticks, crumples or beeps (alarms still ring) // silence everything (before launching a program)

#endif // SOUND_H__
