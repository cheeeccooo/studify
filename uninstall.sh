#!/usr/bin/env bash
# Disinstalla Studify (macOS e Linux). Chiede pezzo per pezzo cosa togliere e cosa tenere, riepiloga e solo
# dopo la conferma esegue. Dei programmi esterni propone di togliere solo ciò che ha installato Studify
# (annotato da install.sh in .installati), mai ciò che c'era già.
set -euo pipefail
cd "$(dirname "$0")"
ROOT=$PWD

say() { printf '\n\033[1;33m==> %s\033[0m\n' "$*"; }
ask() { # $1 domanda: s per sì, tutto il resto (anche solo Invio) per no
    local a=""
    printf '%s [s/N] ' "$1"
    read -r a || true
    case "$a" in s | S | si | Si | sì | Sì | y | Y | yes) return 0 ;; *) return 1 ;; esac
}
size() { du -shc "$@" 2>/dev/null | tail -n 1 | awk '{print $1}' || true; }
have() { command -v "$1" >/dev/null 2>&1; }
SUDO=""
[ "$(id -u)" -ne 0 ] && SUDO="sudo"

if pgrep -f "build/studify" >/dev/null 2>&1; then
    echo "Studify (o il Demiurgo da terminale) è aperto: chiudilo e rilancia ./uninstall.sh"
    exit 1
fi

# Le scelte: cosa togliere (descrizione, comando, riga di .installati da cancellare dopo) e cosa resta
remove_what=() remove_cmd=() remove_line=() keep_what=()
plan_remove() { remove_what+=("$1"); remove_cmd+=("$2"); remove_line+=("${3:-}"); }
plan_keep() { keep_what+=("$1"); }
q() { printf '%q' "$1"; }

# ---------------------------------------------------------------- programmi installati da Studify
say "Programmi che Studify ha installato"
homebrew_line="" homebrew_entry=""
if [ -s .installati ]; then
    # Prima si legge tutto: dentro il ciclo le domande leggono le risposte dalla tastiera
    lines=()
    while IFS= read -r line; do [ -n "$line" ] && lines+=("$line"); done <.installati
    for line in "${lines[@]}"; do
        kind=${line%%$'\t'*} args=${line#*$'\t'}
        case $kind in
            homebrew) homebrew_line=$args homebrew_entry=$line ;; # per ultimo: dopo Homebrew non si potrebbero togliere i suoi pacchetti
            brew)
                d="Con Homebrew: $args"
                if ask "  $d. Lo tolgo?"; then plan_remove "$d" "brew uninstall $args" "$line"; else plan_keep "$d"; fi ;;
            cask)
                d="TeX (BasicTeX), con tutti i pacchetti LaTeX"
                if ask "  $d. Lo tolgo?"; then plan_remove "$d" "brew uninstall --cask $args" "$line"; else plan_keep "$d"; fi ;;
            tlmgr)
                d="Pacchetti LaTeX aggiunti a TeX: $args"
                if ask "  $d. Li tolgo? (servono solo a Studify se il TeX lo usi per altro)"; then
                    plan_remove "$d" "if command -v tlmgr >/dev/null; then $SUDO tlmgr remove $args; fi" "$line"
                else plan_keep "$d"; fi ;;
            apt | dnf | pacman)
                d="Pacchetti di sistema ($kind): $args"
                case $kind in
                    apt) cmd="$SUDO apt-get remove -y $args" ;;
                    dnf) cmd="$SUDO dnf remove -y $args" ;;
                    pacman) cmd="$SUDO pacman -R --noconfirm $args" ;;
                esac
                if ask "  $d. Li tolgo? (attenzione se li usi anche per altro)"; then plan_remove "$d" "$cmd" "$line"; else plan_keep "$d"; fi ;;
            claude)
                d="Claude Code ($args)"
                if ask "  $d. Lo tolgo? (login e impostazioni in ~/.claude restano)"; then
                    plan_remove "$d" "rm -f $(q "$args"); rm -rf $(q "$HOME/.local/share/claude")" "$line"
                else plan_keep "$d"; fi ;;
        esac
    done
    if [ -n "$homebrew_line" ]; then
        d="Homebrew ($homebrew_line), con tutto ciò che ci hai installato, non solo per Studify"
        if ask "  $d. Lo tolgo?"; then
            plan_remove "$d" '/bin/bash -c "$(curl -fsSL https://raw.githubusercontent.com/Homebrew/install/HEAD/uninstall.sh)"' "$homebrew_entry"
        else plan_keep "$d"; fi
    fi
