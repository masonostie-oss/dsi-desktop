// SPDX-License-Identifier: MIT
//
// The Utilities folder window.

#include "desktop.h"

// The Utilities window is a small folder holding Calculator, Paint and
// Voice Memos.

#define UT_ICON_Y (TITLE_H + 10)
#define UT_N 4
static const char *const ut_names[UT_N] = { "CALCULATOR", "PAINT", "VOICE MEMOS", "FILE TRANSFER" };
void draw_utilities_body(const Window *wn)
{
    const char *const *names = ut_names;
    const u16 *bits[UT_N] = { icon_calc, icon_paint, icon_mic, icon_xfer };
    for (int i = 0; i < UT_N; i++) {
        int ix = wn->x + 26 + i * 56, iy = wn->y + UT_ICON_Y;
        blit_icon(bits[i], ix, iy, 0);
        int w = text_w(names[i]);
        text(ix + ICON_W / 2 - w / 2, iy + ICON_H + 3, names[i], BLACK);
    }
    text(wn->x + 8, wn->y + wn->h - 10, "DOUBLE-CLICK TO OPEN", BLACK);
}

static int ut_last = -1, ut_last_frame = -1000;
void click_utilities(Window *wn, int cx, int cy)
{
    for (int i = 0; i < UT_N; i++) {
        int ix = wn->x + 26 + i * 56, iy = wn->y + UT_ICON_Y;
        if (in_rect(cx, cy, ix - 20, iy - 2, ICON_W + 40, ICON_H + 12)) {
            if (ut_last == i && frame - ut_last_frame < 25) {
                ut_last = -1;
                open_window(ut_names[i]);
            } else {
                ut_last = i;
                ut_last_frame = frame;
            }
            return;
        }
    }
}

// ---- the app
const App app_utilities = {
    .title = "UTILITIES", .icon = icon_tools, .w = 244, .h = 60, .space = 11,
    .draw = draw_utilities_body, .click = click_utilities,
};
