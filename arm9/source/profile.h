// SPDX-License-Identifier: MIT
//
// The owner's name, birthday and colour from the DSi.

#ifndef PROFILE_H__
#define PROFILE_H__

int profile_name_word(char *out, int n);
int profile_bday_ok(void);
int profile_is_birthday(void);
u16 profile_colour(void);
void profile_line(char *buf, size_t n);

#endif // PROFILE_H__
