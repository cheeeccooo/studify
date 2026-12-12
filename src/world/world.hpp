#pragma once
// Il world (DESIGN.md §3): il materiale di un corso come lo ha indicizzato il Demiurgo (pagine, argomenti, capacità,
// esercizi, libreria) e il progresso dello studente su di esso. world.cpp carica il world e misura le velocità
// personali; knowledge.cpp è il modello delle conoscenze (argomenti studiati, padronanza, ripassi).
#include <algorithm>
#include <array>
#include <cstdint>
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
    std::string type; // l'id del suo ExerciseType (vuoto: world non ancora aggiornato)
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
    // Da prove_reali.json, ricavato dai PDF: resta quando il Demiurgo riscrive il world
    std::vector<double> exam_points{}; // i punti veri di ogni esercizio; vuoto se il compito non li riporta
    bool exam_incomplete = false;    // nel world manca un esercizio del compito
};

// Una prova d'esame vera della libreria, proponibile come sfida: i suoi quesiti, nell'ordine del compito
struct RealExam {
    std::string path;   // relativo al world, come Exercise::source: è anche il suo identificatore
    std::string label;
    std::string date;   // AAAA-MM-GG; vuota se non si ricava
    std::vector<std::string> exercises;
    std::vector<double> points; // i punti del compito; vuoto se non li riporta
};

// Il nome breve di una fonte; per i world costruiti prima che il Demiurgo lo scrivesse, ricavato dal percorso
std::string library_label(const LibraryFile& f);

struct Topic {
    std::string id;
    std::string title;
    std::vector<std::string> requires_; // prerequisiti
};

// Un tipo di esercizio: dà a ogni esercizio il suo argomento principale (quello delle sue barre)
struct ExerciseType {
    std::string id;
    std::string topic;
    std::string name;
};

// Una data scritta a mano ("2026-12-15", "2026/12/15", "15/12/2026", "15.12.2026") in AAAA-MM-GG; "" se non è una data
// vera. Tutte le date d'esame passano da qui: chi legge la data (inflazione, giorni mancanti) conosce solo AAAA-MM-GG
std::string normalize_date(const std::string& text);

