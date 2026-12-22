#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-or-later
# Cross-platform Unix launcher. Uses the repository venv when available.
set -euo pipefail
cd "$(dirname "$0")"
ROOT="$(pwd)"
PY="$ROOT/.venv/bin/python"
if [ ! -x "$PY" ]; then
    PY="$(command -v python3 || true)"
fi
if [ -z "$PY" ] || ! "$PY" -c 'import serial, pygame' >/dev/null 2>&1; then
    echo "Dependencies are missing. Run ./scripts/setup_linux.sh (Linux) or ./scripts/setup_macos.sh (macOS)." >&2
    exit 1
fi

if [ "$#" -gt 0 ]; then
    exec "$PY" "$ROOT/doomavr.py" run "$@"
fi

echo "Available serial ports:"
"$PY" "$ROOT/doomavr.py" ports || true
printf "Arduino port (for example /dev/ttyACM0 or /dev/cu.usbmodemXXXX): "
IFS= read -r PORT
if [ -z "$PORT" ]; then
    echo "No port supplied." >&2
    exit 1
fi
exec "$PY" "$ROOT/doomavr.py" run "$PORT"
