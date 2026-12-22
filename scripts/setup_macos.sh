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
"$ROOT/.venv/bin/python" -m pip install --upgrade pip
"$ROOT/.venv/bin/python" -m pip install -r "$ROOT/requirements.txt"

echo
echo "[3/4] Checking AVR toolchain..."
command -v avr-gcc
command -v avrdude

echo
echo "[4/4] DOOM shareware IWAD..."
WAD_PATH="$ROOT/wad/doom1.wad"
mkdir -p "$ROOT/wad"
if [ -s "$WAD_PATH" ]; then
    echo "wad/doom1.wad already exists; keeping it."
else
    WAD_URL="https://distro.ibiblio.org/pub/linux/distributions/slitaz/sources/packages/d/doom1.wad"
    TMP_WAD="$WAD_PATH.download"
    trap 'rm -f "$TMP_WAD"' EXIT
    curl -fL --retry 3 "$WAD_URL" -o "$TMP_WAD"
    test -s "$TMP_WAD"
    mv "$TMP_WAD" "$WAD_PATH"
    trap - EXIT
fi

echo
echo "Setup complete! Launch with: ./launch_macos.sh"
echo "If a USB-serial clone is not detected, install its matching CH340/FTDI driver."
