// SPDX-License-Identifier: MIT
//
// PopPol tips and the usage profile. No drawing here; main.c shows the
// bubble.
//
// profile.txt (in the PopPol folder) holds simple counters, one per line,
// like "open.NOTEBOOK=14" or "boot.count=3". PopPol uses them to know what
// you have already tried, and nothing ever leaves the SD card.
//
// tips.txt (written with the built-in tips the first time, so it can be
// edited in Notebook) lists tips like this:
//
//   @notebook-first
//   on: open NOTEBOOK
//   if: open.NOTEBOOK = 1
//   say: Press SAVE to keep a note. It goes on the SD card.
//
// "on:" is the moment the tip may appear: boot, open <WINDOW>, play,
// ask, battery or minute (checked once a minute). Every "if:" line must hold:
// a counter or one of the desktop's values (battery 0-15, 15 = full,
// charging 0/1,
// hour 0-23, uptime in minutes), then = != < <= > or >=, then a number.
// Each tip is shown once unless it has "max: N".

#ifndef TIPS_H__
#define TIPS_H__

#define TIP_TEXT_MAX 120

// Values the desktop knows (battery, charging, hour, uptime). Return 1 and
// set *v if the name is known.
typedef int (*tips_var_fn)(const char *name, int *v);

// dir as for pp_init(); NULL = no SD card (built-in tips, nothing saved).
void tips_init(const char *dir, tips_var_fn var);

int prof_get(const char *key);
void prof_set(const char *key, int v);       // saves profile.txt
void prof_add(const char *key, int delta);   // saves profile.txt

// Something happened ("boot", "open NOTEBOOK", "play", "ask", "battery",
// "minute"). Returns the text of a tip to show now, or NULL. The tip is
// counted as shown.
const char *tips_event(const char *event);

int tips_on(void);          // the "tips" switch in the profile (default on)
int voice_on(void);         // PopPol's word blips (default on)

#endif // TIPS_H__
