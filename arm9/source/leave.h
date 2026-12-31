// SPDX-License-Identifier: MIT
//
// Leaving the desktop: starting programs, TWiLight Menu++, restarting.

#ifndef LEAVE_H__
#define LEAVE_H__

extern int nds_staged;
extern char card_root[8];

u32 rd32(const u8 *b, int off);
const char *launch_staged(void);
void find_card_root(void);
void go_twilight(void);
void restart_desktop(void);

#endif // LEAVE_H__
