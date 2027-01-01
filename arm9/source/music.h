// SPDX-License-Identifier: MIT
//
// Listen's player: streams a WAV file from the SD card in the background.

#ifndef MUSIC_H__
#define MUSIC_H__

#include <nds/ndstypes.h>

#define MUSIC_STOPPED 0
#define MUSIC_PLAYING 1
#define MUSIC_PAUSED  2

const char *music_open(const char *path); // NULL when ready, else why not
void music_play_from(u32 frame);          // start (or jump) to this frame
void music_pause(void);
void music_resume(void);
void music_stop(void);                    // stop and close the file
void music_close(void);
int  music_update(void);                  // once a frame; 1 = the song ended
void music_keepalive(void);               // top up during long jobs
int  music_state(void);
const char *music_path(void);             // the file that is open, or ""
u32  music_pos(void);                     // frames played so far
u32  music_len(void);                     // frames in the song
u32  music_rate(void);                    // frames per second
int  music_stereo(void);

#endif // MUSIC_H__
