// SPDX-License-Identifier: MIT
//
// Messages: every short line the desktop tells you goes through here.
//
// Each app still shows its own in its window, but all of them are kept in one
// list, so one that was gone too soon can be read again in About > MESSAGES.

#include "desktop.h"
#include <sys/statvfs.h>

static Message kept[MSG_KEEP];
static int next_at = 0, last_frame = -1000;
int msg_n = 0;

const Message *message_at(int i) { return &kept[(next_at - 1 - i + 2 * MSG_KEEP) % MSG_KEEP]; }

void message(char *box, size_t n, int *until, int frames, const char *app, const char *text)
{
    clip_copy(box, n, text, (int)n - 1);
    if (until) *until = frame + frames;
    size_t l = strlen(text);
    // "SAVING..." and "COPYING 40%" are on their way to something else
    if (!l || text[l - 1] == '%' || (l > 3 && !strcmp(text + l - 3, "..."))) return;
    // the same words again, or the same thing said in two places
    if (msg_n && frame - last_frame < 60 && !strncmp(message_at(0)->text, text, sizeof(kept[0].text) - 1)) return;
    const Window *fw = front_win();
    if (!app) app = fw ? fw->app->title : "DESKTOP";
    Message *m = &kept[next_at];
    struct tm t;
    now_tm(&t);
    clip_copy(m->text, sizeof(m->text), text, (int)sizeof(m->text) - 1);
    clip_copy(m->app, sizeof(m->app), app, (int)sizeof(m->app) - 1);
    m->h = (u8)t.tm_hour;
    m->m = (u8)t.tm_min;
    next_at = (next_at + 1) % MSG_KEEP;
    if (msg_n < MSG_KEEP) msg_n++;
    last_frame = frame;
}

const char *card_why(void)
{
    struct statvfs v;
    find_card_root();
    if (!sd_ok || statvfs(card_root, &v) != 0) return "NO CARD";
    if (v.f_flag & ST_RDONLY) return "CARD IS LOCKED";
    if ((u64)v.f_bavail * v.f_frsize < 128 * 1024) return "CARD IS FULL";
    return "CARD ERROR";
}

const char *not_saved(void)
{
    static char m[32];
    snprintf(m, sizeof(m), "NOT SAVED: %s", card_why());
    return m;
}

const char *cant_read(const char *path)
{
    return file_exists(path) ? "THE CARD COULDN'T READ IT" : "IT ISN'T THERE ANY MORE";
}
