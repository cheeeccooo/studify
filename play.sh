#!/usr/bin/env bash
# Ricompila se serve (in pochi secondi) e avvia Studify. ./play.sh apre la versione Release, ./play.sh debug quella
# Debug; gli altri argomenti passano all'app. L'app compilata sta in build/Release e build/Debug.
set -euo pipefail
cd "$(dirname "$0")"

config=Release
case "${1:-}" in
    debug | Debug) config=Debug; shift ;;
    release | Release) shift ;;
esac
tree=build/cmake/$config
command -v cmake >/dev/null || { echo "Manca CMake: lancia prima ./install.sh"; exit 1; }
[ -f "$tree/CMakeCache.txt" ] || cmake -S . -B "$tree" -DCMAKE_BUILD_TYPE="$config" >/dev/null
cmake --build "$tree" --target studify -j >/dev/null

case "$(uname -s)" in
    Darwin) exec "build/$config/Studify.app/Contents/MacOS/Studify" "$@" ;;
    *) exec "build/$config/studify" "$@" ;;
esac
