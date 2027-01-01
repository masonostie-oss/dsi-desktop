// SPDX-License-Identifier: MIT
//
// Boxes that ask something: rename, passwords, leaving, file info.

#ifndef DIALOGS_H__
#define DIALOGS_H__

// what before_losing() asks about
#define LOSE_NOTE    1
#define LOSE_DRAWING 2
#define LOSE_JOBS    4                   // a recording, a copy or a file arriving
#define LOSE_ALL     (LOSE_NOTE | LOSE_DRAWING | LOSE_JOBS)

void before_losing(int what, void (*go)(void));
void save_yes(void);
void ask_first(const char *title, const char *what, const char *more, const char *yes, void (*go)(void));
void ask_two(const char *title, const char *what, const char *more, const char *no, const char *yes,
             void (*stay)(void), void (*go)(void));
void dialog_b(void);
void ask_find(void);
void find_next(void);
void find_type(char c);
void ask_password(const char *ssid);
void pw_type(char c);
void ask_rename(const char *path);
void rename_note(void);
void rename_selected(void);
void ren_type(char c);
void draw_dialog(void);
void dialog_click(int cx, int cy);
int menu_click(int cx, int cy);
const char *game_start(const char *path);
void nds_box_open(const char *name);

#endif // DIALOGS_H__
