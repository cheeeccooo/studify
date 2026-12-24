#!/bin/sh
# Configura (la prima volta) e compila Studify su macOS e Linux. Come build.cmd su Windows.
#   ./build.sh [release|debug]                   compila (se non dici quale: release)
#   ./build.sh [release|debug] prove             compila e lancia le prove del motore
#   ./build.sh setup                             compila e crea il Setup: build/Studify-Setup.dmg, o .run su Linux
#   ./build.sh [release|debug] avvia             compila e apre il gioco
# Il gioco finisce in build/Release o build/Debug, le cartelle di lavoro di CMake in build/cmake.
set -e
cd "$(dirname "$0")"
config=Release
case "$1" in
    release | Release) shift ;;
    debug | Debug) config=Debug; shift ;;
esac
case "$1" in
    "" | prove | avvia) ;;
    setup) [ "$config" = Release ] || { echo "Il Setup si fa solo in release: ./build.sh setup"; exit 1; } ;;
    *) echo "Non conosco «$1»: ./build.sh [release|debug] [prove|setup|avvia]"; exit 1 ;;
esac
tree=build/cmake/$config
out=build/$config
if [ ! -f "$tree/CMakeCache.txt" ]; then
    cmake -S . -B "$tree" -DCMAKE_BUILD_TYPE="$config"
fi
# al massimo 4 processi: una build da zero con di più blocca un Mac da 8 GB
cpus=$(sysctl -n hw.ncpu 2>/dev/null || nproc 2>/dev/null || echo 4)
JOBS="${STUDIFY_JOBS:-$([ "$cpus" -gt 4 ] && echo 4 || echo "$cpus")}"
cmake --build "$tree" --parallel "$JOBS"
case "$1" in
    prove) exec ctest --test-dir "$tree" --output-on-failure ;;
    setup) exec installer/pacchetto.sh ;;
    avvia)
        shift
        if [ -d "$out/Studify.app" ]; then exec "$out/Studify.app/Contents/MacOS/Studify" "$@"; fi
        exec "$out/studify" "$@" ;;
esac
