// Schermate fuori dalla run: menu di start, worlds, creazione di un world, partita rapida, settings, supermarket.
#include <algorithm>
#include <cmath>
#include <filesystem>

#include "ai/agent.hpp"
#include "ai/process.hpp"
#include "save/save.hpp"
#include "ui/app_state.hpp"

namespace fs = std::filesystem;

namespace sapp {

void draw_world_cards(const std::vector<const WorldEntry*>& list, float top, float W, float H);

namespace {

std::string world_name(const std::string& dir) {
    for (const auto& w : app->worlds)
        if (w.dir == dir) return w.name;
    return fs::path(dir).filename().string();
}

void draw_back(float W) {
    if (btn({W - 200, 36, 160, 50}, "INDIETRO", true, col::panel_hi) || back_pressed()) go(Screen::Start);
}

// Pannello del profilo: cronometro totale, valute, sessione di svago aperta.
void draw_profile_panel(Rectangle r, double now) {
    ui::panel(r);
    float x = r.x + 24, y = r.y + 20;
    ui::text("Cronometro totale", x, y, 20, col::dim);
    ui::text(ui::fmt_time(app->profile.total_study_seconds), x, y + 26, 52, col::text, true);
    y += 100;
    auto stat = [&](const std::string& k, const std::string& v, Color c) {
        ui::text(k, x, y, 22, col::dim);
        ui::text_right(v, r.x + r.width - 24, y, 24, c, true);
        y += 36;
    };
    stat("Score", ui::fmt_num(app->profile.score), col::gold);
    stat("Token", std::to_string(app->profile.tokens), col::blue);
    stat("Megatoken", std::to_string(app->profile.megatokens), col::purple);
    stat("Run completate", std::to_string(app->profile.runs_completed), col::green);
    stat("Run perse", std::to_string(app->profile.runs_lost), col::red);

    const auto& session = app->profile.active_session;
    if (!session) return;
    Rectangle s{r.x, r.y + r.height + 16, r.width, 120};
    ui::panel(s, col::panel_hi);
    std::string name = session->reward_id;
    for (const auto& rw : app->shop)
        if (rw.id == session->reward_id) name = rw.name;
    ui::text("In corso: " + name, s.x + 20, s.y + 14, 22, col::text, true);
    ui::text(ui::fmt_time(now - session->start), s.x + 20, s.y + 46, 40, col::blue, true);
    if (btn({s.x + s.width - 160, s.y + 62, 140, 44}, "TERMINA", true, col::blue)) {
        std::string id = session->reward_id;
        double mins = end_session(app->profile, now);
        append_log(app->log_path, now, "leisure_ended", {{"reward", id}, {"minutes", mins}});
        show_toast("Registrati " + ui::fmt_num(mins, 1) + " minuti");
        save_all();
    }
}

int count_material(const std::string& dir) {
    std::error_code ec;
    if (dir.empty() || !fs::is_directory(dir, ec)) return -1;
    int n = 0;
    for (auto it = fs::recursive_directory_iterator(dir, fs::directory_options::skip_permission_denied, ec);
         it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) break;
        if (it->is_regular_file(ec) && ai::is_material_path(it->path().string())) n++;
    }
    return n;
}

} // namespace

// ---------------------------------------------------------------- start

void draw_start(double now) {
    float W = float(GetScreenWidth()), H = float(GetScreenHeight());
    ui::text("STUDIFY", 60, 50, 92, col::gold, true);
    ui::text("studio roguelike  ·  " STUDIFY_VERSION, 66, 150, 22, col::dim);

    float x = 60, y = 220, w = 380, h = 62, gap = 76;
    if (run_active()) {
        std::string label = "RIPRENDI RUN";
        if (btn({x, y, w, h}, label, true, col::red, 28) || enter_pressed()) go(Screen::Run);
        y += gap;
    }
    if (btn({x, y, w, h}, "WORLDS", true, run_active() ? col::panel_hi : col::red, 28) || (!run_active() && enter_pressed()))
        go(Screen::Worlds);
    y += gap;
    if (btn({x, y, w, h}, "PARTITA RAPIDA", true, col::orange, 26)) go(Screen::QuickPlay);
    y += gap;
    if (btn({x, y, w, h}, "SUPERMARKET", true, col::gold, 26)) go(Screen::Shop);
    y += gap;
    if (btn({x, y, w, h}, "SETTINGS", true, col::panel_hi, 26)) go(Screen::Settings);
    y += gap;
    if (btn({x, y, w, h}, "ESCI", true, col::panel_hi, 26)) app->quit = true;

    float px = std::max(500.f, W - 480);
    draw_profile_panel({px, 220, W - px - 40, 310}, now);

    // Stato del Demiurgo e di Claude Code
    float by = H - 60;
    if (app->demiurge && app->demiurge->status().running) {
        ai::Status s = app->demiurge->status();
        bool q = is_quick_dir(app->demiurge->world_dir());
        std::string line = ai::agent_name(q) + (q ? " prepara " : " sta costruendo ") + world_name(app->demiurge->world_dir()) + ":  " +
                           ai::phase_name(s.phase) + " (" + std::to_string(s.done) + "/" + std::to_string(s.total) + ")";
        if (s.waiting_until > 0)
            line = ai::agent_name(q) + " (" + world_name(app->demiurge->world_dir()) +
                   ") riposa: limite di Claude raggiunto, riprende " + fmt_when(s.waiting_until);
        Rectangle r{60, by - 8, ui::measure(line, 20).x + 24, 40};
        DrawRectangleRounded(r, 0.4f, 8, col::panel_hi);
        ui::text(line, r.x + 12, r.y + 10, 20, col::purple);
        if (ui::input_enabled() && CheckCollisionPointRec(GetMousePosition(), r)) {
            ui::set_cursor(MOUSE_CURSOR_POINTING_HAND);
            if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) {
                app->detail_dir = app->demiurge->world_dir();
                go(Screen::WorldDetail);
            }
        }
    } else if (app->claude_version.empty()) {
        ui::text("Claude Code non trovato: serve per creare i world. Controlla in Settings.", 60, by, 20, col::orange);
    } else if (!app->pdf_problem.empty()) {
        ui::text("Claude Code non riesce a leggere i PDF: Demiurgo ed Enigmista lavorerebbero a vuoto. Dettagli in Settings.", 60, by, 20,
                 col::orange);
    }
}

// ---------------------------------------------------------------- worlds

