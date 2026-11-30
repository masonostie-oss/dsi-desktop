# dsi-desktop

A classic Mac OS-style desktop for the Nintendo DSi, written as a DSi homebrew app with [BlocksDS](https://blocksds.github.io/docs/). It is a shell, not a true operating system: it draws the desktop and (eventually) hands off to other software to launch games and homebrew.

The icons are 11x11 pixels, redrawn from the classic 32x32 Mac look so they fit the DSi's 256x192 screens. Everything is 1-bit black and white.

**Status:** early prototype. It builds and runs, but a lot is still missing (see the roadmap).

## What works

- Top screen: menu bar, dotted desktop pattern, six labelled icons, arrow cursor
- Draggable windows with a striped title bar and close box
- Bottom screen: on-screen keyboard and an absolute-position trackpad, with a KEYS/PAD tab to switch
- Notes window you can type into
- SD card browser: lists folders and files and lets you navigate into folders

## Controls

| Input | Action |
| --- | --- |
| Stylus (Pad mode) | Move the cursor to the touched position |
| Stylus (Keys mode) | Tap keys on the keyboard |
| L | Click. Press twice quickly to open an icon or folder |
| Hold L on a title bar | Drag the window |
| D-pad | Nudge the cursor |
| SELECT | Switch between Keys and Pad |
| A / B | Scroll the file list down / up |

## Building

1. Install the [Wonderful Toolchain](https://wonderful.asie.pl/) and BlocksDS (see the [BlocksDS setup docs](https://blocksds.github.io/docs/)).
2. Open a Wonderful Toolchain shell and run:

   ```sh
   make
   ```

3. Run the resulting `.nds` file in melonDS (will need to be properly set up for dsi for certain features), or copy it to your DSi's SD card and launch it from TWiLight Menu++.

## Project layout

- `source/main.c`: the desktop, input and file browser
- `source/icons.h`: the 11x11 icons as one `u16` per row (bit 10 is the leftmost pixel)

## Roadmap

- Save and open text files in Notes
- Working menu bar and trash
- Launch `.nds` files from the browser
- Paint, calculator and control panels
- Multiple windows, lowercase text, shaded icons

## License

MIT. See `LICENSE`.
