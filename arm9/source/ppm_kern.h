// SPDX-License-Identifier: MIT
//
// PopPol model: matrix-vector kernels for ternary (-1, 0, +1) weights.
// y[out] = W[out][in] * x[in], with 8-bit activations and 32-bit sums.

#ifndef PPM_KERN_H__
#define PPM_KERN_H__

#include <nds/ndstypes.h>

#define MAX_OUT 1536   // largest matrix output the LUT kernels support

// LUT: group-major. The inputs are cut into groups of G (4 or 5). For each
// group there are `out` bytes, one per row, holding the G weights as a
// base-3 number (digit 1 = +1, digit 2 = -1). The kernel builds a table of
// every possible sum of that group's G inputs (81 or 243 entries), then each
// weight byte is one table read and one add. pair = 1 handles two groups per
// pass over the rows, which halves the loads and stores of the sums.
void mv_lut(const u8 *w, const s8 *x, s32 *y, int in, int out, int G, int pair);

#endif
