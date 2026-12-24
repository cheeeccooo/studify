#!/usr/bin/env bash
# Ricompila se serve (in pochi secondi) e apre Studify. ./avvia.sh apre la
# versione Release, ./avvia.sh debug quella Debug.
set -euo pipefail
config=Release
case "${1:-}" in
    debug | Debug) config=Debug; shift ;;
    release | Release) shift ;;
esac
args=()
for a in "$@"; do if [ -e "$a" ]; then args+=("$(cd "$(dirname "$a")" && pwd)/$(basename "$a")"); else args+=("$a"); fi; done
cd "$(dirname "$0")"
[ -f "build/cmake/$config/CMakeCache.txt" ] || { echo "Prima lancia ./install.sh"; exit 1; }
./build.sh "$config" >/dev/null
if [ -d "build/$config/Studify.app" ]; then exec "build/$config/Studify.app/Contents/MacOS/Studify" ${args[@]+"${args[@]}"}; fi
exec "build/$config/studify" ${args[@]+"${args[@]}"}
