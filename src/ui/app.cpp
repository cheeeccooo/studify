// Lo stato dell'app e il main: i salvataggi, i world, la run (avvio, chiusura, ciò che è successo), il Demiurgo e la
// forgia, i widget comuni, poi la finestra e il ciclo di un frame. Le schermate sono negli screens_*.cpp.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>

#include <nlohmann/json.hpp>
#include <future>
#include <set>

#include "ai/agent.hpp"
#include "ai/process.hpp"
#include "core/install.hpp"
#include "core/paths.hpp"
#include "save/save.hpp"
#include "ui/app_state.hpp"
#include "ui/awake.hpp"
#ifdef __APPLE__
#include "ui/macos.hpp"
#endif
#include "ui/math.hpp"
#include "ui/setup.hpp"
#include "world/history.hpp"
#include "world/registry.hpp"

namespace fs = std::filesystem;

namespace sapp {

App* app = nullptr;

double now_s() {
    return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
}

// Le risorse del gioco (data/, assets/, microtex/), di sola lettura: variabile STUDIFY_ROOT, poi quelle che la
// compilazione mette nell'app (Contents/Resources su macOS, accanto all'eseguibile altrove), poi la cartella dei
// sorgenti usata in compilazione. I dati di chi gioca stanno altrove (core/paths.hpp).
static std::string find_root() {
    auto ok = [](const fs::path& p) { return fs::exists(p / "data" / "meta_shop.json"); };
    if (const char* env = std::getenv("STUDIFY_ROOT"); env && ok(env)) return env;
    fs::path exe = GetApplicationDirectory();
    for (const fs::path& p : {exe / ".." / "Resources", exe})
        if (ok(p)) return fs::weakly_canonical(p).string();
    return STUDIFY_ROOT;
}

// Avviata dal Finder (o da un'icona) l'app ha un PATH ridotto, che passa anche a Claude Code e a ciò che lui lancia
// (pdftoppm, pdflatex): si aggiungono le cartelle dove l'installer mette gli strumenti
static void extend_path() {
#ifndef _WIN32
    std::string path = std::getenv("PATH") ? std::getenv("PATH") : "/usr/bin:/bin";
    std::vector<std::string> extra;
    if (const char* home = std::getenv("HOME")) extra.push_back(std::string(home) + "/.local/bin");
    for (const char* d : {"/opt/homebrew/bin", "/usr/local/bin", "/Library/TeX/texbin"}) extra.emplace_back(d);
    std::error_code ec;
    for (const auto& year : fs::directory_iterator("/usr/local/texlive", ec)) // TeX Live installato a mano
        for (const auto& arch : fs::directory_iterator(year.path() / "bin", ec)) extra.push_back(arch.path().string());
    for (const auto& d : extra)
        if (fs::is_directory(d, ec) && (":" + path + ":").find(":" + d + ":") == std::string::npos) path += ":" + d;
    setenv("PATH", path.c_str(), 1);
#endif
}

// ---------------------------------------------------------------- stato e salvataggi

// Una stanza di esercizi (o un esame) si chiude: la sua scheda nello storico del world, con esercizi, esiti, risposte
// date e tempi. extra: quello che sa solo chi chiama (voto e commenti della prova finale).
void record_room_history(double now, const std::vector<bool>& ok, const nlohmann::json& extra) {
    if (app->sandbox || !app->has_run) return;
    const Run& r = app->game.run;
    const Room& room = r.room;
    if (room.kind == RoomKind::Theory || room.exercises.empty()) return;
    const QuizState& q = app->quiz;
    bool quiz = q.key == room_id(r);
    nlohmann::json exs = nlohmann::json::array();
    for (size_t i = 0; i < room.exercises.size(); ++i) {
        const std::string& id = room.exercises[i];
        nlohmann::json x = {{"id", id}, {"ok", i < ok.size() && ok[i]}};
        if (r.final_boss) {
            // Nella prova del Demiurgo gli "esercizi" sono le etichette dei quesiti; in quella reale, esercizi veri
            const Exercise* e = app->world.exercise(id);
            x["label"] = e ? e->label : id;
            if (i < room.points.size()) x["points"] = room.points[i];
        }
        if (quiz) {
            if (auto it = q.vf.find(id); it != q.vf.end()) x["vf"] = it->second;
            if (auto it = q.self.find(id); it != q.self.end()) x["self"] = it->second;
            if (auto it = q.know.find(id); it != q.know.end()) x["know"] = it->second;
            if (auto it = q.open.find(id); it != q.open.end()) {
                std::vector<std::string> notes;
                for (const auto& f : it->second) notes.push_back(f.text);
                x["notes"] = notes;
            }
        } else if (i < app->marks.size()) {
            x["mark"] = app->marks[i];
        }
        exs.push_back(x);
    }
    nlohmann::json rec = {{"t", now},
                          {"seed", r.seed},
                          {"floor", r.floor + 1},
                          {"lives", room.kind == RoomKind::Lives},
                          {"hardcore", room.hardcore},
                          {"boss", room.boss},
                          {"exam", room.exam}, // l'Enigmista
                          {"final", r.final_boss},
                          {"seconds", room.clock.elapsed(now)},
                          {"hidden_seconds", room.hidden_seconds},
                          {"est_minutes", room.est_minutes},
                          {"exercises", exs}};
    for (const auto& [k, v] : extra.items()) rec[k] = v;
    app->pending_record = rec;
}

// La scheda della stanza appena completata, con le risposte date preparate da record_room_history
static void save_room_card(const RoomCard& c) {
    if (app->sandbox || !app->has_world) return;
    const Run& r = app->game.run;
    nlohmann::json rec = app->pending_record.is_object() ? app->pending_record : nlohmann::json::object();
    app->pending_record = nullptr;
    if (!rec.contains("floor")) rec["floor"] = r.floor + 1;
    rec["hidden_seconds"] = r.room.hidden_seconds;
    rec["est_minutes"] = r.room.est_minutes;
    if (!rec.contains("lives")) rec["lives"] = c.kind == kCardLives;
    if (!rec.contains("hardcore")) rec["hardcore"] = r.room.hardcore;
    if (r.debug) rec["debug_run"] = r.seed; // modalità debug: si toglie se non la si salva
    if (!r.real_exam.empty()) rec["real_exam"] = r.real_exam;
    // Gli esami: i boss con gli esercizi (quelli di teoria o di lettura, con gli switch della run, sono stanze come le altre)
    bool exam = (c.boss && (c.kind == kCardExercises || c.kind == kCardLives)) || c.kind == kCardFinal || c.master;
    std::string stamp = save_card(app->world.dir, exam ? kHistoryExams : kHistoryRooms, c, rec);
    // La prova finale si riscrive a ogni evocazione: nello storico ne resta una copia
    if (r.final_boss && !r.final_dir.empty())
        for (const char* f : {"prova.pdf", "soluzioni.pdf"}) {
            std::error_code ec;
            fs::path dst = fs::path(app->world.dir) / "history" / kHistoryExams / (stamp + "_" + f);
            fs::copy_file(fs::path(r.final_dir) / f, dst, fs::copy_options::overwrite_existing, ec);
        }
}

void save_room_ui() {
    if (app->sandbox || !app->has_run) return;
    const Run& r = app->game.run;
    // Si parte da quello che c'era per la stessa stanza: ciò che l'interfaccia non ha ancora riaperto resta com'era
    nlohmann::json j = app->room_ui.value("key", std::string()) == room_id(r) ? app->room_ui : nlohmann::json::object();
    j["key"] = room_id(r);
    if (!app->room_view_key.empty() && app->room_view_key.rfind(std::to_string(r.seed) + ":" + std::to_string(r.room.from_page) + ":", 0) == 0)
        j["page"] = app->room_view.current, j["segment"] = app->room_segment;
    const QuizState& q = app->quiz;
    if (q.key == room_id(r)) {
        nlohmann::json open = nlohmann::json::object();
        for (const auto& [id, fields] : q.open) {
            std::vector<std::string> texts;
            for (const auto& f : fields) texts.push_back(f.text);
            open[id] = texts;
        }
        j["quiz"] = {{"current", q.current}, {"vf", q.vf}, {"open", open}, {"self", q.self}, {"know", q.know}};
    }
    if (!app->ex_key.empty() && app->ex_key.rfind(room_id(r), 0) == 0) j["marks"] = app->marks;
    app->room_ui = j;
    std::ofstream(fs::path(app->run_path).parent_path() / "room_ui.json") << j.dump();
}

void save_all() {
    if (app->sandbox || !app->slot) return; // durante i test delle stanze non si tocca niente su disco
    save_profile(app->profile_path, app->profile);
    if (app->has_world) {
        save_progress(app->world.dir, app->progress);
    }
    if (app->has_run) {
        if (!app->away) app->game.run.alive_at = now_s(); // fuori dall'app l'ultimo segno di vita resta quello di prima
        save_run(app->run_path, app->game.run);
        save_room_ui();
    }
    app->last_save = now_s();
}

void save_settings_now() {
    if (app->slot) save_settings(app->settings_path, app->settings); // senza un file aperto le settings non sono di nessuno
}

bool open_world(const std::string& dir) {
    if (app->has_world && app->world.dir == dir) return true;
    try {
        app->world = load_world(dir);
        app->progress = load_progress(dir);
        app->has_world = true;
        app->world_error.clear();
        app->profile.selected_world = dir;
    } catch (const std::exception& e) {
        app->has_world = false;
        app->world_error = e.what();
    }
    app->game.world = &app->world;
    app->game.progress = &app->progress;
    return app->has_world;
}

// I salvataggi con il segnalibro diventano schede, una volta sola, prima di leggerli; quelli senza "solved" si rifanno
static void migrate_all_worlds() {
    for (const char* sub : {"worlds", "quick"}) {
        std::error_code ec;
        for (const auto& e : fs::directory_iterator(fs::path(app->slot_dir) / sub, ec)) {
            if (!fs::exists(e.path() / "world.json") || !fs::exists(e.path() / "progress.json")) continue;
            try {
                World w = load_world(e.path().string());
                migrate_progress(w, app->log_path);
                // Prima che le barre non scendessero più: gli esercizi fatti giusti almeno una volta si rifanno dalle schede
                std::ifstream in(e.path() / "progress.json");
                if (!nlohmann::json::parse(in, nullptr, false).contains("solved")) {
                    WorldProgress p = load_progress(w.dir);
                    replay_from_disk(w, p);
                    save_progress(w.dir, p);
                }
            } catch (const std::exception&) {
            }
        }
    }
}

void refresh_worlds(bool force) {
    double now = now_s();
    if (!force && now - app->worlds_refreshed < 2) return;
    app->worlds_refreshed = now;
    app->worlds.clear();
    std::vector<std::pair<fs::path, bool>> dirs;
    for (bool quick : {false, true}) {
        fs::path root = fs::path(app->slot_dir) / (quick ? "quick" : "worlds");
        if (!fs::exists(root)) continue;
        std::vector<fs::path> found;
        for (const auto& e : fs::directory_iterator(root))
            if (e.is_directory()) found.push_back(e.path());
        std::sort(found.begin(), found.end());
        for (const auto& d : found) dirs.emplace_back(d, quick);
    }
    for (const auto& [d, quick] : dirs) {
        std::string dir = d.string();
        WorldEntry w;
        w.dir = dir;
        fs::path wj = d / "world.json";
        if (fs::exists(wj)) {
            long long mtime = fs::last_write_time(wj).time_since_epoch().count();
            auto it = app->world_cache.find(dir);
            if (it != app->world_cache.end() && it->second.first == mtime) {
                w = it->second.second;
            } else {
                try {
                    World world = load_world(dir);
                    w.name = world.name;
                    w.built = true;
                    w.pages_total = int(world.pages.size());
                    w.exercises = int(world.exercises.size());
                    w.capabilities = int(world.capabilities.size());
                    w.exam_date = world.exam.date;
                } catch (const std::exception& e) {
                    w.name = d.filename().string();
                    w.error = e.what();
                }
                app->world_cache[dir] = {mtime, w};
            }
            WorldProgress prog = load_progress(dir);
            w.pages_done = std::min(w.pages_total, int(prog.pages_read.size()));
            try {
                World world = load_world(dir);
                Platinum pl = platinum(world, prog);
                auto bars = all_topic_bars(world, prog);
                for (const auto& t : world.topics) { // il diamante vale anche le sue tre stelline
                    const TopicBars& b = bars[t.id];
                    w.stars += b.diamond ? 3 : b.stars();
                    w.diamonds += b.diamond;
                }
                w.platinum_progress = pl.platinum_progress();
                w.dead_god_progress = pl.total();
                w.has_platinum = pl.platinum;
                w.has_dead_god = pl.dead_god;
            } catch (const std::exception&) {
            }
        } else if (auto meta = ai::load_meta(dir)) {
            w.name = meta->name;
            w.exam_date = meta->exam_date;
        } else {
            continue; // cartella estranea
        }
        w.dir = dir;
        w.quick = quick;
        w.parked = fs::exists(parked_run_path(dir));
        app->worlds.push_back(w);
    }
}

void refresh_inflation() {
    refresh_worlds(); // la lista può essere vecchia (un world creato o finito di costruire da poco): al più 2 secondi
    double now = now_s();
    std::vector<Pressure> worlds;
    for (const auto& w : app->worlds) {
        if (!w.built) continue; // anche le partite rapide: con una data obiettivo pesano come i world
        try {
            // Il world aperto ha i progressi in memoria, più freschi di quelli su disco
            bool open = app->has_world && app->world.dir == w.dir;
            worlds.push_back(world_pressure(open ? app->world : load_world(w.dir), open ? app->progress : load_progress(w.dir),
                                            world_study_rate(app->log_path, w.dir, now).per_day, now));
        } catch (const std::exception&) {
        }
    }
    app->inflation = combine_pressures(worlds, app->settings.awake_hours);
    app->profile.exchange_rate = app->inflation.rate;
    app->game.coin_multiplier = coin_multiplier_for(app->inflation.pressure);
}

void go(Screen s) {
    if (app->sandbox && s != Screen::Run && s != Screen::DebugRooms) sandbox_end();
    app->screen = s;
    app->scroll = 0;
    app->detail_scroll[0] = app->detail_scroll[1] = 0;
    app->confirm_until = 0;
    app->floors_for.clear(); // uscendo dal world la scelta dei piani o delle stanze si chiude
    app->floors_rapid = false;
    app->challenge_for.clear();
    if (s == Screen::Worlds || s == Screen::Summary || s == Screen::DebugRates || s == Screen::DebugRuns || s == Screen::DebugProgress) refresh_worlds(true);
    if (s == Screen::Shop || s == Screen::Start || s == Screen::DebugRates || s == Screen::Stats) refresh_inflation();
}

// Lacune automatiche: capacità d'esame che sbagli e senza esercizi nuovi, il Demiurgo ne scrive (una volta al giorno)
void maybe_auto_gaps(double now) {
    if (app->sandbox || app->claude_version.empty() || !app->has_world || !app->world.by_demiurge) return;
    if (app->forge && app->forge->status().running) return;
    if (now - app->progress.auto_gaps_at < 86400) return;
    auto weak = weak_exam_capabilities(app->world, app->progress);
    if (weak.empty()) return;
    app->progress.auto_gaps_at = now;
    app->forge = std::make_unique<ai::BossForge>(app->root, app->world.dir, app->settings, ai::ForgeMode::Gaps);
    app->forge->set_focus(weak);
    app->forge->start();
    append_log(app->log_path, now, "auto_gaps", {{"capabilities", weak}});
    show_toast(std::string(app->world.quick ? "L'Enigmista" : "Il Demiurgo") +
                   " ha visto dove sbagli: sta scrivendo esercizi nuovi in stile esame su quei punti.",
               7);
}

// Argomenti appena studiati senza esercizi da fare: il Demiurgo ne scrive, una volta per argomento
void maybe_topic_exercises(double now) {
    if (app->sandbox || app->claude_version.empty() || !app->has_world || !app->world.by_demiurge) return;
    if (app->forge && app->forge->status().running) return; // ci riprova dopo la prossima stanza
    auto topics = topics_without_exercises(app->world, app->progress);
    if (topics.empty()) return;
    if (topics.size() > 3) topics.resize(3);
    std::vector<std::string> caps, allowed;
    for (const auto& c : app->world.capabilities)
        if (std::find(topics.begin(), topics.end(), c.topic) != topics.end() && caps.size() < 6) caps.push_back(c.id);
    if (caps.empty()) return;
    for (const auto& t : unlocked_topics(app->world, app->progress)) allowed.push_back(t);
    for (const auto& t : topics) app->progress.exercises_asked.insert(t);
    app->forge_topics = topics;
    app->forge = std::make_unique<ai::BossForge>(app->root, app->world.dir, app->settings, ai::ForgeMode::Gaps);
    app->forge->set_focus(caps, true, allowed);
    app->forge->start();
    append_log(app->log_path, now, "topic_exercises", {{"topics", topics}});
    std::string names;
    for (const auto& t : topics) names += (names.empty() ? "" : ", ") + (app->world.topic(t) ? app->world.topic(t)->title : t);
    show_toast(std::string(app->world.quick ? "L'Enigmista" : "Il Demiurgo") + " scrive esercizi su " + names +
                   ": nel materiale non ce n'erano da fare adesso. Usciranno nelle prossime stanze.",
               8);
    save_all();
}

void announce_review(const RoomResult& res) {
    maybe_auto_gaps(now_s());
    maybe_topic_exercises(now_s());
    if (res.review.empty()) return;
    std::string names;
    for (const auto& t : res.review) {
        const Topic* tp = app->world.topic(t);
        names += (names.empty() ? "" : ", ") + (tp ? tp->title : t);
    }
    show_toast("Da ripassare: " + names + ". Rileggilo con Ripassa teoria, dal pannello dell'argomento.", 7);
}

void show_toast(const std::string& s, double seconds) {
    app->toast = s;
    app->toast_until = now_s() + seconds;
}

bool run_active() {
    return app->has_run && app->game.run.phase != Phase::Completed && app->game.run.phase != Phase::Lost;
}

bool is_quick_dir(const std::string& dir) { return fs::path(dir).parent_path().filename() == "quick"; }

// Com'era tutto alla partenza della run: serve solo se poi la si scarta (discard_run). Un victory lap di una run di debug
// continua la stessa fotografia: si aggiunge solo il suo seed
static fs::path run_start_dir(const std::string& world_dir) { return fs::path(world_dir) / "run_start"; }

void remember_run_start(bool continuing) {
    if (app->sandbox) return;
    fs::path d = run_start_dir(app->world.dir);
    std::error_code ec;
    if (continuing && fs::exists(d / "seeds.txt")) {
        std::ofstream(d / "seeds.txt", std::ios::app) << app->game.run.seed << "\n";
        return;
    }
    fs::remove_all(d, ec);
    fs::create_directories(d, ec);
    save_progress(d.string(), app->progress);
    save_profile((d / "profile.json").string(), app->profile);
    std::ofstream(d / "seed.txt") << app->game.run.seed;
    std::ofstream(d / "seeds.txt") << app->game.run.seed << "\n";
    std::ofstream(d / "from.txt") << std::fixed << now_s();
}

// In modalità debug una run, una sessione o una sfida si segna: alla fine si sceglie se salvarla
static void mark_debug(bool continuing = false) {
    if (!app->settings.debug && !continuing) return;
    app->game.run.debug = true;
    remember_run_start(continuing);
}

void start_new_run(int lap, bool quick, const Run* carry, int floors) {
    uint64_t seed = app->rng() % 1000000000ull; // corto, da poter leggere e annotare
    start_run(app->game, seed, lap, now_s(), quick, carry, floors);
    if (carry && carry->debug) mark_debug(true); // il victory lap di una run di debug
    else if (app->settings.debug) mark_debug();
    else remember_run_start();
    app->has_run = true;
    go(Screen::Run);
    save_all();
}

void start_topic_session(const std::string& topic, bool exercises, bool review) {
    uint64_t seed = app->rng() % 1000000000ull;
    double now = now_s();
    bool ok = false;
    if (exercises) {
        std::string next = next_session_exercise(app->world, app->progress, topic, review, now);
        ok = !next.empty() && start_exercise_session(app->game, seed, now, topic, next, review);
    } else {
        ok = start_theory_session(app->game, seed, now, topic, review);
    }
    if (!ok) {
        show_toast("Non c'è niente da fare su questo argomento");
        return;
    }
    mark_debug();
    app->has_run = true;
    app->topic_panel.clear();
    app->room_view_key.clear();
    go(Screen::Run);
    save_all();
}

void start_new_rapid_run(int rooms) {
    start_rapid_run(app->game, app->rng() % 1000000000ull, now_s(), rooms);
    if (app->settings.debug) mark_debug();
    else remember_run_start();
    app->has_run = true;
    go(Screen::Run);
    save_all();
}

void start_quick_topic_run(const std::string& topic) {
    uint64_t seed = app->rng() % 1000000000ull;
    if (!start_topic_run(app->game, seed, now_s(), topic)) {
        show_toast("Non resta niente da fare su questo argomento");
        return;
    }
    if (app->settings.debug) mark_debug();
    else remember_run_start();
    app->has_run = true;
    app->topic_panel.clear();
    go(Screen::Run);
    save_all();
}

void end_topic_session() {
    app->topic_panel = app->game.run.session_topic; // si torna all'argomento, per continuare
    app->history.dirty = true;
    close_run();
    refresh_inflation();
}

void close_run() {
    if (app->sandbox) { // il test di una stanza: si torna a com'era prima
        sandbox_end();
        go(Screen::DebugRooms);
        return;
    }
    // Giocata in modalità debug: prima si sceglie se salvarla (draw_debug_save_prompt), poi si chiude
    if (app->has_run && app->game.run.debug && !app->debug_answered) {
        app->debug_ask = true;
        return;
    }
    app->debug_answered = false;
    app->debug_on_save = nullptr;
    if (!app->game.run.run_topic.empty()) app->topic_panel = app->game.run.run_topic; // si torna all'argomento
    delete_run(app->run_path);
    app->has_run = false;
    std::error_code ec;
    fs::remove_all(run_start_dir(app->world.dir), ec);
    app->detail_dir = app->world.dir;
    go(Screen::WorldDetail);
    save_all();
}

// Ciò che una giocata ha lasciato, tolto come se non fosse mai partita: profilo e progressi della fotografia iniziale, le
// righe del log e le schede delle sue run (e del suo victory lap) o della sessione, i fogli delle stanze, le consegne
// corrette da Claude con le loro conversazioni, la partita salvata
static void forget_play(uint64_t seed) {
    std::string dir = app->world.dir;
    fs::path d = run_start_dir(dir);
    std::set<uint64_t> seeds = {seed};
    uint64_t s = 0;
    std::ifstream in(d / "seeds.txt");
    while (in >> s) seeds.insert(s);
    double from = 0;
    std::ifstream(d / "from.txt") >> from;
    uint64_t saved_seed = 0;
    std::ifstream(d / "seed.txt") >> saved_seed;
    if (seeds.count(saved_seed)) {
        app->progress = load_progress(d.string());
        Profile start = load_profile((d / "profile.json").string());
        start.selected_world = app->profile.selected_world;
        start.exchange_rate = app->profile.exchange_rate;
        start.leisure_history = app->profile.leisure_history;
        start.active_session = app->profile.active_session;
        app->profile = start;
    }
    auto mine = [&](const nlohmann::json& data) {
        return seeds.count(data.value("run", uint64_t(0))) > 0 || seeds.count(data.value("debug_run", uint64_t(0))) > 0;
    };
    remove_log_rows(app->log_path, [&](const nlohmann::json& row) { return mine(row.value("data", nlohmann::json::object())); });
    for (const char* kind : {kHistoryRooms, kHistoryExams})
        for (const auto& e : load_history(dir, kind, true))
            if ((e.data.value("seed", uint64_t(0)) && seeds.count(e.data.value("seed", uint64_t(0)))) || mine(e.data)) delete_history(e);
    std::error_code ec;
    std::vector<fs::path> gone;
    for (const auto& f : fs::directory_iterator(fs::path(dir) / "rooms", ec))
        for (uint64_t k : seeds)
            if (f.path().filename().string().rfind(std::to_string(k) + "_", 0) == 0) gone.push_back(f.path());
    for (const auto& f : fs::directory_iterator(fs::path(dir) / "boss" / "consegne", ec)) {
        auto t = fs::last_write_time(f.path(), ec);
        auto sys = std::chrono::time_point_cast<std::chrono::system_clock::duration>(t - fs::file_time_type::clock::now() + std::chrono::system_clock::now());
        if (from > 0 && double(std::chrono::system_clock::to_time_t(sys)) >= from - 1) {
            forget_claude_sessions(claude_projects_dir(), f.path().string());
            gone.push_back(f.path());
        }
    }
    for (const auto& f : gone) fs::remove_all(f, ec);
    prune_empty_dirs(fs::path(dir) / "rooms", dir);
    prune_empty_dirs(fs::path(dir) / "boss" / "consegne", dir);
    fs::remove(fs::path(app->run_path).parent_path() / "room_ui.json", ec);
    if (auto parked = load_run(parked_run_path(dir)); parked && seeds.count(parked->seed)) delete_run(parked_run_path(dir));
}

// Una giocata in modalità debug tenuta: le righe e le schede perdono il segno di debug
static void keep_play(uint64_t seed) {
    edit_log_rows(app->log_path, [&](nlohmann::json& row) {
        if (!row.contains("data") || row["data"].value("debug_run", uint64_t(0)) != seed) return false;
        row["data"].erase("debug_run");
        return true;
    });
    for (const char* kind : {kHistoryRooms, kHistoryExams})
        for (auto& e : load_history(app->world.dir, kind, true))
            if (e.data.value("debug_run", uint64_t(0)) == seed) {
                e.data.erase("debug_run");
                std::ofstream(e.path) << e.data.dump(1);
            }
    if (app->debug_on_save) app->debug_on_save(); // ciò che si fa solo se si salva (il test del Padrone usato)
}

void discard_run() {
    forget_play(app->game.run.seed);
    app->debug_answered = true;
    close_run();
    refresh_inflation();
    save_all();
    show_toast("Modalità debug: non è stato salvato niente", 4);
}

void debug_answer(bool save) {
    app->debug_ask = false;
    if (!save) {
        discard_run();
        return;
    }
    keep_play(app->game.run.seed);
    app->debug_answered = true;
    close_run();
    refresh_inflation();
    show_toast("Salvato", 3);
}

void draw_debug_save_prompt() {
    if (!app->debug_ask) return;
    float W = float(GetScreenWidth()), H = float(GetScreenHeight()), cx = W / 2;
    DrawRectangle(0, 0, int(W), int(H), Fade(BLACK, 0.65f));
    Rectangle a{cx - 330, H / 2 - 150, 660, 300};
    ui::panel(a, col::panel);
    DrawRectangleRoundedLinesEx(a, 0.06f, 8, 2, col::orange);
    ui::text_center("MODALITÀ DEBUG", cx, a.y + 34, 22, col::orange, true);
    ui::text_center("Salvare quello che hai fatto?", cx, a.y + 80, 30, col::text, true);
    ui::text_center("Se no, non ne resta niente: progressi, score, token, storico e log tornano com'erano.", cx, a.y + 132, 16, col::dim);
    if (btn({cx - 300, a.y + 190, 280, 72}, "SALVA", true, col::green, 26)) debug_answer(true);
    else if (btn({cx + 20, a.y + 190, 280, 72}, "NON SALVARE", true, col::red, 26)) debug_answer(false);
}

std::string parked_run_path(const std::string& world_dir) { return (fs::path(world_dir) / "run.json").string(); }

void park_run() {
    save_all();
    save_run(parked_run_path(app->game.run.world_dir), app->game.run);
    delete_run(app->run_path);
    app->has_run = false;
    refresh_worlds(true);
    if (!app->game.run.run_topic.empty()) app->detail_dir = app->world.dir, app->topic_panel = app->game.run.run_topic;
    go(app->game.run.run_topic.empty() ? Screen::QuickPlay : Screen::WorldDetail);
}

bool resume_parked(const std::string& dir) {
    if (run_active()) return false;
    auto saved = load_run(parked_run_path(dir));
    if (!saved || !open_world(dir)) return false;
    app->game.run = *saved;
    app->has_run = true;
    delete_run(parked_run_path(dir));
    save_all();
    go(Screen::Run);
    return true;
}

void spawn_confetti(int n) {
    std::uniform_real_distribution<float> u(0, 1);
    Color palette[] = {col::gold, col::red, col::green, col::blue, col::purple, col::text};
    float w = float(GetScreenWidth());
    for (int i = 0; i < n; ++i) {
        Particle p;
        p.p = {u(app->rng) * w, -20 - u(app->rng) * 200};
        p.v = {(u(app->rng) - 0.5f) * 160, 120 + u(app->rng) * 260};
        p.c = palette[app->rng() % 6];
        p.rot = u(app->rng) * 360;
        p.vr = (u(app->rng) - 0.5f) * 600;
        p.size = 6 + u(app->rng) * 8;
        app->particles.push_back(p);
    }
}

void handle_events(const std::vector<Event>& events) {
    for (const auto& e : events) {
        switch (e.type) {
        case EventType::HalfHeartLost:
            PlaySound(app->snd.hurt);
            app->hurt_until = now_s() + 0.7;
            break;
        case EventType::TimeRevealed:
            PlaySound(app->snd.timeup);
            show_toast("Tempo da battere superato: era " + ui::fmt_time(e.value));
            break;
        case EventType::Death:
            PlaySound(app->snd.death);
            app->overlay = Overlay::Death;
            app->overlay_t0 = now_s();
            app->death_lost = e.value;
            break;
        case EventType::Alarm:
            break; // suona in loop finché non lo si spegne (alarm.cpp)
        case EventType::ExamOver: { // simulazione d'esame (Demiurgo o Enigmista): tempo scaduto, sveglia e consegna
            if (app->game.run.phase != Phase::Room) break;
            bool final = app->game.run.final_boss;
            PlaySound(app->snd.timeup); // il suono dei timer
            show_toast(final ? "Tempo scaduto: penne giù, si consegna" : "Tempo scaduto: le risposte sono consegnate", 8);
            clear_room(app->game, now_s());
            quiz_on_submitted(); // come alla conferma
            app->room_view.path.clear();
            save_all();
            break;
        }
        case EventType::RunLost:
            PlaySound(app->snd.death);
            break;
        case EventType::ShieldUsed:
            PlaySound(app->snd.coin);
            show_toast("Lo Scudo ha assorbito il colpo");
            break;
        case EventType::FloorLost:
            PlaySound(app->snd.death);
            show_toast("Piano perso: lo score di questo piano non c'è più");
            break;
        }
    }
    if (!events.empty()) save_all();
}

void start_demiurge(const std::string& world_dir, bool ignore_wait) {
    if (app->demiurge && app->demiurge->status().running) {
        if (app->demiurge->world_dir() == world_dir) {
            if (!ignore_wait) return;
            app->demiurge->stop(); // riparte subito, senza aspettare il reset del limite
        } else {
            show_toast("Il Demiurgo sta già costruendo un altro world: aspetta che finisca");
            return;
        }
    }
    app->demiurge = std::make_unique<ai::Demiurge>(app->root, world_dir, app->settings);
    app->demiurge->start(ignore_wait);
    app->demiurge_reload = ai::world_built(world_dir); // un giro di aggiornamento
    app->demiurge_watch = true;
}

bool reset_world_progress(const std::string& dir, std::string* error) {
    bool this_run = app->has_run && app->game.run.world_dir == dir;
    if (this_run && run_active()) {
        *error = "C'è una run in corso su questo world: abbandonala prima";
        return false;
    }
    if (this_run) {
        delete_run(app->run_path);
        app->has_run = false;
    }
    std::error_code ec;
    fs::remove(parked_run_path(dir), ec); // partita rapida salvata a un checkpoint
    WorldProgress old = app->has_world && app->world.dir == dir ? app->progress : load_progress(dir);
    WorldProgress fresh;
    // Le velocità restano, le schede no: da adesso le velocità ripartono da qui
    fresh.base = {old.theory_samples, old.ex_speed, old.correction_speed, old.ex_rooms, old.rooms_cleared};
    fresh.theory_samples = old.theory_samples;
    fresh.ex_speed = old.ex_speed;
    fresh.correction_speed = old.correction_speed;
    fresh.rooms_cleared = old.rooms_cleared;
    fresh.ex_rooms = old.ex_rooms;
    delete_all_cards(dir);
    save_progress(dir, fresh);
    if (app->has_world && app->world.dir == dir) app->progress = fresh;
    app->world_cache.erase(dir);
    refresh_worlds(true);
    save_all();
    return true;
}

bool reset_everything(std::string* error) {
    if (app->sandbox) {
        *error = "Chiudi prima il test della stanza";
        return false;
    }
    std::error_code ec;
    std::vector<fs::path> dirs;
    for (const char* sub : {"worlds", "quick"}) {
        fs::path root = fs::path(app->slot_dir) / sub;
        if (!fs::exists(root)) continue;
        for (const auto& e : fs::directory_iterator(root))
            if (e.is_directory() && fs::exists(e.path() / "progress.json")) dirs.push_back(e.path());
    }

    // Run in corso (anche a metà stanza), partite rapide salvate e svago aperto: via
    ui::pdf_close(app->room_view);
    app->room_view_key.clear();
    delete_run(app->run_path);
    app->has_run = false;
    for (const auto& d : dirs) {
        fs::remove(d / "run.json", ec);
        for (const char* gone : {"history", "rooms", "run_start", "tests"}) fs::remove_all(d / gone, ec);
        save_progress(d.string(), WorldProgress{}); // anche la velocità: si ricalibra
    }
    if (app->has_world) app->progress = WorldProgress{};
    Profile fresh;
    fresh.selected_world = app->profile.selected_world;
    app->profile = fresh;
    fs::remove(app->log_path, ec); // il log alimenta l'inflazione: si riparte senza storico
    app->world_cache.clear();
    refresh_worlds(true);
    refresh_inflation();
    save_all();
    return true;
}

bool delete_world(const std::string& dir, std::string* error) {
    bool this_run = app->has_run && app->game.run.world_dir == dir;
    if (this_run && run_active()) {
        *error = "C'è una run in corso su questo world: abbandonala prima";
        return false;
    }
    // Il Demiurgo di questa finestra si ferma prima del controllo: il suo file di lock risulterebbe
    // "un'altra finestra". Fermandosi lo rimuove.
    if (app->demiurge && app->demiurge->world_dir() == dir) app->demiurge.reset();
    if (ai::busy_elsewhere(dir)) {
        *error = "Il Demiurgo ci sta lavorando in un'altra finestra";
        return false;
    }
    // Chiude i file aperti, che su Windows bloccherebbero l'eliminazione
    if (app->forge && app->forge->world_dir() == dir) app->forge.reset();
    ui::pdf_close(app->lib_view);
    if (this_run) {
        ui::pdf_close(app->room_view);
        app->room_view_key.clear();
        delete_run(app->run_path);
        app->has_run = false;
    }
    if (app->has_world && app->world.dir == dir) app->has_world = false;
    if (app->profile.selected_world == dir) app->profile.selected_world.clear();

    std::error_code ec;
    fs::remove_all(dir, ec);
    bool failed = bool(ec);
    std::string reason = ec.message();
    // Di un world eliminato non resta traccia: né nel log né tra le conversazioni di Claude Code
    std::set<uint64_t> runs;
    for (const auto& r : load_run_records(app->log_path, dir)) runs.insert(r.seed);
    remove_log_rows(app->log_path, [&](const nlohmann::json& row) {
        auto d = row.value("data", nlohmann::json::object());
        return d.value("world", std::string()) == dir || d.value("dir", std::string()) == dir || runs.count(d.value("run", uint64_t(0))) > 0;
    });
    app->world_cache.erase(dir);
    refresh_worlds(true);
    std::vector<std::string> others;
    for (const auto& e : app->worlds) others.push_back(e.dir);
    forget_claude_sessions(claude_projects_dir(), dir, true, others);
    refresh_inflation();
    save_all();
    if (failed) {
        *error = "Eliminazione incompleta: " + reason;
        return false;
    }
    return true;
}

ai::Status demiurge_status(const std::string& world_dir) {
    if (app->demiurge && app->demiurge->world_dir() == world_dir) return app->demiurge->status();
    ai::Status s = ai::load_status(world_dir);
    s.running = ai::busy_elsewhere(world_dir);
    return s;
}

// ---------------------------------------------------------------- widget comuni

bool btn(Rectangle r, const std::string& label, bool enabled, Color base, float size) {
    if (!ui::button(r, label, enabled, base, size)) return false;
    PlaySound(app->snd.click);
    return true;
}

bool enter_pressed() {
    if (app->enter_consumed || !ui::input_enabled() || ui::typing()) return false;
    if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER)) {
        app->enter_consumed = true;
        return true;
    }
    return false;
}

