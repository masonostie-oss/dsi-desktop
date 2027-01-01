// SPDX-License-Identifier: MIT
//
// Boxes that ask something: rename, passwords, leaving, file info.

#include "desktop.h"

static void nds_box_play(void);
static void unlaunch_box(void);

// "Leave the desktop?" (START, or Special > Leave Desktop) and renaming a
// file (Notebook's RENAME, File > Rename in Notebook or Drives). Both sit in
// the middle of the top screen; B or CANCEL closes them.
static char ren_path[PATH_LEN];   // the file being renamed
static char ren_ext[16];          // its extension, kept as it is (".txt")
static char ren_name[33];         // the new name being typed, without the extension
#define DLG3_W 44
#define DLG3_X(i) (DLG_X + 6 + (i) * (DLG3_W + 4))
#define DLGS_W 56                   // three buttons: CANCEL, DON'T SAVE, SAVE
#define DLGS_X(i) (DLG_X + 10 + (i) * (DLGS_W + 6))

// Wi-Fi password (Settings > Wi-Fi > JOIN)
static char pw_ssid[33];
static char pw_text[NET_KEY_MAX + 1];

void ask_password(const char *ssid)
{
    snprintf(pw_ssid, sizeof(pw_ssid), "%s", ssid);
    pw_text[0] = 0;
    dlg_kind = DLGK_PASSWORD;
}

static void pw_join(void)
{
    size_t n = strlen(pw_text);
    if (n == 0) { sound_beep(); return; }
    dlg_kind = DLGK_NONE;
    net_join(pw_ssid, pw_text);
}

void pw_type(char c)
{
    size_t n = strlen(pw_text);
    if (c == '\b') { if (n) pw_text[n - 1] = 0; return; }
    if (c == '\n') { pw_join(); return; }
    if (c < 32 || c > 126) return;
    if (n < NET_KEY_MAX) { pw_text[n] = c; pw_text[n + 1] = 0; }
}

void ask_rename(const char *path)
{
    snprintf(ren_path, sizeof(ren_path), "%s", path);
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    const char *dot = strrchr(base, '.');
    size_t bl = (dot && dot != base) ? (size_t)(dot - base) : strlen(base);
    snprintf(ren_ext, sizeof(ren_ext), "%s", (dot && dot != base) ? dot : "");
    if (bl > sizeof(ren_name) - 1) bl = sizeof(ren_name) - 1;
    memcpy(ren_name, base, bl);
    ren_name[bl] = 0;
    dlg_kind = DLGK_RENAME;
}

void rename_note(void)
{
    if (!note_path[0]) note_save();            // a new note needs a file first
    if (note_path[0]) ask_rename(note_path);
}

void rename_selected(void)
{
    int f = find_win("DRIVES");
    if (f < 0 || fsel < 0 || fsel >= nents || !strcmp(ents[fsel].name, "..")) {
        set_finder_msg("PICK A FILE FIRST");
        sound_beep();
        return;
    }
    char path[PATH_LEN];
    path_in_cwd(path, sizeof(path), ents[fsel].name);
    ask_rename(path);
}

static void do_rename(void)
{
    size_t n = strlen(ren_name);
    while (n && ren_name[n - 1] == ' ') ren_name[--n] = 0;
    char *nm = ren_name;
    while (*nm == ' ') nm++;
    if (!*nm) { set_status("TYPE A NAME FIRST"); sound_beep(); return; }
    char to[PATH_LEN];
    const char *slash = strrchr(ren_path, '/');
    int dl = slash ? (int)(slash - ren_path + 1) : 0;
    snprintf(to, sizeof(to), "%.*s%s%s", dl, ren_path, nm, ren_ext);
    dlg_kind = DLGK_NONE;
    if (strcmp(to, ren_path) == 0) return;
    if (strcasecmp(to, ren_path) != 0 && file_exists(to)) {
        set_status("NAME ALREADY USED");
        set_finder_msg("NAME ALREADY USED");
        sound_beep();
        dlg_kind = DLGK_RENAME;              // try another name
        return;
    }
    const char *busy = file_busy(ren_path);
    if (busy) { set_status(busy); set_finder_msg(busy); sound_beep(); return; }
    if (rename(ren_path, to) != 0) {
        const char *why = file_exists(ren_path) ? "THAT NAME DIDN'T WORK" : "IT ISN'T THERE ANY MORE";
        set_status(why);
        set_finder_msg(why);
        sound_beep();
        return;
    }
    memo_scanned = 0;
    du_set(DU_RENAME, ren_path, to);
    path_fix_after_move(ren_path, to);         // the open note or drawing follows
    int f = find_win("DRIVES");
    if (f >= 0) {
        int keep = fscroll;
        load_dir();
        fscroll = keep;
        finder_clamp_scroll(&wins[f]);
    }
    set_status("RENAMED");
    set_finder_msg("RENAMED");
}

