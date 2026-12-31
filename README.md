<h1 align="center">DSi Desktop</h1>

<p align="center">
  <b>A little Mac-style computer desktop for the Nintendo DSi</b><br>
  Files, notes, music, games, a camera, Wi-Fi and a robot helper, all on a 2008 handheld.
</p>

<p align="center">
  <img alt="Platform: Nintendo DSi" src="https://img.shields.io/badge/platform-Nintendo%20DSi-0aa">
  <img alt="Built with BlocksDS" src="https://img.shields.io/badge/built%20with-BlocksDS-555">
  <img alt="Language: C" src="https://img.shields.io/badge/language-C-555">
  <img alt="License: MIT" src="https://img.shields.io/badge/license-MIT-green">
</p>

<p align="center">
  <img src="docs/screenshots/desktop.png" width="256" alt="The desktop with Notebook open and shortcuts to games and files">
  <img src="docs/screenshots/arcade-tiles.png" width="256" alt="Arcade's tiles view with each game's own icon">
  <img src="docs/screenshots/poppol.png" width="256" alt="PopPol answering a question">
</p>

DSi Desktop is homebrew that turns a DSi into a tiny classic-Mac-style computer: a menu bar, windows you drag with the stylus, a file browser with a real Trash, and a set of apps that cover what the stock DSi Menu and TWiLight Menu++ do, so the desktop can be the only thing your DSi starts. It's written in C with [BlocksDS](https://blocksds.github.io/docs/) and runs entirely on the console.

## Highlights

- **Desktop and windows**: up to six windows, icons you can move, shortcuts to files and games, a menu bar with File, Edit, View and Special menus, a clock and battery gauge, five themes, three pointers and your own wallpaper.
- **Nothing gets lost**: it asks before unsaved work goes, finishes open files before leaving, and backs up a note you haven't saved, so it can offer it back after a crash or a power cut.
- **Activity**: see what is running (copies, music, File Transfer, Wi-Fi), stop any of it, check the card's free space and read the latest messages again.
- **Drives**: browse the SD card, cut, copy, paste, rename, sort, undo, and a Trash you can put things back from.
- **Notebook**: a text editor with a cursor, selection, undo, find and a clipboard. Notes are plain .txt files.
- **Arcade**: play your DS, DSi, DSiWare and GBA games (through nds-bootstrap and GBARunner), as a list or as big tiles with each game's own icon. Per-game CPU, DSi-mode and language options.
- **Listen**: a background music player for WAV files. Keeps playing with the lid shut.
- **Camera**: take photos with either camera, a selfie timer and an album. Any photo can be your wallpaper.
- **Utilities**: Calculator, Paint (colours, fill, undo), Voice Memos, and File Transfer (send files between the DSi and any web browser over Wi-Fi).
- **Time**: clock, four alarms, a timer and a stopwatch. The clock can set itself from the internet. Alarms ring while the desktop is running; they can't wake a DSi that is asleep, switched off or in a game.
- **Web**: a simple text browser with a list of sites that work well on a DSi, plus bookmarks.
- **Settings**: display, look, sound, clock, Wi-Fi (WPA2 networks too), PopPol and system tabs. Nothing is ever written to the DSi's internal memory.
- **PopPol**: a small robot helper. Hold SELECT and type a question; he opens apps, starts games by name, and explains how things work. A tiny neural network, running on the DSi itself, works out what you mean.

Every feature, app by app: [docs/FEATURES.md](docs/FEATURES.md).

## Screenshots

Both screens, drawn by the desktop's own code on a PC at 2x (the games and files are made up):

| Desktop | Arcade tiles | PopPol |
|:---:|:---:|:---:|
| ![Desktop](docs/screenshots/desktop.png) | ![Arcade tiles](docs/screenshots/arcade-tiles.png) | ![PopPol](docs/screenshots/poppol.png) |
| **Settings > Look** | **Voice Memos** | **File Transfer** |
| ![Settings](docs/screenshots/settings.png) | ![Voice Memos](docs/screenshots/voice-memos.png) | ![File Transfer](docs/screenshots/file-transfer.png) |
| **Paint** | **Time** | **Spaces** |
| ![Paint](docs/screenshots/paint.png) | ![Time](docs/screenshots/time.png) | ![Spaces](docs/screenshots/spaces.png) |
| **Activity** | **Six windows** | **The Ostie Works theme** |
| ![Activity](docs/screenshots/activity.png) | ![Six windows and the View menu](docs/screenshots/windows.png) | ![The Ostie Works theme](docs/screenshots/ostie-works.png) |

## Meet PopPol

PopPol is a yellow robot with a visor who lives in the menu bar. Hold **SELECT** (or tap his head) and type a question:

- "open notebook", "play tetris", "next song": he asks first, then does it.
- "how do I take a screenshot?", "my game won't start", "make the screen look different": he answers from his facts file.
- The first time you open him, he asks seven quick questions to get to know you (what to call you, your favourite game, and so on). Say **setup** to answer them again.

His answers always come from `sd:/_nds/poppol/facts.txt`, a plain text file you can edit in Notebook. When his matching rules aren't sure what you mean, a 1.4-million-weight ternary transformer (weights of -1, 0 and +1, integer maths only) reads the question on the DSi and picks the fact that answers it, in about a second. Together they pick the right answer about 96% of the time on questions they never saw in training. The kit to teach him new things is in [tools/poppol-kit](tools/poppol-kit).

## Installing