std::string fmt_when(double t) {
    if (t <= now_s()) return "";
    std::time_t tt = std::time_t(t);
    std::tm tm = *std::localtime(&tt);
    std::time_t nn = std::time(nullptr);
    std::tm today = *std::localtime(&nn);
    char buf[48];
    if (tm.tm_yday == today.tm_yday && tm.tm_year == today.tm_year) std::strftime(buf, sizeof buf, "alle %H:%M", &tm);
    else std::strftime(buf, sizeof buf, "il %d/%m alle %H:%M", &tm);
    return buf;
}

// Esc torna indietro, ma non mentre si scrive in un campo (lì annulla)
bool back_pressed() { return ui::input_enabled() && !ui::typing() && IsKeyPressed(KEY_ESCAPE); }

int days_until(const std::string& date) {
    int y, m, d;
    if (std::sscanf(normalize_date(date).c_str(), "%d-%d-%d", &y, &m, &d) != 3) return -1;
    std::tm tm{};
    tm.tm_year = y - 1900;
    tm.tm_mon = m - 1;
    tm.tm_mday = d;
    tm.tm_hour = 12;
    tm.tm_isdst = -1;
    double diff = std::difftime(std::mktime(&tm), std::time(nullptr));
    return int(std::ceil(diff / 86400.0));
}