// A key typed while the rename box is up.
void ren_type(char c)
{
    size_t n = strlen(ren_name);
    if (c == '\b') { if (n) ren_name[n - 1] = 0; return; }
    if (c == '\n') { do_rename(); return; }
    if (c < 32 || c > 126 || strchr("\\/:*?\"<>|", c)) return;   // not allowed in file names
    if (n < sizeof(ren_name) - 1) { ren_name[n] = c; ren_name[n + 1] = 0; }
}

static void unlaunch_box(void)
{
    dlg_kind = DLGK_UNLAUNCH;
    unl_hold = 0;
}

// ---- "Save changes?"
// before_losing(what, go) asks about each thing in `what` that would be lost,
// one at a time, and then calls go. CANCEL (or B) forgets about it.
static int save_left = 0, save_now = 0;
static void (*save_go)(void) = NULL;

static void save_next(void)
{
    dlg_kind = DLGK_NONE;
    if ((save_left & LOSE_NOTE) && note_changed()) save_now = LOSE_NOTE;
    else if ((save_left & LOSE_DRAWING) && paint_changed()) save_now = LOSE_DRAWING;
    else if ((save_left & LOSE_JOBS) && jobs_running()) save_now = LOSE_JOBS;
    else {
        void (*go)(void) = save_go;
        save_go = NULL;
        if (go) go();
        return;
    }
    dlg_info[4][0] = 0;
    dlg_kind = DLGK_SAVE;
}

void before_losing(int what, void (*go)(void))
{
    save_left = what;
    save_go = go;
    save_next();
}

// SAVE (or ENTER): the next question only comes when this one is on the card.
void save_yes(void)
{
    int ok = save_now == LOSE_NOTE ? note_save() : save_now == LOSE_DRAWING ? paint_save() : 1;
    if (!ok) { snprintf(dlg_info[4], sizeof(dlg_info[4]), "%s.", save_now == LOSE_NOTE || save_now == LOSE_DRAWING ? not_saved() : "IT COULDN'T BE STOPPED"); return; }
    save_left &= ~save_now;
    save_next();
}

// ---- a question with one way forward: "Remove this bookmark?"
static const char *ask_title, *ask_no, *ask_yes;
static void (*ask_stay)(void), (*ask_go)(void);

void ask_first(const char *title, const char *what, const char *more, const char *yes, void (*go)(void))
{
    ask_two(title, what, more, "CANCEL", yes, NULL, go);
}

// ...and one where both answers do something. B is the first one.
void ask_two(const char *title, const char *what, const char *more, const char *no, const char *yes,
             void (*stay)(void), void (*go)(void))
{
    ask_title = title;
    ask_no = no;
    ask_yes = yes;
    ask_stay = stay;
    ask_go = go;
    clip_copy(dlg_info[0], sizeof(dlg_info[0]), what, (DLG_W - 20) / 4);
    clip_copy(dlg_info[1], sizeof(dlg_info[1]), more, (DLG_W - 20) / 4);
    dlg_kind = DLGK_ASK;
}

// ---- Notebook's EDIT > FIND
static char find_text[33];
static int find_old;                 // still the last search: typing starts a new one

