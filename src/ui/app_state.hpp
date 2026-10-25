#pragma once
// Stato condiviso dell'app e funzioni comuni alle schermate.
#include <map>
#include <future>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <vector>

#include <raylib.h>

#include "ai/demiurge.hpp"
#include "ai/forge.hpp"
#include "core/inflation.hpp"
#include "core/run.hpp"
#include "core/settings.hpp"
#include "world/history.hpp"
#include "ui/audio.hpp"
#include "ui/math.hpp"
#include "ui/pdf_view.hpp"
#include "ui/ui.hpp"

namespace sapp {

using namespace st;
namespace col = ui::col;

enum class Screen { Start, Worlds, WorldDetail, WorldEdit, NewWorld, QuickPlay, Settings, Shop, Run, Library, DebugRooms, Placement, History };

// Lo storico del world (screens_history.cpp): valutazioni, stanze di esercizi ed esami, da rivedere o togliere
struct HistoryItem {
    std::string group;     // valutazioni: l'argomento; libreria: la fonte
    std::string title, subtitle;
    std::string status;    // il riquadro a destra della riga ("DA FARE", "4/7", "24/30")
    Color status_color{};
    double t = 0;
    bool pending = false;  // non ancora fatta (valutazione in sospeso, prova finale pronta)
    std::string path;      // il file (valutazioni) o la cartella (prova pronta)
    nlohmann::json data;
    st::HistoryEntry entry; // stanze ed esami
};
struct HistoryState {
    int tab = 0; // 0 valutazioni, 1 stanze di esercizi, 2 esami
    int selected = -1;
    float list_scroll = 0, list_h = 0, detail_scroll = 0, detail_h = 0;
    std::string confirm; // l'elemento in attesa della conferma di eliminazione
    double confirm_until = 0;
    bool dirty = true;   // da rileggere dal disco
    bool by_exercise = false; // esercizi: la libreria, una riga per esercizio del world con l'ultima risposta
    std::vector<HistoryItem> items[7]; // valutazioni, stanze, esami, esercizi del world (per fonte), esami divisi:
                                       // boss di fine piano, Enigmista, Demiurgo
    int exam_kind = 0;                 // esami: 0 boss, 1 Enigmista, 2 Demiurgo
    std::set<std::string> open_sources; // libreria: le fonti aperte
    std::string reveal;                 // libreria: l'esercizio da mostrare (cliccato in una stanza)
    bool scroll_to_selected = false;    // libreria: l'elenco scorre fino all'esercizio scelto
};

// Test d'ingresso in corso (screens_knowledge.cpp)
struct PlacementState {
    std::string topic;
    ai::PlacementTest test;
    std::vector<int> answers;           // vero/falso: -1, 0, 1
    std::vector<int> marks;             // esito: -1 da valutare, 0 sbagliata, 1 giusta
    std::vector<ui::TextField> notes;   // appunti per le domande aperte
    std::vector<int> know, note_on;     // aperte: la so (1) / non la so (0) / niente (-1); riquadro della nota aperto
    bool checked = false, done = false;
    float scroll = 0;
    double t0 = 0;
    std::string result, error;
    std::string job_topic;              // argomento di cui il Demiurgo sta preparando il test
    std::string offer_test;             // appena segnato: si propone il test
};
enum class Overlay { None, Clear, Death };

struct Particle {
    Vector2 p, v;
    Color c;
    float rot, vr, size;
};

// Riepilogo di un world per la lista, senza tenerlo tutto in memoria.
struct WorldEntry {
    std::string dir;
    std::string name;
    bool built = false;
    std::string error;
    int pages_total = 0;
    int pages_done = 0;
    double platinum = 0; // completamento verso il Dead God 0..1
    double plat_progress = 0; // verso il platino 0..1
    bool plat = false, dead_god = false;
    int exercises = 0;
    int capabilities = 0;
    std::string exam_date;
    bool quick = false;  // partita rapida (cartella quick/)
    bool parked = false; // partita rapida salvata a un checkpoint
};

// Risposte date nella stanza di esercizi trascritti (per esercizio, una voce per parte)
struct QuizState {
    std::string key; // stanza a cui si riferisce
    int current = 0; // esercizio mostrato
    float scroll = 0;
    float content_h = 0;
    float list_scroll = 0; // l'elenco degli esercizi nella colonna
    int list_follow = -1;  // l'esercizio che l'elenco ha già portato in vista
    std::map<std::string, std::vector<int>> vf;   // -1 senza risposta, 0 falso, 1 vero
    std::map<std::string, std::vector<ui::TextField>> open;
    std::map<std::string, std::vector<int>> self; // risposte aperte: -1 da valutare, 0 sbagliata, 1 giusta
    std::map<std::string, std::vector<int>> know; // aperte, durante la stanza: -1 niente, 0 non la so, 1 la so
    std::map<std::string, std::vector<int>> note_on; // aperte: il riquadro dell'appunto è aperto
    bool overview = false;                           // autocorrezione: soluzioni nascoste, le risposte a colpo d'occhio
    float overview_scroll = 0, overview_h = 0;
};

struct NewWorldForm {
    ui::TextField name, material, exam_date, target_grade, cfu;
    std::vector<std::string> files; // file scelti uno per uno (vuoto: si usa la cartella)
    std::string error;
    bool quick = false;
};

// Impostazioni di un world già costruito: esame, nome, materiale da aggiungere (screens_menu.cpp)
struct WorldEditForm {
    std::string dir; // world aperto nel form (vuoto: da caricare)
    ui::TextField name, exam_date, exam_type, target_grade, cfu;
    std::vector<std::string> material; // file e cartelle da aggiungere
    std::string error;
};

struct App {
    std::string root;
    std::string save_dir;
    std::string profile_path, run_path, log_path, settings_path;