const Page& page_at(int idx) {
    static const Page empty{};
    if (app->world.pages.empty()) return empty;
    idx = std::clamp(idx, 0, int(app->world.pages.size()) - 1);
    return app->world.pages[size_t(idx)];
}

void draw_title(const std::string& title, const std::string& subtitle) {
    ui::text(title, 40, 28, 54, col::gold, true);
    if (!subtitle.empty()) ui::rich_line(subtitle, 44, 90, 20, col::dim);
}

std::string world_name(const std::string& dir) {
    for (const auto& w : app->worlds)
        if (w.dir == dir) return w.name;
    return fs::path(dir).filename().string();
}

// ---------------------------------------------------------------- la finestra e il ciclo di un frame

// Ciò che non dipende dal file di salvataggio: le cartelle, i dati del gioco, e le impostazioni dell'ultimo file aperto
// per la finestra (schermo intero, volume) finché non se ne sceglie uno
static void load_globals() {
    app->root = find_root();
    app->data_dir = st::user_data_dir();
    // I dati delle versioni di prima (nella cartella del progetto, o direttamente in quella dell'app) vanno nel file 1
    std::string error, done = st::migrate_data_layout(STUDIFY_ROOT, app->data_dir, &error);
    if (!done.empty()) std::fprintf(stderr, "Studify: %s\n", done.c_str());
    else if (!error.empty()) std::fprintf(stderr, "Studify: non ho portato i dati vecchi nel file 1 (%s)\n", error.c_str());
    std::error_code ec;
    fs::create_directories(app->data_dir, ec);
    st::install::hold_open(); // il Setup sa così che Studify è aperto
    app->settings = load_settings(st::slot_dir(app->data_dir, st::last_slot(app->data_dir)) + "/save/settings.json");
    load_item_defs(app->root + "/data/items.json");
    load_event_defs(app->root + "/data/events.json");
    try {
        app->shop = load_meta_shop(app->root + "/data/meta_shop.json");
    } catch (const std::exception& e) {
        app->shop_error = e.what();
    }
}

