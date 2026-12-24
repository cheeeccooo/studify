#!/usr/bin/env bash
# Prepara macOS e Linux per sviluppare Studify (chi lo usa soltanto scarica il Setup). Controlla che cosa c'è già (anche
# installato a mano o con un altro gestore di pacchetti), dice che cosa installerebbe e dove, e solo dopo la conferma
# installa ciò che manca, compila il gioco (Release e Debug, in build/) e lancia le prove. Si può rilanciare quante
# volte si vuole.
set -euo pipefail
cd "$(dirname "$0")"

say() { printf '\n\033[1;33m==> %s\033[0m\n' "$*"; }
. installer/programmi.sh   # Git, TeX, Poppler e Claude Code: le stesse regole del Setup
SUDO=""
[ "$(id -u)" -ne 0 ] && SUDO="sudo"

# Due giri sugli stessi passi: nel primo (plan=1) si descrivono, che cosa e dove; dopo la conferma si eseguono.
plan=1
steps=0
step() { # $1 che cosa, $2 dove, poi il comando
    local what=$1 where=$2
    shift 2
    if [ "$plan" = 1 ]; then
        steps=$((steps + 1))
        printf '  %d. %s\n     \033[2min: %s\033[0m\n' "$steps" "$what" "$where"
    else
        say "$what"
        "$@" || { echo "Non riuscito: $what"; exit 1; }
    fi
    return 0
}

cxx_ok() { { have c++ || have g++ || have clang++; } && { have make || have ninja; }; }
cmake_ok() { # CMake 3.21 o più recente
    have cmake || return 1
    local v; v=$(cmake --version 2>/dev/null || true)
    [[ $v =~ ([0-9]+)\.([0-9]+) ]] || return 1
    [ "${BASH_REMATCH[1]}" -gt 3 ] || { [ "${BASH_REMATCH[1]}" -eq 3 ] && [ "${BASH_REMATCH[2]}" -ge 21 ]; }
}
# Gli header con cui raylib si compila su Linux
headers_missing() {
    local h
    for h in X11/Xlib.h X11/extensions/Xrandr.h X11/extensions/Xinerama.h X11/Xcursor/Xcursor.h X11/extensions/XInput2.h GL/gl.h alsa/asoundlib.h; do
        [ -f "/usr/include/$h" ] || echo "$h"
    done
}
tlmgr_add() { # $1: dove sta TeX Live (se non è ancora installato), poi i pacchetti
    local root s="" fallback=$1
    shift
    root=$(tlmgr_root) || root=""
    if [ -z "$root" ] && [ "$plan" = 0 ]; then return 1; fi
    if [ -n "$root" ] && [ ! -w "$root" ]; then s="$SUDO"; fi
    [ -z "$root" ] && s="$SUDO"
    # shellcheck disable=SC2086
    step "Pacchetti LaTeX che mancano: $*" "${root:-$fallback}/texmf-dist (con tlmgr${s:+, serve la password})" \
        $s tlmgr install "$@"
}
status() { if "$@" >/dev/null 2>&1; then printf '  \033[32mc'"'"'è\033[0m     %s\n' "$label"; else printf '  \033[31mmanca\033[0m   %s\n' "$label"; fi; }
show_status() {
    label="Compilatore C++" status cxx_ok
    label="CMake 3.21+" status cmake_ok
    [ "$(uname -s)" = Linux ] && label="Header di X11, OpenGL e ALSA" status test -z "$(headers_missing)"
    label="Git" status have git
    label="TeX (pdflatex)" status have pdflatex
    label="Pacchetti LaTeX (standalone, amsmath, enumitem, TikZ, ...)" status test -z "$(tex_missing)"
    label="latexmk (facoltativo: senza, si usa pdflatex)" status have latexmk
    label="Poppler (pdftoppm con JPEG, per leggere i PDF)" status pdftoppm_ok
    label="Claude Code" status have claude
    return 0
}

install_macos() {
    if ! xcode-select -p >/dev/null 2>&1; then
        step "Strumenti da riga di comando di Xcode (compilatore C++ e git)" \
            "/Library/Developer/CommandLineTools (si apre una finestra di macOS)" bash -c 'xcode-select --install || true'
        if [ "$plan" = 0 ]; then
            echo "Completa l'installazione nella finestra che si è aperta, poi rilancia ./install.sh"
            exit 1
        fi
    fi
    # Homebrew solo se serve per qualcosa che manca
    local brew_pkgs="" need_tex=0 prefix
    cmake_ok || brew_pkgs="$brew_pkgs cmake"
    pdftoppm_ok || brew_pkgs="$brew_pkgs poppler"
    have pdflatex || need_tex=1
    if have brew; then prefix=$(brew --prefix)
    elif [ "$(uname -m)" = arm64 ]; then prefix=/opt/homebrew
    else prefix=/usr/local
    fi
    if [ -n "$brew_pkgs" ] || [ "$need_tex" = 1 ]; then
        if ! have brew; then
            step "Homebrew (serve per installare il resto)" "$prefix" \
                bash -c '/bin/bash -c "$(curl -fsSL https://raw.githubusercontent.com/Homebrew/install/HEAD/install.sh)"'
            [ "$plan" = 0 ] && for b in /opt/homebrew/bin/brew /usr/local/bin/brew; do [ -x "$b" ] && eval "$("$b" shellenv)" && break; done
        fi
        # shellcheck disable=SC2086
        [ -n "$brew_pkgs" ] && step "Con Homebrew:$brew_pkgs" "$prefix" brew install $brew_pkgs
        if [ "$need_tex" = 1 ]; then
            # BasicTeX (circa 100 MB) più i pacchetti che servono, invece dei 5 GB di MacTeX
            step "TeX Live in versione BasicTeX (circa 100 MB, serve la password)" \
                "/usr/local/texlive/<anno>basic, comandi in /Library/TeX/texbin" \
                bash -c "brew install --cask basictex && $SUDO /Library/TeX/texbin/tlmgr update --self"
            add_path /Library/TeX/texbin
        fi
    fi
    local missing; missing=$(tex_missing)
    if [ -n "${missing// /}" ]; then
        # shellcheck disable=SC2086
        tlmgr_add "/usr/local/texlive/<anno>basic" $missing ||
            echo "Non riesco ad aggiungere a questo TeX i pacchetti: $missing. Installali con il gestore della tua distribuzione TeX."
    fi
    return 0
}