You need a DSi (or DSi XL) with homebrew access: [Unlaunch](https://dsi.cfw.guide/) or [TWiLight Menu++](https://github.com/DS-Homebrew/TWiLightMenu). To play retail games from Arcade, install TWiLight Menu++, which brings nds-bootstrap and GBARunner with it.

1. Download `dsi-desktop.nds` from the [latest release](../../releases/latest).
2. Copy it to your SD card, for example as `sd:/roms/dsi/dsi-desktop.nds`.
3. Start it from TWiLight Menu++, or set it as Unlaunch's **NO BUTTON** app so the DSi boots straight into the desktop.
4. Put games in `roms/nds`, `roms/dsi` or `roms/gba`, songs (.wav) in `Music`, and open Arcade or Listen.

Leaving the desktop is always one press away: **START** offers TWiLight Menu++, Unlaunch's menu, or shut down.

The desktop keeps its own files in `sd:/_nds/` (settings in `dsi-desktop.cfg`, PopPol in `poppol/`), new notes in `Documents`, drawings, photos and screenshots in `Pictures`, and voice memos in `Music/Memos`. Deleted files wait in `_trash` until you empty the Trash. If it ever crashes, a screen says so and A restarts the DSi.

## Controls

| Input | Action |
|---|---|
| Stylus | Tap keys on KEYS; on PAD, move the cursor to where you touch |
| L or A | Click; twice quickly to open |
| Hold L/A | Drag a window or an icon, or drag a file to the Trash or the desktop |
| D-pad | Move the cursor |
| Y / B | Scroll the front window (Y with nothing to scroll shows Spaces) |
| SELECT | Tap: switch KEYS / PAD. Hold: call PopPol |
| L + R | Screenshot of both screens to `Pictures` |
| START | Leave the desktop (asks first) |

## Building

1. Install [BlocksDS](https://blocksds.github.io/docs/) 2.1.0 or newer (the Wonderful Toolchain, or the `skylyrac/blocksds` Docker image).
2. Run `make` in the repository. This builds the ARM7 and ARM9 programs and the small launcher, and makes `dsi-desktop.nds`.
3. Test in [melonDS](https://melonds.kuribo64.net/) set up as a DSi, or on hardware.

With Docker: `docker run --rm -v $PWD:/work -w /work skylyrac/blocksds:slim-v2.1.0 make`

## Project layout

| Path | What it is |
|---|---|
| `arm9/source/main.c`, `desk.c` | Starting up, the main loop, and putting the desktop together |
| `arm9/source/ui.c`, `icons.c` | Drawing: boxes, the font, icons, theme colours |
| `arm9/source/deskicons.c` | Desktop icons and shortcuts: the grid, moving them, cleaning up |
| `arm9/source/windows.c`, `menus.c`, `dialogs.c`, `keyboard.c` | Windows, the menu bar, boxes that ask something, and the bottom screen |
| `arm9/source/notebook.c`, `drives.c`, `arcade.c`, `paint.c`, ... | One file for each app |
| `arm9/source/app.h`, `apps.c` | What an app is, and the list of them |
| `arm9/source/messages.c`, `about.c`, `crash.c` | Messages, the Activity page, and the crash screen |
| `arm9/source/desktop.h` | Brings in the headers the desktop's own files share |
| `arm9/source/poppol.c` | PopPol's facts file, matching rules and typo fixer |
| `arm9/source/ppm.arm.c`, `ppm_kern.arm.c` | PopPol's neural network engine (ARM code in ITCM) |
| `arm9/data/poppol_brain.bin` | PopPol's built-in brain |
| `arm9/source/tips.c` | PopPol's tips and usage counters |
| `arm9/source/music.c` | Listen's streaming WAV player |
| `arm9/source/net.c`, `web.c`, `xfer.c` | Wi-Fi, the web browser, and File Transfer's web server |
| `arm9/source/launch.c`, `loader/` | Starting other .nds programs |
| `arm7/source/main.c` | The ARM7: clock, lights, camera, microphone and Wi-Fi |
| `tools/pc-test/` | Runs the desktop on a PC, to test and take screenshots |
| `tools/poppol-kit/` | Python kit to train PopPol's brain (PyTorch) |
| `docs/` | The full feature list and screenshots |

### Adding an app

Every window belongs to an `App` (see `arm9/source/app.h`): a title, an icon, a size and the functions it needs, such as `draw`, `click` and `type`. Write one file with those and an `App` at the end, using `calculator.c` as a small example, and add it to the list in `apps.c`. It then shows up in the View menu, and PopPol and Spaces can open it.

## Credits

- Built with [BlocksDS](https://github.com/blocksds) 2.1.0 (libnds, DSWiFi, Maxmod). The ARM7 program and Makefiles start from BlocksDS templates (Zlib and CC0; headers kept).
- Arcade starts games with [nds-bootstrap](https://github.com/DS-Homebrew/nds-bootstrap) and [GBARunner2/3](https://github.com/Gericom/GBARunner2), which you install separately with TWiLight Menu++. They aren't included here.
- Web pages from https sites and searches go through [FrogFind](http://frogfind.com/).
- Made by Ostie Works. PopPol is an Ostie Works character. The OSTIE WORKS colours, the feather and PopPol pointers, the startup tunes and the done, error and Trash sounds come from the Ostie Works kit and are part of this repository under its licence. The kit's fonts and wallpapers aren't included.

DSi Desktop isn't affiliated with or endorsed by Nintendo.

## License

MIT. See [LICENSE](LICENSE). The libraries inside the .nds have their own notices in [docs/THIRD-PARTY.md](docs/THIRD-PARTY.md).
