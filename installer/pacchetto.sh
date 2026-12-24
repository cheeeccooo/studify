#!/usr/bin/env bash
# Fa il Setup di macOS e Linux da Studify già compilato in Release: lo chiama «./build.sh setup». Dentro c'è Studify con le
# sue risorse; aperto come Setup, è Studify stesso che si copia dove si sceglie (src/ui/setup.cpp).
#   macOS   build/Studify-Setup.dmg   con «Installa Studify.app»
#   Linux   build/Studify-Setup.run   uno script seguito da un archivio, che si apre in una cartella temporanea
set -euo pipefail
cd "$(dirname "$0")/.."
stage=build/setup
rm -rf "$stage"
mkdir -p "$stage"

if [ "$(uname -s)" = Darwin ]; then
    app="$stage/Installa Studify.app"                   # con questo nome Studify sa di essere il Setup
    cp -R build/Release/Studify.app "$app"
    # la versione di macOS che serve: la più alta fra la nostra e quella di PDFium
    min=$(otool -l "$app/Contents/MacOS/Studify" "$app/Contents/MacOS/libpdfium.dylib" | awk '/ minos /{print $2} /LC_VERSION_MIN_MACOSX/{old=1} old && / version /{print $2; old=0}' | sort -V | tail -n 1)
    plutil -replace LSMinimumSystemVersion -string "$min" "$app/Contents/Info.plist"
    # firmata senza un certificato: basta perché macOS la apra, ma la prima volta chiede conferma
    codesign --force --deep --sign - "$app"
    codesign --verify --deep --strict "$app"
    out=build/Studify-Setup.dmg
    for i in 1 2 3 4; do                                # a volte il disco è ancora occupato
        hdiutil create -quiet -ov -volname "Studify" -srcfolder "$stage" -format UDZO "$out" && break
        [ "$i" = 4 ] && exit 1
        sleep 5
    done
else
    # X11, OpenGL e ALSA li ha ogni desktop: con Studify viene solo PDFium
    mkdir "$stage/Studify"
    for f in studify libpdfium.so studify.png programmi.sh data assets microtex; do cp -R "build/Release/$f" "$stage/Studify/"; done
    strip --strip-unneeded "$stage/Studify/studify"
    out=build/Studify-Setup.run
    cat >"$out" <<'S'
#!/bin/sh
# Il Setup di Studify per Linux: sh Studify-Setup.run. Installa, aggiorna, ripara o disinstalla, nella tua cartella e senza
# diritti di amministratore. Senza finestre: --senza-finestre [--cartella D] [--programmi "git tex"] [--disinstalla]
set -e
cache=${XDG_CACHE_HOME:-$HOME/.cache}
mkdir -p "$cache"
dir=$(mktemp -d "$cache/studify-setup.XXXXXX")
trap 'rm -rf "$dir"' EXIT
trap 'exit 1' HUP INT TERM
sed '1,/^#ARCHIVIO$/d' "$0" | tar -xzf - -C "$dir"
missing=$(ldd "$dir/Studify/studify" "$dir/Studify/libpdfium.so" 2>/dev/null | awk '/not found/ {print $1}' | sort -u | tr '\n' ' ')
[ -z "$missing" ] || echo "A questo sistema mancano delle librerie: $missing" >&2
r=0
"$dir/Studify/studify" --setup "$@" || r=$?
exit $r
#ARCHIVIO
S
    tar -C "$stage" -czf - Studify >>"$out"
    chmod +x "$out"
fi
rm -rf "$stage"
ls -lh "$out"
