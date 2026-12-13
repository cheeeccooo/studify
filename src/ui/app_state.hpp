#pragma once
// Lo stato dell'app (struct App, uno solo, `app`) e le funzioni che le schermate si scambiano. Ogni schermata è una
// funzione draw_* chiamata a ogni frame da app.cpp: legge e cambia lo stato, chiama le regole del core (st::) e
// disegna con i mattoni di ui.hpp. Le dichiarazioni in fondo sono raggruppate per file.
#include <cmath>
#include <map>
#include <future>
#include <memory>
#include <optional>
#include <random>
#include <functional>
#include <set>
#include <string>
#include <vector>

#include <raylib.h>

#include "ai/chat.hpp"
#include "ai/demiurge.hpp"
#include "ai/forge.hpp"
#include "ai/master.hpp"
#include "ai/process.hpp"
#include "core/inflation.hpp"
#include "core/paths.hpp"
#include "core/run.hpp"
#include "core/settings.hpp"
#include "save/archive.hpp"
#include "world/history.hpp"
#include "world/registry.hpp"
#include "ui/audio.hpp"
#include "ui/math.hpp"
#include "ui/pdf_view.hpp"
#include "ui/ui.hpp"

namespace sapp {

using namespace st;
namespace col = ui::col;

enum class Screen { Title, Slots, Start, Worlds, WorldDetail, WorldEdit, NewWorld, QuickPlay, Settings, Shop, Run, Library, Debug, DebugRooms, DebugRates, DebugRuns, DebugProgress, Stats, Master, History, Summary, Monitor, Preview };
struct Segment {
    std::string source;
    int first = 0, last = 0; // pagine fisiche del PDF (1 = prima)
};
std::vector<Segment> room_segments(const Room& room); // le pagine della stanza, per tratti di file
enum { kTopicBarAll = 0, kTopicBarTheory = 1, kTopicBarExercises = 2 }; // quale barra mostrano gli argomenti
enum class Overlay { None, Distraction, Clear, Death }; // la domanda sulla distrazione, il riepilogo di fine stanza e la morte, sopra tutto

// ---------------------------------------------------------------- pezzi di stato con un nome

// Riepilogo di un world per gli elenchi, senza tenerlo tutto in memoria
struct WorldEntry {
    std::string dir;
    std::string name;
    bool built = false;    // world.json c'è (se no è in costruzione)
    std::string error;     // world.json non leggibile
    int pages_total = 0;
    int pages_done = 0;
    int exercises = 0;
    int capabilities = 0;
    double platinum_progress = 0; // 0..1 verso il platino
    double dead_god_progress = 0; // 0..1 verso il Dead God
    bool has_platinum = false, has_dead_god = false;
    int stars = 0, diamonds = 0; // per il supermarket
    std::string exam_date;
    bool quick = false;  // partita rapida (cartella quick/)
    bool parked = false; // partita rapida salvata a un checkpoint
};

// Le risposte date nella stanza di esercizi trascritti (screens_quiz.cpp), per esercizio una voce per parte
struct QuizState {
    std::string key;       // la stanza a cui si riferisce (room_id)
    int current = 0;       // esercizio mostrato
    float scroll = 0, content_h = 0;
    float list_scroll = 0; // l'elenco degli esercizi nella colonna
    int list_follow = -1;  // l'esercizio che l'elenco ha già portato in vista
    std::map<std::string, std::vector<int>> vf;               // vero/falso: -1 senza risposta, 0 falso, 1 vero
    std::map<std::string, std::vector<ui::TextField>> open;   // aperte: l'appunto
    std::map<std::string, std::vector<int>> know;             // aperte, durante la stanza: -1 niente, 0 non la so, 1 la so
    std::map<std::string, std::vector<int>> self;             // aperte, in autocorrezione: -1 da valutare, 0 sbagliata, 1 giusta
    std::map<std::string, std::vector<int>> note_on;          // aperte: il riquadro dell'appunto è aperto
    bool overview = false; // autocorrezione: soluzioni nascoste, le risposte a colpo d'occhio
    float overview_scroll = 0, overview_h = 0;
};

// Lo storico del world (screens_history.cpp)
enum class HistoryTab { Theory, Exercises, Exams };
// Gli elenchi dello storico: uno per scheda, più gli esami divisi per chi li fa
enum HistoryList { kListTheory, kListExercises, kListExams, kListExamsBoss, kListExamsPadrone, kListExamsEnigmista, kListExamsDemiurge, kListCount };
struct HistoryItem {
    std::string group;     // per argomento o per fonte: il gruppo
    std::string group_key; // l'ordine dei gruppi
    std::string title, subtitle;
    std::string status;    // il riquadro a destra della riga ("DA FARE", "4/7", "24/30")
    Color status_color{};
    double t = 0;
    bool pending = false;  // non ancora fatta (prova finale pronta)
    std::string path;      // il file, o la cartella della prova pronta; esercizi: "ex:<id>"
    int section = 0;       // esercizi: 0 nel set essenziale, 1 fuori dal set (sbiadito), 2 scritto dall'AI
    nlohmann::json data;   // esercizi: id e tentativi, dal più recente
    st::HistoryEntry entry; // stanze ed esami
};
struct HistoryState {
    HistoryTab tab = HistoryTab::Theory;
    int exam_kind = 0;   // esami: 0 boss di fine piano, 1 Padrone, 2 Enigmista, 3 Demiurgo
    int order = 0;          // ogni scheda: 0 per data (dal più recente), 1 per argomento, 2 per fonte
    bool only_core = false; // esercizi: solo il set essenziale
    int selected = -1;
    int attempt = 0;     // esercizi: il tentativo che si vede
    float list_scroll = 0, list_h = 0, detail_scroll = 0, detail_h = 0;
    std::string confirm; // l'elemento in attesa della conferma di eliminazione
    double confirm_until = 0;
    bool dirty = true;   // da rileggere dal disco
    std::vector<HistoryItem> items[kListCount];
    std::set<std::string> open_groups; // esercizi: gli argomenti o le fonti aperte
    std::string reveal;                // esercizi: l'esercizio da mostrare (cliccato in una stanza)
    bool scroll_to_selected = false;   // esercizi: l'elenco scorre fino all'esercizio scelto
};

// Il form di un world o una partita rapida nuovi (screens_world_forms.cpp)
struct NewWorldForm {
    ui::TextField name, material, exam_date, target_grade, cfu;
    std::vector<std::string> files; // file scelti uno per uno (vuoto: si usa la cartella)
    std::string error;
    bool quick = false;
};
// Le impostazioni di un world già costruito: esame, nome, materiale da aggiungere
struct WorldEditForm {
    std::string dir; // world aperto nel form (vuoto: da caricare)
    ui::TextField name, exam_date, exam_type, target_grade, cfu;
    std::vector<std::string> material; // file e cartelle da aggiungere
    std::string error;
};

// La consegna del boss finale: cosa si vede a destra
enum class ExamView { Correction, Exam, Solutions };

// La chat con il Demiurgo (screens_chat.cpp): la finestra laterale, lo storico e il riquadro da catturare
enum class ChatCapture { None, Selecting, Placed }; // si sta disegnando il riquadro; il riquadro c'è e si aggiusta
struct ChatState {
    bool open = false;
    std::string viewing;           // lo screenshot aperto in grande sopra l'app (vuoto: nessuno)
    bool history = false;          // lo storico delle chat al posto della conversazione
    bool chats_loaded = false;     // lo storico è stato letto dal disco
    ai::Chat current;              // la chat aperta (anche vuota, non ancora salvata)
    std::vector<ai::Chat> chats;   // lo storico, dalla più recente
    ui::TextField composer;
    std::vector<std::string> attachments; // gli screenshot pronti per la prossima domanda
    std::future<ai::ChatReply> job;
    std::shared_ptr<std::atomic<bool>> cancel;
    float scroll = 0, content_h = 0, history_scroll = 0, history_h = 0;
    bool follow = true;            // la conversazione resta in fondo (finché non si scorre su)
    std::string confirm;           // la chat in attesa della conferma di eliminazione
    double confirm_until = 0;
    ChatCapture capture = ChatCapture::None;
    Rectangle capture_rect{};
    Vector2 drag_start{};
    Rectangle drag_from{};         // il riquadro all'inizio del trascinamento
    int drag_mode = -1;            // -1 niente; 0 sposta; 1..8 i bordi e gli angoli
    bool grab_pending = false;     // la spunta è stata premuta: al prossimo frame si ritaglia lo schermo
};

// Un export o un import in sottofondo: un file di salvataggio intero o un world (screens_files.cpp)
struct ArchiveResult {
    bool ok = false;
    std::string path;  // lo zip scritto, o la cartella del world importato
    std::string error;
};
struct ArchiveJob {
    std::string label; // "Esporto il file 2..."
    std::shared_ptr<st::ArchiveProgress> progress;
    std::future<ArchiveResult> job;
    bool running() const { return job.valid(); }
};

// La schermata dei tre file di salvataggio
struct SlotSummary {
    bool empty = true;
    int worlds = 0, quick = 0;
    double score = 0, study_seconds = 0;
    int runs = 0;
    double last = 0; // l'ultima volta che è stato salvato
};
struct SlotsState {
    bool loaded = false;
    SlotSummary slots[st::kSaveSlots];
    ArchiveJob job;
    int job_slot = 0;
    bool job_import = false;
    std::future<std::vector<std::string>> picker; // l'archivio da importare
    std::shared_ptr<std::atomic<bool>> picker_cancel;
    int picker_slot = 0;
    std::string replace_zip; // un archivio da importare in un file che non è vuoto: si chiede prima
    int replace_slot = 0;
};

struct Particle { // i coriandoli
    Vector2 p, v;
    Color c;
    float rot, vr, size;
};

// ---------------------------------------------------------------- lo stato dell'app

struct App {
    // Cartelle e file
    std::string root;     // le risorse del gioco, di sola lettura (data/, assets/, microtex/)
    std::string data_dir; // i dati di chi gioca: i tre file di salvataggio (core/paths.hpp)
    int slot = 0;         // il file di salvataggio aperto (1..3; 0 nessuno: menu principale e scelta del file)
    std::string slot_dir; // la sua cartella: save/, worlds/, quick/
    std::string save_dir; // slot_dir/save: profilo, statistiche, impostazioni, log, run, chat
    bool close_slot = false; // si torna al menu principale: il file si chiude alla fine del frame
    SlotsState slots;
    std::string profile_path, run_path, log_path, settings_path;

