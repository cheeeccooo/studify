// Il dettaglio di un world: il platino e il Dead God, il tempo che manca, il Demiurgo (costruzione, modifiche, lacune),
// le azioni (run, sfida al Demiurgo, libreria) e la libreria del materiale.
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

// "2,3"
static std::string fmt_floors(double f) { return f < 9.95 ? ui::fmt_num(std::round(f * 10) / 10, 1) : std::to_string(int(std::lround(f))); }

// Riquadro del tempo al platino: le ore che mancano, di cosa sono fatte, quando ci si arriva al ritmo di adesso e
// quanto conviene studiare (in ore e in piani) per arrivarci prima dell'esame
static void draw_platinum_eta(Rectangle r, const World& w, const std::string& dir, double now) {
    ui::panel(r);
    float x = r.x + 24, y = r.y + 16, rw = r.width - 48;
    ui::text("TEMPO AL PLATINO", x, y + 4, 18, col::purple, true);
    // Il log si rilegge ogni tanto, non a ogni frame
    static std::map<std::string, std::pair<double, StudyRate>> cache;
    auto& c = cache[dir];
    if (c.first == 0 || now - c.first > 15) c = {now, world_study_rate(app->log_path, dir, now)};
    PlatinumEta eta = platinum_eta(w, app->progress, c.second);
    if (eta.minutes <= 0) {
        ui::text_right("ottenuto", x + rw, y - 2, 34, col::green, true);
        ui::text("Hai battuto " + std::string(w.quick ? "l'Enigmista" : "il Demiurgo") + ": il platino è tuo.", x, y + 52, 18, col::text);
        return;
    }
    ui::text_right("~" + ui::fmt_duration(eta.minutes), x + rw, y - 4, 38, col::purple, true);
    y += 46;
    // Una barra sola, un colore per parte; l'autocorrezione sta negli esercizi
    struct Part { const char* name; double minutes; Color color; std::string note; };
    const Part parts[] = {{"teoria", eta.theory, col::purple, ""},
                          {"esercizi", eta.exercises + eta.correction, col::blue, ""},
                          {"prova finale", eta.boss, col::gold, ""}};
    float bx = x;
    DrawRectangleRounded({x, y, rw, 12}, 0.5f, 6, col::panel_hi);
    for (const auto& p : parts) {
        float pw = rw * float(p.minutes / eta.minutes);
        if (pw > 0.5f) DrawRectangleRec({bx, y, pw, 12}, p.color);
        bx += pw;
    }
    y += 22;
    float lx = x;
    for (const auto& p : parts) {
        if (p.minutes <= 0) continue;
        DrawRectangleRounded({lx, y + 4, 12, 12}, 0.3f, 4, p.color);
        std::string t = p.name + std::string(" ") + ui::fmt_duration(p.minutes) + p.note;
        ui::text(t, lx + 18, y, 17, col::text);
        lx += 18 + ui::measure(t, 17).x + 28;
    }
    y += 30;
    // Sotto la legenda le frasi vanno a capo, e se non ci stanno si scorrono
    Rectangle area{r.x + 12, y - 4, r.width - 24, r.y + r.height - 8 - (y - 4)};
    static float content_h = 0;
    ui::scroll_begin(area, app->detail_scroll[2], content_h);
    float y0 = y;
    y -= app->detail_scroll[2];
    rw -= 10; // posto per la barra
    // Quando ci si arriva al ritmo di adesso
    int left = days_until_date(w.exam.date, now);
    std::string when;
    Color wc = col::text;
    if (eta.days < 0) {
        when = "Studia qualche giorno e ti dico quando ci arrivi al tuo ritmo.";
        wc = col::dim;
    } else {
        int days = int(std::ceil(eta.days));
        std::time_t t = std::time_t(now + days * 86400.0);
        char date[16];
        std::strftime(date, sizeof date, "%d/%m", std::localtime(&t));
        when = "Al tuo ritmo (" + ui::fmt_duration(eta.rate.per_day) + " al giorno) " +
               (days <= 1 ? std::string("ci arrivi entro domani") : "ci arrivi in ~" + std::to_string(days) + " giorni, il " + date);
        if (left > 0) {
            when += days <= left ? ", prima dell'esame" : ", " + std::to_string(days - left) + " giorni dopo l'esame";
            wc = days <= left ? col::green : col::red;
        }
        when += ".";
    }
    y += ui::text_wrapped(when, x, y, rw, 17, wc) + 8;
    // Il consiglio: quanto studiare al giorno, in ore e in piani, e quanti piani mancano
    std::string floors = eta.floors >= 0.5 ? "Mancano circa " + fmt_floors(eta.floors) + (eta.floors < 1.5 ? " piano" : " piani") +
                                                 " (un piano è ~" + ui::fmt_duration(eta.floor_minutes) + " con l'autocorrezione)"
                                           : "Manca meno di un piano";
    std::string advice;
    if (left > 0) {
        // Lo stesso conto dell'inflazione nel Supermarket: tutto quello che manca, diviso i giorni all'esame
        double per_day = eta.minutes / left;
        double floors_day = eta.floor_minutes > 0 ? per_day / eta.floor_minutes : 0;
        advice = ". Per arrivarci prima dell'esame: ~" + ui::fmt_duration(per_day) + " al giorno, circa " + fmt_floors(floors_day) +
                 (floors_day < 1.05 ? " piano" : " piani") + " al giorno.";
    } else if (eta.days >= 0 && eta.floor_minutes > 0) {
        double floors_day = eta.rate.per_day / eta.floor_minutes;
        advice = ". Al tuo ritmo fai circa " + fmt_floors(floors_day) + (floors_day < 1.05 ? " piano" : " piani") + " al giorno.";
    } else {
        advice = ".";
    }
    y += ui::text_wrapped(floors + advice, x, y, rw, 17, col::text) + 8;
    if (!eta.calibrated) y += ui::text_wrapped("Stima ancora grezza: la tua velocità si misura nelle prime stanze.", x, y, rw, 15, col::orange) + 4;
    content_h = y + app->detail_scroll[2] - y0 + 4;
    ui::scroll_end(area, app->detail_scroll[2], content_h);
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
    // Lo storico: valutazioni, stanze di esercizi ed esami fatti, da rivedere o togliere
    if (btn({rb.x - 190, 36, 180, 50}, "STORICO", true, col::blue, 18)) {
        app->history.dirty = true;
        app->history.selected = -1;
        go(Screen::History);
    }
}

