#pragma once
// Il world (DESIGN.md §3): il materiale di un corso come lo ha indicizzato il Demiurgo (pagine, argomenti, capacità,
// esercizi, libreria) e il progresso dello studente su di esso. world.cpp carica il world e misura le velocità
// personali; knowledge.cpp è il modello delle conoscenze (argomenti studiati, padronanza, ripassi).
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

// Una domanda di un esercizio trascritto: vero/falso o aperta. q e s sono i blocchi (indice 0) di
// items/testi.tex e items/soluzioni.tex dove stanno domanda e soluzione.
struct ExercisePart {
    bool vf = false;
    bool answer = false; // per i vero/falso
    int q = -1, s = -1;
    bool generated = false; // soluzione scritta dall'AI
};

// Esercizio o quesito d'esame indicizzato dal Demiurgo.
struct Exercise {
    std::string id;
    std::string source;
    int page = 0;
    int end_page = 0;
    std::string label;
    std::string kind; // "esercizio" | "quesito_esame"
    std::string statement;
    std::vector<std::string> requires_; // argomenti richiesti (il trattino: `requires` è una parola chiave in C++20)
    std::vector<std::string> capabilities;
    int difficulty = 3;
    double est_minutes = 10;
    std::string solution_source;
    int solution_page = 0;
    int solution_end_page = 0; // 0: sconosciuta
    bool generated = false; // AGGIUNTO dal Demiurgo: non conta per platino e Dead God
    bool crafted = false;   // plasmato dall'Enigmista su una partita rapida di sola teoria: conta come gli altri
    bool core = false;      // nel set essenziale scelto dal Demiurgo o dall'Enigmista: serve per il platino
    // Trascrizione per l'interfaccia (vuota: si fa sul PDF originale)
    std::string items_tex, solutions_tex; // file dei blocchi suoi (lotti AGGIUNTI); vuoti: quelli del world
    bool faithful = false; // le soluzioni dei blocchi sono già trascritte 1:1 (world costruiti dopo)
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
    std::string label; // il nome breve per ritrovarla: "Esonero 1 - 15/11/2016 - Lanzara", "Scheda 4 - Montefusco"
};

// Il nome breve di una fonte; per i world costruiti prima che il Demiurgo lo scrivesse, ricavato dal percorso
std::string library_label(const LibraryFile& f);

struct Topic {
    std::string id;
    std::string title;
    std::vector<std::string> requires_; // prerequisiti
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
    std::string items_tex, solutions_tex; // trascrizioni in LaTeX, un blocco per parte (relative al world)
    bool quick = false;
    std::string report;      // riepilogo del Demiurgo
    bool by_demiurge = false;

    // Percorso assoluto di un file della libreria, o vuoto se non esiste.
    std::string resolve(const std::string& source) const;

    const Topic* topic(const std::string& id) const;
    const Exercise* exercise(const std::string& id) const;
};

// Padronanza di una capacità (DESIGN.md §3.8): media mobile degli esiti, 0.5 finché non si sa niente.
struct CapMastery {
    double score = 0.5;
    int attempts = 0;
    double last = 0; // ultimo tentativo (secondi Unix)
};

// Storico di un esercizio, per il ripasso a intervalli.
struct ExStat {
    int attempts = 0;
    int streak = 0;  // giusti di fila (0 se l'ultimo è sbagliato)
    double last = 0;
};

// Una stanza di teoria finita: quanto ci si è messo rispetto alla stima del Demiurgo, e su quali argomenti
struct TheorySample {
    double ratio = 1;    // minuti reali / minuti stimati dal Demiurgo (senza correzioni)
    double minutes = 0;  // minuti reali
    std::map<std::string, double> topics; // argomento -> quota della stanza (0..1)
    double weight = 1;   // quanto conta per la velocità: 1, poco (kRateLow) o niente (stanza di ripasso, lettura veloce)
    std::string room;    // la stanza da cui viene ("seed_stanza"), per cambiarne il peso dal riepilogo
};