    // Ciò che sopravvive alle run
    Settings settings;
    Profile profile;
    std::vector<RewardDef> shop; // i premi del supermarket
    std::string shop_error;
    nlohmann::json pending_record; // le risposte date nella stanza che si sta chiudendo: vanno nella sua scheda
    bool shop_inflation_open = false; // il riquadro dell'inflazione aperto, nel supermarket
    int topic_bar_mode = kTopicBarAll; // quale barra mostrano gli argomenti: tutto, teoria o esercizi
    Inflation inflation;         // tutti i world con una data d'esame (DESIGN.md §13)
    std::string claude_version;  // vuota = Claude Code non trovato
    std::string pdf_problem;     // pdftoppm assente o senza JPEG: Claude Code non legge i PDF

    // I world
    std::vector<WorldEntry> worlds;
    std::map<std::string, std::pair<long long, WorldEntry>> world_cache; // dir -> (mtime di world.json, riepilogo)
    double worlds_refreshed = 0;
    World world; // il world aperto (dettaglio o run)
    WorldProgress progress;
    bool has_world = false;
    std::string world_error;
    std::string detail_dir; // il world mostrato nel dettaglio (anche se non ancora costruito)

    // Claude al lavoro
    std::unique_ptr<ai::Demiurge> demiurge;
    bool demiurge_reload = false;          // sta aggiornando un world già costruito: a fine lavoro si ricarica
    bool demiurge_watch = false;           // a fine lavoro (anche di un world nuovo) si rileggono i world e l'inflazione
    std::unique_ptr<ai::BossForge> forge;  // prova del boss finale, o esercizi per le lacune
    std::vector<std::string> forge_topics; // argomenti per cui la forgia sta scrivendo esercizi (mancavano)
    std::future<ai::MasterResult> master_job;       // sunto e Test del Padrone in sottofondo
    std::string master_job_topic;
    std::shared_ptr<std::atomic<bool>> master_cancel;
    std::string master_topic;                       // l'argomento della schermata di Completa ora
    int master_view = 0;                            // a che schermata: il sunto, gli esercizi, il test
    bool master_challenge = false;                  // Sfida il Padrone: solo il test, e superato vale il diamante
    bool master_consult = false;                    // CONSULTA SUNTO: Completa ora superato, sunto ed esercizi da rileggere
    bool debug_demiurge = false;                    // modalità debug: la sfida al Demiurgo sbloccata a qualsiasi percentuale
    bool debug_ask = false;                         // a fine giocata in modalità debug: si chiede se salvarla
    bool debug_answered = false;                    // si è risposto: close_run chiude davvero
    std::function<void()> debug_on_save;            // ciò che si fa solo se la si salva
    std::future<ai::FigureResult> figure_job;
    std::string figure_job_ex;
    std::map<std::string, ai::FigureResult> figures;
    // Trascrizioni 1:1 delle soluzioni originali (world costruiti prima che le trascrizioni lo fossero): già lette, in
    // coda, in corso (una alla volta), non riuscite
    std::map<std::string, std::vector<ai::OriginalPart>> originals;
    std::vector<std::string> original_queue;
    std::string original_job_ex;
    std::future<ai::OriginalResult> original_job;
    std::map<std::string, std::string> original_error;

