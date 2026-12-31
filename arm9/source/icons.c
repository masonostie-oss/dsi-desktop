// The icons drawn by hand as 11x11 dots (see icons.h).

#include "icons.h"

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
const uint16_t icon_trash[ICON_H] = { 0x070, 0x3FE, 0x1FC, 0x154, 0x154, 0x154, 0x154, 0x154, 0x154, 0x154, 0x1FC };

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
const uint16_t icon_hdd[ICON_H] = { 0x000, 0x3FE, 0x401, 0x401, 0x401, 0x7FF, 0x401, 0x5E5, 0x401, 0x7FF, 0x000 };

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
const uint16_t icon_notes[ICON_H] = { 0x3F8, 0x20C, 0x20E, 0x202, 0x202, 0x2F2, 0x202, 0x2F2, 0x202, 0x2C2, 0x3FE };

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
const uint16_t icon_camera[ICON_H] = { 0x000, 0x0F8, 0x7FF, 0x401, 0x471, 0x489, 0x489, 0x489, 0x471, 0x401, 0x7FF };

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
const uint16_t icon_paint[ICON_H] = { 0x003, 0x007, 0x00E, 0x01C, 0x038, 0x07C, 0x1E0, 0x3E0, 0x380, 0x600, 0x000 };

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
const uint16_t icon_sound[ICON_H] = { 0x000, 0x022, 0x065, 0x3D5, 0x255, 0x255, 0x255, 0x3D5, 0x065, 0x022, 0x000 };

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
const uint16_t icon_listen[ICON_H] = { 0x000, 0x07E, 0x07E, 0x042, 0x042, 0x042, 0x1CE, 0x3DE, 0x3DE, 0x18C, 0x000 };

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
const uint16_t icon_clock[ICON_H] = { 0x0F8, 0x104, 0x222, 0x421, 0x421, 0x439, 0x401, 0x401, 0x202, 0x104, 0x0F8 };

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
const uint16_t icon_globe[ICON_H] = { 0x0F8, 0x124, 0x252, 0x489, 0x7FF, 0x489, 0x489, 0x7FF, 0x252, 0x124, 0x0F8 };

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
const uint16_t icon_arcade[ICON_H] = { 0x000, 0x3FE, 0x401, 0x489, 0x5D5, 0x489, 0x401, 0x38E, 0x28A, 0x104, 0x000 };

// settings (gear)
const uint16_t icon_gear[ICON_H] = { 0x070, 0x2FA, 0x1FC, 0x38E, 0x707, 0x707, 0x707, 0x38E, 0x1FC, 0x2FA, 0x070 };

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
const uint16_t icon_calc[ICON_H] = { 0x3FE, 0x202, 0x2FA, 0x202, 0x2AA, 0x202, 0x2AA, 0x202, 0x2AA, 0x202, 0x3FE };
const uint16_t icon_mic[ICON_H] = { 0x070, 0x088, 0x0A8, 0x088, 0x0A8, 0x28A, 0x272, 0x104, 0x0F8, 0x020, 0x0F8 };
const uint16_t icon_xfer[ICON_H] = { 0x100, 0x384, 0x544, 0x104, 0x104, 0x104, 0x104, 0x104, 0x115, 0x10E, 0x004 };

// utilities (wrench and screwdriver crossed)
const uint16_t icon_tools[ICON_H] = { 0x603, 0x706, 0x38C, 0x1D8, 0x0F0, 0x060, 0x0F0, 0x1B8, 0x31C, 0x60E, 0x406 };

// folder
//              
//    ####      
//   #    #     
//   ###########
//   #         #
//   #         #
//   #         #
//   #         #
//   #         #
//   ###########
//              
const uint16_t icon_folder[ICON_H] = { 0x000, 0x3C0, 0x420, 0x7FF, 0x401, 0x401, 0x401, 0x401, 0x401, 0x7FF, 0x000 };

// file
//     #######  
//     #    ##  
//     #    ### 
//     #      # 
//     #      # 
//     #      # 
//     #      # 
//     #      # 
//     #      # 
//     #      # 
//     ######## 
const uint16_t icon_file[ICON_H] = { 0x1FC, 0x10C, 0x10E, 0x102, 0x102, 0x102, 0x102, 0x102, 0x102, 0x102, 0x1FE };

// cart
//    ########  
//    #      ## 
//    # ####  # 
//    # ####  # 
//    # ####  # 
//    # ####  # 
//    #       # 
//    #       # 
//    # # # # # 
//    # # # # # 
//    ######### 
const uint16_t icon_cart[ICON_H] = { 0x3FC, 0x206, 0x2F2, 0x2F2, 0x2F2, 0x2F2, 0x202, 0x202, 0x2AA, 0x2AA, 0x3FE };

// picture
//              
//   ###########
//   #         #
//   # ##      #
//   # ##   #  #
//   #     ### #
//   #  # ######
//   # ### #####
//   # #########
//   ###########
//              
const uint16_t icon_picture[ICON_H] = { 0x000, 0x7FF, 0x401, 0x581, 0x589, 0x41D, 0x4BF, 0x5DF, 0x5FF, 0x7FF, 0x000 };

// gba
//              
//    ######### 
//    #       # 
//   ###########
//   #         #
//   # ####### #
//   # ####### #
//   # ####### #
//   #         #
//   # # # # # #
//   ###########
const uint16_t icon_gba[ICON_H] = { 0x000, 0x3FE, 0x202, 0x7FF, 0x401, 0x5FD, 0x5FD, 0x5FD, 0x401, 0x555, 0x7FF };
