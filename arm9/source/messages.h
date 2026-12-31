// SPDX-License-Identifier: MIT
//
// Messages: every short line the desktop tells you goes through here.

#ifndef MESSAGES_H__
#define MESSAGES_H__

// Show `text` in an app's own message line (box, n bytes) until *until, and
// keep it for About > MESSAGES. app NULL = whatever is in front.
void message(char *box, size_t n, int *until, int frames, const char *app, const char *text);

const char *card_why(void);            // after a write that failed: what the card's trouble is
const char *not_saved(void);           // "NOT SAVED: CARD IS FULL"
const char *cant_read(const char *path);

#define MSG_KEEP 24
typedef struct { char text[48]; char app[14]; u8 h, m; } Message;
extern int msg_n;                      // how many are kept
const Message *message_at(int i);      // 0 = the newest

#endif // MESSAGES_H__