static void resume_demiurge();

// Un file di salvataggio: le sue settings, il profilo, il log, i world; e la run lasciata aperta, se c'è
void open_slot(int slot, double now) {
    app->slot = slot;
    app->slot_dir = st::slot_dir(app->data_dir, slot);
    app->save_dir = app->slot_dir + "/save";
    std::error_code ec;
    for (const char* sub : {"save", "worlds", "quick"}) fs::create_directories(fs::path(app->slot_dir) / sub, ec);
    st::set_last_slot(app->data_dir, slot);
    app->profile_path = app->save_dir + "/profile.json";
    app->run_path = app->save_dir + "/run.json";
    app->log_path = app->save_dir + "/log.jsonl";
    app->settings_path = app->save_dir + "/settings.json";
    bool fullscreen = app->settings.fullscreen;
    app->settings = load_settings(app->settings_path);
    // Le impostazioni del file: un file nuovo tiene lo schermo com'è adesso
    if (!fs::exists(app->settings_path)) app->settings.fullscreen = fullscreen, save_settings_now();
    SetMasterVolume(app->settings.volume);
    if (app->settings.fullscreen != fullscreen) set_fullscreen(app->settings.fullscreen);
    ui::pdf_set_spread(app->settings.pdf_spread, [](bool on) {
        app->settings.pdf_spread = on;
        save_settings_now();
    });
    app->claude_field.text = app->settings.claude_command;
    app->profile = load_profile(app->profile_path);
    app->game.profile = &app->profile;
    app->game.debug = app->settings.debug;
    app->game.meals = app->settings.meals;
    // Ogni riga di una run dice di che run è: così la si ritrova tutta (Gestisci run) e si toglie tutta (run scartata)
    app->game.log = [](const std::string& type, const nlohmann::json& data) {
        if (app->sandbox) return;
        nlohmann::json row = data.is_object() ? data : nlohmann::json::object();
        if (!app->game.run.session) row["run"] = app->game.run.seed; // una sessione di studio non è una run
        if (app->game.run.debug) row["debug_run"] = app->game.run.seed; // da togliere se non la si salva
        append_log(app->log_path, now_s(), type, row);
    };
    app->game.card = [](const RoomCard& c) { save_room_card(c); };
    ai::purge_orphan_chats(app->save_dir);
    migrate_all_worlds();
    app->screen = Screen::Start;

    // Una run lasciata aperta continua: si torna al menu con "Riprendi run"
    auto saved = load_run(app->run_path);
    if (saved && open_world(saved->world_dir)) {
        app->game.run = *saved;
        app->has_run = true;
        try {
            std::ifstream in(fs::path(app->run_path).parent_path() / "room_ui.json");
            if (in) app->room_ui = nlohmann::json::parse(in);
            if (!app->room_ui.is_object()) app->room_ui = nlohmann::json::object(); // value() vuole un oggetto
        } catch (const nlohmann::json::exception&) {
        }
        // Il file era chiuso (o l'app è caduta): quel tempo è un'assenza, prima di far scorrere qualsiasi timer
        if (saved->alive_at > 0) {
            std::vector<Event> events;
            if (absence(app->game, saved->alive_at, now, &events)) app->absence_notice = true, app->screen = Screen::Run;
        }
    }
    refresh_worlds(true);
    refresh_inflation();
    if (app->has_run) handle_events(update(app->game, now)); // ciò che è successo mentre il file era chiuso (cuori persi, run scadute)
    resume_demiurge();
}

