#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/events.hpp"
#include "core/items.hpp"
#include "core/profile.hpp"
#include "core/settings.hpp"
#include "world/world.hpp"

// Le regole della run (DESIGN.md §4-§11): mappa, stanze, cuori, score, break, oggetti, eventi e sala giochi.
// Qui non c'è grafica: l'interfaccia (src/ui) chiama queste funzioni e disegna lo stato che ne esce.
// Ogni funzione riceve `now` in secondi Unix: lo stato dipende solo da timestamp, quindi sopravvive alle chiusure
// dell'app e si testa senza aspettare.
namespace st {

// Soglie di tempo (secondi)
constexpr double kChooseGrace = 5 * 60;      // tra le stanze, prima dell'allarme
constexpr double kEmergencyMax = 5 * 60;
constexpr int kEmergencyStreakLimit = 3; // uscite di emergenza di fila consentite
constexpr double kAbsenceGrace = 10;      // secondi senza segni di vita dell'app oltre cui è un'assenza (chiusura, crash, stop)
constexpr double kAbsenceMax = 5 * 60;    // extra app: il tempo fuori dall'app in tutto, nella run; oltre è persa
// L'allarme (DESIGN.md §4.5): un timer scaduto (tra le stanze, break, uscita di emergenza) non toglie niente, suona
constexpr double kAlarmSnakes = 60;          // dopo, i serpenti coprono lo schermo
constexpr double kAlarmPromptMin = 60, kAlarmPromptMax = 5 * 60; // dai serpenti a «sei ancora qui?»
constexpr double kAlarmPromptSeconds = 30;   // per premere il tasto giusto
constexpr int kAlarmMisses = 3;              // tasti sbagliati: al terzo la run è persa
constexpr double kAlarmMuteSeconds = 5;      // con il volume tolto
constexpr double kLastChance = 60;           // spento l'allarme, il tempo per andare avanti
inline constexpr char kAlarmPhrase[] = "Ho finito il Brainrotting";
constexpr double kMinRoomSeconds = 60;       // Cleared room disattivato prima di questo
constexpr int kStartHalves = 6;              // 3 cuori
constexpr double kMinutesPerToken = 30;      // un token (10 minuti di break) ogni 30 minuti di studio
constexpr double kBloodSeconds = 5 * 60;     // Blood thirst: ogni uso, 5 minuti di tempo del sangue
constexpr int kDevilTokens = 5;              // un patto col diavolo: 5 token...
constexpr int kDevilHalves = 2;              // ...o un cuore massimo per sempre
constexpr int kCrimsonHalves = 6;            // King crimson: tre cuori in prestito fino alla fine del piano

// I valori sono salvati su disco: aggiungere solo in fondo.
enum class NodeType { Enemy, Break, Boss, Shop, Treasure, Event, Gamble, Devil, Bedroom };
enum class RoomSize { Normal, Big };
enum class Phase { Intermezzo, Room, Break, Emergency, Completed, Lost, Checkpoint, Correction, SessionEnd };
// Il tipo si scopre entrando: i nodi nemico non lo dicono (§4.3)
// Lives: esercizi a vite (senza tempo, ogni errore costa cuori). Reading: esercizi da leggere con la soluzione, senza
// autocorrezione e senza toccare il loro stato (lo switch della run)
enum class RoomKind { Theory, Exercises, Lives, Reading };
enum class BreakKind { Token, Megatoken, Lunch, Dinner, Nap };
enum class Meal { None, Lunch, Dinner };
// Le maledizioni (§10): si prendono dalle statue e dal letto già usato, e colpiscono il piano successivo. Bit di una maschera
enum Curse { kCurseRush = 1, kCursePenitence = 2, kCurseRestless = 4, kCurseFamine = 8, kCurseBlindness = 16 };
constexpr int kCurses[] = {kCurseRush, kCursePenitence, kCurseRestless, kCurseFamine, kCurseBlindness};
constexpr double kRushTime = 0.75; // rush: il tempo nascosto del piano è il 25% più corto
// I bersagli delle bombe (§9): i giochi e i mendicanti della sala giochi, il letto, la statua della stanza
enum class Target { Slot, Chicken, Aviator, Roulette, Russian, Beggar, BloodBeggar, KeyBeggar, BombBeggar, Bed, Statue };
// Le statue, una per stanza che non è di studio
enum class Statue { None, Angel, Cat, Dragon, Sphinx, Goddess, Idol, Thinker, Morpheus, Keeper };
// Minigioco della sala giochi a metà (la giocata resta salvata con la run)
enum class MiniGame { None, Chicken, Aviator, Roulette };

// Un nodo della mappa del piano: strati da sinistra a destra, bivi verso lo strato successivo (§4.3).
struct Node {
    NodeType type = NodeType::Enemy;
    RoomSize size = RoomSize::Normal;
    int layer = 0;
    float lane = 0;        // posizione verticale nello strato (0..3)
    std::vector<int> next; // nodi raggiungibili nello strato successivo
    float roll = 0;        // estratto alla generazione: decide il tipo della stanza (teoria, a tempo, a vite)
    bool hardcore = false; // stanza resa più difficile (anche un boss): si scopre entrando, o con la Mappa
};

// Cronometro che si può mettere in pausa.
struct PausableTimer {
    double accumulated = 0;
    double since = -1; // <0: fermo
    double elapsed(double now) const { return accumulated + (since >= 0 ? now - since : 0); }
    void start(double now) { if (since < 0) since = now; }
    void stop(double now) { if (since >= 0) { accumulated += now - since; since = -1; } }
    void reset() { accumulated = 0; since = -1; }
};

struct Room {
    // La chiusura, mentre si chiede la distrazione (non si salva: uscendo dall'app la stanza riparte da com'era). Il tempo
    // si è fermato a closed_at; distraction < 0: nessuna risposta (la sfida al Demiurgo)
    double closed_at = 0;
    int distraction = -1;
    bool not_studied = false; // «Non ho studiato davvero»: niente si salva, il tempo è tutto distrazione
    RoomKind kind = RoomKind::Theory;
    bool boss = false;
    int from_page = 0;  // teoria: indici nel world, [from, to)
    int to_page = 0;
    std::vector<int> pages;      // sessione di studio: le pagine da leggere, indici nel world (e from/to le contengono)
    std::vector<int> pages_read; // quelle segnate come lette
    std::vector<std::string> exercises; // esercizi e quesiti: id nel world, nell'ordine del PDF
    RoomSize size = RoomSize::Normal;
    double est_minutes = 0;
    double hidden_seconds = 0;
    bool calibration = false;
    PausableTimer clock; // tempo effettivo nella stanza (fermo durante emergenza e megatoken)
    int halves_lost = 0;
    int erasers = 0;       // Gomma: errori dell'autocorrezione a vite che non costano cuori
    bool revealed = false; // Clessidra: tempo da battere visibile
    bool exam = false;     // l'Enigmista di fine run: simulazione d'esame, il tempo è quello della consegna (ExamOver)
    int damage = 0;        // mezzi cuori persi davvero (l'angel room richiede zero nel boss)
    bool feather_used = false; // Piuma: il primo mezzo cuore di un boss l'ha già assorbito
    double blood_seconds = 0;    // tempo del sangue passato nella stanza: è studio, ma il tempo nascosto non scorre
    double blood_correction = 0; // ...e in autocorrezione
    bool hardcore = false; // meno tempo (o un cuore intero per errore), più premi
    std::vector<double> points; // boss finale: punti di ogni quesito (anche mezzi)
    double rate_weight = 1;        // quanto conta per le velocità personali (kRateFull/Low/None); il ripasso parte da 0
    double correction_start = 0;   // inizio dell'autocorrezione (orario assoluto; si sposta in avanti dopo una pausa)
    double correction_paused = 0;  // >0: autocorrezione in pausa (emergenza, megatoken, pasto) da quest'istante
    double correction_seconds = 0; // tempo ragionevole per correggere (0: senza limite)
    double correction_study = 0;   // tempo stimato per correggere (adattivo): conta come studio fin lì, poi i cronometri si fermano
};

// La prova del boss finale (il Demiurgo, o l'Enigmista nella partita rapida), generata in LaTeX (§5.5)
struct FinalBoss {
    std::string dir;           // cartella con prova.pdf, soluzioni.pdf, boss.json
    std::string title;
    double minutes = 120;      // durata reale della prova: è il tempo da battere
    std::vector<std::string> labels;
    std::vector<double> points;
    int target_grade = 18;     // voto (in trentesimi) da raggiungere per vincere
    std::string real_exam;     // una prova vera della libreria: il suo file; dir è vuota e labels sono i suoi esercizi
};

// Un patto col diavolo: un item in cambio di token, cuori (danno) o slot di cuore (§10.4)
// Un patto col diavolo: l'item, per un cuore massimo per sempre o per kDevilTokens token
struct DevilDeal {
    std::string item;
    bool taken = false;
};

struct Run {
    uint64_t seed = 0;
    int lap = 0;
    bool quick = false; // partita rapida: piani finché c'è materiale, checkpoint a fine piano (§4.7)
    int checkpoints = 0;
    double cashed = 0;  // score già incassato ai checkpoint
    std::string world_dir;
    double started_at = 0;

