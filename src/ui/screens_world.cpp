// Il dettaglio di un world: i progressi, gli argomenti, il Demiurgo (costruzione, modifiche, lacune), le azioni (run,
// sfida al Demiurgo, libreria) e la libreria del materiale.
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <map>
#include <optional>

#include "ai/agent.hpp"
#include "ai/process.hpp"
#include "save/save.hpp"
#include "ui/app_state.hpp"

namespace fs = std::filesystem;

namespace sapp {

// I file del world che il dettaglio legge (modifiche in attesa, prova finale pronta, partita salvata, stato del
// Demiurgo): non a ogni frame, ma una volta al secondo, o quando cambia world
struct DetailFiles {
    std::string dir;
    double at = -10;
    std::optional<ai::WorldUpdate> pending;
    std::optional<FinalBoss> boss;
    bool parked = false;
    ai::Status status;
};
static const DetailFiles& detail_files(const std::string& dir, double now) {
    static DetailFiles f;
    if (f.dir == dir && now - f.at < 1) return f;
    f.dir = dir, f.at = now;
    f.pending = ai::pending_update(dir);
    f.boss = ai::load_final_boss(dir);
    f.parked = fs::exists(parked_run_path(dir));
    f.status = demiurge_status(dir);
    return f;
}

// Il world è ancora in costruzione: le fasi del Demiurgo, il suo log, FERMA o RIPRENDI
static void draw_demiurge_panel(const std::string& dir, float W, float H) {
    ai::Status s = demiurge_status(dir);
    Rectangle r{40, 140, W - 80, H - 260};
    ui::panel(r);
    float x = r.x + 28, y = r.y + 22;
    bool q = is_quick_dir(dir);
    ui::text(q ? "L'Enigmista sta preparando la run" : "Il Demiurgo sta plasmando il world", x, y, 28, col::purple, true);
    // Avanzamento complessivo, come nella scheda dell'elenco
    float total = float(ai::build_progress(s));
    ui::text_right(ui::fmt_num(total * 100, 0) + "%", r.x + r.width - 28, y, 28, col::purple, true);
    y += 44;
    ui::progress_bar({x, y, r.width - 56, 13}, total, s.failed ? col::red : col::purple);
    y += 30;
    // Cosa ha prodotto ogni fase finita: si rilegge dai file del Demiurgo ogni tanto, non a ogni frame
    static std::map<std::string, std::pair<double, std::map<ai::Phase, std::string>>> results;
    auto& cached = results[dir];
    if (GetTime() - cached.first > 3 || cached.first == 0) cached = {GetTime(), ai::phase_results(dir)};
    const ai::Phase phases[] = {ai::Phase::Survey,     ai::Phase::Plan,  ai::Phase::Program, ai::Phase::Index,
                                ai::Phase::Transcribe, ai::Phase::Shape, ai::Phase::Verify,  ai::Phase::Assemble, ai::Phase::Types};
    float bx = x + 380, bw = std::min(320.f, r.x + r.width - bx - 120);
    for (ai::Phase p : phases) {
        if (p == ai::Phase::Shape && !q) continue; // la plasmatura c'è solo nelle partite rapide
        bool done = int(p) < int(s.phase) || s.finished;
        bool current = p == s.phase && !s.finished;
        Color c = done ? col::green : (current ? (s.failed ? col::red : col::gold) : col::dim);
        DrawCircleV({x + 8, y + 11}, 7, c);
        ui::text(ai::phase_name(p), x + 28, y, 22, c, current);
        auto res = cached.second.find(p);
        if (current && s.total > 0) {
            ui::progress_bar({bx, y + 6, bw, 12}, float(s.done) / float(s.total), col::gold);
            ui::text(std::to_string(s.done) + "/" + std::to_string(s.total), bx + bw + 14, y, 20, col::text);
        } else if (done && res != cached.second.end()) {
            ui::text(ui::ellipsize(res->second, r.x + r.width - 28 - bx, 18), bx, y + 2, 18, col::dim);
        }
        y += 34;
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

// Il riquadro Progressi: il platino, quanto manca e di cosa è fatto, quando ci si arriva, quanto si è studiato
static void draw_progress_summary(Rectangle r, const World& w, const Platinum& pl, const std::string& dir, double now) {
    ui::panel(r);
    float x = r.x + 24, y = r.y + 14, cw = (r.width - 48 - 40) / 2;
    float pp = float(pl.platinum_progress());
    ui::text("PLATINO", x, y + 4, 18, col::purple, true);
    ui::text_right(pl.platinum ? "ottenuto" : ui::fmt_num(pp * 100, 1) + "%", x + cw, y - 2, 30, pl.platinum ? col::green : col::purple, true);
    ui::progress_bar({x, y + 38, cw, 14}, pp, pl.platinum ? col::green : col::purple);

    // Il log si rilegge ogni tanto, non a ogni frame
    struct Cached {
        double at = 0;
        StudyRate rate;
        double studied = 0;
    };
    static std::map<std::string, Cached> cache;
    Cached& c = cache[dir];
    if (c.at == 0 || now - c.at > 15) c = {now, world_study_rate(app->log_path, dir, now), world_studied_seconds(app->log_path, dir)};
    PlatinumEta eta = platinum_eta(w, app->progress, c.rate, now);
    float tx = x + cw + 40;
    ui::text("QUANTO MANCA", tx, y + 4, 18, col::purple, true);
    // Quando ci si arriva al ritmo di adesso, in rosso se dopo l'esame
    if (eta.minutes > 0 && eta.days >= 0) {
        int days = int(std::ceil(eta.days)), left = days_until_date(w.exam.date, now);
        std::time_t t = std::time_t(now + days * 86400.0);
        char date[16];
        std::strftime(date, sizeof date, "%d/%m", std::localtime(&t));
        ui::text("tra " + std::to_string(days) + (days == 1 ? " giorno, il " : " giorni, il ") + date, tx + ui::measure("QUANTO MANCA", 18, true).x + 18, y + 6, 16,
                 left > 0 ? (days <= left ? col::green : col::red) : col::dim, true);
    }
    if (eta.minutes > 0) {
        std::string big = "~" + ui::fmt_duration(eta.minutes), diluted = with_distraction(eta.diluted, now);
        ui::text_right(big, tx + cw, y - 2, 30, col::purple, true);
        if (!diluted.empty()) ui::text_right(diluted, tx + cw - ui::measure(big, 30, true).x - 14, y + 8, 15, col::dim);
        // Una barra sola, un colore per parte; l'autocorrezione sta negli esercizi
        struct Part { const char* name; double minutes; Color color; };
        const Part parts[] = {{"teoria", eta.theory, col::purple}, {"esercizi", eta.exercises + eta.correction, col::blue}, {"prova", eta.boss, col::gold}};
        float bx = tx;
        DrawRectangleRounded({tx, y + 38, cw, 14}, 0.5f, 6, col::panel_hi);
        for (const auto& p : parts) {
            float pw = cw * float(p.minutes / eta.minutes);
            if (pw > 0.5f) DrawRectangleRec({bx, y + 38, pw, 14}, p.color);
            bx += pw;
        }
        float lx = tx;
        for (const auto& p : parts) {
            if (p.minutes <= 0) continue;
            DrawRectangleRounded({lx, y + 64, 12, 12}, 0.3f, 4, p.color);
            std::string t = p.name + std::string(" ") + ui::fmt_duration(p.minutes);
            ui::text(t, lx + 18, y + 60, 16, col::dim);
            lx += 18 + ui::measure(t, 16).x + 24;
        }
    }
    // Sotto il platino: quanto si è studiato e, a destra, la prossima pagina da leggere
    std::string studied = "Studiato " + ui::fmt_duration(c.studied / 60);
    if (double average = distraction_average(app->progress, now); average > 0) studied += "  ·  distrazione media " + distraction_dots(average);
    ui::text(studied, x, y + 60, 16, col::text, true);
    if (std::string next = next_page_text(w, app->progress); !next.empty())
        ui::text_right(ui::ellipsize(next, cw - ui::measure(studied, 16, true).x - 24, 16), x + cw, y + 60, 16, col::dim);
}

// Il world non si legge (world.json rotto): l'errore e il tasto per eliminarlo
static void draw_unreadable_world(const std::string& dir, bool quick, double now) {
    float H = float(GetScreenHeight());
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
}

// In alto, accanto a INDIETRO: RESETTA PROGRESSI (doppio clic, come l'eliminazione) e STORICO
static void draw_reset_and_history(const std::string& dir, double now) {
    float W = app_width();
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
    // Lo storico: teoria, esercizi ed esami fatti, da rivedere o togliere
    if (btn({rb.x - 190, 36, 180, 50}, "STORICO", true, col::blue, 18)) {
        app->history.dirty = true;
        app->history.selected = -1;
        go(Screen::History);
    }
    // I progressi per esteso e le velocità
    if (btn({rb.x - 340, 36, 140, 50}, "STATS", true, col::blue, 18)) go(Screen::Stats);
}

// Il riquadro degli argomenti: una riga per argomento, con la barra scelta dallo switch. Scorre con la rotella
static void draw_topics_panel(Rectangle r, const World& w) {
    ui::panel(r);
    float x = r.x + 24, y = r.y + 14, bw = r.width - 48;
    ui::text("ARGOMENTI", x, y + 4, 18, col::gold, true);
    // Lo switch: tutto, teoria, esercizi
    static const char* labels[3] = {"TUTTO", "TEORIA", "ESERCIZI"};
    const float sw = 84, sh = 28, sx = x + bw - 3 * sw;
    DrawRectangleRounded({sx, y, 3 * sw, sh}, 0.5f, 8, col::panel_hi);
    for (int i = 0; i < 3; ++i) {
        Rectangle b{sx + float(i) * sw, y, sw, sh};
        bool on = app->topic_bar_mode == i;
        bool hover = ui::input_enabled() && CheckCollisionPointRec(GetMousePosition(), b);
        if (on) DrawRectangleRounded(b, 0.5f, 8, col::purple);
        ui::text_center(labels[i], b.x + sw / 2, b.y + 7, 14, on ? col::text : col::dim, true);
        if (hover) {
            ui::set_cursor(MOUSE_CURSOR_POINTING_HAND);
            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && !on) app->topic_bar_mode = i, PlaySound(app->snd.click);
        }
    }
    static float content_h = 0;
    Rectangle area{r.x + 12, y + sh + 8, r.width - 24, r.y + r.height - 8 - (y + sh + 8)};
    ui::scroll_begin(area, app->detail_scroll[0], content_h);
    float ry = area.y + 4 - app->detail_scroll[0], y0 = ry;
    auto bars = all_topic_bars(w, app->progress);
    for (const auto& tp : topic_progress(w, app->progress)) {
        if (ry + 30 > area.y && ry < area.y + area.height) draw_topic_row({x, ry, bw - 8, 28}, tp, bars[tp.id], app->topic_bar_mode);
        ry += 30;
    }
    content_h = ry - y0 + 8;
    ui::scroll_end(area, app->detail_scroll[0], content_h);
}

// Il riquadro del Demiurgo: cosa ha costruito, le modifiche in attesa (dalle impostazioni del world), gli esercizi
// per le lacune e il suo resoconto. Ritorna true se ci sono modifiche ancora da applicare (non si parte)
static bool draw_demiurge_box(Rectangle right, const World& w, const std::string& dir, double now) {
    ui::panel(right);
    static float right_h = 0; // altezza del resoconto, misurata nel frame precedente
    float x = right.x + 24, y = right.y + 20;
    float rw = right.width - 48;
    std::string forge_line; // a che punto è la scrittura degli esercizi per le lacune (o l'aggiornamento del world)
    Color forge_color = col::purple;
    // Modifiche dalle impostazioni del world: il Demiurgo le sta applicando
    const DetailFiles& files = detail_files(dir, now);
    auto pending = w.by_demiurge ? files.pending : std::nullopt;
    if (pending) {
        Rectangle gb{right.x + right.width - 196, right.y + 14, 180, 36};
        ai::Status ds = files.status;
        if (ds.running) {
            btn(gb, "AGGIORNA...", false, col::purple, 16);
            forge_line = ds.waiting_until > 0 ? "Limite di Claude: il Demiurgo riprende " + fmt_when(ds.waiting_until)
                                              : "Il Demiurgo applica le modifiche: " + std::string(ai::phase_name(ds.phase)) +
                                                    (ds.total > 0 ? " (" + std::to_string(ds.done) + "/" + std::to_string(ds.total) + ")" : "");
        } else {
            if (btn(gb, "RIPRENDI", !app->claude_version.empty(), col::purple, 16)) start_demiurge(dir, true);
            // Un giro che non va a buon fine non deve bloccare il world: si può lasciar perdere
            std::string key = "undo:" + dir;
            bool confirming = app->confirm_dir == key && now < app->confirm_until;
            if (btn({gb.x - 190, gb.y, 180, 36}, confirming ? "SICURO?" : "ANNULLA MODIFICHE", true, confirming ? col::red : col::panel_hi, 15)) {
                if (confirming) {
                    if (auto m = ai::load_meta(dir)) {
                        for (auto& u : m->updates) u.done = true;
                        std::string error;
                        if (!ai::save_meta(dir, *m, &error)) show_toast(error, 5);
                    }
                    app->confirm_dir.clear();
                } else {
                    app->confirm_dir = key;
                    app->confirm_until = now + 3;
                }
            }
            forge_line = ds.failed ? "Modifiche non applicate: " + ds.error : "Modifiche in attesa del Demiurgo";
            forge_color = ds.failed ? col::red : col::orange;
        }
    }
    // Lacune: il Demiurgo scrive esercizi AGGIUNTI per le capacità scoperte
    if (w.by_demiurge && !pending) {
        Rectangle gb{right.x + right.width - 196, right.y + 14, 180, 36};
        bool forging = app->forge && app->forge->world_dir() == dir && app->forge->status().running;
        bool gaps_mode = app->forge && app->forge->mode() == ai::ForgeMode::Gaps;
        if (forging && gaps_mode) {
            ai::ForgeStatus fs_ = app->forge->status();
            btn(gb, "SCRIVE...", false, col::purple, 16);
            forge_line = fs_.waiting_until > 0 ? "limite di Claude: riprende " + fmt_when(fs_.waiting_until) : fs_.step;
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
                forge_line = fs_.error;
                forge_color = col::red;
            }
        }
    }
    std::string head = !w.by_demiurge ? "Scritto a mano" : is_quick_dir(dir) ? "L'Enigmista" : "Il Demiurgo di " + w.name;
    ui::text(ui::ellipsize(head, !w.by_demiurge ? rw : pending && !files.status.running ? rw - 390 : rw - 196, 24, true), x, y, 24,
             col::purple, true);
    y += 40;
    int added = int(std::count_if(w.exercises.begin(), w.exercises.end(), [](const Exercise& e) { return e.generated; }));
    std::string stats = std::to_string(w.pages.size()) + " pagine  ·  " + std::to_string(w.exercises.size() - size_t(added)) +
                        " esercizi e quesiti" + (added ? " (+" + std::to_string(added) + " aggiunti)" : "") + "  ·  " +
                        std::to_string(w.capabilities.size()) + " capacità";
    ui::text(ui::ellipsize(stats, rw, 18), x, y, 18, col::dim);
    y += 30;
    if (!forge_line.empty()) {
        ui::text(ui::ellipsize(forge_line, rw, 16), x, y, 16, forge_color);
        y += 26;
    }
    y += 4;
    if (!w.report.empty()) {
        Rectangle rarea{right.x + 12, y - 4, right.width - 24, right.y + right.height - 10 - (y - 4)};
        ui::scroll_begin(rarea, app->detail_scroll[1], right_h);
        right_h = ui::text_wrapped(w.report, x, y - app->detail_scroll[1], rw, 17, col::text) + 12;
        ui::scroll_end(rarea, app->detail_scroll[1], right_h);
    }
    return bool(pending);
}

// Quanti piani: li sceglie il giocatore (circa 5 stanze e un boss ciascuno). La scelta si colora da facile (verde) a
// estremo (rosso), poi START
static void draw_floors_picker(float by, double now) {
    static const Color level[] = {col::green, col::gold, col::orange, col::red};
    int& pick = app->floors_pick;
    if (ui::key_prev() && pick > 1) pick--, app->floors_pick_t = now;
    if (ui::key_next() && pick < 4) pick++, app->floors_pick_t = now;
    ui::text("Quanti piani?", 44, by - 28, 18, col::text, true);
    for (int n = 1; n <= 4; ++n) {
        int hours10 = int(std::lround(n * 2.6 * 10)); // ~2 ore e mezza di studio a piano
        std::string label = std::to_string(n) + (n == 1 ? " piano" : " piani");
        std::string est = "~" + std::to_string(hours10 / 10) + (hours10 % 10 ? "," + std::to_string(hours10 % 10) : "") + " h";
        Rectangle b{40 + float(n - 1) * 120, by, 110, 64};
        Color c = col::panel_hi;
        if (n == pick) { // il colore arriva in un quarto di secondo
            float t = std::clamp(float(now - app->floors_pick_t) / 0.25f, 0.f, 1.f);
            Color to = level[n - 1];
            c = {(unsigned char)(c.r + (to.r - c.r) * t), (unsigned char)(c.g + (to.g - c.g) * t),
                 (unsigned char)(c.b + (to.b - c.b) * t), 255};
        }
        if (btn(b, label, true, c, 20) && pick != n) pick = n, app->floors_pick_t = now;
        ui::text_center(est, b.x + b.width / 2, by + 68, 14, n == pick ? level[n - 1] : col::dim);
    }
    if (btn({40 + 4 * 120 + 10, by, 150, 64}, "START", true, col::text, 26) || enter_pressed())
        start_new_run(0, false, nullptr, pick);
}

// Le stanze della run rapida, da 1 a 10, con uno slider
static void draw_rapid_picker(float by) {
    int& rooms = app->rapid_rooms;
    if (ui::key_prev() && rooms > 1) rooms--;
    if (ui::key_next() && rooms < kRapidMaxRooms) rooms++;
    ui::text("Quante stanze?", 44, by - 2, 17, col::text, true);
    float value = float(rooms - 1) / float(kRapidMaxRooms - 1);
    if (ui::slider({48, by + 28, 330, 10}, value)) rooms = 1 + int(std::lround(value * float(kRapidMaxRooms - 1)));
    ui::text(std::to_string(rooms), 402, by + 8, 40, col::orange, true);
    int breaks = (rooms - 1) / 3;
    std::string note = "~" + ui::fmt_duration(rooms * 20.0) + (breaks ? "  ·  " + std::to_string(breaks) + " break room" : "");
    ui::text(note, 48, by + 48, 15, col::dim);
    if (btn({530, by, 150, 64}, "START", true, col::text, 26) || enter_pressed()) start_new_rapid_run(rooms);
}

// In basso a sinistra: riprendere la run in corso o cominciarne una (nella partita rapida GIOCA, o RIPRENDI quella
// salvata al checkpoint), con il motivo se non si può
static void draw_run_actions(const std::string& dir, const World& w, bool quick, bool pending, bool this_run, bool other_run, bool session,
                             float by, double now) {
    bool pages_left = next_theory_page(w, app->progress) < int(w.pages.size());
    bool parked = detail_files(dir, now).parked;
    if (this_run) {
        if (btn({40, by, 300, 64}, app->game.run.session ? "RIPRENDI SESSIONE" : "RIPRENDI RUN", true, col::red, 24) || enter_pressed()) go(Screen::Run);
    } else if (quick) {
        // Si gioca finché c'è materiale, e poi finché l'Enigmista, il boss finale, non è battuto
        bool ok = !other_run && !session && (parked || pages_left || !world_exhausted(w, app->progress) || !app->progress.demiurge_defeated);
        if (btn({40, by, 300, 64}, parked ? "RIPRENDI" : "GIOCA", ok, col::orange, 28) || (ok && enter_pressed())) {
            if (parked) resume_parked(dir);
            else start_new_run(0, true);
        }
        std::string why = other_run ? "C'è già una run in corso"
                        : session  ? "Termina prima la sessione di svago"
                        : !ok && !parked ? "Platinata: l'Enigmista è stato sconfitto"
                                                 : "";
        if (!why.empty()) ui::text(why, 44, by - 26, 16, col::dim);
    } else {
        bool ok = !other_run && !session && !pending && !world_exhausted(w, app->progress);
        if (parked) { // una run su argomento salvata a un checkpoint
            if (btn({40, by, 300, 64}, "RIPRENDI RUN SU ARGOMENTO", !other_run && !session, col::red, 22)) resume_parked(dir);
        } else if (app->floors_for == dir && ok) {
            if (app->floors_rapid) draw_rapid_picker(by);
            else draw_floors_picker(by, now);
        } else {
            if (btn({40, by, 300, 64}, "INIZIA RUN", ok, col::red, 28) || (ok && enter_pressed()))
                app->floors_for = dir, app->floors_rapid = false, app->floors_pick_t = now;
            if (btn({352, by + 8, 170, 48}, "RUN RAPIDA", ok, col::orange, 18))
                app->floors_for = dir, app->floors_rapid = true;
        }
        std::string why = other_run ? "C'è già una run in corso su un altro world"
                        : session  ? "Termina prima la sessione di svago"
                        : pending  ? "Il Demiurgo sta applicando le modifiche al world"
                        : world_exhausted(w, app->progress) ? "Hai fatto tutto il materiale disponibile"
                        : !pages_left ? "Teoria finita: ora le run sono di esercizi"
                                      : "";
        if (!why.empty() && app->floors_for != dir) ui::text(why, 44, by - 26, 16, col::dim);
    }
}

// Al centro in basso: la sfida al Demiurgo, una simulazione d'esame fuori dalle run con la consegna dell'elaborato (la
// partita rapida non ce l'ha: è una run sola e l'Enigmista è il suo boss finale). Si sblocca a una certa percentuale del platino; prima il Demiurgo scrive la
// prova, poi si affronta. Ritorna true se la sfida è appena cominciata
static bool draw_boss_challenge(const std::string& dir, const World& w, bool quick, bool unlocked, bool this_run,
                                bool other_run, bool session, float by, double now) {
    if (quick) return false; // la partita rapida è una run sola: l'Enigmista è il suo boss finale, non una sfida a parte
    float W = app_width();
    // Modalità debug: un interruttore accanto al tasto sblocca la sfida a qualsiasi percentuale del platino
    if (app->settings.debug && !this_run && app->floors_for != dir) {
        Rectangle sw{W / 2 + 184, by + 26, 52, 28};
        ui::text("DEBUG: ATTIVA", sw.x, by + 4, 13, col::orange, true);
        ui::toggle(sw, app->debug_demiurge);
        unlocked = unlocked || app->debug_demiurge;
    }
    auto boss_icon = [&](Rectangle b, bool dim) {
        Vector2 c{b.x + 34, b.y + b.height / 2};
        draw_demiurgo(c, 22, dim);
    };
    if (!unlocked && !this_run && app->floors_for != dir) {
        Rectangle fb{W / 2 - 170, by, 340, 64};
        btn(fb, "     SFIDA IL DEMIURGO", false, col::purple, 22);
        boss_icon(fb, true);
        if (ui::input_enabled() && CheckCollisionPointRec(GetMousePosition(), fb))
            ui::tooltip("Si sblocca all'" + ui::fmt_num(kDemiurgeUnlock * 100, 0) + "% del platino", fb.x, by - 40, col::text, 15);
    }
    if (unlocked && !this_run && app->floors_for != dir) { // nascosto mentre si scelgono i piani
        Rectangle fb{W / 2 - 170, by, 340, 64};
        bool forging = app->forge && app->forge->world_dir() == dir && app->forge->status().running;
        auto ready = detail_files(dir, now).boss;
        bool can = !other_run && !session, claude = !app->claude_version.empty();
        // Le prove reali di questo world cambiano solo se cambia il world
        static std::string real_key;
        static bool any_real = false;
        if (std::string key = dir + "#" + std::to_string(w.exercises.size()); key != real_key) real_key = key, any_real = !real_exams(w).empty();
        bool open = (can && (ready || any_real)) || (claude && !forging && !ready);
        bool pressed = btn(fb, forging ? "     SCRIVE LA PROVA..." : "     SFIDA IL DEMIURGO", open, forging ? col::purple : col::gold, 22);
        boss_icon(fb, !open);
        if (pressed) {
            std::set<std::string> done;
            for (const auto& e : load_history(dir, kHistoryExams))
                if (std::string real = e.data.value("real_exam", std::string()); !real.empty()) done.insert(real);
            std::vector<RealExam> all = real_exams(w);
            const RealExam* next = next_real_exam(all, done);
            app->challenge_exam = next ? std::optional<RealExam>(*next) : std::nullopt;
            app->challenge_real_all = int(all.size());
            app->challenge_real_left = int(std::count_if(all.begin(), all.end(), [&](const RealExam& x) { return !done.count(x.path); }));
            app->challenge_minutes = kRealExamMinutes;
            app->challenge_for = dir;
            app->challenge_t0 = now;
        }
        std::string hint;
        if (forging) {
            ai::ForgeStatus fs_ = app->forge->status();
            hint = fs_.waiting_until > 0 ? "limite di Claude: riprende " + fmt_when(fs_.waiting_until) : fs_.step;
        } else if (app->forge && app->forge->world_dir() == dir && app->forge->status().failed) {
            hint = "Errore: " + app->forge->status().error;
        } else if (ready) {
            hint = ready->title + " pronta, o una prova reale";
        } else {
            hint = "La prova la scrive il Demiurgo, o è una reale";
        }
        ui::clip_begin(int(fb.x - 200), int(by - 30), int(fb.width + 400), 24);
        ui::text_center(hint, fb.x + fb.width / 2, by - 26, 16, col::purple);
        ui::clip_end();
    }
    return false;
}

// La sfida comincia: una stanza sola, fuori dalle run
static void begin_challenge(FinalBoss boss, const World& w, double now) {
    boss.target_grade = w.exam.target_grade >= 18 ? w.exam.target_grade : 18;
    start_final_boss(app->game, app->rng() % 1000000000ull, now, boss);
    app->game.run.debug = app->settings.debug; // in modalità debug alla fine si sceglie se salvarla
    remember_run_start();
    app->has_run = true;
    go(Screen::Run);
    save_all();
}

// Sfida il Demiurgo: la prova la scrive lui (se è già pronta si comincia subito) o è una reale, dalla più recente
void draw_challenge_choice(double now) {
    const std::string dir = app->challenge_for;
    if (!app->has_world || app->world.dir != dir) {
        app->challenge_for.clear();
        return;
    }
    const World& w = app->world;
    float W = app_width(), H = float(GetScreenHeight()), cx = W / 2;
    DrawRectangle(0, 0, int(W), int(H), Fade(BLACK, 0.65f));
    ui::set_input_enabled(now - app->challenge_t0 > 0.15); // il clic che ha aperto la scelta non conta
    Rectangle a{cx - 400, H / 2 - 210, 800, 420};
    ui::panel(a);
    ui::text_center("SFIDA IL DEMIURGO", cx, a.y + 28, 34, col::gold, true);
    int target = w.exam.target_grade >= 18 ? w.exam.target_grade : 18;
    ui::text_center("Stesse regole e stesso premio: voto minimo " + std::to_string(target) + "/30, e vincere vale il platino", cx, a.y + 76, 18, col::dim);

    bool can = !(run_active() && app->game.run.world_dir != dir) && !app->profile.active_session;
    float cw = 360, cy = a.y + 122, lx = a.x + 28, rx = a.x + a.width - 28 - cw;
    // A sinistra la prova del Demiurgo
    bool forging = app->forge && app->forge->world_dir() == dir && app->forge->status().running;
    auto ready = detail_files(dir, now).boss;
    bool claude = !app->claude_version.empty();
    bool demiurge_ok = !forging && (ready ? can : claude);
    if (btn({lx, cy, cw, 72}, ready ? "PROVA DEL DEMIURGO" : "FALLA SCRIVERE", demiurge_ok, col::purple, 22)) {
        if (ready) {
            begin_challenge(*ready, w, now);
            return;
        }
        if (!app->forge || !app->forge->status().running) {
            app->forge = std::make_unique<ai::BossForge>(app->root, dir, app->settings, ai::ForgeMode::Demiurge);
            app->forge->start();
        }
        app->challenge_for.clear();
        return;
    }
    std::string left = forging ? "Il Demiurgo la sta già scrivendo: quando è pronta la trovi qui."
                     : ready ? ready->title + ", " + ui::fmt_num(ready->minutes, 0) + " min. È già pronta: si comincia subito."
                     : claude ? "Il Demiurgo scrive una prova nuova per te: ci vuole qualche minuto, poi si comincia."
                              : "Serve Claude Code per farla scrivere al Demiurgo.";
    ui::text_wrapped(left, lx + 4, cy + 86, cw - 8, 17, col::text, 5);
    // A destra quella reale
    const auto& exam = app->challenge_exam;
    if (btn({rx, cy, cw, 72}, "PROVA REALE", exam && can, col::blue, 22)) {
        begin_challenge(real_exam_boss(w, *exam, app->challenge_minutes), w, now);
        return;
    }
    std::string right;
    if (exam) {
        right = exam->label + ", " + std::to_string(exam->exercises.size()) + " esercizi. ";
        right += exam->points.empty() ? "Il compito non riporta i punti: stimati dal tempo. " : "Con i punti del compito. ";
        right += app->challenge_real_left == 0 ? "Le hai fatte tutte: si riparte dalla più recente."
                 : "Da fare " + std::to_string(app->challenge_real_left) + " su " + std::to_string(app->challenge_real_all) + ", dalla più recente.";
    } else {
        right = "In questo world non c'è una prova d'esame intera con i testi e le soluzioni.";
    }
    ui::text_wrapped(right, rx + 4, cy + 86, cw - 8, 17, col::text, 5);
    if (exam) { // quanto dura: nei compiti non c'è, la si sceglie
        float dy = cy + 168;
        double& m = app->challenge_minutes;
        ui::text("Durata", rx + 4, dy + 8, 18, col::text, true);
        char shown[16];
        std::snprintf(shown, sizeof shown, "%d:%02d h", int(m) / 60, int(m) % 60);
        ui::text_center(shown, rx + cw - 88, dy + 8, 20, col::gold, true);
        if (btn({rx + cw - 168, dy, 36, 36}, "-", m > 30, col::panel_hi, 20)) m -= 15;
        if (btn({rx + cw - 44, dy, 36, 36}, "+", m < 300, col::panel_hi, 20)) m += 15;
    }

    if (btn({cx - 100, a.y + a.height - 70, 200, 50}, "ANNULLA", true, col::panel_hi, 18) || back_pressed()) app->challenge_for.clear();
}

void draw_world_detail(double now) {
    float W = app_width(), H = float(GetScreenHeight());
    const std::string& dir = app->detail_dir;
    bool quick = is_quick_dir(dir);
    // Esc chiude prima la scelta dei piani o delle stanze, se è aperta; solo dopo si esce dal world
    bool esc = back_pressed();
    if (esc && app->floors_for == dir) app->floors_for.clear(), app->floors_rapid = false, esc = false;
    if (btn({W - 200, 36, 160, 50}, "INDIETRO", true, col::panel_hi) || esc) {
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
        draw_unreadable_world(dir, quick, now);
        return;
    }
    const World& w = app->world;
    draw_reset_and_history(dir, now);
    std::string sub = quick ? "Partita rapida" : "";
    if (!w.exam.date.empty()) { // la partita rapida ha una data obiettivo, non un esame
        int days = days_until(w.exam.date);
        sub = (quick ? "Partita rapida  ·  obiettivo: " : "Esame: ") + w.exam.date + (days >= 0 ? "  (tra " + std::to_string(days) + " giorni)" : "");
    }
    draw_title(w.name, sub);

    Platinum pl = platinum(w, app->progress);
    bool unlocked = pl.demiurge_unlocked;
    // In alto i progressi; sotto gli argomenti e il Demiurgo, che scorrono con la rotella; in fondo i tasti delle azioni
    constexpr float kProgressH = 108, kTop = 132;
    draw_progress_summary({40, kTop, W - 80, kProgressH}, w, pl, dir, now);
    float below = kTop + kProgressH + 12, bh = H - below - 112;
    draw_topics_panel({40, below, W * 0.5f - 52, bh}, w);
    bool pending = draw_demiurge_box({W * 0.5f + 12, below, W * 0.5f - 52, bh}, w, dir, now);

    float by = H - 100;
    bool this_run = run_active() && app->game.run.world_dir == dir;
    bool other_run = run_active() && !this_run;
    bool session = bool(app->profile.active_session);
    draw_run_actions(dir, w, quick, pending, this_run, other_run, session, by, now);
    if (draw_boss_challenge(dir, w, quick, unlocked, this_run, other_run, session, by, now)) return;
    if (!w.library.empty() && btn({W - 300, by, 260, 64}, "LIBRERIA", true, col::blue, 24)) {
        if (app->lib_selected >= int(w.library.size())) app->lib_selected = -1;
        go(Screen::Library);
    }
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

void draw_library(double /*now*/) {
    float W = app_width(), H = float(GetScreenHeight());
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
    ui::clip_begin(int(list.x), int(list.y + 4), int(list.width), int(list.height - 8));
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
    ui::clip_end();

    Rectangle area{list.x + list.width + 12, 70, W - list.width - 44, H - 86};
    if (app->lib_selected < 0) return;
    const LibraryFile& f = w.library[size_t(app->lib_selected)];
    std::string path = w.resolve(f.path);
    ui::clip_begin(int(area.x), 40, int(W - 380 - area.x), 26);
    ui::text(f.title, area.x, 46, 16, col::dim);
    ui::clip_end();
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
}

} // namespace sapp