    // La run
    Game game;
    bool has_run = false;
    bool sandbox = false; // test di una stanza dal menu debug: non si salva niente (screens_debug.cpp)
    bool absence_notice = false; // al ritorno da fuori dall'app (chiusa, crash, stop) va detto quanto ne resta
    bool away = false;           // adesso nessuno vede l'app (schermo spento o bloccato, stop): i tempi sono fermi
    // Cosa si stava facendo nella stanza (pagina del PDF, risposte, appunti, autocorrezione): salvato a parte in
    // save/room_ui.json, così una chiusura o un crash non lo perdono. Si rimette a posto se la stanza è la stessa.
    nlohmann::json room_ui = nlohmann::json::object();
    // Per annunciare oggetti nuovi e cambi dei cuori massimi, da qualunque parte arrivino
    std::vector<std::string> known_items;
    int known_max_hearts = -1;
    std::string known_run;

    // La stanza in corso
    ui::PdfView room_view;     // il PDF della stanza (teoria), o quello composto degli esercizi
    std::string room_view_key; // stanza (e file) a cui si riferisce
    int room_segment = 0;      // file mostrato, se la stanza di teoria ne attraversa più d'uno
    std::string ex_key;        // stanza per cui sono pronti i PDF composti
    std::string ex_pdf, sol_pdf;
    float ex_scroll = 0;
    std::vector<int> marks;          // autocorrezione sul PDF: -1 da valutare, 0 sbagliato, 1 giusto
    std::vector<double> self_points; // autocorrezione della prova del Demiurgo: i punti di ogni quesito (-1 da valutare)
    bool show_solutions = true;      // autocorrezione sul PDF: le soluzioni (o i testi)
    QuizState quiz;
    bool rate_switch_in_hud = false;   // la finestra è stretta: lo switch delle velocità sta nella barra in alto
    bool correction_full_told = false; // l'avviso "tempo stimato per correggere finito" è già stato dato
    std::map<std::string, bool> sol_source;    // esercizio#parte -> la fonte (pagine del PDF) aperta sotto lo svolgimento
    std::map<std::string, bool> sol_collapsed; // esercizio#parte -> la soluzione chiusa
    bool sol_fold_all = true;                  // le soluzioni partono chiuse; APRI TUTTE / CHIUDI TUTTE lo cambia
    // Il capitolo di teoria aperto accanto agli esercizi (argomento; vuoto = chiuso), o a tutto schermo
    std::string theory_topic, theory_key;
    std::vector<std::string> theory_topics; // gli argomenti dell'esercizio da cui lo si è aperto
    bool theory_full = false;
    ui::PdfView theory_view;
    std::string figure_ex; // la finestra "genera grafico": esercizio mostrato (vuoto: chiusa)
    std::string node_text; // esito dell'ultima azione in un evento o in sala giochi
    std::string node_loot;
    std::vector<Offer> node_loot_items; // lo stesso, da disegnare in icone
    double node_loot_t0 = 0;
    std::string slot_item;                 // attivo comprato o scelto in attesa dello slot da sostituire
    std::function<void(int)> slot_done;    // cosa fare scelto lo slot
    int esc_slot = -1;                     // Esc key in attesa di conferma: il suo slot
    // Le bombe trascinate (§9): mentre si trascina gli altri tasti sono spenti; i bersagli si registrano a ogni frame
    bool bomb_drag = false;
    std::vector<std::pair<Target, Rectangle>> bomb_targets;
    struct Boom {
        Vector2 p;
        double t0;
    };
    std::vector<Boom> booms;
    double redemption_t0 = -10; // Redenzione: il lampo dorato
    double void_t0 = -10;       // Void: il buco nero
    Vector2 void_at{0, 0};
    std::vector<Offer> void_loot; // il premio, sputato a fine animazione

