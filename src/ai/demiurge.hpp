#pragma once
#include <atomic>
#include <filesystem>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/settings.hpp"

// Il Demiurgo (DESIGN.md §14): l'orchestratore che costruisce un world dal materiale di un corso.
// Ragiona con il modello forte nelle fasi di decisione e distribuisce il lavoro di massa a
// sub-agenti veloci, in parallelo. Ogni unità di lavoro salva il suo risultato in
// worlds/<id>/demiurge/, quindi il lavoro riprende da dove si era fermato.
namespace st::ai {

// Modifiche chieste dalle impostazioni di un world già costruito: materiale da aggiungere, esame cambiato.
// Il Demiurgo le applica in un giro di aggiornamento, senza rifare il world da capo.
struct WorldUpdate {
    int round = 0;
    std::vector<std::string> material; // file e cartelle da aggiungere (percorsi assoluti)
    bool done = false;
    double at = 0;
};

struct WorldMeta {
    std::string name;
    std::string material_dir; // cartella originale: non viene mai modificata
    std::vector<std::string> material_files; // se scelti uno per uno: solo questi (material_dir = cartella comune)
    bool quick = false;       // partita rapida: la costruisce l'Enigmista
    std::string exam_date;    // AAAA-MM-GG o vuota
    std::string exam_type;
    int cfu = 0;
    int target_grade = 0;
    double created = 0;
    std::vector<WorldUpdate> updates;
};

std::string slugify(const std::string& name);
// Chi costruisce: il Demiurgo per i world, l'Enigmista per le partite rapide (che sono run, non world)
std::string agent_name(bool quick, bool capital = true); // "Il Demiurgo" / "L'Enigmista"
// Scrive dir/name.tex: blocchi LaTeX (solo il corpo), uno per domanda o soluzione, in un documento standalone che
// si compila anche a mano. L'app non lo compila: legge i blocchi e li disegna con le formule.
bool write_latex_blocks(const std::filesystem::path& dir, const std::string& name, const std::vector<std::string>& blocks);
// Chi è l'agente e in cosa differisce dall'altro (data/demiurge/identity_*.md), da mettere in testa ai prompt
std::string agent_identity(const std::string& root, bool quick, const std::string& subject);
// Crea worlds/<slug>/demiurge/meta.json. Ritorna la cartella del world, o "" con *error.
std::string create_world(const std::string& worlds_root, const WorldMeta& meta, std::string* error);
std::optional<WorldMeta> load_meta(const std::string& world_dir);
// Riscrive meta.json (nome, esame, aggiornamenti) e porta nome ed esame anche in world.json, se c'è.
bool save_meta(const std::string& world_dir, const WorldMeta& meta, std::string* error);
// Il primo giro di aggiornamento non ancora applicato
std::optional<WorldUpdate> pending_update(const std::string& world_dir);
bool world_built(const std::string& world_dir); // world.json presente
// Un altro processo (un'altra finestra, il comando da terminale) sta già costruendo questo world.
bool busy_elsewhere(const std::string& world_dir);

// Shape: nelle partite rapide di sola teoria l'Enigmista plasma esercizi e domande di comprensione sulle pagine
enum class Phase { Survey, Plan, Program, Index, Transcribe, Shape, Verify, Assemble, Types, Done };
const char* phase_name(Phase p);
// File che il Demiurgo sa usare come materiale: PDF, testo, LaTeX, Markdown e foto (jpg, png, heic)
bool is_material_path(const std::string& path);

struct Status {
    bool running = false;
    bool finished = false;
    bool failed = false;
    Phase phase = Phase::Survey;
    int done = 0;  // unità completate nella fase corrente
    int total = 0;
    int active = 0; // sub-agenti al lavoro in questo momento
    double cost_usd = 0; // costo indicativo (equivalente API) di tutte le chiamate
    double waiting_until = 0; // >0: limite di utilizzo raggiunto, in pausa fino a quest'istante
    std::string error;
    std::vector<std::string> log; // ultime righe
};

// Blocchi di pagine per la plasmatura: pages = (file, argomento) di ogni pagina di teoria, in ordine di lettura.
// Argomenti interi finché ci stanno in max_pages pagine; un argomento più lungo si spezza in parti uguali; un
// cambio di file chiude il blocco. Ritorna gli indici delle pagine di ogni blocco.
std::vector<std::vector<int>> shape_units(const std::vector<std::pair<std::string, std::string>>& pages, int max_pages);

// Stato salvato su disco, leggibile anche senza un Demiurgo in esecuzione.
Status load_status(const std::string& world_dir);

// Quanto manca alla fine della costruzione, da 0 a 1: le fasi pesano per la loro durata tipica
double build_progress(const Status& s);
// Cosa ha prodotto ogni fase già fatta ("98 file", "23 argomenti e 47 capacità", ...), letto dai file del Demiurgo
std::map<Phase, std::string> phase_results(const std::string& world_dir);

class Demiurge {
public:
    Demiurge(std::string root, std::string world_dir, Settings settings);
    ~Demiurge();
    Demiurge(const Demiurge&) = delete;
    Demiurge& operator=(const Demiurge&) = delete;

