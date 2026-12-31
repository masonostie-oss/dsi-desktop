// SPDX-License-Identifier: MIT
//
// The desktop itself: shared state, the menu-bar battery, the pointer, putting the top screen together, clicks and power saving.

#include "desktop.h"
#include "pointers.h"

int frame = 0;
int sd_ok = 0;
char root_path[160] = "";   // where the SD card starts, ends with '/'

// small status message shown in the Notes window
char status_msg[32] = "";
int status_until = 0;

void set_status(const char *s)
{
    clip_copy(status_msg, sizeof(status_msg), s, (int)sizeof(status_msg));
    status_until = frame + 120;
}

// FIFO channel shared with arm7/source/main.c (keep the two in sync)
#define IPC_CMD_PING 0x01000000u
#define IPC_ACK_FLAG 0x80000000u

// The ARM7 is asked every 2 seconds. On a DSi the level is 0..15; a DS only
// says "fine" (15) or "low" (1).
static u32 battery = 0;
int battery_frame = -1000;

static void battery_poll(void)
{
    if (frame - battery_frame > 120 || battery_frame < 0) {
        battery = getBatteryLevel();
        battery_frame = frame;
    }
}

int battery_level(void)   // 0..15
{
    battery_poll();
    return (int)(battery & BATTERY_LEVEL_MASK);
}

int battery_charging(void) { return (battery & BATTERY_CHARGER_CONNECTED) != 0; }

// 0..4 bars: the DSi's own battery icon only has 4 steps too
static int battery_bars(void)
{
    int l = battery_level();
    if (!isDSiMode()) return l >= 12 ? 4 : 1;
    return l >= 12 ? 4 : l >= 8 ? 3 : l >= 4 ? 2 : l >= 1 ? 1 : 0;
}

void draw_battery(int x, int y)
{
    int bars = battery_bars();
    frame_rect(x, y, 13, 7, BLACK);
    rect(x + 13, y + 2, 2, 3, BLACK);
    u8 bc = !colour_ui() ? BLACK : bars >= 3 ? MINT : bars == 2 ? GOLD : CORAL;
    for (int i = 0; i < bars; i++)
        rect(x + 2 + i * 2 + i / 2 * 0, y + 2, 2, 3, bc);
    if (bars < 4) rect(x + 2 + bars * 2, y + 2, 9 - bars * 2, 3, WHITE);
    if (battery_charging()) {       // a small bolt over the bars
        rect(x + 6, y + 1, 2, 2, BLACK);
        rect(x + 5, y + 3, 3, 1, BLACK);
        rect(x + 5, y + 4, 2, 2, BLACK);
        px(x + 8, y + 2, WHITE);
        px(x + 4, y + 4, WHITE);
    }
}

static void draw_link_status(void)
{
    draw_battery(W - BATT_W - 3, 2);

    // The latest status message (SAVED, STAGED OK, errors...) is also shown in
    // the menu bar, so it is visible whichever window is open.
    // It sits right of PopPol's icon and covers the clock while it shows.
    if (frame < status_until) {
        int x0 = 137, x1 = W - BATT_W - 6;
        char shown[32];
        clip_copy(shown, sizeof(shown), status_msg, (x1 - x0) / 4);
        rect(x0 - 1, 0, x1 - x0 + 2, MENU_H - 1, WHITE);
        text(x1 - text_w(shown), 3, shown, BLACK);
    }
}

// small status message shown in the SD card window
char finder_msg[32] = "";
int finder_msg_until = 0;

void set_finder_msg(const char *s)
{
    clip_copy(finder_msg, sizeof(finder_msg), s, (int)sizeof(finder_msg));
    finder_msg_until = frame + 120;
}

// Size the big buffers for the console we are running on.
void desk_mem_init(void)
{
    if (isDSiMode()) {
        NOTE_MAX = NOTE_MAX_DSI;
        MAX_ENTS = MAX_ENTS_DSI;
    }
    note = calloc(1, NOTE_MAX + 1);
    note_load_buf = malloc(NOTE_MAX + 1);
    ents = calloc(MAX_ENTS, sizeof(Ent));
    if (!note || !note_load_buf || !ents) {
        // fall back to the DS sizes if memory is somehow short
        free(note); free(note_load_buf); free(ents);
        NOTE_MAX = NOTE_MAX_DS;
        MAX_ENTS = MAX_ENTS_DS;
        note = calloc(1, NOTE_MAX + 1);
        note_load_buf = malloc(NOTE_MAX + 1);
        ents = calloc(MAX_ENTS, sizeof(Ent));
    }
}

// The pointer is a hardware sprite on the top screen, so moving it costs
// nothing and the desktop doesn't have to be redrawn.
int pointer = 0;                      // Settings > LOOK > POINTER
static u16 *cursor_gfx;

const char *pointer_name(void) { return pointers[pointer].name; }