void ask_find(void)
{
    dlg_info[0][0] = 0;
    find_old = 1;
    dlg_kind = DLGK_FIND;
}

static void do_find(void)
{
    if (!find_text[0]) { sound_beep(); return; }
    int r = note_find(find_text);
    if (!r) {
        snprintf(dlg_info[0], sizeof(dlg_info[0]), "IT ISN'T IN THIS NOTE.");
        dlg_kind = DLGK_FIND;
        sound_beep();
        return;
    }
    dlg_kind = DLGK_NONE;
    open_window("NOTEBOOK");
    set_status(r == 2 ? "FOUND, BACK AT THE TOP" : "FOUND");
}

void find_next(void)
{
    if (find_text[0]) do_find();
    else ask_find();
}

void find_type(char c)
{
    size_t n = strlen(find_text);
    dlg_info[0][0] = 0;
    if (find_old && c >= 32) n = 0;
    find_old = 0;
    if (c == '\b') { if (n) find_text[n - 1] = 0; return; }
    if (c == '\n') { do_find(); return; }
    if (c >= 32 && c < 127 && n < sizeof(find_text) - 1) { find_text[n] = c; find_text[n + 1] = 0; }
}

void draw_dialog(void)
{
    if (dlg_kind == DLGK_NONE) return;
    rect(DLG_X + 2, DLG_Y + 2, DLG_W, DLG_H, BLACK);
    rect(DLG_X, DLG_Y, DLG_W, DLG_H, WHITE);
    frame_rect(DLG_X, DLG_Y, DLG_W, DLG_H, BLACK);
    frame_rect(DLG_X + 2, DLG_Y + 2, DLG_W - 4, DLG_H - 4, BLACK);
    if (dlg_kind == DLGK_LEAVE) {
        text_s(DLG_X + 10, DLG_Y + 8, "LEAVE THE DESKTOP?", BLACK, 2);
        text(DLG_X + 10, DLG_Y + 25, "TWILIGHT OPENS TWILIGHT MENU++.", BLACK);
        text(DLG_X + 10, DLG_Y + 33, isDSiMode() ? "UNLAUNCH RESTARTS INTO ITS MENU." : "UNLAUNCH NEEDS A DSI.", BLACK);
        draw_button(DLG3_X(0), DLG_BTN_Y, DLG3_W, "CANCEL");
        draw_button(DLG3_X(1), DLG_BTN_Y, DLG3_W, "SHUT DOWN");
        draw_button(DLG3_X(2), DLG_BTN_Y, DLG3_W, "TWILIGHT");
        draw_button(DLG3_X(3), DLG_BTN_Y, DLG3_W, "UNLAUNCH");
        frame_rect(DLG3_X(0) - 2, DLG_BTN_Y - 2, DLG3_W + 4, NB_H + 4, BLACK);
    } else if (dlg_kind == DLGK_SAVE) {
        char nm[48];
        const char *p = save_now == LOSE_NOTE ? note_path : paint_file;
        if (save_now == LOSE_JOBS) {
            text_s(DLG_X + 10, DLG_Y + 8, "STILL WORKING", BLACK, 2);
            text(DLG_X + 10, DLG_Y + 25, jobs_running(), BLACK);
            text(DLG_X + 10, DLG_Y + 33, rec_on ? "STOPPING KEEPS WHAT IT HAS SO FAR." :
                 trash_emptying() && !copy_busy() ? "STOPPING LEAVES THE REST IN THE TRASH." : "STOPPING LEAVES OUT WHAT ISN'T DONE.", BLACK);
        } else {
            text_s(DLG_X + 10, DLG_Y + 8, "SAVE CHANGES?", BLACK, 2);
            clip_copy(nm, sizeof(nm), p[0] ? file_name_of(p) : save_now == LOSE_NOTE ? "A NEW NOTE" : "A NEW DRAWING", 44);
            text(DLG_X + 10, DLG_Y + 25, nm, BLACK);
            text(DLG_X + 10, DLG_Y + 33, dlg_info[4][0] ? dlg_info[4] : "IT ISN'T ON THE CARD YET.", BLACK);
        }
        draw_button(DLGS_X(0), DLG_BTN_Y, DLGS_W, "CANCEL");
        draw_button(DLGS_X(1), DLG_BTN_Y, DLGS_W, save_now == LOSE_JOBS ? "STOP IT" : "DON'T SAVE");
        if (save_now != LOSE_JOBS) draw_button(DLGS_X(2), DLG_BTN_Y, DLGS_W, "SAVE");
        frame_rect(DLGS_X(save_now == LOSE_JOBS ? 0 : 2) - 2, DLG_BTN_Y - 2, DLGS_W + 4, NB_H + 4, BLACK);
    } else if (dlg_kind == DLGK_UNLAUNCH) {
        text_s(DLG_X + 10, DLG_Y + 8, "HOLD A AND B", BLACK, 2);
        text(DLG_X + 10, DLG_Y + 25, "KEEP HOLDING THEM: THE DSI RESTARTS", BLACK);
        text(DLG_X + 10, DLG_Y + 33, "AND UNLAUNCH'S MENU OPENS.", BLACK);
        int pw = DLG_W - 20;
        frame_rect(DLG_X + 10, DLG_BTN_Y - 2, pw - DLG_BTN_W - 8, 7, BLACK);
        rect(DLG_X + 11, DLG_BTN_Y - 1, (pw - DLG_BTN_W - 10) * unl_hold / 45, 5, colour_ui() ? HI : BLACK);
        draw_button(DLG_DELETE_X, DLG_BTN_Y, DLG_BTN_W, "CANCEL");
    } else if (dlg_kind == DLGK_NDS) {
        for (int i = 0; i < 5; i++) text(DLG_X + 10, DLG_Y + 7 + i * 8, dlg_info[i], BLACK);
        draw_button(DLG_CANCEL_X, DLG_BTN_Y, DLG_BTN_W, "CLOSE");
        draw_button(DLG_DELETE_X, DLG_BTN_Y, DLG_BTN_W, "PLAY");
        frame_rect(DLG_DELETE_X - 2, DLG_BTN_Y - 2, DLG_BTN_W + 4, NB_H + 4, BLACK);
    } else if (dlg_kind == DLGK_ASK) {
        text_s(DLG_X + 10, DLG_Y + 8, ask_title, BLACK, 2);
        text(DLG_X + 10, DLG_Y + 25, dlg_info[0], BLACK);
        text(DLG_X + 10, DLG_Y + 33, dlg_info[1], BLACK);
        draw_button(DLG_CANCEL_X, DLG_BTN_Y, DLG_BTN_W, ask_no);
        draw_button(DLG_DELETE_X, DLG_BTN_Y, DLG_BTN_W, ask_yes);
        frame_rect((ask_stay ? DLG_DELETE_X : DLG_CANCEL_X) - 2, DLG_BTN_Y - 2, DLG_BTN_W + 4, NB_H + 4, BLACK);
    } else if (dlg_kind == DLGK_FIND) {
        text_s(DLG_X + 10, DLG_Y + 6, "FIND", BLACK, 2);
        text(DLG_X + 70, DLG_Y + 9, "TYPE ON KEYS, ENTER = FIND", BLACK);
        frame_rect(DLG_X + 8, DLG_Y + 22, DLG_W - 16, 11, BLACK);
        char shown[40];
        snprintf(shown, sizeof(shown), "%s%s", find_text, (frame & 16) ? "_" : "");
        text(DLG_X + 11, DLG_Y + 25, shown, BLACK);
        text(DLG_X + 10, DLG_BTN_Y + 2, dlg_info[0], BLACK);
        draw_button(DLG_CANCEL_X, DLG_BTN_Y, DLG_BTN_W, "CANCEL");
        draw_button(DLG_DELETE_X, DLG_BTN_Y, DLG_BTN_W, "FIND");
        frame_rect(DLG_DELETE_X - 2, DLG_BTN_Y - 2, DLG_BTN_W + 4, NB_H + 4, BLACK);
    } else if (dlg_kind == DLGK_INFO) {
        for (int i = 0; i < 5; i++) text(DLG_X + 10, DLG_Y + 7 + i * 8, dlg_info[i], BLACK);
        draw_button(DLG_DELETE_X, DLG_BTN_Y, DLG_BTN_W, "OK");
        frame_rect(DLG_DELETE_X - 2, DLG_BTN_Y - 2, DLG_BTN_W + 4, NB_H + 4, BLACK);
    } else if (dlg_kind == DLGK_PASSWORD) {
        text_s(DLG_X + 10, DLG_Y + 6, "PASSWORD", BLACK, 2);
        char t[48];
        clip_copy(t, sizeof(t), pw_ssid, (DLG_W - 90) / 4);
        for (char *c = t; *c; c++) *c = (char)toupper((unsigned char)*c);
        text(DLG_X + 80, DLG_Y + 9, t, BLACK);
        frame_rect(DLG_X + 8, DLG_Y + 22, DLG_W - 16, 11, BLACK);
        char shown[NET_KEY_MAX + 3];
        snprintf(shown, sizeof(shown), "%s%s", pw_text, (frame & 16) ? "_" : "");
        const char *src = shown;
        while (text_w(src) > DLG_W - 22) src++;
        text(DLG_X + 11, DLG_Y + 25, src, BLACK);
        text(DLG_X + 10, DLG_Y + 36, "TYPE ON KEYS (SHIFT FOR CAPITALS)", BLACK);
        draw_button(DLG_CANCEL_X, DLG_BTN_Y, DLG_BTN_W, "CANCEL");
        draw_button(DLG_DELETE_X, DLG_BTN_Y, DLG_BTN_W, "JOIN");
        frame_rect(DLG_DELETE_X - 2, DLG_BTN_Y - 2, DLG_BTN_W + 4, NB_H + 4, BLACK);
    } else {
        text_s(DLG_X + 10, DLG_Y + 6, "RENAME", BLACK, 2);
        text(DLG_X + 70, DLG_Y + 9, "TYPE ON KEYS, ENTER = OK", BLACK);
        frame_rect(DLG_X + 8, DLG_Y + 22, DLG_W - 16, 11, BLACK);
        char shown[64];
        snprintf(shown, sizeof(shown), "%s%s%s", ren_name, (frame & 16) ? "_" : " ", ren_ext);
        const char *src = shown;
        while (text_w(src) > DLG_W - 22) src++;
        text(DLG_X + 11, DLG_Y + 25, src, BLACK);
        draw_button(DLG_CANCEL_X, DLG_BTN_Y, DLG_BTN_W, "CANCEL");
        draw_button(DLG_DELETE_X, DLG_BTN_Y, DLG_BTN_W, "RENAME");
        frame_rect(DLG_DELETE_X - 2, DLG_BTN_Y - 2, DLG_BTN_W + 4, NB_H + 4, BLACK);
    }
}

