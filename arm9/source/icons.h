// icons.h - 11x11 1-bit icons, one u16 per row.
// Bit 10 = leftmost pixel (x=0), bit 0 = x=10. 1 = black.
// Pixel test: (icon[y] >> (10 - x)) & 1
#pragma once
#include <stdint.h>

#define ICON_W 11
#define ICON_H 11

// trash
//       ###    
//    ######### 
//     #######  
//     # # # #  
//     # # # #  
//     # # # #  
//     # # # #  
//     # # # #  
//     # # # #  
//     # # # #  
//     #######  
static const uint16_t icon_trash[ICON_H] = { 0x070, 0x3FE, 0x1FC, 0x154, 0x154, 0x154, 0x154, 0x154, 0x154, 0x154, 0x1FC };

// hdd
//              
//    ######### 
//   #         #
//   #         #
//   #         #
//   ###########
//   #         #
//   # ####  # #
//   #         #
//   ###########
//              
static const uint16_t icon_hdd[ICON_H] = { 0x000, 0x3FE, 0x401, 0x401, 0x401, 0x7FF, 0x401, 0x5E5, 0x401, 0x7FF, 0x000 };

// notes
//    #######   
//    #     ##  
//    #     ### 
//    #       # 
//    #       # 
//    # ####  # 
//    #       # 
//    # ####  # 
//    #       # 
//    # ##    # 
//    ######### 
static const uint16_t icon_notes[ICON_H] = { 0x3F8, 0x20C, 0x20E, 0x202, 0x202, 0x2F2, 0x202, 0x2F2, 0x202, 0x2C2, 0x3FE };

// camera
//              
//      #####   
//   ###########
//   #         #
//   #   ###   #
//   #  #   #  #
//   #  #   #  #
//   #  #   #  #
//   #   ###   #
//   #         #
//   ###########
static const uint16_t icon_camera[ICON_H] = { 0x000, 0x0F8, 0x7FF, 0x401, 0x471, 0x489, 0x489, 0x489, 0x471, 0x401, 0x7FF };

// paint
//            ##
//           ###
//          ### 
//         ###  
//        ###   
//       #####  
//     ####     
//    #####     
//    ###       
//   ##         
//              
static const uint16_t icon_paint[ICON_H] = { 0x003, 0x007, 0x00E, 0x01C, 0x038, 0x07C, 0x1E0, 0x3E0, 0x380, 0x600, 0x000 };

// sound
//              
//        #   # 
//       ##  # #
//    #### # # #
//    #  # # # #
//    #  # # # #
//    #  # # # #
//    #### # # #
//       ##  # #
//        #   # 
//              
static const uint16_t icon_sound[ICON_H] = { 0x000, 0x022, 0x065, 0x3D5, 0x255, 0x255, 0x255, 0x3D5, 0x065, 0x022, 0x000 };

// listen (two beamed notes)
//
//     ######
//     ######
//     #    #
//     #    #
//     #    #
//   ###  ###
//  #### ####
//  #### ####
//   ##   ##
//
static const uint16_t icon_listen[ICON_H] = { 0x000, 0x07E, 0x07E, 0x042, 0x042, 0x042, 0x1CE, 0x3DE, 0x3DE, 0x18C, 0x000 };

// time (clock face)
//    #####
//   #     #
//  #   #   #
// #    #    #
// #    #    #
// #    ###  #
// #         #
// #         #
//  #       #
//   #     #
//    #####
static const uint16_t icon_clock[ICON_H] = { 0x0F8, 0x104, 0x222, 0x421, 0x421, 0x439, 0x401, 0x401, 0x202, 0x104, 0x0F8 };

// web (a globe)
//    #####
//   #  #  #
//  #  # #  #
// #  #   #  #
// ###########
// #  #   #  #
// #  #   #  #
// ###########
//  #  # #  #
//   #  #  #
//    #####
static const uint16_t icon_globe[ICON_H] = { 0x0F8, 0x124, 0x252, 0x489, 0x7FF, 0x489, 0x489, 0x7FF, 0x252, 0x124, 0x0F8 };

// arcade (game controller)
//              
//    ######### 
//   #         #
//   #  #   #  #
//   # ### # # #
//   #  #   #  #
//   #         #
//    ###   ### 
//    # #   # # 
//     #     #  
//              
static const uint16_t icon_arcade[ICON_H] = { 0x000, 0x3FE, 0x401, 0x489, 0x5D5, 0x489, 0x401, 0x38E, 0x28A, 0x104, 0x000 };

// settings (gear)
static const uint16_t icon_gear[ICON_H] = { 0x070, 0x2FA, 0x1FC, 0x38E, 0x707, 0x707, 0x707, 0x38E, 0x1FC, 0x2FA, 0x070 };

// calculator
//   #########
//   #       #
//   # ##### #
//   #       #
//   # # # # #
//   #       #
//   # # # # #
//   #       #
//   # # # # #
//   #       #
//   #########
static const uint16_t icon_calc[ICON_H] = { 0x3FE, 0x202, 0x2FA, 0x202, 0x2AA, 0x202, 0x2AA, 0x202, 0x2AA, 0x202, 0x3FE };
static const uint16_t icon_mic[ICON_H] = { 0x070, 0x088, 0x0A8, 0x088, 0x0A8, 0x28A, 0x272, 0x104, 0x0F8, 0x020, 0x0F8 };
static const uint16_t icon_xfer[ICON_H] = { 0x100, 0x384, 0x544, 0x104, 0x104, 0x104, 0x104, 0x104, 0x115, 0x10E, 0x004 };

// utilities (wrench and screwdriver crossed)
static const uint16_t icon_tools[ICON_H] = { 0x603, 0x706, 0x38C, 0x1D8, 0x0F0, 0x060, 0x0F0, 0x1B8, 0x31C, 0x60E, 0x406 };
