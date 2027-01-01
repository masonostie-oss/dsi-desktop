// icons.h - 11x11 1-bit icons, one u16 per row.
// Bit 10 = leftmost pixel (x=0), bit 0 = x=10. 1 = black.
// Pixel test: (icon[y] >> (10 - x)) & 1
#pragma once
#include <stdint.h>

#define ICON_W 11
#define ICON_H 11

extern const uint16_t icon_trash[ICON_H];
extern const uint16_t icon_hdd[ICON_H];
extern const uint16_t icon_notes[ICON_H];
extern const uint16_t icon_camera[ICON_H];
extern const uint16_t icon_paint[ICON_H];
extern const uint16_t icon_sound[ICON_H];
extern const uint16_t icon_listen[ICON_H];
extern const uint16_t icon_clock[ICON_H];
extern const uint16_t icon_globe[ICON_H];
extern const uint16_t icon_arcade[ICON_H];
extern const uint16_t icon_gear[ICON_H];
extern const uint16_t icon_calc[ICON_H];
extern const uint16_t icon_mic[ICON_H];
extern const uint16_t icon_xfer[ICON_H];
extern const uint16_t icon_tools[ICON_H];
extern const uint16_t icon_folder[ICON_H];
extern const uint16_t icon_file[ICON_H];
extern const uint16_t icon_cart[ICON_H];
extern const uint16_t icon_gba[ICON_H];
extern const uint16_t icon_picture[ICON_H];