// B: closes the box, which is its first answer.
void dialog_b(void)
{
    int k = dlg_kind;
    dlg_kind = DLGK_NONE;
    if (k == DLGK_ASK && ask_stay) ask_stay();
}

void dialog_click(int cx, int cy)
{
    if (dlg_kind == DLGK_SAVE) {
        if (in_rect(cx, cy, DLGS_X(0), DLG_BTN_Y, DLGS_W, NB_H)) { dlg_kind = DLGK_NONE; save_go = NULL; }
        else if (in_rect(cx, cy, DLGS_X(1), DLG_BTN_Y, DLGS_W, NB_H)) { save_left &= ~save_now; save_next(); }
        else if (save_now != LOSE_JOBS && in_rect(cx, cy, DLGS_X(2), DLG_BTN_Y, DLGS_W, NB_H)) save_yes();
        return;
    }
    if (dlg_kind == DLGK_NDS) {
        if (in_rect(cx, cy, DLG_CANCEL_X, DLG_BTN_Y, DLG_BTN_W, NB_H)) dlg_kind = DLGK_NONE;
        else if (in_rect(cx, cy, DLG_DELETE_X, DLG_BTN_Y, DLG_BTN_W, NB_H)) nds_box_play();
        return;
    }
    if (dlg_kind == DLGK_ASK || dlg_kind == DLGK_FIND) {
        if (in_rect(cx, cy, DLG_CANCEL_X, DLG_BTN_Y, DLG_BTN_W, NB_H)) dialog_b();
        else if (in_rect(cx, cy, DLG_DELETE_X, DLG_BTN_Y, DLG_BTN_W, NB_H)) {
            if (dlg_kind == DLGK_FIND) { do_find(); return; }
            dlg_kind = DLGK_NONE;
            ask_go();
        }
        return;
    }
    if (dlg_kind == DLGK_INFO) {
        if (in_rect(cx, cy, DLG_DELETE_X, DLG_BTN_Y, DLG_BTN_W, NB_H)) dlg_kind = DLGK_NONE;
        return;
    }
    if (dlg_kind == DLGK_LEAVE) {
        if (in_rect(cx, cy, DLG3_X(0), DLG_BTN_Y, DLG3_W, NB_H)) dlg_kind = DLGK_NONE;
        else if (in_rect(cx, cy, DLG3_X(1), DLG_BTN_Y, DLG3_W, NB_H)) {
            dlg_kind = DLGK_NONE;
            ask_shut_down();
        } else if (in_rect(cx, cy, DLG3_X(2), DLG_BTN_Y, DLG3_W, NB_H)) {
            dlg_kind = DLGK_NONE;
            go_twilight();
        } else if (in_rect(cx, cy, DLG3_X(3), DLG_BTN_Y, DLG3_W, NB_H)) {
            if (!isDSiMode()) { sound_beep(); return; }
            dlg_kind = DLGK_NONE;
            before_losing(LOSE_ALL, unlaunch_box);
        }
    } else if (dlg_kind == DLGK_UNLAUNCH) {
        if (in_rect(cx, cy, DLG_DELETE_X, DLG_BTN_Y, DLG_BTN_W, NB_H)) dlg_kind = DLGK_NONE;
    } else if (dlg_kind == DLGK_RENAME) {
        if (in_rect(cx, cy, DLG_CANCEL_X, DLG_BTN_Y, DLG_BTN_W, NB_H)) dlg_kind = DLGK_NONE;
        else if (in_rect(cx, cy, DLG_DELETE_X, DLG_BTN_Y, DLG_BTN_W, NB_H)) do_rename();
    } else if (dlg_kind == DLGK_PASSWORD) {
        if (in_rect(cx, cy, DLG_CANCEL_X, DLG_BTN_Y, DLG_BTN_W, NB_H)) dlg_kind = DLGK_NONE;
        else if (in_rect(cx, cy, DLG_DELETE_X, DLG_BTN_Y, DLG_BTN_W, NB_H)) pw_join();
    }
}