static std::unique_ptr<App> g_app;

// Si torna al menu principale: il file si salva, i lavori in sottofondo si fermano (il Demiurgo riprenderà alla
// prossima apertura) e lo stato riparte da zero, tranne ciò che non dipende dal file
static void close_slot_now() {
    app->close_slot = false;
    if (!app->slot) return;
    picker_watch(true);
    archive_watch(true);
    save_all();
    st::proc::cancel_running(); // Claude, pdflatex: si fermano subito, non si aspettano
    if (app->demiurge) app->demiurge->stop();
    if (app->forge) app->forge->stop();
    if (app->master_cancel) app->master_cancel->store(true);
    chat_shutdown();
    ui::pdf_shutdown(); // le viste dei PDF stanno nello stato che si butta
    ui::pdf_init();
    auto fresh = std::make_unique<App>();
    fresh->root = app->root;
    fresh->data_dir = app->data_dir;
    fresh->settings = app->settings; // la finestra resta com'è finché non si apre un altro file
    fresh->shop = app->shop;
    fresh->shop_error = app->shop_error;
    fresh->claude_version = app->claude_version;
    fresh->pdf_problem = app->pdf_problem;
    fresh->snd = app->snd;
    fresh->screen = Screen::Title;
    g_app = std::move(fresh); // il vecchio stato aspetta qui i lavori rimasti, già fermati
    app = g_app.get();
}

