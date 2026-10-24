#pragma once
// Le parti native di macOS (src/ui/macos.mm). Altrove non esistono: chi le usa controlla __APPLE__.
#include <string>
#include <vector>

namespace sapp::macos {

// Il pannello di sistema per scegliere file o una cartella, modale sulla finestra dell'app: si apre subito, sullo
// stesso desktop, sopra l'app, e finché è aperto l'app non risponde. Vuoto se annullato. Va chiamato dal thread grafico.
std::vector<std::string> pick_paths(void* window, bool folder, bool exam);

// Schermo intero "da finestra": la finestra riempie lo schermo (senza barra del titolo) ma resta una finestra normale,
// così Stage Manager e Mission Control la gestiscono come le altre. off: torna com'era.
void fill_screen(void* window, bool on);

} // namespace sapp::macos