// Quanto conta una stanza per le velocità personali: lo sceglie lo studente (una stanza letta di corsa non deve
// sballare tutto); le stanze di ripasso partono da zero
inline constexpr double kRateFull = 1.0, kRateLow = 0.15, kRateNone = 0.0;

// L'ultima stanza di esercizi: le velocità di prima e le misure, per ricalcolarle se cambia quanto conta
struct LastRate {
    std::string room;
    double weight = 1;
    bool ex = false, corr = false;
    double ex_before = 1, ex_ratio = 1, ex_alpha = 0;
    double corr_before = 0.5, corr_ratio = 1, corr_alpha = 0;
};

// Un argomento si può segnare come già studiato (dichiarato) o verificarlo con la valutazione delle conoscenze.
enum TopicMark { kMarkNone = 0, kMarkDeclared = 1, kMarkVerified = 2 };
// Il miglior esito della valutazione di un argomento: stella (superata, almeno il 60%) o diamante (tutto giusto)
enum EvalBadge { kBadgeNone = 0, kBadgeStar = 1, kBadgeDiamond = 2 };
constexpr double kEvalPass = 0.6;

// Progresso del giocatore su un world. La teoria si legge in ordine (next_page è il segno di lettura), ma gli
// argomenti già studiati si saltano e quelli deboli tornano come ripasso.
struct WorldProgress {
    int next_page = 0;
    int rooms_cleared = 0;
    // Teoria: le ultime stanze (le più recenti in fondo). Da qui viene la velocità di lettura (theory_speed).
    std::vector<TheorySample> theory_samples;
    // Modello di prima (velocità per difficoltà): serve solo finché non ci sono stanze nuove
    std::array<double, 5> speed{1, 1, 1, 1, 1};
    std::array<double, 5> speed_minutes{};
    // Esercizi e quesiti: esito dell'ultimo tentativo (true = giusto)
    std::map<std::string, bool> exercises;
    double ex_speed = 1.0; // come speed, per gli esercizi
    int ex_rooms = 0;      // stanze di esercizi completate (le prime sono di calibrazione)
    // Autocorrezione: tempo usato davvero / tempo largo concesso (exercise_correction_minutes). Parte da 0,5:
    // il tempo concesso è largo apposta.
    double correction_speed = 0.5;
    LastRate last_rate;
    bool demiurge_defeated = false; // platino
    // Modello delle conoscenze
    std::map<std::string, int> topic_marks;      // argomento -> TopicMark
    std::map<std::string, int> eval_badges;      // argomento -> EvalBadge (il migliore ottenuto: non si perde)
    std::set<std::string> exercises_asked;       // argomenti per cui il Demiurgo ha già scritto esercizi (mancavano)
    std::map<std::string, double> review;        // argomenti da ripassare -> da quando
    std::map<std::string, CapMastery> mastery;   // capacità -> padronanza
    std::map<std::string, ExStat> ex_stats;      // esercizio -> storico
    double auto_gaps_at = 0;                     // ultima volta che il Demiurgo ha scritto esercizi da solo
    // La prossima pagina come "file#pagina": se il Demiurgo aggiunge teoria, l'indice next_page si ritrova da qui
    std::string next_key;
};

constexpr int kCalibrationRooms = 3;

// Carica <dir>/world.json. Accetta sia "pages" sia "page_ranges" (comodo da scrivere a mano).
World load_world(const std::string& dir);

// Velocità di lettura (minuti reali / minuti stimati) su un argomento: la velocità generale, cioè la media geometrica
// dei rapporti delle ultime stanze con le più recenti che pesano di più, per un fattore dell'argomento (quanto ci si
// è messo lì rispetto alla velocità generale, prudente finché le stanze sono poche). Vuoto: solo la generale.
double theory_speed(const WorldProgress& p, const std::string& topic = "");
// Tempo largo concesso per correggere un esercizio: 5 minuti per ogni vero/falso e 8 per ogni domanda aperta (almeno 5),
// 12 se si corregge sul PDF originale delle soluzioni
double exercise_correction_minutes(const Exercise& e);
// Minuti stimati per le pagine [from, to), corretti con la velocità personale.
double adjusted_minutes(const World& w, const WorldProgress& p, int from, int to);
// Registra una stanza di teoria: actual_minutes reali per le pagine [from, to).
void update_speed(const World& w, WorldProgress& p, int from, int to, double actual_minutes, double weight = kRateFull,
                  const std::string& room = "");