struct Exam {
    std::string date; // AAAA-MM-GG, o com'era scritta se non è una data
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
    std::vector<ExerciseType> types;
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
    double weight = 1;   // quanto conta per la velocità: 1, poco (kRateLow) o niente (stanza di ripasso, lettura veloce); resta comunque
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

// L'icona di un argomento: da 1 a 3 stelline (TopicBars::stars), o il diamante
enum TopicBadge { kBadgeNone = 0, kBadgeDiamond = 4 };

// Il punto di partenza del ricalcolo: ciò che viene da prima delle schede (salvataggi vecchi senza registro completo)
struct ProgressBase {
    std::vector<TheorySample> theory_samples;
    double ex_speed = 1.0, correction_speed = 0.5;
    int ex_rooms = 0, rooms_cleared = 0;
};

// Progresso del giocatore su un world. Quasi tutto viene dalle schede delle stanze (replay_progress): pagine lette,
// esiti, padronanza, velocità. Si salva per non rifare il conto a ogni apertura.
// Il tempo di una stanza e quanto ne è andato in distrazioni: fa la distrazione media
struct FocusSample {
    double t = 0, seconds = 0, distracted = 0;
};

struct WorldProgress {
    std::vector<FocusSample> focus; // dalle schede, dalla più vecchia
    std::set<std::string> pages_read; // "file#pagina": resta valido se il Demiurgo aggiunge teoria
    int rooms_cleared = 0;
    // Teoria: le ultime stanze (le più recenti in fondo). Da qui viene la velocità di lettura (theory_speed).
    std::vector<TheorySample> theory_samples;
    // Esercizi e quesiti: esito dell'ultimo tentativo (true = giusto), per il ripasso a intervalli e la scelta
    std::map<std::string, bool> exercises;
    // Fatti giusti almeno una volta: contano per le barre e il platino, che non scendono se poi si sbagliano
    std::set<std::string> solved;
    // Lettura esercizi: quelli letti con la soluzione (non è un esito: non conta per barre e platino) e la velocità
    std::set<std::string> exercises_read;
    double read_speed = 1.0; // minuti reali / minuti stimati, come ex_speed
    int read_rooms = 0;
    double ex_speed = 1.0; // come speed, per gli esercizi
    int ex_rooms = 0;      // stanze di esercizi completate (le prime sono di calibrazione)
    // Autocorrezione: tempo usato davvero / tempo largo concesso (exercise_correction_minutes). Parte da 0,5:
    // il tempo concesso è largo apposta.
    double correction_speed = 0.5;
    LastRate last_rate;
    bool demiurge_defeated = false; // platino
    // Modello delle conoscenze
    std::map<std::string, bool> mastered;        // argomenti di cui si è Padroni -> escono ancora nelle run normali?
    std::set<std::string> exercises_asked;       // argomenti per cui il Demiurgo ha già scritto esercizi (mancavano)
    std::map<std::string, double> review;        // argomenti da ripassare -> da quando
    std::map<std::string, CapMastery> mastery;   // capacità -> padronanza
    std::map<std::string, ExStat> ex_stats;      // esercizio -> storico
    double auto_gaps_at = 0;                     // ultima volta che il Demiurgo ha scritto esercizi da solo
    ProgressBase base;
    // Stelline e diamanti (dalle schede): quante volte ogni pagina è stata ripassata in Ripassa teoria, quando pagine ed
    // esercizi sono diventati fatti (letti o giusti), quando si è superato un ripasso di esercizi, i Test del Padrone
    // superati da Sfida il Padrone
    std::map<std::string, int> page_reviews;                    // "file#pagina" -> volte
    std::map<std::string, double> page_reviewed_at;             // "file#pagina" -> ultimo ripasso
    std::map<std::string, double> done_at;                      // "file#pagina" o esercizio -> da quando
    std::map<std::string, std::vector<double>> exercise_reviews; // argomento -> ripassi di esercizi superati
    std::set<std::string> diamonds;
    // Ritocchi a mano (Monitoraggio > Progressi): valgono sopra le schede, finché una stanza non rifà quella pagina o quell'esercizio
    std::map<std::string, bool> manual_pages;
    std::map<std::string, bool> manual_exercises; // l'esito; mai provato: manual_untried
    std::set<std::string> manual_untried;
    int manual_demiurge = -1;                     // -1: come dicono le schede; 0 non vinta; 1 vinta
    std::map<std::string, bool> manual_mastered;  // argomento -> Padrone o no, a mano
    // Solo in lettura di un salvataggio vecchio, per la migrazione (registry.cpp)
    int legacy_next_page = 0;
    std::map<std::string, int> legacy_marks;
};

// La scheda di una stanza completata: ciò che ha fatto ai progressi e ciò che ha dato. Con tutte le schede si rifà il
// progresso da capo: togliendone una sparisce tutto ciò che ne è conseguito (registry.hpp).
inline constexpr const char* kCardTheory = "teoria";
inline constexpr const char* kCardExercises = "esercizi";
inline constexpr const char* kCardLives = "vite";
inline constexpr const char* kCardReading = "lettura_esercizi"; // esercizi letti con la soluzione: il loro stato non cambia
inline constexpr const char* kCardFinal = "finale";
inline constexpr const char* kCardNotStudied = "non_studiata"; // «Non ho studiato davvero»: della stanza resta solo il tempo, tutto distratto
struct RoomCard {
    std::string id;      // "seed_stanza"
    uint64_t run = 0;    // il seed; 0 per le sessioni, che non sono di una run
    double t = 0;
    std::string kind;
    bool boss = false;
    double weight = 1;   // quanto conta per le velocità
    double seconds = 0;  // nella stanza
    double correction_seconds = 0, correction_study = 0, correction_allowed = 0;
    // Teoria
    std::vector<std::string> pages; // lette (vuote in un ripasso)
    int from_page = 0, to_page = 0;
    double est_raw = 0;  // minuti stimati dal Demiurgo, senza velocità personali (teoria ed esercizi)
    double est_net = 0;  // la stima effettiva quando si è entrati: serve al tempo minimo di studio
    std::map<std::string, double> topics; // argomento -> quota della stanza
    // Esercizi: id ed esito
    std::vector<std::pair<std::string, bool>> exercises;
    std::vector<std::string> read; // lettura esercizi: quelli letti
    // Sfida finale
    bool won = false;
    // Test del Padrone: won è averlo superato
    bool master = false;
    bool challenge = false; // da Sfida il Padrone, con tre stelline: superato vale il diamante (da Completa ora la corona)
    bool platinum = false;  // l'Enigmista di fine partita rapida superato: vale il platino
    double grade = 0;
    // Sessioni: un ripasso (Ripassa teoria o Ripassa esercizi), sull'argomento topic
    bool review = false;
    // Test del Padrone e sessioni: l'argomento
    std::string topic;
    // Premi
    double score = 0;
    int tokens = 0;
    bool megatoken = false;
    // Per lo storico della teoria e delle sessioni: non servono al ricalcolo
    double speed_before = 0, speed_after = 0; // la velocità di lettura prima e dopo la stanza
    int distraction = -1;                     // quanto ci si è distratti, in mezzi pallini (0-10); -1: stanza di prima, vale 0
};

// La distrazione: da 0 a 5 pallini, a mezzi. Ogni mezzo pallino è il 9% del tempo, quindi 5 pallini sono "quasi sempre"
// e lo studio non arriva mai a zero: a coprire il caso del 100% c'è «Non ho studiato davvero» (kCardNotStudied)
inline constexpr int kDistractionHalves = 10;
inline constexpr double kDistractionPerHalf = 0.09;
// Una stanza completata ha richiesto almeno metà della stima effettiva, per quanto ci si dica distratti
inline constexpr double kMinStudyOfEstimate = 0.5;
inline double distraction_share(int halves) { return std::clamp(halves, 0, kDistractionHalves) * kDistractionPerHalf; }
// Quanto ha studiato davvero una stanza e quanto conta per le velocità (zero se è scattato il tempo minimo: misura inaffidabile)
struct CardStudy {
    double seconds = 0;           // nella stanza, al netto della distrazione
    double correction_share = 1;  // la parte dell'autocorrezione che resta
    double weight = 1;
};
CardStudy card_study(const RoomCard& c);
// Il tempo perso a distrarsi in una stanza
double card_distracted_seconds(const RoomCard& c);

// Le prove reali, dalla più recente: solo gli scritti interi (un esonero copre una parte del programma), con ogni quesito
// trascritto e con la soluzione, senza buchi nella numerazione degli esercizi
std::vector<RealExam> real_exams(const World& w);
// La prossima da proporre: la più recente tra quelle non ancora fatte; fatte tutte, si ricomincia dalla più recente
const RealExam* next_real_exam(const std::vector<RealExam>& exams, const std::set<std::string>& done);

constexpr int kCalibrationRooms = 3;
// Leggere esercizio e soluzione, rispetto ai minuti per farlo: la stima di partenza, poi la corregge read_speed
constexpr double kReadFraction = 0.25;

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
std::string page_key(const Page& page);
// L'esercizio è stato fatto giusto almeno una volta (o segnato giusto a mano): vale per barre e platino
inline bool exercise_solved(const WorldProgress& p, const std::string& id) { return p.solved.count(id) > 0; }
// Scheda di una stanza di teoria appena finita: le pagine [from, to)
RoomCard theory_card(const World& w, int from, int to);
// La stessa, per pagine scelte una per una (una sessione di studio)
RoomCard theory_card_of(const World& w, const std::vector<int>& pages, bool mark_read);
// Applica una scheda al progresso: la stessa cosa dal vivo e rifacendo il registro. Ritorna gli argomenti diventati da
// ripassare
std::vector<std::string> apply_room_card(const World& w, WorldProgress& p, const RoomCard& c);
// Il progresso da capo, dalle schede (in ordine di tempo); restano solo i segni e i ritocchi a mano
void replay_progress(const World& w, WorldProgress& p, std::vector<RoomCard> cards);
// Una stanza ha rifatto queste pagine ed esercizi: i ritocchi a mano non valgono più
void clear_manual(WorldProgress& p, const RoomCard& c);
// Registra una stanza di teoria: actual_minutes reali per le pagine [from, to).
void update_speed(const World& w, WorldProgress& p, int from, int to, double actual_minutes, double weight = kRateFull,
                  const std::string& room = "");
// Cambia quanto conta una stanza già chiusa (dal riepilogo): il campione di teoria, o le velocità degli esercizi e
// della correzione se è l'ultima stanza di esercizi
void set_room_rate_weight(WorldProgress& p, const std::string& room, double weight);

struct TopicProgress {
    std::string id;
    std::string title;
    int done = 0;
    int total = 0;
    int badge = kBadgeNone; // stelline o diamante
    bool review = false;  // da ripassare
    double mastery = -1;  // media delle sue capacità provate (-1: nessuna)
};
// Le tre barre di un argomento: teoria, esercizi del set essenziale (quelli di cui è l'argomento principale) e tutto
struct TopicBars {
    int pages_read = 0, pages_total = 0;
    int core_done = 0, core_total = 0;
    float theory() const { return pages_total ? float(pages_read) / float(pages_total) : 0; }
    float exercises() const { return core_total ? float(core_done) / float(core_total) : 0; }
    float all() const { return pages_total + core_total ? float(pages_read + core_done) / float(pages_total + core_total) : 0; }
    bool full() const { return pages_total + core_total > 0 && pages_read + core_done == pages_total + core_total; }
    double second_star_at = 0;  // da quando Tutto è al 100% (0: non lo è, o non si sa da quando)
    int pages_reviewed = 0;     // pagine ripassate in Ripassa teoria almeno 24 ore dopo la seconda stellina
    bool exercise_review = false; // un ripasso di esercizi superato almeno 24 ore dopo la seconda stellina
    bool diamond = false;       // il Test del Padrone superato da Sfida il Padrone
    bool crown = false;         // Padrone senza diamante: da Completa ora, o a mano
    // Una stellina per barra al 100% (un argomento senza esercizi o senza pagine ne ha due quando l'altra è piena), la
    // terza, passate 24 ore dalla seconda, con un ripasso di teoria completato (tutte le pagine RIPASSATA) e uno di
    // esercizi superato
    int stars() const;
    int badge() const { return diamond ? int(kBadgeDiamond) : stars(); }
};
// Dopo quanto dalla seconda stellina i ripassi valgono la terza
constexpr double kStarReviewDelay = 24 * 3600;
TopicBars topic_bars(const World& w, const WorldProgress& p, const std::string& topic);
// Le barre di tutti gli argomenti in una volta, per chi le disegna a ogni frame
std::map<std::string, TopicBars> all_topic_bars(const World& w, const WorldProgress& p);
// L'argomento principale di un esercizio: quello del suo tipo; per i world senza tipi il più avanzato tra i prerequisiti
// che alleni, o il primo delle sue capacità
std::string exercise_topic(const World& w, const Exercise& e);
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
// La pagina i è stata letta
bool page_read(const World& w, const WorldProgress& p, int i);
// La pagina i si salta nella lettura: dell'argomento si è Padroni e non esce più nelle run
bool page_skipped(const World& w, const WorldProgress& p, int i);
// L'argomento è stato tolto dalle run normali: non esce e non conta per il platino
bool topic_out_of_runs(const WorldProgress& p, const std::string& topic);
// Prima pagina da leggere (pages.size() se la teoria è finita): una non letta e non saltata
int next_theory_page(const World& w, const WorldProgress& p);
// Resta teoria da leggere o da ripassare
bool theory_left(const World& w, const WorldProgress& p);
// Argomenti a cui appartiene un esercizio (dalle sue capacità, o dai prerequisiti)
std::vector<std::string> exercise_topics(const World& w, const Exercise& e);
double mastery_of(const WorldProgress& p, const std::string& capability);
// Quanto una capacità esce nelle prove d'esame (0..1, rispetto alla più frequente; 0.5 se non ci sono esami)
double exam_weight(const World& w, const std::string& capability);
// Registra l'esito di un esercizio: progresso, storico, padronanza delle capacità e rete di sicurezza (un
// argomento che va male diventa da ripassare). Ritorna gli argomenti appena diventati da ripassare.
std::vector<std::string> record_exercise(const World& w, WorldProgress& p, const Exercise& e, bool ok, double now);
// Esito su una capacità (da un esercizio): la sua padronanza
void record_capability(WorldProgress& p, const std::string& capability, bool ok, double now);
// Le pagine dell'argomento sono tutte lette
bool topic_read(const World& w, const WorldProgress& p, const std::string& topic);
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

// Progresso verso i due traguardi del world, con due barre distinte (DESIGN.md §3.5):
// - platino: la teoria e il set essenziale degli argomenti ancora nelle run (scelti dal Demiurgo o dall'Enigmista), più
//   il boss finale. Tutti i diamanti sono il platino tranne il boss;
// - Dead God: ogni pagina, esercizio e quesito, anche degli argomenti tolti dalle run, più il boss finale.
struct Platinum {
    int pages_done = 0, pages_total = 0;         // tutte
    int plat_pages_done = 0, plat_pages_total = 0;
    int core_done = 0, core_total = 0;           // set essenziale nelle run: giusti / totali
    int exercises_done = 0, exercises_total = 0; // tutti gli esercizi originali in scope
    int exams_done = 0, exams_total = 0;         // tutti i quesiti d'esame in scope
    int caps_trained = 0, caps_total = 0;        // capacità allenate almeno una volta
    int diamonds = 0, topics_total = 0;          // argomenti con il diamante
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
