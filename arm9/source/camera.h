// SPDX-License-Identifier: MIT
//
// Camera, the album, and screenshots.

#ifndef CAMERA_H__
#define CAMERA_H__

extern int cam_on;
extern int cam_pending;
extern int cam_view;
extern int shot_pending;

void album_in_pictures(void);
void cam_enter(void);
void cam_leave(void);
void render_cam_bottom(void);
int cam_frame(u32 down, int tx, int ty);
void open_picture(const char *dir, const char *name);
void take_screenshot(void);
void draw_camera_body(const Window *wn);
void click_camera(Window *wn, int cx, int cy);

#endif // CAMERA_H__
