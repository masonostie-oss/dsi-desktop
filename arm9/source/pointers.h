// SPDX-License-Identifier: MIT
//
// The Ostie Works 8-bit mouse pointers, 16 x 16. The tip is the top left
// corner. A letter is a colour of that pointer's own four.

#ifndef POINTERS_H__
#define POINTERS_H__

typedef struct {
    const char *name;
    u32 rgb[4];                   // a b c d
    const char *px[16];
} Pointer;

static const Pointer pointers[POINTER_N] = {
    { "CLASSIC", { 0xFFFFFF, 0x000000, 0xFFFF55 }, {
        "aa..............",
        "abaa............",
        "abbbaa..........",
        ".abbbbaa........",
        ".abbbbbbaa......",
        "..abbbbbbbaa....",
        "..abbbbbbbbba...",
        "..abbbbbbaaa....",
        "...abbbbca......",
        "...abbbacca.....",
        "...abba.acca....",
        "....aba..acca...",
        "....aa....aca...",
        "...........a....",
        "................",
        "................",
    } },
    { "OWL FEATHER", { 0x000000, 0xFFFFFF, 0x5555AA, 0xAAAAFF }, {
        "a...............",
        "aba.............",
        ".abaaa..........",
        ".acbccaa........",
        "..acbccca.......",
        "..accbcdca......",
        "...accbccda.....",
        "...acccbccca....",
        "....aaccbcdca...",
        ".....acccbcca...",
        "......aaccbca...",
        "........aacba...",
        "..........aaba..",
        "............aba.",
        ".............aa.",
        "................",
    } },
    { "POPPOL", { 0x000000, 0xFFFF55, 0xFFFFFF, 0xFFAA00 }, {
        "aa..............",
        "abaa............",
        "abbbaa..........",
        ".abbbbaa........",
        ".abbbbbbaa......",
        "..abaaaaabaa....",
        "..abacacabbba...",
        "..abaaaaabbaa...",
        "...abbbbbda.....",
        "...abbbbda......",
        "...abbdda.......",
        "....abda........",
        "....ada.........",
        ".....a..........",
        "................",
        "................",
    } },
};

#endif // POINTERS_H__