else
    echo "  Nessuno: compilatore, CMake, TeX, Poppler e Claude Code c'erano già prima di Studify (o li hai"
    echo "  installati prima che l'installer tenesse il conto). Non li tocco."
fi

# ---------------------------------------------------------------- Studify e i tuoi dati
say "Studify e i tuoi dati"
n_worlds=$(find worlds quick -mindepth 1 -maxdepth 1 -type d 2>/dev/null | wc -l | tr -d ' ' || true)
data=()
for d in worlds quick save; do [ -d "$d" ] && data+=("$d"); done
backup=""
if ask "  Tutta la cartella di Studify ($ROOT, $(size .)): codice, gioco compilato e dati. La cancello?"; then
    if [ "$n_worlds" != 0 ] || [ -d save ]; then
        backup="$HOME/Studify-dati-$(date +%Y-%m-%d)"
        if ask "  Prima metto da parte i tuoi world ($n_worlds) e il profilo in $backup?"; then
            plan_remove "I tuoi world e il profilo: spostati in $backup" "mkdir -p $(q "$backup") && mv ${data[*]} $(q "$backup")/"
        else
            backup=""
        fi
    fi
    plan_remove "Tutta la cartella di Studify ($ROOT)" "cd / && rm -rf $(q "$ROOT")"
else
    plan_keep "La cartella di Studify con il codice ($ROOT)"
    if [ -d build ]; then
        d="Il gioco compilato (build/, $(size build)): si rifà con ./install.sh"
        if ask "  $d. Lo cancello?"; then plan_remove "$d" "rm -rf $(q "$ROOT/build")"; else plan_keep "$d"; fi
    fi
    if [ "$n_worlds" != 0 ]; then
        d="I tuoi world e le partite rapide ($n_worlds, $(size worlds quick)): materiale copiato, progressi, lavoro del Demiurgo"
        if ask "  $d. Li cancello? (non si recuperano)"; then
            plan_remove "$d" "find $(q "$ROOT/worlds") $(q "$ROOT/quick") -mindepth 1 -maxdepth 1 ! -name .gitkeep -exec rm -rf {} + 2>/dev/null || true"
        else plan_keep "$d"; fi
    fi
    if [ -d save ]; then
        d="Profilo, statistiche, impostazioni e log (save/)"
        if ask "  $d. Li cancello? (non si recuperano)"; then plan_remove "$d" "rm -rf $(q "$ROOT/save")"; else plan_keep "$d"; fi
    fi
fi

# ---------------------------------------------------------------- riepilogo e conferma
say "Riepilogo"
if [ ${#remove_what[@]} = 0 ]; then
    echo "  Non hai scelto niente da togliere: non faccio nulla."
    exit 0
fi
echo "  Tolgo:"
for d in "${remove_what[@]}"; do echo "    - $d"; done
if [ ${#keep_what[@]} != 0 ]; then
    echo "  Tengo:"
    for d in "${keep_what[@]}"; do echo "    - $d"; done
fi
echo
if ! ask "Procedo?"; then
    echo "Non ho toccato niente."
    exit 0
fi

for i in "${!remove_cmd[@]}"; do
    say "${remove_what[$i]}"
    if bash -c "${remove_cmd[$i]}"; then
        # Tolto: non si ripropone la prossima volta
        if [ -n "${remove_line[$i]}" ] && [ -f "$ROOT/.installati" ]; then
            grep -vxF -- "${remove_line[$i]}" "$ROOT/.installati" >"$ROOT/.installati.tmp" || true
            mv "$ROOT/.installati.tmp" "$ROOT/.installati"
        fi
    else
        echo "  Non riuscito: lo puoi togliere a mano."
    fi
done
say "Fatto"
[ -n "$backup" ] && echo "I tuoi dati sono in $backup: per riprenderli, rimettili nella cartella di Studify."
exit 0