void cursor_set(void)
{
    if (!cursor_gfx) return;
    const Pointer *p = &pointers[pointer];
    for (int i = 0; i < 4; i++) SPRITE_PALETTE[1 + i] = rgb15_of(p->rgb[i]);
    // 256-colour sprites are stored as 8x8 tiles, 64 bytes each, row-major
    // tiles; VRAM needs 16-bit writes, so pack two pixels per write.
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x += 2) {
            const char *c = p->px[y] + x;
            int t = (y / 8) * 2 + x / 8;
            u16 a = c[0] == '.' ? 0 : (u16)(c[0] - 'a' + 1), b = c[1] == '.' ? 0 : (u16)(c[1] - 'a' + 1);
            cursor_gfx[t * 32 + (y & 7) * 4 + (x & 7) / 2] = (u16)(a | (b << 8));
        }
}

void cursor_init(void)
{
    vramSetBankB(VRAM_B_MAIN_SPRITE);
    oamInit(&oamMain, SpriteMapping_1D_32, false);
    cursor_gfx = oamAllocateGfx(&oamMain, SpriteSize_16x16, SpriteColorFormat_256Color);
    cursor_set();
}

void cursor_place(int cx, int cy, int show)
{
    oamSet(&oamMain, 0, cx, cy, 0, 0, SpriteSize_16x16,
           SpriteColorFormat_256Color, cursor_gfx, -1, false, !show,
           false, false, false);
}

// A file being dragged toward the trash: outline + name next to the cursor.
static void draw_drag_ghost(int cx, int cy, const Ent *e)
{
    char nm[20];
    clip_copy(nm, sizeof(nm), e->name, 16);
    int w = text_w(nm) + 14;
    int x = cx + 6, y = cy + 10;
    if (x + w > W) x = W - w;
    if (y + 9 > H) y = cy - 12;
    rect(x, y, w, 9, WHITE);
    frame_rect(x, y, w, 9, BLACK);
    draw_small_file_icon(x + 2, y + 2, e->dir, BLACK, WHITE);
    text(x + 11, y + 2, nm, BLACK);
}

int last_icon = -1;
static int last_click_frame = -1000;

void render_top(int cx, int cy, int sel)
{
    dst = back_top;

    draw_wallpaper();

    rect(0, 0, W, MENU_H - 1, WHITE);
    rect(0, MENU_H - 1, W, 1, BLACK);
    draw_menu_titles();
    draw_pp_menu_icon();
    draw_menu_clock();
    draw_link_status();

    int trash_hot = fdrag_active && over_trash(cx, cy);
    draw_desk_icons(cx, cy, sel, trash_hot);

    for (int i = 0; i < nwins && !gdrag_active; i++)
        draw_window(&wins[i], i == nwins - 1);

    draw_desk_drag(cx, cy);
    if (fdrag_active && fdrag_idx >= 0 && fdrag_idx < nents)
        draw_drag_ghost(cx, cy, &ents[fdrag_idx]);

    if (confirm_open)
        draw_confirm();
    draw_dialog();
    if (ring_kind != RING_NONE)
        draw_ring();

    draw_tip();
    draw_open_menu(cx, cy);
}

int dragging = 0, drag_dx = 0, drag_dy = 0;
int last_row = -1, last_row_frame = -1000;

