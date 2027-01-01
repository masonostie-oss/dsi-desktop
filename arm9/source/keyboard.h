// SPDX-License-Identifier: MIT
//
// The bottom screen: tabs, the keyboard and the pad.

#ifndef KEYBOARD_H__
#define KEYBOARD_H__

typedef struct {
    int x, y, w, h;
    char c;            // character typed ('\b' = delete, '\n' = return, KC_SHIFT)
    char sc;           // character typed with shift
    const char *label; // NULL = draw the character itself
    int scale;
} Key;

// dialogs over the top screen (they are drawn with the menus)
enum { DLGK_NONE, DLGK_LEAVE, DLGK_RENAME, DLGK_PASSWORD, DLGK_INFO, DLGK_UNLAUNCH, DLGK_NDS, DLGK_SAVE, DLGK_ASK, DLGK_FIND };

#define MODE_KEYS 0
#define MODE_PAD  1
#define MODE_SPACES 2    // Spaces: shortcuts ranked by use
#define MODE_POP  3      // PopPol's buttons
#define NTABS     4

extern Key keys[64];
extern int unl_hold;
extern char dlg_info[5][56];
extern int dlg_kind;

void build_keys(void);
int key_at(int tx, int ty);
int type_char(char ch);
void press_key(const Key *k);
void render_bottom(int mode, int cx, int cy, int pressed);

#endif // KEYBOARD_H__
