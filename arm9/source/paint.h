// SPDX-License-Identifier: MIT
//
// Paint.

#ifndef PAINT_H__
#define PAINT_H__

// ---- Paint
// A 1-bit canvas kept in its own buffer. Draw by holding L, or in PAD mode
// by drawing on the bottom screen with the stylus. SAVE writes a 1-bit BMP
// to <card>/Pictures/, which opens on any computer.
#define PAINT_W 200
#define PAINT_H 110

enum { PB_BLACK, PB_RED, PB_BLUE, PB_GREEN, PB_YELLOW, PB_PURPLE,
       PB_ERASE, PB_FILL, PB_SIZE, PB_UNDO, PB_CLEAR, PB_SAVE };

extern u8 *paint_buf;
extern char paint_file[520];
extern int paint_hist_n;

int paint_ensure(void);
void paint_undo(void);
int paint_on_canvas(const Window *wn, int cx, int cy);
void paint_track(const Window *wn, int cx, int cy, int drawing);
void set_paint_msg(const char *s);
void put16(FILE *f, unsigned v);
void put32(FILE *f, u32 v);
int paint_save(void);
int paint_changed(void);
void paint_is_saved(void);
void paint_ask_new(void);
void paint_action(int i);
void draw_paint_body(const Window *wn);
void click_paint(Window *wn, int cx, int cy);
int paint_on_pad(int mode);
void render_paint_pad(void);
void paint_pad_touch(int tx, int ty, int first);

#endif // PAINT_H__
