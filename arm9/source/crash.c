// SPDX-License-Identifier: MIT
//
// The crash screen: what you see when the desktop itself has gone wrong.
//
// It runs inside the processor's error handler, where nothing can be trusted:
// no files, no memory from malloc, no printf, no waiting for interrupts. It
// draws two pictures, copies them to the screens itself and waits for A.
// Nothing is written to the card: that could damage it. An unsaved note has
// its backup from before (notebook.c), and the next start asks about it.

#include "desktop.h"
#include <nds/exceptions.h>

static volatile int crashing = 0;

static const u16 bomb[16] = {          // 16 x 16, one bit a dot, left is high
    0x0006, 0x0009, 0x0010, 0x0020, 0x00E0, 0x00E0, 0x03F8, 0x07FC,
    0x0FFE, 0x0FFE, 0x0FFE, 0x0FFE, 0x0FFE, 0x07FC, 0x03F8, 0x0000,
};

// "<name>  02001234", without printf
static void hex_line(int x, int y, const char *name, u32 v)
{
    char s[9];
    for (int i = 0; i < 8; i++) s[i] = "0123456789ABCDEF"[(v >> (28 - i * 4)) & 15];
    s[8] = 0;
    text(x, y, name, BLACK);
    text(x + 40, y, s, BLACK);
}

static void show(const u8 *from, volatile u16 *to)
{
    const u16 *s = (const u16 *)from;
    for (int i = 0; i < W * H / 2; i++) to[i] = s[i];
}

static void crash_top(void)
{
    dst = back_top;
    rect(0, 0, W, H, colour_ui() ? DESK : WHITE);
    rect(22, 42, 216, 108, BLACK);
    rect(20, 40, 216, 108, WHITE);
    frame_rect(20, 40, 216, 108, BLACK);
    frame_rect(22, 42, 212, 104, BLACK);
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++)
            if (bomb[y] & (0x8000 >> x)) rect(32 + x * 2, 54 + y * 2, 2, 2, BLACK);
    text_s(76, 56, "THE DESKTOP", BLACK, 2);
    text_s(76, 70, "HAS STOPPED", BLACK, 2);
    text(32, 96, "SORRY. SOMETHING WENT WRONG INSIDE IT.", BLACK);
    text(32, 105, "WHAT YOU SAVED IS STILL ON THE CARD.", BLACK);
    if (note_backed_up()) text(32, 114, "YOUR NOTE HAS A BACKUP FOR NEXT TIME.", BLACK);
    draw_button(76, 129, 104, "PRESS A TO RESTART");
}

static void crash_bottom(const char *kind)
{
    dst = back_bot;
    rect(0, 0, W, H, WHITE);
    text(12, 12, "FOR A BUG REPORT, TAKE A PHOTO OF THIS.", BLACK);
    rect(12, 22, W - 24, 1, BLACK);
    text(12, 30, "DSI DESKTOP " BUILD_TAG, BLACK);
    text(12, 40, kind, BLACK);
    hex_line(12, 54, "PC", (u32)exceptionRegisters[15]);
    hex_line(132, 54, "LR", (u32)exceptionRegisters[14]);
    hex_line(12, 63, "SP", (u32)exceptionRegisters[13]);
    static const char *const rn[13] = { "R0", "R1", "R2", "R3", "R4", "R5", "R6", "R7", "R8", "R9", "R10", "R11", "R12" };
    for (int i = 0; i < 13; i++) hex_line(12 + (i & 1) * 120, 77 + (i / 2) * 9, rn[i], (u32)exceptionRegisters[i]);
    text(12, 150, "IF A DOES NOTHING, HOLD THE POWER BUTTON.", BLACK);
}

static void crashed(void)
{
    REG_IME = 0;
    if (crashing < 2) {                          // not again if drawing this is what crashed
        int first = crashing++ == 0;
        u32 mode = getCPSR() & CPSR_MODE_MASK;
        videoSetMode(MODE_5_2D);                 // the camera uses the screens differently
        videoSetModeSub(MODE_5_2D);
        vramSetBankA(VRAM_A_MAIN_BG);
        vramSetBankC(VRAM_C_SUB_BG);
        u16 *top = bgGetGfxPtr(bgInit(3, BgType_Bmp8, BgSize_B8_256x256, 0, 0));
        u16 *bot = bgGetGfxPtr(bgInitSub(3, BgType_Bmp8, BgSize_B8_256x256, 0, 0));
        if (first) {
            crash_top();
            show(back_top, top);
        }
        crash_bottom(mode == CPSR_MODE_ABORT ? "IT REACHED FOR MEMORY THAT ISN'T THERE." :
                     mode == CPSR_MODE_UNDEFINED ? "IT RAN SOMETHING THAT ISN'T A PROGRAM." : "UNKNOWN ERROR.");
        show(back_bot, bot);
        crashing = 2;
    }
    while (!(REG_KEYINPUT & KEY_A)) { }          // let go first, so it can be read
    while (REG_KEYINPUT & KEY_A) { }
    systemReboot();
    for (;;) { }
}

void crash_init(void) { setExceptionHandler(crashed); }