void draw_worlds(double now) {
    float W = float(GetScreenWidth()), H = float(GetScreenHeight());
    refresh_worlds();
    draw_title("WORLDS", "Un world per ogni esame. Il boss finale è il Demiurgo della materia.");
    draw_back(W);
    if (btn({W - 520, 36, 300, 50}, "+ CREA NUOVO WORLD", true, col::green, 20)) go(Screen::NewWorld);

    std::vector<const WorldEntry*> list;
    for (const auto& w : app->worlds)
        if (!w.quick) list.push_back(&w);
    if (list.empty()) {
        ui::text_center("Nessun world, per ora.", W / 2, H / 2 - 60, 30, col::text, true);
        ui::text_center("Creane uno: dai al Demiurgo la cartella con il materiale del corso.", W / 2, H / 2 - 14, 20, col::dim);
        return;
    }

    draw_world_cards(list, 140, W, H);
    (void)now;
}

void draw_world_cards(const std::vector<const WorldEntry*>& list, float top, float W, float H) {
    float card_h = 112, gap = 16;
    float content = float(list.size()) * (card_h + gap);
    app->scroll = std::clamp(app->scroll - GetMouseWheelMove() * 40, 0.f, std::max(0.f, content - (H - top - 30)));
    BeginScissorMode(0, int(top), int(W), int(H - top));
    float y = top - app->scroll;
    double now = now_s();
    std::string to_delete, to_delete_name; // si elimina dopo il ciclo: la lista punta dentro app->worlds
    for (const WorldEntry* wp : list) {
        const WorldEntry& w = *wp;
        Rectangle r{40, y, W - 80, card_h};
        // x in alto a destra: il primo clic chiede conferma, il secondo elimina
        bool confirming = app->confirm_dir == w.dir && now < app->confirm_until;
        Rectangle xr = confirming ? Rectangle{r.x + r.width - 238, r.y + 10, 228, 36} : Rectangle{r.x + r.width - 46, r.y + 10, 36, 36};
        bool mouse_in = ui::input_enabled() && GetMousePosition().y > top;
        bool hover_x = mouse_in && CheckCollisionPointRec(GetMousePosition(), xr);
        bool hover = mouse_in && CheckCollisionPointRec(GetMousePosition(), r) && !hover_x;
        ui::panel(r, hover ? col::panel_hi : col::panel);
        if (confirming) {
            if (btn(xr, "SICURO? ELIMINA", true, col::red, 18)) to_delete = w.dir, to_delete_name = w.name;
        } else {
            DrawRectangleRounded(xr, 0.3f, 6, hover_x ? col::red : col::panel_hi);
            ui::text_center("x", xr.x + xr.width / 2, xr.y + 4, 24, hover_x ? col::text : col::dim, true);
            if (hover_x) {
                ui::set_cursor(MOUSE_CURSOR_POINTING_HAND);
                if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) {
                    PlaySound(app->snd.click);
                    app->confirm_dir = w.dir;
                    app->confirm_until = now + 3;
                }
            }
        }
        float rx = r.x + r.width - (confirming ? 252 : 60); // margine destro libero dalla x
        ui::text(w.name, r.x + 24, r.y + 16, 30, col::text, true);
        if (w.built) {
            float pct = float(w.plat_progress);
            std::string info = std::to_string(w.pages_total) + " pagine di teoria  ·  " + std::to_string(w.exercises) +
                               " esercizi e quesiti  ·  " + std::to_string(w.capabilities) + " capacità";
            int days = w.quick ? -1 : days_until(w.exam_date);
            if (days >= 0) info += "  ·  esame tra " + std::to_string(days) + " giorni";
            ui::text(info, r.x + 24, r.y + 56, 18, col::dim);
            ui::progress_bar({r.x + 24, r.y + 86, r.width - 300, 12}, pct, col::purple);
            ui::text_right("platino " + ui::fmt_num(pct * 100, 0) + "%  ·  dead god " + ui::fmt_num(w.platinum * 100, 0) + "%",
                           r.x + r.width - 24, r.y + 80, 18, col::text, true);
            if (w.parked) ui::text_right("salvata a un checkpoint", rx, r.y + 20, 18, col::green);
            else if (w.dead_god) ui::text_right("DEAD GOD", rx, r.y + 18, 22, col::gold, true);
            else if (w.plat) ui::text_right("PLATINO", rx, r.y + 18, 22, col::purple, true);
        } else {
            ai::Status s = demiurge_status(w.dir);
            std::string info;
            Color c = col::purple;
            if (s.running && s.waiting_until > 0)
                info = "Limite di Claude raggiunto: " + ai::agent_name(w.quick, false) + " riprende " + fmt_when(s.waiting_until), c = col::orange;
            else if (s.running) info = ai::agent_name(w.quick) + " è al lavoro:  " + std::string(ai::phase_name(s.phase)) + " (" +
                                  std::to_string(s.done) + "/" + std::to_string(s.total) + ")";
            else if (s.failed) info = ai::agent_name(w.quick) + " si è fermato per un errore", c = col::red;
            else info = "In costruzione, in pausa", c = col::orange;
            ui::text(info, r.x + 24, r.y + 60, 20, c);
        }
        if (!w.error.empty()) ui::text(w.error, r.x + 24, r.y + 86, 16, col::red);
        if (hover) {
            ui::set_cursor(MOUSE_CURSOR_POINTING_HAND);
            if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) {
                PlaySound(app->snd.click);
                app->detail_dir = w.dir;
                go(Screen::WorldDetail);
            }
        }
        y += card_h + gap;
    }
    EndScissorMode();
    if (!to_delete.empty()) {
        app->confirm_dir.clear();
        app->confirm_until = 0;
        std::string error;
        if (delete_world(to_delete, &error)) show_toast("Eliminato: " + to_delete_name);
        else show_toast(error, 5);
    }
}

// ---------------------------------------------------------------- dettaglio di un world

