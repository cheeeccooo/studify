#pragma once
#include <array>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace st {

struct Page {
    std::string source;       // relativo alla cartella del world (library/...) o nome libero
    int page = 0;             // indice fisico nel PDF
    std::string topic;
    int difficulty = 3;       // 1..5
    double est_minutes = 5.0; // stima del Demiurgo (o scritta a mano)
    std::vector<std::string> capabilities;
    std::string summary;
};

struct Capability {
    std::string id;
    std::string topic;
    std::string text;
};

// Una domanda di un esercizio trascritto: vero/falso o aperta. q e s sono le pagine (indice 0) di
// items/testi.pdf e items/soluzioni.pdf dove stanno domanda e soluzione.
struct ExercisePart {
    bool vf = false;
    bool answer = false; // per i vero/falso
    int q = -1, s = -1;
    bool generated = false; // soluzione scritta dall'AI
};

// Esercizio o quesito d'esame indicizzato dal Demiurgo (usato dalle stanze di esercizi, tappa 6).
struct Exercise {
    std::string id;
    std::string source;
    int page = 0;
    int end_page = 0;
    std::string label;
    std::string kind; // "esercizio" | "quesito_esame"
    std::string statement;
    std::vector<std::string> requires_;
    std::vector<std::string> capabilities;
    int difficulty = 3;
    double est_minutes = 10;
    std::string solution_source;
    int solution_page = 0;
    int solution_end_page = 0; // 0: sconosciuta
    bool generated = false; // AGGIUNTO dal Demiurgo: non conta per platino e Dead God
    bool core = false;      // nel set essenziale scelto dal Demiurgo o dall'Enigmista: serve per il platino
    // Trascrizione per l'interfaccia (vuota: si fa sul PDF originale)
    int intro = -1;
    std::vector<ExercisePart> parts;
    int figure_page = 0; // pagina fisica della figura nel PDF originale (0: nessuna)
    float figure_bbox[4] = {0, 0, 0, 0};
    std::string figure_desc;
    bool transcribed() const { return !parts.empty(); }
};

// File della libreria ordinata dal Demiurgo
struct LibraryFile {
    std::string path; // relativo al world (library/...)
    std::string title;
    std::string role; // teoria, esercizi, esame, soluzioni, formulario, programma, altro
    std::string original;
};

struct Topic {
    std::string id;
    std::string title;
    std::vector<std::string> requires_;
};

struct Exam {
    std::string date;
    int cfu = 0;
    int target_grade = 0;
    std::string type;
};

struct World {
    std::string name;
    std::string dir;
    Exam exam;
    std::vector<Topic> topics;
    std::vector<Capability> capabilities;
    std::vector<Page> pages; // in ordine di lettura
    std::vector<Exercise> exercises;
    std::vector<LibraryFile> library;
    std::string items_pdf, solutions_pdf; // trascrizioni compilate (relative al world)
    bool quick = false;
    std::string report;      // riepilogo del Demiurgo
    bool by_demiurge = false;

    // Percorso assoluto di un file della libreria, o vuoto se non esiste.
    std::string resolve(const std::string& source) const;

    const Topic* topic(const std::string& id) const;
};

// Progresso del giocatore su un world. La teoria è lineare: next_page è il primo indice non completato.
struct WorldProgress {
    int next_page = 0;
    int rooms_cleared = 0;
    std::array<double, 5> speed{1, 1, 1, 1, 1}; // minuti reali / minuti stimati, per difficoltà
    // Esercizi e quesiti: esito dell'ultimo tentativo (true = giusto)
    std::map<std::string, bool> exercises;
    double ex_speed = 1.0; // come speed, per gli esercizi
    int ex_rooms = 0;      // stanze di esercizi completate (le prime sono di calibrazione)
    bool demiurge_defeated = false; // platino
};

constexpr int kCalibrationRooms = 3;

// Carica worlds/<dir>/world.json. Accetta sia "pages" sia "page_ranges" (comodo da scrivere a mano).
World load_world(const std::string& dir);
std::vector<std::string> list_worlds(const std::string& worlds_root);

// Minuti stimati per le pagine [from, to), corretti con la velocità personale.
double adjusted_minutes(const World& w, const WorldProgress& p, int from, int to);
// Aggiorna la velocità personale dopo una stanza: actual_minutes reali per le pagine [from, to).
void update_speed(const World& w, WorldProgress& p, int from, int to, double actual_minutes);

struct TopicProgress {
    std::string title;
    int done = 0;
    int total = 0;
};
// Platinamento delle lezioni (solo pagine, per ora): totale e per argomento.
std::vector<TopicProgress> topic_progress(const World& w, const WorldProgress& p);

// Un argomento è sbloccato quando le sue pagine di teoria sono tutte fatte e i suoi prerequisiti sono
// sbloccati; un argomento senza pagine si sblocca con i suoi prerequisiti.
std::set<std::string> unlocked_topics(const World& w, const WorldProgress& p);
// Esercizi (indici in w.exercises) i cui argomenti richiesti sono tutti sbloccati.
// kind: "esercizio", "quesito_esame" o vuoto per entrambi.
std::vector<int> available_exercises(const World& w, const WorldProgress& p, const std::string& kind = "");
// Non resta niente da fare: teoria finita ed esercizi disponibili tutti giusti.
bool world_exhausted(const World& w, const WorldProgress& p);

// Progresso verso i due traguardi del world (DESIGN.md §3.7):
// platino = Demiurgo sconfitto; Dead God = ogni singola cosa completata.
// Progresso verso i due traguardi, con due barre distinte (DESIGN.md §3.7):
// - platino: tutta la teoria e il set essenziale (scelto dal Demiurgo o dall'Enigmista), poi il boss finale;
// - Dead God: ogni singola cosa in scope.
struct Platinum {
    int pages_done = 0, pages_total = 0;
    int core_done = 0, core_total = 0;           // set essenziale: giusti / totali
    int exercises_done = 0, exercises_total = 0; // tutti gli esercizi originali in scope
    int exams_done = 0, exams_total = 0;         // tutti i quesiti d'esame in scope
    int caps_trained = 0, caps_total = 0;        // capacità allenate almeno una volta
    bool demiurge_unlocked = false;              // il boss finale si può affrontare
    bool platinum = false;                       // boss finale sconfitto
    bool dead_god = false;                       // platino e tutto il materiale giusto
    double platinum_progress() const;            // 0..1 verso il platino
    double total() const;                        // 0..1 verso il Dead God
};
Platinum platinum(const World& w, const WorldProgress& p);

} // namespace st
