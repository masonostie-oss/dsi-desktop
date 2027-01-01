// SPDX-License-Identifier: MIT
//
// Leaving the desktop: starting programs, TWiLight Menu++, restarting.

#include "desktop.h"

// Double-click an .nds in Drives: a box says what it is, and PLAY starts it
// the same way Arcade does (see nds_box_open below). Nothing in Notebook is
// touched.

int nds_staged = 0;   // launch.c holds a program in staging, ready to go

u32 rd32(const u8 *b, int off)
{
    return (u32)b[off] | ((u32)b[off + 1] << 8) |
           ((u32)b[off + 2] << 16) | ((u32)b[off + 3] << 24);
}

// launch_go() does not return on success. While it runs, the white of both
// screens changes colour to show how far it got (see launch.h):
// red, yellow, green, cyan, blue, magenta. The colour it stops on is the step
// that failed.
const char *launch_staged(void)
{
    if (!nds_staged) return "STAGE FIRST";
    finish_files();
    music_stop();
    net_off();
    sound_stop_all();                 // the new program starts in silence
    pp_light(0);                      // and with PopPol's talk light off
    launch_result_t r = launch_go(NULL);
    soundEnable();                    // still here, so the launch failed
    return launch_result_str(r);
}

// The top of the card, e.g. "sd:/". root_path is the folder the desktop was
// started from (libnds starts a program in its own folder), so it can't be
// used for card-wide paths like sd:/_nds/.
char card_root[8] = "sd:/";
void find_card_root(void)
{
    const char *src = own_path[0] ? own_path : root_path;
    const char *c = strstr(src, ":/");
    if (c && c - src > 0 && c - src < 5) {
        size_t n = (size_t)(c - src) + 2;
        memcpy(card_root, src, n);
        card_root[n] = 0;
    }
}

// ---- nothing half-done is left behind
// What is being written to the card right now, in words, or NULL.
const char *jobs_running(void)
{
    if (rec_on) return "A VOICE MEMO IS RECORDING.";
    if (copy_busy()) return "FILES ARE STILL BEING COPIED.";
    if (trash_emptying()) return "THE TRASH IS STILL BEING EMPTIED.";
    if (xf_state == 2 && xfer_info()->dir == XFER_RECEIVING) return "A FILE IS STILL ARRIVING.";
    return NULL;
}

// Close every file that is open for writing: a recording is kept, a copy or
// an arriving file that isn't whole is taken away again.
void finish_files(void)
{
    memo_finish_now();
    copy_stop();
    trash_stop();
    note_backup_drop();
    if (xf_state == 2) { xfer_stop(); xf_state = 0; }
}

// Is this file, or something in this folder, in use? Moving or deleting an
// open file can damage the card's file table, so the answer is a reason to
// say no. A song that is playing is simply stopped.
int path_under(const char *p, const char *top)
{
    size_t n = strlen(top);
    return n && p[0] && !strncasecmp(p, top, n) && (!p[n] || p[n] == '/' || top[n - 1] == '/');
}

const char *file_busy(const char *path)
{
    if (memo_recording_to() && path_under(memo_recording_to(), path)) return "IT'S STILL RECORDING";
    if (copy_uses(path)) return "IT'S STILL BEING COPIED";
    if (trash_emptying()) {
        char td[64];
        trash_dir_for(card_root, td, sizeof(td));
        if (path_under(path, td) || path_under(td, path)) return "THE TRASH IS BEING EMPTIED";
    }
    if (xf_state == 2 && xfer_info()->dir != XFER_IDLE &&
        (path_is_dir(path) || !strncasecmp(file_name_of(path), (const char *)xfer_info()->name, sizeof(xfer_info()->name) - 1)))
        return "FILE TRANSFER IS USING IT";
    if (path_under(music_path(), path)) listen_stop();
    return NULL;
}

static void shut_down_now(void)
{
    finish_files();
    music_stop();
    net_off();
    systemShutDown();
}
void ask_shut_down(void) { before_losing(LOSE_ALL, shut_down_now); }

static void twilight_exit(void)
{
    finish_files();
    music_stop();
    net_off();
    exit(0);
}

// Go to TWiLight Menu++. Its launcher lives at <card>/BOOT.NDS, so start that
// with our own launcher. This works whoever started the desktop (TWiLight,
// or Unlaunch when the desktop is the DSi's startup app). Only if BOOT.NDS
// can't be started do we fall back to exit(), which returns to whatever
// loader started us.
void go_twilight(void)
{
    char p[ARC_PATH_LEN];
    find_card_root();
    snprintf(p, sizeof(p), "%sBOOT.NDS", card_root);
    if (sd_ok && file_exists(p) && launch_stage(p) == LAUNCH_OK) {
        nds_staged = 1;
        arcade_go = 1;           // the main loop does the hand-off
        set_status("TO TWILIGHT");
        return;
    }
    before_losing(LOSE_ALL, twilight_exit);
}

// Badge menu > RESTART DESKTOP: start our own .nds again.
void restart_desktop(void)
{
    if (sd_ok && own_path[0] && file_exists(own_path) && launch_stage(own_path) == LAUNCH_OK) {
        nds_staged = 1;
        arcade_go = 1;
        set_status("RESTARTING");
        return;
    }
    set_status("CAN'T RESTART FROM HERE");
    sound_beep();
}
