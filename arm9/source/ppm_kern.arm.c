// SPDX-License-Identifier: MIT
//
// PopPol model kernels (from PopPol Lab). Built as ARM code (not Thumb) and placed in ITCM, the
// ARM9's 32 KB of zero-wait memory. The LUT tables
// and running sums also live in ITCM so they never touch slow main RAM.

#include <nds.h>

#include "ppm_kern.h"

// 32-bit entries: the ARM can then scale the index for free in the load.
ITCM_DATA static s32 lut_a[256];
ITCM_DATA static s32 lut_b[256];
ITCM_DATA static s32 accb[MAX_OUT];

// Every sum of G inputs with weights in {0, +1, -1}, indexed by the base-3
// number of the weights.
ITCM_CODE static void build_lut(s32 *t, const s8 *x, int G)
{
    t[0] = 0;
    int p = 1;
    for (int k = 0; k < G; k++) {
        int a = x[k];
        for (int j = 0; j < p; j++) {
            int v = t[j];
            t[j + p] = v + a;
            t[j + 2 * p] = v - a;
        }
        p *= 3;
    }
}

ITCM_CODE void mv_lut(const u8 *w, const s8 *x, s32 *y, int in, int out, int G, int pair)
{
    int ng = (in + G - 1) / G;
    for (int r = 0; r < out; r++)
        accb[r] = 0;

    int g = 0;
    if (pair) {
        for (; g + 1 < ng; g += 2) {
            build_lut(lut_a, x + g * G, G);
            build_lut(lut_b, x + (g + 1) * G, G);
            const u32 *pa = (const u32 *)(w + g * out);
            const u32 *pb = (const u32 *)(w + (g + 1) * out);
            s32 *a = accb;
            const s32 *ta = lut_a, *tb = lut_b;
            for (int r = 0; r < out; r += 4) {
                u32 va = *pa++, vb = *pb++;
                a[0] += ta[va & 255] + tb[vb & 255];
                a[1] += ta[(va >> 8) & 255] + tb[(vb >> 8) & 255];
                a[2] += ta[(va >> 16) & 255] + tb[(vb >> 16) & 255];
                a[3] += ta[va >> 24] + tb[vb >> 24];
                a += 4;
            }
        }
    }
    for (; g < ng; g++) {
        build_lut(lut_a, x + g * G, G);
        const u32 *pa = (const u32 *)(w + g * out);
        s32 *a = accb;
        const s32 *ta = lut_a;
        for (int r = 0; r < out; r += 4) {
            u32 va = *pa++;
            a[0] += ta[va & 255];
            a[1] += ta[(va >> 8) & 255];
            a[2] += ta[(va >> 16) & 255];
            a[3] += ta[va >> 24];
            a += 4;
        }
    }

    for (int r = 0; r < out; r++)
        y[r] = accb[r];
}
