#pragma once
// Le parti native di macOS (src/ui/macos.mm). Altrove non esistono: chi le usa controlla __APPLE__.
#include <string>
#include <vector>

#include "ai/process.hpp"

namespace sapp::macos {

// Il pannello di sistema per scegliere file o una cartella, modale sulla finestra dell'app: si apre subito, sullo
// stesso desktop, sopra l'app, e finché è aperto l'app non risponde. Vuoto se annullato. Va chiamato dal thread grafico.
std::vector<std::string> pick_paths(void* window, bool folder, st::proc::Pick kind);

// Lo schermo intero di macOS: l'app su un desktop suo, tra cui si passa scorrendo con le dita (Mission Control).
// off: torna in finestra.
void fullscreen(void* window, bool on);
// Se la finestra è a schermo intero adesso (anche entrata o uscita con il tasto verde)
bool is_fullscreen(void* window);

// Davanti al Mac non c'è nessuno che veda l'app: computer in stop (o che ci sta andando), schermo spento (coperchio
// chiuso, anche se il sistema resta sveglio in sottofondo) o bloccato
bool screen_away();

} // namespace sapp::macos
