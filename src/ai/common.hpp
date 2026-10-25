#pragma once
// Funzioni di servizio comuni a Demiurgo, forgia e agente: file di testo e JSON della cartella del world, i prompt
// di data/demiurge/ con le loro variabili, l'orologio. Interne alla cartella ai/.
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

namespace st::ai {

// Secondi Unix adesso
double now_s();

// Un file JSON, se c'è ed è valido
std::optional<nlohmann::json> read_json(const std::filesystem::path& p);
// Scrive un JSON passando da un file temporaneo: un crash a metà scrittura non lascia un file rotto. Il testo UTF-8
// non valido (una lettera tagliata a metà) viene sostituito, non fa fallire la scrittura.
void write_json(const std::filesystem::path& p, const nlohmann::json& j);
// Un file di testo; "file mancante" se non c'è. Nei prompt {{NOTATION}} diventa il contenuto di notation.md accanto.
std::string read_text(const std::filesystem::path& p);
// Come read_text, ma vuoto se il file non c'è (log di LaTeX, uscite di programmi esterni)
std::string read_text_or_empty(const std::filesystem::path& p);
void write_text(const std::filesystem::path& p, const std::string& s);

// Variabili dei prompt: {{NOME}} -> valore
using PromptVars = std::vector<std::pair<std::string, std::string>>;
std::string fill(std::string text, const PromptVars& vars);
// Il prompt data/demiurge/<name>.md con le variabili riempite
std::string prompt_text(const std::string& root, const std::string& name, const PromptVars& vars);
// Gli schemi JSON delle risposte degli agenti (data/demiurge/schemas.json)
nlohmann::json load_schemas(const std::string& root);

// I primi n byte di s senza spezzare un carattere UTF-8, con "..." se tagliato
std::string clip(const std::string& s, size_t n);
// Le ultime n righe
std::string last_lines(const std::string& s, int n);
std::string lower(std::string s);
// Campi di un JSON scritto dal modello: stringa o numero, con il valore vuoto se mancano o sono di un altro tipo
std::string str(const nlohmann::json& j, const char* key);
int num(const nlohmann::json& j, const char* key);

} // namespace st::ai
