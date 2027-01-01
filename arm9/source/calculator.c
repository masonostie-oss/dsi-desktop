// SPDX-License-Identifier: MIT
//
// Calculator.

#include "desktop.h"

// ---- Calculator
// Works in fixed point: values are 64-bit integers counting millionths, so
// 0.1 + 0.2 is exactly 0.3 and nothing needs the (slow, software) floats.
#define CALC_SCALE 1000000LL
#define CALC_LIMIT (999999999999LL * CALC_SCALE)   // the biggest number it shows
static long long calc_acc = 0;       // left-hand value
static long long calc_cur = 0;       // number being typed
static int calc_op = 0;              // pending + - * / or 0
static int calc_typing = 0;          // calc_cur is being typed
static int calc_decimals = -1;       // digits typed after '.', -1 = no point yet
static int calc_error = 0;

static long long calc_apply(long long a, long long b, int op)
{
    switch (op) {
        case '+': return a + b;
        case '-': return a - b;
        case '*': {
            // whole part and millionths apart, so nothing runs over on the way
            if (fabs((double)a * (double)b) > (double)CALC_LIMIT * CALC_SCALE * 1.001) { calc_error = 1; return 0; }
            long long ah = a / CALC_SCALE, al = a % CALC_SCALE;
            long long bh = b / CALC_SCALE, bl = b % CALC_SCALE;
            return ah * bh * CALC_SCALE + ah * bl + al * bh + al * bl / CALC_SCALE;
        }
        case '/': {
            if (b == 0) { calc_error = 1; return 0; }
            int neg = (a < 0) != (b < 0);
            unsigned long long ua = a < 0 ? -a : a, ub = b < 0 ? -b : b;
            unsigned long long q = ua / ub, r = ua % ub;
            if (q > (unsigned long long)(CALC_LIMIT / CALC_SCALE)) { calc_error = 1; return 0; }
            for (int i = 0; i < 6; i++) {         // long division, a digit at a time
                r *= 10;
                q = q * 10 + r / ub;
                r %= ub;
            }
            return neg ? -(long long)q : (long long)q;
        }
    }
    return b;
}

void calc_key(char c)
{
    if (calc_error && c != 'C') return;
    if (c >= '0' && c <= '9') {
        if (!calc_typing) { calc_cur = 0; calc_decimals = -1; calc_typing = 1; }
        if (calc_decimals >= 6) return;
        if (calc_cur > 99999999999LL * CALC_SCALE / 10) return;   // too many digits
        int d = c - '0';
        if (calc_decimals < 0) {
            calc_cur = calc_cur * 10 + d * CALC_SCALE;
        } else {
            long long place = CALC_SCALE;
            for (int i = 0; i <= calc_decimals; i++) place /= 10;
            calc_cur += d * place;
            calc_decimals++;
        }
    } else if (c == '.') {
        if (!calc_typing) { calc_cur = 0; calc_typing = 1; }
        if (calc_decimals < 0) calc_decimals = 0;
    } else if (c == '+' || c == '-' || c == '*' || c == '/') {
        if (calc_typing || calc_op == 0) {
            calc_acc = calc_op ? calc_apply(calc_acc, calc_cur, calc_op) : calc_cur;
            calc_cur = calc_acc;
        }
        calc_op = c;
        calc_typing = 0;
    } else if (c == '=' || c == '\n') {
        if (calc_op) calc_acc = calc_apply(calc_acc, calc_cur, calc_op);
        else calc_acc = calc_cur;
        calc_cur = calc_acc;
        calc_op = 0;
        calc_typing = 0;
    } else if (c == 'C') {
        calc_acc = calc_cur = 0;
        calc_op = 0;
        calc_typing = 0;
        calc_decimals = -1;
        calc_error = 0;
    } else if (c == '\b') {
        if (calc_typing) {
            if (calc_decimals > 0) {
                long long place = CALC_SCALE;      // value of the last typed digit
                for (int i = 0; i < calc_decimals; i++) place /= 10;
                calc_cur -= ((calc_cur / place) % 10) * place;
                calc_decimals--;
            } else if (calc_decimals == 0) {
                calc_decimals = -1;
            } else {
                calc_cur = (calc_cur / CALC_SCALE / 10) * CALC_SCALE;
            }
        }
    }
    if (calc_acc > CALC_LIMIT || calc_acc < -CALC_LIMIT ||
        calc_cur > CALC_LIMIT || calc_cur < -CALC_LIMIT) calc_error = 1;
}

