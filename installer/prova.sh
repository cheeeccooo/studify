#!/usr/bin/env bash
# Prova il Setup di macOS e Linux senza mani, in una cartella temporanea: installa, apre, ripara, disinstalla. La lancia la CI.
#   installer/prova.sh [programmi]     con i programmi da installare davvero (per esempio «poppler»), solo in una macchina di prova
set -uo pipefail
cd "$(dirname "$0")/.."
work=$(mktemp -d)
log=$work/prova.txt
mounted=""
close() { [ -n "$mounted" ] && hdiutil detach -quiet "$mounted"; rm -rf "$work"; }
trap close EXIT
fail() { # in CI il motivo si legge anche senza aprire il registro
    tail -n 25 "$log"
    echo "::error title=Setup::$1%0A$(tail -n 12 "$log" | cut -c1-300 | sed 's/%/%25/g' | awk '{printf "%s%%0A", $0}')"
    exit 1
}
export STUDIFY_DATA_DIR=$work/dati STUDIFY_SHOT_AT=1
mkdir -p "$STUDIFY_DATA_DIR"
unset LD_LIBRARY_PATH DYLD_LIBRARY_PATH
desktop=$(xdg-user-dir DESKTOP 2>/dev/null || echo "$HOME/Desktop")
if [ "$(uname -s)" = Darwin ]; then
    mounted=$work/disco
    hdiutil attach -quiet -nobrowse -mountpoint "$mounted" build/Studify-Setup.dmg || { mounted=""; echo "il .dmg non si apre" >"$log"; fail "dmg"; }
    setup=("$mounted/Installa Studify.app/Contents/MacOS/Studify")
    app=$work/qui/Studify.app
    program=$app/Contents/MacOS/Studify
    icon=$desktop/Studify
    screen=()
else
    setup=(sh build/Studify-Setup.run)
    app=$work/qui/Studify
    program=$app/studify
    icon=$desktop/studify.desktop
    # senza uno schermo se ne finge uno
    screen=()
    [ -n "${DISPLAY:-}" ] || screen=(xvfb-run -a -s "-screen 0 1280x800x24")
fi
photo() { # $1 la foto, poi il programma. Una macchina virtuale del Mac può non avere OpenGL: lì si dice e basta
    local name=$1
    shift
    rm -f "$name"
    STUDIFY_SHOT=$name ${screen[@]+"${screen[@]}"} "$@" >"$log" 2>&1 && [ -s "$name" ] && return 0
    if [ "$(uname -s)" = Darwin ] && grep -qiE 'NSGL|pixel format|finestra non si apre|GLFW' "$log"; then echo "Niente OpenGL qui: salto $name"; return 0; fi
    fail "la finestra non si apre ($name)"
}
[ -e "$icon" ] || [ -L "$icon" ] && { echo "Sulla scrivania c'è già Studify: questa prova la toglierebbe"; exit 1; }

photo foto-Setup.png "${setup[@]}" --setup
"${setup[@]}" --setup --senza-finestre --cartella "$work/qui" ${1:+--programmi "$1"} >"$log" 2>&1 || fail "non installa"
[ -x "$program" ] || fail "manca il programma installato"
[ -e "$icon" ] || fail "manca l'icona sulla scrivania"
if [ "$(uname -s)" = Darwin ]; then codesign --verify --deep --strict "$app" >"$log" 2>&1 || fail "la firma non è più valida"
else
    find "$app" -type f \( -name '*.so*' -o -name studify \) -exec ldd {} + 2>/dev/null | grep "not found" | sort | uniq -c >"$log"
    echo "Librerie che qui mancano (del sistema): $(cat "$log")"
fi
"$program" --versione >"$log" 2>&1 || fail "il programma installato non parte"
photo foto-Installato.png "$program"
rm "$program"
"${setup[@]}" --setup --senza-finestre >"$log" 2>&1 || fail "non ripara"
[ -x "$program" ] || fail "la riparazione non rimette il programma"
"${setup[@]}" --setup --senza-finestre --disinstalla >"$log" 2>&1 || fail "non disinstalla"
[ ! -e "$app" ] || fail "la disinstallazione ha lasciato il programma"
[ ! -e "$icon" ] && [ ! -L "$icon" ] || fail "la disinstallazione ha lasciato l'icona"
echo "Il Setup va: installa, apre, ripara, disinstalla"
