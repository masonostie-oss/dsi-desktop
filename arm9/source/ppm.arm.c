// SPDX-License-Identifier: MIT
//
// PopPol model engine (from PopPol Lab 2). Hot loops are ARM code in ITCM.
// Every sum here is mirrored in poppol-train/train.py (IntSim); keep the two
// in step.

#include <nds.h>
#include <string.h>
#include <ctype.h>

#include "ppm_kern.h"
#include "ppm.h"
#include "ppm_exptab.h"

#define DH 32

static s32 x[PPM_MAXD];
#define PPM_BIG_A (PPM_MAXFF > 3 * PPM_MAXD ? PPM_MAXFF : 3 * PPM_MAXD)
static s32 big[PPM_BIG_A > PPM_MAXV ? PPM_BIG_A : PPM_MAXV];   // also holds the head's sums
static s32 att[PPM_MAXD];
static s8 hq[PPM_MAXFF + 16];
static s32 sc[PPM_MAXCTX];

// key / value cache: int8 per head vector plus its scale
static s8 kq[PPM_MAXL][PPM_MAXCTX][PPM_MAXD];
static s8 vq[PPM_MAXL][PPM_MAXCTX][PPM_MAXD];
static s32 kmx[PPM_MAXL][PPM_MAXCTX][PPM_MAXD / DH];
static s32 vmx[PPM_MAXL][PPM_MAXCTX][PPM_MAXD / DH];

static int cur_tok, cur_pos, cur_logits;

static u32 rd32(const u8 *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((u32)p[3] << 24); }

const char *ppm_load(PModel *m, const u8 *buf, u32 len)
{
    if (len < 40 || memcmp(buf, "PPM1", 4) != 0) return "NOT A PPM FILE";
    if (rd32(buf + 4) != 1) return "WRONG VERSION";
    m->d = rd32(buf + 8); m->L = rd32(buf + 12); m->ff = rd32(buf + 16);
    m->V = rd32(buf + 20); m->ctx = rd32(buf + 24); m->dh = rd32(buf + 28);
    u32 blen = rd32(buf + 32), csum = rd32(buf + 36);
    if (m->d > PPM_MAXD || m->L > PPM_MAXL || m->ff > PPM_MAXFF || m->V > PPM_MAXV ||
        m->ctx > PPM_MAXCTX || m->dh != DH || m->d % DH || m->V % 4 || m->ff % 4)
        return "MODEL TOO BIG";
    if (40 + blen > len) return "FILE CUT SHORT";
    const u8 *p = buf + 40;
    u32 s = 0;
    for (u32 i = 0; i < blen; i++) s += p[i];
    if (s != csum) return "CHECKSUM WRONG";

    m->H = m->d / DH;
    m->es = (s32)rd32(p); m->ps = (s32)rd32(p + 4); p += 8;
    m->emb = (const s8 *)p; p += m->V * m->d;
    m->pos = (const s8 *)p; p += m->ctx * m->d;
    m->weights = 0;
    PMat *order[4 * PPM_MAXL + 1];
    int n = 0;
    for (int l = 0; l < m->L; l++) {
        order[n++] = &m->qkv[l]; order[n++] = &m->o[l];
        order[n++] = &m->up[l]; order[n++] = &m->down[l];
    }
    order[n++] = &m->head;
    for (int i = 0; i < n; i++) {
        PMat *mt = order[i];
        int k = i % 4;
        if (i == n - 1) { mt->in = m->d; mt->out = m->V; }
        else if (k == 0) { mt->in = m->d; mt->out = 3 * m->d; }
        else if (k == 1) { mt->in = m->d; mt->out = m->d; }
        else if (k == 2) { mt->in = m->d; mt->out = m->ff; }
        else { mt->in = m->ff; mt->out = m->d; }
        mt->ws = (s32)rd32(p);
        p += 4;
        // the packed weights are read 4 bytes at a time
        if (((uintptr_t)p & 3) != 0) return "BAD ALIGNMENT";
        mt->w = p;
        p += ((mt->in + 4) / 5) * mt->out;
        m->weights += (u32)mt->in * mt->out;
    }
    const char *w = (const char *)p;
    for (int i = 0; i < m->V; i++) {
        if ((const u8 *)w >= buf + 40 + blen) return "WORD LIST CUT SHORT";
        m->words[i] = w;
        w += strlen(w) + 1;
    }
    return NULL;
}

