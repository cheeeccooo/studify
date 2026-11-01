// La schermata di debug (dai Settings) e i test delle stanze: provano una stanza o un nodo alla volta, su una copia del
// profilo, del progresso e della run. Durante il test non si salva niente; alla fine si torna esattamente a prima. Lo
// stesso per ogni run, sessione o Test del Padrone giocati in modalità debug.
#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <optional>

#include "save/save.hpp"
#include "ui/app_state.hpp"

namespace sapp {

namespace {

struct Sandbox {
    Profile profile;
    WorldProgress progress;
    Run run;
    bool had_run = false;
    // Opzioni del menu
    bool hardcore = false;
    bool rich = true;
    bool mappa = true;
    bool session = false; // una run, una sessione di studio o un Test del Padrone in modalità debug, non un test del menu
    double started = 0;   // da quando: ciò che la run scrive su disco dopo si toglie alla fine
    std::string error;
};

Sandbox& sb() {
    static Sandbox s;
    return s;
}

void begin(double now) {
    Sandbox& s = sb();
    if (!app->sandbox) {
        s.profile = app->profile;
        s.progress = app->progress;
        s.run = app->game.run;
        s.had_run = app->has_run;
        s.started = double(std::time(nullptr));
        app->sandbox = true;
    } else {
        // Un test dopo l'altro: si riparte sempre dai dati veri
        app->profile = s.profile;
        app->progress = s.progress;
    }
    app->overlay = Overlay::None;
    app->node_text.clear(), app->node_loot.clear();
    start_run(app->game, app->rng() % 1000000000ull, 0, now, false, nullptr, 1);
    app->has_run = true;
    Run& r = app->game.run;
    if (s.rich) {
        r.coins = 200, r.keys = 5, r.bombs = 5;
        r.tokens_earned = 6, r.megatokens_earned = 1;
    }
    if (s.mappa) gain(app->game, {Goods::Item, "mappa", 1}, nullptr);
    app->screen = Screen::Run;
}

// Mette un nodo al primo strato e ci entra. Ritorna false se il gioco lo rifiuta.
bool place(NodeType type, double now, float roll = 0.5f, RoomSize size = RoomSize::Normal) {
    Run& r = app->game.run;
    auto& floor = r.floors[size_t(r.floor)];
    Node n{type, size, 0, 3, floor[0].next, roll};
    n.hardcore = sb().hardcore && (type == NodeType::Enemy || type == NodeType::Boss);
    floor.push_back(n);
    r.node = -1;
    r.node_done = true;
    return choose_node(app->game, int(floor.size()) - 1, now);
}

void unlock_all_exercises() {
    for (const auto& pg : app->world.pages) app->progress.pages_read.insert(page_key(pg));
    app->progress.exercises.clear();
}

// Una stanza del tipo voluto: si cerca un roll che lo dia, sbloccando gli esercizi se serve
bool room(RoomKind kind, bool boss, RoomSize size, double now) {
    if (kind == RoomKind::Theory) {
        if (next_theory_page(app->world, app->progress) >= int(app->world.pages.size())) {
            int n = int(app->world.pages.size());
            for (int i = std::max(0, n - 12); i < n; ++i) app->progress.pages_read.erase(page_key(app->world.pages[size_t(i)]));
        }
    } else if (boss || available_exercises(app->world, app->progress).empty()) {
        unlock_all_exercises();
    } else {
        app->progress.exercises.clear();
    }
    NodeType type = boss ? NodeType::Boss : NodeType::Enemy;
    for (int attempt = 0; attempt < 2; ++attempt) {
        for (float roll : {0.05f, 0.3f, 0.45f, 0.55f, 0.62f, 0.7f, 0.8f, 0.9f, 0.97f}) {
            Node probe{type, size, 0, 0, {}, roll};
            if (predict_kind(app->game, probe) == kind) return place(type, now, roll, size);
        }
        unlock_all_exercises();
    }
    return false;
}

// La stanza di esercizi è già finita: si entra nell'autocorrezione
void finish_room_now(double now) {
    app->game.run.room.clock.accumulated += 10 * 60;
    clear_room(app->game, now);
    app->quiz = QuizState{};
}

// Le stanze: teoria, esercizi, boss, l'Enigmista di fine run. nullopt se what non è una stanza
std::optional<bool> test_room(const std::string& what, double now) {
    Run& r = app->game.run;
    if (what == "teoria") return room(RoomKind::Theory, false, RoomSize::Normal, now);
    if (what == "grande") return room(RoomKind::Theory, false, RoomSize::Big, now);
    if (what == "tempo") return room(RoomKind::Exercises, false, RoomSize::Normal, now);
    if (what == "vite") return room(RoomKind::Lives, false, RoomSize::Normal, now);
    if (what == "boss_tempo") return room(RoomKind::Exercises, true, RoomSize::Big, now);
    if (what == "boss_vite") return room(RoomKind::Lives, true, RoomSize::Big, now);
    if (what == "correzione" || what == "boss_correzione") { // già finita: si entra subito nell'autocorrezione
        bool ok = room(RoomKind::Exercises, what == "boss_correzione", what == "boss_correzione" ? RoomSize::Big : RoomSize::Normal, now);
        if (ok) finish_room_now(now);
        return ok;
    }
    if (what == "enigmista" || what == "enigmista_correzione" || what == "mappa_fine") {
        // l'ultimo piano di una run da due piani: l'Enigmista
        r.floors.insert(r.floors.begin(), r.floors[0]);
        r.floor = int(r.floors.size()) - 1;
        if (what == "mappa_fine") return true;
        bool ok = room(RoomKind::Exercises, true, RoomSize::Big, now);
        if (ok && what == "enigmista_correzione") finish_room_now(now); // consegnata: l'autocorrezione con il voto
        return ok;
    }
    return std::nullopt;
}

// I nodi che non sono stanze: shop, tesoro, sala giochi, diavolo, break, angel, segreta, un evento
std::optional<bool> test_node(const std::string& what, double now) {
    Run& r = app->game.run;
    if (what == "shop") return place(NodeType::Shop, now);
    if (what == "tesoro") return place(NodeType::Treasure, now, 0.9f);
    if (what == "tesoro_chiuso") return place(NodeType::Treasure, now, 0.1f);
    if (what == "giochi") return place(NodeType::Gamble, now);
    if (what == "diavolo") return place(NodeType::Devil, now);
    if (what == "break") return place(NodeType::Break, now);
    if (what == "angel") return r.angel = true;
    if (what == "segreta") {
        if (!place(NodeType::Event, now)) return false;
        r.secret = true;
        r.treasure = treasure_choice(r.seed ^ 0x5eC2e7, r.all_items());
        return true;
    }
    if (what.rfind("evento:", 0) == 0) {
        if (!place(NodeType::Event, now)) return false;
        r.event = what.substr(7), r.event_result.clear();
        return true;
    }
    return std::nullopt;
}

// La prova vera non è ancora stata evocata: una prova finta con i quesiti d'esame del world (senza cartella: i testi e
// le soluzioni si compongono come in una stanza normale). nullopt se il world non ha quesiti
std::optional<FinalBoss> fake_final_boss() {
    FinalBoss fake;
    fake.title = "Prova di prova";
    fake.enigmista = is_quick_dir(app->world.dir);
    fake.minutes = 0;
    for (const auto& e : app->world.exercises) {
        if (e.kind != "quesito_esame") continue;
        fake.labels.push_back(e.id);
        fake.minutes += e.est_minutes;
        if (fake.labels.size() >= 6) break;
    }
    if (fake.labels.empty()) return std::nullopt;
    for (size_t i = 0; i < fake.labels.size(); ++i) fake.points.push_back(int(30 / fake.labels.size()));
    fake.minutes = std::max(20.0, fake.minutes);
    return fake;
}

// STUDIFY_GRADE=voto.json: una correzione già fatta, per vedere la schermata del voto
void apply_grade_hook() {
    const char* vf = std::getenv("STUDIFY_GRADE");
    if (!vf) return;
    std::ifstream in(vf);
    if (!in) return;
    auto j = nlohmann::json::parse(in, nullptr, false);
    ai::GradeResult g;
    g.ok = true;
    g.grade = j.value("grade", 0.0);
    g.exercises = j.value("exercises", nlohmann::json::array());
    g.feedback = ui::plain_math(j.value("feedback", std::string()));
    for (auto& e : g.exercises) e["comment"] = ui::plain_math(e.value("comment", std::string()));
    prepare_exercise_pdfs();
    app->grade = g;
    app->exam_view = ExamView::Correction;
}

// La sfida al Demiurgo: la prova, la prova a 10 secondi dalla fine, la consegna, l'autocorrezione da sé
std::optional<bool> test_final_boss(const std::string& what, double now) {
    if (what != "finale" && what != "finale_scadenza" && what != "consegna" && what != "consegna_da_solo") return std::nullopt;
    Run& r = app->game.run;
    auto fb = ai::load_final_boss(app->world.dir);
    if (!fb) fb = fake_final_boss();
    if (!fb) return false;
    start_final_boss(app->game, 42, now, *fb);
    if (std::getenv("STUDIFY_EXAM_APP")) app->exam_pdf = false; // per le prove: la prova nell'app
    if (fb->dir.empty()) show_toast("Prova finta, con i quesiti d'esame: quella vera non è ancora stata evocata", 6);
    if (what == "finale_scadenza") // a 10 secondi dalla fine: si sente la sveglia e si passa alla consegna
        r.room.clock.accumulated += std::max(0.0, r.room.hidden_seconds - 10);
    if (what == "consegna_da_solo") { // prova finita, corretta da sé: i tasti GIUSTA / HO SBAGLIATO
        r.room.clock.accumulated += 90 * 60;
        clear_room(app->game, now);
        app->self_grade = true;
    }
    if (what == "consegna") { // prova già finita: si va dritti alla consegna
        r.room.clock.accumulated += 90 * 60;
        clear_room(app->game, now);
        // STUDIFY_EXAM_TEX=<cartella>: scrive lì la prova finta come la riceverebbe chi corregge
        if (const char* d = std::getenv("STUDIFY_EXAM_TEX"); d && r.final_dir.empty()) write_exam_tex(d);
        apply_grade_hook();
    }
    return true;
}

// La mappa (con qualche stanza hardcore se richiesto), il riepilogo di fine stanza, la morte
void test_screen(const std::string& what, double now) {
    Run& r = app->game.run;
    if (what == "mappa") {
        if (sb().hardcore)
            for (auto& n : r.floors[0])
                if (n.type == NodeType::Enemy && n.layer % 3 == 1) n.hardcore = true;
    } else if (what == "clear") {
        app->overlay = Overlay::Clear;
        app->overlay_t0 = now;
        app->last_clear = RoomResult{};
        app->last_clear.actual_seconds = 1234;
        app->last_clear.hidden_seconds = 1380;
        app->last_clear.beaten = true;
        app->last_clear.score_gain = 20.6;
        app->last_clear.tokens = 2;
        app->last_clear.coins = 4;
        app->last_clear.megatoken = true;
        spawn_confetti(180);
    } else if (what == "morte") {
        app->overlay = Overlay::Death;
        app->overlay_t0 = now;
        app->death_lost = 41.5;
    }
}

void run_test(const std::string& what, double now) {
    Sandbox& s = sb();
    s.error.clear();
    begin(now);
    std::optional<bool> ok = test_room(what, now);
    if (!ok) ok = test_node(what, now);
    if (!ok) ok = test_final_boss(what, now);
    if (!ok) test_screen(what, now);
    if (ok && !*ok) {
        s.error = what == "finale" || what == "finale_scadenza" || what == "consegna" ? "Questo world non ha ancora la prova del boss finale."
                                   : "Il gioco non ha potuto preparare questa stanza (manca il materiale?).";
        sandbox_end();
        app->screen = Screen::DebugRooms;
    }
}

} // namespace

void debug_test(const std::string& what, double now) { run_test(what, now); }

void begin_play_sandbox() {
    if (app->sandbox) return;
    Sandbox& s = sb();
    s.profile = app->profile;
    s.progress = app->progress;
    s.run = app->game.run;
    s.had_run = app->has_run;
    s.session = true;
    s.started = double(std::time(nullptr));
    app->sandbox = true;
}

bool play_sandbox() { return app->sandbox && sb().session; }

// Ciò che una run scrive da sé mentre si gioca: i fogli delle stanze e le consegne della prova finale corrette da
// Claude (con le sue conversazioni). Di una copia di debug non deve restare niente
static void forget_sandbox_files(const Sandbox& s) {
    if (!app->has_world) return;
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::path dir(app->world.dir);
    std::vector<fs::path> gone;
    std::string prefix = std::to_string(app->game.run.seed) + "_";
    for (const auto& f : fs::directory_iterator(dir / "rooms", ec))
        if (f.path().filename().string().rfind(prefix, 0) == 0) gone.push_back(f.path());
    auto after = [&](const fs::path& p) {
        auto t = fs::last_write_time(p, ec);
        auto sys = std::chrono::time_point_cast<std::chrono::system_clock::duration>(t - fs::file_time_type::clock::now() + std::chrono::system_clock::now());
        return double(std::chrono::system_clock::to_time_t(sys)) >= s.started - 1;
    };
    for (const auto& f : fs::directory_iterator(dir / "boss" / "consegne", ec))
        if (f.is_directory() && after(f.path())) {
            st::forget_claude_sessions(st::claude_projects_dir(), f.path().string());
            gone.push_back(f.path());
        }
    for (const auto& p : gone) fs::remove_all(p, ec);
    st::prune_empty_dirs(dir / "rooms", app->world.dir);
    st::prune_empty_dirs(dir / "boss" / "consegne", app->world.dir);
}

void sandbox_end() {
    if (!app->sandbox) return;
    Sandbox& s = sb();
    forget_sandbox_files(s);
    app->sandbox = false;
    s.session = false;
    app->profile = s.profile;
    app->progress = s.progress;
    app->game.run = s.run;
    app->has_run = s.had_run;
    app->overlay = Overlay::None;
    app->node_text.clear(), app->node_loot.clear();
    app->quiz = QuizState{};
    app->ex_key.clear();
    app->room_view_key.clear();
}

void draw_sandbox_banner(double /*now*/) {
    if (!app->sandbox) return;
    float W = app_width();
    if (sb().session) { // una sessione in modalità debug: si chiude da sé, ma non resta niente
        ui::text_center("DEBUG: non si salva niente", W / 2, 96, 15, col::orange, true);
        return;
    }
    Rectangle b{W - 372, 22, 200, 40};
    DrawRectangleRounded({b.x - 6, b.y - 6, b.width + 12, b.height + 32}, 0.2f, 6, Fade(col::purple, 0.25f));
    if (btn(b, "FINE TEST", true, col::purple, 18)) {
        sandbox_end();
        go(Screen::DebugRooms);
    }
    ui::text_center("test: non si salva niente", b.x + b.width / 2, b.y + b.height + 4, 13, col::purple);
}

// Solo il contatore delle run perse (doppio clic): tutto il resto del profilo resta com'è
static void draw_reset_runs_lost(Rectangle b, bool enabled, double now) {
    bool confirming = app->confirm_dir == "runs_lost" && now < app->confirm_until;
    std::string text = confirming ? "SICURO?" : "AZZERA RUN PERSE (" + std::to_string(app->profile.runs_lost) + ")";
    if (!btn(b, text, enabled && app->profile.runs_lost > 0, confirming ? col::red : col::panel_hi, 17)) return;
    if (confirming) {
        app->profile.runs_lost = 0;
        app->confirm_dir.clear();
        save_all();
        show_toast("Contatore delle run perse azzerato", 3);
    } else {
        app->confirm_dir = "runs_lost";
        app->confirm_until = now + 3;
    }
}

void draw_debug(double now) {
    float W = app_width();
    Settings& s = app->settings;
    draw_title("DEBUG");
    if (btn({W - 220, 30, 190, 50}, "< SETTINGS", true, col::panel_hi, 20) || back_pressed()) go(Screen::Settings);
    float x = 40, cx = 460, y = 140;
    auto label = [&](const std::string& l, const std::string& hint) {
        ui::text(l, x, y + 4, 22, col::text, true);
        ui::text(hint, x, y + 32, 15, col::dim);
    };
    label("Modalità debug", "tasti per saltare le attese e far passare il tempo");
    if (ui::toggle({cx, y + 4, 64, 34}, s.debug)) {
        app->game.debug = s.debug;
        save_settings_now();
    }
    y += 64;
    label("Test delle stanze", s.debug ? "stanze e nodi su una copia dei dati" : "si attiva con la modalità debug");
    if (btn({cx, y, 280, 44}, "TEST DELLE STANZE", s.debug, col::purple, 18)) go(Screen::DebugRooms);
    y += 64;
    label("Run perse", s.debug ? "azzera solo il contatore" : "si attiva con la modalità debug");
    draw_reset_runs_lost({cx, y, 280, 44}, s.debug, now);
    y += 64;
    label("Rates", "velocità, ritmo e tasso di cambio di ogni world");
    if (btn({cx, y, 280, 44}, "RATES", true, col::blue, 18)) go(Screen::DebugRates);
    y += 64;
    label("Gestisci run", "tutte le run di ogni world, le loro stanze, il cestino");
    if (btn({cx, y, 280, 44}, "GESTISCI RUN", true, col::blue, 18)) go(Screen::DebugRuns);
    y += 64;
    label("Progressi", "pagine, esercizi, Padrone e sfida di ogni world, a mano");
    if (btn({cx, y, 280, 44}, "PROGRESSI", true, col::blue, 18)) go(Screen::DebugProgress);
}

void draw_debug_rooms(double now) {
    float W = app_width(), H = float(GetScreenHeight());
    Sandbox& s = sb();
    draw_title("TEST DELLE STANZE", app->has_world ? app->world.name : "");
    if (btn({W - 220, 30, 190, 50}, "< DEBUG", true, col::panel_hi, 20) || back_pressed()) go(Screen::Debug);
    if (!app->has_world) {
        ui::text_center("Apri prima un world (dal suo dettaglio): i test usano il suo materiale.", W / 2, 220, 22, col::orange);
        return;
    }
    if (run_active()) {
        ui::text_center("C'è una run in corso: finiscila o mettila in pausa prima di provare le stanze.", W / 2, 220, 22,
                        col::orange);
        return;
    }
    // La pagina scorre con la rotella se la finestra è bassa
    static float content_h = 800;
    float top = 110;
    app->scroll = std::clamp(app->scroll - GetMouseWheelMove() * 40, 0.f, std::max(0.f, content_h - (H - top)));
    ui::clip_begin(0, int(top), int(W), int(H - top));
    float x = 40, y = 130 - app->scroll, y0 = y;
    ui::text_wrapped("Ogni tasto apre un test su una copia dei tuoi dati: profilo, progresso e run non cambiano. "
                     "Premi FINE TEST in alto per tornare qui.",
                     x, y, W - 80, 17, col::dim, 2);
    y += 46;
    // Opzioni
    auto option = [&](const char* label, bool& v, float ox) {
        if (ui::toggle({ox, y, 56, 30}, v)) {}
        ui::text(label, ox + 66, y + 4, 18, col::text);
    };
    option("Hardcore", s.hardcore, x);
    option("Mappa", s.mappa, x + 220);
    option("Tante coins, chiavi, bombe e token", s.rich, x + 420);
    y += 50;
    if (!s.error.empty()) ui::text(s.error, x, y - 8, 17, col::red), y += 20;

    struct Item { std::string label; const char* what; Color c; };
    auto grid = [&](const char* title, std::initializer_list<Item> items) {
        ui::text(title, x, y, 20, col::gold, true);
        y += 32;
        float bw = 210, bh = 46, gap = 12, bx = x;
        for (const Item& it : items) {
            if (bx + bw > W - 40) bx = x, y += bh + gap;
            if (btn({bx, y, bw, bh}, it.label, true, it.c, 17)) {
                PlaySound(app->snd.click);
                run_test(it.what, now);
            }
            bx += bw + gap;
        }
        y += bh + 22;
    };
    grid("Stanze", {{"Teoria", "teoria", col::red},
                    {"Teoria, stanza grande", "grande", col::orange},
                    {"Esercizi a tempo", "tempo", col::red},
                    {"Esercizi a vite", "vite", col::red},
                    {"Autocorrezione", "correzione", col::green}});
    // Nelle run: il boss di fine piano e, all'ultimo piano delle run da due piani in su, l'Enigmista (stanze di quesiti
    // d'esame con l'autocorrezione classica). Fuori dalle run: la sfida al Demiurgo (nella partita rapida all'Enigmista),
    // una simulazione d'esame con la consegna dell'elaborato
    grid("Boss nelle run (autocorrezione)", {{"Boss di fine piano", "boss_tempo", col::purple},
                                             {"Boss a vite", "boss_vite", col::purple},
                                             {"Autocorrezione del boss", "boss_correzione", col::green},
                                             {"Enigmista: mappa", "mappa_fine", col::purple},
                                             {"Enigmista: la stanza", "enigmista", col::purple},
                                             {"Enigmista: il voto", "enigmista_correzione", col::green}});
    std::string fin = app->world.quick ? "all'Enigmista" : "al Demiurgo";
    grid(("Sfida " + fin + " (simulazione d'esame, consegna dell'elaborato)").c_str(),
         {{"La prova", "finale", Color{120, 60, 170, 255}},
          {"Allo scadere del tempo", "finale_scadenza", Color{120, 60, 170, 255}},
          {"La consegna", "consegna", Color{120, 60, 170, 255}},
          {"Corretta da sé", "consegna_da_solo", col::green}});
    grid("Nodi", {{"Mappa del piano", "mappa", col::panel_hi},
                  {"Shop", "shop", col::panel_hi},
                  {"Tesoro", "tesoro", col::panel_hi},
                  {"Tesoro chiuso", "tesoro_chiuso", col::panel_hi},
                  {"Stanza segreta", "segreta", col::panel_hi},
                  {"Sala giochi", "giochi", col::panel_hi},
                  {"Diavolo", "diavolo", col::panel_hi},
                  {"Angel room", "angel", col::panel_hi},
                  {"Break room", "break", col::panel_hi},
                  {"Room cleared", "clear", col::panel_hi},
                  {"Morte", "morte", col::panel_hi}});
    // Un tasto per ogni evento
    ui::text("Eventi", x, y, 20, col::gold, true);
    y += 32;
    float bw = 210, bh = 40, gap = 10, bx = x;
    for (const auto& e : event_defs()) {
        if (bx + bw > W - 40) bx = x, y += bh + gap;
        if (btn({bx, y, bw, bh}, e.title, true, Color{40, 110, 110, 255}, 14)) {
            PlaySound(app->snd.click);
            run_test("evento:" + e.id, now);
        }
        bx += bw + gap;
    }
    ui::clip_end();
    content_h = y + bh + 30 - y0;
}

} // namespace sapp
