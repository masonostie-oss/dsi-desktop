// SPDX-License-Identifier: Zlib
//
// Copyright (C) 2005 Michael Noland (joat)
// Copyright (C) 2005 Jason Rogers (Dovoto)
// Copyright (C) 2005-2015 Dave Murphy (WinterMute)
// Copyright (C) 2023 Antonio Niño Díaz
//
// Based on the default ARM7 core from the BlocksDS "rom_combined" template.
// Changes for dsi-desktop: A FIFO ping/ack was added to test the ARM9 -> ARM7
// command path, which is the starting point for the launcher's ARM7 side.

#include <dswifi7.h>
#include <nds.h>
#include <maxmod7.h>

volatile bool exit_loop = false;

// Command words shared with arm9/source/main.c: keep the two copies in sync.
#define IPC_CMD_MASK 0x7F000000u
#define IPC_CMD_PING 0x01000000u
#define IPC_CMD_LED  0x02000000u   // bits 8-15: which light, bit 0: on
#define IPC_ACK_FLAG 0x80000000u
#define IPC_CH       FIFO_USER_01

// The FIFO handler only records the command; the main loop acts on it.
static volatile u32 pending_cmd = 0; // 0 = nothing pending

// Settings asks for a new clock time with a data message on this channel:
// one rtcTimeAndDate struct (24-hour hours). The handler only copies it.
#define TIME_CH      FIFO_USER_02
static volatile bool time_pending = false;
static rtcTimeAndDate time_new;

static void time_handler(int bytes, void *userdata)
{
    (void)userdata;
    rtcTimeAndDate t;
    if (bytes == (int)sizeof(t)) {
        fifoGetDatamsg(TIME_CH, sizeof(t), (u8 *)&t);
        time_new = t;
        time_pending = true;
    } else {
        u8 junk[32];
        fifoGetDatamsg(TIME_CH, bytes < 32 ? bytes : 32, junk);
    }
}

// PopPol's talk light gets its own slot, so a ping never pushes it out.
static volatile u32 pending_led = 0;

static void ipc_handler(u32 value, void *userdata)
{
    (void)userdata;
    if ((value & IPC_CMD_MASK) == IPC_CMD_LED)
        pending_led = value;
    else
        pending_cmd = value;
}

// DSi lights driven by the power management chip (I2C): 1 = wireless light,
// 2 = camera light, 3 = power light (blinks). The old value is put back when
// the light goes off.
static void set_talk_light(u32 cmd)
{
    static int saved_kind = 0;
    static u8 saved = 0;
    int kind = (cmd >> 8) & 0xFF, on = cmd & 1;
    if (!isDSiMode() || kind < 1 || kind > 3) return;
    if (kind == 3) {
        ledBlink(on ? LED_BLINK_FAST : LED_ALWAYS_ON);
        return;
    }
    u8 reg = kind == 1 ? I2CREGPM_WIFILED : I2CREGPM_CAMLED;
    if (on) {
        if (saved_kind != kind) {
            saved = i2cReadRegister(I2C_PM, reg);
            saved_kind = kind;
        }
        i2cWriteRegister(I2C_PM, reg, 1);
    } else if (saved_kind == kind) {
        i2cWriteRegister(I2C_PM, reg, saved);
        saved_kind = 0;
    }
}

void power_button_callback(void)
{
    exit_loop = true;
}

void vblank_handler(void)
{
    inputGetAndSend();
}

int main(int argc, char *argv[])
{
    // Initialize sound hardware
    enableSound();

    // Read user information from the firmware (name, birthday, etc)
    readUserSettings();

    // Stop LED blinking
    ledBlink(LED_ALWAYS_ON);

    // Using the calibration values read from the firmware with
    // readUserSettings(), calculate some internal values to convert raw
    // coordinates into screen coordinates.
    touchInit();

    irqInit();
    fifoInit();

    // The clock below, sleep() and Wi-Fi all count time with this
    systemCounterSetup();

    installSoundFIFO();
    installSystemFIFO(); // Sleep mode, storage, firmware...
    if (isDSiMode())
        installCameraFIFO(); // the DSi cameras (CAMERA app)
    installWifiFIFO();   // the Web app and internet clock
    fifoSetValue32Handler(IPC_CH, ipc_handler, NULL);
    fifoSetDatamsgHandler(TIME_CH, time_handler, NULL);

    // Initialize Maxmod. It uses timer 0 internally.
    mmInstall(FIFO_MAXMOD);

    // This sets a callback that is called when the power button in a DSi
    // console is pressed. It has no effect in a DS.
    setPowerButtonCB(power_button_callback);

    // Read current date from the RTC and setup a task to update the time
    // regularly. The task simply adds one second every time, it doesn't read
    // the date. Reading the RTC is very slow, so it's a bad idea to do it
    // frequently.
    initClockIRQSystemTask();

    // Now that the FIFO is setup we can start sending input data to the ARM9.
    irqSet(IRQ_VBLANK, vblank_handler);
    irqEnable(IRQ_VBLANK);

    while (!exit_loop)
    {
        const uint16_t key_mask = KEY_SELECT | KEY_START | KEY_L | KEY_R;
        uint16_t keys_pressed = ~REG_KEYINPUT;

        if ((keys_pressed & key_mask) == key_mask)
            exit_loop = true;

        if (time_pending) {
            rtcTimeAndDate t = time_new;
            time_pending = false;
            // write the RTC chip, then reload libnds' running clock from it
            if (rtcTimeAndDateSet(&t) == 0)
                resyncClock();
        }

        u32 led = pending_led;
        if (led != 0) {
            pending_led = 0;
            set_talk_light(led);
        }

        u32 cmd = pending_cmd;
        if (cmd != 0)
        {
            pending_cmd = 0;
            if ((cmd & IPC_CMD_MASK) == IPC_CMD_PING)
                fifoSendValue32(IPC_CH, IPC_ACK_FLAG | (cmd & 0xFFFFu));
        }

        swiWaitForVBlank();
    }

    return 0;
}