static void calc_format(char *out, size_t n, long long v)
{
    if (calc_error) { snprintf(out, n, "ERROR"); return; }
    int neg = v < 0;
    if (neg) v = -v;
    long long ip = v / CALC_SCALE, fp = v % CALC_SCALE;
    char frac[8] = "";
    if (fp) {
        snprintf(frac, sizeof(frac), "%06lld", fp);
        for (int i = 5; i >= 0 && frac[i] == '0'; i--) frac[i] = 0;
    }
    if (calc_typing && calc_decimals >= 0 && v == calc_cur) {
        // while typing, show exactly the digits typed, including zeros
        snprintf(frac, sizeof(frac), "%06lld", fp);
        frac[calc_decimals] = 0;
        snprintf(out, n, "%s%lld.%s", neg ? "-" : "", ip, frac);
        return;
    }
    snprintf(out, n, "%s%lld%s%s", neg ? "-" : "", ip, frac[0] ? "." : "", frac);
}

static const char calc_keys[5][4] = {
    { 'C', '\b', '/', '*' },
    { '7', '8', '9', '-' },
    { '4', '5', '6', '+' },
    { '1', '2', '3', '=' },
    { '0', '0', '.', '=' },
};
#define CK_W 20
#define CK_H 13
#define CK_X 6
#define CK_Y (TITLE_H + 22)

void draw_calculator_body(const Window *wn)
{
    int x = wn->x, y = wn->y;
    rect(x + 6, y + TITLE_H + 4, wn->w - 12, 13, BLACK);
    rect(x + 7, y + TITLE_H + 5, wn->w - 14, 11, WHITE);
    char buf[32];
    calc_format(buf, sizeof(buf), calc_typing ? calc_cur : calc_acc);
    text(x + wn->w - 9 - text_w(buf), y + TITLE_H + 8, buf, BLACK);
    if (calc_op) {
        char o[2] = { (char)calc_op, 0 };
        text(x + 9, y + TITLE_H + 8, o, BLACK);
    }

    for (int r = 0; r < 5; r++)
        for (int c = 0; c < 4; c++) {
            char k = calc_keys[r][c];
            // the 0 key is two wide and = is two tall: draw them once
            if (r == 4 && c == 1) continue;
            if (r == 4 && c == 3) continue;
            int kw = (r == 4 && c == 0) ? CK_W * 2 + 2 : CK_W;
            int kh = (r == 3 && c == 3) ? CK_H * 2 + 2 : CK_H;
            int kx = x + CK_X + c * (CK_W + 2), ky = y + CK_Y + r * (CK_H + 2);
            char lbl[4] = { k, 0 };
            const char *l = lbl;
            if (k == '\b') l = "DEL";
            if (k == '*') l = "X";
            u8 f = key_fill(k == 'C' ? "CLEAR" : l);
            rect(kx, ky, kw, kh, BLACK);
            rect(kx + 1, ky + 1, kw - 2, kh - 2, f);
            text(kx + (kw - text_w(l)) / 2, ky + (kh - 5) / 2, l, key_ink(f));
        }
}

void click_calculator(Window *wn, int cx, int cy)
{
    int lx = cx - (wn->x + CK_X), ly = cy - (wn->y + CK_Y);
    if (lx < 0 || ly < 0) return;
    int c = lx / (CK_W + 2), r = ly / (CK_H + 2);
    if (c > 3 || r > 4) return;
    calc_key(calc_keys[r][c]);
    sound_tick();
}

// ---- the app
static int calc_type(char ch)
{
    calc_key(ch == 'c' ? 'C' : ch == 'x' || ch == 'X' ? '*' : ch);
    return 1;
}

const App app_calculator = {
    .title = "CALCULATOR", .icon = icon_calc, .w = 100, .h = 112, .space = 7,
    .draw = draw_calculator_body, .click = click_calculator, .type = calc_type,
};
