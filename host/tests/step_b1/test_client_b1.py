#!/usr/bin/env python3
"""Host-side Step B1 checks for client.py protocol/controls and source
constraints. Run with the project's pygame/pyserial venv; PC-only tests."""
import os
import sys
from pathlib import Path

os.environ.setdefault("SDL_VIDEODRIVER", "dummy")
os.environ.setdefault("SDL_AUDIODRIVER", "dummy")
os.environ.setdefault("PYGAME_HIDE_SUPPORT_PROMPT", "1")

WORK = Path(__file__).resolve().parents[3]
HOST = WORK / "host"
sys.path.insert(0, str(HOST))

import pygame  # noqa: E402
import client as C  # noqa: E402


def test_11_client_protocol_vectors():
    print("T11 client packed frames match firmware vectors/CRC")
    vectors = [
        (0x00, 0x00, bytes.fromhex("A5 00 00 00")),
        (0x12, 0xAB, bytes.fromhex("A5 12 AB 25")),
        (0xFF, 0xFF, bytes.fromhex("A5 FF FF 24")),
        (0x01, 0x01, bytes.fromhex("A5 01 01 12")),
    ]
    for seq, state, expected in vectors:
        got = C.build_input_frame(seq, state)
        assert got == expected, (seq, state, got.hex(), expected.hex())
    assert C.INPUT_FRAME_SYNC == 0xA5
    assert C.INPUT_SEND_INTERVAL <= 0.1  # well under the 200 ms firmware timeout
    print("  vectors:", ", ".join(v[2].hex().upper() for v in vectors))


def test_12_definitive_controls_mapping():
    print("T12 definitive gameplay controls (no WASD/strafe/Q)")
    expected = {
        pygame.K_UP: C.BTN_UP,
        pygame.K_DOWN: C.BTN_DOWN,
        pygame.K_LEFT: C.BTN_LEFT,
        pygame.K_RIGHT: C.BTN_RIGHT,
        pygame.K_SPACE: C.BTN_FIRE,
        pygame.K_RETURN: C.BTN_USE,
        pygame.K_KP_ENTER: C.BTN_USE,
    }
    assert C.GAME_KEY_BITS == expected
    for forbidden in (pygame.K_w, pygame.K_a, pygame.K_s, pygame.K_d,
                      pygame.K_q, pygame.K_e, pygame.K_f):
        assert C.game_key_to_button(forbidden) is None, forbidden
    src = (HOST / "client.py").read_text()
    for old in ('arduino.send(b"f")', 'arduino.send(b"q")', "MOVE_REPEAT_MS"):
        assert old not in src, old
    print("  keys: arrows + Space(fire) + Enter(use); WASD/strafe/q absent")


def test_13_render_protocol_and_fixed_source_constraints():
    print("T13 16-col wire format parsing + fixed-point/no-sprintf constraints")
    assert C.NUM_COLS == 16

    # Reuse a bare ArduinoLink without opening a real serial port.
    a = object.__new__(C.ArduinoLink)
    a.mode = "GAME"
    a.text_lines = []
    a.state_dirty = False
    a.frame_cols = []
    a.sprite_list = []
    a.help_page = 1
    a.px, a.py, a.angle = 0.0, 0.0, 0.0
    a.kills = a.pickups = 0
    a.health = 100

    a._handle_line("STATE:1056,-3616,90,0,0,100")
    assert (a.px, a.py, a.angle) == (1056.0, -3616.0, 90.0)
    assert (a.kills, a.pickups, a.health) == (0, 0, 100)
    cols = ",".join(f"{100 + i}:{i}:{i * 10}" for i in range(16))
    a._handle_line("FRAME:" + cols)
    assert len(a.frame_cols) == 16, len(a.frame_cols)
    assert a.frame_cols[0] == (100, 0, 0)
    assert a.frame_cols[15] == (115, 15, 150)
    a._handle_line("SPRITES:E3:7:120,I0:1:42")
    assert a.sprite_list == [("E", 3, 7, 120), ("I", 0, 1, 42)]

    import re

    def strip_c_comments(text: str) -> str:
        text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
        return re.sub(r"//[^\n]*", "", text)

    avr = WORK / "avr" / "src"
    pure_headers = ["game_fixed.h", "input_protocol.h", "sim_clock.h", "trig_lut.h"]
    forbidden_tokens = ["float", "double", "malloc", "free(", "sprintf", "printf"]
    for name in pure_headers:
        text = strip_c_comments((avr / name).read_text())
        for tok in forbidden_tokens:
            assert tok not in text, (name, tok)
    raw_level1 = (avr / "level1.c").read_text()
    marker = "Legacy 16-column on-chip renderer"
    assert marker in raw_level1
    gameplay_part = strip_c_comments(raw_level1.split(marker)[0])
    level1 = strip_c_comments(raw_level1)
    for tok in forbidden_tokens:
        assert tok not in gameplay_part, ("gameplay level1.c", tok)
    for tok in ["malloc", "free(", "sprintf"]:
        assert tok not in level1, ("level1.c", tok)

    # Serial RX regression: normal-speed UBRR=8 at 16 MHz/115200 is -3.55%
    # and made the Uno sample bit 7 in the stop bit (every RX byte got
    # 0x80 forced on, breaking menu Enter and packed input CRC). Require
    # double-speed U2X + UBRR=16 (+2.1% actual baud) in the shared header.
    uart = strip_c_comments((avr / "common_uart.h").read_text())
    assert "UCSR0A = (1 << U2X0)" in uart
    assert "#define UBRR_VALUE (((F_CPU + 4UL * BAUD) / (8UL * BAUD)) - 1)" in uart
    f_cpu, baud = 16_000_000, 115_200
    ubrr = ((f_cpu + 4 * baud) // (8 * baud)) - 1
    actual = f_cpu / (8 * (ubrr + 1))
    assert ubrr == 16
    assert abs(actual - baud) / baud < 0.03, (ubrr, actual)
    print("  STATE/FRAME(16 cols)/SPRITES parsed; gameplay path float/malloc/sprintf-free;"
          f" UART U2X UBRR={ubrr} baud={actual:.0f}")


if __name__ == "__main__":
    test_11_client_protocol_vectors()
    test_12_definitive_controls_mapping()
    test_13_render_protocol_and_fixed_source_constraints()
    print("ALL PYTHON STEP B1 TESTS PASSED (3 groups)")
