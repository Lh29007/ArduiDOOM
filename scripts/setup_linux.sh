#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-or-later
# Debian/Ubuntu setup: AVR toolchain + isolated Python environment + IWAD + firmware build.
set -euo pipefail
cd "$(dirname "$0")/.."
ROOT="$(pwd)"

echo "ArduiDOOM setup (Linux)"
echo "Repository: $ROOT"

if ! command -v apt-get >/dev/null 2>&1; then
    echo "This automatic installer currently supports Debian/Ubuntu (apt)." >&2
    echo "Install avr-gcc, avr-libc, avrdude, Python 3, venv and curl manually." >&2
    exit 1
fi

echo
echo "[1/5] Installing system dependencies..."
sudo apt-get update
sudo apt-get install -y gcc-avr avr-libc avrdude python3 python3-full python3-venv curl

echo
echo "[2/5] Creating project-local Python virtual environment..."
if [ ! -x "$ROOT/.venv/bin/python" ]; then
    python3 -m venv "$ROOT/.venv"
fi
# Override a global pip "user = true" setting: installs must stay inside .venv.
PIP_USER=0 "$ROOT/.venv/bin/python" -m pip install --upgrade pip
PIP_USER=0 "$ROOT/.venv/bin/python" -m pip install -r "$ROOT/requirements.txt"

echo
echo "[3/5] Checking AVR toolchain..."
command -v avr-gcc
command -v avrdude
avr-gcc --version | head -n 1

echo
echo "[4/5] DOOM shareware IWAD..."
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
    validate_iwad "$WAD_PATH"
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
echo "[5/5] Building AVR firmware and host chunks..."
"$ROOT/.venv/bin/python" "$ROOT/doomavr.py" build

echo
echo "Setup complete!"
echo "Firmware build completed. Launch with: ./launch.sh"
echo "The launcher uses .venv automatically; no activation is needed."
echo
echo "If your board is not accessible, add your account to dialout:"
echo "  sudo usermod -aG dialout \$USER"
echo "Then log out and back in."