// Cambia quanto conta una stanza già chiusa (dal riepilogo): il campione di teoria, o le velocità degli esercizi e
// della correzione se è l'ultima stanza di esercizi
void set_room_rate_weight(WorldProgress& p, const std::string& room, double weight);
// I limiti delle velocità sugli esercizi e di autocorrezione
inline constexpr double kExSpeedMin = 0.3, kExSpeedMax = 4.0, kCorrectionSpeedMin = 0.05, kCorrectionSpeedMax = 3.0;
// I rates a mano (Debug > Rates). Una velocità scelta così resta: cambiare quanto conta l'ultima stanza non la ricalcola
void set_ex_speed(WorldProgress& p, double speed);
void set_correction_speed(WorldProgress& p, double speed);
void delete_theory_sample(WorldProgress& p, size_t index);
// Velocità ai valori iniziali e stanze di calibrazione da capo. Pagine ed esercizi fatti restano
void reset_speeds(WorldProgress& p);

struct TopicProgress {
    std::string id;
    std::string title;
    int done = 0;
    int total = 0;
    int mark = kMarkNone; // dichiarato o verificato
    int badge = kBadgeNone; // stella o diamante della valutazione
    bool review = false;  // da ripassare
    double mastery = -1;  // media delle sue capacità provate (-1: nessuna)
};
// Platinamento delle lezioni (solo pagine, per ora): totale e per argomento.
std::vector<TopicProgress> topic_progress(const World& w, const WorldProgress& p);