static void draw_demiurge_panel(const std::string& dir, float W, float H) {
    ai::Status s = demiurge_status(dir);
    Rectangle r{40, 140, W - 80, H - 260};
    ui::panel(r);
    float x = r.x + 28, y = r.y + 22;
    bool q = is_quick_dir(dir);
    ui::text(q ? "L'Enigmista sta preparando la run" : "Il Demiurgo sta plasmando il world", x, y, 28, col::purple, true);
    y += 50;
    const ai::Phase phases[] = {ai::Phase::Survey, ai::Phase::Plan, ai::Phase::Program,
                                ai::Phase::Index,  ai::Phase::Verify, ai::Phase::Assemble};
    for (ai::Phase p : phases) {
        bool done = int(p) < int(s.phase) || s.finished;
        bool current = p == s.phase && !s.finished;
        Color c = done ? col::green : (current ? (s.failed ? col::red : col::gold) : col::dim);
        DrawCircleV({x + 8, y + 11}, 7, c);
        ui::text(ai::phase_name(p), x + 28, y, 22, c, current);
        if (current && s.total > 0) {
            float bx = x + 380;
            ui::progress_bar({bx, y + 6, 260, 12}, float(s.done) / float(s.total), col::gold);
            ui::text(std::to_string(s.done) + "/" + std::to_string(s.total), bx + 274, y, 20, col::text);
        }
        y += 36;
    }
    y += 8;
    std::string info = "Sub-agenti al lavoro: " + std::to_string(s.active) + "   ·   costo indicativo (prezzi API): $" +
                       ui::fmt_num(s.cost_usd, 2);
    ui::text(info, x, y, 18, col::dim);
    y += 34;
    if (s.waiting_until > 0) {
        std::string when = fmt_when(s.waiting_until);
        ui::text("Limite di utilizzo di Claude raggiunto: " + ai::agent_name(q, false) + " riposa" + (when.empty() ? "" : " e riprende " + when) + ".",
                 x, y, 20, col::orange, true);
        y += 28;
        ui::text("Il lavoro fatto è salvato. Se hai cambiato account Claude puoi riprovare subito.", x, y, 17, col::dim);
        if (btn({r.x + r.width - 220, y - 30, 196, 40}, "RIPROVA ORA", true, col::purple, 17)) start_demiurge(dir, true);
        y += 32;
    }
    if (s.failed) {
        y += ui::text_wrapped("Errore: " + s.error, x, y, r.width - 56, 18, col::red, 3) + 8;
    }
    float log_y = y;
    for (auto it = s.log.rbegin(); it != s.log.rend() && log_y < r.y + r.height - 30; ++it) {
        ui::text(*it, x, log_y, 16, col::dim);
        log_y += 22;
    }

    float by = H - 100;
    if (s.running) {
        bool mine = app->demiurge && app->demiurge->world_dir() == dir;
        if (mine && btn({40, by, 260, 60}, "FERMA", true, col::orange, 24)) app->demiurge->stop();
        ui::text("Puoi usare l'app mentre lavora. Se la chiudi, riprende al prossimo avvio.", 320, by + 20, 18, col::dim);
    } else {
        if (btn({40, by, 340, 60}, s.failed ? "RIPROVA" : q ? "RIPRENDI L'ENIGMISTA" : "RIPRENDI IL DEMIURGO",
                !app->claude_version.empty(), col::purple, 22))
            start_demiurge(dir, true);
        if (app->claude_version.empty()) ui::text("Claude Code non trovato (Settings)", 400, by + 20, 18, col::orange);
    }
}

