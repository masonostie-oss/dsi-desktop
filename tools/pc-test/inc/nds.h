// The small part of libnds that the desktop uses, for running it on a PC.
#pragma once
#include <nds/ndstypes.h>
#include <time.h>
#define RGB15(r, g, b) ((u16)((r) | ((g) << 5) | ((b) << 10)))
enum { KEY_A = 1, KEY_B = 2, KEY_SELECT = 4, KEY_START = 8, KEY_RIGHT = 16, KEY_LEFT = 32,
       KEY_UP = 64, KEY_DOWN = 128, KEY_R = 256, KEY_L = 512, KEY_X = 1024, KEY_Y = 2048,
       KEY_TOUCH = 4096, KEY_LID = 8192 };
void scanKeys(void); u32 keysHeld(void); u32 keysDown(void); u32 keysUp(void); u32 keysDownRepeat(void);
void keysSetRepeat(u8 d, u8 r);
typedef struct { u16 rawx, rawy, px, py, z1, z2; } touchPosition;
void touchRead(touchPosition *t);
extern u16 sim_pal[256], sim_pal_sub[256], sim_spr_pal[256];
#define BG_PALETTE sim_pal
#define BG_PALETTE_SUB sim_pal_sub
#define SPRITE_PALETTE sim_spr_pal
enum { MODE_5_2D, VRAM_A_MAIN_BG, VRAM_B_MAIN_SPRITE, VRAM_C_SUB_BG };
#define videoSetMode(m) ((void)0)
#define videoSetModeSub(m) ((void)0)
#define vramSetBankA(m) ((void)0)
#define vramSetBankB(m) ((void)0)
#define vramSetBankC(m) ((void)0)
typedef enum { BgType_Bmp8, BgType_Bmp16 } BgType;
typedef enum { BgSize_B8_256x256, BgSize_B16_256x256 } BgSize;
int bgInit(int l, BgType t, BgSize s, int a, int b);
int bgInitSub(int l, BgType t, BgSize s, int a, int b);
u16 *bgGetGfxPtr(int id);
typedef struct { int x; } OamState;
extern OamState oamMain;
enum { SpriteMapping_1D_32, SpriteSize_16x16, SpriteColorFormat_256Color };
void oamInit(OamState *o, int m, bool e);
u16 *oamAllocateGfx(OamState *o, int s, int f);
void oamSet(OamState *o, int id, int x, int y, int pr, int pal, int sz, int fmt, const void *gfx,
            int aff, bool dbl, bool hide, bool hf, bool vf, bool mos);
void oamUpdate(OamState *o);
#define IRQ_VBLANK 1
void irqSet(u32 m, void (*f)(void));
void irqEnable(u32 m);
void swiWaitForVBlank(void);
int cothread_yield_irq(u32 f);
void dmaCopy(const void *s, void *d, u32 n);
#define DC_FlushRange(a, n) ((void)0)
#define DC_FlushAll() ((void)0)
#define DC_InvalidateRange(a, n) ((void)0)
#define memUncached(p) (p)
bool isDSiMode(void);
void systemShutDown(void) __attribute__((noreturn));
void systemReboot(void);
bool systemSetBacklightLevel(u32 l);
void powerOn(int b); void powerOff(int b);
enum { PM_BACKLIGHT_TOP = 1, PM_BACKLIGHT_BOTTOM = 2 };
void enableSleep(void); void disableSleep(void);
#define BATTERY_LEVEL_MASK 0xF
#define BATTERY_CHARGER_CONNECTED BIT(7)
u32 getBatteryLevel(void);
bool fifoSendDatamsg(int ch, int n, u8 *d);
bool fifoSendValue32(int ch, u32 v);
typedef struct { u8 theme, birthMonth, birthDay; s16 name[10]; u16 nameLen; } PERSONAL_DATA;
extern PERSONAL_DATA sim_personal;
#define PersonalData (&sim_personal)
// sound
int soundMicRecord(void *b, u32 n, int fmt, int freq, void (*cb)(void *, int));
void soundMicOff(void);
enum { MicFormat_12Bit = 1 };
// camera: never ready here
typedef enum { CAMERA_INNER, CAMERA_OUTER } CameraDevice;
enum { MCUREG_APT_SEQ_CMD_PREVIEW = 1, MCUREG_APT_SEQ_CMD_CAPTURE = 2 };
bool cameraInit(void); void cameraDeinit(void); bool cameraSelect(CameraDevice d);
bool cameraStartTransfer(void *a, u8 m, u8 n); void cameraStopTransfer(void); bool cameraTransferActive(void);
extern u32 sim_reg;
#define ndmaBusy(n) (0)
#define REG_NDMA_CR(n) sim_reg
#define REG_CAM_CNT sim_reg
#define REG_CAM_MCNT sim_reg
#define REG_SCFG_CLK sim_reg
#define CAM_CNT_TRANSFER_FLUSH 0
#define SCFG_CLK_CAMERA_IF 0
#define SCFG_CLK_CAMERA_EXT 0
#define REG_BG3PA sim_reg
#define REG_BG3X sim_reg
typedef struct { u8 year, month, day, weekday, hours, minutes, seconds; } rtcTimeAndDate;
enum { FIFO_USER_01 = 8, FIFO_USER_02 };
extern vu16 sim_vcount;
#define REG_VCOUNT (sim_vcount++ % 263)
#define soundSetMasterVolume(v) ((void)0)
#define soundEnable() ((void)0)
#define swiDelay(n) ((void)0)
extern u32 sim_ime;
#define REG_IME sim_ime
u16 sim_keyinput(void);
#define REG_KEYINPUT sim_keyinput()
u8 *getHeapLimit(void); u8 *getHeapEnd(void);