// Un argomento è sbloccato quando almeno l'80% delle sue pagine di teoria è fatto e i suoi prerequisiti sono
// sbloccati; un argomento senza pagine si sblocca con i suoi prerequisiti.
constexpr double kTopicStudied = 0.8;
std::set<std::string> unlocked_topics(const World& w, const WorldProgress& p);
// Esercizi (indici in w.exercises) i cui argomenti richiesti sono tutti sbloccati.
// kind: "esercizio", "quesito_esame" o vuoto per entrambi.
std::vector<int> available_exercises(const World& w, const WorldProgress& p, const std::string& kind = "");
// --- Modello delle conoscenze (knowledge.cpp) ---
int topic_mark(const WorldProgress& p, const std::string& topic);
// La pagina i si salta nella lettura: il suo argomento è già studiato (dichiarato o verificato)
bool page_skipped(const World& w, const WorldProgress& p, int i);
// Prima pagina da leggere (pages.size() se la teoria è finita)
int next_theory_page(const World& w, const WorldProgress& p);
// Resta teoria da leggere o da ripassare
bool theory_left(const World& w, const WorldProgress& p);
// Pagina letta per il platino: letta in una stanza, oppure argomento verificato col test
bool page_counts(const World& w, const WorldProgress& p, int i);
// Argomenti a cui appartiene un esercizio (dalle sue capacità, o dai prerequisiti)
std::vector<std::string> exercise_topics(const World& w, const Exercise& e);
double mastery_of(const WorldProgress& p, const std::string& capability);
// Quanto una capacità esce nelle prove d'esame (0..1, rispetto alla più frequente; 0.5 se non ci sono esami)
double exam_weight(const World& w, const std::string& capability);
// Registra l'esito di un esercizio: progresso, storico, padronanza delle capacità e rete di sicurezza (un
// argomento che va male diventa da ripassare). Ritorna gli argomenti appena diventati da ripassare.
std::vector<std::string> record_exercise(const World& w, WorldProgress& p, const Exercise& e, bool ok, double now);
// Esito di una domanda della valutazione delle conoscenze (solo padronanza)
void record_capability(WorldProgress& p, const std::string& capability, bool ok, double now);
// Segna un argomento (kMarkNone toglie il segno). Verificato vale anche per il platino.
void mark_topic(WorldProgress& p, const std::string& topic, int mark);
int eval_badge(const WorldProgress& p, const std::string& topic);
// Le pagine dell'argomento sono tutte lette nelle stanze di teoria
bool topic_read(const World& w, const WorldProgress& p, const std::string& topic);
// Esito di una valutazione delle conoscenze (frazione di risposte giuste):
// - almeno il 60%: superata, stella (diamante con tutto giusto; si tiene la migliore), l'argomento è verificato
//   (vale per il platino) e non è più da ripassare;
// - sotto: su un argomento studiato (letto o verificato) si propone il ripasso; su uno solo dichiarato, dal 40% un
//   ripasso veloce, sotto il segno si toglie. L'icona già guadagnata resta.
enum class EvalOutcome { Passed, Review, QuickReview, Unmarked, ToStudy };
EvalOutcome record_evaluation(const World& w, WorldProgress& p, const std::string& topic, double fraction, double now);
// Azzera valutazione: niente segno, niente icona, niente ripasso, e la padronanza delle sue capacità riparte da capo
void reset_evaluation(const World& w, WorldProgress& p, const std::string& topic);
// Pagine da rileggere per un argomento da ripassare: quelle delle sue capacità deboli, o tutte
std::vector<int> review_pages(const World& w, const WorldProgress& p, const std::string& topic);
// Argomenti studiati (con pagine di teoria) su cui non c'è nessun esercizio che si possa fare adesso, e per cui non si
// sono ancora chiesti al Demiurgo: appena studiato un argomento, gli esercizi devono poter uscire nelle run.
std::vector<std::string> topics_without_exercises(const World& w, const WorldProgress& p);
// Capacità che escono all'esame, che lo studente sbaglia (almeno 3 tentativi, padronanza sotto 0,4) e su cui
// non resta nessun esercizio disponibile mai provato: servono esercizi nuovi (lacune automatiche).
std::vector<std::string> weak_exam_capabilities(const World& w, const WorldProgress& p);
// Fine di un ripasso: l'argomento non è più da ripassare e le sue capacità ripartono da capo
void review_done(const World& w, WorldProgress& p, const std::string& topic);

// Non resta niente da fare: teoria finita ed esercizi disponibili tutti giusti.
bool world_exhausted(const World& w, const WorldProgress& p);

// Progresso verso i due traguardi del world, con due barre distinte (DESIGN.md §3.7):
// - platino: tutta la teoria e il set essenziale (scelto dal Demiurgo o dall'Enigmista), poi il boss finale;
// - Dead God: ogni singola cosa in scope.
struct Platinum {
    int pages_done = 0, pages_total = 0;
    int core_done = 0, core_total = 0;           // set essenziale: giusti / totali
    int exercises_done = 0, exercises_total = 0; // tutti gli esercizi originali in scope
    int exams_done = 0, exams_total = 0;         // tutti i quesiti d'esame in scope
    int caps_trained = 0, caps_total = 0;        // capacità allenate almeno una volta
    int diamonds = 0, topics_total = 0;          // argomenti valutati con tutto giusto (servono tutti per il Dead God)
    bool demiurge_unlocked = false;              // il boss finale si può affrontare
    bool platinum = false;                       // boss finale sconfitto
    bool dead_god = false;                       // platino e tutto il materiale giusto
    double platinum_progress() const;            // 0..1 verso il platino
    double total() const;                        // 0..1 verso il Dead God
};
Platinum platinum(const World& w, const WorldProgress& p);
// La percentuale del platino (la barra del dettaglio) che sblocca la sfida al Demiurgo
constexpr double kDemiurgeUnlock = 0.8;

} // namespace st