    // La sfida al Demiurgo (o all'Enigmista): la prova e la consegna dell'elaborato
    bool exam_pdf = true;            // la prova: nel PDF (true) o nell'interfaccia dell'app
    std::future<bool> fake_exam_job; // la prova finta (quesiti del world) che si compila in PDF
    std::vector<std::string> exam_files; // l'elaborato (foto o PDF)
    std::future<ai::GradeResult> grade_job;
    std::optional<ai::GradeResult> grade;
    bool self_grade = false; // senza Claude: autocorrezione come nelle altre stanze
    ExamView exam_view = ExamView::Exam;
    std::future<std::vector<std::string>> exam_picker;      // la finestra di sistema per l'elaborato
    std::shared_ptr<std::atomic<bool>> exam_picker_cancel;  // chiude la finestra se si esce dalla consegna o dall'app

    // Le schermate fuori dalla run
    Screen screen = Screen::Title;
    float scroll = 0;                   // lo scorrimento della schermata (elenchi, settings, test)
    float detail_scroll[3] = {0, 0, 0}; // riquadri del dettaglio del world: argomenti, Demiurgo, quanto manca
    NewWorldForm form;
    WorldEditForm edit;
    ui::TextField claude_field;         // Settings: il comando di Claude Code
    std::string topic_panel;            // argomento aperto nel dettaglio del world
    HistoryState history;
    ui::PdfView lib_view; // libreria del world
    int lib_selected = -1;
    float lib_scroll = 0;
    std::string floors_for;   // world per cui si sta scegliendo quanti piani fare
    int floors_pick = 2;      // piani scelti (1 facile ... 4 estremo)
    double floors_pick_t = 0; // quando è cambiata la scelta (il colore arriva sfumando)
    bool floors_rapid = false; // al posto dei piani si scelgono le stanze della run rapida
    // Sfida il Demiurgo: il world per cui si sceglie la prova, e la prova reale da proporre
    std::string challenge_for;
    double challenge_t0 = 0;
    std::optional<RealExam> challenge_exam;
    int challenge_real_left = 0, challenge_real_all = 0;
    double challenge_minutes = kRealExamMinutes; // la durata scelta per la prova reale
    int rapid_rooms = 3;
    std::string material_checked; // il form: cartella già contata
    int material_files = -1;
    std::future<std::vector<std::string>> picker; // la finestra di sistema per scegliere il materiale
    bool picker_folder = false;
    std::shared_ptr<std::atomic<bool>> picker_cancel; // la finestra del materiale: si chiude con l'app
    bool picker_left_fullscreen = false;              // lo schermo intero tolto per la finestra, da rimettere
    std::future<std::vector<std::string>> archive_picker; // l'archivio di un world da importare
    std::shared_ptr<std::atomic<bool>> archive_picker_cancel;
    bool archive_picker_quick = false;
    ArchiveJob world_job;          // export o import di un world
    bool world_job_import = false;
    std::string import_zip;        // un world con la stessa cartella c'è già: SOSTITUISCI o COME COPIA
    std::string import_name, import_dir;
    double fullscreen_pending_until = 0;              // schermo intero chiesto: la transizione non è ancora finita

    // Sopra tutto: riepilogo di fine stanza, morte, avvisi, coriandoli
    Overlay overlay = Overlay::None;
    // Alla fine di ogni stanza, prima dei premi: quanto ci si è distratti. close chiude davvero la stanza, con la risposta
    struct {
        std::function<void(double)> close;
        bool can_skip = false;       // «Non ho studiato davvero»: non per le prove con un voto
        int chosen = -1, predicted = 0;
        double seconds = 0, est_seconds = 0;
    } distraction_ask;
    double overlay_t0 = 0;
    RoomResult last_clear;
    double death_lost = 0;
    std::vector<Particle> particles;
    double hurt_until = 0;    // il bordo rosso dopo un mezzo cuore perso
    double confirm_until = 0; // conferme a doppio clic (abbandono, eliminazione)
    std::string confirm_dir;  // cosa si sta per confermare (un world da eliminare, "meal", "reset:all"...)
    std::string toast;
    double toast_until = 0;
    ChatState chat;
    bool enter_consumed = false; // Invio vale per un solo tasto per frame
    double last_save = 0;
    bool quit = false;

