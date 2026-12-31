// SPDX-License-Identifier: MIT
//
// Spaces: shortcuts ranked by use.

#ifndef SPACES_H__
#define SPACES_H__

extern int sp_msg_until;

void spaces_load(void);
void spaces_note_app(const char *title);
void spaces_note_game(const char *name, const char *path);
void render_spaces_tab(void);
int spaces_touch(int tx, int ty, int first);
int spaces_release(void);

#endif // SPACES_H__
