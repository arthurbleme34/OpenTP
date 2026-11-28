# OpenTP

**A full, hand-written reimplementation of the Theme Park engine — not an emulator or a recompilation of the
original executable.**

An open-source reimplementation of the **Theme Park** engine (Bullfrog, 1994), written in C99 + SDL2 from
reverse engineering of the original `MAIN.EXE`. It runs natively on Apple Silicon Macs (arm64), Linux and
Windows (64-bit).

**No game data is included.** At startup the engine reads **your** copy of the game (for example the GOG
version: the `GAME/DATA` folder and `GAME/MAIN.EXE`). Graphics, sounds, texts and rule tables (costs,
ride stats, animations, sequences…) are all loaded from your files.

![Main menu](docs/screenshots/menu.png)

| OpenTP interface ("Original style" theme) | Legacy interface (as in 1994) |
|---|---|
| ![OpenTP interface](docs/screenshots/opentp.png) | ![Legacy interface](docs/screenshots/legacy.png) |

*Screenshots show the original game's graphics, loaded from the player's own copy; they belong to Electronic Arts.*

## Build and run (Mac)

    ./build-mac.sh

Or by hand:

    brew install sdl2 sdl2_ttf cmake
    cmake -S . -B build && cmake --build build -j
    ./build/opentp ../GAME/DATA

If CMake complains about an old cache (moved folder), delete `build/` and try again.

## First launch

Like CorsixTH, OpenTP first looks for the game files (next to the program, then in the usual GOG install
locations on Windows). If it can't find them, a screen asks for the game folder: the one that contains
`MAIN.EXE` and `DATA` (the GOG install folder works, as do `GAME` or `DATA`). You can also drop the folder
onto that screen. The choice is saved in `reglages.cfg` (key `donnees=`); to change it later:
**Options > Game > Change the game folder at next launch**. A path given on the command line
(`opentp /path/to/game`) always wins. The first launch uses the OpenTP interface, in the system
language.

## Build and run (Windows)

You need your own copy of Theme Park (for example the GOG version). Nothing from the game is included.