// Returns 1 when the click was used by the menus.
int menu_click(int cx, int cy)
{
    menus_refresh();
    if (menu_open >= 0) {
        int m = menu_open;
        int i = menu_item_at(m, cx, cy);
        menu_open = -1;
        if (i >= 0) {
            menu_run(m, i);
            return 1;
        }
        if (cy >= MENU_H) return 1;      // a click outside just closes the menu
    }
    if (cy < MENU_H) {
        if (cx >= PP_ICON_X - 1 && cx < PP_ICON_X + PP_ICON_W + 1) {
            pp_open();
            return 1;
        }
        if (cx >= W - BATT_W - 5) {                  // the battery: Settings > Display
            set_tab = SET_DISPLAY;
            open_window("SETTINGS");
            return 1;
        }
        if (cx >= menu_clock_x - 2) {                // the clock: Time
            open_window("TIME");
            return 1;
        }
        for (int m = 0; m < NMENUS; m++)
            if (cx >= menus[m].x && cx < menus[m].x + menu_title_w(m)) {
                menu_open = m;
                return 1;
            }
        return 1;
    }
    return 0;
}

// ---- Drives: double-click an .nds. A box says what it is; PLAY starts it
// the way Arcade would (nds-bootstrap for games, our launcher for apps).
static Game nds_game;
static u8 nds_game_kind;