    Settings settings;
    Profile profile;
    std::vector<RewardDef> shop;
    std::string shop_error;
    std::string claude_version; // vuota = Claude Code non trovato
    std::string pdf_problem;    // pdftoppm assente o senza JPEG: Claude Code non legge i PDF
    Inflation inflation;        // tutti i world con una data d'esame (§13.2)

    std::vector<WorldEntry> worlds;
    std::map<std::string, std::pair<long long, WorldEntry>> world_cache; // dir -> (mtime, riepilogo)
    double worlds_refreshed = 0;

    // World aperto (dettaglio o run)
    World world;
    WorldProgress progress;
    bool has_world = false;
    std::string world_error;
    std::string detail_dir; // world mostrato nel dettaglio (anche se non ancora costruito)

    std::unique_ptr<ai::Demiurge> demiurge;
    std::unique_ptr<ai::BossForge> forge; // prova del boss finale in preparazione
    std::vector<std::string> forge_topics; // argomenti per cui la forgia sta scrivendo esercizi (mancavano)
    NewWorldForm form;
    WorldEditForm edit;
    bool demiurge_reload = false; // il Demiurgo sta aggiornando un world già costruito: a fine lavoro si ricarica
    ui::TextField claude_field;

    Game game;
    bool has_run = false;
    bool sandbox = false; // test di una stanza dal menu debug: non si salva niente (screens_debug.cpp)
    std::string topic_panel; // argomento aperto nel dettaglio del world
    std::future<ai::PlacementTest> placement_job;
    PlacementState placement;
    HistoryState history;
    bool rate_switch_in_hud = false;
    bool correction_full_told = false;
    std::map<std::string, bool> sol_source;   // esercizio#parte -> la fonte (pagine del PDF) aperta sotto lo svolgimento
    std::map<std::string, bool> sol_collapsed; // esercizio#parte (o domanda di una valutazione) -> la soluzione chiusa
    bool sol_fold_all = true;                  // le soluzioni partono chiuse; APRI TUTTE / CHIUDI TUTTE lo cambia
    // Trascrizioni 1:1 delle soluzioni originali (world costruiti prima che le trascrizioni lo fossero): già lette, in
    // coda, in corso (una alla volta), non riuscite
    std::map<std::string, std::vector<ai::OriginalPart>> originals;
    std::vector<std::string> original_queue;
    std::map<std::string, std::string> original_error;
    std::future<ai::OriginalResult> original_job;
    std::string original_job_ex; // l'avviso "tempo per correggere finito" è già stato dato // lo switch delle velocità non sta accanto al cartellino della stanza
    bool absence_notice = false;
    bool math_demo = false; // STUDIFY_DEMO=math
    // Cosa si stava facendo nella stanza (pagina del PDF, risposte, appunti, autocorrezione): salvato a parte in
    // save/room_ui.json, così una chiusura o un crash non lo perdono. Si rimette a posto se la stanza è la stessa.
    nlohmann::json room_ui = nlohmann::json::object(); // al ritorno da un'assenza (app chiusa, crash, stop) va detto che è un'emergenza

