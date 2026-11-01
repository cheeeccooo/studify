// Completa ora e il Test del Padrone: il sunto, un esercizio per tipo con la soluzione, poi il test, in tre schede (si
// torna a quelle già viste). Si prepara tutto in sottofondo mentre si legge; chiudendo l'app si riprende dalla stessa
// schermata. Sfida il Padrone (con tre stelline) è solo il test, e superato vale il diamante.
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <future>
#include <map>

#include "ui/app_state.hpp"
#include "ui/math.hpp"

namespace sapp {

namespace {

bool job_running() { return app->master_job.valid(); }

// Sunto e test, se mancano; uno per volta
void start_job(const std::string& topic, bool want_summary) {
    if (job_running() || app->claude_version.empty()) return;
    app->master_job_topic = topic;
    app->master_cancel = std::make_shared<std::atomic<bool>>(false);
    app->master_job = std::async(std::launch::async, [root = app->root, dir = app->world.dir, progress = app->progress, settings = app->settings, topic, want_summary,
                                                      cancel = app->master_cancel] {
        return ai::prepare_master(root, dir, progress, settings, topic, want_summary, cancel.get());
    });
}

const char* agent() { return app->world.quick ? "L'Enigmista" : "Il Demiurgo"; }

} // namespace

void pump_master() {
    if (!app->master_job.valid() || app->master_job.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    ai::MasterResult r = app->master_job.get();
    if (!r.ok && !r.error.empty()) show_toast(r.error, 6);
    if (r.world_changed && app->has_world && !run_active()) {
        std::string dir = app->world.dir;
        save_all();
        app->has_world = false;
        open_world(dir);
        app->world_cache.erase(dir);
    }
}

void open_master(const std::string& topic, int view, bool challenge, bool consult) {
    app->master_topic = topic;
    app->master_view = challenge ? 2 : consult ? 0 : view;
    app->master_challenge = challenge;
    app->master_consult = consult;
    app->topic_panel.clear();
    app->detail_scroll[0] = 0;
    go(Screen::Master);
}

void draw_master(double now) {
    float W = app_width(), H = float(GetScreenHeight());
    pump_master();
    if (!app->has_world) {
        go(Screen::Worlds);
        return;
    }
    const std::string topic = app->master_topic;
    const std::string& dir = app->world.dir;
    const Topic* tp = app->world.topic(topic);
    static const char* titles[3] = {"IL SUNTO", "UN ESERCIZIO PER TIPO", "IL TEST DEL PADRONE"};
    if (app->master_consult) app->master_view = std::min(app->master_view, 1); // consultando non c'è il test
    bool challenge = app->master_challenge, consult = app->master_consult;
    draw_title(challenge ? "SFIDA IL PADRONE" : titles[std::clamp(app->master_view, 0, 2)], tp ? ui::plain_math(tp->title) : topic);
    if (btn({W - 200, 36, 160, 50}, "INDIETRO", true, col::panel_hi) || back_pressed()) {
        app->topic_panel = topic;
        app->detail_dir = dir;
        go(Screen::WorldDetail);
        return;
    }
    auto summary = ai::load_master_summary(dir, topic);
    auto test = ai::load_master_test(dir, topic);
    // Quello che manca si prepara da solo, anche per le schermate dopo (consultando, solo il sunto)
    if (consult ? !summary : (app->master_view < 2 && !summary) || !test) start_job(topic, app->master_view < 2);

    constexpr float kFootH = 88;
    float top = 124;
    // Le schede: si torna a quelle già viste, si va avanti con CONTINUA
    if (!challenge) {
        int reached = consult ? 1 : std::max(ai::master_step(dir, topic), app->master_view);
        static const char* tabs[3] = {"SUNTO", "ESERCIZI", "TEST"};
        float tx = 40;
        for (int i = 0; i < (consult ? 2 : 3); ++i) {
            float tw = ui::measure(tabs[i], 16, true).x + 44;
            if (btn({tx, top, tw, 42}, tabs[i], i <= reached, app->master_view == i ? col::purple : col::panel_hi, 16) && app->master_view != i)
                app->master_view = i, app->detail_scroll[0] = 0;
            tx += tw + 10;
        }
        top += 54;
    }
    Rectangle body{40, top, W - 80, H - top - kFootH};
    ui::panel(body);
    float x = body.x + 28, w = body.width - 56 - 14;
    bool can_continue = false;
    std::string next_label = "CONTINUA";

    Rectangle area{body.x + 8, body.y + 8, body.width - 16, body.height - 16};
    static float content_h = 0;
    float& scroll = app->detail_scroll[0];
    ui::scroll_begin(area, scroll, content_h);
    float y = body.y + 22 - scroll, y0 = y;
    if (app->master_view == 0) {
        if (summary) {
            y += ui::sheet(*summary, x, y, w, 18, ui::Sheet::Question) + 12;
            can_continue = true;
        } else {
            ui::text(job_running() ? std::string(agent()) + " scrive il sunto: qualche minuto..." : "Il sunto non è pronto: Claude Code non risponde.", x, y, 20, col::dim);
            y += 40;
        }
    } else if (app->master_view == 1) {
        // Li sceglie il Padrone con il test; un test di prima, senza, li prende da sé
        // Appena il Padrone li sceglie (esempi.json), anche mentre il test si prepara
        std::vector<std::string> examples = test && !test->examples.empty() ? test->examples : ai::load_master_examples(dir, topic);
        if (examples.empty() && (test || consult)) examples = ai::master_examples(app->world, app->progress, topic);
        bool waiting = examples.empty() && !test && !consult;
        if (waiting) ui::text(job_running() ? "Il Padrone sceglie gli esercizi: qualche minuto..." : "Gli esercizi non sono pronti: Claude Code non risponde.", x, y, 20, col::dim), y += 40;
        else if (examples.empty()) ui::text("Su questo argomento non ci sono esercizi da mostrare.", x, y, 18, col::dim), y += 36;
        if (!test && !consult && !examples.empty()) // il test si prepara ancora: magari il Demiurgo scrive esercizi simili
            ui::text(job_running() ? "Il Padrone prepara il test: gli esercizi che mancano li scrive il Demiurgo..." : "", x, y, 16, col::dim), y += job_running() ? 30 : 0;
        std::map<std::string, std::string> names;
        for (const auto& t : app->world.types) names[t.id] = t.name;
        for (const auto& id : examples) {
            const Exercise* e = app->world.exercise(id);
            if (!e) continue;
            if (auto n = names.find(e->type); n != names.end()) ui::text(n->second, x, y, 20, col::purple, true), y += 32;
            y = draw_example_exercise(id, x, y, w) + 14;
        }
        can_continue = test.has_value() && !consult;
    } else {
        draw_crown({x + 18, y + 20}, 18, col::gold);
        ui::text(challenge ? "Si supera con 18/30: vale il diamante" : "Si supera con 18/30: vale la corona", x + 50, y + 8, 22, col::gold, true);
        y += 56;
        if (test) {
            ui::text(std::to_string(test->exercises.size()) + (test->exercises.size() == 1 ? " esercizio" : " esercizi") + "  ·  " + ui::fmt_duration(test->minutes) + " di tempo", x, y, 22, col::text, true);
            y += 44;
            can_continue = !run_active();
            next_label = "INIZIA IL TEST";
        } else {
            ui::text(job_running() ? "Il Padrone prepara il test: qualche minuto..." : "Il test non è pronto: Claude Code non risponde.", x, y, 20, col::dim);
            y += 40;
        }
    }
    content_h = y - y0 + 30;
    ui::scroll_end(area, scroll, content_h);

    // In fondo, sempre lo stesso tasto: la schermata dopo (consultando, dal sunto agli esercizi e basta)
    if (consult && app->master_view >= 1) return;
    if (btn({W / 2 - 190, H - kFootH + 12, 380, 64}, next_label, can_continue, app->master_view == 2 ? col::gold : col::green, 24)) {
        if (app->master_view < 2) {
            app->master_view++;
            if (!consult) ai::set_master_step(dir, topic, std::max(ai::master_step(dir, topic), app->master_view));
            app->detail_scroll[0] = 0;
        } else if (test) {
            start_master_test(app->game, app->rng() % 1000000000ull, now, topic, test->exercises, test->points, test->minutes, challenge);
            if (app->settings.debug) app->game.run.debug = true, remember_run_start(); // alla fine si sceglie se salvarlo
            app->has_run = true;
            app->room_view_key.clear();
            go(Screen::Run);
            save_all();
        }
    }
    (void)now;
}

// Il voto: se si è superato, si è padroni. Il test è stato usato: la prossima volta uno nuovo
void draw_master_end(double now) {
    Run& r = app->game.run;
    const RoomCard& c = r.session_card;
    float W = app_width(), H = float(GetScreenHeight()), cx = W / 2;
    static uint64_t for_seed = 0;
    if (for_seed != r.seed) {
        for_seed = r.seed;
        PlaySound(c.won ? app->snd.fanfare : app->snd.death);
        if (c.won) spawn_confetti(260);
    }
    Rectangle a{cx - 360, H / 2 - 220, 720, 440};
    ui::panel(a);
    float y = a.y + 34;
    if (c.won) draw_crown({cx, y + 22}, 26, col::gold);
    y += c.won ? 64 : 10;
    ui::text_center(c.won ? "HAI VINTO!" : "NON ANCORA", cx, y, 50, c.won ? col::gold : col::orange, true);
    y += 70;
    ui::text_center(ui::fmt_num(c.grade, 0) + "/30", cx, y, 42, c.won ? col::green : col::red, true);
    y += 60;
    ui::text_center(!c.won ? "Serviva 18: il Padrone ti aspetta con un test nuovo." : c.challenge ? "Bravo: le tre stelline diventano un diamante." : "Bravo: ora sei padrone di questo argomento.", cx, y, 22, col::text);
    y += 40;
    ui::text_center("Score: +" + ui::fmt_num(session_score(r, 0), 1), cx, y, 24, col::gold, true);
    if (btn({cx - 170, a.y + a.height - 86, 340, 64}, "CONTINUA", true, col::green, 26) || enter_pressed()) {
        std::string topic = r.session_topic, dir = app->world.dir;
        bool won = c.won, challenge = c.challenge;
        close_session(app->game, now, 0);
        // Il test è usato: la prossima volta uno nuovo; la sfida non tocca il punto di Completa ora. In modalità debug solo
        // se si salva
        auto used = [dir, topic, won, challenge] {
            ai::discard_master_test(dir, topic);
            if (challenge) return;
            if (won) {
                std::error_code ec;
                std::filesystem::remove(std::filesystem::path(dir) / "master" / topic / "step.json", ec);
            } else {
                ai::set_master_step(dir, topic, 2);
            }
        };
        if (r.debug) app->debug_on_save = used;
        else used();
        end_topic_session();
    }
}

} // namespace sapp
