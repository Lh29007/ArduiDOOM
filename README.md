# ArduiDOOM (doom-avr)

*doom-avr is an artfical project*
Copyright (C) 2026 Talha Berk Arslan, licensed under the **GNU Affero General Public License v3.0 or later**. See [LICENSE](LICENSE) for the full text and the [Licensing](#licensing) section below for how that applies to the parts of this repo that aren't originally ours.

![doom-avr in-game, real E1M1 geometry and status bar](docs/screenshots/game.png)

DOOM, ported to an Arduino Uno (ATmega328P, 2KB SRAM, 32KB flash), using a dynamic binary-loading architecture: the game is split into independently-compiled AVR chunks (menu, a real playable level, stubs for the rest), and the Arduino requests, receives, flashes, and runs each one on demand over serial.

This is a real, working, thoroughly-tested project, not a proof-of-concept sketch. See [Status](#status) for exactly what runs on real hardware today and what's still a documented simplification.

## Install dependencies

**Setup scripts** run every step below automatically: install the AVR toolchain, create a project-local Python virtual environment (`.venv`), install the Python packages there, and download the WAD if it is not already present. This avoids Debian 12/13's PEP 668 `externally-managed-environment` error. The launchers automatically use `.venv`, so you do not need to activate it manually. Pick your OS and paste the whole block into a terminal from scratch (clone included):

Windows (PowerShell):

```
git clone https://github.com/Lh29007/ArduiDOOM.git
cd ArduiDOOM
powershell -ExecutionPolicy Bypass -File scripts\setup_windows.ps1
.\launch.bat
```

Linux (Debian/Ubuntu, apt-based):

```
git clone https://github.com/Lh29007/ArduiDOOM.git
cd ArduiDOOM
chmod +x scripts/setup_linux.sh launch.sh
./scripts/setup_linux.sh
./launch.sh
```

macOS (Homebrew):

```
git clone https://github.com/Lh29007/ArduiDOOM.git
cd ArduiDOOM
chmod +x scripts/setup_macos.sh launch.sh launch_macos.sh
./scripts/setup_macos.sh
./launch_macos.sh
```

This snapshot was built and verified on **Linux** with a **Miuzei Arduino Uno-compatible board** (ATmega328P, 16 MHz, existing Optiboot bootloader). The setup scripts are convenience helpers for Linux, macOS and Windows; the Windows script was documented as hardware-tested in the original project, while the macOS/Windows scripts were not run end-to-end in this snapshot's verification.

If a script fails, or you'd rather install things by hand, here's what each step does:

**1. The AVR toolchain** (`avr-gcc` + `avrdude`, compiles firmware and flashes the board):

| OS | Command |
|---|---|
| Windows | `winget install ZakKemble.avr-gcc` (bundles both) |
| Debian/Ubuntu | `sudo apt install gcc-avr avr-libc avrdude` |
| macOS (Homebrew) | `brew install avr-gcc avrdude` |

Make sure both `avr-gcc` and `avrdude` end up on `PATH` afterward (`avr-gcc --version` / `avrdude -v` should both run from a fresh terminal). `doomavr.py`/`build.sh` also auto-detect the Windows winget install location as a fallback even if it isn't on `PATH` yet.

**2. Python packages:**

```bash
# Linux / macOS
python3 -m venv .venv
.venv/bin/python -m pip install -r requirements.txt

# Windows PowerShell
py -3 -m venv .venv
.venv\Scripts\python.exe -m pip install -r requirements.txt
```

**3. The DOOM IWAD** (not bundled; the setup scripts fetch the shareware IWAD from the Internet Archive only when `wad/doom1.wad` is absent):

```bash
mkdir -p wad
curl --fail --location -o wad/doom1.wad https://archive.org/download/doom-1_202612/DOOM1.WAD
```

You can also place your own legally obtained IWAD at `wad/doom1.wad`. The setup scripts never overwrite an existing file. Before saving a newly downloaded file, they check that it has an `IWAD` header and a plausible in-file lump directory. This is a structural sanity check, not a cryptographic checksum or proof of provenance. See [wad/README.md](wad/README.md) for details.

**4. Driver check (Windows + CH340-based clones):** if Device Manager shows the board's driver as failed/missing, install the WCH CH340 driver. Windows doesn't always fetch it automatically. Most genuine Arduino Unos (ATmega16U2-based) don't need this.

## Quickstart

Once setup is complete, start the game with the OS launcher:

- Linux: `./launch.sh`
- macOS: `./launch_macos.sh`
- Windows: `launch.bat`

The launcher lists detected serial ports and asks for the Arduino port. You can also pass it directly, for example `./launch.sh /dev/ttyACM0` or `launch.bat COM10`.

For manual use, the project-local Python can run the CLI directly:

```
.venv/bin/python doomavr.py ports       # Linux/macOS
.venv/bin/python doomavr.py build
.venv/bin/python doomavr.py run PORT
```

`run` always reflashes MENU.BIN before it starts, so the client and the board's actual
state can't drift out of sync (e.g. from a chunk left over by a previous session) -- no
separate reset step needed. `python doomavr.py menu COM10` still exists on its own if
you want to force the board back to the menu without launching the GUI.

In the menu: arrow keys to navigate, Enter to select, mouse click also works.
In-game (New Game): Arrow Up/Down = move forward/backward, Arrow Left/Right =
turn, Space = fire, Enter = use/interact. Gameplay runs on the Arduino on a
fixed 35 Hz clock; the host streams compact 4-byte input snapshots and only
draws the STATE/FRAME/SPRITES data computed by the chip.

Example port names: `/dev/ttyACM0` (Linux, as used by the tested Miuzei Uno),
`/dev/ttyUSB0` or `COM10` (CH340-based clones), or `COM3`/`/dev/cu.usbmodem*`
depending on your OS.

## Demo video

[![Watch the demo video](docs/screenshots/game.png)](docs/videos/showdown.mp4)

Click the image to watch (opens GitHub's own video player). Real board, real serial connection, no mockups.

## Screenshots

| Main menu | In-game (E1M1) | Status bar |
|---|---|---|
| ![menu](docs/screenshots/menu.png) | ![game](docs/screenshots/game.png) | ![statusbar](docs/screenshots/statusbar_closeup.png) |

| Options | Read This! | Arduino serial output |
|---|---|---|
| ![options](docs/screenshots/options.png) | ![help](docs/screenshots/help.png) | ![serial](docs/screenshots/serial_output.png) |

All of the above are the real client, driven by a real board, over a real serial connection, not mockups. See [ARCHITECTURE.md](ARCHITECTURE.md) for how it works.

## Documentation

- **[ARCHITECTURE.md](ARCHITECTURE.md)** — dynamic chunk loading, on-chip
  renderer, Step B1 fixed-point 35 Hz simulation, UART/input protocol,
  EEPROM layout and repository layout.
- **[docs/USED_COMPONENTS.md](docs/USED_COMPONENTS.md)** — every hardware
  component, toolchain, Python package, game-data file and reference
  project used, with exact versions and licensing notes.
- **[docs/TESTING.md](docs/TESTING.md)** — build instructions, Flash/SRAM
  and stack measurements, the 13 host-side Step B1 test groups, the E1M1
  render regression test, and the physical Miuzei Uno checks including the
  U2X0 UART fix.
- **[wad/README.md](wad/README.md)** — where to legally obtain the DOOM
  shareware IWAD.

## Architecture

Full writeup, diagrams, wire protocol, and EEPROM layout: **[ARCHITECTURE.md](ARCHITECTURE.md)**. Short version:

- The Arduino itself computes the raycast (which wall each screen column hits, at what distance) and streams it as text; the host only samples real WAD textures/sprites and draws the pixels the firmware already decided.
- A chunk that needs to swap out sends `REQ:<name>` and halts; the host reflashes the whole chip via `avrdude`/the board's existing Optiboot bootloader (no custom AVR self-programming code) and reopens the connection.
- EEPROM (the only thing that survives a reflash) doubles as the cross-chunk save/settings channel.

## Status

Real E1M1 geometry (302 solid walls from the actual linedefs), real WAD
textures and sprites, real enemies (29) and items (75),
a hitscan weapon, simple chase AI, player health, death/respawn, a
faithful classic DOOM status bar (STBAR + STTNUM digits + STFST face), and
a real EEPROM-backed Options/Save/Load system and Read This! help screens,
all built from data pulled directly out of `doom1.wad`, not invented.

**Step B1 (current):** gameplay now runs entirely on the ATmega328P on an
independent 35 Hz fixed-point simulation clock (Timer1 1 ms timebase,
bounded catch-up), with fixed Q4.4/Q8.8 coordinates, trig LUT, collisions
and wall sliding, and a compact 4-byte CRC-protected input snapshot
protocol (50 Hz from the host, 200 ms all-input timeout, edge-triggered
fire/use). Rendering stays the existing 16-column on-chip path, decoupled
from simulation; projection/height/sorting/occlusion remain on the host.
Step B1 has been verified with host-side C/Python tests, full AVR
compilation, and physical Arduino Uno checks of the serial link (menu
navigation/Enter launching LEVEL1, and packed-input movement/turn/use/fire
updating state on the board).

**Documented simplifications**, not bugs:
- Single-height level (two-sided linedefs become open passages; no
  sector/floor/ceiling-height model).
- No shooting-based combat depth: one hitscan hit or one melee touch = one
  kill, unlimited ammo, no weapon switching.
- Enemy "sight" is straight-line distance, not real line-of-sight through
  walls; enemies don't collide with walls while chasing.
- No floor/ceiling texturing (flat shaded colors).
- Frame *transmission* latency is roughly 0.8s per 16-column render on the
  chip, so displayed updates are still slow; Step B1 decouples gameplay from
  rendering (fixed 35 Hz simulation with bounded catch-up and continuous
  held-input streaming), so controls no longer wait for a frame to finish.
  (Tuning history, all measured on older hardware revisions: naive version
  ~4.1s/frame, candidate-list prefiltering + column count tuning, down to
  0.83s/frame for the preserved 16-column path.)

## Requirements

- Arduino Uno or Uno-compatible board with ATmega328P at 16 MHz, 32 KB
  Flash, 2 KB SRAM, 1 KB EEPROM and an existing Optiboot bootloader. This
  snapshot was physically verified on a **Miuzei Uno** board (Linux host,
  `/dev/ttyACM0`); CH340-based clones should work as well.
- Python 3.12+ with `pyserial` and `pygame` (`requirements.txt`).
- AVR toolchain: `avr-gcc`, `avr-libc`, AVR binutils and `avrdude` (versions
  used: GCC 14.2.0, avr-libc 2.2.1, avrdude 7.1).
- The DOOM shareware IWAD `wad/doom1.wad` supplied by the user (not
  redistributed).
- Full version/tool/reference list: [docs/USED_COMPONENTS.md](docs/USED_COMPONENTS.md).
- Build/test instructions and measured memory usage: [docs/TESTING.md](docs/TESTING.md).

## Licensing

This is a **from-scratch reimplementation**. The AVR firmware, the host
client, the WAD/map-data tooling, and this CLI are original code written for
this project, and that original code is licensed **AGPL-3.0-or-later** (see
[LICENSE](LICENSE)). Every source file carries an SPDX header saying so.

Two things in this repo are explicitly **not** covered by that license,
because they aren't ours:

- **`chocolate-doom/`**, if you've cloned it alongside this repo, is
  [chocolate-doom](https://github.com/chocolate-doom/chocolate-doom), used
  here purely as a **read-only behavioral/layout reference** (menu item
  order, status bar pixel coordinates, etc.), never compiled, linked, or
  distributed as part of this project. It remains under its own GPL-2.0
  license from its own authors.
- **`wad/doom1.wad`** (or whatever IWAD you point this at) is id Software's
  copyrighted game data. It is **not included or redistributed** by this
  repository. The shareware `doom1.wad` is freely distributable by id
  Software's own terms; a commercial IWAD is not, and you're responsible
  for only supplying one you're legally entitled to use.

## Credits

- [id Software](https://www.idsoftware.com/): DOOM
- [Chocolate Doom](https://www.chocolate-doom.org/): reference for menu
  layout and status bar coordinates
