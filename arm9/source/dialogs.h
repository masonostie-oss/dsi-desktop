// SPDX-License-Identifier: MIT
//
// Boxes that ask something: rename, passwords, leaving, file info.

#ifndef DIALOGS_H__
#define DIALOGS_H__

void ask_password(const char *ssid);
void pw_type(char c);
void ask_rename(const char *path);
void rename_note(void);
void ren_type(char c);
void draw_dialog(void);
void dialog_click(int cx, int cy);
int menu_click(int cx, int cy);
const char *game_start(const char *path);
void nds_box_open(const char *name);

#endif // DIALOGS_H__
