// SPDX-License-Identifier: MIT
//
// PopPol model engine (from PopPol Lab 2), used by the desktop as a router:
// it reads a question and picks the fact entry ("@id" word) that answers it. Runs a small ternary transformer from a
// quick.ppm file, all in integer maths. The PC trainer (poppol-train) has an
// integer simulator that does exactly the same sums, so both must print the
// same answers.

#ifndef PPM_H__
#define PPM_H__

#include <nds/ndstypes.h>

#define PPM_MAXL   4
#define PPM_MAXV   1536
#define PPM_MAXD   256
#define PPM_MAXFF  1024
#define PPM_MAXCTX 128

typedef struct {
    s32 ws;              // weight scale, x 65536
    const u8 *w;         // lut5 packed, group-major
    int in, out;
} PMat;

typedef struct {
    int d, L, ff, V, ctx, dh, H;
    s32 es, ps;          // embedding scales, x 65536
    const s8 *emb, *pos;
    PMat qkv[PPM_MAXL], o[PPM_MAXL], up[PPM_MAXL], down[PPM_MAXL], head;
    const char *words[PPM_MAXV];
    u32 weights;         // ternary weights used per token
} PModel;

// Checks and maps a quick.ppm image (kept in place). Returns NULL or a
// short reason it was refused.
const char *ppm_load(PModel *m, const u8 *buf, u32 len);

// Steps of one token, so the work can be spread over several frames.
// ppm_ops() steps make one token; the last one picks the next token.
int ppm_ops(const PModel *m);
void ppm_begin(const PModel *m, int tok, int pos, int want_logits);
int ppm_op(const PModel *m, int op);      // returns the next token after the last op
void ppm_reset(void);                      // forget the conversation

// One whole token at once.
int ppm_step(const PModel *m, int tok, int pos, int want_logits);

// Words: question text -> token ids (lower case, app names become {app}).
int ppm_encode_question(const PModel *m, const char *q, int *ids, int max, char *app, int appn);
int ppm_find(const PModel *m, const char *w);

// The head's raw sums for every word, valid after the last op of a token
// asked with want_logits.
const s32 *ppm_logits(void);

#define PPM_PAD 0
#define PPM_Q   1
#define PPM_A   2
#define PPM_END 3
#define PPM_UNK 4

#endif