void draw_world_detail(double now) {
    float W = float(GetScreenWidth()), H = float(GetScreenHeight());
    const std::string& dir = app->detail_dir;
    bool quick = is_quick_dir(dir);
    if (btn({W - 200, 36, 160, 50}, "INDIETRO", true, col::panel_hi) || back_pressed()) {
        go(quick ? Screen::QuickPlay : Screen::Worlds);
        return;
    }
    if (!ai::world_built(dir)) {
        auto meta = ai::load_meta(dir);
        draw_title(meta ? meta->name : fs::path(dir).filename().string(), quick ? "Partita rapida in preparazione" : "World in costruzione");
        draw_demiurge_panel(dir, W, H);
        return;
    }
    if (!open_world(dir)) {
        draw_title(fs::path(dir).filename().string(), "World non leggibile");
        ui::text(app->world_error, 44, 150, 20, col::red);
        bool confirming = app->confirm_dir == dir && now < app->confirm_until;
        if (btn({40, H - 100, confirming ? 340.f : 260.f, 60}, confirming ? "SICURO? ELIMINA" : "ELIMINA", true,
                confirming ? col::red : col::panel_hi, 22)) {
            if (confirming) {
                std::string error, back = dir;
                if (delete_world(back, &error)) {
                    show_toast("Eliminato");
                    go(quick ? Screen::QuickPlay : Screen::Worlds);
                } else {
                    show_toast(error, 5);
                }
            } else {
                app->confirm_dir = dir;
                app->confirm_until = now + 3;
            }
        }
        return;
    }
    const World& w = app->world;
    // Resetta i progressi: doppio clic, come l'eliminazione
    {
        std::string key = "reset:" + dir;
        bool confirming = app->confirm_dir == key && now < app->confirm_until;
        Rectangle rb{W - 200 - (confirming ? 330.f : 250.f), 36, confirming ? 320.f : 240.f, 50};
        if (btn(rb, confirming ? "SICURO? SI RIPARTE DA ZERO" : "RESETTA PROGRESSI", true, confirming ? col::red : col::panel_hi,
                confirming ? 16 : 18)) {
            if (confirming) {
                app->confirm_dir.clear();
                app->confirm_until = 0;
                std::string error;
                if (reset_world_progress(dir, &error)) show_toast("Progressi azzerati: si riparte dalla prima pagina", 5);
                else show_toast(error, 5);
            } else {
                app->confirm_dir = key;
                app->confirm_until = now + 3;
            }
        }
        if (confirming)
            ui::text_right("pagine, esercizi, platino e run salvata; il materiale resta", rb.x + rb.width, rb.y + 56, 14, col::red);
    }
    std::string sub = quick ? "Partita rapida" : "";
    if (!quick && !w.exam.date.empty()) {
        int days = days_until(w.exam.date);
        sub = "Esame: " + w.exam.date + (days >= 0 ? "  (tra " + std::to_string(days) + " giorni)" : "");
    }
    draw_title(w.name, sub);

    // Platinamento
    Rectangle left{40, 140, W * 0.5f - 52, H - 260};
    ui::panel(left);
    float x = left.x + 24, y = left.y + 20;
    int total = int(w.pages.size()), done = std::min(total, app->progress.next_page);
    Platinum pl = platinum(w, app->progress);
    bool quick_world = is_quick_dir(dir);
    bool unlocked = pl.demiurge_unlocked || (quick_world && world_exhausted(w, app->progress));
    std::string boss = quick_world ? "l'Enigmista" : "il Demiurgo";
    float bw = left.width - 48;
    auto line = [&](const std::string& name, int d, int t, Color c) {
        if (t == 0) return;
        float f = float(d) / float(t);
        ui::text(name, x + 4, y, 16, col::dim);
        ui::progress_bar({x + 170, y + 5, bw - 290, 8}, f, f >= 1 ? col::green : c);
        ui::text_right(std::to_string(d) + " / " + std::to_string(t), x + bw, y, 16, col::dim);
        y += 23;
    };
    // Barra del platino: ciò che il Demiurgo (o l'Enigmista) ritiene necessario, più il boss
    float pp = float(pl.platinum_progress());
    ui::text("PLATINO", x, y + 2, 20, col::purple, true);
    ui::text(pl.platinum ? "ottenuto" : unlocked ? boss + " ti aspetta" : "teoria e set essenziale, poi " + boss, x + 112, y + 6, 15,
             pl.platinum ? col::green : col::dim);
    ui::text_right(ui::fmt_num(pp * 100, 1) + "%", x + bw, y, 22, col::purple, true);
    y += 32;
    ui::progress_bar({x, y, bw, 13}, pp, col::purple);
    y += 22;
    line("Lezioni", pl.pages_done, pl.pages_total, col::purple);
    if (pl.core_total) line("Set essenziale", pl.core_done, pl.core_total, col::purple);
    else line("Capacità allenate", pl.caps_trained, pl.caps_total, col::purple);
    y += 10;
    // Barra del Dead God: ogni singola cosa in scope
    float dg = float(pl.total());
    ui::text("DEAD GOD", x, y + 2, 20, col::gold, true);
    ui::text(pl.dead_god ? "ottenuto" : "ogni singola cosa", x + 124, y + 6, 15, pl.dead_god ? col::green : col::dim);
    ui::text_right(ui::fmt_num(dg * 100, 1) + "%", x + bw, y, 22, col::gold, true);
    y += 32;
    ui::progress_bar({x, y, bw, 13}, dg, col::gold);
    y += 22;
    line("Esercizi", pl.exercises_done, pl.exercises_total, col::gold);
    line("Prove d'esame", pl.exams_done, pl.exams_total, col::gold);
    y += 10;
    if (total) {
        const Page& next = page_at(done);
        BeginScissorMode(int(x), int(y), int(left.width - 48), 24);
        ui::text("pagine " + std::to_string(done) + " / " + std::to_string(total) + "   ·   prossima: p. " +
                     std::to_string(next.page) + " di " +
                     (next.source.rfind("cartaceo:", 0) == 0 ? "«" + next.source.substr(9) + "» (sul libro)"
                                                              : fs::path(next.source).stem().string()),
                 x, y, 17, col::dim);
        EndScissorMode();
    }
    y += 36;
    // Argomenti: clic per segnarli come già studiati o fare il test d'ingresso
    for (const auto& tp : topic_progress(w, app->progress)) {
        if (y > left.y + left.height - 34) break;
        draw_topic_row({x, y, left.width - 48, 28}, tp);
        y += 28;
    }

    // Il Demiurgo
    Rectangle right{W * 0.5f + 12, 140, W * 0.5f - 52, H - 260};
    ui::panel(right);
    x = right.x + 24;
    y = right.y + 20;
    // Lacune: il Demiurgo scrive esercizi AGGIUNTI per le capacità scoperte
    if (w.by_demiurge) {
        Rectangle gb{right.x + right.width - 196, right.y + 14, 180, 36};
        bool forging = app->forge && app->forge->world_dir() == dir && app->forge->status().running;
        bool gaps_mode = app->forge && app->forge->mode() == ai::ForgeMode::Gaps;
        if (forging && gaps_mode) {
            ai::ForgeStatus fs_ = app->forge->status();
            btn(gb, "SCRIVE...", false, col::purple, 16);
            ui::text_right(fs_.waiting_until > 0 ? "limite di Claude: riprende " + fmt_when(fs_.waiting_until) : fs_.step,
                           right.x + right.width - 16, right.y + 54, 14, col::purple);
        } else if (btn(gb, "COLMA LE LACUNE", !forging && !app->claude_version.empty(), col::purple, 16)) {
            app->forge = std::make_unique<ai::BossForge>(app->root, dir, app->settings, ai::ForgeMode::Gaps);
            app->forge->start();
        }
        if (app->forge && gaps_mode && app->forge->world_dir() == dir && !forging) {
            ai::ForgeStatus fs_ = app->forge->status();
            if (fs_.ready) {
                // Esercizi nuovi nel world.json: si ricarica il world
                app->world_cache.erase(dir);
                app->has_world = false;
                open_world(dir);
                show_toast(fs_.step, 5);
                app->forge.reset();
            } else if (fs_.failed) {
                ui::text_right(fs_.error, right.x + right.width - 16, right.y + 54, 14, col::red);
            }
        }
    }
    ui::text(!w.by_demiurge ? "Scritto a mano" : is_quick_dir(dir) ? "L'Enigmista" : "Il Demiurgo di " + w.name, x, y, 24, col::purple, true);
    y += 40;
    int added = int(std::count_if(w.exercises.begin(), w.exercises.end(), [](const Exercise& e) { return e.generated; }));
    std::string stats = std::to_string(w.pages.size()) + " pagine  ·  " + std::to_string(w.exercises.size() - size_t(added)) +
                        " esercizi e quesiti" + (added ? " (+" + std::to_string(added) + " aggiunti)" : "") + "  ·  " +
                        std::to_string(w.capabilities.size()) + " capacità";
    ui::text(stats, x, y, 18, col::dim);
    y += 34;
    if (!w.report.empty()) {
        int max_lines = int((right.y + right.height - y - 20) / (17 * 1.3f));
        ui::text_wrapped(w.report, x, y, right.width - 48, 17, col::text, std::max(1, max_lines));
    }

    // Azioni
    float by = H - 100;
    bool this_run = run_active() && app->game.run.world_dir == dir;
    bool other_run = run_active() && !this_run;
    bool session = bool(app->profile.active_session);
    bool pages_left = app->progress.next_page < total;
    bool parked = fs::exists(parked_run_path(dir));
    if (this_run) {
        if (btn({40, by, 300, 64}, "RIPRENDI RUN", true, col::red, 26) || enter_pressed()) go(Screen::Run);
    } else if (quick) {
        bool ok = !other_run && !session && (parked || pages_left);
        if (btn({40, by, 300, 64}, parked ? "RIPRENDI" : "GIOCA", ok, col::orange, 28) || (ok && enter_pressed())) {
            if (parked) resume_parked(dir);
            else start_new_run(0, true);
        }
        std::string why = other_run ? "C'è già una run in corso"
                        : session  ? "Termina prima la sessione di svago"
                        : !pages_left && !parked ? "Platinata: l'Enigmista è stato sconfitto"
                                                 : "";
        if (!why.empty()) ui::text(why, 44, by - 26, 16, col::dim);
    } else {
        bool ok = !other_run && !session && !world_exhausted(w, app->progress);
        if (app->floors_for == dir && ok) {
            // Quanti piani: li sceglie il giocatore (circa 5 stanze e un boss ciascuno)
            ui::text("Quanti piani?", 44, by - 30, 18, col::text, true);
            for (int n = 1; n <= 4; ++n) {
                int hours10 = int(std::lround(n * 2.6 * 10)); // ~2 ore e mezza di studio a piano
                std::string label = std::to_string(n) + (n == 1 ? " piano" : " piani");
                std::string est = "~" + std::to_string(hours10 / 10) + (hours10 % 10 ? "," + std::to_string(hours10 % 10) : "") + " h";
                Rectangle b{40 + float(n - 1) * 150, by, 140, 64};
                if (btn(b, label, true, n == 2 ? col::red : col::panel_hi, 20)) start_new_run(0, false, nullptr, n);
                ui::text_center(est, b.x + b.width / 2, by + 68, 14, col::dim);
            }
            if (back_pressed()) app->floors_for.clear();
        } else {
            if (btn({40, by, 300, 64}, "INIZIA RUN", ok, col::red, 28) || (ok && enter_pressed())) app->floors_for = dir;
        }
        std::string why = other_run ? "C'è già una run in corso su un altro world"
                        : session  ? "Termina prima la sessione di svago"
                        : world_exhausted(w, app->progress) ? "Hai fatto tutto il materiale disponibile"
                        : !pages_left ? "Teoria finita: ora le run sono di esercizi"
                                      : "";
        if (!why.empty() && app->floors_for != dir) ui::text(why, 44, by - 26, 16, col::dim);
    }
    // Il boss finale: si evoca (il Demiurgo scrive la prova) e poi si affronta
    if (unlocked && !this_run) {
        Rectangle fb{W / 2 - 170, by, 340, 64};
        std::string who = quick_world ? "L'ENIGMISTA" : "IL DEMIURGO";
        bool forging = app->forge && app->forge->world_dir() == dir && app->forge->status().running;
        auto ready = ai::load_final_boss(dir);
        if (forging) {
            ai::ForgeStatus fs_ = app->forge->status();
            btn(fb, "EVOCAZIONE...", false, col::purple, 22);
            std::string step = fs_.waiting_until > 0 ? "limite di Claude: riprende " + fmt_when(fs_.waiting_until) : fs_.step;
            ui::text_center(step, fb.x + fb.width / 2, by - 26, 16, col::purple);
        } else if (ready) {
            if (btn(fb, "AFFRONTA " + who, !other_run && !session, col::purple, 22)) {
                FinalBoss boss = *ready;
                boss.target_grade = w.exam.target_grade >= 18 ? w.exam.target_grade : 18;
                start_final_boss(app->game, app->rng() % 1000000000ull, now, boss);
                app->has_run = true;
                go(Screen::Run);
                save_all();
                return;
            }
            ui::text_center(ready->title + "  ·  " + ui::fmt_num(ready->minutes, 0) + " min", fb.x + fb.width / 2, by - 26, 16,
                            col::purple);
        } else {
            bool claude = !app->claude_version.empty();
            if (btn(fb, "EVOCA " + who, claude, col::purple, 22)) {
                if (!app->forge || !app->forge->status().running) {
                    app->forge = std::make_unique<ai::BossForge>(app->root, dir, app->settings,
                                                                 quick_world ? ai::ForgeMode::Enigmista : ai::ForgeMode::Demiurge);
                    app->forge->start();
                }
            }
            std::string hint = app->forge && app->forge->world_dir() == dir && app->forge->status().failed
                                   ? "Errore: " + app->forge->status().error
                                   : quick_world ? "L'Enigmista scriverà i suoi enigmi" : "Il Demiurgo scriverà la sua prova d'esame";
            BeginScissorMode(int(fb.x - 200), int(by - 30), int(fb.width + 400), 24);
            ui::text_center(hint, fb.x + fb.width / 2, by - 26, 16, col::purple);
            EndScissorMode();
        }
    }
    if (!w.library.empty() && btn({W - 300, by, 260, 64}, "LIBRERIA", true, col::blue, 24)) {
        if (app->lib_selected >= int(w.library.size())) app->lib_selected = -1;
        go(Screen::Library);
    }
    (void)now;
}

