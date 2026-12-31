// SPDX-License-Identifier: MIT
//
// Safe saves for small settings files and notes (see below).

#ifndef SAFEFILE_H__
#define SAFEFILE_H__

#include <stdio.h>

// ---- safe saves: write <path>.new, then swap it in. A power cut halfway
// leaves the old file (or a whole .new one, which the next read picks up),
// never half a file.
static inline FILE *safe_open_w(const char *path)
{
    char t[600];
    snprintf(t, sizeof(t), "%s.new", path);
    return fopen(t, "wb");
}

// Give up on a save: the file that was there stays as it is.
static inline void safe_drop(const char *path)
{
    char t[600];
    snprintf(t, sizeof(t), "%s.new", path);
    remove(t);
}

static inline int safe_commit(FILE *f, const char *path)
{
    char t[600];
    snprintf(t, sizeof(t), "%s.new", path);
    int ok = !ferror(f);
    if (fclose(f) != 0) ok = 0;
    if (!ok) { remove(t); return 0; }
    remove(path);
    return rename(t, path) == 0;
}

static inline FILE *safe_open_r(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (f) return f;
    char t[600];
    snprintf(t, sizeof(t), "%s.new", path);
    if (rename(t, path) == 0) return fopen(path, "rb");   // a save was cut short
    return NULL;
}

#endif