install_linux() {
    local mgr h pkgs=""
    mgr=$(package_manager)
    cxx_ok || pkgs="$pkgs $(pkg_for "$mgr" cxx)"
    cmake_ok || pkgs="$pkgs $(pkg_for "$mgr" cmake)"
    have git || pkgs="$pkgs $(pkg_for "$mgr" git)"
    have curl || have claude || pkgs="$pkgs $(pkg_for "$mgr" curl)" # per l'installer di Claude Code
    pdftoppm_ok || pkgs="$pkgs $(pkg_for "$mgr" poppler)"
    for h in $(headers_missing); do pkgs="$pkgs $(pkg_for "$mgr" "$h")"; done
    have pdflatex || pkgs="$pkgs $(pkg_for "$mgr" tex)"

    # Pacchetti LaTeX singoli che mancano a un TeX già presente
    local tex_pkgs=""
    if have pdflatex; then
        tex_pkgs=$(tex_missing)
        if [ -n "${tex_pkgs// /}" ] && ! tlmgr_root >/dev/null; then
            # TeX della distribuzione: i pacchetti LaTeX arrivano dal gestore di sistema
            pkgs="$pkgs $(pkg_for "$mgr" tex)"
            tex_pkgs=""
        fi
    fi

    # shellcheck disable=SC2086
    pkgs=$(echo $pkgs | tr ' ' '\n' | awk 'NF && !seen[$0]++' | tr '\n' ' ')
    pkgs=${pkgs% }
    if [ -n "$pkgs" ]; then
        if [ -z "$mgr" ]; then
            echo "  Gestore di pacchetti non riconosciuto: installa a mano ciò che manca ($pkgs),"
            echo "  poi rilancia ./install.sh"
            exit 1
        fi
        case $mgr in
            apt) step "Pacchetti di sistema (apt): $pkgs" "/usr (con sudo)" bash -c "$SUDO apt-get update && $SUDO apt-get install -y $pkgs" ;;
            dnf) step "Pacchetti di sistema (dnf): $pkgs" "/usr (con sudo)" bash -c "$SUDO dnf install -y $pkgs" ;;
            pacman) step "Pacchetti di sistema (pacman): $pkgs" "/usr (con sudo)" bash -c "$SUDO pacman -S --needed --noconfirm $pkgs" ;;
        esac
    fi
    # shellcheck disable=SC2086
    if [ -n "${tex_pkgs// /}" ]; then tlmgr_add /usr/local/texlive $tex_pkgs; fi
    if [ "$plan" = 0 ] && ! cmake_ok; then
        echo "La CMake del sistema è più vecchia della 3.21: installane una recente (per esempio 'pip install --user cmake')"
        echo "e rilancia ./install.sh"
        exit 1
    fi
    return 0
}

install_all() {
    case "$(uname -s)" in
        Darwin) install_macos ;;
        Linux) install_linux ;;
        *) echo "Sistema non supportato da questo script: su Windows usa install.cmd"; exit 1 ;;
    esac
    if ! have claude; then
        step "Claude Code (installer ufficiale)" "$HOME/.local/bin/claude" bash -c 'curl -fsSL https://claude.ai/install.sh | bash'
        add_path "$HOME/.local/bin"
    fi
}

say "Controllo che cosa c'è già"
show_status

say "Che cosa farei"
install_all
[ "$steps" = 0 ] && echo "  Non manca niente: non installo nulla."
echo "  $((steps + 1)). Compilo Studify, Release e Debug, e lancio le prove del motore (la prima volta scarica raylib, MicroTeX e PDFium)"
printf '     \033[2min: %s/build/Release e %s/build/Debug\033[0m\n' "$PWD" "$PWD"

printf '\nProcedo? [s/N] '
answer=""
read -r answer || true
case "$answer" in
    s | S | si | Si | sì | Sì | y | Y | yes) ;;
    *) echo "Non ho toccato niente."; exit 0 ;;
esac

plan=0
install_all

# Prima c'era una sola cartella di lavoro di CMake, direttamente in build/: via tutto quello che non è
# build/cmake, build/Release e build/Debug
if [ -f build/CMakeCache.txt ]; then
    find build -mindepth 1 -maxdepth 1 ! -name cmake ! -name Release ! -name Debug -exec rm -rf {} +
fi
for config in Release Debug; do
    say "Compilo Studify ($config)"
    ./build.sh "$config"
done
say "Le prove del motore"
./build.sh release prove || echo "Qualche prova non è passata: il gioco si apre lo stesso."

say "Riepilogo"
show_status
echo
echo "Per giocare: ./avvia.sh"
echo "Se non l'hai mai fatto, apri un terminale e lancia 'claude' una volta per fare il login."
