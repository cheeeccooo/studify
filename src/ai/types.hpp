#pragma once
#include <atomic>
#include <functional>
#include <set>
#include <string>

#include <nlohmann/json.hpp>

#include "core/settings.hpp"
#include "world/world.hpp"

// I tipi di esercizio di un world (DESIGN.md §14.1): il Demiurgo dà a ogni esercizio un tipo e il suo argomento principale,
// a lotti con i sub-agenti. Il lavoro fatto resta in demiurge/types.json: si riprende da lì, e dopo un altro assemblaggio
// servono solo gli esercizi nuovi.
namespace st::ai {

struct TypesResult {
    bool ok = false;
    bool limited = false;
    std::string error;
    int exercises = 0, types = 0;
};

int exercises_without_type(const World& w);
TypesResult assign_exercise_types(const std::string& root, const std::string& world_dir, const Settings& settings,
                                  const std::function<void(const std::string&)>& log = {}, std::atomic<bool>* cancel = nullptr);
// Scrive tipi e assegnazioni in world.json, dal lavoro fatto. Senza chiamate: serve anche dopo un assemblaggio
void write_exercise_types(nlohmann::json& world, const nlohmann::json& work);
// Completa il set essenziale: almeno un esercizio per ogni tipo, poi almeno uno per ogni capacità che resta scoperta.
// Ritorna quanti ne ha aggiunti; non toglie niente
int complete_essential_set(nlohmann::json& world);
// Dalla risposta di chi riunisce i tipi: nome originale -> tipo. Solo i nomi che esistono
nlohmann::json merge_map(const nlohmann::json& output, const std::set<std::string>& names);

} // namespace st::ai
