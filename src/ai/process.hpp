#pragma once
#include <atomic>
#include <string>
#include <vector>

// Avvio di processi esterni senza passare da una shell: niente problemi di quoting tra sh e cmd.exe.
namespace st::proc {

struct Result {
    bool started = false;
    bool cancelled = false;
    int exit_code = -1;
    std::string error;
};

// Cerca un eseguibile nel PATH e nelle cartelle dove gli installer di Claude Code lo mettono.
// Ritorna il percorso completo, o stringa vuota. Un percorso già completo viene solo verificato.
std::string find_executable(const std::string& name);

// Esegue argv[0] (percorso completo) e aspetta che finisca. stdin da file (vuoto = nessun input),
// stdout e stderr su file. Se *cancel diventa true il processo viene terminato.
Result run(const std::vector<std::string>& argv, const std::string& cwd, const std::string& stdin_path,
           const std::string& stdout_path, const std::string& stderr_path, std::atomic<bool>* cancel = nullptr,
           double timeout_seconds = 0);

// L'app si chiude: ogni processo avviato con run (Claude, pdflatex, finestre di sistema) si termina subito, così i
// lavori in sottofondo non la tengono aperta
void request_quit();

// Apre un file con l'applicazione predefinita del sistema (PDF -> lettore PDF), senza aspettare.
void open_with_system(const std::string& path);

// Finestra di sistema per scegliere una cartella o più file (Esplora file, Finder, zenity/kdialog).
// Blocca finché l'utente non sceglie: va chiamata fuori dal thread grafico. Vuoto se annullata.
// exam: foto o PDF dello svolgimento. cancel: chiude la finestra (si è usciti dalla consegna o dall'app)
std::vector<std::string> pick_paths(bool folder, bool exam = false, std::atomic<bool>* cancel = nullptr);

} // namespace st::proc
