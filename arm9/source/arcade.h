// SPDX-License-Identifier: MIT
//
// Arcade: the game list, tiles, per-game options and starting games.

#ifndef ARCADE_H__
#define ARCADE_H__

#define ARC_PATH_LEN  260
#define ARC_NAME_LEN  64
#define ARC_KIND_APP  0
#define ARC_KIND_GAME 1
#define ARC_KIND_DSIWARE 2
#define ARC_KIND_GBA  4
#define NO_DOT 0xFFFFFFFFu   // a see-through dot in game_pic()

// The two tabs at the top of the window
#define ARC_TAB_NDS 0

typedef struct {
    char name[ARC_NAME_LEN];   // file name without .nds
    char path[ARC_PATH_LEN];   // full path, "sd:/..."
    u8 kind;                   // ARC_KIND_*, worked out when first shown
} Game;

extern int arc_view;
extern Game *games;
extern int ngames;
extern int arc_tab;
extern int arc_scanned;
extern int arc_scroll;
extern int arc_sel;
extern char arc_msg[32];
extern int arcade_go;
extern char own_path[260];
extern int arc_info;

void set_arc_msg(const char *s);
int str_icmp(const char *a, const char *b);
void arcade_scan(void);
Game *arc_list(void);
int arc_count(void);
u8 arc_kind_of(const char *path);
int file_exists(const char *p);
const char *arc_play_game(Game *g, u8 k);
void arcade_play(int i);
void arcade_double(int i);
int is_gba(const char *name);
u32 *game_pic(const char *path);
u8 icon_colour(u32 rgb, int x, int y);
int arcade_play_path(const char *path);
void arc_clamp_scroll(const Window *wn);
void at_keep_visible(const Window *wn);
void draw_arcade_body(const Window *wn);
void click_arcade(Window *wn, int cx, int cy);

#endif // ARCADE_H__