    // ignore_wait: riparte subito anche se un limite di utilizzo salvato chiederebbe di aspettare
    // (per esempio dopo il login con un altro account)
    void start(bool ignore_wait = false);
    void stop(); // interrompe i sub-agenti e aspetta
    Status status() const;
    const std::string& world_dir() const { return world_dir_; }

private:
    void run();
    bool survey();
    // Ricognizione dei file indicati (id di files_), a lotti; poi riscrive inventory.json con tutti i file
    bool survey_files(const std::vector<std::string>& ids, const std::string& prefix);
    void write_inventory();
    // Foto di materiale di carta: le classifica, le raggruppa per libro e tipo e ne fa un PDF per gruppo, che
    // prende il posto delle foto tra i file. note: percorso del PDF -> descrizione per la ricognizione.
    bool photos(std::vector<std::string>& paths, const std::filesystem::path& pdir, const std::string& prefix);
    // I suoi passi: le foto copiate in pdir/img con nomi semplici (le HEIC diventano JPEG), i sub-agenti che le
    // riconoscono (libro, tipo, pagina stampata, in pdir/sort/), un PDF per gruppo compilato con pdflatex
    std::vector<std::pair<std::string, std::filesystem::path>> copy_photos(const std::vector<std::string>& images,
                                                                           const std::filesystem::path& pdir);
    bool classify_photos(const std::vector<std::pair<std::string, std::filesystem::path>>& imgs, const std::filesystem::path& pdir,
                         const std::string& prefix);
    bool group_photos(const std::vector<std::pair<std::string, std::filesystem::path>>& imgs, const std::filesystem::path& pdir,
                      nlohmann::json* groups);
    std::map<std::string, std::string> photo_notes() const;
    bool plan();
    bool program();
    bool index();
    // Esercizi in scope da tutti gli indici, con gli id definitivi (items.json). Quelli già raccolti tengono il
    // loro id: i nuovi si aggiungono in coda.
    bool collect();
    // Sub-agenti: esercizi riscritti in parti per l'interfaccia (only: solo questi id)
    bool transcribe(const std::set<std::string>* only = nullptr, const std::string& prefix = "");
    // Partita rapida di sola teoria: l'Enigmista plasma esercizi e domande di comprensione sulle pagine non ancora
    // plasmate (demiurge/shape/), a blocchi; un secondo sub-agente li risolve da capo e corregge gli errori.
    bool shape(const std::string& prefix = "");
    bool verify();
    bool assemble();
    bool exercise_types();
    // Giro di aggiornamento: integra il materiale nuovo (ricognizione, piano, indici, trascrizioni dei soli file
    // nuovi), poi rifà la verifica generale, che tiene conto anche dell'esame, e riassembla il world.
    bool update(const WorldUpdate& u);
    bool add_material(const WorldUpdate& u, const std::filesystem::path& udir, const std::string& prefix);
    bool integrate(const std::filesystem::path& udir, const std::string& prefix, const std::vector<std::string>& new_ids);

    // Chiama un agente con fino a 3 tentativi; salva l'uscita in out_path. false se fallisce.
    // Variabili comuni ai prompt: materia, chi lavora (Demiurgo o Enigmista), regole di scope
    std::vector<std::pair<std::string, std::string>> vars(std::vector<std::pair<std::string, std::string>> extra) const;
    // Scrive le parti trascritte in items/testi.tex e items/soluzioni.tex, un blocco per parte; segna in ogni esercizio
    // quale blocco è di ogni parte
    void write_items(nlohmann::json& exercises, const std::map<std::string, nlohmann::json>& transcriptions);
    bool call(const std::string& tag, const std::string& template_name, const std::string& schema_name,
              const std::vector<std::pair<std::string, std::string>>& vars, const std::string& model,
              const std::string& out_path);
    // Esegue i lavori in parallelo (al massimo settings_.parallel_jobs). false se qualcuno fallisce.
    bool parallel(std::vector<std::function<bool()>> jobs);

    void set_phase(Phase p, int total);
    void progress();
    void add_cost(double c);
    void log(const std::string& line);
    void fail(const std::string& error);
    // Limite di utilizzo: tutti i sub-agenti si fermano fino al reset. false se fermato nel frattempo.
    void hit_limit(double reset_at);
    bool wait_for_limit();
    void save_status();
    bool cancelled() const { return cancel_; }

    std::string root_;
    std::string world_dir_;
    std::string dir_; // world_dir/demiurge
    Settings settings_;
    WorldMeta meta_;
    nlohmann::json schemas_;

    // file id -> percorso assoluto nella cartella originale
    std::vector<std::pair<std::string, std::string>> files_;

    mutable std::mutex mu_;
    Status st_;
    std::atomic<bool> cancel_{false};
    std::atomic<double> limit_until_{0};
    std::thread thread_;
    std::thread heartbeat_; // aggiorna demiurge/lock finché il Demiurgo lavora
};

} // namespace st::ai
