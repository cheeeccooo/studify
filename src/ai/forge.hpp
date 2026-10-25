#pragma once
#include <atomic>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include <nlohmann/json.hpp>

#include "core/run.hpp"
#include "core/settings.hpp"

// I lavori singoli che Claude fa su un world già costruito, ciascuno in un thread suo: la prova del boss finale
// (BossForge, in <world>/boss/), i lotti di esercizi AGGIUNTI per le lacune (<world>/generated/), le figure
// ridisegnate, le trascrizioni 1:1 delle soluzioni, le valutazioni delle conoscenze e la correzione dell'elaborato.
namespace st::ai {

struct ForgeStatus {
    bool running = false;
    bool ready = false;   // boss.json, prova.pdf e soluzioni.pdf pronti
    bool failed = false;
    std::string error;
    std::string step;     // cosa sta facendo, per l'interfaccia
    double waiting_until = 0;
};

// La prova già pronta, se c'è.
std::optional<FinalBoss> load_final_boss(const std::string& world_dir);
// Cancella la prova (per farne scrivere una nuova).
void discard_final_boss(const std::string& world_dir);
// Percorso di latexmk o pdflatex, cercando anche nelle cartelle standard di TeX Live.
std::string find_tex(const std::string& name);
// latexmk solo se funziona davvero: quello di MiKTeX senza Perl c'è ma non parte (allora si usa pdflatex)
std::string find_latexmk();
// Compila <dir>/<name>.tex in <dir>/<name>.pdf con pdflatex (due passate, senza fermarsi ai primi errori). Bloccante
bool compile_tex(const std::string& dir, const std::string& name);

// Ridisegna in TikZ la figura di un esercizio (tasto "genera grafico"). Bloccante: va chiamata in un thread.
// Il risultato resta in <world>/figures/<id>.pdf e le volte dopo viene solo riletto.
struct FigureResult {
    std::string pdf;
    std::string error;
};
FigureResult generate_figure(const std::string& root, const std::string& world_dir, const Settings& settings, bool quick,
                             const std::string& exercise_id, const std::string& source_pdf, int page, const float bbox[4],
                             const std::string& description);

// La soluzione originale di un esercizio trascritta 1:1 in LaTeX (per il tasto Originale dello svolgimento), una per
// parte. Resta in <world>/items/originali/<id>.json. Bloccante: va chiamata in un thread.
struct OriginalPart {
    std::string tex;    // la soluzione, 1:1 (vuota se nel testo questa parte non ce l'ha)
    std::string errata; // gli errori del testo, segnalati (vuoto se non ce ne sono)
    std::string brief;  // In breve: l'idea chiave della soluzione trascritta
};
struct OriginalResult {
    std::vector<OriginalPart> parts;
    std::string error;
};
std::optional<std::vector<OriginalPart>> load_original(const std::string& world_dir, const std::string& exercise_id);
OriginalResult transcribe_original(const std::string& root, const std::string& world_dir, const Settings& settings, bool quick,
                                   const std::string& exercise_id, const std::string& label, const std::vector<std::string>& part_texts,
                                   const std::string& solution_pdf, int first_page, int last_page);

// Corregge l'elaborato del boss finale (foto o PDF caricati dallo studente) e dà il voto in trentesimi.
// Bloccante: va chiamata in un thread. I file vengono copiati in <world>/boss/consegne/<data>/.
struct GradeResult {
    bool ok = false;
    double grade = 0;           // 0-30, dalla somma dei punti
    nlohmann::json exercises;   // [{label, points, max, comment}]
    std::string feedback;
    std::string error;
    bool limited = false;       // limite di utilizzo di Claude raggiunto
};
GradeResult grade_exam(const std::string& root, const std::string& world_dir, const Settings& settings, bool quick,
                       const std::string& prova_pdf, const std::string& soluzioni_pdf, const std::vector<std::string>& labels,
                       const std::vector<int>& points, const std::vector<std::string>& files);

// Valutazione delle conoscenze su un argomento (DESIGN.md §3.8): poche domande del Demiurgo per verificare che lo
// studente lo sappia. Resta in <world>/tests/<argomento>.json finché non la si fa; poi va in tests/fatte/ e la volta
// dopo se ne scrive una nuova, con domande diverse. Testi e soluzioni sono in LaTeX, disegnati dall'app con le formule.
struct PlacementQuestion {
    std::string text, capability, solution;
    bool vf = false, answer = false;
};
struct PlacementTest {
    bool ok = false;
    std::vector<PlacementQuestion> questions;
    std::string error;
    bool limited = false;
};
std::optional<PlacementTest> load_placement(const std::string& world_dir, const std::string& topic);
// Bloccante: va chiamata in un thread.
PlacementTest generate_placement(const std::string& root, const World& world, const Settings& settings, const std::string& topic);
// Valutazione fatta: si archivia, così la prossima è nuova
void archive_placement(const std::string& world_dir, const std::string& topic);
// L'esito di una valutazione (risposte, valutazioni delle aperte, punteggio, tempo), salvato nel suo file prima
// dell'archivio: lo storico la fa rivedere
void record_placement_result(const std::string& world_dir, const std::string& topic, const nlohmann::json& result);

// Cosa forgiare: la prova del Demiurgo, quella dell'Enigmista, o un lotto di esercizi AGGIUNTI
// per le lacune del world (in <world>/generated/, aggiunti a world.json).
enum class ForgeMode { Demiurge, Enigmista, Gaps };

class BossForge {
public:
    BossForge(std::string root, std::string world_dir, Settings settings, ForgeMode mode);
    ForgeMode mode() const { return mode_; }
    ~BossForge();
    BossForge(const BossForge&) = delete;
    BossForge& operator=(const BossForge&) = delete;

    void start();
    void stop();
    // Lacune: capacità su cui concentrarsi, al posto delle lacune del materiale: quelle che lo studente sbaglia, o
    // (new_topics) quelle di argomenti appena studiati che nel materiale non hanno esercizi da fare adesso.
    // allowed_topics: gli argomenti che gli esercizi possono richiedere (vuoto: tutti).
    void set_focus(std::vector<std::string> capabilities, bool new_topics = false, std::vector<std::string> allowed_topics = {}) {
        focus_ = std::move(capabilities);
        focus_new_ = new_topics;
        allowed_ = std::move(allowed_topics);
    }
    ForgeStatus status() const;
    const std::string& world_dir() const { return world_dir_; }

private:
    void run();
    void run_gaps();
    void set_step(const std::string& s);
    void fail(const std::string& e);
    // Chiama Claude con attesa sul limite di utilizzo e fino a 3 tentativi per gli altri errori
    std::optional<nlohmann::json> ask(struct AgentCall& c);
    bool compile(const std::string& name, std::string* log_tail);

    std::string root_, world_dir_, dir_;
    Settings settings_;
    ForgeMode mode_;
    bool enigmista_;
    std::vector<std::string> focus_;
    bool focus_new_ = false;
    std::vector<std::string> allowed_;
    mutable std::mutex mu_;
    ForgeStatus st_;
    std::atomic<bool> cancel_{false};
    std::thread thread_;
};

} // namespace st::ai