    ui::PdfView room_view;     // il PDF della stanza in corso
    // Stanza di esercizi: il capitolo di teoria aperto accanto (argomento; vuoto = chiuso), o a tutto schermo
    std::string theory_topic, theory_key;
    std::vector<std::string> theory_topics; // gli argomenti dell'esercizio da cui lo si è aperto
    bool theory_full = false;
    ui::PdfView theory_view;
    std::string room_view_key; // stanza a cui si riferisce
    int room_segment = 0;      // file mostrato, se la stanza ne attraversa più d'uno
    // Stanza di esercizi: PDF composti dei testi e delle soluzioni
    std::string ex_key;
    std::string ex_pdf, sol_pdf;
    std::vector<int> marks; // autocorrezione: -1 da valutare, 0 sbagliato, 1 giusto
    std::vector<double> self_points; // autocorrezione della prova del Demiurgo: i punti di ogni quesito (-1 da valutare)
    bool exam_pdf = true;            // la prova del Demiurgo: nel PDF (true) o nell'interfaccia dell'app
    std::future<bool> fake_exam_job; // la prova finta (quesiti del world) che si compila in PDF
    bool show_solutions = true;
    QuizState quiz;
    // Finestra "genera grafico"
    std::string figure_ex;                        // esercizio mostrato (vuoto: finestra chiusa)
    std::future<ai::FigureResult> figure_job;
    std::string figure_job_ex;
    std::map<std::string, ai::FigureResult> figures;
    float ex_scroll = 0;
    // Consegna del boss finale: l'elaborato (foto o PDF) e la correzione del Demiurgo o dell'Enigmista
    std::vector<std::string> exam_files;
    std::future<ai::GradeResult> grade_job;
    std::optional<ai::GradeResult> grade;
    bool self_grade = false; // senza Claude: autocorrezione come nelle altre stanze
    int exam_view = 0;       // a destra: 0 correzione, 1 prova, 2 soluzioni
    std::future<std::vector<std::string>> exam_picker;
    std::shared_ptr<std::atomic<bool>> exam_picker_cancel; // chiude la finestra se si esce dalla consegna o dall'app
    std::shared_ptr<std::atomic<bool>> picker_cancel;      // la finestra del materiale: si chiude con l'app
    bool picker_left_fullscreen = false;                   // lo schermo intero tolto per la finestra, da rimettere
    double fullscreen_pending_until = 0;                   // schermo intero chiesto: la transizione non è ancora finita
    std::string node_text; // esito dell'ultima azione in un evento o in sala giochi
    std::string node_loot;
    ui::PdfView lib_view;      // libreria del world
    int lib_selected = -1;
    float lib_scroll = 0;

    Screen screen = Screen::Start;
    Overlay overlay = Overlay::None;
    double overlay_t0 = 0;
    RoomResult last_clear;
    double death_lost = 0;
    std::vector<Particle> particles;
    double hurt_until = 0;
    double confirm_until = 0; // conferme a doppio clic (abbandono, eliminazione)
    std::string confirm_dir;  // world che si sta per eliminare con la x
    std::string toast;
    double toast_until = 0;
    bool enter_consumed = false;
    double last_save = 0;
    float scroll = 0;
    bool quit = false;
    std::string floors_for; // world per cui si sta scegliendo quanti piani fare
    int floors_pick = 2;        // piani scelti (1 facile ... 4 estremo)
    double floors_pick_t = 0;   // quando è cambiata la scelta (il colore arriva sfumando)
    float detail_scroll[3] = {0, 0, 0}; // riquadri del dettaglio del world: progresso, Demiurgo, tempo al platino
    // Per annunciare oggetti nuovi e cambi dei cuori massimi, da qualunque parte arrivino
    std::vector<std::string> known_items;
    int known_max_hearts = -1;
    std::string known_run;
    std::string material_checked; // cartella del form già contata
    int material_files = -1;
    std::future<std::vector<std::string>> picker; // finestra di sistema per scegliere il materiale
    bool picker_folder = false;

