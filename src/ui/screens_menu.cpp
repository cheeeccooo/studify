// Schermate fuori dalla run: menu di start, worlds, creazione di un world, partita rapida, settings, supermarket.
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <map>
#include <ctime>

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

// Riquadro che scorre con la rotella: ritaglia il contenuto e, se non ci sta, disegna la barra sul bordo destro
void scroll_begin(Rectangle area, float& scroll, float content_h) {
    if (ui::input_enabled() && CheckCollisionPointRec(GetMousePosition(), area)) scroll -= GetMouseWheelMove() * 40;
    scroll = std::clamp(scroll, 0.f, std::max(0.f, content_h - area.height));
    ui::clip_begin(int(area.x), int(area.y), int(area.width), int(area.height));
}

void scroll_end(Rectangle area, float& scroll, float content_h) {
    ui::clip_end();
    ui::scrollbar({area.x + area.width - 2, area.y, 5, area.height}, scroll, content_h, area.height);
}

void draw_back(float W) {
    if (btn({W - 200, 36, 160, 50}, "INDIETRO", true, col::panel_hi) || back_pressed()) go(Screen::Start);
}

// Pannello del profilo: cronometro totale, valute, sessione di svago aperta.
void draw_profile_panel(Rectangle r, double now) {
    ui::panel(r);
    float x = r.x + 24, y = r.y + 20;
    ui::text("Cronometro totale", x, y, 20, col::dim);
    ui::clock(ui::fmt_time(app->profile.total_study_seconds), x, y + 26, 52, col::text);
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
    ui::clock(ui::fmt_time(now - session->start), s.x + 20, s.y + 46, 40, col::blue);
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
    ui::clip_begin(0, int(top), int(W), int(H - top));
    float y = top - app->scroll;
    double now = now_s();
    std::string to_delete, to_delete_name; // si elimina dopo il ciclo: la lista punta dentro app->worlds
    for (const WorldEntry* wp : list) {
        const WorldEntry& w = *wp;
        Rectangle r{40, y, W - 80, card_h};
        // x in alto a destra: il primo clic chiede conferma, il secondo elimina
        bool confirming = app->confirm_dir == w.dir && now < app->confirm_until;
        Rectangle xr = confirming ? Rectangle{r.x + r.width - 238, r.y + 10, 228, 36} : Rectangle{r.x + r.width - 46, r.y + 10, 36, 36};
        // MODIFICA accanto alla x: le impostazioni del world (esame, materiale da aggiungere)
        bool editable = !w.quick && w.built && !confirming;
        Rectangle er{r.x + r.width - 176, r.y + 10, 120, 36};
        bool mouse_in = ui::input_enabled() && GetMousePosition().y > top;
        bool hover_x = mouse_in && CheckCollisionPointRec(GetMousePosition(), xr);
        bool hover_e = editable && mouse_in && CheckCollisionPointRec(GetMousePosition(), er);
        bool hover = mouse_in && CheckCollisionPointRec(GetMousePosition(), r) && !hover_x && !hover_e;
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
        if (editable && btn(er, "MODIFICA", true, col::panel_hi, 16)) {
            app->edit = WorldEditForm{};
            app->detail_dir = w.dir;
            go(Screen::WorldEdit);
        }
        float rx = r.x + r.width - (confirming ? 252 : editable ? 190 : 60); // margine destro libero dai tasti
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
            ui::text(info, r.x + 24, r.y + 56, 18, c);
            float pct = float(ai::build_progress(s));
            ui::progress_bar({r.x + 24, r.y + 86, r.width - 300, 12}, pct, s.failed ? col::red : col::purple);
            ui::text_right("costruito al " + ui::fmt_num(pct * 100, 0) + "%", r.x + r.width - 24, r.y + 80, 18, col::text, true);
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
    ui::clip_end();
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
                                ai::Phase::Transcribe, ai::Phase::Shape, ai::Phase::Verify,  ai::Phase::Assemble};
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

namespace {

// "40 min", "1 h 20 min", "12 h"
std::string fmt_duration(double minutes) {
    if (minutes < 55) return std::to_string(std::max(5, int(std::lround(minutes / 5)) * 5)) + " min";
    if (minutes >= 600) return std::to_string(int(std::lround(minutes / 60))) + " h";
    int tens = int(std::lround(minutes / 10)); // a 10 minuti
    return std::to_string(tens / 6) + " h" + (tens % 6 ? " " + std::to_string(tens % 6 * 10) + " min" : "");
}

// "2,3"
std::string fmt_floors(double f) { return f < 9.95 ? ui::fmt_num(std::round(f * 10) / 10, 1) : std::to_string(int(std::lround(f))); }

// Riquadro del tempo al platino: le ore che mancano, di cosa sono fatte, quando ci si arriva al ritmo di adesso e
// quanto conviene studiare (in ore e in piani) per arrivarci prima dell'esame
void draw_platinum_eta(Rectangle r, const World& w, const std::string& dir, double now) {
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
    ui::text_right("~" + fmt_duration(eta.minutes), x + rw, y - 4, 38, col::purple, true);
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
        std::string t = p.name + std::string(" ") + fmt_duration(p.minutes) + p.note;
        ui::text(t, lx + 18, y, 17, col::text);
        lx += 18 + ui::measure(t, 17).x + 28;
    }
    y += 30;
    // Sotto la legenda le frasi vanno a capo, e se non ci stanno si scorrono
    Rectangle area{r.x + 12, y - 4, r.width - 24, r.y + r.height - 8 - (y - 4)};
    static float content_h = 0;
    scroll_begin(area, app->detail_scroll[2], content_h);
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
        when = "Al tuo ritmo (" + fmt_duration(eta.rate.per_day) + " al giorno" + (eta.rate.per_world ? "" : " in tutto") + ") " +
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
                                                 " (un piano è ~" + fmt_duration(eta.floor_minutes) + " con l'autocorrezione)"
                                           : "Manca meno di un piano";
    std::string advice;
    if (left > 0) {
        // Lo stesso conto dell'inflazione nel Supermarket: tutto quello che manca, diviso i giorni all'esame
        double per_day = eta.minutes / left;
        double floors_day = eta.floor_minutes > 0 ? per_day / eta.floor_minutes : 0;
        advice = ". Per arrivarci prima dell'esame: ~" + fmt_duration(per_day) + " al giorno, circa " + fmt_floors(floors_day) +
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
    scroll_end(area, app->detail_scroll[2], content_h);
}

} // namespace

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
        // Lo storico: valutazioni, stanze di esercizi ed esami fatti, da rivedere o togliere
        if (btn({rb.x - 190, 36, 180, 50}, "STORICO", true, col::blue, 18)) {
            app->history.dirty = true;
            app->history.selected = -1;
            go(Screen::History);
        }
    }
    std::string sub = quick ? "Partita rapida" : "";
    if (!quick && !w.exam.date.empty()) {
        int days = days_until(w.exam.date);
        sub = "Esame: " + w.exam.date + (days >= 0 ? "  (tra " + std::to_string(days) + " giorni)" : "");
    }
    draw_title(w.name, sub);

    // Platinamento. I due riquadri scorrono con la rotella; sotto restano le scritte e i tasti delle azioni.
    Rectangle left{40, 140, W * 0.5f - 52, H - 280};
    ui::panel(left);
    static float left_h = 0, right_h = 0; // altezza del contenuto, misurata nel frame precedente
    Rectangle larea{left.x + 12, left.y + 10, left.width - 24, left.height - 20};
    scroll_begin(larea, app->detail_scroll[0], left_h);
    float x = left.x + 24, y = left.y + 20 - app->detail_scroll[0];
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
    std::string goal = quick_world ? "teoria e set essenziale, poi l'Enigmista"
                                   : "all'" + ui::fmt_num(kDemiurgeUnlock * 100, 0) + "% si sblocca la sfida al Demiurgo";
    ui::text(pl.platinum ? "ottenuto" : unlocked ? boss + " ti aspetta" : goal, x + 112, y + 6, 15,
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
    if (pl.topics_total) line("Valutazioni con diamante", pl.diamonds, pl.topics_total, col::gold);
    y += 10;
    if (total) {
        const Page& next = page_at(done);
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
    scroll_end(larea, app->detail_scroll[0], left_h);

    // Tempo al platino, nel suo riquadro
    constexpr float kEtaH = 196;
    draw_platinum_eta({W * 0.5f + 12, 140, W * 0.5f - 52, kEtaH}, w, dir, now);

    // Il Demiurgo
    Rectangle right{W * 0.5f + 12, 140 + kEtaH + 14, W * 0.5f - 52, H - 280 - kEtaH - 14};
    ui::panel(right);
    x = right.x + 24;
    y = right.y + 20;
    float rw = right.width - 48;
    std::string forge_line; // a che punto è la scrittura degli esercizi per le lacune (o l'aggiornamento del world)
    Color forge_color = col::purple;
    // Modifiche dalle impostazioni del world: il Demiurgo le sta applicando
    auto pending = w.by_demiurge ? ai::pending_update(dir) : std::nullopt;
    if (pending) {
        Rectangle gb{right.x + right.width - 196, right.y + 14, 180, 36};
        ai::Status ds = demiurge_status(dir);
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
    ui::text(ui::ellipsize(head, !w.by_demiurge ? rw : pending && !demiurge_status(dir).running ? rw - 390 : rw - 196, 24, true), x, y, 24,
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
        scroll_begin(rarea, app->detail_scroll[1], right_h);
        right_h = ui::text_wrapped(w.report, x, y - app->detail_scroll[1], rw, 17, col::text) + 12;
        scroll_end(rarea, app->detail_scroll[1], right_h);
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
        bool ok = !other_run && !session && !pending && !world_exhausted(w, app->progress);
        if (app->floors_for == dir && ok) {
            // Quanti piani: li sceglie il giocatore (circa 5 stanze e un boss ciascuno). La scelta si colora
            // da facile (verde) a estremo (rosso), poi START.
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
    // La sfida al Demiurgo (o, nella partita rapida, all'Enigmista): una simulazione d'esame fuori dalle run, con la
    // consegna dell'elaborato. Si sblocca a una certa percentuale del platino; il Demiurgo scrive la prova, poi si affronta
    auto boss_icon = [&](Rectangle b, bool dim) {
        Vector2 c{b.x + 34, b.y + b.height / 2};
        if (quick_world) draw_enigmista({c.x, c.y + 2}, 20, dim);
        else draw_demiurgo(c, 22, dim);
    };
    if (!unlocked && !quick_world && !this_run && app->floors_for != dir) {
        Rectangle fb{W / 2 - 170, by, 340, 64};
        btn(fb, "     SFIDA IL DEMIURGO", false, col::purple, 22);
        boss_icon(fb, true);
        ui::text_center("Si sblocca all'" + ui::fmt_num(kDemiurgeUnlock * 100, 0) + "% del platino (ora " +
                            ui::fmt_num(pl.platinum_progress() * 100, 0) + "%)",
                        fb.x + fb.width / 2, by - 26, 16, col::dim);
    }
    if (unlocked && !this_run && app->floors_for != dir) { // nascosto mentre si scelgono i piani
        Rectangle fb{W / 2 - 170, by, 340, 64};
        std::string who = quick_world ? "L'ENIGMISTA" : "IL DEMIURGO";
        bool forging = app->forge && app->forge->world_dir() == dir && app->forge->status().running;
        auto ready = ai::load_final_boss(dir);
        if (forging) {
            ai::ForgeStatus fs_ = app->forge->status();
            btn(fb, "     SCRIVE LA PROVA...", false, col::purple, 22);
            boss_icon(fb, true);
            std::string step = fs_.waiting_until > 0 ? "limite di Claude: riprende " + fmt_when(fs_.waiting_until) : fs_.step;
            ui::text_center(step, fb.x + fb.width / 2, by - 26, 16, col::purple);
        } else if (ready) {
            bool can = !other_run && !session;
            bool go_now = btn(fb, "     SFIDA " + who, can, quick_world ? col::green : col::gold, 22);
            boss_icon(fb, !can);
            if (go_now) {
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
            bool evoke = btn(fb, "     SFIDA " + who, claude, quick_world ? col::green : col::gold, 22);
            boss_icon(fb, !claude);
            if (evoke) { // prima il Demiurgo scrive la sua prova
                if (!app->forge || !app->forge->status().running) {
                    app->forge = std::make_unique<ai::BossForge>(app->root, dir, app->settings,
                                                                 quick_world ? ai::ForgeMode::Enigmista : ai::ForgeMode::Demiurge);
                    app->forge->start();
                }
            }
            std::string hint = app->forge && app->forge->world_dir() == dir && app->forge->status().failed
                                   ? "Errore: " + app->forge->status().error
                                   : quick_world ? "Prima l'Enigmista scrive i suoi enigmi, poi si comincia"
                                                 : "Prima il Demiurgo scrive la sua prova d'esame, poi si comincia";
            ui::clip_begin(int(fb.x - 200), int(by - 30), int(fb.width + 400), 24);
            ui::text_center(hint, fb.x + fb.width / 2, by - 26, 16, col::purple);
            ui::clip_end();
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
        app->picker_cancel = picker_open();
        app->picker = std::async(std::launch::async, [c = app->picker_cancel] { return proc::pick_paths(true, false, c.get()); });
    }
    if (btn({fx + tw + 134, y + 3, 118, 44}, "File...", !picking, col::blue, 17)) {
        app->picker_folder = false;
        app->picker_cancel = picker_open();
        app->picker = std::async(std::launch::async, [c = app->picker_cancel] { return proc::pick_paths(false, false, c.get()); });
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

// ---------------------------------------------------------------- impostazioni di un world

static std::string trimmed(std::string t) {
    while (!t.empty() && std::isspace(static_cast<unsigned char>(t.back()))) t.pop_back();
    size_t i = 0;
    while (i < t.size() && std::isspace(static_cast<unsigned char>(t[i]))) ++i;
    return t.substr(i);
}

static bool valid_date(const std::string& t) {
    int y, m, d;
    return t.size() == 10 && std::sscanf(t.c_str(), "%4d-%2d-%2d", &y, &m, &d) == 3 && y >= 2000 && m >= 1 && m <= 12 && d >= 1 && d <= 31;
}

void draw_world_edit(double now) {
    float W = float(GetScreenWidth()), H = float(GetScreenHeight());
    const std::string dir = app->detail_dir;
    WorldEditForm& f = app->edit;
    if (btn({W - 200, 36, 160, 50}, "INDIETRO", true, col::panel_hi) || back_pressed()) {
        app->edit = WorldEditForm{};
        go(Screen::Worlds);
        return;
    }
    auto meta = ai::load_meta(dir);
    if (!meta) {
        draw_title("MODIFICA WORLD", world_name(dir));
        ui::text("Questo world è scritto a mano: si modifica nel suo world.json.", 44, 160, 20, col::orange);
        return;
    }
    if (f.dir != dir) { // si apre: i campi partono da com'è adesso
        f = WorldEditForm{};
        f.dir = dir;
        f.name.text = meta->name;
        f.exam_date.text = meta->exam_date;
        f.exam_type.text = meta->exam_type;
        f.target_grade.text = meta->target_grade ? std::to_string(meta->target_grade) : "";
        f.cfu.text = meta->cfu ? std::to_string(meta->cfu) : "";
    }
    draw_title("MODIFICA WORLD", meta->name);

    // Materiale da aggiungere: trascinato sulla finestra o scelto con i tasti
    auto add = [&](const std::string& path) {
        std::string abs = fs::absolute(path).string();
        if (std::find(f.material.begin(), f.material.end(), abs) == f.material.end()) f.material.push_back(abs);
    };
    if (IsFileDropped()) {
        FilePathList dropped = LoadDroppedFiles();
        for (unsigned i = 0; i < dropped.count; ++i) add(dropped.paths[i]);
        UnloadDroppedFiles(dropped);
    }
    bool picking = app->picker.valid();
    if (picking && app->picker.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
        for (const auto& path : app->picker.get()) add(path);

    float x = 40, lw = 300, fx = x + lw, fw = std::min(700.f, W - fx - 60), y = 140, row = 72;
    auto label = [&](const std::string& l, const std::string& hint) {
        ui::text(l, x, y + 6, 22, col::text, true);
        if (!hint.empty()) ui::text(hint, x, y + 34, 15, col::dim);
    };
    label("Materia", "il nome che vedi nell'app");
    ui::text_field({fx, y, fw, 50}, f.name, "Nome della materia");
    y += row;
    label("Data dell'esame", "AAAA-MM-GG");
    ui::text_field({fx, y, 220, 50}, f.exam_date, "2027-01-20");
    if (!f.exam_date.text.empty() && !valid_date(trimmed(f.exam_date.text))) ui::text("scrivila come AAAA-MM-GG", fx + 236, y + 14, 17, col::orange);
    else if (int days = days_until(trimmed(f.exam_date.text)); days >= 0) ui::text("tra " + std::to_string(days) + " giorni", fx + 236, y + 14, 17, col::dim);
    y += row;
    label("Tipo d'esame", "decide cosa conta nel set essenziale");
    ui::text_field({fx, y, 300, 50}, f.exam_type, "scritto, orale, scritto e orale");
    y += row;
    label("Voto obiettivo", "da 18 a 30");
    ui::text_field({fx, y, 120, 50}, f.target_grade, "27");
    ui::text("CFU", fx + 160, y + 12, 22, col::text, true);
    ui::text_field({fx + 220, y, 120, 50}, f.cfu, "9");
    y += row;
    label("Aggiungi materiale", "trascina qui file o cartelle");
    if (btn({fx, y + 3, 130, 44}, "Cartella...", !picking, col::blue, 17)) {
        app->picker_folder = true;
        app->picker_cancel = picker_open();
        app->picker = std::async(std::launch::async, [c = app->picker_cancel] { return proc::pick_paths(true, false, c.get()); });
    }
    if (btn({fx + 140, y + 3, 130, 44}, "File...", !picking, col::blue, 17)) {
        app->picker_folder = false;
        app->picker_cancel = picker_open();
        app->picker = std::async(std::launch::async, [c = app->picker_cancel] { return proc::pick_paths(false, false, c.get()); });
    }
    if (picking) ui::text("Scegli nella finestra che si è aperta...", fx + 290, y + 14, 16, col::dim);
    else if (f.material.empty()) ui::text("libri, dispense, esami, soluzioni, foto di pagine di carta", fx + 290, y + 14, 16, col::dim);
    y += 58;
    // Elenco di ciò che si aggiunge, con la x per toglierlo
    int shown = 0, remove = -1;
    float list_bottom = H - 210;
    for (size_t i = 0; i < f.material.size(); ++i) {
        if (y + 30 > list_bottom) {
            ui::text("e altri " + std::to_string(f.material.size() - i), fx + 4, y + 4, 16, col::dim);
            y += 30;
            break;
        }
        bool folder = fs::is_directory(f.material[i]);
        std::string what = (folder ? "cartella  " : "") + f.material[i];
        ui::text(ui::ellipsize(what, fw - 50, 16), fx + 4, y + 4, 16, folder ? col::gold : col::green);
        if (btn({fx + fw - 34, y, 30, 26}, "x", true, col::panel_hi, 16)) remove = int(i);
        y += 30;
        shown++;
    }
    if (remove >= 0) f.material.erase(f.material.begin() + remove);

    auto pending = ai::pending_update(dir);
    bool busy = pending || (app->demiurge && app->demiurge->status().running) || ai::busy_elsewhere(dir) ||
                (app->forge && app->forge->status().running); // anche gli esercizi per le lacune scrivono world.json
    float by = H - 100;
    std::string info = pending ? "Il Demiurgo sta ancora applicando le modifiche precedenti: segui il lavoro nel world."
                               : "Nome ed esame valgono subito. Se cambi l'esame o aggiungi materiale, il Demiurgo fa un nuovo controllo "
                                 "generale: integra i file nuovi (argomenti, capacità, esercizi) senza toccare ciò che c'è e i tuoi "
                                 "progressi, poi rifà la verifica del world (set essenziale, lacune, consigli) in base all'esame.";
    ui::text_wrapped(info, 40, by - 74, W - 80, 16, pending ? col::orange : col::dim, 3);
    if (btn({40, by, 380, 64}, "CONFERMA MODIFICHE", !pending, col::purple, 24)) {
        std::string name = trimmed(f.name.text), date = trimmed(f.exam_date.text), type = trimmed(f.exam_type.text);
        std::string grade_s = trimmed(f.target_grade.text), cfu_s = trimmed(f.cfu.text);
        int grade = std::atoi(grade_s.c_str()), cfu = std::atoi(cfu_s.c_str());
        bool exam_changed = date != meta->exam_date || type != meta->exam_type || grade != meta->target_grade || cfu != meta->cfu;
        bool material = !f.material.empty();
        bool needs_demiurge = exam_changed || material;
        bool this_run = run_active() && app->game.run.world_dir == dir;
        f.error.clear();
        if (name.empty()) f.error = "Il nome non può essere vuoto";
        else if (!date.empty() && !valid_date(date)) f.error = "Data non valida: scrivila come AAAA-MM-GG";
        else if (!grade_s.empty() && (grade < 18 || grade > 30)) f.error = "Il voto obiettivo va da 18 a 30";
        else if (!cfu_s.empty() && (cfu < 1 || cfu > 30)) f.error = "CFU non validi";
        else if (!exam_changed && !material && name == meta->name) f.error = "Nessuna modifica";
        else if (needs_demiurge && app->claude_version.empty()) f.error = "Claude Code non trovato: serve al Demiurgo (Settings)";
        else if (material && this_run) f.error = "C'è una run in corso su questo world: finiscila o abbandonala prima di aggiungere materiale";
        else if (needs_demiurge && busy)
            f.error = app->demiurge && app->demiurge->world_dir() != dir ? "Il Demiurgo sta costruendo un altro world: aspetta che finisca"
                                                                          : "Il Demiurgo sta già lavorando su questo world";
        if (f.error.empty()) {
            meta->name = name;
            meta->exam_date = date;
            meta->exam_type = type;
            meta->target_grade = grade;
            meta->cfu = cfu;
            if (needs_demiurge) {
                ai::WorldUpdate u;
                for (const auto& old : meta->updates) u.round = std::max(u.round, old.round);
                u.round++;
                u.material = f.material;
                u.at = now;
                meta->updates.push_back(u);
            }
            if (app->has_world && app->world.dir == dir) save_all(); // i progressi, prima di ricaricare il world
            if (ai::save_meta(dir, *meta, &f.error)) {
                append_log(app->log_path, now, "world_edited", {{"dir", dir}, {"exam_changed", exam_changed}, {"material", f.material.size()}});
                app->world_cache.erase(dir);
                if (app->has_world && app->world.dir == dir) app->has_world = false, open_world(dir);
                refresh_worlds(true);
                refresh_inflation();
                if (needs_demiurge) start_demiurge(dir);
                show_toast(needs_demiurge ? "Il Demiurgo applica le modifiche: lo vedi lavorare qui" : "Modifiche salvate", 5);
                app->edit = WorldEditForm{};
                go(Screen::WorldDetail);
                return;
            }
        }
    }
    if (!f.error.empty()) ui::text(f.error, 440, by + 22, 18, col::red);
    (void)shown;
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
    ui::clip_begin(0, int(top), int(W), int(H - top));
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
    // Solo il contatore delle run perse (doppio clic): tutto il resto del profilo resta com'è
    if (s.debug) {
        bool confirming = app->confirm_dir == "runs_lost" && now_s() < app->confirm_until;
        std::string text = confirming ? "SICURO?" : "AZZERA RUN PERSE (" + std::to_string(app->profile.runs_lost) + ")";
        if (btn({cx + 346, y, 280, 44}, text, app->profile.runs_lost > 0, confirming ? col::red : col::panel_hi, 17)) {
            if (confirming) {
                app->profile.runs_lost = 0;
                app->confirm_dir.clear();
                save_all();
                show_toast("Contatore delle run perse azzerato", 3);
            } else {
                app->confirm_dir = "runs_lost";
                app->confirm_until = now_s() + 3;
            }
        }
    }
    y += row;
    label("Inflazione automatica", "il prezzo dello svago segue quanto sei in ritardo sull'esame");
    if (ui::toggle({cx, y + 4, 64, 34}, s.auto_rate)) {
        save_settings_now();
        refresh_inflation();
        save_all();
    }
    y += row;
    label("Ore da sveglio", "al giorno: il tempo che lo studio si divide con lo svago");
    if (btn({cx, y, 44, 44}, "-", s.awake_hours > 10, col::panel_hi)) s.awake_hours--, save_settings_now(), refresh_inflation(), save_all();
    ui::text_center(std::to_string(s.awake_hours) + " h", cx + 80, y + 8, 26, col::text, true);
    if (btn({cx + 116, y, 44, 44}, "+", s.awake_hours < 20, col::panel_hi)) s.awake_hours++, save_settings_now(), refresh_inflation(), save_all();
    y += row;
    label("Tasso di cambio", "minuti di studio per un minuto di svago");
    double& rate = app->profile.exchange_rate;
    bool manual = !s.auto_rate;
    if (btn({cx, y, 44, 44}, "-", manual && rate > kMinExchangeRate, col::panel_hi)) rate = std::max(kMinExchangeRate, rate - 0.25), save_all();
    ui::text_center(ui::fmt_num(rate, 2), cx + 80, y + 8, 26, col::text, true);
    if (btn({cx + 116, y, 44, 44}, "+", manual && rate < kMaxExchangeRate, col::panel_hi)) rate = std::min(kMaxExchangeRate, rate + 0.25), save_all();
    y += row + 10;

    ui::text("Dati", x, y, 26, col::red, true);
    y += 44;
    // Doppio clic, come l'eliminazione di un world
    label("Resetta tutto", "score, token, statistiche, progressi di ogni world, run");
    {
        bool confirming = app->confirm_dir == "reset:all" && now < app->confirm_until;
        if (btn({cx, y, confirming ? 360.f : 240.f, 44}, confirming ? "SICURO? SI RIPARTE DA ZERO" : "RESETTA TUTTO", true,
                confirming ? col::red : col::panel_hi, confirming ? 16 : 18)) {
            if (confirming) {
                app->confirm_dir.clear();
                app->confirm_until = 0;
                std::string error;
                if (reset_everything(&error)) show_toast("Tutto azzerato. Copia di sicurezza in save/backup", 5);
                else show_toast(error, 5);
            } else {
                app->confirm_dir = "reset:all";
                app->confirm_until = now + 3;
            }
        }
        if (confirming)
            ui::text("restano settings e materiale dei world; prima copia tutto in save/backup", cx, y + 52, 14, col::red);
    }
    content_h = y + 80 - y0 + 20;
    ui::clip_end();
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
    draw_back(W);

    // Il tasso di cambio e da dove viene: tutti i world con una data d'esame, sommati
    const Inflation& inf = app->inflation;
    bool automatic = app->settings.auto_rate && !inf.worlds.empty();
    float bh = automatic ? 162 + 26 * float(inf.worlds.size()) + (inf.unrealistic ? 24 : 0) : 92;
    Rectangle box{40, 136, W - 80, bh};
    ui::panel(box);
    float bx = box.x + 24, by = box.y + 16, bw = box.width - 48;
    double rate = app->profile.exchange_rate;
    Color rc = rate > 3 ? col::red : rate > kBaseExchangeRate + 0.05 ? col::orange : rate < kBaseExchangeRate - 0.05 ? col::green : col::text;
    ui::text("INFLAZIONE", bx, by + 4, 18, col::gold, true);
    ui::text_right("1 min di svago = " + ui::fmt_num(rate, 2) + " min di studio", bx + bw, by - 4, 30, rc, true);
    by += 40;
    if (!app->settings.auto_rate) {
        ui::text("Tasso scelto a mano nei Settings: non segue gli esami.", bx, by, 18, col::dim);
    } else if (inf.worlds.empty()) {
        ui::text("Nessun world con una data d'esame: tasso neutro (" + ui::fmt_num(kBaseExchangeRate, 2) + ").", bx, by, 18, col::dim);
    } else {
        // Un world per riga: quanto manca al platino e quanto serve al giorno per arrivarci prima dell'esame
        for (const auto& w : inf.worlds) {
            ui::text(ui::ellipsize(w.world, bw * 0.4f, 18, true), bx, by, 18, col::text, true);
            ui::text("tra " + std::to_string(w.days_left) + (w.days_left == 1 ? " giorno" : " giorni"), bx + bw * 0.42f, by, 18, col::dim);
            ui::text("mancano ~" + fmt_duration(w.remaining_minutes), bx + bw * 0.58f, by, 18, col::dim);
            ui::text_right("servono " + fmt_duration(w.needed_per_day) + " al giorno", bx + bw, by, 18, col::text);
            by += 26;
        }
        DrawRectangle(int(bx), int(by + 2), int(bw), 1, col::line);
        by += 10;
        // Da dove viene il tasso: il tempo libero che resta, per il ritardo sul ritmo
        double free = inf.awake_per_day - inf.needed_per_day;
        std::string base = "Servono " + fmt_duration(inf.needed_per_day) + " di studio al giorno su " + fmt_duration(inf.awake_per_day) +
                           " da sveglio: " + (free > 0 ? "restano " + fmt_duration(free) + " di tempo libero" : "non resta tempo libero") +
                           ", base 1:" + ui::fmt_num(inf.base, 1) + ".";
        ui::text(base, bx, by, 18, col::text, true);
        by += 26;
        std::string lag = "Il tuo ritmo (ultimi 5 giorni, i più recenti pesano di più) è " +
                          (inf.actual_per_day < 1 ? std::string("0") : fmt_duration(inf.actual_per_day)) + " al giorno: " +
                          (inf.pressure > 1.02 ? "in ritardo, ×" : inf.pressure < 0.98 ? "in anticipo, ×" : "in pari, ×") +
                          ui::fmt_num(inf.pressure, 1) + ". Tasso 1:" + ui::fmt_num(rate, 1) + ".";
        ui::text(lag, bx, by, 18, col::text);
        by += 26;
        if (inf.unrealistic) {
            ui::text("Più di " + fmt_duration(0.75 * inf.awake_per_day) + " di studio al giorno non sono un programma sostenibile: "
                     "conviene rivedere il piano (meno materiale, o una data più in là).",
                     bx, by, 17, col::orange);
            by += 24;
        }
        // Qualche esempio: quanto scende il tasso studiando di più
        std::string hint = "Con più studio il tasso scende:";
        bool any = false;
        for (double m : {60.0, 120.0, 240.0, 360.0, 480.0})
            if (m > inf.actual_per_day + 5 && m < inf.needed_per_day - 5)
                hint += std::string(any ? "," : "") + " " + fmt_duration(m) + " al giorno 1:" + ui::fmt_num(rate_at_pace(inf, m), 1), any = true;
        hint += std::string(any ? ";" : "") + " in pari (" + fmt_duration(inf.needed_per_day) + ") 1:" +
                ui::fmt_num(rate_at_pace(inf, inf.needed_per_day), 1) + ".";
        ui::text(hint, bx, by, 17, rc);
    }
    if (!app->shop_error.empty()) ui::text(app->shop_error, 44, box.y + bh + 8, 20, col::red);

    float y = box.y + bh + (app->shop_error.empty() ? 16 : 40);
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
