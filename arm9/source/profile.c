// SPDX-License-Identifier: MIT
//
// The owner's name, birthday and colour from the DSi.

#include "desktop.h"

// The owner's name, birthday and favourite colour, from the console's own
// user settings (the ARM7 reads them at startup). Read only: changing them
// is left to the DSi's System Settings, so nothing here writes to the console.

// The name in capitals (letters the font lacks become '?'). Returns its
// length, 0 if no name is set.
static int profile_name(char *out, int n)
{
    int len = PersonalData->nameLen;
    if (len > 10) len = 10;
    int o = 0;
    for (int i = 0; i < len && o < n - 1; i++) {
        int c = (u16)PersonalData->name[i];
        if (c >= 'a' && c <= 'z') c -= 32;
        out[o++] = (c >= 32 && c < 127) ? (char)c : '?';
    }
    while (o > 0 && out[o - 1] == ' ') o--;
    out[o] = 0;
    return o;
}

// The same with only the first letter a capital ("MASON" -> "Mason"), for
// PopPol, who writes in mixed case.
int profile_name_word(char *out, int n)
{
    int l = profile_name(out, n);
    for (int i = 1; i < l; i++)
        if (out[i] >= 'A' && out[i] <= 'Z' && out[i - 1] != ' ') out[i] += 32;
    return l;
}

int profile_bday_ok(void)
{
    int m = PersonalData->birthMonth, d = PersonalData->birthDay;
    return m >= 1 && m <= 12 && d >= 1 && d <= 31;
}

int profile_is_birthday(void)
{
    if (!profile_bday_ok()) return 0;
    struct tm t;
    now_tm(&t);
    return t.tm_mon + 1 == PersonalData->birthMonth && t.tm_mday == PersonalData->birthDay;
}

static const char *const month_abbr[12] = { "JAN", "FEB", "MAR", "APR", "MAY", "JUN",
                                            "JUL", "AUG", "SEP", "OCT", "NOV", "DEC" };

// The 16 colours System Settings offers, in its order.
u16 profile_colour(void)
{
    static const u16 col[16] = {
        RGB15(12, 16, 19), RGB15(23, 10, 2),  RGB15(31, 0, 3),   RGB15(31, 17, 25),
        RGB15(31, 18, 0),  RGB15(30, 28, 0),  RGB15(21, 31, 0),  RGB15(0, 31, 0),
        RGB15(0, 20, 7),   RGB15(9, 27, 17),  RGB15(6, 23, 30),  RGB15(0, 11, 30),
        RGB15(0, 0, 18),   RGB15(17, 0, 26),  RGB15(26, 0, 29),  RGB15(31, 0, 18),
    };
    return col[PersonalData->theme & 15];
}

// "MASON'S DSI - BIRTHDAY MAR 4" (or a birthday greeting)
void profile_line(char *buf, size_t n)
{
    char nm[16];
    if (profile_name(nm, sizeof(nm))) {
        if (profile_is_birthday())
            snprintf(buf, n, "HAPPY BIRTHDAY, %s!", nm);
        else if (profile_bday_ok())
            snprintf(buf, n, "%s'S DSI - BIRTHDAY %s %d", nm,
                     month_abbr[PersonalData->birthMonth - 1], PersonalData->birthDay);
        else
            snprintf(buf, n, "%s'S DSI", nm);
    } else {
        snprintf(buf, n, "A CLASSIC-STYLE DESKTOP FOR THE DSI.");
    }
}