    audio::Sounds snd{};
    std::mt19937_64 rng{std::random_device{}()};
};

extern App* app;

double now_s();
void save_all();
void save_settings_now();
bool open_world(const std::string& dir); // carica world e progresso
void refresh_worlds(bool force = false);
void go(Screen s);
void refresh_inflation(); // ricalcola pressione, tasso di cambio e moltiplicatore delle coins
void show_toast(const std::string& s, double seconds = 3.5);
bool run_active();
void start_new_run(int lap, bool quick = false, const Run* carry = nullptr, int floors = 2);
bool is_quick_dir(const std::string& dir);
void close_run();
std::string parked_run_path(const std::string& world_dir);
// Chiave della stanza in corso (seme e numero di stanze generate), comune a risposte, PDF e autocorrezione
std::string room_key(const Run& r);
void save_room_ui();
// La scheda della stanza che si chiude nello storico del world (prima di submit_correction/submit_final_grade)
void record_room_history(double now, const std::vector<bool>& ok, const nlohmann::json& extra = nlohmann::json::object());
void park_run();                             // partita rapida: salva al checkpoint ed esce
bool resume_parked(const std::string& dir);  // riprende una partita rapida salvata
void spawn_confetti(int n);
void handle_events(const std::vector<Event>& events);
void start_demiurge(const std::string& world_dir, bool ignore_wait = false);
// Elimina un world o una partita rapida con tutto il suo contenuto. false con *error se non si può.
bool delete_world(const std::string& dir, std::string* error);
// Riparte da zero su un world o una partita rapida, senza ricostruirli: pagine, esercizi, platino e run salvata.
// Restano la velocità personale (niente nuova calibrazione) e tutto quello che il Demiurgo ha scritto.
bool reset_world_progress(const std::string& dir, std::string* error);
// Riparte da zero su tutto: profilo (score, token, statistiche), progressi e velocità di ogni world e partita
// rapida, run e partite salvate, log. Restano settings e materiale; prima copia tutto in save/backup/<data>/.
bool reset_everything(std::string* error);
ai::Status demiurge_status(const std::string& world_dir);

// "il 14/10 alle 19:01" per un istante futuro (stringa vuota se è passato)
std::string fmt_when(double t);

bool btn(Rectangle r, const std::string& label, bool enabled = true, Color base = col::red, float size = 22);
bool enter_pressed();
bool back_pressed(); // Esc
int days_until(const std::string& date);
const Page& page_at(int idx);
void draw_title(const std::string& title, const std::string& subtitle = "");

// Schermate
void draw_start(double now);
void draw_worlds(double now);
void draw_world_detail(double now);
void draw_history(double now);
// Il LaTeX di un blocco di un esercizio trascritto (testo, o soluzione), per disegnarlo fuori dalla stanza
std::string exercise_block(const Exercise& e, int i, bool solution);
// Da dove viene un esercizio (il titolo del suo file nella libreria)
std::string exercise_source(const Exercise& e);
// Le pagine originali della soluzione di un esercizio (se nel materiale c'è e non l'ha scritta l'AI), per il tasto
// AI / Originale dello svolgimento
ui::SolutionOriginal solution_original(const Exercise& e, size_t part);
// Mette in coda la trascrizione 1:1 della soluzione originale di un esercizio (se serve) e manda avanti la coda
void want_original(const Exercise& e);
void pump_originals();
void draw_new_world(double now);
void draw_world_edit(double now);
void draw_quick_play(double now);
void draw_settings(double now);
void draw_shop(double now);
void draw_library(double now);
void draw_run(double now);
// Stanze di esercizi trascritti (screens_quiz.cpp)
bool room_is_quiz();
std::string room_title(const Room& room);
float draw_hardcore_badge(float x, float y); // se la stanza è hardcore: etichetta pulsante, ritorna la larghezza
// Titolo della stanza in alto, centrato sopra l'area [x, x+w], con il simbolo del tipo ai lati (come negli
// occhi dei teschi sulla mappa). Ritorna la y da cui parte il contenuto sotto.
float draw_room_banner(float x, float w, const std::string& title = "");
void draw_room_symbol(int kind, Vector2 c, float r); // 1 libro, 2 orologio, 3 cuore
void draw_enigmista(Vector2 c, float s, bool dim);   // il boss di fine run (e della partita rapida), largo circa 2*s
void draw_demiurgo(Vector2 c, float s, bool dim);    // il Demiurgo, nel tasto della sfida, largo circa 2*s
void prepare_exercise_pdfs(); // testi e soluzioni della stanza in corso
void announce_review(const RoomResult& res); // avvisa degli argomenti tornati da ripassare
float draw_exam_countdown(float x, float y, float w, double elapsed, float size); // simulazione d'esame: il tempo che resta
float draw_exam_text(float x, float y, float w);
void exam_picker_watch(bool closing); // la finestra per l'elaborato: ogni frame, e alla chiusura dell'app
// La finestra di sistema per scegliere file (materiale o elaborato). Su macOS il pannello nativo, modale: il risultato
// è pronto subito. Altrove in sottofondo, togliendo lo schermo intero finché è aperta (picker_watch lo rimette);
// *cancel la chiude
std::future<std::vector<std::string>> open_picker(bool folder, bool exam, std::shared_ptr<std::atomic<bool>>* cancel);
void picker_watch(bool closing);
// Lo schermo intero: su macOS quello di sistema (un desktop suo, si passa scorrendo con le dita), altrove senza bordi
void set_fullscreen(bool on);
// Ogni frame: l'impostazione segue lo schermo intero vero (il tasto verde su macOS, F11 altrove lo cambiano)
void fullscreen_sync();
// Ogni frame: i timer che scadono suonano una volta (fine dei reward pieni, della stima e del tempo per correggere)
void timer_sounds(double now);
void play_clear_sound();
// Lo stato chiuso/aperto della soluzione con questa chiave (una nuova parte come le altre: di default chiusa)
bool* sol_fold(const std::string& key);
// Il tasto APRI TUTTE / CHIUDI TUTTE per le soluzioni
void fold_all_button(Rectangle r); // fine stanza: la fanfara, o per la sfida al Demiurgo il suono della vittoria o della sconfitta
float draw_exam_solutions(float x, float y, float w); // prova finta del boss finale: le soluzioni nell'app
std::pair<std::string, std::string> write_exam_tex(const std::string& dir); // prova finta: testo e soluzioni per chi corregge // boss finale senza prova scritta: i testi degli esercizi, ritorna l'altezza
float draw_correction_timer(float x, float y, float w, double now); // tempo per correggere; ritorna l'altezza
void draw_gamble_panel(Rectangle a, double now); // screens_casino.cpp
void casino_demo(const std::string& what, double now); // per gli screenshot
void draw_debug_rooms(double now);    // screens_debug.cpp
void draw_topic_row(Rectangle row, const TopicProgress& tp); // screens_knowledge.cpp
void draw_topic_panel(double now);
void draw_placement(double now);
void placement_demo(const std::string& topic, bool checked, double now);
void draw_sandbox_banner(double now);
void sandbox_end();                   // fine del test: tornano profilo, progresso e run veri
void debug_test(const std::string& what, double now); // avvia un test (per gli screenshot)
void draw_offer_card(Rectangle c, const std::string& title, const std::string& desc, Color accent); // se la stanza è hardcore: etichetta pulsante, ritorna la larghezza
void draw_quiz_room(double now);
void draw_quiz_correction(double now);
void draw_figure_window();
// Run: mappa e nodi (screens_map.cpp), parti condivise (screens_run.cpp)
void draw_map_screen(double now);
void draw_active_button(Rectangle r, double now);
void draw_secondary_actions(double now, float y, bool allow_megatoken, float x = -1, float w = 0);
std::string loot_text(const std::vector<Offer>& loot);
void draw_overlay(double now);
void update_particles(float dt);
void draw_hurt_flash(double now);
void draw_toast(double now);
std::string window_title(double now);

} // namespace sapp
