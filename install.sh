#!/usr/bin/env bash
# Installer di Studify per macOS e Linux. Controlla cosa c'è già (anche installato a mano o con un altro
# gestore di pacchetti), dice cosa installerebbe e dove, e solo dopo la conferma installa ciò che manca,
# compila il gioco (Release e Debug, in build/) e lancia i test. Si può rilanciare quante volte si vuole.
set -euo pipefail
cd "$(dirname "$0")"

say() { printf '\n\033[1;33m==> %s\033[0m\n' "$*"; }
have() { command -v "$1" >/dev/null 2>&1; }
SUDO=""
[ "$(id -u)" -ne 0 ] && SUDO="sudo"

# Due giri sugli stessi passi: nel primo (plan=1) si descrivono, cosa e dove; dopo la conferma si eseguono.
# Ciò che installa Studify si annota in .installati (REC="tipo argomenti"): uninstall.sh propone di togliere
# solo quello, mai ciò che c'era già.
plan=1
steps=0
MANIFEST="$PWD/.installati"
step() { # $1 cosa, $2 dove, poi il comando
    local what=$1 where=$2
    shift 2
    if [ "$plan" = 1 ]; then
        steps=$((steps + 1))
        printf '  %d. %s\n     \033[2min: %s\033[0m\n' "$steps" "$what" "$where"
    else
        say "$what"
        "$@" || { echo "Non riuscito: $what"; exit 1; }
        if [ -n "${REC:-}" ]; then printf '%s\t%s\n' "${REC%% *}" "${REC#* }" >>"$MANIFEST"; fi
    fi
    return 0
}