    std::vector<std::vector<Node>> floors; // il numero di piani non viene mostrato
    int floor = 0;
    int node = -1;         // nodo dove si trova il giocatore nel piano corrente (-1: all'ingresso)
    bool node_done = true; // il nodo corrente è stato risolto: si sceglie dove andare
    int rooms_generated = 0;

    // Inventario (§9-§10): resta nei victory lap
    int coins = 0, keys = 0, bombs = 0;
    double token_bank = 0; // minuti di studio non ancora convertiti in token (uno ogni kMinutesPerToken)
    std::vector<std::string> items; // passivi
    std::string active;             // attivo del primo slot
    std::string active2;            // attivo del secondo slot, con lo Zaino
    int charge2 = 0;
    // Attivi ricevuti senza sceglierli (cassa, forziere, mendicante) con gli slot pieni: aspettano che si scelga quale
    // sostituire, o che li si lasci (place_active)
    std::vector<std::string> pending_active;
    // Item già usciti in questa run (in vendita, nel tesoro, dal diavolo, da un contenitore), presi o no: non escono di
    // nuovo finché nel loro pool ce ne sono di mai usciti. Resta nei victory lap
    std::vector<std::string> seen_items;
    int charge = 0;
    int shield_floor = -1;          // Scudo già usato in questo piano
    std::vector<Offer> shop;        // merce dello shop in cui ci si trova
    std::vector<std::string> treasure; // item tra cui scegliere nel tesoro (o nella stanza segreta)
    int treasure_taken = -1;           // quello preso: le altre carte si spengono, e si resta finché non si esce
    bool break_used = false;           // il break della break room è fatto: si resta, e il token non si rispende
    bool node_open = true;             // il nodo corrente è aperto (o non aveva lucchetti)
    int bed = 0;                       // bedroom: 0 letto da usare, 1 si è dormito, 2 si è preso il token, 3 bruciato
    bool crowbar = false;              // Piede di porco in un evento: la prossima chiave o bomba è pagata
    bool pact_free_used = false;       // Anello del patto: il primo patto di questa stanza del diavolo è già stato gratis
    int compass_floor = -1, compass_layer = -1; // Bussola: in questo piano tipo e hardcore rivelati fino a questo strato
    std::vector<int> exploded;         // i bersagli già esplosi nel nodo (explode_key)
    double shop_factor = 1;            // i prezzi di questo shop: metà o +50% dopo la statua del gatto
    int curses_next = 0;               // maledizioni prese, per il piano successivo (Curse)
    int curses = 0;                    // quelle del piano in corso
    std::string event;                 // evento del nodo corrente
    std::string event_result;          // esito della scelta fatta (vuoto: non ancora scelto)
    std::vector<std::string> seen_events;
    bool secret_door = false;          // l'evento ha aperto la porta di una secret room (§7)
    bool secret = false;               // ...e ci si è entrati
    std::vector<Offer> secret_offer;   // il suo contenuto, estratto entrando
    int secret_taken = -1;             // la carta presa: le altre si spengono
    int rolls = 0;                     // D6 e Void usati nella run (per estrazioni sempre diverse)
    int revealed_floor = -1;           // un evento ha mostrato com'è fatto questo piano (come la Mappa)
    std::vector<DevilDeal> devil;
    bool angel = false;                // si è nell'angel room, dopo il boss (§10.3)
    std::vector<Offer> angel_offer;    // le sue scelte, estratte quando compare
    int angel_taken = -1;              // quella presa: l'altra si spegne, e si resta finché non si esce
    std::vector<std::string> angel_offered; // attivi già proposti in un'angel room: non obbligano più
    int floor_damage = 0;              // mezzi cuori persi davvero nel piano (per la chance dell'angel room)
    int nodes_entered = 0;             // nodi in cui si è entrati nella run
    int mantle_used = -1;              // Holy mantle: il nodo (nodes_entered) in cui ha già parato un colpo
    // Blood thirst: il tempo del sangue. Mentre scende gli altri tempi sono fermi (in stanza è studio)
    double blood_end = 0;              // >0: quando finisce
    double blood_mark = 0;             // fin qui gli altri tempi sono già stati fermati
    // Com'era entrando nel nodo: Golden requiem rimette cuori, score, morti e Sigillo; False redemption tutta la run
    int mark_hearts = 0, mark_deaths = 0;
    double mark_unlocked = 0, mark_locked = 0;
    bool mark_sigil = false;
    int node_damage = 0;               // mezzi cuori persi davvero nel nodo
    std::shared_ptr<const Run> node_snapshot; // solo con False redemption
    int snap_tokens = 0, snap_megatokens = 0; // token e megatoken del profilo entrando nel nodo
    int false_redemption_floor = -1;   // usata in questo piano
    int crimson_floor = -1;            // King crimson usato in questo piano
    int borrowed = 0;                  // mezzi cuori di capienza in prestito fino alla fine del piano
    int plays = 0;                     // giocate in sala giochi (per estrazioni sempre diverse)
    bool sigil_used = false;           // Sigillo infernale: la prima morte non dimezza lo score
    // Mendicanti della sala giochi in cui ci si trova: dopo un numero casuale di donazioni regalano un
    // item e se ne vanno (need 0: nessuna sala giochi)
    int beggar_paid = 0, beggar_need = 0;
    int key_paid = 0, key_need = 0;   // il mendicante delle chiavi
    int bomb_paid = 0, bomb_need = 0; // il mendicante delle bombe
    int blood_paid = 0, blood_need = 0;
    MiniGame mini = MiniGame::None; // minigioco in corso in sala giochi
    int mini_bet = 0;
    int mini_lane = 0;       // pollo: corsie attraversate; roulette: colpi a vuoto
    double mini_crash = 0;   // aereo: moltiplicatore a cui vola via; roulette: camera del proiettile (1-6)
    double mini_start = 0;   // aereo: decollo (orario assoluto)
    bool final_boss = false;           // run speciale: la sfida al Demiurgo o all'Enigmista
    // Run su argomento: una partita rapida su un argomento solo, con ciò che serve per platinarlo. Ogni esercizio esce una volta;
    // gli ultimi essenziali restano da parte per il boss finale
    std::string run_topic;
    std::vector<std::string> topic_used, topic_reserve;
    bool session = false;              // non è una run: una sessione di studio su un argomento, una stanza sola
    std::string session_topic;
    bool session_review = false;       // ripasso: non conta per la velocità di lettura e non cambia le barre
    bool master = false;               // la sessione è il Test del Padrone: niente distrazione, un voto in trentesimi
    bool challenge = false;            // il Test del Padrone da Sfida il Padrone: superato vale il diamante
    bool final_floor = false;          // partita rapida: finito il materiale, il piano con il solo Enigmista
    std::string real_exam;             // la sfida è una prova vera della libreria: il suo file
    bool debug = false;                // giocata in modalità debug: alla fine si sceglie se salvarla
    bool rapid = false;                // run rapida: un percorso dritto di poche stanze, senza boss, che finisce con l'ultima
    // Gli switch della run, l'uno esclude l'altro. Il tipo di una stanza si decide entrandoci, quindi valgono da subito per
    // tutte le stanze dopo. Con uno dei due non escono esami: i boss sono di teoria (di lettura, se la teoria è finita)
    bool read_exercises = false;       // le stanze di esercizi sono da leggere
    bool theory_only = false;          // niente esercizi: finita la teoria, finita la run
    RoomCard session_card;             // finita la stanza, in attesa della distrazione
    std::string final_dir;
    int final_target = 18;

