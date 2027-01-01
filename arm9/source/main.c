// SPDX-License-Identifier: MIT
//
// DSi Desktop: starting up and the main loop.

#include "desktop.h"

// What a finger on the bottom screen is touching: a tab's page or Paint's canvas.
static int touch_surface(int mode) { return paint_on_pad(mode) ? 100 : mode; }

static int launch_wait = 0;   // frames to wait so "LAUNCHING" is seen
static void launch_soon(void)
{
    set_status("LAUNCHING");
    launch_wait = 3;
}

int main(int argc, char **argv)
{
    desk_mem_init();
    crash_init();

    // Our own path, so Arcade can tell nds-bootstrap where to come back to.
    if (argc > 0 && argv && argv[0] &&
        (strncmp(argv[0], "sd:/", 4) == 0 || strncmp(argv[0], "fat:/", 5) == 0))
        clip_copy(own_path, sizeof(own_path), argv[0], (int)sizeof(own_path) - 1);

    // top screen
    videoSetMode(MODE_5_2D);
    vramSetBankA(VRAM_A_MAIN_BG);
    int bg_top = bgInit(3, BgType_Bmp8, BgSize_B8_256x256, 0, 0);
    u8 *fb_top = (u8 *)bgGetGfxPtr(bg_top);

    // bottom screen
    videoSetModeSub(MODE_5_2D);
    vramSetBankC(VRAM_C_SUB_BG);
    int bg_bot = bgInitSub(3, BgType_Bmp8, BgSize_B8_256x256, 0, 0);
    u8 *fb_bot = (u8 *)bgGetGfxPtr(bg_bot);
    screen_bot = fb_bot;
    theme_apply();

    sd_ok = fatInitDefault();
    if (sd_ok && getcwd(root_path, sizeof(root_path) - 2)) {
        size_t rl = strlen(root_path);
        if (rl > 0 && root_path[rl - 1] != '/') {
            root_path[rl] = '/';
            root_path[rl + 1] = 0;
        }
    }
    build_keys();
    keysSetRepeat(20, 4);
    cursor_init();
    sound_init();
    settings_load();
    icons_load();
    if (wall == WP_PICTURE && !(sd_ok && wall_pic[0] && wall_load(wall_pic))) wall = 0;
    theme_apply();
    {
        char wp[64];
        find_card_root();
        snprintf(wp, sizeof(wp), "%s_nds/dsi-desktop-wifi.txt", card_root);
        net_saved_load(sd_ok ? wp : NULL);
    }
    spaces_load();
    pp_setup();
    note_backup_find();
    prof_add("boot.count", 1);
    if (prof_get("saver.off")) {             // C17 kept "saver off" in PopPol's profile
        dim_secs = 0;
        wifi_idle_off = 0;
        prof_set("saver.off", 0);
        settings_save();
    }
    {
        static char bday_tip[64];
        char nm[ME_LEN];
        if (profile_is_birthday() && me_name(nm, sizeof(nm))) {
            snprintf(bday_tip, sizeof(bday_tip), "Happy birthday, %s!", nm);
            tip_offer(bday_tip, 100);
        } else {
            tip_offer(tips_event("boot"), 100);   // after the startup chime
        }
    }
    irqSet(IRQ_VBLANK, vbl_handler);
    irqEnable(IRQ_VBLANK);
    if (startup_chime == 1) {                // any of the tunes, but never the last one again
        int t = (prof_get("tune.last") + 1 + (int)((u32)time(NULL) % (TUNE_N - 1))) % TUNE_N;
        prof_set("tune.last", t);
        sound_startup(t);
    } else if (startup_chime) {
        sound_startup(startup_chime - 2);
    }

    int mode = MODE_KEYS;
    int cx = W / 2, cy = H / 2;
    int sel = -1;
    int touch_started_in_tabs = 0, touch_on = 0;
    int held_key = -1, held_frames = 0;

    // Redraw a screen only when something on it may have changed. Nothing
    // animates except the Notes text cursor (which blinks every 16 frames)
    // and status messages that time out, so a top-screen refresh every 16
    // frames covers those.
#ifdef PREVIEW_OPEN       // screenshots only: windows to open at boot, e.g. "ARCADE"
    {
        static const char *const pv[] = { PREVIEW_OPEN };
        for (unsigned i = 0; i < sizeof(pv) / sizeof(pv[0]); i++) open_window(pv[i]);
    }
#ifdef PREVIEW_TAB
    arc_tab = PREVIEW_TAB;
#endif
#ifdef PREVIEW_MODE
    mode = PREVIEW_MODE;
#endif
#endif
    int redraw_top = 1, redraw_bot = 1;
    int prev_cx = -1, prev_cy = -1, prev_pressed = -1;

    while (1) {
        frame++;
        scanKeys();
        u32 held = keysHeld();
        u32 down = keysDown();
        if (power_tick(held, down)) down = 0;     // that press only woke the screens
        int a_used = 0;      // A was used for something else this frame

        // Select: a tap switches KEYS / PAD (on release), holding it for
        // half a second calls PopPol.
        {
            static int sel_frames = 0;
            if (held & KEY_SELECT) {
                sel_frames++;
                if (sel_frames == 30) {
                    pp_open();
                    mode = MODE_POP;
                    sound_tick();
                    redraw_top = redraw_bot = 1;
                }
            } else {
                if (sel_frames > 0 && sel_frames < 30)
                    mode = (mode == MODE_KEYS) ? MODE_PAD : MODE_KEYS;
                sel_frames = 0;
            }
        }
        // START asks before leaving; not over another box, which may hold typing
        if ((down & KEY_START) && !cam_on && (dlg_kind == DLGK_NONE || dlg_kind == DLGK_LEAVE))
            dlg_kind = (dlg_kind == DLGK_LEAVE) ? DLGK_NONE : DLGK_LEAVE;
        if (!cam_on && (held & KEY_L) && (held & KEY_R) && (down & (KEY_L | KEY_R))) {
            shot_pending = 1;                  // L + R: a screenshot
            down &= ~(KEY_L | KEY_R);
        }
        // Arcade, Drives' PLAY and the START menu ask for a hand-off here
        int want_launch = !cam_on && arcade_go;
        arcade_go = 0;
        if (want_launch && launch_wait == 0) {
            if (!nds_staged) {
                set_status("STAGE FIRST");
                sound_beep();
            } else {
                before_losing(LOSE_ALL, launch_soon);
            }
        }
        if (launch_wait > 0 && --launch_wait == 0) {
            const char *e = launch_staged();   // does not return on success
            if (e) { set_status(e); sound_beep(); }
        }


        // ---- what every app does whether its window is in front, behind or
        // closed: the clock, songs, copies, pages, PopPol's thinking...
        for (int i = 0; i < napps; i++)
            if (apps[i]->tick) {
                int r = apps[i]->tick();
                if (r == 2 || (r && find_win(apps[i]->title) >= 0)) redraw_top = 1;
            }
        if (tip_tick() || zoom_running()) redraw_top = 1;
        if (ring_kind != RING_NONE) {
            if (down & KEY_A) { ring_stop(0); a_used = 1; }
            if ((frame & 7) == 0) redraw_top = 1;      // wobble the clock icon
        }

        // ---- CAMERA has both screens to itself
        if (cam_pending) {
            cam_pending = 0;
            cam_enter();
            redraw_top = redraw_bot = 1;
        }
        if (cam_on && ring_kind != RING_NONE) cam_leave();      // an alarm wins
        if (cam_on) {
            int tx = -1, ty = -1;
            if (down & KEY_TOUCH) {
                touchPosition t;
                touchRead(&t);
                tx = t.px;
                ty = t.py;
            }
            if (cam_frame(down, tx, ty)) redraw_bot = 1;
            if (cam_on) {
                if (redraw_bot) {
                    render_cam_bottom();
                    DC_FlushRange(back_bot, W * H);
                }
                cursor_place(cx, cy, 0);
                cothread_yield_irq(IRQ_VBLANK);
                oamUpdate(&oamMain);
                if (redraw_bot) dmaCopy(back_bot, fb_bot, W * H);
                redraw_top = redraw_bot = 0;
                continue;
            }
            down = 0;                         // that press closed the camera
            redraw_top = redraw_bot = 1;
        }

        // ---- stylus
        int pressed_key = -1;
        int pad_painting = 0;      // drawing on the bottom-screen Paint canvas
        if (held & KEY_TOUCH) {
            touchPosition t;
            touchRead(&t);

            if (down & KEY_TOUCH) {
                touch_started_in_tabs = (t.py < TAB_H);
                touch_on = touch_surface(mode);
                if (touch_started_in_tabs) {
                    mode = t.px * NTABS / W;
                    if (mode >= NTABS) mode = NTABS - 1;
                    if (mode == MODE_POP) pp_open();
                }
            }

            // A finger that was down when the screen under it changed (Paint just
            // opened, a box came up) does nothing more until it is lifted.
            if (!touch_started_in_tabs && touch_on == touch_surface(mode)) {
                if (paint_on_pad(mode)) {
                    paint_pad_touch(t.px, t.py, (down & KEY_TOUCH) != 0);
                    pad_painting = 1;
                } else if (mode == MODE_POP) {
                    if (down & KEY_TOUCH) mode = pop_tab_touch(t.px, t.py, mode);
                } else if (mode == MODE_SPACES) {
                    mode = spaces_touch(t.px, t.py, (down & KEY_TOUCH) != 0);
                    redraw_bot = 1;
                } else if (mode == MODE_PAD) {
                    cx = t.px;
                    cy = t.py;
                } else {
                    pressed_key = key_at(t.px, t.py);
                    if ((down & KEY_TOUCH) && pressed_key >= 0)
                        press_key(&keys[pressed_key]);
                }
            }
        }

        // ---- hold DEL to keep deleting
        if (pressed_key >= 0 && pressed_key == held_key && keys[pressed_key].c == '\b') {
            held_frames++;
            if (held_frames > 30 && (held_frames & 3) == 0)
                type_char('\b');
        } else {
            held_frames = 0;
        }
        held_key = pressed_key;

        // ---- d-pad nudge
        if (held & KEY_LEFT)  cx -= 2;
        if (held & KEY_RIGHT) cx += 2;
        if (held & KEY_UP)    cy -= 2;
        if (held & KEY_DOWN)  cy += 2;
        if (cx < 0) cx = 0;
        if (cx > W - 1) cx = W - 1;
        if (cy < 0) cy = 0;
        if (cy > H - 1) cy = H - 1;

        // ---- B cancels the delete dialog; otherwise Y / B scroll the front
        // window up / down. Y with nothing to scroll opens Spaces.
        Window *fw = front_win();
        u32 rpt = keysDownRepeat();      // hold Y or B to keep scrolling
        int sdir = (rpt & KEY_B) ? 1 : (rpt & KEY_Y) ? -1 : 0;
        if (dlg_kind == DLGK_UNLAUNCH) {
            // A and B held for 3/4 s: restart with them still down, so
            // Unlaunch opens its menu instead of starting the desktop again
            a_used = 1;                      // A is for holding here, not clicking
            if ((held & (KEY_A | KEY_B)) == (KEY_A | KEY_B)) unl_hold++;
            else unl_hold = 0;
            redraw_top = 1;
            if (unl_hold >= 45) {
                finish_files();
                music_stop();
                net_off();
                systemReboot();
                unl_hold = 0;
            }
        } else if (dlg_kind != DLGK_NONE) {
            if (down & KEY_B) dialog_b();
        } else if (confirm_open) {
            if (down & KEY_B) confirm_open = 0;
        } else if (menu_open >= 0 && (down & KEY_B)) {
            menu_open = -1;
        } else if (fw && fw->app->answer && (down & (KEY_A | KEY_B)) && fw->app->answer(down)) {
            a_used = 1;
        } else if (sdir && fw && fw->app->scroll && fw->app->scroll(fw, sdir)) {
            // the app moved
        } else if (sdir && !(down & KEY_Y)) {
            // a held Y over nothing to scroll does nothing more
        } else if (down & KEY_Y) {
            mode = (mode == MODE_SPACES) ? MODE_KEYS : MODE_SPACES;
            sound_tick();
        }

        // ---- click: L or A (A is skipped when it just stopped an alarm or
        // answered PopPol)
        u32 click_down = down & (a_used ? KEY_L : CLICK_KEYS);
        if (click_down)
            click(cx, cy, &sel);

        // ---- the app in front follows the pointer: strokes in Paint, text
        // being selected, buttons that repeat. A stylus stroke on Paint's
        // bottom-screen canvas was handled above.
        fw = front_win();
        if (fw && fw->app->front && !pad_painting) {
            Pointing p = {
                .x = cx, .y = cy, .moved = cx != prev_cx || cy != prev_cy,
                .over = !dragging && menu_open < 0 && !confirm_open && !dlg_kind && win_at(cx, cy) == nwins - 1,
                .down = (held & CLICK_KEYS) != 0,
            };
            if (fw->app->front(fw, &p)) redraw_top = 1;
        }

        // ---- dragging a window
        if (dragging) {
            Window *wn = front_win();
            if ((held & CLICK_KEYS) && wn) {
                wn->x = cx - drag_dx;
                wn->y = cy - drag_dy;
                if (wn->y < MENU_H) wn->y = MENU_H;
                if (wn->x < 0) wn->x = 0;
                if (wn->x > W - 20) wn->x = W - 20;
                if (wn->y > H - TITLE_H) wn->y = H - TITLE_H;
            } else {
                dragging = 0;
            }
        }

        // ---- dragging a game out of Arcade
        if (gdrag_tick(cx, cy, (held & CLICK_KEYS) != 0)) redraw_top = 1;

        // ---- dragging a desktop icon
        if (idrag >= 0 && idrag_tick(cx, cy, (held & CLICK_KEYS) != 0, &sel)) redraw_top = 1;

        // ---- dragging a file to the Trash or the desktop
        if (fdrag_idx >= 0) {
            if (held & CLICK_KEYS) {
                int dx = cx - fdrag_sx, dy = cy - fdrag_sy;
                if (dx * dx + dy * dy > 16) fdrag_active = 1;
            } else {
                if (fdrag_active && over_trash(cx, cy)) {
                    ask_delete(fdrag_idx);
                } else if (fdrag_active && cy >= MENU_H && win_at(cx, cy) < 0) {
                    char p[PATH_LEN];                  // onto the desktop: a shortcut
                    path_in_cwd(p, sizeof(p), ents[fdrag_idx].name);
                    shortcut_add(p, cx - ICON_W / 2, cy - ICON_H / 2);
                }
                fdrag_idx = -1;
                fdrag_active = 0;
            }
        }

        // ---- work out what needs redrawing
        u32 up = keysUp();
        if ((up & KEY_TOUCH) && mode == MODE_SPACES && !touch_started_in_tabs) {
            mode = spaces_release();
            redraw_top = 1;
        }
        if (mode == MODE_SPACES && frame == sp_msg_until) redraw_bot = 1;
        int moved = (cx != prev_cx || cy != prev_cy);
        if (down || up) redraw_top = redraw_bot = 1;
        if (moved && (dragging || fdrag_idx >= 0 || menu_open >= 0)) redraw_top = 1;
        if (pad_painting) redraw_top = redraw_bot = 1;
        if (moved && mode == MODE_PAD) redraw_bot = 1;
        if (pressed_key != prev_pressed) redraw_bot = 1;
        if (held_frames > 30) redraw_top = 1;          // DEL repeat edits what's in front
        if ((frame & 15) == 0 || launch_wait) redraw_top = 1;
        prev_cx = cx;
        prev_cy = cy;
        prev_pressed = pressed_key;

        static int was_shut = 0;
        if (lid_is_shut()) redraw_top = redraw_bot = 0;     // nobody can see it
        else if (was_shut) redraw_top = redraw_bot = 1;
        was_shut = lid_is_shut();
        if (shot_pending) redraw_top = redraw_bot = 1;
        if (redraw_top) {
            render_top(cx, cy, sel);
            // The DMA copy below reads main RAM directly and can't see what
            // is still sitting in the ARM9's data cache, so write it out first.
            DC_FlushRange(back_top, W * H);
        }
        if (redraw_bot) {
            render_bottom(mode, cx, cy, pressed_key);
            DC_FlushRange(back_bot, W * H);
        }
        cursor_place(cx, cy, 1);
        if (shot_pending) {                    // the frame just drawn, without the menu
            shot_pending = 0;
            take_screenshot();
        }

        // like swiWaitForVBlank(), but lets Wi-Fi's threads run while we wait
        cothread_yield_irq(IRQ_VBLANK);
        oamUpdate(&oamMain);
        if (redraw_top) dmaCopy(back_top, fb_top, W * H);
        if (redraw_bot) dmaCopy(back_bot, fb_bot, W * H);
        redraw_top = redraw_bot = 0;
    }

    return 0;
}