// C division truncates toward zero, like the simulator's tdiv().
ITCM_CODE static s32 round_q(s32 v, s32 mx)
{
    s64 n = (s64)v * 127 + (v >= 0 ? mx / 2 : -(mx / 2));
    return (s32)(n / mx);
}

ITCM_CODE static u32 isqrt64(u64 n)
{
    u64 r = 0, bit = (u64)1 << 62;
    while (bit > n) bit >>= 2;
    while (bit) {
        if (n >= r + bit) { n -= r + bit; r = (r >> 1) + bit; }
        else r >>= 1;
        bit >>= 2;
    }
    return (u32)r;
}

// int8 version of v[n] for a matrix input; returns the output scale factor
// (x 65536) for a matrix with weight scale ws.
ITCM_CODE static s32 quant_in(const s32 *v, int n, int norm, s32 ws)
{
    s32 mx = 0;
    s64 ss = 0;
    for (int i = 0; i < n; i++) {
        s32 a = v[i] < 0 ? -v[i] : v[i];
        if (a > mx) mx = a;
        if (norm) ss += (s64)v[i] * v[i];
    }
    if (mx == 0) mx = 1;
    s32 r = 1024;
    if (norm) {
        r = (s32)isqrt64((u64)(ss / n));
        if (r == 0) r = 1;
    }
    for (int i = 0; i < n; i++) hq[i] = (s8)round_q(v[i], mx);
    for (int i = n; i < n + 8; i++) hq[i] = 0;
    return (s32)(((s64)ws * mx * 1024) / (127 * r));
}

ITCM_CODE static void matvec(const PMat *mt, s32 *y, s32 f)
{
    mv_lut(mt->w, hq, y, mt->in, mt->out, 5, 1);
    for (int i = 0; i < mt->out; i++) y[i] = (s32)(((s64)y[i] * f) >> 16);
}

ITCM_CODE static s32 quant_vec(const s32 *v, s8 *out)
{
    s32 mx = 0;
    for (int i = 0; i < DH; i++) {
        s32 a = v[i] < 0 ? -v[i] : v[i];
        if (a > mx) mx = a;
    }
    if (mx == 0) mx = 1;
    for (int i = 0; i < DH; i++) out[i] = (s8)round_q(v[i], mx);
    return mx;
}

const s32 *ppm_logits(void) { return big; }

int ppm_ops(const PModel *m) { return 5 * m->L + 1; }
void ppm_reset(void) { }

void ppm_begin(const PModel *m, int tok, int pos, int want_logits)
{
    cur_tok = tok;
    cur_pos = pos;
    cur_logits = want_logits;
    const s8 *e = m->emb + tok * m->d, *p = m->pos + pos * m->d;
    for (int i = 0; i < m->d; i++)
        x[i] = ((s32)e[i] * m->es + (s32)p[i] * m->ps) >> 6;
}

ITCM_CODE static void attention(const PModel *m, int l)
{
    int d = m->d, pos = cur_pos;
    for (int h = 0; h < m->H; h++) {
        kmx[l][pos][h] = quant_vec(big + d + h * DH, &kq[l][pos][h * DH]);
        vmx[l][pos][h] = quant_vec(big + 2 * d + h * DH, &vq[l][pos][h * DH]);
    }
    for (int h = 0; h < m->H; h++) {
        s8 qv[DH];
        s32 qmx = quant_vec(big + h * DH, qv);
        s32 mxs = -0x7FFFFFFF;
        for (int t = 0; t <= pos; t++) {
            const s8 *k = &kq[l][t][h * DH];
            s32 dot = 0;
            for (int j = 0; j < DH; j++) dot += qv[j] * k[j];
            s64 tq = ((s64)dot * qmx) >> 10;
            s32 s = (s32)(((((s64)tq * kmx[l][t][h]) >> 10) * PPM_K_ATT) >> 20);
            sc[t] = s;
            if (s > mxs) mxs = s;
        }
        s64 tot = 0;
        for (int t = 0; t <= pos; t++) {
            u32 i = (u32)(mxs - sc[t]) >> 3;
            sc[t] = (s32)ppm_exptab[i > 1023 ? 1023 : i];
            tot += sc[t];
        }
        s64 acc[DH];
        for (int j = 0; j < DH; j++) acc[j] = 0;
        for (int t = 0; t <= pos; t++) {
            const s8 *v = &vq[l][t][h * DH];
            s64 ev = (s64)sc[t] * vmx[l][t][h];
            for (int j = 0; j < DH; j++) acc[j] += ev * v[j];
        }
        s64 den = 127 * tot;
        for (int j = 0; j < DH; j++) att[h * DH + j] = (s32)(acc[j] / den);
    }
}