    Phase phase = Phase::Intermezzo;
    int hearts = kStartHalves; // in mezzi cuori
    int max_hearts = kStartHalves;
    int deaths = 0;
    double score_unlocked = 0;
    double score_locked = 0;
    int tokens_earned = 0;     // guadagnati in questa run e non ancora spesi
    int megatokens_earned = 0;
    int rooms_cleared = 0;
    double study_seconds = 0; // cronometro della run: solo tempo dentro le stanze

    Room room;
    bool in_room = false; // c'è una stanza aperta (anche se in pausa)

    PausableTimer between; // tempo fuori dalle stanze
    double between_limit = 0; // >0: l'ultimo minuto dopo l'allarme, sul cronometro between; oltre, la run è persa

    BreakKind break_kind = BreakKind::Token;
    double break_start = 0;
    double break_seconds = 0;
    Phase break_return = Phase::Intermezzo;

    double emergency_start = 0;
    Phase emergency_return = Phase::Intermezzo;
    int emergency_streak = 0;
    double alive_at = 0;     // ultimo segno di vita dell'app con la run aperta (salvato ogni pochi secondi)
    double absence_seconds = 0; // quanto l'app è mancata in questa run (chiusa, crash, computer in stop)

    // L'allarme di un timer scaduto: suona finché non si va avanti o non lo si spegne (alarm_dismiss, alarm_press)
    double alarm_start = 0;  // >0: suona da quest'istante
    Phase alarm_phase = Phase::Intermezzo; // la fase il cui timer è scaduto
    double alarm_prompt = 0; // quando compare «sei ancora qui?»
    int alarm_key = 0;       // il tasto che chiede (lettera maiuscola o cifra)
    int alarm_misses = 0;
    int alarm_typed = -1;    // la frase: -1 chiusa, se no quante lettere sono scritte
    double alarm_typed_at = 0; // l'ultimo tasto (o l'apertura): senza tasti per un po' la frase si chiude
    int alarms = 0;          // quanti ne sono suonati (per estrazioni sempre diverse)
    double last_chance = 0;  // >0: break e uscita di emergenza, l'ultimo minuto dopo l'allarme finisce a quest'ora

