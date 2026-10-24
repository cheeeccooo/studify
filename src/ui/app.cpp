// Studify: finestra, stato dell'app e collegamento tra regole (core), Demiurgo e salvataggi.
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

#include "ai/agent.hpp"
#include "ai/process.hpp"
#include "save/save.hpp"
#include "ui/app_state.hpp"
#include "ui/awake.hpp"
#include "ui/math.hpp"
#include "world/history.hpp"

namespace fs = std::filesystem;

namespace sapp {

App* app = nullptr;

double now_s() {
    return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
}

// Cartella del gioco (data/, worlds/, assets/): variabile STUDIFY_ROOT, poi la cartella dei sorgenti
// usata in compilazione, poi le cartelle sopra l'eseguibile (se il progetto è stato spostato).
static std::string find_root() {
    auto ok = [](const fs::path& p) { return fs::exists(p / "data" / "meta_shop.json"); };
    if (const char* env = std::getenv("STUDIFY_ROOT"); env && ok(env)) return env;
    if (ok(STUDIFY_ROOT)) return STUDIFY_ROOT;
    for (fs::path p = GetApplicationDirectory(); !p.empty(); p = p.parent_path()) {
        if (ok(p)) return p.string();
        if (p == p.parent_path()) break;
    }
    return STUDIFY_ROOT;
}

// ---------------------------------------------------------------- stato e salvataggi

std::string room_key(const Run& r) { return std::to_string(r.seed) + "_" + std::to_string(r.rooms_generated); }

// Una stanza di esercizi (o un esame) si chiude: la sua scheda nello storico del world, con esercizi, esiti, risposte
// date e tempi. extra: quello che sa solo chi chiama (voto e commenti della prova finale).
void record_room_history(double now, const std::vector<bool>& ok, const nlohmann::json& extra) {
    if (app->sandbox || !app->has_run) return;
    const Run& r = app->game.run;
    const Room& room = r.room;
    if (room.kind == RoomKind::Theory || room.exercises.empty()) return;
    bool exam = room.boss || r.final_boss;
    const QuizState& q = app->quiz;
    bool quiz = q.key == room_key(r);
    nlohmann::json exs = nlohmann::json::array();
    for (size_t i = 0; i < room.exercises.size(); ++i) {
        const std::string& id = room.exercises[i];
        nlohmann::json x = {{"id", id}, {"ok", i < ok.size() && ok[i]}};
        if (r.final_boss) {
            x["label"] = id; // nella prova finale gli "esercizi" sono le etichette dei quesiti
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
                          {"final", r.final_boss},
                          {"enigmista", r.final_enigmista},
                          {"seconds", room.clock.elapsed(now)},
                          {"hidden_seconds", room.hidden_seconds},
                          {"est_minutes", room.est_minutes},
                          {"exercises", exs}};
    for (const auto& [k, v] : extra.items()) rec[k] = v;
    std::string stamp = save_history(app->world.dir, exam ? kHistoryExams : kHistoryRooms, rec);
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
    nlohmann::json j = app->room_ui.value("key", std::string()) == room_key(r) ? app->room_ui : nlohmann::json::object();
    j["key"] = room_key(r);
    if (!app->room_view_key.empty() && app->room_view_key.rfind(std::to_string(r.seed) + ":" + std::to_string(r.room.from_page) + ":", 0) == 0)
        j["page"] = app->room_view.current, j["segment"] = app->room_segment;
    const QuizState& q = app->quiz;
    if (q.key == room_key(r)) {
        nlohmann::json open = nlohmann::json::object();
        for (const auto& [id, fields] : q.open) {
            std::vector<std::string> texts;
            for (const auto& f : fields) texts.push_back(f.text);
            open[id] = texts;
        }
        j["quiz"] = {{"current", q.current}, {"vf", q.vf}, {"open", open}, {"self", q.self}, {"know", q.know}};
    }
    if (!app->ex_key.empty() && app->ex_key.rfind(room_key(r), 0) == 0) j["marks"] = app->marks;
    app->room_ui = j;
    std::ofstream(fs::path(app->run_path).parent_path() / "room_ui.json") << j.dump();
}

void save_all() {
    if (app->sandbox) return; // durante i test delle stanze non si tocca niente su disco
    save_profile(app->profile_path, app->profile);
    if (app->has_world) {
        const auto& pages = app->world.pages;
        int i = app->progress.next_page;
        app->progress.next_key = i >= 0 && i < int(pages.size()) ? pages[size_t(i)].source + "#" + std::to_string(pages[size_t(i)].page) : "";
        save_progress(app->world.dir, app->progress);
    }
    if (app->has_run) {
        app->game.run.alive_at = now_s();
        save_run(app->run_path, app->game.run);
        save_room_ui();
    }
    app->last_save = now_s();
}

void save_settings_now() { save_settings(app->settings_path, app->settings); }

bool open_world(const std::string& dir) {
    if (app->has_world && app->world.dir == dir) return true;
    try {
        app->world = load_world(dir);
        app->progress = load_progress(dir);
        // Il Demiurgo ha aggiunto teoria: la prossima pagina si ritrova per file e pagina, non per posizione
        WorldProgress& p = app->progress;
        const auto& pages = app->world.pages;
        auto key = [&](int i) { return pages[size_t(i)].source + "#" + std::to_string(pages[size_t(i)].page); };
        if (!p.next_key.empty() && (p.next_page >= int(pages.size()) || key(p.next_page) != p.next_key))
            for (int i = 0; i < int(pages.size()); ++i)
                if (key(i) == p.next_key) p.next_page = i;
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

void refresh_worlds(bool force) {
    double now = now_s();
    if (!force && now - app->worlds_refreshed < 2) return;
    app->worlds_refreshed = now;
    app->worlds.clear();
    std::vector<std::pair<fs::path, bool>> dirs;
    for (bool quick : {false, true}) {
        fs::path root = fs::path(app->root) / (quick ? "quick" : "worlds");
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
            w.pages_done = std::min(w.pages_total, prog.next_page);
            try {
                Platinum pl = platinum(load_world(dir), prog);
                w.platinum = pl.total();
                w.plat_progress = pl.platinum_progress();
                w.plat = pl.platinum;
                w.dead_god = pl.dead_god;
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
    double now = now_s();
    double actual = study_pace(app->log_path, now);
    std::vector<Pressure> worlds;
    for (const auto& w : app->worlds) {
        if (!w.built || w.quick) continue;
        try {
            // Il world aperto ha i progressi in memoria, più freschi di quelli su disco
            bool open = app->has_world && app->world.dir == w.dir;
            worlds.push_back(world_pressure(open ? app->world : load_world(w.dir), open ? app->progress : load_progress(w.dir), actual, now));
        } catch (const std::exception&) {
        }
    }
    app->inflation = combine_pressures(worlds, actual, app->settings.awake_hours);
    if (app->settings.auto_rate) app->profile.exchange_rate = app->inflation.rate;
    app->game.coin_multiplier = coin_multiplier_for(app->inflation.pressure);
}

void go(Screen s) {
    if (app->sandbox && s != Screen::Run && s != Screen::DebugRooms) sandbox_end();
    app->screen = s;
    app->scroll = 0;
    app->detail_scroll[0] = app->detail_scroll[1] = 0;
    app->confirm_until = 0;
    if (s == Screen::Worlds) refresh_worlds(true);
    if (s == Screen::Shop || s == Screen::Start) refresh_inflation();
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
    show_toast("Da ripassare: " + names + ". Torna presto in una stanza di teoria, più corta.", 7);
}

void show_toast(const std::string& s, double seconds) {
    app->toast = s;
    app->toast_until = now_s() + seconds;
}

bool run_active() {
    return app->has_run && app->game.run.phase != Phase::Completed && app->game.run.phase != Phase::Lost;
}

bool is_quick_dir(const std::string& dir) { return fs::path(dir).parent_path().filename() == "quick"; }

void start_new_run(int lap, bool quick, const Run* carry, int floors) {
    uint64_t seed = app->rng() % 1000000000ull; // corto, da poter leggere e annotare
    start_run(app->game, seed, lap, now_s(), quick, carry, floors);
    app->floors_for.clear();
    app->has_run = true;
    go(Screen::Run);
    save_all();
}

void close_run() {
    if (app->sandbox) {
        sandbox_end();
        go(Screen::DebugRooms);
        return;
    }
    delete_run(app->run_path);
    app->has_run = false;
    app->detail_dir = app->world.dir;
    go(Screen::WorldDetail);
    save_all();
}

std::string parked_run_path(const std::string& world_dir) { return (fs::path(world_dir) / "run.json").string(); }

void park_run() {
    save_all();
    save_run(parked_run_path(app->game.run.world_dir), app->game.run);
    delete_run(app->run_path);
    app->has_run = false;
    refresh_worlds(true);
    go(Screen::QuickPlay);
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
        case EventType::BreakAlarm:
            break; // l'allarme suona in loop finché il break è sforato
        case EventType::ExamOver: { // simulazione d'esame (Demiurgo o Enigmista): tempo scaduto, sveglia e consegna
            if (app->game.run.phase != Phase::Room) break;
            bool final = app->game.run.final_boss;
            PlaySound(app->snd.timeup); // la sveglia del break qui verrebbe spenta subito: questo è il suono dei timer
            show_toast(final ? "Tempo scaduto: penne giù, si consegna" : "Tempo scaduto: le risposte sono consegnate", 8);
            clear_room(app->game, now_s());
            QuizState& q = app->quiz; // come alla conferma: "non la so" o niente è sbagliata (non si cambia)
            for (auto& [id, ks] : q.know)
                for (size_t i = 0; i < ks.size(); ++i)
                    if (ks[i] != 1 && i < q.self[id].size()) q.self[id][i] = 0;
            q.current = 0;
            q.scroll = 0;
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
    fresh.speed = old.speed;
    fresh.speed_minutes = old.speed_minutes;
    fresh.theory_samples = old.theory_samples;
    fresh.ex_speed = old.ex_speed;
    fresh.correction_speed = old.correction_speed;
    fresh.rooms_cleared = old.rooms_cleared;
    fresh.ex_rooms = old.ex_rooms;
    save_progress(dir, fresh);
    if (app->has_world && app->world.dir == dir) app->progress = fresh;
    app->world_cache.erase(dir);
    refresh_worlds(true);
    append_log(app->log_path, now_s(), "world_reset", {{"dir", dir}, {"pages", old.next_page}, {"exercises", old.exercises.size()}});
    save_all();
    return true;
}

bool reset_everything(std::string* error) {
    if (app->sandbox) {
        *error = "Chiudi prima il test della stanza";
        return false;
    }
    // Copia di sicurezza di tutto ciò che si azzera: save/backup/<data>/
    std::time_t tt = std::time(nullptr);
    char stamp[32];
    std::strftime(stamp, sizeof stamp, "%Y-%m-%d_%H%M%S", std::localtime(&tt));
    fs::path backup = fs::path(app->save_dir) / "backup" / stamp;
    std::error_code ec;
    fs::create_directories(backup, ec);
    auto keep = [&](const fs::path& from, const fs::path& to) {
        if (!fs::exists(from)) return true;
        fs::create_directories(to.parent_path(), ec);
        fs::copy_file(from, to, fs::copy_options::overwrite_existing, ec);
        return !ec;
    };
    bool ok = !ec;
    for (const char* f : {"profile.json", "run.json", "log.jsonl"})
        ok = ok && keep(fs::path(app->save_dir) / f, backup / f);
    std::vector<fs::path> dirs;
    for (const char* sub : {"worlds", "quick"}) {
        fs::path root = fs::path(app->root) / sub;
        if (!fs::exists(root)) continue;
        for (const auto& e : fs::directory_iterator(root))
            if (e.is_directory() && fs::exists(e.path() / "progress.json")) dirs.push_back(e.path());
    }
    for (const auto& d : dirs) {
        fs::path to = backup / d.parent_path().filename() / d.filename();
        ok = ok && keep(d / "progress.json", to / "progress.json") && keep(d / "run.json", to / "run.json");
    }
    if (!ok) {
        *error = "Copia di sicurezza non riuscita, non ho toccato niente: " + ec.message();
        return false;
    }

    // Run in corso (anche a metà stanza), partite rapide salvate e svago aperto: via
    ui::pdf_close(app->room_view);
    app->room_view_key.clear();
    delete_run(app->run_path);
    app->has_run = false;
    for (const auto& d : dirs) {
        fs::remove(d / "run.json", ec);
        save_progress(d.string(), WorldProgress{}); // anche la velocità: si ricalibra
    }
    if (app->has_world) app->progress = WorldProgress{};
    Profile fresh;
    fresh.selected_world = app->profile.selected_world;
    fresh.exchange_rate = app->profile.exchange_rate; // se è manuale è un'impostazione; se no lo ricalcola l'inflazione
    app->profile = fresh;
    fs::remove(app->log_path, ec); // il log alimenta l'inflazione: si riparte senza storico
    app->world_cache.clear();
    refresh_worlds(true);
    refresh_inflation();
    append_log(app->log_path, now_s(), "full_reset", {{"backup", backup.string()}, {"worlds", dirs.size()}});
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
    app->world_cache.erase(dir);
    refresh_worlds(true);
    save_all();
    if (ec) {
        *error = "Eliminazione incompleta: " + ec.message();
        return false;
    }
    append_log(app->log_path, now_s(), "world_deleted", {{"dir", dir}});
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
    if (std::sscanf(date.c_str(), "%d-%d-%d", &y, &m, &d) != 3) return -1;
    std::tm tm{};
    tm.tm_year = y - 1900;
    tm.tm_mon = m - 1;
    tm.tm_mday = d;
    tm.tm_hour = 12;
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

} // namespace sapp

using namespace sapp;

int main() {
    App state;
    app = &state;
    app->root = find_root();
    // STUDIFY_SAVE_DIR permette di provare l'app senza toccare i salvataggi veri.
    app->save_dir = std::getenv("STUDIFY_SAVE_DIR") ? std::getenv("STUDIFY_SAVE_DIR") : app->root + "/save";
    app->profile_path = app->save_dir + "/profile.json";
    app->run_path = app->save_dir + "/run.json";
    app->log_path = app->save_dir + "/log.jsonl";
    app->settings_path = app->save_dir + "/settings.json";
    double now = now_s();

    app->settings = load_settings(app->settings_path);
    app->claude_field.text = app->settings.claude_command;
    app->profile = load_profile(app->profile_path);
    load_item_defs(app->root + "/data/items.json");
    load_event_defs(app->root + "/data/events.json");
    try {
        app->shop = load_meta_shop(app->root + "/data/meta_shop.json");
    } catch (const std::exception& e) {
        app->shop_error = e.what();
    }
    app->game.profile = &app->profile;
    app->game.debug = app->settings.debug;
    app->game.log = [](const std::string& type, const nlohmann::json& data) {
        if (!app->sandbox) append_log(app->log_path, now_s(), type, data);
    };
    auto claude_check = std::async(std::launch::async, [cmd = app->settings.claude_command] { return ai::claude_version(cmd); });
    auto pdf_check = std::async(std::launch::async, [] { return ai::pdf_render_problem(); });

    // Una run lasciata aperta continua: si torna al menu con "Riprendi run".
    if (auto saved = load_run(app->run_path)) {
        if (open_world(saved->world_dir)) {
            app->game.run = *saved;
            app->has_run = true;
            try {
                std::ifstream in(fs::path(app->run_path).parent_path() / "room_ui.json");
                if (in) app->room_ui = nlohmann::json::parse(in);
                if (!app->room_ui.is_object()) app->room_ui = nlohmann::json::object(); // value() vuole un oggetto
            } catch (const nlohmann::json::exception&) {
            }
            // L'app era chiusa (o è caduta): quel tempo è un'uscita di emergenza, prima di far scorrere qualsiasi timer
            if (saved->alive_at > 0) {
                std::vector<Event> events;
                if (absence(app->game, saved->alive_at, now_s(), &events)) app->absence_notice = true, app->screen = Screen::Run;
            }
        }
    }
    refresh_worlds(true);
    refresh_inflation();

    // L'alta risoluzione solo su macOS: su Windows e Linux raylib sbaglia ritagli e coordinate
    // con lo schermo scalato; lì ridimensiona il sistema.
#ifdef __APPLE__
    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_MSAA_4X_HINT | FLAG_WINDOW_HIGHDPI);
#else
    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_MSAA_4X_HINT);
#endif
    SetTraceLogLevel(LOG_WARNING);
    InitWindow(1180, 760, "Studify");
    SetWindowMinSize(1000, 700);
    SetExitKey(KEY_NULL);
    SetTargetFPS(30);
    InitAudioDevice();
    awake::hold();
    SetMasterVolume(app->settings.volume);
    if (app->settings.fullscreen) set_fullscreen(true);
    ui::init_fonts(app->root);
    ui::math_init(STUDIFY_MICROTEX_RES);
    ui::pdf_init();
    ui::pdf_set_spread(app->settings.pdf_spread, [](bool on) {
        app->settings.pdf_spread = on;
        save_settings_now();
    });
    app->snd = audio::load();

    // Ciò che è successo mentre l'app era chiusa (cuori persi, run scadute) si applica subito.
    if (app->has_run) handle_events(update(app->game, now));

    // Un world rimasto a metà riprende da solo (se non è fallito o già in mano a un altro processo).
    // Lo stesso per le modifiche a un world già costruito.
    for (const auto& w : app->worlds) {
        if (std::getenv("STUDIFY_SHOT") || (w.built && !ai::pending_update(w.dir))) continue;
        ai::Status s = ai::load_status(w.dir);
        if (!s.failed && !ai::busy_elsewhere(w.dir)) {
            start_demiurge(w.dir);
            break;
        }
    }

    // STUDIFY_SHOT=file.png: salva uno screenshot dopo 2 secondi (o STUDIFY_SHOT_AT) ed esce (per controllare le schermate).
    const char* shot = std::getenv("STUDIFY_SHOT");
    double shot_at = now + (std::getenv("STUDIFY_SHOT_AT") ? std::atof(std::getenv("STUDIFY_SHOT_AT")) : 2.0);
    if (const char* demo = std::getenv("STUDIFY_DEMO")) {
        std::string d = demo;
        app->overlay_t0 = now - 3;
        if (d == "math") {
            app->math_demo = true;
        } else if (d == "mathcheck") { // ogni blocco LaTeX dei world: quante formule MicroTeX non interpreta
            namespace fs = std::filesystem;
            int blocks = 0, formulas_bad = 0;
            for (const auto& w : fs::directory_iterator(app->root + "/worlds"))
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
        } else if (d == "clear") {
            app->overlay = Overlay::Clear;
            app->last_clear = RoomResult{};
            app->last_clear.actual_seconds = 1234;
            app->last_clear.hidden_seconds = 1380;
            app->last_clear.beaten = true;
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
        } else if (d.rfind("map", 0) == 0 && d.find(':') != std::string::npos) {
            // map:<world>, shop:<world>, treasure:<world>, break:<world> (anche "mapshop" ecc.): run di prova
            std::string kind = d.substr(0, d.find(':'));
            open_world(app->root + "/worlds/" + d.substr(d.find(':') + 1));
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
                          : kind == "mapbreak" ? NodeType::Break : kind == "mapevent" ? NodeType::Event
                          : kind == "mapgamble" ? NodeType::Gamble : kind == "mapdevil" ? NodeType::Devil : NodeType::Enemy;
            if (kind == "mapangel") r.angel = true;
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
                    break;
                }
            }
            app->screen = Screen::Run;
            // STUDIFY_CASINO=slot|chicken|aviator: in sala giochi, apre il minigioco e lo avvia
            if (const char* casino = std::getenv("STUDIFY_CASINO")) casino_demo(casino, now);
        } else if (d.rfind("final:", 0) == 0) {
            open_world(app->root + "/worlds/" + d.substr(6));
            if (auto fb = ai::load_final_boss(app->world.dir)) {
                start_final_boss(app->game, 42, now - 1500, *fb);
                app->has_run = true;
                app->screen = Screen::Run;
            }
        } else if (d.rfind("debug:", 0) == 0) {
            // debug:<world>: il menu dei test; con STUDIFY_DEBUG_TEST=<test> lo avvia (teoria, tempo, vite, shop, ...)
            open_world(app->root + "/worlds/" + d.substr(6));
            app->screen = Screen::DebugRooms;
            if (const char* t = std::getenv("STUDIFY_DEBUG_TEST")) debug_test(t, now);
        } else if (d == "run" && app->has_run) {
            app->screen = Screen::Run;
            // STUDIFY_THEORY=<argomento>[:full]: la teoria aperta accanto agli esercizi
            if (const char* t = std::getenv("STUDIFY_THEORY")) {
                std::string v = t;
                app->theory_full = v.find(":full") != std::string::npos;
                app->theory_topic = v.substr(0, v.find(':'));
                app->theory_topics = {app->theory_topic};
            }
        } else if (d == "resetall") {
            // resetall: azzera tutto (provare solo su una copia) e mostra i settings
            std::string error;
            if (!reset_everything(&error)) std::fprintf(stderr, "%s\n", error.c_str());
            app->screen = Screen::Settings;
        } else if (d.rfind("reset:", 0) == 0) {
            // reset:<world>: azzera i progressi (provare solo su una copia) e mostra il dettaglio
            std::string dir = app->root + "/worlds/" + d.substr(6), error;
            if (!reset_world_progress(dir, &error)) std::fprintf(stderr, "%s\n", error.c_str());
            app->detail_dir = dir;
            app->screen = Screen::WorldDetail;
        } else if (d.rfind("edit:", 0) == 0) {
            // edit:<world>: le impostazioni del world
            app->edit = WorldEditForm{};
            app->detail_dir = app->root + "/worlds/" + d.substr(5);
            app->screen = Screen::WorldEdit;
        } else if (d.rfind("history:", 0) == 0) { // history:<world>[:scheda]: lo storico
            std::string rest = d.substr(8);
            open_world(app->root + "/worlds/" + rest.substr(0, rest.find(':')));
            if (rest.find(':') != std::string::npos) app->history.tab = std::atoi(rest.c_str() + rest.find(':') + 1);
            if (app->history.tab == 3) app->history.tab = 1, app->history.by_exercise = true; // :3 = la libreria
            if (const char* r = std::getenv("STUDIFY_REVEAL")) app->history.reveal = r; // come un clic su un esercizio in una stanza
            app->detail_dir = app->world.dir;
            app->screen = Screen::History;
        } else if (d.rfind("detail:", 0) == 0) {
            app->detail_dir = app->root + "/worlds/" + d.substr(7);
            app->screen = Screen::WorldDetail;
            // STUDIFY_TOPIC=<id>: il pannello dell'argomento; STUDIFY_PLACEMENT=<id>[:corretto]: la valutazione delle conoscenze
            // STUDIFY_FLOORS=<1-4>: la scelta dei piani aperta, con quella scelta
            if (const char* f = std::getenv("STUDIFY_FLOORS"))
                app->floors_for = app->detail_dir, app->floors_pick = std::clamp(std::atoi(f), 1, 4);
            if (const char* t = std::getenv("STUDIFY_TOPIC")) open_world(app->detail_dir), app->topic_panel = t;
            if (const char* t = std::getenv("STUDIFY_PLACEMENT")) {
                std::string id = t;
                bool checked = id.find(':') != std::string::npos;
                open_world(app->detail_dir);
                placement_demo(id.substr(0, id.find(':')), checked, now);
            }
        } else {
            if (d.rfind("library:", 0) == 0) {
                open_world(app->root + "/worlds/" + d.substr(8));
                app->detail_dir = app->world.dir;
                app->screen = Screen::Library;
            }
            static const std::map<std::string, Screen> screens = {
                {"worlds", Screen::Worlds}, {"new", Screen::NewWorld}, {"quick", Screen::QuickPlay},
                {"settings", Screen::Settings}, {"shop", Screen::Shop}};
            if (screens.count(d)) app->screen = screens.at(d);
        }
    }

    std::string last_title;
    while (!WindowShouldClose()) {
        now = now_s();
        float dt = GetFrameTime();
        app->enter_consumed = false;
        ui::begin_frame();
        pump_originals(); // le trascrizioni 1:1 delle soluzioni in coda vanno avanti anche fuori dalle stanze
        picker_watch(false); // le finestre per scegliere i file: lo schermo intero e la consegna
        fullscreen_sync();   // il tasto verde (o F11) e l'impostazione restano d'accordo
        if (claude_check.valid() && claude_check.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
            app->claude_version = claude_check.get();
        if (pdf_check.valid() && pdf_check.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
            app->pdf_problem = pdf_check.get();

        // Al ritorno da un'assenza si spiega cosa è successo
        if (app->absence_notice && app->has_run) {
            app->absence_notice = false;
            const Run& ar = app->game.run;
            if (ar.phase == Phase::Lost) show_toast("Run persa: " + ar.end_reason, 8);
            else
                show_toast("L'app era chiusa (o il computer in stop): conta come un'uscita di emergenza, ne restano " +
                               std::to_string(kEmergencyStreakLimit - ar.emergency_streak) + "/" + std::to_string(kEmergencyStreakLimit) +
                               ". I tempi erano fermi: torna quando sei pronto.",
                           8);
        }
        // Un salto nel tempo con l'app aperta (computer in stop, finestra congelata): stessa regola della chiusura
        static double alive = now;
        if (run_active() && now - alive > kAbsenceGrace) {
            std::vector<Event> events;
            if (absence(app->game, alive, now, &events)) {
                app->absence_notice = true;
                handle_events(events);
                save_all();
            }
        }
        alive = now;
        // Segno di vita ogni 5 secondi: se l'app cade, l'assenza parte da qui
        if (run_active() && !app->sandbox && now - app->game.run.alive_at > 5) {
            app->game.run.alive_at = now;
            save_run(app->run_path, app->game.run);
            save_room_ui();
        }
        if (run_active()) handle_events(update(app->game, now));
        // Esercizi scritti dalla forgia mentre si gioca: il world si ricarica (i progressi in memoria restano), così
        // escono già nelle prossime stanze. Il dettaglio del world gestisce da sé il suo tasto.
        if (app->forge && app->forge->mode() == ai::ForgeMode::Gaps && !app->forge->status().running && app->screen != Screen::WorldDetail) {
            ai::ForgeStatus fs_ = app->forge->status();
            if (fs_.ready || fs_.failed) {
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
        }
        // Il ritmo cambia con il passare del tempo: dove si vedono i prezzi, il tasso si ricalcola ogni tanto
        static double inflation_at = 0;
        if ((app->screen == Screen::Shop || app->screen == Screen::Start) && now - inflation_at > 30) {
            refresh_inflation();
            inflation_at = now;
        }
        if (app->has_run) {
            // Annuncia ciò che cambia nell'inventario e nei cuori massimi (contenitori, mendicanti, diavolo...)
            const Run& r = app->game.run;
            std::string run_key = std::to_string(r.seed) + "_" + std::to_string(r.lap);
            std::vector<std::string> items = r.items;
            if (!r.active.empty()) items.push_back(r.active);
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
        if (now - app->last_save > 15) save_all();

        // Il Demiurgo ha finito di applicare le modifiche a un world: si ricarica
        if (app->demiurge_reload && app->demiurge && !app->demiurge->status().running) {
            app->demiurge_reload = false;
            std::string d = app->demiurge->world_dir();
            app->world_cache.erase(d);
            if (app->has_world && app->world.dir == d && !run_active()) {
                save_all();
                app->has_world = false;
                open_world(d);
            }
            refresh_worlds(true);
            if (!app->demiurge->status().failed) show_toast("Il Demiurgo ha applicato le modifiche al world", 5);
        }

        timer_sounds(now);
        bool alarm = app->has_run && app->game.run.phase == Phase::Break && break_remaining(app->game.run, now) <= 0;
        if (alarm && !IsSoundPlaying(app->snd.alarm)) PlaySound(app->snd.alarm);
        if (!alarm && IsSoundPlaying(app->snd.alarm)) StopSound(app->snd.alarm);

        std::string title = window_title(now);
        if (title != last_title) SetWindowTitle(title.c_str()), last_title = title;

        BeginDrawing();
        ClearBackground(col::bg);
        bool topic_modal = app->screen == Screen::WorldDetail && !app->topic_panel.empty();
        ui::set_input_enabled(app->overlay == Overlay::None && app->figure_ex.empty() && !topic_modal);
        // L'overlay consuma Invio prima delle schermate sotto.
        if (app->overlay != Overlay::None && (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER))) app->enter_consumed = true;
        if (app->math_demo) { // STUDIFY_DEMO=math: testo con formule, da worlds/<world>/tests/<argomento>.json
            static std::vector<std::string> samples = [&] {
                std::vector<std::string> out;
                namespace fs = std::filesystem;
                for (const auto& w : fs::directory_iterator(app->root + "/worlds")) {
                    std::error_code ec;
                    for (const auto& f : fs::directory_iterator(w.path() / "tests", ec)) {
                        if (f.path().extension() != ".json") continue;
                        try {
                            std::ifstream in(f.path());
                            auto j = nlohmann::json::parse(in);
                            for (const auto& q : j["questions"])
                                out.push_back(q.value("text", "") + "\\par " + q.value("solution", ""));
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
        } else
        switch (app->screen) {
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
        case Screen::DebugRooms: draw_debug_rooms(now); break;
        case Screen::Placement: draw_placement(now); break;
        case Screen::History: draw_history(now); break;
        }
        if (topic_modal) {
            ui::set_input_enabled(true);
            draw_topic_panel(now);
        }
        draw_hurt_flash(now);
        ui::set_input_enabled(true);
        draw_figure_window();
        app->enter_consumed = false;
        draw_overlay(now);
        update_particles(dt);
        draw_toast(now);
        ui::end_frame();
        EndDrawing();
        if (shot && now > shot_at) {
            TakeScreenshot(shot);
            break;
        }
        if (app->screen == Screen::Start && IsKeyPressed(KEY_Q) && (IsKeyDown(KEY_LEFT_SUPER) || IsKeyDown(KEY_LEFT_CONTROL)))
            break;
        if (app->quit) break;
    }

    st::proc::request_quit(); // Claude, pdflatex, finestre di sistema: si fermano subito, l'app non li aspetta
    picker_watch(true); // le finestre per scegliere i file, se aperte, si chiudono con l'app
    save_all();
    if (app->demiurge) app->demiurge->stop(); // riprenderà al prossimo avvio
    if (app->forge) app->forge->stop();
    ui::pdf_shutdown();
    audio::unload(app->snd);
    ui::math_shutdown();
    ui::unload_fonts();
    CloseAudioDevice();
    awake::release();
    CloseWindow();
    return 0;
}
