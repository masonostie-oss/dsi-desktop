# dsi-desktop

A classic Mac OS-style desktop for the Nintendo DSi, written as a DSi homebrew app with [BlocksDS](https://blocksds.github.io/docs/). It is a shell, not a true operating system: it draws the desktop and (eventually) hands off to other software to launch games and homebrew.

The icons are 11x11 pixels, redrawn from the classic 32x32 Mac look so they fit the DSi's 256x192 screens. Everything is 1-bit black and white.

**Status:** early prototype. It builds and runs, but a lot is still missing (see the roadmap).


## Screenshots

Top and bottom screens (rendered on a PC from the same drawing code, at 2x):

| Desktop | PopPol | Time | Spaces + a tip | Settings |
|---|---|---|---|---|
| ![Desktop](docs/screenshots/desktop.png) | ![PopPol](docs/screenshots/poppol.png) | ![Time](docs/screenshots/time.png) | ![Spaces and a PopPol tip](docs/screenshots/spaces-tip.png) | ![Settings](docs/screenshots/settings.png) |

## What works

- Top screen: menu bar, dotted desktop pattern, six labelled icons, arrow cursor
- Draggable windows with a striped title bar and close box
- Up to two windows open at once. Click a window to bring it to the front; opening a third closes the one at the back
- Bottom screen: an on-screen keyboard laid out like a phone's (C24): letters on the first page; 123 for numbers and common punctuation; #+= for the rest. SHIFT works as before: tap once for one capital, twice quickly for caps lock. A strip of arrow keys sits above the letters to move the Notebook's cursor, and the letter you're pressing pops up above your finger. There's also an absolute-position trackpad, with a KEYS/PAD tab to switch
- Notebook window you can type into, with SAVE, NEW and RENAME buttons (new notes are saved as noteN.txt in sd:/Documents; RENAME, or File > Rename in Notebook or Drives, renames a file and keeps its extension). Notes hold up to 64 KB on a DSi (16 KB on a DS) and scroll with the arrows or Y/B
- Drives (SD card browser): navigate folders, and double-click a .txt file to open it in Notes
- Trash: dragging a file or folder onto the Trash icon (or Drives FILE > MOVE TO TRASH) moves it into _trash on the same card, so nothing is lost by mistake. The Trash window lists it; PUT BACK returns it to the folder it came from, and EMPTY TRASH (also in SPECIAL) deletes everything in it for good after asking
- Notebook editing (C20c): a text cursor, long lines wrap at the window edge, and the keyboard has arrow keys (< ^ V >; SHIFT + arrow selects). Tap to place the cursor, drag with the stylus to select. EDIT has UNDO, CUT, COPY, PASTE, SELECT ALL; FILE > OPEN NOTE... opens Drives in Documents
- Drives: each file shows its size; FILE > SORT cycles name / size / date (date shows MM-DD), and GET INFO shows a file's size, date and full path. FILE has OPEN, NEW FOLDER, RENAME and MOVE TO TRASH; EDIT has UNDO, CUT, COPY and PASTE (files or whole folders; copies run in the background with progress in the window). UNDO takes back the last move to Trash, rename, move, copy (the copy goes to the Trash) or new folder. Double-clicking a .BMP opens it: drawings in Paint, anything else in the camera's album.
- Paint (C20c): six colours (black, red, blue, green, yellow, purple), a FILL bucket, and UNDO (8 steps on a DSi, 2 on a DS; also EDIT > UNDO). FILE has NEW DRAWING, OPEN DRAWING (opens Drives in Pictures), SAVE DRAWING (saves over the drawing you opened) and SAVE AS NEW.
- Camera (DSi mode): opening it fills both screens. The top screen shows the camera live; SNAP (or A, L, R) saves a 640 x 480 photo as PHOTO001.BMP, PHOTO002.BMP... in sd:/Pictures; SWITCH (or X) flips between the inside and outside cameras. The inside camera shows like a mirror (MIRROR turns it off; saved photos are never flipped). TIMER cycles OFF / 3 s / 10 s and counts down on the SNAP button. ALBUM shows every BMP in Pictures, drawings too, and WALLPAPER makes the one on screen the desktop wallpaper. B goes back to the desktop.
- Look (Settings > LOOK): four themes, CLASSIC MAC (cream paper, six colours), DSI RETRO (white and DSi cyan), CYBER TERMINAL (teal and amber) and OWL MONO (the original black and white). Colour only fills icon details, the chosen tab, ENTER/ASK/= (gold), DEL/CLEAR (coral), the battery (green, gold, red) and the desktop backdrop; text and thin frames stay black and white. Window buttons are traffic lights (close, send to back, centre) or the classic close box. Wallpapers: DOTS, GRID, HILLS, WAVES and POPPOL, then any BMP in sd:/Pictures (1, 4, 8, 24 or 32-bit; drawings and photos work). Drawings use the theme's colours; photos are shrunk to fill the desktop and shown with 216 colours (dots in OWL MONO).
- Arcade: two tabs. DS + DSI lists the .nds files in roms/nds, roms/dsi, nds, games, homebrew, roms (two folders deep) and the root of the card. GBA lists the .gba files in roms/gba, gba, roms and the root, and runs them in TWiLight Menu++'s GBA emulator: GBARunner3 (sd:/_nds/TWiLightMenu/emulators/GBARunner3.nds) if it is there, otherwise GBARunner2 for the DSi through nds-bootstrap-hb, which needs the GBA BIOS as bios.bin at the top of the card, in gba/ or in _gba/. Double-click one, or select it and press PLAY. Homebrew starts directly. Retail games start through nds-bootstrap (installed with TWiLight Menu++): Arcade writes the game into sd:/_nds/nds-bootstrap.ini, uses the same saves/ folder as TWiLight, creates a 512 KB save if there is none, and sets QUIT_PATH so quitting the game comes back to the desktop. DSiWare (.nds or .dsi files with a DSiWare title ID) also starts through nds-bootstrap, always in DSi mode at full speed; its saves live next to the game's other saves as <name>.pub, <name>.prv and <name>.bnr, and Arcade creates blank, correctly formatted ones the first time if the game needs them. On the DS + DSI tab, INFO shows the game's icon and title from its banner, plus per-game options that are kept in sd:/_nds/dsi-desktop-games.txt: CPU speed (normal or 133 MHz), VRAM boost, DSi mode and language. If a DSiWare game won't start, try giving its file a shorter name. TILES (C23) switches Arcade to a full-screen row of big tiles, like a games console's home screen: each DS and DSi game shows its own icon and title from inside the file; GBA games (which carry no icon) and files without one get a drawn cartridge with their initials. Tap a tile to pick it and tap it again to play; Y/B move left and right; LIST goes back. The choice is remembered (ARCVIEW= in the settings file)
- Menu bar: click a title with L to open its menu. OWL: About, Settings. File and Edit follow the front window (Notebook: new, save, rename, insert date, clear; Paint: save, clear; Drives: rename; Web: add bookmark, home; Arcade: refresh; Listen: play/pause, next). View opens any app. Special: play/pause music, next song, empty trash, take screenshot, leave desktop, shut down. The OWL badge menu has RESTART DESKTOP. Tapping the clock opens Time and tapping the battery opens Settings. The time (12-hour, or 24-hour if set in Settings) and a battery gauge show on the right; the build number is in About
- Settings, with tabs like the DSi's own System Settings: DISPLAY (brightness, dim the screens after 30 s / 1 min / 5 min / never, turn idle Wi-Fi off, battery), SOUND (volume, clicks and beeps, startup chime), CLOCK (12 or 24 hour, time zone, OPEN TIME), WI-FI (networks in range with signal bars: tap one and JOIN, type the password for a new one; WEP, WPA2 and open networks work, old WPA doesn't. Networks that work are remembered in sd:/_nds/dsi-desktop-wifi.txt, nothing is written to the console; FORGET drops one), POPPOL (tips, voice bips, talk light, edit his answers) and SYSTEM (owner, build, RESCUE MENU, SHUT DOWN). Kept in sd:/_nds/dsi-desktop.cfg. The clock itself is set in Time > Clock > SET (written to the DSi's clock chip by the ARM7)
- Utilities: a folder with Calculator, Voice Memos, File Transfer (exact to 6 decimal places, works with the on-screen keyboard too) and Paint (black, red and blue; hold L on the top screen, or switch to PAD and the canvas moves to the bottom screen to draw on with the stylus; eraser, thin/thick, clear, and SAVE to sd:/Pictures/DRAWn.BMP)
- Voice Memos (Utilities, C21): RECORD records the microphone (16-bit mono, 8 kHz, about 1 MB a minute) to sd:/Music/Memos/MEMO001.WAV, MEMO002.WAV...; a level meter and timer show while it records, and music pauses until it stops. The list shows each memo's length, newest first: double-click or PLAY to listen, RENAME, or TRASH (moves it to the Trash). Recordings stop by themselves after 30 minutes or when the card is full, and keep going with the lid shut. Listen leaves the Memos folder out of its song list. Since C25b memos are boosted 4x (+12 dB) with the mic's DC offset removed
- File Transfer (Utilities, C22): press START and the DSi joins Wi-Fi and shows an address such as 192.168.1.23. Type it into a web browser on a PC or phone on the same Wi-Fi to see the SD card's folders: click a file to download it, drop files on the page (or Choose Files) to send them to the folder you're in, and make new folders. Nothing is ever replaced or deleted: a file sent with a name that's taken is saved as NAME (2).EXT, and a file that doesn't arrive whole isn't kept. Only the SD card can be reached. It keeps running with the window closed (arrows in the menu bar) and with the lid shut, until STOP
- Listen: plays WAV songs (8, 16 or 24-bit PCM, mono or stereo, 4 to 48 kHz) from sd:/music (and folders inside it) and the root of the card. Double-click a song, or use the previous, play/pause, next, stop and shuffle buttons; tap the bar to jump. Music keeps playing while you use other windows or close Listen, and goes on to the next song at the end. A note in the menu bar shows that music is on. Double-clicking a .wav in Drives plays it too. Songs are streamed from the card, so any length works
- Time: a clock face with the date; four daily alarms (kept in the settings file, with a bell in the menu bar when one is on); a countdown timer; and a stopwatch with laps. Alarms and the timer ring with a SNOOZE/STOP box from any window (A stops), pausing any music, but only while the desktop is running. Hold L or A on a - or + to step quickly
- PopPol: a helper you call by holding SELECT, from the little yellow head in the menu bar, from View > PopPol, or from the POPPOL tab on the bottom screen. Type a question on KEYS and press ENTER, or tap one of the three ideas. It opens apps ("open notebook"), starts Arcade games by name ("play tetris"), plays or skips music, and answers how-to questions. Spelling mistakes are fixed against its word list. Anything it does, it asks first (YES / NO, or A / B). Answers come from sd:/_nds/poppol/facts.txt, written the first time it runs. Edit it in Notebook to change or add answers
- PopPol tips (C14): now and then a short tip slides up at the bottom of the top screen (first time you open an app, low battery, late at night...). It never takes clicks and goes away by itself; hold SELECT while it shows to read it again in PopPol's window. Tips come from sd:/_nds/poppol/tips.txt (editable), and PopPol keeps simple counters such as open.NOTEBOOK=3 in sd:/_nds/poppol/profile.txt. Tell PopPol "tips off" / "tips on", or "voice off" / "voice on" for his word bips
- PopPol window (C16): CHATS shows past questions and answers (Y/B scroll); every chat is also saved to sd:/_nds/poppol/chats/YYYY-MM-DD.txt. Under each answer: which fact answered (@name), how sure (%), and the token count. Facts can have several say: lines (one is picked at random), used for stories. While PopPol talks, a DSi light comes on: the wireless light by default; tell PopPol "light camera", "light power" (blinks) or "light off". The built-in facts grew to ~80 topics; an unedited C11 facts.txt is upgraded automatically
- PopPol's brain (C25): when the rules aren't sure, a small ternary transformer (1.4M weights of -1, 0 and +1, integer maths, hot loops in ITCM) reads the question and picks which fact answers it, so the answer always comes from facts.txt. It runs between frames (PopPol shows "Thinking..."), only in DSi mode, and is built into the .nds; a brain.ppm in sd:/_nds/poppol/ replaces it. The facts grew to 97 topics covering everything up to C24, and an unedited C11/C16 facts.txt is upgraded automatically. On questions it never trained on, rules and brain together pick the right fact 96.6% of the time (the old talking model: 87.3%). The training kit (make_data.py, router.py) is in the project files
- Web: a simple text browser. Pages load over Wi-Fi using networks added in Settings > Wi-Fi or saved in the console's own settings (on a DSi, WPA2 ones too). Plain http:// pages load directly; https:// pages open through FrogFind's reader, and words typed in the address bar search with FrogFind. The home page has a "DSi Web" list of sites that work well (FrogFind, 68k.news, Wiby, wttr.in weather, NPR text, CNN Lite, Wikipedia) and your own bookmarks (ADD saves the page to sd:/_nds/dsi-desktop-bookmarks.txt). Point at a link and press L or A to follow it; Y/B scroll; BACK and HOME. Pages load in the background, so music keeps playing
- Time > Clock > SYNC sets the clock from the internet (pool.ntp.org). The first time, the time zone is worked out from the clock as it was; - and + change it by an hour (for summer time). Saved as TZ= in the settings file
- START (or Special > Leave Desktop) asks first: TWILIGHT starts sd:/BOOT.NDS (TWiLight Menu++), so it also works when the DSi starts straight into the desktop; UNLAUNCH (DSi only) asks you to hold A and B, then restarts the DSi with them held so Unlaunch opens its menu; SHUT DOWN; or CANCEL
- Sounds: a startup chord, keyboard ticks, a crumple when something is deleted and a beep on errors. They are generated at startup, so there are no sound files
- The pointer is a hardware sprite, and each screen is only redrawn when something on it changes
- On a DSi, folders list up to 1024 items (128 on a DS)
- Lid: closing it puts the DSi to sleep (Wi-Fi is switched off first). If music is playing or the countdown timer is running, the screens go dark instead and it keeps going, then sleeps when the music stops
- Stability (C26): settings, Wi-Fi networks, Spaces, bookmarks, PopPol's counters and notes are saved to a .new file first and then swapped in, so a power cut mid-save never leaves half a file (a whole .new left behind is picked up next time). Low battery always warns, with a beep, even with PopPol's tips off, and again when it's nearly empty
- Battery saver: after a minute with no input the screens dim (the first touch only wakes them), and Wi-Fi switches off when nothing has used it for two minutes. Tell PopPol "saver off" / "saver on"
- The owner's name, birthday and favourite colour come from the DSi's own settings (read only): About shows them, PopPol knows them ("what's my name", "when is my birthday") and says happy birthday on the day
- Arcade makes each new DS save the size its game needs (1, 8, 16 or 64 MB for the few games that need more than 512 KB) and makes an existing save longer if it is too small. Saves are never shortened or changed otherwise
- Launching passes the file's path to the program (argv), and quiets interrupts, DMA, timers and sound on both CPUs first

## Controls

| Input                 | Action                                               |
| --------------------- | ---------------------------------------------------- |
| Stylus (Pad mode)     | Move the cursor to the touched position              |
| Stylus (Keys mode)    | Tap keys on the keyboard                             |
| L or A                | Click. Press twice quickly to open an icon or folder |
| Hold L/A on a title bar | Drag the window                                    |
| Hold L/A on a file    | Drag it to the Trash (PUT BACK in the Trash window)  |
| D-pad                 | Nudge the cursor                                     |
| L + R together        | Screenshot of both screens to sd:/Pictures/SHOTnnn.BMP |
| SELECT (tap)          | Switch between Keys and Pad                          |
| SELECT (hold)         | Call PopPol                                          |
| Y / B                 | Scroll the front window up / down (hold to repeat)   |
| B (delete dialog)     | Cancel                                               |
| START                 | Leave the desktop (asks first: rescue menu or shut down) |
| Y (nothing to scroll) | Show or hide Spaces on the bottom screen             |
| X                     | After opening an .nds info: copy it into RAM. Press again to launch it |
| R                     | After X: launch it (same as pressing X again)         |

## Building

1. Install the [Wonderful Toolchain](https://wonderful.asie.pl/) and BlocksDS (see the [BlocksDS setup docs](https://blocksds.github.io/docs/)).

2. Open a Wonderful Toolchain shell and run:

   ```
   make
   ```

3. Run the resulting `.nds` file in melonDS (will need to be properly set up for dsi for certain features), or copy it to your DSi's SD card and launch it from TWiLight Menu++.

## Running as your DSi's startup app

In `sd:/_nds/TWiLightMenu/settings.ini`, set `AUTORUNGAME = 1` and select dsi-desktop.nds in TWiLight Menu++. TWiLight then launches the desktop on boot, and START relaunches it.

## Project layout

- `arm9/source/main.c`: the desktop, input, Notes and file browser
- `arm9/source/music.c`, `music.h`: Listen's player. Streams a WAV file into ring buffers that the sound hardware loops over, and uses ARM9 timers 0 and 1 to follow how far it has played
- `arm9/source/poppol.c`, `poppol.h`: PopPol's fact file, matching rules and typo fixer (the window and tab are drawn in main.c)
- `arm9/source/ppm.arm.c`, `ppm_kern.arm.c`, `ppm.h`: PopPol's brain engine (from PopPol Lab 2); `arm9/data/poppol_brain.bin` is the built-in brain (a quick.ppm file)
- `arm9/source/tips.c`, `tips.h`: PopPol's tips file and usage counters (the bubble is drawn in main.c)
- `arm9/source/net.c`, `net.h`: Wi-Fi, plain HTTP fetching in a background thread, and SNTP time
- `arm9/source/web.c`, `web.h`: turns HTML or text into wrapped lines with links
- `arm9/source/sound.c`, `sound.h`: the generated interface sounds
- `arm9/source/icons.h`: the 11x11 icons as one `u16` per row (bit 10 is the leftmost pixel)
- `arm7/source/main.c`: the ARM7 core, based on the BlocksDS `rom_combined` template (Zlib license, copyright header kept). It links DSWiFi for the Web app and handles the clock and launcher messages.
- `arm9/source/launch.c`, `launch.h`: the launcher. Stages an .nds into RAM and hands both CPUs over to it. While it runs, the white of both screens turns red, yellow, green, cyan, blue, then magenta; the colour it stops on is the step that failed.
- `loader/` and `common/launch_params.h`: the tiny ARM7 loader that copies the staged program into place (built by `Makefile.loader` and embedded into the ARM9 binary)
- `Makefile`, `Makefile.arm9`, `Makefile.arm7`: the combined build, also adapted from the BlocksDS template (CC0)

## Roadmap

- PopPol: help inside Notebook, push-to-talk with the mic, and a general PopPol that isn't personalised, for other people
- Add-on apps loaded from the SD card
- Cheats in Arcade (a picker for usrcheat.dat codes)
- MP3 in Listen; Gemini and real https (needs TLS)
- Moving the text cursor in Notebook, word wrap
- Shaded icons

## License

MIT. See `LICENSE`.
