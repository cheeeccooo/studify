#pragma once
#include <atomic>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "core/settings.hpp"
#include "world/world.hpp"

// Il Test del Padrone e Completa ora (DESIGN.md §3.6). In <world>/master/<argomento>/ restano il sunto, il test pronto e
// a che schermata si è arrivati: si riprende da lì se l'app si chiude.
namespace st::ai {

struct MasterTest {
    std::vector<std::string> exercises;
    std::vector<int> points; // 30 in tutto, in proporzione ai minuti
    double minutes = 0;
    std::vector<std::string> examples; // da mostrare con la soluzione prima del test, uno per tipo
    std::vector<std::string> missing_kinds; // tipi senza esercizi essenziali rimasti per il test: vanno scritti
};

std::optional<std::string> load_master_summary(const std::string& world_dir, const std::string& topic);
bool has_master_summary(const std::string& world_dir, const std::string& topic); // senza leggerlo: per i tasti
// Gli esercizi mostrati con la soluzione, che restano anche dopo il test (per CONSULTA SUNTO); vuoto se non ci sono
std::vector<std::string> load_master_examples(const std::string& world_dir, const std::string& topic);
std::optional<MasterTest> load_master_test(const std::string& world_dir, const std::string& topic);
void discard_master_test(const std::string& world_dir, const std::string& topic); // la prossima volta un test nuovo
int master_step(const std::string& world_dir, const std::string& topic);
void set_master_step(const std::string& world_dir, const std::string& topic, int step);

// I tipi di un argomento, nell'ordine del world; senza tipi, le sue capacità
std::vector<std::string> master_kinds(const World& w, const std::string& topic);
// Il tipo (o la capacità, senza tipi) per cui un esercizio vale nell'argomento; vuoto se non ne copre nessuno
std::string master_kind(const World& w, const Exercise& e, const std::string& topic);
// Gli esercizi da mostrare con la soluzione, solo dal set essenziale: uno per tipo e, se i tipi sono meno di
// kMinExamples, un secondo per tipo (se nel tipo ne resta uno per il test) finché non se ne hanno kMinExamples. Prima
// quelli scelti dal Padrone, poi i più brevi con il testo trascritto
inline constexpr size_t kMinExamples = 4;
std::vector<std::string> master_examples(const World& w, const WorldProgress& p, const std::string& topic, const std::vector<std::string>& picks = {});
// Il test dagli esercizi scelti: solo il set essenziale non mostrato negli esempi e gli esercizi scritti apposta; per ogni
// tipo che manca il preferito, e se non ce n'è il tipo finisce in missing_kinds. Nessun limite di durata. I minuti a 5 a
// 5, i punti ai resti più grandi (almeno uno a esercizio)
MasterTest fit_master_test(const World& w, const WorldProgress& p, const std::string& topic, const std::vector<std::string>& picks,
                           const std::vector<std::string>& examples);
// 1 essenziale mai fatto, 2 non essenziale mai fatto, 3 sbagliato, 4 già giusto o già mostrato
int master_level(const WorldProgress& p, const Exercise& e, const std::vector<std::string>& examples);

struct MasterResult {
    bool ok = false;
    bool limited = false;
    bool world_changed = false; // il Demiurgo ha aggiunto esercizi: world.json è cambiato
    std::string error;
};
// Scrive ciò che manca, in sottofondo: il sunto (se richiesto), poi il test
MasterResult prepare_master(const std::string& root, const std::string& world_dir, const WorldProgress& progress, const Settings& settings,
                            const std::string& topic, bool want_summary, std::atomic<bool>* cancel = nullptr);

} // namespace st::ai