// Start a .nds or .gba file right away. NULL when it's on its way, or a
// short reason it can't.
const char *game_start(const char *path)
{
    const char *name = file_name_of(path);
    if (strlen(path) >= sizeof(nds_game.path)) return "ITS NAME IS TOO LONG";
    memset(&nds_game, 0, sizeof(nds_game));
    size_t bl = strlen(name) - 4;                       // without the ending
    if (bl > sizeof(nds_game.name) - 1) bl = sizeof(nds_game.name) - 1;
    memcpy(nds_game.name, name, bl);
    strcpy(nds_game.path, path);
    nds_game_kind = nds_game.kind = is_gba(name) ? ARC_KIND_GBA : arc_kind_of(path);
    return arc_play_game(&nds_game, nds_game_kind);
}

void nds_box_open(const char *name)
{
    char path[PATH_LEN];
    path_in_cwd(path, sizeof(path), name);
    u8 h[0x40];
    FILE *f = fopen(path, "rb");
    if (!f) { set_finder_msg("COULDN'T OPEN IT"); sound_beep(); return; }
    size_t n = fread(h, 1, sizeof(h), f);
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fclose(f);
    if (n < sizeof(h)) { set_finder_msg("NOT A DS PROGRAM"); sound_beep(); return; }

    memset(&nds_game, 0, sizeof(nds_game));
    size_t bl = strlen(name) - 4;                       // without ".nds"
    if (bl > sizeof(nds_game.name) - 1) bl = sizeof(nds_game.name) - 1;
    memcpy(nds_game.name, name, bl);
    clip_copy(nds_game.path, sizeof(nds_game.path), path, (int)sizeof(nds_game.path) - 1);
    nds_game_kind = arc_kind_of(path);
    nds_game.kind = nds_game_kind;

    char nm[48];
    clip_copy(nm, sizeof(nm), name, (DLG_W - 20) / 4);
    snprintf(dlg_info[0], sizeof(dlg_info[0]), "%s", nm);
    const char *kind = nds_game_kind == ARC_KIND_GAME ? "DS GAME" :
                       nds_game_kind == ARC_KIND_DSIWARE ? "DSIWARE" :
                       nds_game_kind == ARC_KIND_APP ? "HOMEBREW APP" : "UNKNOWN";
    snprintf(dlg_info[1], sizeof(dlg_info[1]), "KIND: %s", kind);
    unsigned unit = h[0x12];
    snprintf(dlg_info[2], sizeof(dlg_info[2]), "RUNS ON: %s",
             unit == 0x00 ? "DS AND DSI" : unit == 0x02 ? "DS AND DSI (DSI EXTRAS)" :
             unit == 0x03 ? "DSI ONLY" : "?");
    if (size >= 1024 * 1024)
        snprintf(dlg_info[3], sizeof(dlg_info[3]), "SIZE: %ld.%ld MB", size >> 20, ((size & 0xFFFFF) * 10) >> 20);
    else
        snprintf(dlg_info[3], sizeof(dlg_info[3]), "SIZE: %ld KB", (size + 1023) / 1024);
    snprintf(dlg_info[4], sizeof(dlg_info[4]), "PLAY STARTS IT LIKE ARCADE DOES.");
    for (int i = 0; i < 5; i++)
        for (char *c = dlg_info[i]; *c; c++) *c = (char)toupper((unsigned char)*c);
    dlg_kind = DLGK_NDS;
}

static void nds_box_play(void)
{
    dlg_kind = DLGK_NONE;
    const char *err = arc_play_game(&nds_game, nds_game_kind);
    if (err) { set_finder_msg(err); set_status(err); sound_beep(); return; }
    set_status("STARTING...");
}