// ---------------------------------------------------------------- libreria del world

static const char* role_title(const std::string& role) {
    if (role == "teoria") return "Teoria";
    if (role == "teoria_cartacea") return "Libri di carta (indice)";
    if (role == "esercizi") return "Esercizi";
    if (role == "esame") return "Prove d'esame";
    if (role == "soluzioni") return "Soluzioni";
    if (role == "formulario") return "Formulari";
    if (role == "programma") return "Programma";
    return "Altro";
}

void draw_library(double now) {
    float W = float(GetScreenWidth()), H = float(GetScreenHeight());
    if (!app->has_world) {
        go(Screen::Worlds);
        return;
    }
    const World& w = app->world;
    ui::text("Libreria · " + w.name, 24, 18, 30, col::gold, true);
    if (btn({W - 184, 14, 160, 44}, "INDIETRO", true, col::panel_hi, 18) || back_pressed()) {
        ui::pdf_close(app->lib_view);
        app->detail_dir = w.dir;
        go(Screen::WorldDetail);
        return;
    }

    // Elenco per ruolo, nell'ordine dello studio
    static const char* order[] = {"teoria", "teoria_cartacea", "formulario", "programma", "esercizi", "esame", "soluzioni", "altro"};
    constexpr int kRoles = int(sizeof order / sizeof order[0]);
    std::vector<int> items; // -1 - k = intestazione del ruolo k
    for (int k = 0; k < kRoles; ++k) {
        bool any = false;
        for (int i = 0; i < int(w.library.size()); ++i) {
            const std::string& role = w.library[size_t(i)].role;
            bool match = role == order[k] ||
                         (k == kRoles - 1 && std::find(std::begin(order), std::end(order) - 1, role) == std::end(order) - 1);
            if (!match) continue;
            if (!any) items.push_back(-1 - k), any = true;
            items.push_back(i);
        }
    }
    if (app->lib_selected < 0)
        for (int it : items)
            if (it >= 0) {
                app->lib_selected = it;
                break;
            }

    Rectangle list{16, 70, 360, H - 86};
    ui::panel(list);
    float row = 30, content = float(items.size()) * row + 16;
    bool hover_list = ui::input_enabled() && CheckCollisionPointRec(GetMousePosition(), list);
    if (hover_list) app->lib_scroll -= GetMouseWheelMove() * 40;
    app->lib_scroll = std::clamp(app->lib_scroll, 0.f, std::max(0.f, content - list.height));
    BeginScissorMode(int(list.x), int(list.y + 4), int(list.width), int(list.height - 8));
    float y = list.y + 8 - app->lib_scroll;
    for (int it : items) {
        if (y > list.y + list.height) break;
        if (it < 0) {
            ui::text(role_title(order[-1 - it]), list.x + 14, y + 6, 18, col::gold, true);
        } else if (y + row > list.y) {
            const LibraryFile& f = w.library[size_t(it)];
            Rectangle r{list.x + 6, y, list.width - 12, row - 2};
            bool hover = hover_list && CheckCollisionPointRec(GetMousePosition(), r);
            if (it == app->lib_selected) DrawRectangleRounded(r, 0.3f, 6, col::panel_hi);
            else if (hover) DrawRectangleRounded(r, 0.3f, 6, Fade(col::panel_hi, 0.5f));
            ui::text(fs::path(f.path).stem().string(), r.x + 14, r.y + 5, 16, it == app->lib_selected ? col::text : col::dim);
            if (hover) {
                ui::set_cursor(MOUSE_CURSOR_POINTING_HAND);
                if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) app->lib_selected = it;
            }
        }
        y += row;
    }
    EndScissorMode();

    Rectangle area{list.x + list.width + 12, 70, W - list.width - 44, H - 86};
    if (app->lib_selected < 0) return;
    const LibraryFile& f = w.library[size_t(app->lib_selected)];
    std::string path = w.resolve(f.path);
    BeginScissorMode(int(area.x), 40, int(W - 380 - area.x), 26);
    ui::text(f.title, area.x, 46, 16, col::dim);
    EndScissorMode();
    if (!path.empty() && btn({W - 360, 14, 160, 44}, "APRI FUORI", true, col::blue, 18)) proc::open_with_system(path);
    if (path.empty()) {
        ui::text_center("File non trovato nella libreria", area.x + area.width / 2, area.y + 60, 20, col::red);
        return;
    }
    if (fs::path(path).extension() != ".pdf") {
        ui::text_center("Non è un PDF: aprilo con APRI FUORI", area.x + area.width / 2, area.y + 60, 20, col::dim);
        return;
    }
    if (app->lib_view.path != path) ui::pdf_open(app->lib_view, path, 0);
    ui::pdf_draw(app->lib_view, area);
    (void)now;
}

