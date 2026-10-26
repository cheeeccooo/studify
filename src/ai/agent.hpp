#pragma once
#include <atomic>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

// Una chiamata a Claude Code in modalità non interattiva, con risposta JSON validata da uno schema (o, per la chat,
// in testo libero). Gli agenti possono solo leggere (Read, Glob, Grep) e solo nelle cartelle indicate.
namespace st::ai {

struct AgentCall {
    std::string tag;                    // nome dei file di log della chiamata
    std::string prompt;
    nlohmann::json schema;              // JSON Schema dell'uscita
    std::string model;                  // vuoto = modello di default dell'utente
    std::vector<std::string> read_dirs; // cartelle leggibili oltre a work_dir
    std::string work_dir;
    double timeout_seconds = 20 * 60;
    // La chat: risposta in testo libero (senza schema) e conversazione che continua di chiamata in chiamata
    bool structured = true;      // false: niente --json-schema, la risposta è il testo in `text`
    bool persist = false;        // la sessione resta su disco (per riprenderla con resume_session)
    std::string resume_session;  // l'id della sessione da riprendere (vuoto: una nuova)
};

struct AgentResult {
    bool ok = false;
    nlohmann::json output;
    std::string error;
    double cost_usd = 0;
    double seconds = 0;
    bool limited = false; // limite di utilizzo dell'account raggiunto: non è un errore, si aspetta
    double reset_at = 0;  // quando il limite si azzera (secondi Unix), stimato dal messaggio
    std::string text;       // la risposta in testo (chiamate senza schema)
    std::string session_id; // la sessione di Claude Code, per continuare la conversazione
};

// Dal messaggio di Claude ("resets 7pm (Europe/Rome)", "resets Oct 20, 7:30pm") ricava l'istante del
// reset nell'ora locale. Se non si riconosce, now + 30 minuti.
double parse_reset_time(const std::string& message, double now);

AgentResult run_agent(const std::string& claude_command, const AgentCall& call, std::atomic<bool>* cancel);

// Verifica che Claude Code sia installato: ritorna la versione, o stringa vuota.
std::string claude_version(const std::string& claude_command);

// Claude Code legge le pagine dei PDF con `pdftoppm -jpeg`. Se pdftoppm manca o non sa produrre JPEG
// (quello di TeX Live su Windows), ogni PDF risulta "protetto da password" e il world esce vuoto.
// Ritorna il problema in italiano, o stringa vuota se è tutto a posto.
std::string pdf_render_problem();

} // namespace st::ai
