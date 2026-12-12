// Le schermate del menu: start, l'elenco dei world e delle partite rapide, settings e supermarket. Il dettaglio di un
// world è in screens_world.cpp, i form per crearne o modificarne uno in screens_world_forms.cpp.
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <map>

#include "ai/agent.hpp"
#include "ai/process.hpp"
#include "save/save.hpp"
#include "ui/app_state.hpp"

namespace fs = std::filesystem;

namespace sapp {

// INDIETRO in alto a destra (o Esc): torna allo start
static void draw_back(float W) {
    if (btn({W - 200, 36, 160, 50}, "INDIETRO", true, col::panel_hi) || back_pressed()) go(Screen::Start);
}

// Pannello del profilo: cronometro totale, valute, sessione di svago aperta.
static void draw_profile_panel(Rectangle r, double now) {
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

// ---------------------------------------------------------------- start

void draw_start(double now) {
    float W = app_width(), H = float(GetScreenHeight());
    if (streak_party_active()) ui::set_input_enabled(false); // sotto la festa (o la scala dei traguardi) il menu non reagisce
    ui::text("STUDIFY", 60, 50, 92, col::gold, true);
    ui::text("File " + std::to_string(app->slot) + "  ·  studio roguelike  ·  " STUDIFY_VERSION, 66, 150, 22, col::dim);

    float x = 60, y = 200, w = 380, h = 54, gap = 62;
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
    if (btn({x, y, w, h}, "MONITORAGGIO", true, col::blue, 26)) go(Screen::Monitor);
    y += gap;
    if (btn({x, y, w, h}, "SETTINGS", true, col::panel_hi, 26)) go(Screen::Settings);
    y += gap;
    if (btn({x, y, w, h}, "MENU PRINCIPALE", true, col::panel_hi, 24)) app->close_slot = true; // si salva e si chiude il file

    float px = std::max(500.f, W - 480);
    draw_streak_box({px, 40, W - px - 40, 58}, now);       // i giorni di fila: un clic apre i traguardi
    draw_summary_mini({px, 110, W - px - 40, 150}, now);   // la giornata di oggi: un clic apre il riepilogo
    draw_profile_panel({px, 272, W - px - 40, 300}, now);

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
    draw_streak_party();
}

// Monitoraggio: i numeri dietro al gioco, world per world
void draw_monitor(double) {
    float W = app_width();
    draw_title("MONITORAGGIO");
    if (btn({W - 200, 36, 160, 50}, "INDIETRO", true, col::panel_hi) || back_pressed()) {
        go(Screen::Start);
        return;
    }
    struct Entry {
        const char* name;
        const char* what;
        Screen screen;
    };
    const Entry entries[] = {{"RATES", "velocità, ritmo, tasso di cambio", Screen::DebugRates},
                             {"GESTISCI RUN", "run, stanze, cestino", Screen::DebugRuns},
                             {"PROGRESSI", "pagine, esercizi, Padrone, sfida", Screen::DebugProgress}};
    float y = 150;
    for (const Entry& e : entries) {
        Rectangle r{40, y, W - 80, 96};
        ui::panel(r);
        ui::text(e.what, r.x + 330, r.y + 37, 19, col::dim);
        if (btn({r.x + 20, r.y + 20, 280, 56}, e.name, true, col::blue, 22)) go(e.screen);
        y += 112;
    }
}

// ---------------------------------------------------------------- worlds e partite rapide

// Le schede dei world (o delle partite rapide): nome, progresso, platino; x per eliminare, MODIFICA per le impostazioni
static void draw_world_cards(const std::vector<const WorldEntry*>& list, float top, float W, float H) {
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
        // MODIFICA accanto alla x: le impostazioni (nome, esame o data obiettivo, materiale da aggiungere)
        bool editable = w.built && !confirming;
        Rectangle er{r.x + r.width - 176, r.y + 10, 120, 36};
        Rectangle xpr{r.x + r.width - 306, r.y + 10, 120, 36}; // ESPORTA: lo zip con tutto dentro, in Download
        bool mouse_in = ui::input_enabled() && GetMousePosition().y > top;
        bool hover_x = mouse_in && CheckCollisionPointRec(GetMousePosition(), xr);
        bool hover_e = editable && mouse_in && (CheckCollisionPointRec(GetMousePosition(), er) || CheckCollisionPointRec(GetMousePosition(), xpr));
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
        if (editable && btn(xpr, "ESPORTA", !app->world_job.running(), col::panel_hi, 16)) export_world_async(w.dir);
        float rx = r.x + r.width - (confirming ? 252 : editable ? 320 : 60); // margine destro libero dai tasti
        ui::text(w.name, r.x + 24, r.y + 16, 30, col::text, true);
        if (w.built) {
            float pct = float(w.platinum_progress);
            std::string info = std::to_string(w.pages_total) + " pagine di teoria  ·  " + std::to_string(w.exercises) +
                               " esercizi e quesiti  ·  " + std::to_string(w.capabilities) + " capacità";
            int days = days_until(w.exam_date);
            if (days >= 0) info += (w.quick ? "  ·  obiettivo tra " : "  ·  esame tra ") + std::to_string(days) + " giorni";
            ui::text(info, r.x + 24, r.y + 56, 18, col::dim);
            ui::progress_bar({r.x + 24, r.y + 86, r.width - 300, 12}, pct, col::purple);
            ui::text_right("platino " + ui::fmt_num(pct * 100, 0) + "%  ·  dead god " + ui::fmt_num(w.dead_god_progress * 100, 0) + "%",
                           r.x + r.width - 24, r.y + 80, 18, col::text, true);
            if (w.parked) ui::text_right("salvata a un checkpoint", rx, r.y + 20, 18, col::green);
            else if (w.has_dead_god) ui::text_right("DEAD GOD", rx, r.y + 18, 22, col::gold, true);
            else if (w.has_platinum) ui::text_right("PLATINO", rx, r.y + 18, 22, col::purple, true);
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

// IMPORTA sotto il tasto per crearne uno nuovo; un .zip trascinato sulla finestra vale lo stesso
static void draw_import_button(float W, bool quick) {
    bool free = !app->world_job.running() && !app->archive_picker.valid() && app->import_zip.empty();
    float w = quick ? 340 : 300;
    if (btn({W - 180 - w, 94, w, 36}, "IMPORTA DA .ZIP", free, col::panel_hi, 16)) pick_world_archive(quick);
    if (IsFileDropped()) {
        FilePathList files = LoadDroppedFiles();
        std::string path = files.count > 0 ? files.paths[0] : "";
        UnloadDroppedFiles(files);
        if (free && fs::path(path).extension() == ".zip") import_world_archive(path, quick);
    }
}

void draw_worlds(double /*now*/) {
    float W = app_width(), H = float(GetScreenHeight());
    refresh_worlds();
    draw_title("WORLDS");
    draw_back(W);
    if (btn({W - 520, 36, 300, 50}, "+ CREA NUOVO WORLD", true, col::green, 20)) go(Screen::NewWorld);
    draw_import_button(W, false);

    std::vector<const WorldEntry*> list;
    for (const auto& w : app->worlds)
        if (!w.quick) list.push_back(&w);
    if (list.empty()) {
        ui::text_center("Nessun world, per ora.", W / 2, H / 2 - 60, 30, col::text, true);
        ui::text_center("Creane uno con il materiale del corso, o importane uno da un .zip.", W / 2, H / 2 - 14, 20, col::dim);
    } else {
        draw_world_cards(list, 140, W, H);
    }
    draw_world_archive_status(W, H);
}

void draw_quick_play(double /*now*/) {
    float W = app_width(), H = float(GetScreenHeight());
    refresh_worlds();
    draw_title("PARTITA RAPIDA");
    draw_back(W);
    if (btn({W - 560, 36, 340, 50}, "+ NUOVA PARTITA RAPIDA", true, col::orange, 20)) {
        app->form = NewWorldForm{};
        app->form.quick = true;
        go(Screen::NewWorld);
    }
    draw_import_button(W, true);
    std::vector<const WorldEntry*> list;
    for (const auto& w : app->worlds)
        if (w.quick) list.push_back(&w);
    if (list.empty()) {
        ui::text_center("Nessuna partita rapida, per ora.", W / 2, H / 2 - 60, 30, col::text, true);
        ui::text_center("Poco materiale o un capitolo solo: una run unica, con checkpoint.", W / 2, H / 2 - 14, 20, col::dim);
    } else {
        draw_world_cards(list, 140, W, H);
    }
    draw_world_archive_status(W, H);
}

// ---------------------------------------------------------------- settings

// Le righe della pagina dei settings: etichetta (e spiegazione) a sinistra, il controllo a destra, in colonna
struct SettingsRows {
    float x = 40, cx = 460, y = 0, row = 64;
    void label(const std::string& l, const std::string& hint = "") {
        ui::text(l, x, y + 4, 22, col::text, true);
        if (!hint.empty()) ui::text(hint, x, y + 32, 15, col::dim);
    }
    void section(const std::string& title, Color c) {
        ui::text(title, x, y, 26, c, true);
        y += 44;
    }
    // Un tasto che passa all'opzione dopo
    void cycle(std::string& value, std::initializer_list<const char*> options) {
        if (btn({cx, y, 200, 44}, value, true, col::panel_hi, 20)) {
            std::vector<std::string> opts(options.begin(), options.end());
            auto it = std::find(opts.begin(), opts.end(), value);
            value = (it == opts.end() || it + 1 == opts.end()) ? opts.front() : *(it + 1);
            save_settings_now();
        }
    }
    // - numero +, tra lo e hi. Ritorna true se è cambiato
    bool counter(int& value, int lo, int hi, const std::string& suffix = "") {
        bool changed = false;
        if (btn({cx, y, 44, 44}, "-", value > lo, col::panel_hi)) value--, changed = true;
        ui::text_center(std::to_string(value) + suffix, cx + 80, y + 8, 26, col::text, true);
        if (btn({cx + 116, y, 44, 44}, "+", value < hi, col::panel_hi)) value++, changed = true;
        return changed;
    }
};

static void draw_general_settings(SettingsRows& r, Settings& s) {
    float W = app_width();
    r.label("Volume");
    if (ui::slider({r.cx, r.y + 14, 300, 10}, s.volume)) {
        if (!(app->has_run && alarm_ringing(app->game.run))) SetMasterVolume(s.volume); // l'allarme resta al massimo
        save_settings_now();
    }
    r.y += r.row;
    r.label("Schermo intero");
    if (ui::toggle({r.cx, r.y + 4, 64, 34}, s.fullscreen)) {
        set_fullscreen(s.fullscreen);
        save_settings_now();
    }
    r.y += r.row;
    r.label("Claude Code", "comando o percorso completo");
    if (ui::text_field({r.cx, r.y, 300, 44}, app->claude_field, "claude", 18)) {
        s.claude_command = app->claude_field.text.empty() ? "claude" : app->claude_field.text;
        save_settings_now();
    }
    if (btn({r.cx + 316, r.y, 140, 44}, "VERIFICA", true, col::blue, 18)) {
        app->claude_version = ai::claude_version(s.claude_command);
        app->pdf_problem = ai::pdf_render_problem();
    }
    ui::text(app->claude_version.empty() ? "non trovato" : app->claude_version, r.cx + 472, r.y + 12, 18,
             app->claude_version.empty() ? col::orange : col::green);
    r.y += r.row;
    r.label("Lettura dei PDF", "pdftoppm di Poppler, usato da Claude Code");
    if (app->pdf_problem.empty()) ui::text("OK", r.cx, r.y + 8, 18, col::green);
    else r.y += ui::text_wrapped(app->pdf_problem, r.cx, r.y + 8, W - r.cx - 40, 17, col::orange, 3) - 24;
    r.y += r.row + 10;
}

static void draw_demiurge_settings(SettingsRows& r, Settings& s) {
    r.section("Il Demiurgo", col::purple);
    r.label("Orchestratore", "ragiona: libreria, programma, verifica");
    r.cycle(s.model_think, {"opus", "sonnet"});
    r.y += r.row;
    r.label("Sub-agenti", "indicizzano pagine ed esercizi");
    r.cycle(s.model_bulk, {"sonnet", "haiku", "opus"});
    r.y += r.row;
    r.label("Ricognizione", "classificano i file");
    r.cycle(s.model_fast, {"haiku", "sonnet"});
    r.y += r.row;
    r.label("Sub-agenti in parallelo");
    if (r.counter(s.parallel_jobs, 1, 16)) save_settings_now();
    r.y += r.row + 10;
}

static void draw_economy_settings(SettingsRows& r, Settings& s) {
    r.section("Economia", col::gold);
    r.label("Ore da sveglio", "al giorno");
    if (r.counter(s.awake_hours, 10, 20, " h")) save_settings_now(), refresh_inflation(), save_all();
    r.y += r.row + 10;
}

// Pranzo e cena: inizio e fine delle due finestre, a passi di mezz'ora. Ogni valore si muove solo fin dove le finestre
// restano in ordine (il pranzo prima della cena, ognuna lunga almeno mezz'ora)
static void draw_meal_settings(SettingsRows& r, Settings& s) {
    r.section("Pranzo e cena", col::blue);
    MealWindows& m = s.meals;
    auto hhmm = [](int v) {
        char buf[8];
        std::snprintf(buf, sizeof buf, "%02d:%02d", v / 60, v % 60);
        return std::string(buf);
    };
    auto window = [&](const std::string& name, int& from, int& to, int lo, int hi) {
        r.label(name, "dalle - alle");
        bool changed = false;
        float cx = r.cx;
        for (int i = 0; i < 2; ++i) {
            int& v = i == 0 ? from : to;
            int a = i == 0 ? lo : from + 30, b = i == 0 ? to - 30 : hi;
            if (btn({cx, r.y, 44, 44}, "-", v > a, col::panel_hi)) v -= 30, changed = true;
            ui::text_center(hhmm(v), cx + 90, r.y + 8, 26, col::text, true);
            if (btn({cx + 136, r.y, 44, 44}, "+", v < b, col::panel_hi)) v += 30, changed = true;
            cx += 220;
        }
        r.y += r.row;
        return changed;
    };
    bool changed = window("Pranzo", m.lunch_from, m.lunch_to, 0, m.dinner_from);
    changed |= window("Cena", m.dinner_from, m.dinner_to, m.lunch_to, 24 * 60);
    if (changed) {
        m = valid_meal_windows(m);
        app->game.meals = m;
        save_settings_now();
    }
    r.y += 10;
}

static void draw_debug_settings(SettingsRows& r) {
    r.section("Debug", col::orange);
    // Lo switch della modalità debug e, accanto, il tasto degli strumenti: spento finché la modalità non è accesa
    Settings& s = app->settings;
    r.label("Modalità debug");
    if (ui::toggle({r.cx, r.y + 5, 64, 34}, s.debug)) {
        app->game.debug = s.debug;
        save_settings_now();
    }
    if (btn({r.cx + 84, r.y, 200, 44}, "DEBUG", s.debug, col::orange, 20)) go(Screen::Debug);
    r.y += r.row + 10;
}

// Resetta tutto: doppio clic, come l'eliminazione di un world
static void draw_data_settings(SettingsRows& r, double now) {
    r.section("Dati", col::red);
    r.label("Resetta tutto");
    bool confirming = app->confirm_dir == "reset:all" && now < app->confirm_until;
    if (btn({r.cx, r.y, confirming ? 360.f : 240.f, 44}, confirming ? "SICURO? SI RIPARTE DA ZERO" : "RESETTA TUTTO", true,
            confirming ? col::red : col::panel_hi, confirming ? 16 : 18)) {
        if (confirming) {
            app->confirm_dir.clear();
            app->confirm_until = 0;
            std::string error;
            if (reset_everything(&error)) show_toast("Tutto azzerato", 5);
            else show_toast(error, 5);
        } else {
            app->confirm_dir = "reset:all";
            app->confirm_until = now + 3;
        }
    }
    if (confirming) ui::text("restano settings e materiale dei world; il resto non si recupera", r.cx, r.y + 52, 14, col::red);
    r.y += 80;
}

void draw_settings(double now) {
    float W = app_width(), H = float(GetScreenHeight());
    Settings& s = app->settings;
    draw_title("SETTINGS");
    draw_back(W);
    // La pagina scorre con la rotella se la finestra è bassa
    float top = 120;
    static float content_h = 900;
    app->scroll = std::clamp(app->scroll - GetMouseWheelMove() * 40, 0.f, std::max(0.f, content_h - (H - top)));
    ui::clip_begin(0, int(top), int(W), int(H - top));
    SettingsRows r;
    r.y = 140 - app->scroll;
    float y0 = r.y;
    draw_general_settings(r, s);
    draw_demiurge_settings(r, s);
    draw_economy_settings(r, s);
    draw_meal_settings(r, s);
    draw_debug_settings(r);
    draw_data_settings(r, now);
    content_h = r.y - y0 + 20;
    ui::clip_end();
}

// ---------------------------------------------------------------- supermarket (il meta shop)

// Da dove viene il tasso: programma per ritardo, gli esami che pesano, quanto scende studiando di più. Ritorna la y sotto
static float draw_inflation_breakdown(const Inflation& inf, double rate, Color rc, float x, float y, float w) {
    // Sotto l'ora il minuto esatto: è lo stesso numero del conto del ritardo
    auto pace = [](double minutes) { return minutes < 60 ? ui::fmt_num(minutes, 0) + " min" : ui::fmt_duration(minutes); };
    auto heading = [&](const std::string& s) {
        ui::text(s, x, y, 16, col::gold, true);
        y += 26;
    };
    // Una riga del conto: il nome, il valore e cosa vuol dire
    auto factor = [&](const std::string& name, const std::string& value, Color c, const std::string& why) {
        ui::text(name, x, y, 18, col::text, true);
        ui::text_right(value, x + 190, y, 18, c, true);
        y += std::max(26.f, ui::text_wrapped(why, x + 214, y + 1, w - 214, 17, col::dim) + 7);
    };

    heading("PERCHÉ QUESTO TASSO");
    double free = inf.awake_per_day - inf.needed_per_day;
    factor("Programma", "x " + ui::fmt_num(inf.base, 2), col::text,
           "Servono " + pace(inf.needed_per_day) + " di studio al giorno su " + pace(inf.awake_per_day) + " da sveglio: " +
               (free > 0 ? "restano " + pace(free) + " di tempo libero." : "non resta tempo libero."));
    std::string exponent = ui::fmt_num(kRateExponent, 1);
    std::string verdict = inf.pressure > 1.02 ? " Sei indietro." : inf.pressure < 0.98 ? " Sei avanti." : " Sei in pari.";
    std::string floor = " Lo studio conta gli ultimi 5 giorni, i più recenti di più; sotto i 20 min al giorno conta come 20. Quanto serve tiene conto della distrazione media.";
    factor("Ritardo", "x " + ui::fmt_num(inf.pressure, 2), col::text,
           inf.worlds.size() == 1
               ? "Quanto serve / quanto studi, elevato a " + exponent + ": (" + ui::fmt_num(inf.needed_per_day, 0) + " min / " +
                     ui::fmt_num(std::max(20.0, inf.actual_per_day), 0) + " min)^" + exponent + "." + verdict + floor
               : "Media dei ritardi dei world, pesata su quanto serve a ciascuno. Ogni world: (quanto serve / quanto studi)^" + exponent + "." + verdict + floor);
    double product = inf.base * inf.pressure;
    factor("Tasso", ui::fmt_num(rate, 2), rc,
           ui::fmt_num(inf.base, 2) + " x " + ui::fmt_num(inf.pressure, 2) + " = " + ui::fmt_num(product, 2) +
               (product > kMaxExchangeRate ? ", oltre il massimo di " + ui::fmt_num(kMaxExchangeRate, 0) + "."
                : product < kMinExchangeRate ? ", sotto il minimo di " + ui::fmt_num(kMinExchangeRate, 1) + "." : "."));
    y += 12;

    float c1 = x + w * 0.30f, c2 = x + w * 0.39f, c3 = x + w * 0.66f, c4 = x + w * 0.78f, c5 = x + w * 0.89f;
    ui::text("tra", c1, y + 1, 15, col::dim);
    ui::text("manca al platino", c2, y + 1, 15, col::dim);
    ui::text_right("serve al giorno", c3, y + 1, 15, col::dim);
    ui::text_right("studi al giorno", c4, y + 1, 15, col::dim);
    ui::text_right("ritardo", c5, y + 1, 15, col::dim);
    ui::text_right("peso", x + w, y + 1, 15, col::dim);
    heading("ESAMI");
    for (const auto& e : inf.worlds) {
        ui::text(ui::ellipsize(e.world, w * 0.28f, 18, true), x, y, 18, col::text, true);
        ui::text(std::to_string(e.days_left) + (e.days_left == 1 ? " giorno" : " giorni"), c1, y, 18, col::text);
        ui::text(ui::fmt_duration(e.effective_minutes) + (e.remaining_minutes > e.effective_minutes + 0.5 ? "  ·  " + ui::fmt_duration(e.remaining_minutes) + " con distrazione" : ""), c2, y, 18, col::text);
        ui::text_right(ui::fmt_duration(e.needed_per_day), c3, y, 18, col::text);
        ui::text_right(pace(e.actual_per_day), c4, y, 18, col::text, true);
        ui::text_right("x " + ui::fmt_num(e.pressure, 2), c5, y, 18, col::text);
        ui::text_right(ui::fmt_num(e.weight * 100, 0) + "%", x + w, y, 18, col::text);
        y += 26;
    }
    if (inf.worlds.size() > 1) {
        DrawRectangle(int(x), int(y), int(w), 1, col::line);
        y += 6;
        ui::text("Insieme", x, y, 18, col::text, true);
        ui::text_right(ui::fmt_duration(inf.needed_per_day), c3, y, 18, col::text, true);
        ui::text_right(pace(inf.actual_per_day), c4, y, 18, col::text, true);
        ui::text_right("x " + ui::fmt_num(inf.pressure, 2), c5, y, 18, col::text, true);
        y += 26;
    }
    y += 12;

    heading(inf.worlds.size() > 1 ? "SE STUDI DI PIÙ (DIVISO TRA I WORLD IN BASE AL PESO)" : "SE STUDI DI PIÙ");
    // Solo i ritmi che abbassano davvero il tasso: al massimo, un'ora in più può non cambiare niente
    float cx = x;
    auto cell = [&](const std::string& s, Color c) {
        float cw = ui::measure(s, 17).x + 36;
        if (cx > x && cx + cw > x + w) cx = x, y += 26;
        ui::text(s, cx, y, 17, c);
        cx += cw;
    };
    bool any = false;
    for (double m : {60.0, 120.0, 240.0, 360.0, 480.0}) {
        if (m <= inf.actual_per_day + 5 || m >= inf.needed_per_day - 5) continue;
        double at = rate_at_pace(inf, m);
        if (at < rate - 0.005) cell(ui::fmt_duration(m) + " al giorno: " + ui::fmt_num(at, 2), col::text), any = true;
    }
    double level = rate_at_pace(inf, inf.needed_per_day);
    if (level < rate - 0.005) cell("in pari, " + ui::fmt_duration(inf.needed_per_day) + " al giorno: " + ui::fmt_num(level, 2), col::green), any = true;
    if (!any) {
        std::string why = rate <= kMinExchangeRate + 0.005 ? "Il tasso è già al minimo."
                        : inf.actual_per_day >= inf.needed_per_day ? "Sei già in pari: continuando così il tasso resta questo."
                                                                   : "Il programma è troppo pieno: anche in pari il tasso resta al massimo.";
        ui::text(why, x, y, 17, col::dim);
    }
    y += 26;
    if (inf.unrealistic) {
        y += 8;
        y += ui::text_wrapped("Più di " + ui::fmt_duration(0.75 * inf.awake_per_day) + " di studio al giorno non sono sostenibili: conviene togliere "
                              "materiale o spostare la data d'esame.",
                              x, y, w, 17, col::orange) + 6;
    }
    return y;
}

// Il riquadro dell'inflazione: chiuso solo il tasso attuale, un clic apre il resto. Ritorna l'altezza
static float draw_inflation_panel(float px, float py, float pw) {
    const Inflation& inf = app->inflation;
    bool& open = app->shop_inflation_open;
    constexpr float kHeadH = 60;
    static float open_h = 0; // misurata nel frame precedente
    float h = open ? std::max(kHeadH, open_h) : kHeadH;
    ui::panel({px, py, pw, h});
    Rectangle head{px, py, pw, kHeadH};
    bool hover = ui::input_enabled() && ui::mouse_in_clip() && CheckCollisionPointRec(GetMousePosition(), head);
    if (hover) {
        ui::set_cursor(MOUSE_CURSOR_POINTING_HAND);
        if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) open = !open, PlaySound(app->snd.click);
    }
    float x = px + 24, w = pw - 48, my = py + kHeadH / 2;
    Color arrow = hover ? col::text : col::dim;
    if (open) ui::triangle({x, my - 5}, {x + 14, my - 5}, {x + 7, my + 7}, arrow);
    else ui::triangle({x + 2, my - 7}, {x + 2, my + 7}, {x + 14, my}, arrow);
    ui::text("INFLAZIONE", x + 26, my - 11, 18, col::gold, true);
    double rate = app->profile.exchange_rate;
    Color rc = rate > 3 ? col::red : rate > kBaseExchangeRate + 0.05 ? col::orange : rate < kBaseExchangeRate - 0.05 ? col::green : col::text;
    ui::text_right("1 min di svago = " + ui::fmt_num(rate, 2) + " min di studio", x + w, my - 16, 26, rc, true);
    if (!open) return h;

    float y = py + kHeadH + 2;
    DrawRectangle(int(x), int(y - 4), int(w), 1, col::line);
    y += 10;
    if (inf.worlds.empty()) {
        ui::text("Nessun world con una data d'esame: tasso neutro (" + ui::fmt_num(kBaseExchangeRate, 2) + ").", x, y, 18, col::dim);
        y += 28;
    } else {
        y = draw_inflation_breakdown(inf, rate, rc, x, y, w);
    }
    open_h = y + 8 - py;
    return h;
}

// Le stelline e i diamanti degli argomenti, di tutti i world: si vendono a tre per volta. L'icona dell'argomento resta
static float draw_medals_panel(float x, float y, float w, double now) {
    refresh_worlds(false);
    int stars = 0, diamonds = 0;
    for (const auto& e : app->worlds) stars += e.stars, diamonds += e.diamonds;
    Profile& pr = app->profile;
    int free_stars = std::max(0, stars - pr.stars_sold), free_diamonds = std::max(0, diamonds - pr.diamonds_sold);
    Rectangle r{x, y, w, 64};
    ui::panel(r);
    float half = (w - 40) / 2;
    auto cell = [&](float cx, bool diamond, int have) {
        if (diamond) draw_topic_badge({cx + 18, r.y + 32}, 14, kBadgeDiamond);
        else draw_topic_badge({cx + 18, r.y + 32}, 16, 3);
        ui::text(std::to_string(have) + (diamond ? (have == 1 ? " diamante" : " diamanti") : have == 1 ? " stellina" : " stelline"), cx + 44, r.y + 10, 22, col::text, true);
        ui::text(diamond ? "3 = 1 megatoken" : "3 = 1 token", cx + 44, r.y + 38, 15, col::dim);
        if (!btn({cx + half - 150, r.y + 10, 140, 44}, "VENDI 3", have >= 3, col::green, 17)) return;
        if (diamond) pr.diamonds_sold += 3, pr.megatokens++;
        else pr.stars_sold += 3, pr.tokens++;
        PlaySound(app->snd.coin);
        append_log(app->log_path, now, "sold", {{"what", diamond ? "diamanti" : "stelline"}, {"count", 3}});
        show_toast(diamond ? "+1 megatoken" : "+1 token");
        save_all();
    };
    cell(r.x + 20, false, free_stars);
    cell(r.x + 20 + half, true, free_diamonds);
    return r.height;
}

void draw_shop(double now) {
    float W = app_width();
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

    // La pagina scorre con la rotella: con l'inflazione aperta i premi possono uscire dalla finestra
    float H = float(GetScreenHeight()), top = 128;
    static float content_h = 0;
    app->scroll = std::clamp(app->scroll - GetMouseWheelMove() * 40, 0.f, std::max(0.f, content_h - (H - top)));
    ui::clip_begin(0, int(top), int(W), int(H - top));
    float y0 = 136 - app->scroll, y = y0;
    y += draw_inflation_panel(40, y, W - 80) + 16;
    y += draw_medals_panel(40, y, W - 80, now) + 12;
    if (!app->shop_error.empty()) {
        ui::text(app->shop_error, 44, y - 8, 20, col::red);
        y += 24;
    }
    for (const auto& r : app->shop) {
        Rectangle row{40, y, W - 80, 64};
        ui::panel(row);
        double p = price(app->profile, r);
        ui::text(r.name, row.x + 20, row.y + 10, 24, col::text, true);
        std::string info = r.kind == "token" ? "10 minuti di break"
                         : r.fixed           ? "durata fissa: " + ui::fmt_num(r.default_minutes, 0) + " min"
                         : r.min_minutes > 0 ? "durata media " + ui::fmt_num(average_minutes(app->profile, r), 0) +
                                                   " min (almeno " + ui::fmt_num(r.min_minutes, 0) + ")"
                                             : "durata media " + ui::fmt_num(average_minutes(app->profile, r), 0) + " min";
        ui::text(info, row.x + 20, row.y + 38, 16, col::dim);
        ui::text_right(ui::fmt_num(p), row.x + row.width - 190, row.y + 16, 30, col::gold, true);
        bool ok = app->profile.score >= p && (r.kind == "token" || !app->profile.active_session);
        if (btn({row.x + row.width - 160, row.y + 10, 140, 44}, "COMPRA", ok, col::green)) {
            buy(app->profile, r, now);
            PlaySound(app->snd.coin);
            append_log(app->log_path, now, "bought", {{"reward", r.id}, {"price", p}});
            if (r.kind == "session") {
                show_toast("Buon divertimento!");
                go(Screen::Start);
            }
            save_all();
        }
        y += 76;
    }
    content_h = y - y0 + 12;
    ui::clip_end();
}

} // namespace sapp