// ---------------------------------------------------------------- nuovo world

void draw_new_world(double now) {
    float W = float(GetScreenWidth()), H = float(GetScreenHeight());
    NewWorldForm& f = app->form;
    if (f.quick) draw_title("NUOVA PARTITA RAPIDA", "L'Enigmista preparerà il materiale per una run unica, con checkpoint.");
    else draw_title("NUOVO WORLD", "Il Demiurgo leggerà il materiale del corso e costruirà il world.");
    if (btn({W - 200, 36, 160, 50}, "INDIETRO", true, col::panel_hi) || back_pressed()) {
        go(f.quick ? Screen::QuickPlay : Screen::Worlds);
        return;
    }

    // Trascinare una cartella (o un file al suo interno) sulla finestra la imposta come materiale.
    if (IsFileDropped()) {
        FilePathList dropped = LoadDroppedFiles();
        if (dropped.count == 1 && fs::is_directory(dropped.paths[0])) {
            f.files.clear();
            f.material.text = dropped.paths[0];
        } else if (dropped.count > 0) {
            // File trascinati: solo quelli (la cartella comune serve per i permessi di lettura)
            f.files.clear();
            for (unsigned i = 0; i < dropped.count; ++i)
                if (fs::is_regular_file(dropped.paths[i])) f.files.push_back(dropped.paths[i]);
            // La cartella comune a tutti i file: il Demiurgo legge solo lì dentro
            fs::path common = fs::path(dropped.paths[0]).parent_path();
            for (const auto& file : f.files)
                while (!common.empty() && fs::relative(file, common).string().rfind("..", 0) == 0) common = common.parent_path();
            f.material.text = common.string();
        }
        if (dropped.count > 0 && f.name.text.empty()) f.name.text = fs::path(f.material.text).filename().string();
        UnloadDroppedFiles(dropped);
    }

    float x = 40, lw = 300, fx = x + lw, fw = std::min(700.f, W - fx - 60), y = 150, row = 76;
    auto label = [&](const std::string& l, const std::string& hint) {
        ui::text(l, x, y + 6, 22, col::text, true);
        if (!hint.empty()) ui::text(hint, x, y + 34, 15, col::dim);
    };
    label("Materia", "es. Analisi Vettoriale");
    ui::text_field({fx, y, fw, 50}, f.name, "Nome della materia");
    y += row;
    label("Materiale", "scegli o trascina una cartella o dei file");
    float tw = fw - 252;
    if (ui::text_field({fx, y, tw, 50}, f.material, "Trascina qui cartella o file, o usa i tasti")) f.files.clear();
    bool picking = app->picker.valid();
    if (btn({fx + tw + 8, y + 3, 118, 44}, "Cartella...", !picking, col::blue, 17)) {
        app->picker_folder = true;
        app->picker = std::async(std::launch::async, [] { return proc::pick_paths(true); });
    }
    if (btn({fx + tw + 134, y + 3, 118, 44}, "File...", !picking, col::blue, 17)) {
        app->picker_folder = false;
        app->picker = std::async(std::launch::async, [] { return proc::pick_paths(false); });
    }
    if (picking && app->picker.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        auto chosen = app->picker.get();
        if (!chosen.empty()) {
            if (app->picker_folder || (chosen.size() == 1 && fs::is_directory(chosen[0]))) {
                f.files.clear();
                f.material.text = chosen[0];
            } else {
                f.files = chosen;
                f.material.text = fs::path(chosen[0]).parent_path().string();
            }
            if (f.name.text.empty()) f.name.text = fs::path(f.material.text).filename().string();
        }
    }
    if (!f.files.empty()) {
        app->material_checked.clear();
        app->material_files = int(f.files.size());
    } else if (f.material.text != app->material_checked) {
        app->material_checked = f.material.text;
        app->material_files = count_material(f.material.text);
    }
    if (picking) {
        ui::text("Scegli nella finestra che si è aperta...", fx + 4, y + 54, 16, col::dim);
    } else if (!f.files.empty()) {
        std::string list;
        for (size_t i = 0; i < f.files.size() && i < 3; ++i) list += (i ? ", " : "") + fs::path(f.files[i]).filename().string();
        if (f.files.size() > 3) list += " e altri " + std::to_string(f.files.size() - 3);
        ui::text(std::to_string(f.files.size()) + " file scelti: " + list, fx + 4, y + 54, 16, col::green);
    } else if (!f.material.text.empty()) {
        std::string info = app->material_files < 0 ? "Cartella non trovata"
                                                   : std::to_string(app->material_files) + " file utilizzabili (PDF, .tex, .md, .txt, foto)";
        ui::text(info, fx + 4, y + 54, 16, app->material_files > 0 ? col::green : col::orange);
    }
    y += row + 14;
    if (!f.quick) {
        label("Data dell'esame", "facoltativa, AAAA-MM-GG");
        ui::text_field({fx, y, 220, 50}, f.exam_date, "2027-01-20");
        y += row;
        label("Voto obiettivo", "facoltativo");
        ui::text_field({fx, y, 120, 50}, f.target_grade, "27");
        ui::text("CFU", fx + 160, y + 12, 22, col::text, true);
        ui::text_field({fx + 220, y, 120, 50}, f.cfu, "9");
        y += row + 10;
    }

    ui::text_wrapped(std::string(f.quick ? "L'Enigmista" : "Il Demiurgo") + " usa Claude Code con il tuo account: per un corso intero (circa 100 PDF) servono "
                     "20-40 minuti e una parte del tuo piano. Gli originali non vengono toccati: la libreria ordinata "
                     "è una copia dentro il world.",
                     x, y, W - 80, 17, col::dim);

    bool ok = !f.name.text.empty() && app->material_files > 0 && !app->claude_version.empty() && app->pdf_problem.empty();
    float by = H - 100;
    if (!app->pdf_problem.empty()) ui::text_wrapped(app->pdf_problem, 40, by - 56, W - 80, 17, col::orange, 2);
    if (btn({40, by, 380, 64}, f.quick ? "EVOCA L'ENIGMISTA" : "EVOCA IL DEMIURGO", ok, col::purple, 26)) {
        ai::WorldMeta meta;
        meta.name = f.name.text;
        meta.material_dir = fs::absolute(f.material.text).string();
        meta.material_files = f.files;
        if (!f.files.empty()) {
            // Cartella comune a tutti i file scelti: serve a Claude Code per poterli leggere
            fs::path common = fs::absolute(f.files[0]).parent_path();
            for (const auto& file : f.files) {
                fs::path p = fs::absolute(file).parent_path();
                while (!common.empty() && p.string().rfind(common.string(), 0) != 0) common = common.parent_path();
            }
            meta.material_dir = common.string();
        }
        meta.quick = f.quick;
        meta.exam_date = f.exam_date.text;
        meta.target_grade = std::atoi(f.target_grade.text.c_str());
        meta.cfu = std::atoi(f.cfu.text.c_str());
        std::string dir = ai::create_world(app->root + (f.quick ? "/quick" : "/worlds"), meta, &f.error);
        if (!dir.empty()) {
            start_demiurge(dir);
            app->form = NewWorldForm{};
            refresh_worlds(true);
            app->detail_dir = dir;
            go(Screen::WorldDetail);
            return;
        }
    }
    if (app->claude_version.empty()) ui::text("Claude Code non trovato: controlla in Settings", 440, by + 22, 18, col::orange);
    else if (!f.error.empty()) ui::text(f.error, 440, by + 22, 18, col::red);
    (void)now;
}