int ppm_op(const PModel *m, int op)
{
    int l = op / 5, k = op % 5;
    if (l >= m->L) {                       // the output layer
        if (!cur_logits) return -1;
        quant_in(x, m->d, 1, m->head.ws);
        mv_lut(m->head.w, hq, big, m->d, m->V, 5, 1);
        int best = -1;
        for (int i = 0; i < m->V; i++) {
            if (strncmp(m->words[i], "<pad", 4) == 0) continue;
            if (best < 0 || big[i] > big[best]) best = i;
        }
        return best;
    }
    switch (k) {
    case 0: matvec(&m->qkv[l], big, quant_in(x, m->d, 1, m->qkv[l].ws)); break;
    case 1: attention(m, l); break;
    case 2: {
        matvec(&m->o[l], big, quant_in(att, m->d, 0, m->o[l].ws));
        for (int i = 0; i < m->d; i++) x[i] += big[i];
        break;
    }
    case 3:
        matvec(&m->up[l], big, quant_in(x, m->d, 1, m->up[l].ws));
        for (int i = 0; i < m->ff; i++) if (big[i] < 0) big[i] = 0;
        break;
    case 4: {
        s32 f = quant_in(big, m->ff, 0, m->down[l].ws);
        matvec(&m->down[l], big, f);
        for (int i = 0; i < m->d; i++) x[i] += big[i];
        break;
    }
    }
    return -1;
}

int ppm_step(const PModel *m, int tok, int pos, int want_logits)
{
    ppm_begin(m, tok, pos, want_logits);
    int r = -1, n = ppm_ops(m);
    for (int op = 0; op < n; op++) r = ppm_op(m, op);
    return r;
}

int ppm_find(const PModel *m, const char *w)
{
    for (int i = 0; i < m->V; i++)
        if (strcmp(m->words[i], w) == 0) return i;
    return -1;
}

// Same rules as tok_question() in train.py, plus app names -> {app}.
int ppm_encode_question(const PModel *m, const char *q, int *ids, int max, char *app, int appn)
{
    static const char *const apps[] = { "notebook", "drives", "arcade", "settings", "listen",
                                        "paint", "calculator", "utilities", "notes" };
    int n = 0;
    if (app && appn) app[0] = 0;
    ids[n++] = PPM_Q;
    const char *s = q;
    while (*s && n < max - 1) {
        char w[32];
        int len = 0;
        char c = (char)tolower((unsigned char)*s);
        if (c == '{') {
            while (*s && *s != '}' && len < 30) w[len++] = *s++;
            if (*s == '}') w[len++] = *s++;
        } else if (isalnum((unsigned char)c) || c == '\'' || c == '/' || c == '+' || c == '-') {
            while (*s) {
                char d = (char)tolower((unsigned char)*s);
                if (isalnum((unsigned char)d) || d == '\'' || d == '/' || d == '+' || d == '-') {
                    if (len < 30) w[len++] = d;
                    s++;
                } else if (d == '.' && isalpha((unsigned char)s[1])) {
                    if (len < 30) w[len++] = d;
                    s++;
                } else break;
            }
        } else if (c == '.' && isalpha((unsigned char)s[1])) {
            w[len++] = *s++;
            while (*s && isalpha((unsigned char)*s) && len < 30) w[len++] = (char)tolower((unsigned char)*s++);
        } else if (c == '.' || c == ',' || c == '!' || c == '?' || c == ':') {
            w[len++] = c;
            s++;
        } else {
            s++;
            continue;
        }
        w[len] = 0;
        for (unsigned a = 0; a < sizeof(apps) / sizeof(apps[0]); a++)
            if (strcmp(w, apps[a]) == 0) {
                if (app && appn) {
                    strncpy(app, w, appn - 1);
                    app[appn - 1] = 0;
                    app[0] = (char)toupper((unsigned char)app[0]);
                }
                strcpy(w, "{app}");
                break;
            }
        int id = ppm_find(m, w);
        ids[n++] = id < 0 ? PPM_UNK : id;
    }
    ids[n++] = PPM_A;
    return n;
}
