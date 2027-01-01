// SPDX-License-Identifier: MIT
//
// The menu bar and what each menu item does.

#ifndef MENUS_H__
#define MENUS_H__

// Drop-down menus in the menu bar. Click a title with L to open it, then
// click an item; clicking anywhere else closes it.

typedef struct { const char *title; int x; const MenuItem *items; int n; } Menu;

#define NMENUS 5
#define MENU_VIEW 3

extern Menu menus[NMENUS];
extern int menu_open;

void menus_refresh(void);
void menu_run(int m, int i);
int menu_title_w(int m);
int menu_item_at(int m, int cx, int cy);
void draw_menu_titles(void);
void draw_open_menu(int cx, int cy);

#endif // MENUS_H__
