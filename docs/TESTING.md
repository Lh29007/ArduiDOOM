# Build, tests and verification

All commands below are run from the repository root. The source tree is
designed to build and test without any board attached; the last section
describes the physical-board checks performed on a Miuzei Uno.

## 1. Build all AVR chunks

```bash
python doomavr.py build
```

This invokes `avr/build.sh` and writes the six raw firmware binaries into
`host/chunks/`:

| Chunk | Source |
|---|---|
| `MENU.BIN` | `avr/src/menu.c` |
| `LEVEL1.BIN` | `avr/src/level1.c` |
| `OPTIONS.BIN` | `avr/src/stub_options.c` |
| `LOADG.BIN` | `avr/src/stub_loadg.c` |
| `SAVEG.BIN` | `avr/src/stub_saveg.c` |
| `HELP.BIN` | `avr/src/stub_readthis.c` |

Latest measurements from the verified Step B1 build (AVR GCC 14.2.0, `-Os`):

| Chunk | `.text` | `.data` | `.bss` | Raw `.BIN` |
|---|---:|---:|---:|---:|
| `LEVEL1.BIN` | 16,654 | 0 | 695 | 16,654 B |
| `MENU.BIN` | 910 | 0 | 131 | 910 B |
| `OPTIONS.BIN` | 2,498 | 66 | 133 | 2,564 B |
| `LOADG.BIN` | 706 | 0 | 130 | 706 B |
| `SAVEG.BIN` | 692 | 0 | 130 | 692 B |
| `HELP.BIN` | 488 | 0 | 130 | 488 B |

For `LEVEL1`: 695 bytes of static SRAM leaves 1,353 bytes of the 2,048-byte
ATmega328P SRAM before the stack. `trig_lut.h` (360 × 16-bit sine entries)
and map geometry live in `PROGMEM`/Flash. No heap allocation is used.

Stack-usage analysis for `LEVEL1` (`avr-gcc -fstack-usage -Os`):

| Function | Frame (bytes) |
|---|---:|
| `main` | 113 |
| `fixed_collides` | 64 |
| `uart_put_u32` | 23 |
| `check_bumps_and_pickups` | 22 |
| `check_goal` | 12 |
| UART RX ISR (`__vector_18`) | 10 |
| `fixed_sin_q15` | 8 |
| Timer1 ISR (`__vector_11`) | 7 |
| `uart_put_i32` | 6 |
| `uart_puts_P` | 5 |
| `send_state` | 4 |
| small helpers | 2 each |

The largest gameplay call chain remains well under half of the available
SRAM budget even when conservatively including libgcc helpers and ISR
frames; there is no recursion.

## 2. Host-side C tests (Step B1, groups T1–T10)

```bash
gcc -std=c11 -O2 -Wall -Wextra -Werror \
    -Ihost/tests/step_b1/fake_include -Iavr/src \
    host/tests/step_b1/test_step_b1.c -o /tmp/test_step_b1
/tmp/test_step_b1
```

Covers:

- T1: fixed start pose `(1056, -3616, 90°)` and cardinal trig values.
- T2: fixed-point 35 Hz movement speeds and option ordering.
- T3: fixed-point 35 Hz left/right rotation and angle wrap.
- T4: rational 35 Hz clock, irregular FPS/cadence independence, bounded catch-up, no backlog.
- T5: fixed-point collision and wall sliding.
- T6: fixed-point hitscan wall distance and 5° cone.
- T7: 4-byte packed frame encode/decode and CRC-8 vectors.
- T8: resynchronization on corrupt/truncated/noisy streams.
- T9: packet-loss tolerance, full-state snapshots, toggle edge once.
- T10: held fire/use edge behavior, 200 ms timeout, tap recovery across packet loss.

## 3. Host-side Python tests (Step B1, groups T11–T13)

```bash
python host/tests/step_b1/test_client_b1.py
```

Covers:

- T11: client/firmware CRC vectors: `A5000000`, `A512AB25`, `A5FFFF24`, `A5010112`.
- T12: definitive controls mapping only (arrows + Space + Enter; no WASD/strafe/save key).
- T13: 16-column `STATE`/`FRAME`/`SPRITES` parsing, source constraints (no
  float/double/malloc/sprintf in gameplay path, retained 16-column renderer),
  and UART clock regression (`U2X0=1`, `UBRR=16`, +2.1% baud error).

## 4. Host-side real E1M1 render test

Requires `wad/doom1.wad` (not included). The script simulates the firmware's
`cast_ray`/`send_frame` in Python on host (it does not claim to be board
output) and exercises the real host texture/sprite/menu/HUD rendering path:

```bash
python host/tests/step_b1/test_e1m1_render.py
```

Outputs PNGs to `$DOOMAVR_TEST_OUT` or `/tmp/doom-avr-render-test/`.

## 5. Physical-board checks (Miuzei Uno, ATmega328P @ 16 MHz)

Performed on the Linux test machine with the board on `/dev/ttyACM0`:

1. Flashed `MENU.BIN` with `avrdude` (write + verify).
2. Sent single-byte menu keys over serial:
   - `s` selected Options and redrew the menu with `> Options`;
   - `w` returned to `> New Game`;
   - Enter (`\r`) emitted `REQ:LEVEL1.BIN`.
3. Flashed `LEVEL1.BIN` with `avrdude` and read `STATE:1056,-3616,90,0,0,100`.
4. Streamed packed 4-byte CRC-protected frames at 50 Hz:
   - held Arrow Up moved the player (`y: -3616 → -3376`);
   - held Arrow Left rotated the player (`90° → 142°`);
   - a USE toggle frame emitted `USE`;
   - a FIRE toggle frame emitted `MISS`.

### UART clocking fix found during physical testing

Normal-speed `UBRR=8` at 16 MHz/115200 gives an actual 111,111 baud
(−3.55 %). TX was still readable, but RX sampled bit 7 in the stop bit and
forced `0x80` onto every received byte. That corrupted menu `w`/`s`/Enter and
every packed-input CRC. `avr/src/common_uart.h` now sets `U2X0=1` with
`UBRR=16` (117,647 baud, +2.1 %), verified on the board.

### Not tested / out of scope for this snapshot

- Step B2 (moving projection, height, sorting or occlusion onto the AVR)
  has not been started. The 16-column renderer still uses its legacy float
  math on the chip; only simulation/gameplay is fixed-point.
- Legacy `host/test_*.py` scripts that hardcode `COM10` are development
  artifacts and were not run in this environment.
- macOS and Windows setup scripts were not executed on this machine.
- The firmware does not include, replace or modify the Optiboot bootloader.