1. **Install MSYS2** (once). It provides the compiler and libraries. Either download the installer from
   [msys2.org](https://www.msys2.org) and keep the default folder `C:\msys64`, or run in a terminal:

       winget install MSYS2.MSYS2

2. **Get the source code**: on this page, *Code > Download ZIP* and unzip it, or with Git:

       git clone https://github.com/arthurbleme34/OpenTP.git

3. **Build**: in the OpenTP folder, double-click **`build-windows.bat`** (or run it from a terminal).
   The first run installs GCC, CMake, Ninja, SDL2 and SDL2_ttf through MSYS2 (a few minutes); later runs
   only rebuild.

4. **Play**: launch `dist\OpenTP-win64\OpenTP.exe`. On first launch, show it your Theme Park folder (the one
   containing `MAIN.EXE` and `DATA`), or drag the folder onto the window.

Saves and settings: `%APPDATA%\OpenTP\OpenTP\`. The whole `dist\OpenTP-win64` folder (exe + DLLs) can be
copied elsewhere or zipped and shared.

If MSYS2 is not in `C:\msys64`, type `set MSYS2_ROOT=D:\path\to\msys64` in the terminal before running
`build-windows.bat`. Already in an *MSYS2 UCRT64* terminal? `sh tools/build-msys2.sh` does the same.

### Cross-compiling for Windows from a Mac or Linux

    ./build-windows.sh

uses mingw-w64 (installed via Homebrew if needed) and the official SDL2 / SDL2_ttf mingw builds
(downloaded into `build-win/deps`). Output: `dist/OpenTP-win64.zip` (a single `OpenTP.exe`, no game data).

## Two interfaces

- **OpenTP** (default): a modern interface built on top of the same simulation — see below.
- **Legacy (1994)**: the original screens, icon bar and controls, exactly as they were (640 × 480).

Pick one under **New game** (two cards), in **Options**, or at any time with **F9**. The simulation is the
same in both: behaviour follows the original code; original bugs that were fixed are listed in
`re/NOTES.md`.

## What's new in the OpenTP interface

### Four themes

Same windows, same logic, four looks — switch at any time in **Options > Display**.

| **Original style** (default) | **Pixel** |
|:---:|:---:|
| ![Original style theme](docs/screenshots/theme-original.png) | ![Pixel theme](docs/screenshots/theme-pixel.png) |
| Built from the 1994 screens' own textures: sand panels, blue grain, rounded buttons, the period smiley. | Flat, crisp and colourful, with a red menu bar. |
| **Windows 3.1** | **Platinum** |
| ![Windows 3.1 theme](docs/screenshots/theme-win31.png) | ![Platinum theme](docs/screenshots/theme-platinum.png) |
| Grey bevels and navy title bars, straight out of 1992. | Mac OS 8 / 9 grey, pinstripes and all. |

### Windows instead of full-screen pages

Everything opens in movable windows over the living park: several can stay open, be stacked or rolled up,
and the game keeps running behind them.

| Ride window | Several windows at once |
|:---:|:---:|
| ![Ride window](docs/screenshots/win-ride.png) | ![Several windows](docs/screenshots/win-multi.png) |
| Price, length, seats, speed and wear at a glance; sign and demolish buttons; details on demand. | Finances, research, park… open side by side, rolled up when you need the space. |
| **Lists** | **Park map** |
| ![Lists window](docs/screenshots/win-lists.png) | ![Map window](docs/screenshots/win-map.png) |
| Every ride, shop and staff member in sortable tables, with a button to jump to each one. | The whole park in a window; click to centre the view. |
| **Stock orders** | **Visitor sheet** |
| ![Stock orders window](docs/screenshots/win-orders.png) | ![Visitor sheet](docs/screenshots/win-visitor.png) |
| Sliders for every warehouse order instead of plus/minus clicking. | Click any visitor to see their thoughts, money, happiness, hunger and thirst. |

Also: mouse-wheel zoom, sliders for prices, wages and research budgets, a ride preview before placing it,
tooltips on build cards, dangerous-ride alerts.

### Optional enhancements

All off by default, in **Options > Enhancements**, and never active in Legacy mode.

| *Views* menu | Queue wait times |
|:---:|:---:|
| ![Views menu](docs/screenshots/view-menu.png) | ![Queue view](docs/screenshots/view-queues.png) |
| Happiness, hunger, thirst, crowding, litter, queues and ride wear painted on the park. | A clock above each ride shows how long its queue really is. |
| **Happiness view** | **Monthly history** |
| ![Happiness view](docs/screenshots/view-happiness.png) | ![History graphs](docs/screenshots/win-history.png) |
| Spot unhappy corners of the park in one look. | Income, expenses, visitors… month by month, with curves you can overlay. |

Plus: ×8 speed, autosave, a detailed visitor sheet, stereo positional sound, **Rebuild as new** (pay a
ride's current price to reset its wear and age without demolishing it), and **Modern click** (right
click cancels and drags the view; an eraser tool replaces right-click demolition).

![Options window](docs/screenshots/win-options.png)

## Controls (OpenTP interface)

| Input | Action |
|---|---|
| card in the Build bar | pick what to build (hover: stats) |
| left click (hold for paths) | build |
| right click | demolish (as in 1994) — or cancel / drag the view ("Modern click" enhancement) |
| click a building, visitor or staff member | info sheet (settings, demolish, sign…) |
| top menus | Park, Finances, Research, Thoughts, Stock market, Stock, Lists, Map |
| ⏸ ▶ ▶▶ ▶▶▶ pill, Space | pause and speed |
| Tab, or the arrow on its title bar | fold / unfold the Build bar |
| F | fireworks |
| mouse wheel | zoom; on a slider: fine adjustment |
| arrow keys | scroll the park |
| Esc | menu (save, load, options, quit) |
| F9 | switch OpenTP ⇄ Legacy interface |

Saves and settings: `~/Library/Application Support/OpenTP/OpenTP/` (Mac). The project used to be called
OpenThemePark, then OpenPark: on first launch, settings and saves from the old folder
(`…/OpenPark/OpenPark/` or `…/OpenThemePark/OpenThemePark/`) are copied over.

## Testing

    tools/regress.sh [../GAME/DATA] [ticks]

builds `otp_regress`, runs the demo park without a window (60,000 ticks by default) and compares a log
(visitors, happiness, money, riders, customers, wear, ejected visitors, a fingerprint of every object)
with `tools/regress_ref.txt`. A difference isn't necessarily a bug (it may be an intended simulation fix):
read `out/regress.diff`, then run `tools/regress.sh --update` if it is intended.
`otp_headless` (CMake) plays a scripted scenario and writes full screenshots as PPM files.

## Layout

    src/assets.[ch]   original formats: palettes, TAB/DAT sprites, animations, RGBA thumbnails
    src/exe.[ch]      MAIN.EXE loader (LE format)
    src/rules.c       rule tables read from MAIN.EXE
    src/lang.[ch]     LANGn-0.DAT texts (CP850 -> UTF-8)
    src/ui.[ch]       immediate-mode UI (draw commands), themes, sliders
    src/sim.h         simulation: world objects, park record
    src/world.c       clock, accounts, pathfinding, bus
    src/peep.c ride.c build.c staff.c economy.c   visitors, rides/shops, placing, staff, economy
    src/negot.c rivals.c   negotiations, rivals and stock market
    src/worldmap.c cutscene.c music.c   world map, cutscenes, music and sound effects
    src/game.[ch]     OpenTP interface, rendering, tools, saving
    src/legacy_fb.inc Legacy interface (original screens)
    src/main_sdl.c    window, input, SDL2 rendering + TTF fonts
    src/setup.[ch]    first launch: finding the game files, folder picker screen
    src/headless.c    windowless scenario with screenshots
    src/regress.c     non-regression log (tools/regress.sh)
    tools/extract.py  exports sprites and screens as PNG (Python + Pillow)
    tools/anims.py    sheet of every animation
    re/NOTES.md       reverse-engineering notes, in French (MAIN.EXE addresses, rules, fixes)

## File formats

**Executable**: `MAIN.EXE` = Watcom C/C++32 + DOS/4GW extender (LE format).
For Ghidra: Watcom calling convention (arguments in EAX, EDX, EBX, ECX).

**Data**: no RNC compression in this version, everything can be read directly.

- **Palettes** (`*PAL*.DAT`, `MPALETTE.DAT`): 768 bytes, 256 × 6-bit RGB (VGA).
- **Sprites**: a `.TAB` + `.DAT` pair.
  - `.TAB`: 6-byte entries = `u32 offset`, `u8 width`, `u8 height`. Entry 0 is empty.
  - `.DAT`: per-line RLE. `0x00` = end of line; `0x80..0xFF` = skip `256-n` transparent pixels;
    `0x01..0x7F` = `n` literal pixels follow.
- **Animations** (`MSTA-0.ANI`, `MFRA-0.ANI`, `MELE-0.ANI`): 694 animations, 5705 frames, 7412 elements.
  - `MSTA`: one `u16` per animation = its first frame.
  - `MFRA`: 8 bytes = `u16` first element, `u8` width, `u8` height, `u16` flags, `u16` next frame (loop).
  - `MELE`: 10 bytes = `u16` offset into `MSPR-0.TAB` (index × 6), `i16` x, `i16` y,
    `u16` flags (bit 0 = mirrored), `u16` next element (0 = end).
  - Visitor walks: runs of 4 consecutive animations (back, right, front, left),
    e.g. 0, 186, 219, 237, 273, 421. Large rides: 383, 385, 386, 392…
- **Full-screen images** (`MMENU-0.DAT`, `MGLOBE-0.DAT`…): 64,000 raw bytes, 320×200, each with its own
  palette (`MGLOBE` ↔ `MGLPAL`, `MNEG` ↔ `MNGPAL`, `MRES` ↔ `MRSPAL`…).
- **Texts** (`LANG0-0.DAT` … `LANG4-0.DAT`, one per language): a `u16` header, then zero-terminated
  strings ("BUY TRACK", "MERRY-GO-ROUND"…).
- **Sounds** (`SNDS*-*.TAB/DAT`): a table of file names (`BUTTON.RAW`…) with offsets and sizes; the data
  is 8-bit unsigned PCM.
- **Music** (`MUSIC*-*.TAB/DAT`): the same kind of table, holding `.HMP` files (HMI MIDI).

**Map geometry**: it isn't diamond isometric. A ground tile is a parallelogram 24 px wide and 16 px high,
shifted 8 px to the right per row:

    screen_x = 24*tx + 8*ty      screen_y = 16*ty

Taller objects (trees, walls, buildings) are aligned to the bottom of their tile.

**Useful MBLK indices**: 3, 5 = flat grass; 7 = stump; 23 = conifer; 24..31 = hedges; 64..69 = low walls;
87..95 and 217..223 = paths; 185..199 = water and banks; 160..172 = embankments; 200..205 = buildings.

## Roadmap

1. ~~Graphics formats, map, animations~~ ✔
2. ~~Simulation: visitors, rides, shops, staff, economy, research, rivals, negotiations, stock market,
   awards~~ ✔ (transcribed from MAIN.EXE; details in `re/NOTES.md`)
3. ~~Exact Legacy interface, OpenTP interface~~ ✔
4. ~~Points marked `PROVISOIRE`~~ ✔ (reviewed or decided; the remake's own choices are commented in the code)
5. Numeric validation against the original game under DOSBox (same save, N days, same counters)

## License

The engine is free software under the **GPL-3.0** (see `LICENSE`). The game data remains the property of
Electronic Arts: only the engine is distributed.