// ---------------------------------------------------------------- partita rapida

void draw_quick_play(double now) {
    float W = float(GetScreenWidth()), H = float(GetScreenHeight());
    refresh_worlds();
    draw_title("PARTITA RAPIDA", "Poco materiale o un capitolo solo: una run unica, con checkpoint a fine piano.");
    draw_back(W);
    if (btn({W - 560, 36, 340, 50}, "+ NUOVA PARTITA RAPIDA", true, col::orange, 20)) {
        app->form = NewWorldForm{};
        app->form.quick = true;
        go(Screen::NewWorld);
    }
    std::vector<const WorldEntry*> list;
    for (const auto& w : app->worlds)
        if (w.quick) list.push_back(&w);
    if (list.empty()) {
        Rectangle r{40, 140, W - 80, 220};
        ui::panel(r);
        float y = r.y + 24;
        y += ui::text_wrapped("Carichi il materiale e l'Enigmista lo prepara: niente esame e niente "
                              "world da mantenere. È un'unica grande run che finisce quando hai fatto tutto il materiale.",
                              r.x + 28, y, r.width - 56, 20, col::text) + 16;
        ui::text_wrapped("A fine piano c'è un checkpoint: lo score viene incassato e puoi salvare e uscire. "
                         "Se perdi, perdi solo il piano in corso. Il boss finale è l'Enigmista.",
                         r.x + 28, y, r.width - 56, 20, col::text);
        return;
    }
    draw_world_cards(list, 140, W, H);
    (void)now;
}

// ---------------------------------------------------------------- settings