static void open_window() {
    // L'alta risoluzione solo su macOS: su Windows e Linux raylib sbaglia ritagli e coordinate con lo schermo scalato;
    // lì ridimensiona il sistema
#ifdef __APPLE__
    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_MSAA_4X_HINT | FLAG_WINDOW_HIGHDPI);
#else
    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_MSAA_4X_HINT);
#endif
    SetTraceLogLevel(LOG_WARNING);
    InitWindow(1180, 760, "Studify");
    if (const char* at = std::getenv("STUDIFY_WINPOS")) { // per affiancare due finestre: "x,y"
        int x = 0, y = 0;
        if (std::sscanf(at, "%d,%d", &x, &y) == 2) SetWindowPosition(x, y);
    }
#ifdef __linux__
    // Su Windows e macOS l'icona è nel programma
    Image icon = LoadImage((app->root + "/studify.png").c_str());
    if (icon.data) SetWindowIcon(icon);
    UnloadImage(icon);
#endif
    SetWindowMinSize(1000, 700);
    SetExitKey(KEY_NULL);
    SetTargetFPS(30);
    InitAudioDevice();
    awake::hold();
    SetMasterVolume(app->settings.volume);
    if (app->settings.fullscreen) set_fullscreen(true);
    ui::init_fonts(app->root);
    // I font delle formule: nell'app, o dove li ha scaricati la compilazione
    std::string microtex = app->root + "/microtex";
    ui::math_init(fs::exists(microtex) ? microtex : STUDIFY_MICROTEX_RES);
    ui::pdf_init();
    ui::pdf_set_spread(app->settings.pdf_spread, [](bool on) {
        app->settings.pdf_spread = on;
        save_settings_now();
    });
    app->snd = audio::load();
}

