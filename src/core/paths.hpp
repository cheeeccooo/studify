#pragma once
#include <string>

// Dove stanno i dati di chi gioca: profilo, impostazioni, log, chat (save/), i world (worlds/) e le partite rapide
// (quick/). Non stanno nella cartella del gioco, che si sostituisce a ogni aggiornamento, ma in quella che il sistema dà
// all'app:
//   macOS    ~/Library/Application Support/Studify
//   Windows  %APPDATA%\Studify
//   Linux    $XDG_DATA_HOME/studify, cioè di solito ~/.local/share/studify
// La variabile STUDIFY_DATA_DIR la sostituisce (prove, più profili sullo stesso computer).
namespace st {

std::string user_data_dir();

// Fino alla V1.1 i dati stavano nella cartella del progetto (<old_root>/save, worlds, quick). Se data_dir è vuota e
// old_root ha dei dati, li copia in data_dir e riscrive i percorsi assoluti salvati nei file JSON (il log, il profilo e
// i world si riferiscono ai world con il loro percorso). La vecchia cartella non si tocca. Ritorna true se ha copiato;
// in error il motivo se non ci è riuscito (data_dir resta com'era).
bool migrate_legacy_data(const std::string& old_root, const std::string& data_dir, std::string* error = nullptr);

} // namespace st
