#pragma once
#include <functional>
#include <string>

// L'installazione di Studify su macOS e Linux, fatta da Studify stesso quando si apre come Setup (su Windows la fa Inno
// Setup, installer/Studify.iss). Qui i file e le icone; la finestra è ui/setup, i programmi esterni
// installer/programmi.sh.
namespace st::install {

// Dov'è installato, che versione, e le icone messe: installazione.json nella cartella dei dati.
struct Record {
    std::string folder; // Studify.app sul Mac; la cartella con studify, data/, assets/... su Linux
    std::string version;
    bool desktop = true;
    bool menu = true;
};
// Ciò che c'è già (folder vuota: niente). Un'installazione buttata via a mano non conta.
Record installed();

// Ciò che si copia, dalla cartella dell'eseguibile che sta girando: l'app intera sul Mac, la cartella altrove.
std::string payload(const std::string& exe_dir);
std::string program(const std::string& folder);
// folder contiene Studify: solo allora si sostituisce o si cancella.
bool is_studify(const std::string& folder);
// Dove proporre di installare la prima volta, e la cartella vera di una scelta («/Applications» →
// «/Applications/Studify.app»).
std::string default_folder();
std::string folder_for(const std::string& chosen);
// Perché lì non si può installare, a parole; vuoto se si può.
std::string objection(const std::string& folder);

using Progress = std::function<void(double part)>;
// Copia source accanto a record.folder e solo alla fine la mette al posto di quella di prima: interrotta, resta com'era.
// Mette o toglie le icone, annota, e toglie l'installazione di prima se era altrove. Ritorna l'errore a parole.
std::string install(const std::string& source, const Record& record, const Progress& progress);
// Toglie Studify e le sue icone; i file di salvataggio solo con with_data.
std::string uninstall(bool with_data);

// "1.2.0" prima di "1.10.0": -1, 0, 1
int compare_versions(const std::string& a, const std::string& b);
// «mancano circa 20 secondi»: le stesse parole del Setup di Windows.
std::string in_words(int seconds);

// Studify aperto lo dice per tutta la sua vita (un nome su Windows, un lucchetto nella cartella dei dati altrove): il
// Setup così non lo tocca mentre si gioca.
void hold_open();
bool app_open();

} // namespace st::install