// Un world rimasto a metà riprende da solo (se non è fallito o già in mano a un altro processo). Lo stesso per le
// modifiche a un world già costruito
static void resume_demiurge() {
    if (std::getenv("STUDIFY_SHOT")) return;
    for (const auto& w : app->worlds) {
        if (w.built && !ai::pending_update(w.dir)) continue;
        ai::Status s = ai::load_status(w.dir);
        if (!s.failed && !ai::busy_elsewhere(w.dir)) {
            start_demiurge(w.dir);
            return;
        }
    }
}

// Al ritorno da fuori dall'app si dice quanto ne resta; un salto nel tempo con l'app aperta (computer in stop, finestra
// congelata) vale come una chiusura; ogni 5 secondi un segno di vita, da cui partirà l'assenza se l'app cade
static void watch_absence(double now) {
    if (app->absence_notice && app->has_run) {
        app->absence_notice = false;
        const Run& r = app->game.run;
        if (!run_active() || r.phase == Phase::Checkpoint) show_toast((r.quick ? "Piano perso: " : "Run persa: ") + r.end_reason, 8);
        else
            show_toast("Ti rimangono " + ui::fmt_time(absence_left(r)) + " fuori dall'app", 10);
    }
    static double alive = now;
    // Schermo spento o bloccato, coperchio chiuso: il sistema può tenere l'app in vita, ma è come se fosse chiusa. Finché
    // dura non passa niente (né i tempi, né il segno di vita); al ritorno è tutto tempo fuori dall'app
#ifdef __APPLE__
    app->away = macos::screen_away();
#endif
    if (app->away) return;
    if (run_active() && now - alive > kAbsenceGrace) {
        std::vector<Event> events;
        if (absence(app->game, alive, now, &events)) {
            app->absence_notice = true;
            handle_events(events);
            save_all();
        }
    }
    alive = now;
    if (run_active() && !app->sandbox && now - app->game.run.alive_at > 5) {
        app->game.run.alive_at = now;
        save_run(app->run_path, app->game.run);
        save_room_ui();
    }
}

// Esercizi scritti dalla forgia mentre si gioca: il world si ricarica (i progressi in memoria restano), così escono già
// nelle prossime stanze. Il dettaglio del world gestisce da sé il suo tasto
static void reload_forged_exercises() {
    if (!app->forge || app->forge->mode() != ai::ForgeMode::Gaps || app->forge->status().running || app->screen == Screen::WorldDetail) return;
    ai::ForgeStatus fs_ = app->forge->status();
    if (!fs_.ready && !fs_.failed) return;
    std::string dir = app->forge->world_dir();
    if (fs_.ready && app->has_world && app->world.dir == dir) {
        try {
            app->world = load_world(dir);
        } catch (const std::exception&) {
        }
        app->world_cache.erase(dir);
        show_toast(fs_.step, 5);
    } else if (fs_.failed && app->has_world && app->world.dir == dir) {
        for (const auto& t : app->forge_topics) app->progress.exercises_asked.erase(t); // si riproverà
        show_toast("Esercizi non scritti: " + fs_.error, 6);
    }
    app->forge_topics.clear();
    app->forge.reset();
}

// Il Demiurgo ha finito: un world modificato si ricarica; uno nuovo entra nella lista. In entrambi i casi cambia
// l'inflazione (un world nuovo con la data d'esame pesa da subito sul tasso)
static void reload_updated_world() {
    if (!app->demiurge_watch || !app->demiurge || app->demiurge->status().running) return;
    app->demiurge_watch = false;
    std::string d = app->demiurge->world_dir();
    app->world_cache.erase(d);
    if (app->demiurge_reload) {
        app->demiurge_reload = false;
        if (app->has_world && app->world.dir == d && !run_active()) {
            save_all();
            app->has_world = false;
            open_world(d);
        }
        if (!app->demiurge->status().failed) show_toast("Il Demiurgo ha applicato le modifiche al world", 5);
    }
    refresh_worlds(true);
    refresh_inflation();
}

// Annuncia ciò che cambia nell'inventario e nei cuori massimi (contenitori, mendicanti, diavolo...), da qualunque parte arrivi
static void announce_inventory_changes() {
    if (!app->has_run) return;
    const Run& r = app->game.run;
    std::string run_key = std::to_string(r.seed) + "_" + std::to_string(r.lap);
    std::vector<std::string> items = r.all_items();
    if (app->known_run != run_key) {
        app->known_run = run_key;
        app->known_items = items;
        app->known_max_hearts = r.max_hearts;
    }
    for (const auto& id : items)
        if (std::find(app->known_items.begin(), app->known_items.end(), id) == app->known_items.end())
            if (const ItemDef* d = item_def(id)) show_toast("Nuovo oggetto: " + d->name + " - " + d->desc, 5);
    if (r.max_hearts != app->known_max_hearts && app->known_max_hearts >= 0)
        show_toast(r.max_hearts > app->known_max_hearts ? "Un cuore in più!" : "Un cuore in meno per sempre", 5);
    app->known_items = items;
    app->known_max_hearts = r.max_hearts;
}

