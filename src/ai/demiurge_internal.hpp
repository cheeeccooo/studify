#pragma once
// Quello che i tre file del Demiurgo (demiurge.cpp, demiurge_world.cpp, demiurge_update.cpp) si passano tra loro:
// costanti del lavoro a lotti, lettura dei file in <world>/demiurge/, riconoscimento del materiale. Interno.
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace st::ai {

constexpr int kSurveyBatch = 8;     // file per sub-agente di ricognizione
constexpr int kMaxPagesPerTask = 20;
constexpr int kMaxExercisePages = 25;
constexpr int kMaxExerciseFiles = 4;
constexpr int kShapePages = 5;      // pagine di teoria per blocco della plasmatura
constexpr int kShapePaperPages = 15; // pagine stampate per blocco di un libro di carta (le pagine non si leggono: si va per sezione)

// File che il Demiurgo sa leggere: PDF, testo, LaTeX, Markdown e foto
bool is_image(const std::filesystem::path& p);
bool is_material(const std::filesystem::path& p);
// Orientamento EXIF di un JPEG (1 normale, 3 capovolto, 6 ruotato di 90° in senso orario, 8 antiorario)
int exif_orientation(const std::filesystem::path& p);
// Un percorso relativo scritto dal modello, ripulito: resta dentro la libreria
std::string sanitize_rel(const std::string& in);
// Il file di lock di un Demiurgo al lavoro (un altro processo lo vede con busy_elsewhere)
std::filesystem::path lock_path(const std::string& world_dir);

// Pagine di teoria indicizzate (file in libreria come teoria), nell'ordine di lettura del piano
std::vector<nlohmann::json> theory_pages(const std::filesystem::path& demiurge_dir);
// Esercizi plasmati dall'Enigmista (demiurge/shape/): quelli rivisti, o quelli scritti se la revisione manca
nlohmann::json load_crafted(const std::filesystem::path& demiurge_dir);
// I task dell'orchestratore ripuliti (file sconosciuti, pagine oltre la fine), più quelli che servono a coprire ogni
// pagina di teoria e ogni file di esercizi o d'esame. role: i file da coprire (id -> ruolo).
nlohmann::json complete_tasks(const nlohmann::json& model_tasks, const std::map<std::string, std::string>& role,
                              const std::map<std::string, std::string>& solutions_of, const std::vector<std::string>& theory,
                              const std::function<int(const std::string&)>& pages_of, int* added);

} // namespace st::ai
