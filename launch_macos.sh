#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-or-later
# macOS entry point; shares the tested Unix launcher implementation.
set -euo pipefail
cd "$(dirname "$0")"
if [ "$(uname -s)" != "Darwin" ]; then
    echo "launch_macos.sh is intended for macOS. Use ./launch.sh on Linux." >&2
    exit 1
fi
exec ./launch.sh "$@"