// Un frame: la schermata, sopra di lei il pannello dell'argomento, il bordo rosso, il grafico, il riepilogo, i coriandoli, l'avviso
static void draw_frame(double now, float dt) {
    BeginDrawing();
    ClearBackground(col::bg);
    if (alarm_covers()) { // sotto i serpenti non c'è altro: né schermate, né chat, né tasti
        draw_alarm_cover(now, dt);
        draw_alarm_banner(now);
        draw_toast(now); // l'avviso del tempo extra app si vede anche qui
        ui::end_frame();
        EndDrawing();
        return;
    }
    bool topic_modal = app->screen == Screen::WorldDetail && !app->topic_panel.empty();
    bool challenge_modal = app->screen == Screen::WorldDetail && !app->challenge_for.empty();
    bool chat_blocks = chat_blocks_app() || app->debug_ask; // la domanda della modalità debug blocca tutto il resto
    bool slot_modal = active_choice_open(); // quale attivo sostituire: sopra la run, finché non si sceglie
    if (app->screen != Screen::Run) app->bomb_drag = false;
    ui::set_input_enabled(app->overlay == Overlay::None && app->figure_ex.empty() && !topic_modal && !challenge_modal && !chat_blocks &&
                          !slot_modal && !app->bomb_drag);
    // L'overlay consuma Invio prima delle schermate sotto
    if (app->overlay != Overlay::None && (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER))) app->enter_consumed = true;
    if (math_demo_active()) draw_math_demo();
    else if (icons_demo_active()) draw_icons_demo();
    else
        switch (app->screen) {
        case Screen::Title: draw_title_screen(now); break;
        case Screen::Slots: draw_slots(now); break;
        case Screen::Start: draw_start(now); break;
        case Screen::Worlds: draw_worlds(now); break;
        case Screen::WorldDetail: draw_world_detail(now); break;
        case Screen::WorldEdit: draw_world_edit(now); break;
        case Screen::NewWorld: draw_new_world(now); break;
        case Screen::QuickPlay: draw_quick_play(now); break;
        case Screen::Settings: draw_settings(now); break;
        case Screen::Shop: draw_shop(now); break;
        case Screen::Run: draw_run(now); break;
        case Screen::Library: draw_library(now); break;
        case Screen::Debug: draw_debug(now); break;
        case Screen::DebugRooms: draw_debug_rooms(now); break;
        case Screen::DebugRates: draw_debug_rates(now); break;
        case Screen::DebugRuns: draw_debug_runs(now); break;
        case Screen::DebugProgress: draw_debug_progress(now); break;
        case Screen::Stats: draw_stats(now); break;
        case Screen::Master: draw_master(now); break;
        case Screen::History: draw_history(now); break;
        case Screen::Summary: draw_summary(now); break;
        case Screen::Monitor: draw_monitor(now); break;
        case Screen::Preview: draw_preview(now); break;
        }
    if (topic_modal) {
        ui::set_input_enabled(!chat_blocks);
        draw_topic_panel(now);
    }
    if (challenge_modal) draw_challenge_choice(now);
    if (slot_modal) {
        ui::set_input_enabled(!chat_blocks);
        draw_active_choice(now);
    }
    draw_hurt_flash(now);
    ui::set_input_enabled(!chat_blocks);
    draw_figure_window();
    app->enter_consumed = false;
    draw_overlay(now);
    draw_loot_bursts(dt);
    update_particles(dt);
    ui::set_input_enabled(true);
    draw_debug_save_prompt();
    if (app->slot) { // la chat è del file di salvataggio: nel menu principale non c'è
        chat_grab_if_pending(); // lo screenshot per la chat: il frame com'è adesso, senza la finestra della chat
        draw_chat(now);
    }
    draw_alarm_banner(now);
    draw_toast(now);
    alarm_grab();
    ui::end_frame();
    EndDrawing();
}

static void shutdown() {
    st::proc::request_quit(); // Claude, pdflatex, finestre di sistema: si fermano subito, l'app non li aspetta
    picker_watch(true);       // le finestre per scegliere i file, se aperte, si chiudono con l'app
    archive_watch(true);
    save_all();
    if (app->demiurge) app->demiurge->stop(); // riprenderà al prossimo avvio
    if (app->forge) app->forge->stop();
    if (app->master_cancel) app->master_cancel->store(true);
    chat_shutdown();
    alarm_shutdown();
    ui::pdf_shutdown();
    audio::unload(app->snd);
    ui::math_shutdown();
    ui::unload_fonts();
    CloseAudioDevice();
    awake::release();
    CloseWindow();
}

} // namespace sapp

using namespace sapp;

int main(int argc, char** argv) {
    const std::vector<std::string> args(argv + 1, argv + argc);
    if (!args.empty() && args[0] == "--versione") {
        std::printf("Studify %s\n", STUDIFY_NUMBER);
        return 0;
    }
    extend_path();
    if (setup_asked(args)) return setup_main(args, find_root());
    g_app = std::make_unique<App>();
    app = g_app.get();
    double now = now_s();
    load_globals();
    auto claude_check = std::async(std::launch::async, [cmd = app->settings.claude_command] { return ai::claude_version(cmd); });
    auto pdf_check = std::async(std::launch::async, [] { return ai::pdf_render_problem(); });
    open_window();

    // STUDIFY_SHOT=file.png: salva uno screenshot dopo 2 secondi (o STUDIFY_SHOT_AT) ed esce, per controllare le schermate.
    // Per le prove (e le demo) il file si apre da solo: STUDIFY_SLOT, o l'ultimo usato; STUDIFY_DEMO=title e =slots no
    const char* shot = std::getenv("STUDIFY_SHOT");
    double shot_at = now + (std::getenv("STUDIFY_SHOT_AT") ? std::atof(std::getenv("STUDIFY_SHOT_AT")) : 2.0);
    const char* demo = std::getenv("STUDIFY_DEMO");
    const char* slot_env = std::getenv("STUDIFY_SLOT");
    std::string demo_s = demo ? demo : "";
    if (slot_env || (demo && demo_s != "title" && demo_s != "slots"))
        open_slot(std::clamp(slot_env ? std::atoi(slot_env) : st::last_slot(app->data_dir), 1, st::kSaveSlots), now);
    if (demo_s == "slots") go(Screen::Slots);
    else if (demo && demo_s != "title") apply_demo(demo, now);

    std::string last_title;
    while (!WindowShouldClose()) {
        now = now_s();
        float dt = GetFrameTime();
        app->enter_consumed = false;
        ui::begin_frame();
        pump_originals(); // le trascrizioni 1:1 delle soluzioni in coda vanno avanti anche fuori dalle stanze
        picker_watch(false);
        archive_watch(false);
        fullscreen_sync();
        if (claude_check.valid() && claude_check.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
            app->claude_version = claude_check.get();
        if (pdf_check.valid() && pdf_check.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
            app->pdf_problem = pdf_check.get();
        watch_absence(now);
        if (run_active() && !app->away && app->overlay != Overlay::Distraction) handle_events(update(app->game, now)); // alla domanda il tempo è fermo
        reload_forged_exercises();
        // Il ritmo cambia con il passare del tempo: dove si vedono i prezzi, il tasso si ricalcola ogni tanto
        static double inflation_at = 0;
        if ((app->screen == Screen::Shop || app->screen == Screen::Start) && now - inflation_at > 30) {
            refresh_inflation();
            inflation_at = now;
        }
        announce_inventory_changes();
        if (now - app->last_save > 15) save_all();
        reload_updated_world();
        timer_sounds(now);
        alarm_tick(now);
        std::string title = window_title(now);
        if (title != last_title) SetWindowTitle(title.c_str()), last_title = title;

        draw_frame(now, dt);
        if (shot && now > shot_at) {
            TakeScreenshot(shot);
            break;
        }
        bool menu = app->screen == Screen::Start || app->screen == Screen::Title || app->screen == Screen::Slots;
        if (menu && IsKeyPressed(KEY_Q) && (IsKeyDown(KEY_LEFT_SUPER) || IsKeyDown(KEY_LEFT_CONTROL))) break;
        if (app->quit) break;
        if (app->close_slot) close_slot_now();
    }
    shutdown();
    return 0;
}
