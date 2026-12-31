// SPDX-License-Identifier: MIT
//
// Time: clock, alarms, timer and stopwatch.

#ifndef CLOCK_H__
#define CLOCK_H__

// ringing
#define RING_NONE 0

extern int tmr_state;
extern int ring_kind;
extern int time_dirty;

void now_tm(struct tm *out);
void vbl_handler(void);
int any_alarm_on(void);
void ring_stop(int snooze);
int time_tick(void);
void draw_time_body(const Window *wn);
void time_open_clock(void);
int time_step_at(const Window *wn, int cx, int cy);
void time_step(int s);
void click_time(Window *wn, int cx, int cy);
void draw_ring(void);
int click_ring(int cx, int cy);

#endif // CLOCK_H__
