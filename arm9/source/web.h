// SPDX-License-Identifier: MIT
//
// The Web app's page reader: HTML or plain text in, wrapped lines out.

#ifndef WEB_H__
#define WEB_H__

#include <stddef.h>
#include <nds/ndstypes.h>

#define WEB_TEXT_MAX   (192 * 1024)   // letters on one page
#define WEB_LINES_MAX  8192
#define WEB_POOL_MAX   (48 * 1024)    // link addresses
#define WEB_MAX_LINKS  1500
#define WEB_TITLE_MAX  64

#define WEB_ATTR_LINKMASK 0x0FFF      // link number, 0 = not a link
#define WEB_ATTR_LINK     0x0FFF
#define WEB_ATTR_HEAD     0x1000      // part of a heading

// Builds the page. html = 0 shows the text as it is. base is the page's
// address, for links. cols = letters per line. Returns 0 if out of memory.
int web_parse(const char *src, u32 len, int html, const char *base, int cols);
int web_line_count(void);
const char *web_line(int i, int *len, const u16 **attr);
const char *web_link(int id);          // NULL if there is no such link
const char *web_title(void);

// Turns a link on a page into a full address.
void web_join(char *out, size_t n, const char *base, const char *rel);

#endif // WEB_H__
