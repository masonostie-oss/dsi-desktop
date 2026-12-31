// SPDX-License-Identifier: MIT
//
// Drives: the file browser, copy and paste, and undo.

#ifndef DRIVES_H__
#define DRIVES_H__

#define NAME_MAX_LEN 256

typedef struct {
    char name[NAME_MAX_LEN];
    u8 dir;
    u32 size;
    u32 mtime;
} Ent;

extern int MAX_ENTS;
extern Ent *ents;
extern int nents;
extern int fscroll;
extern int fsel;
extern int fdrag_idx;
extern int fdrag_active;
extern int fdrag_sx;
extern int fdrag_sy;

void load_dir(void);
int is_nds(const char *name);
int is_txt(const char *name);
const char *open_path(const char *path);
void path_in_cwd(char *out, size_t outsz, const char *name);
void finder_clamp_scroll(const Window *wn);
void draw_small_file_icon(int x, int y, int dir, u8 fg, u8 bg);
void draw_finder_body(const Window *wn);
int over_trash(int x, int y);
void get_info(void);
void drives_sort_next(void);
int path_is_dir(const char *p);
void clip_take(int cut);
void free_name(char *out, size_t n, const char *dir, const char *name);
void clip_paste(void);
int copy_tick(void);
int copy_busy(void);
void copy_stop(void);
int copy_uses(const char *path);
void path_fix_after_move(const char *from, const char *to);
void open_folder(const char *name, const char *hint);
void drives_undo(void);
void new_folder(void);
void click_finder(Window *wn, int cx, int cy);
void finder_open_sel(void);

#endif // DRIVES_H__
