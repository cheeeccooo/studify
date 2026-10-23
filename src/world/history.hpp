#pragma once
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
// Le schede di un tipo, dalla più recente
std::vector<HistoryEntry> load_history(const std::string& world_dir, const std::string& kind);
// Toglie una scheda e i suoi allegati
void delete_history(const HistoryEntry& e);
// Dove vanno gli allegati di una scheda
std::string history_attachment(const HistoryEntry& e, const std::string& name);

} // namespace st