void click(int cx, int cy, int *sel)
{
    if (click_ring(cx, cy)) return;
    if (dlg_kind != DLGK_NONE) { dialog_click(cx, cy); return; }
    if (confirm_open) {
        if (in_rect(cx, cy, DLG_DELETE_X, DLG_BTN_Y, DLG_BTN_W, NB_H)) {
            confirm_open = 0;
            do_delete();
        } else if (in_rect(cx, cy, DLG_CANCEL_X, DLG_BTN_Y, DLG_BTN_W, NB_H)) {
            confirm_open = 0;
        }
        return;
    }

    if (menu_click(cx, cy)) return;

    int wi = win_at(cx, cy);
    if (wi >= 0) {
        int was_front = (wi == nwins - 1);
        bring_to_front(wi);
        Window *wn = front_win();
        // a back window has no close box drawn, so a click there only raises it
        if (was_front && btn_lights && cy < wn->y + TITLE_H && cx >= wn->x + 4 && cx < wn->x + 32) {
            int b = (cx - (wn->x + 4)) / 9;
            if (b == 0) close_win(nwins - 1);
            else if (b == 1) send_to_back(nwins - 1);
            else {
                wn->x = (W - wn->w) / 2;
                wn->y = MENU_H + (H - MENU_H - wn->h) / 2;
                if (wn->y < MENU_H) wn->y = MENU_H;
            }
        } else if (was_front && !btn_lights && in_rect(cx, cy, wn->x + 5, wn->y + 1, 9, 9)) {
            close_win(nwins - 1);
        } else if (cy < wn->y + TITLE_H) {
            dragging = 1;
            drag_dx = cx - wn->x;
            drag_dy = cy - wn->y;
        } else if (is_notes(wn)) {
            click_notes(wn, cx, cy);
        } else if (is_finder(wn)) {
            click_finder(wn, cx, cy);
        } else if (is_arcade(wn)) {
            click_arcade(wn, cx, cy);
        } else if (is_listen(wn)) {
            click_listen(wn, cx, cy);
        } else if (is_time(wn)) {
            click_time(wn, cx, cy);
        } else if (is_web(wn)) {
            click_web(wn, cx, cy);
        } else if (is_camera(wn)) {
            click_camera(wn, cx, cy);
        } else if (strcmp(wn->title, "TRASH") == 0) {
            click_trash(wn, cx, cy);
        } else if (is_poppol(wn)) {
            click_poppol(wn, cx, cy);
        } else if (is_settings(wn)) {
            click_settings(wn, cx, cy);
        } else if (is_utilities(wn)) {
            click_utilities(wn, cx, cy);
        } else if (is_calc(wn)) {
            click_calculator(wn, cx, cy);
        } else if (is_paint(wn)) {
            click_paint(wn, cx, cy);
        } else if (is_memos(wn)) {
            click_memos(wn, cx, cy);
        } else if (is_xfer(wn)) {
            click_xfer(wn, cx, cy);
        }
        return;
    }

    int hit = -1;
    for (int i = 0; i < nicons; i++)
        if (icon_hit(i, cx, cy)) hit = i;

    if (hit >= 0 && hit == last_icon && frame - last_click_frame < 25) {
        icon_open(hit);
    } else if (hit >= 0) {
        idrag_start(hit, cx, cy);
    }
    last_icon = hit;
    last_click_frame = frame;
    *sel = hit;
}

// Lid: closing it puts the DSi to sleep (libnds does that a third of a second
// later), unless music is playing or the countdown timer is running. Then
// the screens go dark and the desktop keeps going, like DSi Sound does with
// headphones in; once the music stops it sleeps. Wi-Fi is switched off
// before sleeping, because a sleeping DSi loses the connection anyway.
//
// Battery saver (Settings > Display, or PopPol "saver off" / "saver on"):
// after a while with no buttons or stylus the screens dim, and the first
// touch only wakes them. Wi-Fi goes off when nothing has used it for two
// minutes. Alarms only ring
// while the DSi is awake and open, as before.

static int lid_shut = 0, lid_awake = 0;   // lid_awake: shut, but kept running
static int idle_frames = 0, dimmed = 0, net_idle = 0;

static void screens_dark(int dark)
{
    if (dark) {
        powerOff(PM_BACKLIGHT_TOP | PM_BACKLIGHT_BOTTOM);
    } else {
        powerOn(PM_BACKLIGHT_TOP | PM_BACKLIGHT_BOTTOM);
        systemSetBacklightLevel((u32)set_bright);
    }
}

static int keep_running(void)
{
    return music_state() == MUSIC_PLAYING || tmr_state == 1 || ring_kind != RING_NONE || rec_on || xf_state == 2;
}

// Once a frame, right after scanKeys(). Returns 1 when this frame's input
// only woke the screens and should be ignored.
int power_tick(u32 held, u32 down)
{
    int shut = (held & KEY_LID) != 0;
    if (shut && !lid_shut) {
        lid_shut = 1;
        if (keep_running()) {
            disableSleep();
            lid_awake = 1;
            screens_dark(1);
        } else {
            net_off();
        }
    } else if (shut && lid_awake && !keep_running()) {
        lid_awake = 0;                     // the music ended: sleep now
        net_off();
        enableSleep();
    } else if (!shut && lid_shut) {
        lid_shut = 0;
        if (lid_awake) {
            lid_awake = 0;
            enableSleep();
        }
        screens_dark(0);
        idle_frames = 0;
        dimmed = 0;
    }
    if (lid_shut) return 1;

    int woke = 0;
    if ((held & ~KEY_LID) || down) {
        if (dimmed) {
            systemSetBacklightLevel((u32)set_bright);
            dimmed = 0;
            woke = 1;
        }
        idle_frames = 0;
    } else if (++idle_frames == dim_secs * 60 && dim_secs && set_bright > 1 && ring_kind == RING_NONE) {
        systemSetBacklightLevel(1);
        dimmed = 1;
    }
    if (dimmed && ring_kind != RING_NONE) {       // an alarm lights them again
        systemSetBacklightLevel((u32)set_bright);
        dimmed = 0;
    }

    // Wi-Fi with nothing using it
    if (wifi_idle_off && net_state() != NET_OFF && find_win("WEB") < 0 && xf_state == 0 &&
        find_win("SETTINGS") < 0 && !net_fetch_busy() &&
        sync_state == 0) {
        if (++net_idle >= 2 * 60 * 60) {
            net_off();
            net_idle = 0;
        }
    } else {
        net_idle = 0;
    }
    return woke;
}