// Il riquadro del platino e del Dead God: le barre, a che pagina si è, gli argomenti (clic per segnarli come studiati
// o valutare le conoscenze). Scorre con la rotella
static void draw_progress_panel(Rectangle left, const World& w, const Platinum& pl, bool quick, bool unlocked) {
    ui::panel(left);
    static float left_h = 0; // altezza del contenuto, misurata nel frame precedente
    Rectangle larea{left.x + 12, left.y + 10, left.width - 24, left.height - 20};
    ui::scroll_begin(larea, app->detail_scroll[0], left_h);
    float x = left.x + 24, y = left.y + 20 - app->detail_scroll[0];
    int total = int(w.pages.size()), done = pl.pages_done, next_page = next_theory_page(w, app->progress);
    std::string boss = quick ? "l'Enigmista" : "il Demiurgo";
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
    std::string goal = quick ? "teoria e set essenziale, poi l'Enigmista"
                                   : "all'" + ui::fmt_num(kDemiurgeUnlock * 100, 0) + "% si sblocca la sfida al Demiurgo";
    ui::text(pl.platinum ? "ottenuto" : unlocked ? boss + " ti aspetta" : goal, x + 112, y + 6, 15,
             pl.platinum ? col::green : col::dim);
    ui::text_right(ui::fmt_num(pp * 100, 1) + "%", x + bw, y, 22, col::purple, true);
    y += 32;
    ui::progress_bar({x, y, bw, 13}, pp, col::purple);
    y += 22;
    line("Lezioni", pl.plat_pages_done, pl.plat_pages_total, col::purple);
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
    if (pl.topics_total) line("Diamanti", pl.diamonds, pl.topics_total, col::gold);
    y += 10;
    if (total && next_page < total) {
        const Page& next = page_at(next_page);
        std::string where = next.source.rfind("cartaceo:", 0) == 0 ? "«" + next.source.substr(9) + "» (sul libro)"
                                                                   : fs::path(next.source).stem().string();
        ui::text(ui::ellipsize("pagine " + std::to_string(done) + " / " + std::to_string(total) + "   ·   prossima: p. " +
                                   std::to_string(next.page) + " di " + where,
                               bw, 17),
                 x, y, 17, col::dim);
    }
    y += 36;
    // Argomenti: clic per segnarli come già studiati o valutare le conoscenze
    for (const auto& tp : topic_progress(w, app->progress)) {
        if (y + 28 > larea.y && y < larea.y + larea.height) draw_topic_row({x, y, bw, 28}, tp);
        y += 28;
    }
    left_h = y + app->detail_scroll[0] - larea.y + 6;
    ui::scroll_end(larea, app->detail_scroll[0], left_h);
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
    if (back_pressed()) app->floors_for.clear();
}

