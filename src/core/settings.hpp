#pragma once
#include <string>

namespace st {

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
    bool auto_rate = true;              // tasso di cambio del meta shop calcolato dall'inflazione
    bool debug = false;                 // tasti per saltare le attese (per provare il gioco)
    bool pdf_spread = false;            // PDF in vista doppia: due pagine affiancate
    int awake_hours = 16;               // ore da sveglio in un giorno: il tempo che lo studio si divide con lo svago
};

} // namespace st
