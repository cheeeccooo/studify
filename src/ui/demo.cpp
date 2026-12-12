// Gli hook per le prove e gli screenshot: STUDIFY_DEMO=<cosa> apre direttamente una schermata o una situazione di
// gioco (con STUDIFY_SHOT si salva lo screenshot ed esce). L'elenco completo è nel README.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>

#include "ui/app_state.hpp"

namespace fs = std::filesystem;

namespace sapp {

static bool g_math_demo = false; // STUDIFY_DEMO=math

bool math_demo_active() { return g_math_demo; }

// STUDIFY_DEMO=mathcheck: ogni blocco LaTeX dei world, e quante formule MicroTeX non interpreta (sulla console)
static void mathcheck() {
    int blocks = 0, formulas_bad = 0;
    for (const auto& w : fs::directory_iterator(app->slot_dir + "/worlds"))
        for (const char* name : {"testi.tex", "soluzioni.tex"}) {
            std::ifstream in(w.path() / "items" / name);
            std::string s((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            for (size_t a = s.find("\\begin{blk}"); a != std::string::npos; a = s.find("\\begin{blk}", a + 1)) {
                size_t b = s.find("\\end{blk}", a);
                if (b == std::string::npos) break;
                blocks++;
                for (const auto& f : ui::math_errors(s.substr(a + 11, b - a - 11)))
                    formulas_bad++, std::printf("NON SI INTERPRETA (%s): %s\n", name, f.c_str());
            }
        }
    std::printf("blocchi %d, formule che non si interpretano %d\n", blocks, formulas_bad);
    std::fflush(stdout);
}

// map:<world>, shop:<world>, treasure:<world>, break:<world> (anche "mapshop" ecc.): una run di prova con oggetti e
// coins, sul nodo voluto; con STUDIFY_CASINO=<minigioco> in sala giochi apre quel minigioco
static void demo_map(const std::string& d, double now) {
    std::string kind = d.substr(0, d.find(':'));
    open_world(app->slot_dir + "/worlds/" + d.substr(d.find(':') + 1));
    start_new_run(0);
    Run& r = app->game.run;
    r.coins = 47;
    r.keys = 1;
    r.bombs = 2;
    gain(app->game, {Goods::Item, "mappa", 1}, nullptr);
    gain(app->game, {Goods::Item, "calamita", 1}, nullptr);
    gain(app->game, {Goods::Item, "bar", 1}, nullptr);
    gain(app->game, {Goods::Item, "clessidra", 1}, nullptr);
    NodeType want = kind == "mapshop" ? NodeType::Shop : kind == "maptreasure" ? NodeType::Treasure
                  : kind == "mapbreak" ? NodeType::Break : kind == "mapevent" || kind == "mapsecret" ? NodeType::Event
                  : kind == "mapgamble" || kind == "maplock" ? NodeType::Gamble : kind == "mapbedroom" ? NodeType::Bedroom : kind == "mapdevil" ? NodeType::Devil : NodeType::Enemy;
    if (kind == "mapangel") open_angel_room(r);
    if (kind == "mapslot") gain(app->game, {Goods::Item, "dado", 1}, nullptr); // gli slot sono pieni: si sceglie
    if (kind == "map") // qualche stanza hardcore, per vederne la decorazione
        for (auto& n : r.floors[0])
            if (n.type == NodeType::Boss || (n.type == NodeType::Enemy && n.layer % 4 == 1)) n.hardcore = true;
    if (kind == "map") // e un diavolo, per vederne l'icona
        for (auto& n : r.floors[0])
            if (n.type == NodeType::Break && n.layer >= 5) {
                n.type = NodeType::Devil;
                break;
            }
    if (kind == "maphard") { // si entra subito in una stanza hardcore
        for (auto& n : r.floors[0]) n.hardcore = n.type == NodeType::Enemy;
        if (!r.choices().empty()) choose_node(app->game, r.choices()[0], now);
    }
    if (want != NodeType::Enemy) {
        // Il nodo voluto viene messo al primo strato, se il piano non ne ha uno raggiungibile
        Node n{want, RoomSize::Normal, 0, 3, r.floors[0][0].next, 0.5f};
        r.floors[0].push_back(n);
    }
    if (want != NodeType::Enemy) {
        const auto& fl = r.floors[0];
        for (int i = 0; i < int(fl.size()); ++i) {
            if (fl[size_t(i)].type != want) continue;
            for (int p2 = 0; p2 < int(fl.size()); ++p2)
                if (std::find(fl[size_t(p2)].next.begin(), fl[size_t(p2)].next.end(), i) != fl[size_t(p2)].next.end())
                    r.node = p2;
            r.node_done = true;
            choose_node(app->game, i, now);
            // La sala giochi è chiusa da due chiavi: la demo la mostra aperta, con kind "maplock" il lucchetto
            if (node_locked(r) && kind != "maplock") {
                int keys = r.keys, bombs = r.bombs;
                r.keys = node_lock(r, fl[size_t(i)]).keys, r.bombs = node_lock(r, fl[size_t(i)]).bombs;
                unlock_node(app->game);
                r.keys = keys, r.bombs = bombs;
            }
            break;
        }
    }
    // STUDIFY_FX=redenzione|void: l'animazione dell'attivo a metà quando scatta lo screenshot
    if (const char* fx = std::getenv("STUDIFY_FX")) {
        double at = GetTime() + (std::getenv("STUDIFY_SHOT_AT") ? std::atof(std::getenv("STUDIFY_SHOT_AT")) : 2.0) - 0.4;
        if (std::string(fx) == "redenzione") app->redemption_t0 = at;
        else {
            Rectangle a = map_area();
            app->void_t0 = at, app->void_at = {a.x + a.width / 2, a.y + a.height / 2};
        }
    }
    // STUDIFY_CURSES=<maschera>: le maledizioni del piano (1 rush, 2 penitence, 4 restless, 8 famine, 16 blindness)
    if (const char* c = std::getenv("STUDIFY_CURSES")) r.curses = std::atoi(c), r.curses_next = kCurseRush;
    // STUDIFY_BOOM=<n>: n bersagli già esplosi nella stanza (relitti, crateri, statua in macerie), e una bomba presa in mano
    if (const char* boom = std::getenv("STUDIFY_BOOM")) {
        r.bombs = 12;
        int n = std::atoi(boom);
        for (Target t : {Target::Statue, Target::Slot, Target::Chicken, Target::Beggar, Target::KeyBeggar, Target::Bed})
            if (n-- > 0 && can_explode(r, t)) explode(app->game, t, now);
        app->bomb_drag = true;
    }
    if (kind == "mapsecret") { // la porta già aperta, e dentro: STUDIFY_SECRET=<seed> sceglie il contenuto
        r.secret_door = true;
        if (const char* seed = std::getenv("STUDIFY_SECRET")) r.seed = std::strtoull(seed, nullptr, 10);
        enter_secret(app->game);
    }
    app->screen = Screen::Run;
    // STUDIFY_ALARM=<secondi>: l'allarme tra le stanze suona da tanti secondi (da 60 i serpenti); con STUDIFY_ALARM_PROMPT=1
    // «sei ancora qui?» è già comparsa, con STUDIFY_ALARM_TYPED=<lettere> la frase è aperta e scritta fin lì
    if (const char* alarm = std::getenv("STUDIFY_ALARM")) {
        r.between.accumulated = kChooseGrace;
        update(app->game, now);
        r.alarm_start = now - std::atof(alarm);
        r.alarm_prompt = std::getenv("STUDIFY_ALARM_PROMPT") ? now - 3 : now + 600;
        if (const char* typed = std::getenv("STUDIFY_ALARM_TYPED")) alarm_demo_typing(std::atoi(typed), now);
    }
    // STUDIFY_CASINO=slot|chicken|aviator: in sala giochi, apre il minigioco e lo avvia
    if (const char* casino = std::getenv("STUDIFY_CASINO")) casino_demo(casino, now);
}

// STUDIFY_THEORY=<argomento>[,<argomento>...][:full]: la teoria aperta accanto agli esercizi (con più argomenti, i tasti
// per sceglierli)
void open_theory_demo() {
    const char* t = std::getenv("STUDIFY_THEORY");
    if (!t) return;
    std::string v = t;
    app->theory_full = v.find(":full") != std::string::npos;
    v = v.substr(0, v.find(':'));
    app->theory_topics.clear();
    for (size_t a = 0; a <= v.size();) {
        size_t b = v.find(',', a);
        if (b == std::string::npos) b = v.size();
        if (b > a) app->theory_topics.push_back(v.substr(a, b - a));
        a = b + 1;
    }
    if (!app->theory_topics.empty()) app->theory_topic = app->theory_topics[0];
}

void apply_demo(const std::string& d, double now) {
    app->overlay_t0 = now - 3;
    if (d == "close") { // si torna al menu principale: il file si chiude
        app->close_slot = true;
    } else if (d.rfind("export:", 0) == 0) { // l'archivio di un world, in Download
        export_world_async(app->slot_dir + "/worlds/" + d.substr(7));
    } else if (d.rfind("import:", 0) == 0) { // un archivio di un world
        go(Screen::Worlds);
        import_world_archive(d.substr(7), false);
    } else if (d == "math") {
        g_math_demo = true;
    } else if (d == "icons") {
        icons_demo();
    } else if (d == "mathcheck") {
        mathcheck();
    } else if (d == "clear") {
        app->overlay = Overlay::Clear;
        app->last_clear = RoomResult{};
        app->last_clear.actual_seconds = 1234;
        app->last_clear.hidden_seconds = 1380;
        app->last_clear.beaten = true;
        app->last_clear.coins = 6;
        app->last_clear.loot = {{Goods::Key, "", 1, 0, false}, {Goods::Sack, "", 1, 0, false}, {Goods::Coins, "", 12, 0, false}, {Goods::Heart, "", 1, 0, false},
                                {Goods::Item, "calamita", 1, 0, false}};
        app->last_clear.score_gain = 20.6;
        app->last_clear.tokens = 2;
        app->last_clear.megatoken = true;
        app->last_clear.room = "demo_1"; // ha misurato una velocità: c'è lo switch
        app->last_clear.measured = true;
        app->last_clear.rate_weight = kRateLow;
        spawn_confetti(180);
    } else if (d == "death") {
        app->overlay = Overlay::Death;
        app->death_lost = 41.5;
    } else if (d.rfind("preview", 0) == 0) { // preview:<prova>[:<stato>]: TEST NEW FEATURE
        size_t c1 = d.find(':'), c2 = c1 == std::string::npos ? c1 : d.find(':', c1 + 1);
        int test = c1 == std::string::npos ? 0 : std::atoi(d.c_str() + c1 + 1);
        int state = c2 == std::string::npos ? 0 : std::atoi(d.c_str() + c2 + 1);
        preview_demo(test, state);
        app->screen = Screen::Preview;
    } else if (d.rfind("map", 0) == 0 && d.find(':') != std::string::npos) {
        demo_map(d, now);
    } else if (d.rfind("final:", 0) == 0) {
        open_world(app->slot_dir + "/worlds/" + d.substr(6));
        // STUDIFY_REAL=<n>: la prova reale n-esima, dalla più recente, al posto di quella del Demiurgo
        auto fb = ai::load_final_boss(app->world.dir);
        if (const char* n = std::getenv("STUDIFY_REAL")) {
            std::vector<RealExam> all = real_exams(app->world);
            size_t i = size_t(std::max(0, std::atoi(n)));
            fb = i < all.size() ? std::optional<FinalBoss>(real_exam_boss(app->world, all[i], kRealExamMinutes)) : std::nullopt;
        }
        if (fb) {
            start_final_boss(app->game, 42, now - 1500, *fb);
            app->has_run = true;
            app->screen = Screen::Run;
        }
    } else if (d.rfind("debug:", 0) == 0) {
        // debug:<world>: il menu dei test; con STUDIFY_DEBUG_TEST=<test> lo avvia (teoria, tempo, vite, shop, ...)
        open_world(app->slot_dir + "/worlds/" + d.substr(6));
        app->screen = Screen::DebugRooms;
        if (const char* t = std::getenv("STUDIFY_DEBUG_TEST")) debug_test(t, now);
        open_theory_demo();
    } else if (d.rfind("discard:", 0) == 0) {
        // discard:<world>: una run di prova che cambia progressi e log, scartata subito (provare solo su una copia)
        open_world(app->slot_dir + "/worlds/" + d.substr(8));
        refresh_worlds(true);
        start_new_run(0);
        if (!app->world.pages.empty()) app->progress.pages_read.insert(page_key(app->world.pages.back()));
        app->progress.ex_speed = 3;
        app->profile.total_study_seconds += 600;
        app->game.log("room_cleared", {{"world", app->world.dir}, {"run", app->game.run.seed}, {"actual_seconds", 36000}});
        discard_run();
    } else if (d.rfind("deleteworld:", 0) == 0) { // deleteworld:<world>: lo elimina (provare solo su una copia)
        std::string error;
        if (!delete_world(app->slot_dir + "/worlds/" + d.substr(12), &error)) std::fprintf(stderr, "%s\n", error.c_str());
        app->screen = Screen::Worlds;
    } else if (d.rfind("session:", 0) == 0) { // session:<world>:<argomento>:teoria|ripasso|esercizi|fine|chiudi|scarta|tieni (solo su una copia)
        std::string rest = d.substr(8), world = rest.substr(0, rest.find(':')), tail = rest.substr(rest.find(':') + 1);
        std::string topic = tail.substr(0, tail.find(':')), what = tail.substr(tail.find(':') + 1);
        open_world(app->slot_dir + "/worlds/" + world);
        app->detail_dir = app->world.dir;
        start_topic_session(topic, what == "esercizi", what == "ripasso");
        if ((what == "fine" || what == "domanda" || what == "chiudi" || what == "scarta" || what == "tieni") && app->has_run && app->game.run.session) {
            Run& r = app->game.run;
            r.room.clock.accumulated += 600;
            for (size_t i = 0; i < r.room.pages.size() && i < 2; ++i) toggle_session_page(r, r.room.pages[i]);
            if (what == "domanda") { // la domanda sulla distrazione; STUDIFY_DOTS: i mezzi pallini scelti
                app->game.run.room.clock.accumulated += 1800;
                ask_distraction(now, [](double at) { finish_theory_session(app->game, at); });
                if (const char* dots = std::getenv("STUDIFY_DOTS")) app->distraction_ask.chosen = std::atoi(dots);
                if (const char* answer = std::getenv("STUDIFY_ANSWER")) { // i mezzi pallini; 11: «Non ho studiato davvero»
                    int h = std::atoi(answer);
                    answer_distraction(now, std::min(h, kDistractionHalves), h > kDistractionHalves);
                    draw_session_end(now);
                    save_all();
                }
            } else {
            finish_theory_session(app->game, now);
            }
            if (what != "fine" && what != "domanda") { // chiudi: la domanda della modalità debug; scarta: NON SALVARE
                close_session(app->game, now);
                end_topic_session();
                if (what != "chiudi" && app->debug_ask) debug_answer(what == "tieni");
            }
        }
    } else if (d.rfind("topicrun:", 0) == 0) { // topicrun:<world>:<argomento> (solo su una copia): la run su argomento
        std::string rest = d.substr(9);
        open_world(app->slot_dir + "/worlds/" + rest.substr(0, rest.find(':')));
        app->detail_dir = app->world.dir;
        start_quick_topic_run(rest.substr(rest.find(':') + 1));
    } else if (d.rfind("master:", 0) == 0) { // master:<world>:<argomento>:0|1|2 (solo su una copia): Completa ora; test: il test, fine: il voto
        std::string rest = d.substr(7), world = rest.substr(0, rest.find(':')), tail = rest.substr(rest.find(':') + 1);
        std::string topic = tail.substr(0, tail.find(':')), what = tail.substr(tail.find(':') + 1);
        open_world(app->slot_dir + "/worlds/" + world);
        app->detail_dir = app->world.dir;
        if (what == "test" || what == "fine") {
            if (auto t = ai::load_master_test(app->world.dir, topic)) {
                start_master_test(app->game, 77, now, topic, t->exercises, t->points, t->minutes);
                app->has_run = true;
                app->screen = Screen::Run;
                if (what == "fine") {
                    app->game.run.room.clock.accumulated += 900;
                    clear_room(app->game, now);
                    std::vector<bool> ok(t->exercises.size(), true);
                    submit_correction(app->game, now, ok);
                }
            }
        } else {
            open_master(topic, std::atoi(what.c_str()), what == "sfida", what == "consulta");
        }
    } else if (d.rfind("stats:", 0) == 0) { // stats:<world>: le statistiche del world
        open_world(app->slot_dir + "/worlds/" + d.substr(6));
        refresh_inflation();
        app->detail_dir = app->world.dir;
        app->screen = Screen::Stats;
    } else if (d.rfind("runs:", 0) == 0) { // runs:<world>: le run del world
        open_world(app->slot_dir + "/worlds/" + d.substr(5));
        refresh_worlds(true);
        app->screen = Screen::DebugRuns;
    } else if (d.rfind("progress:", 0) == 0) { // progress:<world>: i progressi a mano
        open_world(app->slot_dir + "/worlds/" + d.substr(9));
        refresh_worlds(true);
        app->screen = Screen::DebugProgress;
    } else if (d.rfind("rates:", 0) == 0) { // rates:<world>: i rates del world
        open_world(app->slot_dir + "/worlds/" + d.substr(6));
        refresh_worlds(true);
        refresh_inflation();
        app->screen = Screen::DebugRates;
    } else if (d.rfind("summary", 0) == 0) { // summary[:0-4[:indietro]]: giorno, settimana, mese, anno, totale
        int period = 0, back = 0;
        std::sscanf(d.c_str(), "summary:%d:%d", &period, &back);
        summary_demo(period, back);
    } else if (d == "run" && app->has_run) {
        app->screen = Screen::Run;
        open_theory_demo();
    } else if (d == "resetall") {
        // resetall: azzera tutto (provare solo su una copia) e mostra i settings
        std::string error;
        if (!reset_everything(&error)) std::fprintf(stderr, "%s\n", error.c_str());
        app->screen = Screen::Settings;
    } else if (d.rfind("reset:", 0) == 0) {
        // reset:<world>: azzera i progressi (provare solo su una copia) e mostra il dettaglio
        std::string dir = app->slot_dir + "/worlds/" + d.substr(6), error;
        if (!reset_world_progress(dir, &error)) std::fprintf(stderr, "%s\n", error.c_str());
        app->detail_dir = dir;
        app->screen = Screen::WorldDetail;
    } else if (d.rfind("edit:", 0) == 0) {
        // edit:<world>: le impostazioni del world
        app->edit = WorldEditForm{};
        app->detail_dir = app->slot_dir + "/worlds/" + d.substr(5);
        app->screen = Screen::WorldEdit;
    } else if (d.rfind("history:", 0) == 0) { // history:<world>[:scheda]: lo storico
        std::string rest = d.substr(8);
        open_world(app->slot_dir + "/worlds/" + rest.substr(0, rest.find(':')));
        if (rest.find(':') != std::string::npos) {
            int tab = std::atoi(rest.c_str() + rest.find(':') + 1);
            app->history.tab = HistoryTab(std::clamp(tab, 0, 2)); // 0 teoria, 1 esercizi, 2 esami
        }
        if (const char* sel = std::getenv("STUDIFY_SELECT")) app->history.selected = std::atoi(sel); // la voce aperta (0: la prima)
        if (const char* k = std::getenv("STUDIFY_EXAMS")) app->history.exam_kind = std::clamp(std::atoi(k), 0, 3); // boss, Padrone, Enigmista, Demiurgo
        if (const char* r = std::getenv("STUDIFY_REVEAL")) app->history.reveal = r; // come un clic su un esercizio in una stanza
        if (const char* o = std::getenv("STUDIFY_ORDER")) app->history.order = std::clamp(std::atoi(o), 0, 2); // per data, argomento, fonte
        if (const char* g = std::getenv("STUDIFY_OPEN")) app->history.open_groups.insert(g);                  // un gruppo aperto
        app->detail_dir = app->world.dir;
        app->screen = Screen::History;
    } else if (d.rfind("detail:", 0) == 0) {
        app->detail_dir = app->slot_dir + "/worlds/" + d.substr(7);
        app->screen = Screen::WorldDetail;
        // STUDIFY_TOPIC=<id>: il pannello dell'argomento
        // STUDIFY_FLOORS=<1-4>: la scelta dei piani aperta, con quella scelta
        if (const char* f = std::getenv("STUDIFY_FLOORS"))
            app->floors_for = app->detail_dir, app->floors_pick = std::clamp(std::atoi(f), 1, 4);
        // STUDIFY_RAPID=<1-10>: la scelta delle stanze della run rapida
        if (const char* f = std::getenv("STUDIFY_RAPID")) app->floors_for = app->detail_dir, app->floors_rapid = true, app->rapid_rooms = std::clamp(std::atoi(f), 1, 10);
        // STUDIFY_CHALLENGE: la scelta della prova di Sfida il Demiurgo
        if (std::getenv("STUDIFY_CHALLENGE")) {
            open_world(app->detail_dir);
            std::vector<RealExam> all = real_exams(app->world);
            if (!all.empty()) app->challenge_exam = all.front();
            app->challenge_real_all = app->challenge_real_left = int(all.size());
            app->challenge_for = app->detail_dir;
        }
        if (const char* t = std::getenv("STUDIFY_TOPIC")) open_world(app->detail_dir), app->topic_panel = t;
    } else if (d.rfind("chat", 0) == 0) {
        // chat, chathistory, chatcapture, con [:<world>] per aprirli sulla scheda del world
        size_t colon = d.find(':');
        if (colon != std::string::npos) {
            app->detail_dir = app->slot_dir + "/worlds/" + d.substr(colon + 1);
            open_world(app->detail_dir);
            app->screen = Screen::WorldDetail;
        }
        chat_demo(d.substr(0, colon));
    } else {
        if (d.rfind("library:", 0) == 0) {
            open_world(app->slot_dir + "/worlds/" + d.substr(8));
            app->detail_dir = app->world.dir;
            app->screen = Screen::Library;
        }
        static const std::map<std::string, Screen> screens = {
            {"worlds", Screen::Worlds}, {"new", Screen::NewWorld}, {"quick", Screen::QuickPlay},
            {"settings", Screen::Settings}, {"shop", Screen::Shop}, {"debugmenu", Screen::Debug}, {"monitor", Screen::Monitor}};
        if (screens.count(d)) app->screen = screens.at(d);
        if (d == "shop" && std::getenv("STUDIFY_INFLATION")) app->shop_inflation_open = true;
    }
}

// Un campione di testo con formule: i test di ogni world (worlds/<world>/tests/<argomento>.json) e qualche caso difficile
void draw_math_demo() {
    static std::vector<std::string> samples = [] {
        std::vector<std::string> out;
        for (const auto& w : fs::directory_iterator(app->slot_dir + "/worlds")) {
            std::error_code ec;
            for (const auto& f : fs::directory_iterator(w.path() / "tests", ec)) {
                if (f.path().extension() != ".json") continue;
                try {
                    std::ifstream in(f.path());
                    auto j = nlohmann::json::parse(in);
                    for (const auto& q : j["questions"]) out.push_back(q.value("text", "") + "\\par " + q.value("solution", ""));
                } catch (const nlohmann::json::exception&) {
                }
            }
        }
        out.insert(out.begin(), "Si ha \\textbf{per ogni} $x$:\\begin{itemize}\\item $\\|x\\|_\\infty \\le \\|x\\|_2$;\\item "
                                "$\\|x\\|_2 \\le \\sqrt{n}\\,\\|x\\|_\\infty$.\\end{itemize}\\begin{align*} f(x) &= x^3 - 3x \\\\ "
                                "f'(x) &= 3x^2 - 3 \\end{align*} e quindi \\emph{il massimo} è in $x = 1$."
                                "\\[ y'(t) = \\frac{3t^2}{2y(t) + 2}, \\qquad y(0) = 1. \\tag{1} \\]"
                                "\\begin{align} f(x) &= \\frac{x^2}{1 + x^2} \\tag{2} \\\\ g(x) &= x \\notag \\\\[2mm] "
                                "\\int_0^1 f &\\le \\sum_{k=1}^n \\frac{1}{k^2} \\tag{3} \\end{align}");
        return out;
    }();
    float x = 40, y = 30, w = float(GetScreenWidth()) / 2 - 80;
    for (const auto& t : samples) {
        if (y > float(GetScreenHeight()) - 100) {
            if (x > 100) break;
            x += float(GetScreenWidth()) / 2, y = 30;
        }
        y += ui::rich_text(t, x, y, w, 20, col::text) + 26;
    }
}

} // namespace sapp