// In basso a sinistra: riprendere la run in corso o cominciarne una (nella partita rapida GIOCA, o RIPRENDI quella
// salvata al checkpoint), con il motivo se non si può
static void draw_run_actions(const std::string& dir, const World& w, bool quick, bool pending, bool this_run, bool other_run, bool session,
                             float by, double now) {
    bool pages_left = next_theory_page(w, app->progress) < int(w.pages.size());
    bool parked = detail_files(dir, now).parked;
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
        bool ok = !other_run && !session && !pending && !world_exhausted(w, app->progress);
        if (app->floors_for == dir && ok) {
            draw_floors_picker(by, now);
        } else {
            if (btn({40, by, 300, 64}, "INIZIA RUN", ok, col::red, 28) || (ok && enter_pressed()))
                app->floors_for = dir, app->floors_pick_t = now;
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

// Al centro in basso: la sfida al Demiurgo (o, nella partita rapida, all'Enigmista), una simulazione d'esame fuori
// dalle run con la consegna dell'elaborato. Si sblocca a una certa percentuale del platino; prima il Demiurgo scrive la
// prova, poi si affronta. Ritorna true se la sfida è appena cominciata
static bool draw_boss_challenge(const std::string& dir, const World& w, const Platinum& pl, bool quick, bool unlocked, bool this_run,
                                bool other_run, bool session, float by, double now) {
    float W = app_width();
    auto boss_icon = [&](Rectangle b, bool dim) {
        Vector2 c{b.x + 34, b.y + b.height / 2};
        if (quick) draw_enigmista({c.x, c.y + 2}, 20, dim);
        else draw_demiurgo(c, 22, dim);
    };
    if (!unlocked && !quick && !this_run && app->floors_for != dir) {
        Rectangle fb{W / 2 - 170, by, 340, 64};
        btn(fb, "     SFIDA IL DEMIURGO", false, col::purple, 22);
        boss_icon(fb, true);
        ui::text_center("Si sblocca all'" + ui::fmt_num(kDemiurgeUnlock * 100, 0) + "% del platino (ora " +
                            ui::fmt_num(pl.platinum_progress() * 100, 0) + "%)",
                        fb.x + fb.width / 2, by - 26, 16, col::dim);
    }
    if (unlocked && !this_run && app->floors_for != dir) { // nascosto mentre si scelgono i piani
        Rectangle fb{W / 2 - 170, by, 340, 64};
        std::string who = quick ? "L'ENIGMISTA" : "IL DEMIURGO";
        bool forging = app->forge && app->forge->world_dir() == dir && app->forge->status().running;
        auto ready = detail_files(dir, now).boss;
        if (forging) {
            ai::ForgeStatus fs_ = app->forge->status();
            btn(fb, "     SCRIVE LA PROVA...", false, col::purple, 22);
            boss_icon(fb, true);
            std::string step = fs_.waiting_until > 0 ? "limite di Claude: riprende " + fmt_when(fs_.waiting_until) : fs_.step;
            ui::text_center(step, fb.x + fb.width / 2, by - 26, 16, col::purple);
        } else if (ready) {
            bool can = !other_run && !session;
            bool go_now = btn(fb, "     SFIDA " + who, can, quick ? col::green : col::gold, 22);
            boss_icon(fb, !can);
            if (go_now) {
                FinalBoss boss = *ready;
                boss.target_grade = w.exam.target_grade >= 18 ? w.exam.target_grade : 18;
                start_final_boss(app->game, app->rng() % 1000000000ull, now, boss);
                remember_run_start();
                app->has_run = true;
                go(Screen::Run);
                save_all();
                return true;
            }
            ui::text_center(ready->title + "  ·  " + ui::fmt_num(ready->minutes, 0) + " min", fb.x + fb.width / 2, by - 26, 16,
                            col::purple);
        } else {
            bool claude = !app->claude_version.empty();
            bool evoke = btn(fb, "     SFIDA " + who, claude, quick ? col::green : col::gold, 22);
            boss_icon(fb, !claude);
            if (evoke) { // prima il Demiurgo scrive la sua prova
                if (!app->forge || !app->forge->status().running) {
                    app->forge = std::make_unique<ai::BossForge>(app->root, dir, app->settings,
                                                                 quick ? ai::ForgeMode::Enigmista : ai::ForgeMode::Demiurge);
                    app->forge->start();
                }
            }
            std::string hint = app->forge && app->forge->world_dir() == dir && app->forge->status().failed
                                   ? "Errore: " + app->forge->status().error
                                   : quick ? "Prima l'Enigmista scrive i suoi enigmi, poi si comincia"
                                                 : "Prima il Demiurgo scrive la sua prova d'esame, poi si comincia";
            ui::clip_begin(int(fb.x - 200), int(by - 30), int(fb.width + 400), 24);
            ui::text_center(hint, fb.x + fb.width / 2, by - 26, 16, col::purple);
            ui::clip_end();
        }
    }
    return false;
}

void draw_world_detail(double now) {
    float W = app_width(), H = float(GetScreenHeight());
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
        draw_unreadable_world(dir, quick, now);
        return;
    }
    const World& w = app->world;
    draw_reset_and_history(dir, now);
    std::string sub = quick ? "Partita rapida" : "";
    if (!quick && !w.exam.date.empty()) {
        int days = days_until(w.exam.date);
        sub = "Esame: " + w.exam.date + (days >= 0 ? "  (tra " + std::to_string(days) + " giorni)" : "");
    }
    draw_title(w.name, sub);

    Platinum pl = platinum(w, app->progress);
    bool unlocked = pl.demiurge_unlocked || (quick && world_exhausted(w, app->progress));
    // I due riquadri a sinistra e a destra scorrono con la rotella; sotto restano le scritte e i tasti delle azioni
    draw_progress_panel({40, 140, W * 0.5f - 52, H - 280}, w, pl, quick, unlocked);
    constexpr float kEtaH = 196;
    draw_platinum_eta({W * 0.5f + 12, 140, W * 0.5f - 52, kEtaH}, w, dir, now);
    bool pending = draw_demiurge_box({W * 0.5f + 12, 140 + kEtaH + 14, W * 0.5f - 52, H - 280 - kEtaH - 14}, w, dir, now);

    float by = H - 100;
    bool this_run = run_active() && app->game.run.world_dir == dir;
    bool other_run = run_active() && !this_run;
    bool session = bool(app->profile.active_session);
    draw_run_actions(dir, w, quick, pending, this_run, other_run, session, by, now);
    if (draw_boss_challenge(dir, w, pl, quick, unlocked, this_run, other_run, session, by, now)) return;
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
