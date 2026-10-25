// I form di un world: crearne uno nuovo (o una partita rapida) dal materiale, e le impostazioni di uno già costruito
// (esame, nome, materiale da aggiungere, che il Demiurgo applica).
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

// Quanti file di materiale ci sono in una cartella (-1 se non è una cartella)
static int count_material(const std::string& dir) {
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

// ---------------------------------------------------------------- nuovo world

void draw_new_world(double /*now*/) {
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
        app->picker = open_picker(true, false, &app->picker_cancel);
    }
    if (btn({fx + tw + 134, y + 3, 118, 44}, "File...", !picking, col::blue, 17)) {
        app->picker_folder = false;
        app->picker = open_picker(false, false, &app->picker_cancel);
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
        app->picker = open_picker(true, false, &app->picker_cancel);
    }
    if (btn({fx + 140, y + 3, 130, 44}, "File...", !picking, col::blue, 17)) {
        app->picker_folder = false;
        app->picker = open_picker(false, false, &app->picker_cancel);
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

} // namespace sapp
