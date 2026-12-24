#pragma once
#include <string>
#include <vector>

// Studify aperto come Setup, su macOS e Linux: installa, aggiorna, ripara o disinstalla sé stesso, e installa i
// programmi che mancano. Le pagine sono quelle del Setup di Windows (installer/Studify.iss): chi ne cambia una cambia
// anche l'altra. I file li mette core/install, i programmi installer/programmi.sh.
namespace sapp {

// Glielo si chiede con --setup, o è l'app «Installa Studify» del Mac.
bool setup_asked(const std::vector<std::string>& args);
// La finestra, o senza finestre (CI, script):
// --setup --senza-finestre [--cartella D] [--programmi "git tex"] [--disinstalla]. Ritorna il codice d'uscita.
int setup_main(const std::vector<std::string>& args, const std::string& root);

} // namespace sapp