    std::string end_reason;

    double score() const { return score_unlocked + score_locked; }
    bool has(const std::string& item) const;
    std::vector<std::string> all_items() const; // passivi più gli attivi
    // Lo slot attivo s (0 o 1) e la sua carica
    std::string& slot_item(int s) { return s == 1 ? active2 : active; }
    const std::string& slot_item(int s) const { return s == 1 ? active2 : active; }
    int& slot_charge(int s) { return s == 1 ? charge2 : charge; }
    int slot_charge(int s) const { return s == 1 ? charge2 : charge; }
    // Gli item che non possono uscire di nuovo: quelli posseduti e quelli già in offerta qui (shop, tesoro, diavolo),
    // così un contenitore o un mendicante non regala un item che si sta per comprare o scegliere
    std::vector<std::string> unavailable_items() const;
    void saw(const std::string& item); // segna un item come uscito
    // Il nodo dove ci si trova, se non ancora risolto (stanza in corso, break room, shop, tesoro)
    const Node* current_node() const;
    // Nodi tra cui scegliere (indici nel piano corrente)
    std::vector<int> choices() const;
};

// Identificativo della stanza in corso ("seme_numero"): lega risposte, PDF composti, schede dello storico e il peso
// della stanza per le velocità personali alla stanza giusta anche dopo una chiusura dell'app.
std::string room_id(const Run& r);

// Cosa è successo dentro update(), per suoni e animazioni.
enum class EventType { HalfHeartLost, Death, TimeRevealed, Alarm, RunLost, FloorLost, ShieldUsed, ExamOver };
struct Event {
    EventType type;
    double value = 0;
};

struct RoomResult {
    RoomKind kind = RoomKind::Theory;
    std::string room;           // "seed_stanza": per cambiare dal riepilogo quanto conta per le velocità
    double rate_weight = 1;
    bool measured = false;      // la stanza ha misurato una velocità (teoria o esercizi)
    bool boss = false;
    bool needs_correction = false; // esercizi: prima dei premi c'è l'autocorrezione
    int questions = 0, correct = 0;
    double bonus = 0;              // score in più per le risposte giuste o per l'hardcore senza errori
    double focus_bonus = 0;        // score in più per non essersi distratti
    bool not_studied = false;      // «Non ho studiato davvero»: nessun premio
    double correction_factor = 1;  // autocorrezione oltre il tempo: lo score della stanza cala (fino a 0,5)
    double correction_seconds = 0; // tempo passato a correggere (per il ritmo di studio e la velocità di correzione)
    double correction_study = 0;   // la parte che conta come studio (al più la stima)
    std::vector<std::string> review; // argomenti diventati da ripassare con questa correzione
    bool flawless = false;         // hardcore senza errori
    double actual_seconds = 0;
    double hidden_seconds = 0;
    bool beaten = false;
    double score_gain = 0;
    int tokens = 0;
    bool megatoken = false;
    bool run_completed = false;
    bool checkpoint = false; // partita rapida: piano finito, score incassato
    double cashed = 0;
    int coins = 0;
    std::vector<Offer> loot; // pickup e contenuto dei contenitori trovati
    bool final_won = false;  // boss finale sconfitto
    double grade = 0;        // boss finale ed Enigmista: voto in trentesimi
    bool exam = false;       // l'Enigmista: simulazione d'esame (premi solo se promossi, a salire col voto)
    RoomCard card;           // la sua scheda per il registro
};

using Logger = std::function<void(const std::string& type, const nlohmann::json& data)>;

// Contesto su cui la run agisce.
struct Game {
    World* world = nullptr;
    WorldProgress* progress = nullptr;
    Profile* profile = nullptr;
    Run run;
    Logger log = [](const std::string&, const nlohmann::json&) {};
    std::function<void(const RoomCard&)> card = [](const RoomCard&) {}; // ogni stanza completata: chi tiene il registro la salva
    double coin_multiplier = 1.0; // inflazione: sotto pressione si guadagnano più coins
    MealWindows meals;            // orari di pranzo e cena, dalle impostazioni
    bool debug = false;           // modalità debug: niente attese, tasti per far passare il tempo
};

// Piani della run: quanti li sceglie il giocatore all'inizio (la partita rapida ne aggiunge finché c'è materiale)
// first: indice del primo piano generato (i piani si fanno più ricchi e ramificati man mano che si sale)
std::vector<std::vector<Node>> generate_floors(uint64_t seed, int count, int first = 0);
// Quanto la mappa di un piano viola le regole dei percorsi e dei bivi (0: valida, §4.3)
double map_penalty(const std::vector<Node>& floor);

// carry: run precedente da cui un victory lap eredita item, coins e pickup
void start_run(Game& g, uint64_t seed, int lap, double now, bool quick = false, const Run* carry = nullptr, int floors = 2);
// La mappa della run su argomento è una fila di stanze quanto il materiale che resta: la prima normale; poi un boss se restano
// almeno kTopicBossMinutes con degli esercizi (dopo il boss un'altra normale, e si ripete), se no un'ultima normale. Si
// rifà dopo ogni stanza, con il materiale vero
inline constexpr double kTopicRoomMinutes = 20, kTopicBossMinutes = 45;
// theory_boss: con gli switch i boss sono di teoria, quindi non servono esercizi
std::vector<NodeType> topic_plan(double theory_minutes, double exercise_minutes, bool after_normal, bool theory_boss = false);
// La run rapida: le stanze scelte (da 1 a 10), una dopo l'altra, con una break room ogni 3. Niente boss né victory lap
inline constexpr int kRapidMaxRooms = 10;
void start_rapid_run(Game& g, uint64_t seed, double now, int rooms);
// La run su argomento (DESIGN.md §4.6). Se non c'è niente da fare non parte
bool start_topic_run(Game& g, uint64_t seed, double now, const std::string& topic);
// Le pagine non lette e gli esercizi essenziali non ancora giusti dell'argomento
bool topic_has_material(const World& w, const WorldProgress& p, const std::string& topic);
void resume_checkpoint(Game& g, double now); // partita rapida: riparte dal checkpoint
// 30 punti, divisi in proporzione ai minuti stimati (interi, ai resti più grandi)
std::vector<double> thirty_points(const std::vector<double>& minutes);
// Il voto dai punti presi: in proporzione; un compito da più di 30 punti ha il voto nei punti stessi, fino a 30
double thirtieths(double got, double all);
// Una prova reale come sfida, della durata scelta: i punti del compito o, se non li riporta, divisi come per l'Enigmista
inline constexpr double kRealExamMinutes = 150;
FinalBoss real_exam_boss(const World& w, const RealExam& exam, double minutes);
// Sfida al boss finale: una run di una sola stanza, la prova generata o una reale. Vincere vale il platino.
void start_final_boss(Game& g, uint64_t seed, double now, const FinalBoss& fb);
// Le sessioni di studio su un argomento (DESIGN.md §3.6), fuori dalle run: niente cuori, token, coins o drop. Ignorano i
// prerequisiti. Lo score: i minuti reali, al più il doppio della stima, con il bonus se non ci si è distratti
inline constexpr double kSessionTimeCap = 2.0;
// Le pagine: quelle da leggere, o tutte se è un ripasso. Ritorna false se non ce ne sono
bool start_theory_session(Game& g, uint64_t seed, double now, const std::string& topic, bool review);
// Il prossimo esercizio: il set essenziale; per il ripasso i non essenziali, poi i generati. Vuoto: non ce ne sono
std::string next_session_exercise(const World& w, const WorldProgress& p, const std::string& topic, bool review, double now);
bool start_exercise_session(Game& g, uint64_t seed, double now, const std::string& topic, const std::string& exercise, bool review);
// Il Test del Padrone: una simulazione d'esame fuori dalle run, come l'Enigmista. Con 18 si diventa Padroni; lo score è il
// tempo, con il bonus dell'Enigmista se promossi
void start_master_test(Game& g, uint64_t seed, double now, const std::string& topic, const std::vector<std::string>& exercises,
                       const std::vector<int>& points, double minutes, bool challenge = false);
// Le pagine si leggono in ordine: una si segna solo se la precedente è segnata, e si toglie solo se la successiva non lo è
bool session_page_can_toggle(const Room& room, int page);
bool toggle_session_page(Run& r, int page); // false: non si può ancora
void finish_theory_session(Game& g, double now); // la lettura è finita: si passa alla distrazione (senza pagine lette, si chiude e basta)
double session_score(const Run& r);
void close_session(Game& g, double now);
std::vector<Event> update(Game& g, double now);

// Sceglie un nodo raggiungibile. Una stanza nemico o un boss si aprono subito; shop, tesoro e break room
// restano aperti finché non si esce (leave_node), con il timer tra le stanze che corre.
bool choose_node(Game& g, int index, double now);
void leave_node(Game& g);
// Il tipo che avrà la stanza di un nodo se ci si entra adesso (per la Mappa)
RoomKind predict_kind(const Game& g, const Node& n);

bool can_enter_room(const Game& g);
bool enter_room(Game& g, double now); // apre la stanza del nodo corrente
bool can_clear(const Game& g, double now);
// L'ultimo piano di una run (non rapida) di almeno due piani: il suo boss è l'Enigmista, il boss di fine run (in una
// run da un piano il boss resta quello di fine piano)
bool last_floor(const Run& r);
// Il boss di questo piano è l'Enigmista: ultimo piano, o piano finale della partita rapida, senza gli switch della run
bool enigmista_floor(const Run& r);
// Rimane teoria da leggere in questa run (per la run su argomento, del suo argomento)
bool run_has_theory(const Game& g);
// Uno switch della run è cambiato: la fila di stanze della run su argomento si rifà
void run_switches_changed(Game& g);
// Debug: fa passare `seconds` nella fase corrente (stanza, tra le stanze, break, emergenza)
void debug_skip(Game& g, double seconds);
// Autocorrezione: tempo ragionevole (dipende da quanti quesiti e parti ci sono) e fattore sullo score della stanza
double correction_budget(const Game& g, const Room& room);
// Boss finale (§5.5): una simulazione d'esame, non una run. Il tempo della prova si vede; allo scadere la prova si
// consegna (ExamOver). Il voto (0-30, dato dal Demiurgo o dall'Enigmista sull'elaborato caricato, o da sé) non costa
// cuori: dà score, e se si vince 5 token e il megatoken.
RoomResult submit_final_grade(Game& g, double now, double grade, std::vector<Event>* events = nullptr);
double correction_factor(const Run& r, double now);
// L'autocorrezione conta come studio fino al tempo stimato (Room::correction_study): quanto ne è passato finora (le
// pause non contano). Oltre la stima i cronometri si fermano.
double correction_study_elapsed(const Run& r, double now);
inline constexpr double kCorrectionStudyMargin = 1.25; // la stima con un po' di margine, come il tempo da battere
// Teoria: chiude la stanza e assegna i premi. Esercizi: ferma il tempo e passa all'autocorrezione
// (Phase::Correction, needs_correction = true).
RoomResult clear_room(Game& g, double now);
// Esito dell'autocorrezione, un valore per esercizio nell'ordine di room.exercises.
// credit: per ogni esercizio la parte azzeccata (0..1, per le parti); senza, vale correct. Serve al voto dell'Enigmista
RoomResult submit_correction(Game& g, double now, const std::vector<bool>& correct, std::vector<Event>* events = nullptr,
                             const std::vector<double>* credit = nullptr);
// Il voto (0-30) di una simulazione d'esame: i punti di ogni quesito per la parte azzeccata
double exam_grade(const Room& room, const std::vector<double>& credit);
constexpr double kPassGrade = 18;

// Esercizi scelti per una stanza (indici in world.exercises), fino a coprire target_minutes (DESIGN.md §3.8):
// pesano quanto le capacità escono all'esame, quanto sono deboli, il ripasso a intervalli (uno sbagliato torna
// dopo un giorno, uno giusto sempre più tardi) e una difficoltà adatta alla padronanza. Esposta per i test.
double exercise_priority(const World& w, const WorldProgress& p, const Exercise& e, double now);
std::vector<int> pick_exercises(const World& w, const WorldProgress& p, const std::vector<int>& available,
                                double target_minutes, uint64_t seed, double now = 0);

int available_tokens(const Game& g);
int available_megatokens(const Game& g);
bool take_break(Game& g, double now, int tokens = 1); // break room: spende 1 token (2 con il Doppio espresso)
bool buy_break(Game& g, double now);                  // break room con la Tessera del bar
constexpr int kBarBreakPrice = 25;
int max_break_tokens(const Run& r);
// Quanto dura una pausa (§8): Pace eterna raddoppia tutte, pasti compresi. I tasti mostrano già la durata vera
double pause_factor(const Run& r, bool meal = false);
double token_minutes(const Run& r);     // un token (15 minuti con l'Amaca)
double bar_minutes(const Run& r);       // il break comprato al bar
double megatoken_minutes(const Run& r);
double meal_minutes(const Run& r);
bool skip_break_room(Game& g);

// Shop e tesoro
// slot: con gli slot attivi pieni, quale sostituire con un attivo comprato o scelto (§2); -1 se non serve
int buy(Game& g, int offer, std::vector<Offer>* loot = nullptr, int slot = -1); // 0 ok, 1 coins insufficienti, 2 non disponibile
bool take_treasure(Game& g, int choice, int slot = -1);
// La secret room (§7): dalla porta aperta da un evento (o dalla Sfinge) si entra, nello stesso nodo; il contenuto si
// estrae entrando. Si prende una carta, e si esce con ESCI
bool enter_secret(Game& g);

// Le bombe trascinate (§9): ogni esplosione consuma una bomba (l'idolo del diavolo due), l'esito si estrae dal seed
// della run, del nodo e del bersaglio. I giochi esplosi sono fuori servizio, i mendicanti se ne vanno, il letto brucia, la
// statua resta in macerie, per il resto del nodo
Statue statue_here(const Run& r);
int bombs_for(const Run& r, Target t);
bool is_exploded(const Run& r, Target t);
bool can_explode(const Run& r, Target t);
// Il testo dell'esito ("" se non si può)
std::string explode(Game& g, Target t, double now, std::vector<Offer>* loot = nullptr, std::vector<Event>* events = nullptr);
// Il prezzo di un'offerta nello shop in cui si è (la statua del gatto può dimezzarli o alzarli)
int shop_price(const Run& r, const Offer& o);
bool secret_take(Game& g, int choice, std::vector<Offer>* loot, int slot = -1);
// La bedroom (§6): il letto si usa una volta, per un sonno gratis di kNapMinutes (una pausa, che Pace eterna raddoppia) o
// per un token. Poi si resta nella stanza fino a ESCI
constexpr double kNapMinutes = 5;
double nap_minutes(const Run& r);
bool bed_sleep(Game& g, double now);
bool bed_token(Game& g);
// Un tesoro chiuso si apre solo con una chiave (un terzo dei tesori, deciso alla generazione)
// Lucchetti (§5): shop e tesoro chiedono una chiave dal secondo piano, la sala giochi due. Si arriva al nodo e si sceglie
// se aprirlo (unlock_node) o passare oltre (leave_node); il contenuto si estrae solo quando si apre, e finché il nodo è
// chiuso non si compra, non si prende e non si gioca
struct NodeLock {
    int keys = 0, bombs = 0;
};
NodeLock node_lock(const Run& r, const Node& n);
bool node_locked(const Run& r); // si è davanti a un nodo ancora chiuso
bool unlock_node(Game& g);

// Eventi: false se la scelta non è disponibile (costo non pagabile). L'esito finisce in run.event_result.
bool can_afford(const Run& r, const EventChoice& c);
bool event_choose(Game& g, int choice, std::vector<Offer>* loot, std::vector<Event>* events);
// Sala giochi: 0 slot machine, 1 mendicante, 2 mendicante del sangue. Ritorna l'esito ("" se non si può).
// outcome (slot): 0 niente, 1 tre ciliegie, 2 tre campane, 3 chiave, 4 bomba, 5 jackpot.
constexpr int kSlotPrice = 5, kBeggarPrice = 5;
std::string gamble(Game& g, int game, std::vector<Offer>* loot, std::vector<Event>* events, int* outcome = nullptr);
// Mendicanti: false se se n'è già andato
// Quante donazioni prima che un mendicante regali l'item: da 1 a 20, triangolare (i valori centrali sono i più probabili,
// 1 e 20 escono circa una volta su 110)
class Rng;
int beggar_donations(Rng& rng);
// 1 mendicante, 2 mendicante del sangue, 3 delle chiavi, 4 delle bombe (le giocate 1-4 di gamble)
bool beggar_here(const Run& r, int which);
// La roulette russa: un proiettile in sei camere, il tamburo gira una volta sola. Ogni colpo a vuoto alza il
// moltiplicatore; BANG fa perdere la puntata e un cuore intero (si può morire).
constexpr int kRouletteChambers = 6;
double roulette_multiplier(int pulls);
bool roulette_start(Game& g, int bet);
int roulette_pull(Game& g, std::vector<Event>* events); // 1 a vuoto, 0 BANG, -1 non si può
int roulette_cashout(Game& g, std::vector<Offer>* loot);
// La roulette (europea, 0-36): si mettono fiches su numeri, colori, pari/dispari, metà e dozzine, poi si gira.
enum class WheelBetKind { Number, Red, Black, Even, Odd, Low, High, Dozen1, Dozen2, Dozen3 };
struct WheelBet {
    WheelBetKind kind = WheelBetKind::Red;
    int number = 0; // per Number
    int amount = 0;
};
constexpr int kWheelOrder[37] = {0,  32, 15, 19, 4,  21, 2,  25, 17, 34, 6,  27, 13, 36, 11, 30, 8,  23, 10,
                                 5,  24, 16, 33, 1,  20, 14, 31, 9,  22, 18, 29, 7,  28, 12, 35, 3,  26};
bool wheel_red(int n);
int wheel_payout(const WheelBet& b, int n); // coins restituiti (puntata compresa), 0 se persa
// Gira: toglie le puntate, estrae il numero (in *number) e paga. Ritorna le coins vinte, -1 se non si può.
int wheel_spin(Game& g, const std::vector<WheelBet>& bets, int* number, std::vector<Offer>* loot);
// Il pollo (tipo Crossy Road): si punta, si attraversa una corsia alla volta e il moltiplicatore sale; si può
// incassare quando si vuole, ma se passa una macchina si perde la puntata.
constexpr int kChickenLanes = 8;
double chicken_risk(int lane);          // probabilità di essere investiti nella corsia lane (da 0)
double chicken_multiplier(int lanes);   // vincita dopo aver attraversato lanes corsie
bool chicken_start(Game& g, int bet);
int chicken_step(Game& g);              // 1 attraversata, 0 investito, -1 non si può
int chicken_cashout(Game& g, std::vector<Offer>* loot); // coins vinte
// L'aereo (tipo Aviator): il moltiplicatore sale col tempo finché l'aereo non vola via; bisogna incassare prima.
double aviator_multiplier(double seconds);
bool aviator_start(Game& g, int bet, double now);
double aviator_now(const Run& r, double now); // moltiplicatore attuale (si ferma a quello finale)
bool aviator_flown(const Run& r, double now); // l'aereo è già volato via
int aviator_cashout(Game& g, double now, std::vector<Offer>* loot); // coins vinte (0 se è volato via)
void aviator_settle(Game& g, double now);    // chiude la giocata persa
// Diavolo
// tokens: il patto si paga con kDevilTokens token, se no con un cuore massimo (mai sotto un cuore)
bool devil_take(Game& g, int deal, std::vector<Event>* events, int slot = -1, bool tokens = false);
bool devil_can_pay(const Game& g, bool tokens);
bool devil_free(const Run& r); // Anello del patto: il prossimo patto è gratis
// Rosario: i mendicanti regalano l'item due donazioni prima, almeno dopo una
int beggar_need(const Run& r, int need);
// Il bonus concentrazione di una stanza: raddoppia con le Cuffie antirumore
double room_focus_bonus(const Run& r, int distraction);
// Angel room
// L'angel room (§10.3): dopo il boss, sempre se il piano è senza danni, al 50% (62,5% con il Quadrifoglio) con danni
// fuori dal boss, mai con danni nel boss
constexpr double kAngelChance = 0.5, kAngelLuckyChance = 0.625;
// Un colpo da halves mezzi cuori (un errore, un BANG, il tempo scaduto): Holy mantle para il primo di ogni nodo intero,
// se no passa mezzo cuore alla volta da Piuma e Scudo. I prezzi (mendicante del sangue) non sono colpi
void lose_hit(Game& g, std::vector<Event>& events, int halves);
// Curse of penitence (§10): il piano è una linea retta di 5 o 6 stanze nemico, con una break room a metà e quella di sempre
// prima del boss (che resta quello del piano)
std::vector<Node> penitence_floor(uint64_t seed, int floor, const Node& boss);
bool angel_appears(const Run& r); // finito il boss (r.room), con i danni del piano in r.floor_damage
void open_angel_room(Run& r); // estrae le scelte e ci entra (lo fa il boss; qui per la modalità debug)
bool angel_take(Game& g, int choice, std::vector<Offer>* loot, int slot = -1);
void angel_leave(Game& g);
// Applica un guadagno (apre i contenitori). I contenuti ottenuti finiscono in loot.
// Un attivo nuovo va nel primo slot libero; con gli slot pieni sostituisce lo slot `slot`, o se è -1 aspetta in
// pending_active che si scelga
void gain(Game& g, const Offer& o, std::vector<Offer>* loot, int slot = -1);
// Gli slot attivi: 1, 2 con lo Zaino
int active_slots(const Run& r);
// Prendere l'attivo `item` chiede di scegliere quale sostituire (gli slot sono pieni)
bool needs_slot_choice(const Run& r, const std::string& item);
// Il primo attivo in attesa va nello slot `slot`, al posto di quello che c'era; con -1 lo si lascia (resta già uscito)
bool place_active(Game& g, int slot);

// Item attivo
// Gli attivi (§2): quelli di sempre dentro le stanze; Eucarestia, Blood thirst e King crimson ovunque nella run; Golden
// requiem e False redemption dentro il nodo, prima di uscirne; Redenzione in stanza o in break
bool can_use_active(const Game& g, double now, int slot = 0);
double blood_left(const Run& r, double now); // secondi del tempo del sangue che restano (0: niente)
bool use_active(Game& g, double now, int slot = 0, std::vector<Offer>* loot = nullptr); // loot: il premio di Void
int active_max_charge(const Run& r, int slot = 0);
bool use_megatoken(Game& g, double now);    // ovunque, anche in stanza
// Extra app: l'app è sparita dalle `since` a `now` (chiusa, crash, blackout, computer in stop, schermo spento o bloccato).
// Tutti i tempi sono rimasti fermi da `since` (stanza, tra le stanze, break, emergenza, autocorrezione, allarme) e quel
// tempo si somma al solo timer che corre, quello fuori dall'app: oltre kAbsenceMax in tutto la run è persa. Non usa le
// uscite di emergenza. true se applicata.
bool absence(Game& g, double since, double now, std::vector<Event>* events = nullptr);
// Pranzo e cena: 50 minuti per andare a mangiare, gratis, ovunque come il megatoken; ciascuno solo nella sua finestra
// (Game::meals), una volta al giorno di calendario. Una finestra passata non si recupera
struct MealStatus {
    Meal now = Meal::None;      // il pasto che si può prendere adesso
    Meal next = Meal::Lunch;    // se no, il prossimo che si apre
    bool tomorrow = false;      // ...domani (i pasti di oggi sono finiti)
    int next_from = 0;          // ...dalle (minuti dalla mezzanotte)
    bool famine = false;        // curse of famine: in questo piano pranzo e cena non si possono usare
};
MealStatus meal_status(const Game& g, double now);
bool meal_taken(const Profile& p, Meal m, double now);
bool use_meal(Game& g, double now);
void end_break(Game& g, double now);

bool emergency(Game& g, double now);
void resume_from_emergency(Game& g, double now);
void abandon(Game& g, double now);

// L'allarme
inline bool alarm_ringing(const Run& r) { return r.alarm_start > 0; }
inline bool alarm_snakes(const Run& r, double now) { return r.alarm_start > 0 && now >= r.alarm_start + kAlarmSnakes; }
inline bool alarm_prompt_shown(const Run& r, double now) { return r.alarm_start > 0 && now >= r.alarm_prompt; }
// Spento (la frase scritta, o il tasto giusto): si torna dov'era, con kLastChance per andare avanti
void alarm_dismiss(Game& g, double now);
// Un tasto premuto mentre «sei ancora qui?» è visibile: 1 giusto (allarme spento), 0 sbagliato, -1 terzo errore (run
// persa), 2 non contava
int alarm_press(Game& g, int key, double now, std::vector<Event>* events = nullptr);
void alarm_muted(Game& g, double now, std::vector<Event>* events = nullptr); // volume tolto troppo a lungo: run persa
// Quanto resta dell'ultimo minuto dopo l'allarme (<0: non c'è)
double last_chance_left(const Run& r, double now);
// Una run appena avviata, ancora all'ingresso del primo piano (nessun nodo scelto, nessuna stanza): se ne può uscire
// senza perderla, come se non fosse partita. Non i victory lap (portano oggetti e coins della run prima) né la prova finale.
bool can_leave_unstarted(const Run& r);
// Esce da una run così: niente run persa, niente score; il registro lo annota. false se non si può.
bool leave_unstarted(Game& g);

// Stato derivato per l'interfaccia
double room_elapsed(const Run& r, double now);
double between_elapsed(const Run& r, double now);
double break_remaining(const Run& r, double now);
double overrun_elapsed(const Run& r, double now);
double absence_left(const Run& r);
bool time_revealed(const Run& r);

} // namespace st
