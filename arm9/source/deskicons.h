// SPDX-License-Identifier: MIT
//
// Icons on the desktop: the apps, shortcuts, moving them and cleaning up.

#ifndef DESKICONS_H__
#define DESKICONS_H__

#define ICON_TRASH 1
#define NUM_APP_ICONS 10             // these are always there
#define GRID_COLS 6
#define GRID_ROWS 6
#define MAX_ICONS (GRID_COLS * GRID_ROWS)

typedef struct {
    const u16 *bits;
    const char *name;                // the app it opens; a shortcut's own copy
    char *path;                      // what a shortcut points to, or NULL
    int cell;                        // its place on the desktop, row by row
    u32 *pic;                        // a DS game's own icon, 16x16, or NULL
} Icon;

extern Icon icons[MAX_ICONS];
extern int nicons;
extern int idrag;
extern int gdrag_active;

void icons_load(void);
void icons_clean_up(void);
void icons_follow(const char *from, const char *to);
int icon_spot(const char *app, int *x, int *y);
int icon_hit(int i, int x, int y);
void icon_open(int i);
int shortcut_add(const char *path, int x, int y);
void shortcut_selected(void);
void draw_desktop(int cx, int cy, int sel, int trash_hot);
void draw_desk_drag(int cx, int cy);
void idrag_start(int i, int cx, int cy);
int idrag_tick(int cx, int cy, int held, int *sel);

void gdrag_start(const Game *g, int idx, int play, int cx, int cy);
int gdrag_tick(int cx, int cy, int held);

#endif // DESKICONS_H__