# Strumenti già installati ma fuori dal PATH di questo terminale (Homebrew, TeX Live, Claude Code, npm)
add_path() { [ -d "$1" ] && case ":$PATH:" in *":$1:"*) ;; *) PATH="$PATH:$1" ;; esac; return 0; }
add_path "$HOME/.local/bin"
add_path /opt/homebrew/bin
add_path /usr/local/bin
add_path /Library/TeX/texbin
newest_tl=$(ls -d /usr/local/texlive/*/bin/* 2>/dev/null | sort -r | head -n 1 || true)
[ -n "$newest_tl" ] && add_path "$newest_tl"
have npm && add_path "$(npm prefix -g 2>/dev/null)/bin"
export PATH

# Claude Code legge le pagine dei PDF con `pdftoppm -jpeg` (Poppler)
pdftoppm_ok() { # (pdftoppm -h esce con codice 99: si guarda solo il testo)
    have pdftoppm || return 1
    local help; help=$(pdftoppm -h 2>&1 || true)
    [[ $help == *-jpeg* ]]
}
cxx_ok() { { have c++ || have g++ || have clang++; } && { have make || have ninja; }; }
# CMake 3.21 o più recente
cmake_ok() {
    have cmake || return 1
    local v; v=$(cmake --version 2>/dev/null || true)
    [[ $v =~ ([0-9]+)\.([0-9]+) ]] || return 1
    [ "${BASH_REMATCH[1]}" -gt 3 ] || { [ "${BASH_REMATCH[1]}" -eq 3 ] && [ "${BASH_REMATCH[2]}" -ge 21 ]; }
}
# File LaTeX che usano Demiurgo ed Enigmista, ciascuno con il pacchetto TeX Live che lo contiene
TEX_FILES="standalone.cls:standalone varwidth.sty:varwidth amsmath.sty:amsmath amssymb.sty:amsfonts amsthm.sty:amscls
           enumitem.sty:enumitem geometry.sty:geometry graphicx.sty:graphics tikz.sty:pgf ecrm1000.tfm:ec"
tex_missing() { # pacchetti TeX Live che mancano, separati da spazi
    local out="" pair
    for pair in $TEX_FILES; do
        if ! have kpsewhich || [ -z "$(kpsewhich "${pair%%:*}" 2>/dev/null)" ]; then out="$out ${pair##*:}"; fi
    done
    echo "${out# }"
}
# TeX Live installato dal suo installer (MacTeX, BasicTeX, install-tl): i pacchetti si aggiungono con tlmgr.
# Quello delle distribuzioni Linux invece si aggiorna con il gestore di pacchetti.
tlmgr_root() {
    have tlmgr && have kpsewhich || return 1
    local root; root=$(kpsewhich -var-value SELFAUTOPARENT 2>/dev/null)
    [ -f "$root/tlpkg/texlive.tlpdb" ] && echo "$root"
}
tlmgr_add() { # $1: dove sta TeX Live (se non è ancora installato), poi i pacchetti
    local root s="" fallback=$1
    shift
    root=$(tlmgr_root) || root=""
    if [ -z "$root" ] && [ "$plan" = 0 ]; then return 1; fi
    if [ -n "$root" ] && [ ! -w "$root" ]; then s="$SUDO"; fi
    [ -z "$root" ] && s="$SUDO"
    # shellcheck disable=SC2086
    REC="tlmgr $*" step "Pacchetti LaTeX che mancano: $*" "${root:-$fallback}/texmf-dist (con tlmgr${s:+, serve la password})" \
        $s tlmgr install "$@"
}

status() { if "$@" >/dev/null 2>&1; then printf '  \033[32mc'"'"'è\033[0m     %s\n' "$label"; else printf '  \033[31mmanca\033[0m   %s\n' "$label"; fi; }
show_status() {
    label="Compilatore C++" status cxx_ok
    label="CMake 3.21+" status cmake_ok
    label="TeX (pdflatex)" status have pdflatex
    label="Pacchetti LaTeX (standalone, amsmath, enumitem, TikZ, ...)" status test -z "$(tex_missing)"
    label="latexmk (facoltativo: senza, si usa pdflatex)" status have latexmk
    label="Poppler (pdftoppm con JPEG, per leggere i PDF)" status pdftoppm_ok
    label="Claude Code" status have claude
}

install_macos() {
    if ! xcode-select -p >/dev/null 2>&1; then
        step "Strumenti da riga di comando di Xcode (compilatore C++)" \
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
            REC="homebrew $prefix" step "Homebrew (serve per installare il resto)" "$prefix" \
                bash -c '/bin/bash -c "$(curl -fsSL https://raw.githubusercontent.com/Homebrew/install/HEAD/install.sh)"'
            [ "$plan" = 0 ] && for b in /opt/homebrew/bin/brew /usr/local/bin/brew; do [ -x "$b" ] && eval "$("$b" shellenv)" && break; done
        fi
        # shellcheck disable=SC2086
        [ -n "$brew_pkgs" ] && REC="brew${brew_pkgs}" step "Con Homebrew:$brew_pkgs" "$prefix/bin" brew install $brew_pkgs
        if [ "$need_tex" = 1 ]; then
            # BasicTeX (circa 100 MB) più i pacchetti che servono, invece dei 5 GB di MacTeX
            REC="cask basictex" step "TeX Live in versione BasicTeX (circa 100 MB, serve la password)" \
                "/usr/local/texlive/<anno>basic, comandi in /Library/TeX/texbin" \
                bash -c "brew install --cask basictex && $SUDO /Library/TeX/texbin/tlmgr update --self"
            add_path /Library/TeX/texbin
        fi
    fi
    local missing; missing=$(tex_missing)
    have latexmk || missing="$missing latexmk"
    if [ -n "${missing// /}" ]; then
        # shellcheck disable=SC2086
        tlmgr_add "/usr/local/texlive/<anno>basic" $missing ||
            echo "Non riesco ad aggiungere a questo TeX i pacchetti:$missing. Installali con il gestore della tua distribuzione TeX."
    fi
    return 0
}

install_linux() {
    # Header di sviluppo che raylib usa per finestra, grafica e audio
    local headers="X11/Xlib.h X11/extensions/Xrandr.h X11/extensions/Xinerama.h X11/Xcursor/Xcursor.h X11/extensions/XInput2.h GL/gl.h alsa/asoundlib.h"
    local missing_headers="" h
    for h in $headers; do [ -f "/usr/include/$h" ] || missing_headers="$missing_headers $h"; done

    local mgr pkgs=""
    if have apt-get; then mgr=apt
    elif have dnf; then mgr=dnf
    elif have pacman; then mgr=pacman
    else mgr=""
    fi
    # Nome del pacchetto che porta ciascun requisito, per gestore
    pkg_for() { # $1: requisito
        case "$mgr:$1" in
            # Gestore sconosciuto: il nome di ciò che manca, da installare a mano
            :cxx) echo compilatore-C++ ;; :cmake) echo CMake-3.21+ ;; :tex) echo TeX-Live ;; :poppler) echo Poppler ;;
            :*.h) echo "header-di-sviluppo-$1" ;; :*) echo "$1" ;;
            apt:cxx) echo build-essential ;; dnf:cxx) echo "gcc-c++ make" ;; pacman:cxx) echo base-devel ;;
            *:cmake) echo cmake ;; *:curl) echo curl ;;
            apt:poppler | dnf:poppler) echo poppler-utils ;; pacman:poppler) echo poppler ;;
            apt:X11/Xlib.h) echo libx11-dev ;; dnf:X11/Xlib.h) echo libX11-devel ;; pacman:X11/Xlib.h) echo libx11 ;;
            apt:*Xrandr.h) echo libxrandr-dev ;; dnf:*Xrandr.h) echo libXrandr-devel ;; pacman:*Xrandr.h) echo libxrandr ;;
            apt:*Xinerama.h) echo libxinerama-dev ;; dnf:*Xinerama.h) echo libXinerama-devel ;; pacman:*Xinerama.h) echo libxinerama ;;
            apt:*Xcursor.h) echo libxcursor-dev ;; dnf:*Xcursor.h) echo libXcursor-devel ;; pacman:*Xcursor.h) echo libxcursor ;;
            apt:*XInput2.h) echo libxi-dev ;; dnf:*XInput2.h) echo libXi-devel ;; pacman:*XInput2.h) echo libxi ;;
            apt:GL/gl.h) echo libgl1-mesa-dev ;; dnf:GL/gl.h) echo mesa-libGL-devel ;; pacman:GL/gl.h) echo mesa ;;
            apt:alsa/*) echo libasound2-dev ;; dnf:alsa/*) echo alsa-lib-devel ;; pacman:alsa/*) echo alsa-lib ;;
            # TeX completo da zero (pdflatex mancante)
            apt:tex) echo "texlive-latex-extra texlive-pictures texlive-fonts-recommended latexmk" ;;
            dnf:tex) echo "texlive-scheme-basic latexmk" ;;
            pacman:tex) echo "texlive-basic texlive-latex texlive-latexrecommended texlive-latexextra texlive-pictures texlive-fontsrecommended texlive-binextra" ;;
        esac
    }
    cxx_ok || pkgs="$pkgs $(pkg_for cxx)"
    cmake_ok || pkgs="$pkgs $(pkg_for cmake)"
    have curl || have claude || pkgs="$pkgs $(pkg_for curl)" # per l'installer di Claude Code
    pdftoppm_ok || pkgs="$pkgs $(pkg_for poppler)"
    for h in $missing_headers; do pkgs="$pkgs $(pkg_for "$h")"; done
    have pdflatex || pkgs="$pkgs $(pkg_for tex)"

    # Pacchetti LaTeX singoli che mancano a un TeX già presente
    local tex_pkgs=""
    if have pdflatex; then
        tex_pkgs=$(tex_missing)
        have latexmk || tex_pkgs="$tex_pkgs latexmk"
        if [ -n "${tex_pkgs// /}" ] && ! tlmgr_root >/dev/null; then
            # TeX della distribuzione: i pacchetti LaTeX arrivano dal gestore di sistema
            case $mgr in
                apt) pkgs="$pkgs texlive-latex-extra texlive-pictures texlive-fonts-recommended latexmk" ;;
                dnf) for p in $tex_pkgs; do if [ "$p" = latexmk ]; then pkgs="$pkgs latexmk"; else pkgs="$pkgs texlive-$p"; fi; done ;;
                pacman) pkgs="$pkgs $(pkg_for tex)" ;;
            esac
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
            apt) REC="apt $pkgs" step "Pacchetti di sistema (apt): $pkgs" "/usr (con sudo)" bash -c "$SUDO apt-get update && $SUDO apt-get install -y $pkgs" ;;
            dnf) REC="dnf $pkgs" step "Pacchetti di sistema (dnf): $pkgs" "/usr (con sudo)" bash -c "$SUDO dnf install -y $pkgs" ;;
            pacman) REC="pacman $pkgs" step "Pacchetti di sistema (pacman): $pkgs" "/usr (con sudo)" bash -c "$SUDO pacman -S --needed --noconfirm $pkgs" ;;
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
        *) echo "Sistema non supportato da questo script: su Windows usa install.bat"; exit 1 ;;
    esac
    if ! have claude; then
        REC="claude $HOME/.local/bin/claude" step "Claude Code (installer ufficiale)" "$HOME/.local/bin/claude" bash -c 'curl -fsSL https://claude.ai/install.sh | bash'
        add_path "$HOME/.local/bin"
    fi
    # Su Linux Studify compare nel menu delle applicazioni (su macOS c'è Studify.app da trascinare in Applicazioni)
    if [ "$(uname -s)" = Linux ] && [ ! -f "$DESKTOP_FILE" ]; then
        REC="desktop $DESKTOP_FILE" step "Studify nel menu delle applicazioni" "$DESKTOP_FILE" write_desktop_file
    fi
}

DESKTOP_FILE="${XDG_DATA_HOME:-$HOME/.local/share}/applications/studify.desktop"
write_desktop_file() {
    mkdir -p "$(dirname "$DESKTOP_FILE")"
    cat >"$DESKTOP_FILE" <<DESKTOP
[Desktop Entry]
Type=Application
Name=Studify
Comment=Studiare come in un roguelike
Exec="$PWD/build/Release/studify"
Path=$PWD/build/Release
Terminal=false
Categories=Education;Game;
DESKTOP
}

say "Controllo cosa c'è già"
show_status

say "Cosa farei"
install_all
[ "$steps" = 0 ] && echo "  Non manca niente: non installo nulla."
echo "  $((steps + 1)). Compilo Studify, Release e Debug, e lancio i test (la prima volta scarica raylib, nlohmann/json e PDFium)"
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

# Fino alla V1.1 c'era una sola cartella di lavoro di CMake, direttamente in build/: via tutto quello che non è
# build/cmake, build/Release e build/Debug
if [ -f build/CMakeCache.txt ]; then
    find build -mindepth 1 -maxdepth 1 ! -name cmake ! -name Release ! -name Debug -exec rm -rf {} +
fi

for config in Release Debug; do
    say "Compilo Studify ($config)"
    cmake -S . -B "build/cmake/$config" -DCMAKE_BUILD_TYPE="$config"
    cmake --build "build/cmake/$config" -j
done
ctest --test-dir build/cmake/Release --output-on-failure

say "Riepilogo"
show_status
echo
case "$(uname -s)" in
    Darwin)
        echo "Per giocare: apri build/Release/Studify.app, o trascinala in Applicazioni. Da terminale: ./play.sh"
        echo "I tuoi dati stanno in ~/Library/Application Support/Studify." ;;
    *)
        echo "Per giocare: Studify nel menu delle applicazioni, o ./play.sh"
        echo "I tuoi dati stanno in ${XDG_DATA_HOME:-~/.local/share}/studify." ;;
esac
echo "Se non l'hai mai fatto, apri un terminale e lancia 'claude' una volta per fare il login."
