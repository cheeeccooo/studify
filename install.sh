#!/usr/bin/env bash
# Installer di Studify per macOS e Linux: installa ciò che manca, compila il gioco e lancia i test.
# Si può rilanciare quante volte si vuole: salta tutto ciò che è già presente.
set -euo pipefail
cd "$(dirname "$0")"

say() { printf '\n\033[1;33m==> %s\033[0m\n' "$*"; }
have() { command -v "$1" >/dev/null 2>&1; }
tex_ok() { have latexmk && have pdflatex; }

export PATH="$HOME/.local/bin:/Library/TeX/texbin:$PATH"

install_macos() {
    if ! xcode-select -p >/dev/null 2>&1; then
        say "Installo gli strumenti da riga di comando di Xcode (compilatore C++)"
        xcode-select --install || true
        echo "Completa l'installazione nella finestra che si è aperta, poi rilancia ./install.sh"
        exit 1
    fi
    if ! have brew; then
        say "Installo Homebrew"
        /bin/bash -c "$(curl -fsSL https://raw.githubusercontent.com/Homebrew/install/HEAD/install.sh)"
        eval "$( (/opt/homebrew/bin/brew || /usr/local/bin/brew) shellenv)"
    fi
    have cmake || { say "Installo CMake"; brew install cmake; }
    if ! tex_ok; then
        say "Installo TeX Live (MacTeX senza app grafiche: alcuni GB, ci vuole un po')"
        brew install --cask mactex-no-gui
    fi
}

install_linux() {
    local sudo=""
    [ "$(id -u)" -ne 0 ] && sudo="sudo"
    if have apt-get; then
        say "Installo compilatore, CMake e librerie grafiche/audio (apt)"
        $sudo apt-get update
        $sudo apt-get install -y build-essential cmake git curl \
            libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libgl1-mesa-dev libasound2-dev
        tex_ok || { say "Installo TeX Live"; $sudo apt-get install -y texlive-latex-extra texlive-science texlive-lang-italian latexmk; }
    elif have dnf; then
        say "Installo compilatore, CMake e librerie grafiche/audio (dnf)"
        $sudo dnf install -y gcc-c++ make cmake git curl \
            libX11-devel libXrandr-devel libXinerama-devel libXcursor-devel libXi-devel mesa-libGL-devel alsa-lib-devel
        tex_ok || { say "Installo TeX Live"; $sudo dnf install -y texlive-scheme-medium latexmk; }
    elif have pacman; then
        say "Installo compilatore, CMake e librerie grafiche/audio (pacman)"
        $sudo pacman -S --needed --noconfirm base-devel cmake git curl libx11 libxrandr libxinerama libxcursor libxi mesa alsa-lib
        tex_ok || { say "Installo TeX Live"; $sudo pacman -S --needed --noconfirm texlive-basic texlive-latex \
            texlive-latexrecommended texlive-latexextra texlive-mathscience texlive-langitalian texlive-binextra; }
    else
        echo "Gestore di pacchetti non riconosciuto. Installa a mano: compilatore C++, CMake, git,"
        echo "librerie di sviluppo X11/OpenGL/ALSA, TeX Live con latexmk. Poi rilancia ./install.sh"
        exit 1
    fi
}

case "$(uname -s)" in
    Darwin) install_macos ;;
    Linux) install_linux ;;
    *) echo "Sistema non supportato da questo script: su Windows usa install.bat"; exit 1 ;;
esac

if ! have claude; then
    say "Installo Claude Code"
    curl -fsSL https://claude.ai/install.sh | bash
fi

say "Compilo Studify (la prima volta scarica raylib e nlohmann/json)"
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release -j
ctest --test-dir build -C Release --output-on-failure

say "Riepilogo"
check() { if have "$1"; then printf '  \033[32mOK\033[0m  %s\n' "$2"; else printf '  \033[31mNO\033[0m  %s\n' "$2"; fi; }
check cmake "CMake"
check latexmk "TeX Live (latexmk)"
check pdflatex "TeX Live (pdflatex)"
check claude "Claude Code"
echo
echo "Per giocare: ./play.sh"
echo "Se non l'hai mai fatto, apri un terminale e lancia 'claude' una volta per fare il login."
