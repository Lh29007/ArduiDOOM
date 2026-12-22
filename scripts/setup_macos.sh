#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-or-later
# macOS setup using Homebrew and a project-local Python virtual environment.
set -euo pipefail
cd "$(dirname "$0")/.."
ROOT="$(pwd)"

echo "ArduiDOOM setup (macOS)"
command -v brew >/dev/null 2>&1 || { echo "Install Homebrew first: https://brew.sh" >&2; exit 1; }

echo
echo "[1/4] Installing AVR toolchain and Python..."
brew install avr-gcc avrdude python

echo
echo "[2/4] Creating project-local Python virtual environment..."
if [ ! -x "$ROOT/.venv/bin/python" ]; then
    python3 -m venv "$ROOT/.venv"
fi
PIP_USER=0 "$ROOT/.venv/bin/python" -m pip install --upgrade pip
PIP_USER=0 "$ROOT/.venv/bin/python" -m pip install -r "$ROOT/requirements.txt"

echo
echo "[3/4] Checking AVR toolchain..."
command -v avr-gcc
command -v avrdude

echo
echo "[4/4] DOOM shareware IWAD..."
WAD_PATH="$ROOT/wad/doom1.wad"
WAD_URL="https://archive.org/download/doom-1_202612/DOOM1.WAD"
mkdir -p "$ROOT/wad"

validate_iwad() {
    "$ROOT/.venv/bin/python" - "$1" <<'PY'
import os
import struct
import sys

path = sys.argv[1]
size = os.path.getsize(path)
with open(path, "rb") as f:
    header = f.read(12)
if len(header) != 12 or header[:4] != b"IWAD":
    raise SystemExit("Invalid WAD: expected an IWAD header.")
count, directory_offset = struct.unpack("<II", header[4:12])
if count == 0 or directory_offset < 12 or directory_offset + count * 16 > size:
    raise SystemExit("Invalid IWAD: directory is outside the file or empty.")
print(f"Valid IWAD header: {count} lumps, {size:,} bytes.")
PY
}

if [ -e "$WAD_PATH" ]; then
    if [ ! -s "$WAD_PATH" ]; then
        echo "ERROR: $WAD_PATH exists but is empty; it was not overwritten." >&2
        exit 1
    fi
    echo "wad/doom1.wad already exists; keeping it (no download performed)."
else
    TMP_WAD="$WAD_PATH.download"
    trap 'rm -f "$TMP_WAD"' EXIT
    echo "Downloading shareware IWAD from Internet Archive..."
    curl --fail --location --show-error --retry 3 "$WAD_URL" -o "$TMP_WAD"
    test -s "$TMP_WAD"
    validate_iwad "$TMP_WAD"
    mv "$TMP_WAD" "$WAD_PATH"
    trap - EXIT
    echo "Downloaded and validated wad/doom1.wad."
fi

echo
echo "Setup complete! Launch with: ./launch_macos.sh"
echo "If a USB-serial clone is not detected, install its matching CH340/FTDI driver."