void draw_settings(double now) {
    float W = float(GetScreenWidth());
    Settings& s = app->settings;
    draw_title("SETTINGS");
    draw_back(W);

    // La pagina scorre con la rotella se la finestra è bassa
    float H = float(GetScreenHeight()), top = 120;
    static float content_h = 900;
    app->scroll = std::clamp(app->scroll - GetMouseWheelMove() * 40, 0.f, std::max(0.f, content_h - (H - top)));
    BeginScissorMode(0, int(top), int(W), int(H - top));
    float x = 40, cx = 460, y = 140 - app->scroll, row = 64;
    float y0 = y;
    auto label = [&](const std::string& l, const std::string& hint = "") {
        ui::text(l, x, y + 4, 22, col::text, true);
        if (!hint.empty()) ui::text(hint, x, y + 32, 15, col::dim);
    };
    auto cycle = [&](std::string& value, std::initializer_list<const char*> options) {
        if (btn({cx, y, 200, 44}, value, true, col::panel_hi, 20)) {
            std::vector<std::string> opts(options.begin(), options.end());
            auto it = std::find(opts.begin(), opts.end(), value);
            value = (it == opts.end() || it + 1 == opts.end()) ? opts.front() : *(it + 1);
            save_settings_now();
        }
    };

    label("Volume");
    if (ui::slider({cx, y + 14, 300, 10}, s.volume)) {
        SetMasterVolume(s.volume);
        save_settings_now();
    }
    y += row;
    label("Schermo intero");
    if (ui::toggle({cx, y + 4, 64, 34}, s.fullscreen)) {
        ToggleBorderlessWindowed();
        save_settings_now();
    }
    y += row;

    label("Claude Code", "comando o percorso completo");
    if (ui::text_field({cx, y, 300, 44}, app->claude_field, "claude", 18)) {
        s.claude_command = app->claude_field.text.empty() ? "claude" : app->claude_field.text;
        save_settings_now();
    }
    if (btn({cx + 316, y, 140, 44}, "VERIFICA", true, col::blue, 18)) {
        app->claude_version = ai::claude_version(s.claude_command);
        app->pdf_problem = ai::pdf_render_problem();
    }
    ui::text(app->claude_version.empty() ? "non trovato" : app->claude_version, cx + 472, y + 12, 18,
             app->claude_version.empty() ? col::orange : col::green);
    y += row;
    label("Lettura dei PDF", "pdftoppm di Poppler, usato da Claude Code");
    if (app->pdf_problem.empty()) ui::text("OK", cx, y + 8, 18, col::green);
    else y += ui::text_wrapped(app->pdf_problem, cx, y + 8, W - cx - 40, 17, col::orange, 3) - 24;
    y += row + 10;

    ui::text("Il Demiurgo", x, y, 26, col::purple, true);
    y += 44;
    label("Orchestratore", "ragiona: libreria, programma, verifica");
    cycle(s.model_think, {"opus", "sonnet"});
    y += row;
    label("Sub-agenti", "indicizzano pagine ed esercizi");
    cycle(s.model_bulk, {"sonnet", "haiku", "opus"});
    y += row;
    label("Ricognizione", "classificano i file");
    cycle(s.model_fast, {"haiku", "sonnet"});
    y += row;
    label("Sub-agenti in parallelo");
    if (btn({cx, y, 44, 44}, "-", s.parallel_jobs > 1, col::panel_hi)) s.parallel_jobs--, save_settings_now();
    ui::text_center(std::to_string(s.parallel_jobs), cx + 80, y + 8, 26, col::text, true);
    if (btn({cx + 116, y, 44, 44}, "+", s.parallel_jobs < 16, col::panel_hi)) s.parallel_jobs++, save_settings_now();
    y += row + 10;

    ui::text("Economia", x, y, 26, col::gold, true);
    y += 44;
    label("Modalità debug", "tasti per saltare le attese e far passare il tempo");
    if (ui::toggle({cx, y + 4, 64, 34}, s.debug)) {
        app->game.debug = s.debug;
        save_settings_now();
    }
    if (s.debug && btn({cx + 90, y, 240, 44}, "TEST DELLE STANZE", true, col::purple, 18)) go(Screen::DebugRooms);
    y += row;
    label("Inflazione automatica", "il prezzo dello svago segue quanto sei in ritardo sull'esame");
    if (ui::toggle({cx, y + 4, 64, 34}, s.auto_rate)) {
        save_settings_now();
        refresh_inflation();
        save_all();
    }
    y += row;
    label("Tasso di cambio", "minuti di studio per un minuto di svago");
    double& rate = app->profile.exchange_rate;
    bool manual = !s.auto_rate;
    if (btn({cx, y, 44, 44}, "-", manual && rate > 0.5, col::panel_hi)) rate = std::max(0.5, rate - 0.25), save_all();
    ui::text_center(ui::fmt_num(rate, 2), cx + 80, y + 8, 26, col::text, true);
    if (btn({cx + 116, y, 44, 44}, "+", manual && rate < 10, col::panel_hi)) rate = std::min(10.0, rate + 0.25), save_all();
    content_h = y + 80 - y0 + 20;
    EndScissorMode();
    (void)now;
}

// ---------------------------------------------------------------- supermarket (il meta shop)

void draw_shop(double now) {
    float W = float(GetScreenWidth());
    draw_title("SUPERMARKET");
    ui::text("Score disponibile: " + ui::fmt_num(app->profile.score), 44, 92, 24, col::text, true);
    // Modalità debug: score per provare il supermarket
    if (app->game.debug) {
        float dx = 420;
        ui::text("DEBUG", dx, 98, 15, col::orange, true);
        for (int i = 0; i < 2; ++i) {
            int amount = i == 0 ? 100 : 1000;
            if (btn({dx + 60 + float(i) * 130, 90, 120, 34}, "+" + std::to_string(amount) + " score", true, col::gold, 15)) {
                app->profile.score += amount;
                PlaySound(app->snd.coin);
                save_all();
            }
        }
    }
    const Pressure& p = app->pressure;
    std::string rate = "1 minuto di svago = " + ui::fmt_num(app->profile.exchange_rate, 2) + " minuti di studio";
    if (app->settings.auto_rate && p.days_left >= 0)
        rate += "  ·  " + p.world + " tra " + std::to_string(p.days_left) + " giorni: servono " +
                ui::fmt_num(p.needed_per_day, 0) + " min al giorno, ne fai " + ui::fmt_num(p.actual_per_day, 0) +
                (p.pressure > 1.05 ? " (prezzi in salita)" : p.pressure < 0.95 ? " (prezzi in calo)" : "");
    else if (app->settings.auto_rate)
        rate += "  ·  nessun esame con data: tasso neutro";
    ui::text(rate, 44, 124, 17, p.pressure > 1.05 ? col::orange : col::dim);
    draw_back(W);
    if (!app->shop_error.empty()) ui::text(app->shop_error, 44, 170, 20, col::red);

    float y = 170;
    for (const auto& r : app->shop) {
        Rectangle row{40, y, W - 80, 64};
        ui::panel(row);
        double p = price(app->profile, r);
        ui::text(r.name, row.x + 20, row.y + 10, 24, col::text, true);
        std::string info = r.kind == "token" ? "10 minuti di break, da spendere nelle break room"
                         : r.fixed           ? "durata fissa: " + ui::fmt_num(r.default_minutes, 0) + " min"
                         : r.min_minutes > 0 ? "durata media " + ui::fmt_num(average_minutes(app->profile, r), 0) +
                                                   " min (almeno " + ui::fmt_num(r.min_minutes, 0) + ": se va male, ne inizi un'altra)"
                                             : "durata media " + ui::fmt_num(average_minutes(app->profile, r), 0) + " min";
        ui::text(info, row.x + 20, row.y + 38, 16, col::dim);
        ui::text_right(ui::fmt_num(p), row.x + row.width - 190, row.y + 16, 30, col::gold, true);
        bool ok = app->profile.score >= p && (r.kind == "token" || !app->profile.active_session);
        if (btn({row.x + row.width - 160, row.y + 10, 140, 44}, "COMPRA", ok, col::green)) {
            buy(app->profile, r, now);
            PlaySound(app->snd.coin);
            append_log(app->log_path, now, "bought", {{"reward", r.id}, {"price", p}});
            if (r.kind == "session") {
                show_toast("Buon divertimento! Premi TERMINA quando hai finito.");
                go(Screen::Start);
            }
            save_all();
        }
        y += 76;
    }
}

} // namespace sapp
