#pragma once
#include <atomic>
#include <string>

// Esportare e importare in un file .zip un intero file di salvataggio (uno dei tre slot) o un solo world (o partita
// rapida), con tutto dentro: materiale, trascrizioni, storico, progressi, lavoro del Demiurgo. Lo zip si apre con
// qualsiasi programma; in cima ha studify.json, che dice cos'è e da dove viene, così i percorsi salvati nei JSON si
// riportano alla cartella in cui si importa (anche da Windows a macOS e viceversa).
namespace st {

// Quanti file sono stati scritti o letti, per la barra di avanzamento
struct ArchiveProgress {
    std::atomic<int> done{0}, total{0};
};

enum class ArchiveKind { Unknown, Slot, World, Quick };

struct ArchiveInfo {
    ArchiveKind kind = ArchiveKind::Unknown;
    std::string name;   // il nome del world (vuoto per un file di salvataggio)
    std::string folder; // la cartella del world, dentro worlds/ o quick/
    std::string root;   // la cartella del file di salvataggio da cui viene, sul computer di chi l'ha esportato
    std::string app;    // la versione di Studify che l'ha esportato
    double exported = 0;
};

// Il manifest di uno zip; kind Unknown (e error) se non è un archivio di Studify
ArchiveInfo read_archive(const std::string& zip_path, std::string* error);

// Tutto il file di salvataggio: save/, worlds/, quick/
bool export_slot(const std::string& slot_dir, const std::string& zip_path, const std::string& app_version,
                 ArchiveProgress* progress, std::string* error);
// Sostituisce il contenuto di slot_dir con quello dell'archivio. Si estrae accanto e si scambia solo alla fine: se
// qualcosa va storto il file resta com'era
bool import_slot(const std::string& zip_path, const std::string& slot_dir, ArchiveProgress* progress, std::string* error);

// Un world o una partita rapida, con le righe del log che lo riguardano (stanze, run, sessioni: ritmo e inflazione)
bool export_world(const std::string& world_dir, const std::string& log_path, const std::string& app_version,
                  const std::string& zip_path, ArchiveProgress* progress, std::string* error);
// Lo mette in slot_dir/worlds (o quick). Se c'è già una cartella con quel nome: senza as_copy non fa niente e ritorna
// vuoto con error "exists"; con as_copy lo importa accanto, con " (copia)" nel nome e senza righe del log (le run
// avrebbero gli stessi seed dell'originale, e togliendo un world si toglierebbero anche quelle dell'altro). Se la
// cartella non c'è, as_copy non cambia niente.
// Ritorna la cartella del world importato.
std::string import_world(const std::string& zip_path, const std::string& slot_dir, const std::string& log_path, bool as_copy,
                         ArchiveProgress* progress, std::string* error);

// Un nome di file senza caratteri vietati: "Analisi Vettoriale" -> "Analisi Vettoriale", "a/b:c" -> "a b c"
std::string safe_file_name(const std::string& name);
// La cartella Download dell'utente (o la home se non c'è), dove vanno gli export
std::string downloads_dir();
// dir/name.zip, o dir/name (2).zip se c'è già, e così via
std::string unused_path(const std::string& dir, const std::string& name, const std::string& ext);

} // namespace st
