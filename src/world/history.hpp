#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

// Lo storico di un world: le stanze di esercizi e gli esami fatti, uno per file in <world>/history/<tipo>/, con
// esercizi, esiti, risposte date e tempi, da rivedere (e togliere) dal dettaglio del world. Togliere una scheda non
// cambia i progressi né il tempo studiato: quelli sono già contati.
namespace st {

inline constexpr const char* kHistoryRooms = "stanze";
inline constexpr const char* kHistoryExams = "esami";

struct HistoryEntry {
    std::string path; // il file .json
    std::string stamp; // AAAAMMGG-HHMMSS-mmm: anche il prefisso dei file allegati (PDF della prova finale)
    double t = 0;
    nlohmann::json data;
};

// Salva una scheda (record con "t") e ritorna il suo stamp; i file allegati si chiamano <stamp>_<nome>
std::string save_history(const std::string& world_dir, const std::string& kind, nlohmann::json record);
// Le schede di un tipo, dalla più recente; quelle nel cestino solo se richieste
std::vector<HistoryEntry> load_history(const std::string& world_dir, const std::string& kind, bool with_deleted = false);
// Toglie una scheda e i suoi allegati
void delete_history(const HistoryEntry& e);
// Dove vanno gli allegati di una scheda
std::string history_attachment(const HistoryEntry& e, const std::string& name);

// Le run di un world come le racconta il log (Debug > Gestisci run)
enum class RunState { Open, Completed, Lost, Abandoned, Left };
struct RunRoom {
    std::string id;
    bool deleted = false; // nel cestino
    double t = 0;
    int kind = -1; // RoomKind
    bool boss = false;
    bool interrupted = false; // non completata: la run è finita con la stanza aperta
    int from_page = 0, to_page = 0;
    int exercises = 0, correct = 0;
    bool master = false;  // il Test del Padrone
    bool review = false;  // un ripasso: una sessione di Ripassa, o una stanza di ripasso in una run
    std::string topic;    // sessioni e ripassi: l'argomento
    double grade = 0;
    double seconds = 0, score = 0;
};
struct RunRecord {
    uint64_t seed = 0;
    bool deleted = false;            // nel cestino: la run intera
    double started = 0, ended = 0;
    RunState state = RunState::Open; // Open: nessuna riga dice come è finita
    std::string reason;              // perché è persa
    int lap = 0;
    bool quick = false;
    bool topic_run = false;          // la run rapida su un argomento
    bool exam = false;               // la sfida al Demiurgo o all'Enigmista
    bool sessions = false;           // non è una run: le sessioni di studio del world, seed 0
    double grade = -1;               // il voto della sfida
    double score = 0;                // incassato o perso
    double study_seconds = 0;
    std::vector<RunRoom> rooms;
};
// Dalla più recente
std::vector<RunRecord> load_run_records(const std::string& log_path, const std::string& world_dir);

} // namespace st
