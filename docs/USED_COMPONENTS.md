# Hardware, software and references used

This document records everything used to build, test and run this snapshot,
including exact versions where they were verified. Nothing here is required
just to read the source; the list is provided for reproducibility and credit.

## Hardware

| Component | Details |
|---|---|
| Target board | **Miuzei Arduino Uno-compatible board** (ATmega328P, 16 MHz, 32 KB Flash, 2 KB SRAM, 1 KB EEPROM) |
| Bootloader | Existing **Optiboot** bootloader on the board; not replaced or modified |
| Host link | USB cable, 115200 baud 8N1; board enumerated as `/dev/ttyACM0` on the Linux test machine |
| Host computer | Linux x86-64 development machine (Debian/Ubuntu-family userspace) |

The board was flashed through its existing Optiboot bootloader with
`avrdude -c arduino -p atmega328p -P /dev/ttyACM0 -b 115200` and
`-U flash:w:<chunk>.BIN:r`.

## AVR firmware toolchain

| Tool / library | Version observed during verification | Role |
|---|---|---|
| `avr-gcc` | GCC 14.2.0 (`gcc-avr` 1:14.2.0-2) | Compiles each firmware chunk for `atmega328p` |
| `avr-libc` | 1:2.2.1-1 | AVR headers, `util/delay.h`, `avr/eeprom.h`, `avr/pgmspace.h`, `avr/io.h` |
| AVR binutils | Bundled with `avr-gcc` | `avr-objcopy`, `avr-size`, `avr-objdump`, `avr-nm` for conversion and memory/stack analysis |
| `avrdude` | 7.1+dfsg-3+b2 | Flashes prebuilt raw `.BIN` chunks over Optiboot |
| Arduino core / IDE | **Not used** | Firmware is bare C against `avr-libc`; UART registers are driven directly |

## Host software

| Tool / library | Version observed during verification | Role |
|---|---|---|
| Python | 3.13.5 | Host CLI, client, WAD parser, map generator, tests |
| `pygame` | 2.6.1 (SDL 2.28.4) | Host window, keyboard/mouse events, image scaling, display |
| `pyserial` | 3.5 | Serial port I/O for the packed input stream and text output |
| Host `gcc` | GCC 14.2.0 | Compiles the native C host tests using the fake AVR header shim |
| POSIX shell / bash | System bash | `avr/build.sh` and setup scripts |
| Python standard library | Python 3.13 stdlib | `subprocess`, `pathlib`, `struct`, `math`, `os`, `sys`, etc. |

`requirements.txt` contains `pyserial>=3.5` and `pygame>=2.6`.

## Game data

| Data | Details |
|---|---|
| IWAD | **DOOM1.WAD shareware v1.9**, 4,196,020 bytes, SHA-256 `1d7d43be501e67d927e415e0b8f3e29c3bf33075e859721816f652a526cac771` |
| Availability | **Not bundled or redistributed** in this repository; the user supplies `wad/doom1.wad` (see main README Licensing and `wad/README.md`) |
| Usage | `tools/gen_map.py` extracts E1M1 geometry/thing data; `host/wad.py`/`host/client.py` read textures, patches, sprites and palette for host-side display |

## Reference material and third-party projects

- **id Software — DOOM**: original game, WAD format, E1M1 geometry and
  gameplay concepts. No id Software source files or commercial data are
  included in this repository.
- **Chocolate Doom** (<https://github.com/chocolate-doom/chocolate-doom>):
  consulted as a read-only behavioral/layout reference for main-menu item
  order and status-bar pixel coordinates. It is **not** vendored, linked or
  compiled by this project and remains under its own GPL-2.0 license.
- **DOOM 1.10 source release** present in the author's development
  workspace was consulted only as a behavioral reference; no files from it
  are copied into this repository or modified by it.
- **DOOM shareware mirror** used to document the IWAD download URL:
  `https://distro.ibiblio.org/pub/linux/distributions/slitaz/sources/packages/d/doom1.wad`.

## Development and testing tools

- OpenCode + DeepSeek V4.1 Flash were used as an AI coding assistant during
  the Step B1 implementation and verification under human direction.
- Native C tests were compiled with host `gcc -std=c11 -O2 -Wall -Wextra
  -Werror` against `host/tests/step_b1/fake_include` and the shared AVR
  headers.
- Python/client tests were run with the project virtual environment
  (`pygame` + `pyserial`).
- Physical board smoke checks used a Python/pyserial script speaking the
  4-byte packed input protocol directly to `/dev/ttyACM0`, plus `avrdude`
  for flashing.

## Not included in the repository

- `wad/doom1.wad` / any commercial IWAD (copyrighted game data).
- `avr/build/` object/ELF files and `host/chunks/*.BIN` compiled chunks
  (regenerate with `python doomavr.py build`).
- Local backups, Python virtual environments and `__pycache__` directories.
- Any local copy of Chocolate Doom or DOOM source trees.