    audio::Sounds snd{};
    std::mt19937_64 rng{std::random_device{}()};
};

extern App* app;

// ---------------------------------------------------------------- app.cpp: stato, salvataggi, world e run

double now_s();
void save_all();
void save_settings_now();
void save_room_ui();
bool open_world(const std::string& dir); // carica world e progresso
void refresh_worlds(bool force = false);
void refresh_inflation(); // ricalcola pressione, tasso di cambio e moltiplicatore delle coins
void go(Screen s);
void show_toast(const std::string& s, double seconds = 3.5);
bool run_active();
void start_new_run(int lap, bool quick = false, const Run* carry = nullptr, int floors = 2);
bool is_quick_dir(const std::string& dir);
void close_run();
void start_topic_session(const std::string& topic, bool exercises, bool review); // una sessione di studio su un argomento
void start_quick_topic_run(const std::string& topic);
void start_new_rapid_run(int rooms); // la run su argomento
void end_topic_session();                    // la sessione è finita: si torna al suo argomento
void remember_run_start(bool continuing = false); // com'è tutto adesso: se la run si scarta, si torna qui
void discard_run();                          // modalità debug: la giocata sparisce come se non fosse partita
void draw_debug_save_prompt();               // modalità debug, a fine giocata: SALVA o NON SALVARE
void debug_answer(bool save);                // la risposta: si tiene o si toglie tutto
std::string parked_run_path(const std::string& world_dir);
void park_run();                             // partita rapida: salva al checkpoint ed esce
bool resume_parked(const std::string& dir);  // riprende una partita rapida salvata
// La scheda della stanza che si chiude nello storico del world (prima di submit_correction/submit_final_grade)
void record_room_history(double now, const std::vector<bool>& ok, const nlohmann::json& extra = nlohmann::json::object());
void spawn_confetti(int n);
void handle_events(const std::vector<Event>& events); // suoni, avvisi e overlay per ciò che è successo nel core
void start_demiurge(const std::string& world_dir, bool ignore_wait = false);
ai::Status demiurge_status(const std::string& world_dir);
// Elimina un world o una partita rapida con tutto il suo contenuto. false con *error se non si può.
bool delete_world(const std::string& dir, std::string* error);
// Riparte da zero su un world o una partita rapida, senza ricostruirli: pagine, esercizi, platino e run salvata.
// Restano la velocità personale (niente nuova calibrazione) e tutto quello che il Demiurgo ha scritto.
bool reset_world_progress(const std::string& dir, std::string* error);
// Riparte da zero su tutto: profilo (score, token, statistiche), progressi e velocità di ogni world e partita
// rapida, storico, run e partite salvate, log. Restano settings e materiale; non si recupera.
bool reset_everything(std::string* error);
// Avvisa degli argomenti tornati da ripassare e, se serve, fa scrivere esercizi al Demiurgo
void announce_review(const RoomResult& res);

// Widget comuni
bool btn(Rectangle r, const std::string& label, bool enabled = true, Color base = col::red, float size = 22); // con il clic
bool enter_pressed();
bool back_pressed(); // Esc
std::string fmt_when(double t); // "il 14/10 alle 19:01" per un istante futuro (stringa vuota se è passato)
int days_until(const std::string& date);
const Page& page_at(int idx);
void draw_title(const std::string& title, const std::string& subtitle = "");
std::string world_name(const std::string& dir);

// ---------------------------------------------------------------- screens_chat.cpp: la chat con il Demiurgo

// Ogni frame, sopra la schermata: la linguetta sul bordo destro, la finestra se è aperta, il riquadro da catturare
void draw_chat(double now);
// La larghezza per le schermate: la finestra meno la striscia a destra dove sta la linguetta della chat
float app_width();
// La chat prende il mouse (è sopra la finestra, o si sta disegnando il riquadro): la schermata sotto non reagisce
bool chat_blocks_app();
// Appena prima della chat e sopra tutto il resto: se la spunta è stata premuta, ritaglia lo schermo nel riquadro e
// lo allega. Va chiamato quando il frame ha la sola schermata (senza finestra della chat né riquadro)
void chat_grab_if_pending();
void chat_shutdown(); // ferma la risposta in corso e libera le immagini
void chat_demo(const std::string& what); // chat, chathistory, chatcapture: per gli screenshot

// ---------------------------------------------------------------- demo.cpp: gli hook per le prove e gli screenshot

// STUDIFY_DEMO=<schermata>: apre direttamente una schermata o una situazione di gioco. Vedi README.
void apply_demo(const std::string& demo, double now);
bool math_demo_active();
void draw_math_demo(); // STUDIFY_DEMO=math: un campione di testo con formule

// ---------------------------------------------------------------- platform.cpp: finestra e sistema

// La finestra di sistema per scegliere file (materiale o elaborato). Su macOS il pannello nativo, modale: il risultato
// è pronto subito. Altrove in sottofondo, togliendo lo schermo intero finché è aperta (picker_watch lo rimette);
// *cancel la chiude
std::future<std::vector<std::string>> open_picker(bool folder, st::proc::Pick kind, std::shared_ptr<std::atomic<bool>>* cancel);
void picker_watch(bool closing); // ogni frame, e alla chiusura dell'app
// Lo schermo intero: su macOS quello di sistema (un desktop suo, si passa scorrendo con le dita), altrove senza bordi
void set_fullscreen(bool on);
// Ogni frame: l'impostazione segue lo schermo intero vero (il tasto verde su macOS, F11 altrove lo cambiano)
void fullscreen_sync();

// ---------------------------------------------------------------- schermate fuori dalla run

void open_slot(int slot, double now); // app.cpp: carica il file di salvataggio e va alla home
void draw_title_screen(double now);   // screens_files.cpp: il menu principale e la scelta del file
void draw_slots(double now);
void export_world_async(const std::string& dir); // le schede dei world: ESPORTA
void pick_world_archive(bool quick);             // IMPORTA
void import_world_archive(const std::string& zip, bool quick); // anche trascinato sulla finestra
void draw_world_archive_status(float W, float H); // l'export o l'import in corso, e la domanda se il world c'è già
void archive_watch(bool closing);                 // ogni frame: i lavori in sottofondo e le finestre dei file
void draw_start(double now);      // screens_menu.cpp
void draw_worlds(double now);
void draw_quick_play(double now);
void draw_settings(double now);
void draw_shop(double now);
void draw_world_detail(double now); // screens_world.cpp
void draw_library(double now);
void draw_new_world(double now);    // screens_world_forms.cpp
void draw_world_edit(double now);
void draw_history(double now);      // screens_history.cpp
void draw_topic_row(Rectangle row, const TopicProgress& tp, const TopicBars& bars, int mode); // screens_knowledge.cpp
void draw_topic_panel(double now);
void draw_challenge_choice(double now); // Sfida il Demiurgo: la sua prova o una reale
// I punti come si scrivono: "8", "6.5"
inline std::string points_text(double p) { return ui::fmt_num(p, p == std::floor(p) ? 0 : 1); }
void draw_crown(Vector2 c, float r, Color color);       // l'icona del Padrone
void draw_topic_badge(Vector2 c, float r, int badge);   // le stelline (1-3, a triangolo) o il diamante di un argomento
void draw_debug(double now);        // screens_debug.cpp
void draw_debug_rooms(double now);
void draw_debug_rates(double now);  // screens_rates.cpp
float draw_world_picker(float x, float y, float W, int quick = -1); // quick: -1 tutti, 0 i world, 1 le partite rapide
void draw_debug_runs(double now);   // screens_runs.cpp
void draw_debug_progress(double now); // screens_progress.cpp
void draw_stats(double now);        // screens_stats.cpp
void draw_session_reading(double now); // screens_session.cpp
void draw_session_end(double now);
void draw_master(double now);          // screens_master.cpp
void draw_master_end(double now);
void open_master(const std::string& topic, int view, bool challenge, bool consult = false);  // Completa ora (dallo step salvato), Sfida il Padrone o CONSULTA SUNTO
void pump_master();                    // il lavoro in sottofondo: quando finisce, ricarica il world se è cambiato
void draw_rates_panel(Rectangle r, const World& w, double now, bool with_eta); // screens_rates.cpp
std::string next_page_text(const World& w, const WorldProgress& p); // "Prossima pagina: p. 36 di ..."; vuota se sono finite (screens_stats.cpp)
void draw_sandbox_banner(double now);
void sandbox_end();                   // fine del test: tornano profilo, progresso e run veri
void debug_test(const std::string& what, double now); // avvia un test (per gli screenshot)

// ---------------------------------------------------------------- la run

// screens_run.cpp: la schermata della run (barra in alto, fasi, fine run), overlay, avvisi
void draw_run(double now);
void draw_secondary_actions(double now, float y, bool allow_megatoken, float x = -1, float w = 0); // emergenza, megatoken, pasto
void draw_overlay(double now);
// Ferma il tempo e chiede la distrazione; poi close(now) chiude la stanza. La sfida al Demiurgo non lo chiede
void ask_distraction(double now, std::function<void(double)> close);
void answer_distraction(double now, int halves, bool not_studied);
// "~1h 30m con distrazione", vuoto se non cambia niente (distrazione media a zero)
std::string with_distraction(double minutes, double now);
std::string distraction_dots(double share);
void update_particles(float dt);
void draw_hurt_flash(double now);
void draw_toast(double now);
std::string window_title(double now);
inline constexpr float kRunContentTop = 190; // sotto la barra in alto: da dove parte il contenuto delle fasi
// Quanto conta una stanza per le velocità personali: tre posizioni (CONTA, POCO, NO). always: anche quando l'input
// dell'interfaccia è sospeso (sopra il riepilogo). Ritorna true se si è cambiato
inline constexpr float kRateSwitchW = 198;
bool rate_switch(float x, float y, double& weight, bool always = false);
void room_rate_switch(float x, float y); // lo switch della stanza in corso, con l'etichetta sopra
// Ogni frame: i timer che scadono suonano una volta (fine della stima e del tempo per correggere)
void timer_sounds(double now);
// Fine stanza: la fanfara, o per la sfida al Demiurgo e per l'Enigmista il suono della vittoria o della sconfitta
void play_clear_sound();
// Fine dell'autocorrezione di una stanza di esercizi: la scheda nello storico, i premi dal core, suoni e riepilogo
void finish_correction(double now, const std::vector<bool>& ok, const std::vector<double>* credit, const nlohmann::json& extra);

// screens_summary.cpp: il riepilogo dello studio, nel menu (oggi, in piccolo) e nella sua pagina
void draw_summary_mini(Rectangle r, double now);
void draw_summary(double now);
void draw_monitor(double now); // screens_menu.cpp: Monitoraggio (rates, gestisci run, progressi)
void draw_preview(double now); // preview2d.cpp: TEST NEW FEATURE, le stanze 2.5D in 2D da provare
void preview_demo(int test, int state); // la prova n, con uno stato già avviato (per gli screenshot)
void draw_node_symbol(const Node& n, Vector2 c, float rad);
void summary_demo(int period, int back);
// La serie dei giorni di fila: il riquadro nel menu, e sopra tutto la festa o la scala dei traguardi
void draw_streak_box(Rectangle r, double now);
void draw_streak_party();
bool streak_party_active();

// icons.cpp: le icone della run (item, pickup, contenitori, eventi, mendicanti), disegnate in un quadrato di lato s
// centrato in c; t (secondi) le anima
void draw_item_icon(const std::string& id, Vector2 c, float s, float t);
void draw_goods_icon(const Offer& o, Vector2 c, float s, float t);
// Le forme di un'icona invece del disegno (per rifarla in 3D): cerchio (u, v, r), rettangolo (u, v, w, h, arrotondato),
// linea (u1, v1, u2, v2, spessore), triangolo (sei coordinate), anello (u, v, r, spessore); coordinate dell'icona, centro 0
struct IconShape {
    enum Kind { Circle, Rect, Line, Tri, Ring } kind;
    float a[6];
    Color c;
};
std::vector<IconShape> capture_icon(const std::function<void()>& draw); // draw disegna l'icona al centro {0,0}, grande 1
void draw_event_icon(const std::string& id, Vector2 c, float s, float t);
// kind: 0 il mendicante, 1 del sangue, 2 delle chiavi, 3 delle bombe
void draw_beggar_icon(Vector2 c, float s, float t, int kind, bool gone);
// Le statue delle stanze (§9.2), sul piedistallo; broken: il piedistallo rotto con le macerie
void draw_statue(Statue st, Vector2 c, float s, float t, bool broken);
// Il cratere fumante al posto di un mendicante, il fumo che sale da un relitto
void draw_crater(Vector2 c, float s, float t);
void draw_smoke(Vector2 c, float s, float t);
// Le maledizioni (§10): nome, cosa fanno, icona; una fila di icone con il nome al passaggio del mouse (ritorna la x dopo)
std::string curse_name(int curse);
std::string curse_desc(int curse);
void draw_curse_icon(int curse, Vector2 c, float s, float t);
float draw_curses(int mask, float x, float y, float s, bool dim);
// Curse of blindness: le carte item non ancora prese sono un punto interrogativo
bool blind(const Run& r);
std::string goods_tip(const Offer& o); // "Chiave: apre tesori e lucchetti"
void draw_goods_badge(const Offer& o, Vector2 c, float s, float t, bool tip); // con la quantità e il nome al passaggio del mouse
float draw_loot_row(const std::vector<Offer>& loot, float x, float y, float size, double t0, float max_w = 0);
void hud_target(Goods g, Vector2 p);                         // la barra in alto dice dove sta ogni cosa
void loot_burst(const std::vector<Offer>& loot, Vector2 from); // ciò che si prende vola al suo posto
void draw_loot_bursts(float dt);
void icons_demo();
bool icons_demo_active();
void draw_icons_demo();

// charts.cpp: i grafici (rates, riepilogo)
struct ChartPoint {
    double y = 0;
    std::string label; // sotto l'asse, per il primo e l'ultimo punto
    std::string tip;   // passando con il mouse
    bool faint = false; // conta poco o niente: sbiadito
};
struct ChartRef { // una linea di riferimento orizzontale
    double value = 0;
    std::string label;
    Color color{};
};
struct ChartBar {
    struct Part {
        double value = 0;
        Color color{};
    };
    std::string label, tip;
    std::vector<Part> parts; // impilati dal basso
};
// Punti in ordine di tempo, uniti da una linea, con i riferimenti tratteggiati; fmt scrive i valori dell'asse
void draw_points_chart(Rectangle r, const std::vector<ChartPoint>& pts, const std::vector<ChartRef>& refs, Color color,
                       const std::function<std::string(double)>& fmt);
void draw_bars_chart(Rectangle r, const std::vector<ChartBar>& bars, const std::function<std::string(double)>& fmt);
float draw_chart_legend(float x, float y, float w, const std::vector<std::pair<std::string, Color>>& items);

// alarm.cpp: l'allarme di un timer scaduto (DESIGN.md §4.5)
void alarm_tick(double now);                  // ogni frame: il suono, il volume di sistema, i serpenti che cominciano e finiscono
bool alarm_covers();                          // i serpenti coprono lo schermo: le schermate non si disegnano
void alarm_grab();                            // a fine frame: ferma la schermata che resterà sotto i serpenti
void draw_alarm_cover(double now, float dt);  // i serpenti, «cliccami», la frase, «sei ancora qui?»
void draw_alarm_banner(double now);           // sopra ogni schermata: volume tolto, tempo scaduto, ultimo minuto
void alarm_shutdown();
void alarm_demo_typing(int letters, double now);

// screens_map.cpp: la mappa del piano e i nodi che non sono stanze
void draw_map_screen(double now);
void draw_active_button(Rectangle r, double now, int slot = 0);
// La scelta dello slot per un attivo nuovo con gli slot pieni (§2): comprato o scelto (ask_active_slot, si annulla senza
// pagare) o ricevuto senza sceglierlo (pending_active della run, si lascia lì)
void ask_active_slot(const std::string& item, std::function<void(int)> done);
// Le bombe: un bersaglio sotto il rettangolo r (si illumina mentre si trascina), la statua della stanza nel suo posto,
// e il trascinamento con l'esplosione, sopra tutto alla fine della schermata della run
void bomb_target(Target t, Rectangle r);
void draw_room_statue(Rectangle slot);
Rectangle map_area(); // il riquadro della mappa e dei pannelli dei nodi
void draw_bomb_drag(double now);
bool active_choice_open();
void draw_active_choice(double now);
// Una carta: l'icona in alto, il nome sotto, la descrizione sotto ancora (o, con tip, solo al passaggio del mouse)
void draw_offer_card(Rectangle c, const std::string& title, const std::string& desc, Color accent,
                     const std::function<void(Vector2, float)>& icon = nullptr, bool tip = false);
// Un tasto con un prezzo in coins: il numero e la moneta
bool price_button(Rectangle r, int price, bool enabled, Color base = ui::col::green);
std::string loot_text(const std::vector<Offer>& loot);
void draw_room_symbol(RoomKind kind, Vector2 c, float r); // libro, orologio o cuore
void draw_enigmista(Vector2 c, float s, bool dim);   // il boss di fine run (e della partita rapida), largo circa 2*s
void draw_demiurgo(Vector2 c, float s, bool dim);    // il Demiurgo, nel tasto della sfida, largo circa 2*s
void draw_gamble_panel(Rectangle a, double now);     // screens_casino.cpp
void casino_demo(const std::string& what, double now); // per gli screenshot

// screens_room.cpp: le stanze (teoria, esercizi sul PDF) e l'autocorrezione sul PDF
void draw_room(double now);
void draw_correction(double now);
bool room_has_reader(const Room& room); // la stanza di teoria ha il PDF nell'app
// Il PDF composto della stanza (testi o soluzioni), o l'attesa e l'errore della composizione
void draw_exercise_view(Rectangle area, const std::string& pdf, const st::pdf::Composed& c);
st::pdf::Composed composed_of(const std::string& pdf); // lo stato del PDF composto (quelli del boss finale sono già su disco)
std::string room_title(const Room& room);
// Il cartellino della stanza in alto, centrato sopra l'area [x, x+w], con il simbolo del tipo ai lati. Ritorna la y da
// cui parte il contenuto sotto.
float draw_room_banner(float x, float w, const std::string& title = "");
void draw_reading_room(double now);   // lettura esercizi (screens_quiz.cpp)
void clear_current_room(double now);  // stanza senza autocorrezione finita: premi, riepilogo e fanfara
// Nella colonna di sinistra: il cronometro della stanza e, sotto, il tempo da battere (o che ogni errore costa, a
// vite; o il tempo che resta, nelle simulazioni d'esame). Ritorna l'altezza
float draw_room_clock(float x, float y, float w, double now, float size);
// Conferma la stanza di esercizi: il tempo si ferma e si passa all'autocorrezione
void submit_exercise_room(double now);
void prepare_exercise_pdfs(); // testi e soluzioni della stanza in corso, composti una volta per stanza
float draw_correction_timer(float x, float y, float w, double now); // tempo per correggere; ritorna l'altezza

// screens_exam.cpp: la sfida al Demiurgo (o all'Enigmista): la prova, la consegna e la correzione
void draw_final_room(double now);
void draw_final_correction(double now);
float draw_exam_countdown(float x, float y, float w, double elapsed, float size); // il tempo che resta
void exam_picker_watch(bool closing); // la finestra per l'elaborato: ogni frame, e alla chiusura dell'app
// La prova finta (i quesiti del world) nell'app: testi, e con le soluzioni per la correzione. Ritorna l'altezza
float draw_fake_exam(float x, float y, float w, bool with_solutions);
// La prova finta per chi corregge (Claude): testo e soluzioni dei soli quesiti usati, in LaTeX, in dir
void write_exam_tex(const std::string& dir);

// screens_quiz.cpp: stanze di esercizi trascritti, dentro l'app
bool room_is_quiz();
void draw_quiz_room(double now);
void draw_quiz_correction(double now);
void draw_figure_window();
// Il LaTeX di un blocco di un esercizio trascritto (testo, o soluzione), per disegnarlo fuori dalla stanza
std::string exercise_block(const Exercise& e, int i, bool solution);
// Da dove viene un esercizio (il titolo del suo file nella libreria)
std::string exercise_source(const Exercise& e);
// Le pagine originali della soluzione di un esercizio (se nel materiale c'è e non l'ha scritta l'AI), per il tasto
// Vedi fonte dello svolgimento
ui::SolutionOriginal solution_original(const Exercise& e, size_t part);
// Mette in coda la trascrizione 1:1 della soluzione originale di un esercizio (se serve) e manda avanti la coda
void want_original(const Exercise& e);
void pump_originals();
// Lo stato chiuso/aperto della soluzione con questa chiave (una nuova parte come le altre: di default chiusa)
bool* sol_fold(const std::string& key);
void fold_all_button(Rectangle r); // APRI TUTTE / CHIUDI TUTTE
// Alla consegna: le aperte dette "non la so" (o senza risposta) sono sbagliate e non si cambiano; si riparte dal primo
void quiz_on_submitted();
// Sotto una domanda aperta delle stanze, durante la prova: LA SO / NON LA SO (know -1, 0, 1) e l'appunto
// (note_on 0/1, il testo in note). Tasti larghi 150/170/200, o in proporzione se lo spazio è stretto. Ritorna l'altezza
float draw_example_exercise(const std::string& id, float x, float y, float w); // screens_history.cpp
// Elenchi per giornata (Storico, Gestisci run, Rates): la giornata ("sabato 1 novembre 2026"), una chiave per ordinarle
// dalla più recente, e la testata di un gruppo che si apre e si chiude (ritorna se è aperto)
std::string day_label(double t);
std::string day_key(double t);
bool fold_header(std::set<std::string>& open_set, const std::string& group, const std::string& count, Color count_color, Rectangle hr, bool over);
float draw_know_row(float x, float y, float w, int& know, int& note_on, ui::TextField& note);
// Sotto la soluzione di un'aperta detta "la so" (nella sfida al Demiurgo di ogni parte): azzeccata o no (self -1, 0, 1)
float draw_self_check_row(float x, float y, int& self, bool final);
// Sotto la soluzione di un'aperta senza "la so": conta come sbagliata, e si dice perché
float draw_unanswered_note(float x, float y, int know);

} // namespace sapp
