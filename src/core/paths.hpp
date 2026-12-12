#pragma once
#include <string>

#include <nlohmann/json.hpp>

// Dove stanno i dati di chi gioca. Non nella cartella del gioco, che si sostituisce a ogni aggiornamento, ma in quella
// che il sistema dà all'app:
//   macOS    ~/Library/Application Support/Studify
//   Windows  %APPDATA%\Studify
//   Linux    $XDG_DATA_HOME/studify, cioè di solito ~/.local/share/studify
// La variabile STUDIFY_DATA_DIR la sostituisce (prove, più profili sullo stesso computer).
//
// Dentro ci sono i tre file di salvataggio, come in Isaac: slot1/, slot2/, slot3/, ognuno indipendente, con save/
// (profilo, statistiche, impostazioni, log, run, chat), worlds/ e quick/. Accanto, slots.json ricorda l'ultimo usato.
namespace st {

constexpr int kSaveSlots = 3;

std::string user_data_dir();
std::string slot_dir(const std::string& data_dir, int slot); // slot da 1 a kSaveSlots
bool slot_is_empty(const std::string& slot_dir);             // nessun world, nessuna partita rapida, nessun profilo
int last_slot(const std::string& data_dir);                  // l'ultimo file aperto (1 se nessuno)
void set_last_slot(const std::string& data_dir, int slot);

// I percorsi assoluti salvati nei JSON (il log, il profilo, le chat si riferiscono ai world con il loro percorso) che
// cominciano con from_root/save, from_root/worlds o from_root/quick passano sotto to_root. Vale per i file .json e
// .jsonl dentro dir, in qualsiasi stile siano scritti (barre di Windows o no). Ritorna quanti file ha cambiato.
int rewrite_paths(const std::string& dir, const std::string& from_root, const std::string& to_root);
// Lo stesso dentro un valore JSON; true se ha cambiato qualcosa
bool rewrite_paths(nlohmann::json& j, const std::string& from_root, const std::string& to_root);

// Porta nel file 1 i dati delle versioni di prima, una volta sola:
// - fino alla V1.1 stavano nella cartella del progetto (old_root/save, worlds, quick): si copiano, e la vecchia
//   cartella resta com'era;
// - per un momento sono stati direttamente in data_dir/save, worlds, quick: si spostano.
// Ritorna una riga che dice cosa ha fatto (vuota se niente); in error il motivo se non ci è riuscito.
std::string migrate_data_layout(const std::string& old_root, const std::string& data_dir, std::string* error = nullptr);

} // namespace st
