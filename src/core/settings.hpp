#pragma once
#include <algorithm>
#include <string>

namespace st {

// Le finestre di pranzo e cena, in minuti dalla mezzanotte (ora locale), a passi di mezz'ora (DESIGN.md §8.3)
struct MealWindows {
    int lunch_from = 11 * 60, lunch_to = 16 * 60;
    int dinner_from = 19 * 60, dinner_to = 22 * 60;
};
// Ogni finestra finisce dopo il suo inizio e la cena comincia dopo la fine del pranzo: riporta i valori fuori regola
inline MealWindows valid_meal_windows(MealWindows m) {
    auto half = [](int v, int lo, int hi) { return std::clamp((v + 15) / 30 * 30, lo, hi); };
    m.lunch_from = half(m.lunch_from, 0, 24 * 60 - 60);
    m.lunch_to = half(m.lunch_to, m.lunch_from + 30, 24 * 60 - 30);
    m.dinner_from = half(m.dinner_from, m.lunch_to, 24 * 60 - 30);
    m.dinner_to = half(m.dinner_to, m.dinner_from + 30, 24 * 60);
    return m;
}

// Impostazioni dell'app (save/settings.json).
struct Settings {
    float volume = 0.8f;
    bool fullscreen = false;
    std::string claude_command = "claude"; // nome nel PATH o percorso completo
    // Il Demiurgo orchestra: ragiona con il modello forte e distribuisce il lavoro a sub-agenti veloci.
    std::string model_think = "opus";   // orchestratore: piano della libreria, programma, verifica
    std::string model_bulk = "sonnet";  // sub-agenti che indicizzano pagine ed esercizi
    std::string model_fast = "haiku";   // sub-agenti di ricognizione: classificano i file
    int parallel_jobs = 6;              // sub-agenti in parallelo
    bool debug = false;                 // tasti per saltare le attese (per provare il gioco)
    bool pdf_spread = false;            // PDF in vista doppia: due pagine affiancate
    int awake_hours = 16;               // ore da sveglio in un giorno: il tempo che lo studio si divide con lo svago
    MealWindows meals;                  // orari di pranzo e cena
};

} // namespace st
