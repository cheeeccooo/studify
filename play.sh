#!/usr/bin/env bash
# Ricompila se serve (in pochi secondi) e avvia Studify.
set -euo pipefail
cd "$(dirname "$0")"
[ -d build ] || { echo "Prima lancia ./install.sh"; exit 1; }
cmake --build build --config Release -j >/dev/null
exec ./build/studify "$@"
