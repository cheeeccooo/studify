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
};

inline constexpr double kMasterMinMinutes = 30, kMasterMaxMinutes = 45;

std::optional<std::string> load_master_summary(const std::string& world_dir, const std::string& topic);
std::optional<MasterTest> load_master_test(const std::string& world_dir, const std::string& topic);
void discard_master_test(const std::string& world_dir, const std::string& topic); // la prossima volta un test nuovo
int master_step(const std::string& world_dir, const std::string& topic);
void set_master_step(const std::string& world_dir, const std::string& topic, int step);

// Gli esercizi da mostrare con la soluzione: uno per tipo. Di preferenza non essenziali, così quelli essenziali restano per
// il test; senza tipi, uno per capacità
std::vector<std::string> master_examples(const World& w, const WorldProgress& p, const std::string& topic);
// Il test dagli esercizi scelti: solo quelli che esistono, non oltre il tempo massimo, e se non basta si aggiungono i
// candidati nell'ordine di preferenza. I minuti a 5 a 5, i punti ai resti più grandi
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
