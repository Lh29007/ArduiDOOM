#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-or-later
# Debian/Ubuntu setup: AVR toolchain + isolated Python environment + IWAD.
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
echo "[1/4] Installing system dependencies..."
sudo apt-get update
sudo apt-get install -y gcc-avr avr-libc avrdude python3 python3-full python3-venv curl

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
avr-gcc --version | head -n 1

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
    echo "Downloaded wad/doom1.wad."
fi

echo
echo "Setup complete!"
echo "Launch with: ./launch.sh"
echo "The launcher uses .venv automatically; no activation is needed."
echo
echo "If your board is not accessible, add your account to dialout:"
echo "  sudo usermod -aG dialout \$USER"
echo "Then log out and back in."
