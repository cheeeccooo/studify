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

// La cartella comune a dei file: il Demiurgo legge solo lì dentro (e Claude Code ha i permessi per farlo)
static std::string common_folder(const std::vector<std::string>& files) {
    fs::path common = fs::absolute(files[0]).parent_path();
    for (const auto& file : files)
        while (!common.empty() && fs::relative(fs::absolute(file), common).string().rfind("..", 0) == 0) common = common.parent_path();
    return common.string();
}

// Il materiale scelto: una cartella (files vuoto) o dei file, con la loro cartella comune; il nome della materia se manca
static void set_material(NewWorldForm& f, const std::vector<std::string>& chosen, bool folder) {
    if (folder || (chosen.size() == 1 && fs::is_directory(chosen[0]))) {
        f.files.clear();
        f.material.text = chosen[0];
    } else {
        f.files = chosen;
        f.material.text = common_folder(chosen);
    }
    if (f.name.text.empty()) f.name.text = fs::path(f.material.text).filename().string();
}

// Trascinare una cartella (o dei file) sulla finestra la imposta come materiale
static void take_dropped_material(NewWorldForm& f) {
    if (!IsFileDropped()) return;
    FilePathList dropped = LoadDroppedFiles();
    std::vector<std::string> chosen;
    for (unsigned i = 0; i < dropped.count; ++i)
        if (dropped.count == 1 || fs::is_regular_file(dropped.paths[i])) chosen.push_back(dropped.paths[i]);
    UnloadDroppedFiles(dropped);
    if (!chosen.empty()) set_material(f, chosen, false);
}

// Cartella... e File...: la finestra di sistema, in sottofondo; quando si chiude, la scelta
static void draw_material_pickers(NewWorldForm& f, float x, float y) {
    bool picking = app->picker.valid();
    if (btn({x, y, 118, 44}, "Cartella...", !picking, col::blue, 17)) {
        app->picker_folder = true;
        app->picker = open_picker(true, false, &app->picker_cancel);
    }
    if (btn({x + 126, y, 118, 44}, "File...", !picking, col::blue, 17)) {
        app->picker_folder = false;
        app->picker = open_picker(false, false, &app->picker_cancel);
    }
    if (picking && app->picker.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        auto chosen = app->picker.get();
        if (!chosen.empty()) set_material(f, chosen, app->picker_folder);
    }
}

// Sotto il campo del materiale: quanti file utilizzabili ci sono (la cartella si conta una volta sola)
static void draw_material_info(const NewWorldForm& f, float x, float y) {
    if (!f.files.empty()) {
        app->material_checked.clear();
        app->material_files = int(f.files.size());
    } else if (f.material.text != app->material_checked) {
        app->material_checked = f.material.text;
        app->material_files = count_material(f.material.text);
    }
    if (app->picker.valid()) {
        ui::text("Scegli nella finestra che si è aperta...", x, y, 16, col::dim);
    } else if (!f.files.empty()) {
        std::string list;
        for (size_t i = 0; i < f.files.size() && i < 3; ++i) list += (i ? ", " : "") + fs::path(f.files[i]).filename().string();
        if (f.files.size() > 3) list += " e altri " + std::to_string(f.files.size() - 3);
        ui::text(std::to_string(f.files.size()) + " file scelti: " + list, x, y, 16, col::green);
    } else if (!f.material.text.empty()) {
        std::string info = app->material_files < 0 ? "Cartella non trovata"
                                                   : std::to_string(app->material_files) + " file utilizzabili (PDF, .tex, .md, .txt, foto)";
        ui::text(info, x, y, 16, app->material_files > 0 ? col::green : col::orange);
    }
}

// EVOCA: crea la cartella del world (o della partita rapida) e fa partire il Demiurgo. Ritorna la cartella, o "" con f.error
static std::string evoke_world(NewWorldForm& f) {
    ai::WorldMeta meta;
    meta.name = f.name.text;
    meta.material_dir = f.files.empty() ? fs::absolute(f.material.text).string() : common_folder(f.files);
    meta.material_files = f.files;
    meta.quick = f.quick;
    meta.exam_date = f.exam_date.text;
    meta.target_grade = std::atoi(f.target_grade.text.c_str());
    meta.cfu = std::atoi(f.cfu.text.c_str());
    std::string dir = ai::create_world(app->root + (f.quick ? "/quick" : "/worlds"), meta, &f.error);
    if (dir.empty()) return "";
    start_demiurge(dir);
    app->form = NewWorldForm{};
    refresh_worlds(true);
    return dir;
}

void draw_new_world(double /*now*/) {
    float W = app_width(), H = float(GetScreenHeight());
    NewWorldForm& f = app->form;
    if (f.quick) draw_title("NUOVA PARTITA RAPIDA", "L'Enigmista preparerà il materiale per una run unica, con checkpoint.");
    else draw_title("NUOVO WORLD", "Il Demiurgo leggerà il materiale del corso e costruirà il world.");
    if (btn({W - 200, 36, 160, 50}, "INDIETRO", true, col::panel_hi) || back_pressed()) {
        go(f.quick ? Screen::QuickPlay : Screen::Worlds);
        return;
    }
    take_dropped_material(f);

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
    draw_material_pickers(f, fx + tw + 8, y + 3);
    draw_material_info(f, fx + 4, y + 54);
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
        std::string dir = evoke_world(f);
        if (!dir.empty()) {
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

// Il materiale da aggiungere: trascinato sulla finestra o scelto con la finestra di sistema
static void take_material_to_add(WorldEditForm& f) {
    auto add = [&](const std::string& path) {
        std::string abs = fs::absolute(path).string();
        if (std::find(f.material.begin(), f.material.end(), abs) == f.material.end()) f.material.push_back(abs);
    };
    if (IsFileDropped()) {
        FilePathList dropped = LoadDroppedFiles();
        for (unsigned i = 0; i < dropped.count; ++i) add(dropped.paths[i]);
        UnloadDroppedFiles(dropped);
    }
    if (app->picker.valid() && app->picker.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
        for (const auto& path : app->picker.get()) add(path);
}

// L'elenco di ciò che si aggiunge, con la x per toglierlo. Ritorna la y dopo l'elenco
static float draw_material_to_add(WorldEditForm& f, float fx, float fw, float y, float list_bottom) {
    int remove = -1;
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
    }
    if (remove >= 0) f.material.erase(f.material.begin() + remove);
    return y;
}

// I valori del form, ripuliti, e cosa cambia rispetto al world
struct EditValues {
    std::string name, date, type, grade_s, cfu_s;
    int grade = 0, cfu = 0;
    bool exam_changed = false, material = false, needs_demiurge = false;
};
static EditValues read_edit_values(const WorldEditForm& f, const ai::WorldMeta& meta, bool quick) {
    EditValues v;
    v.name = trimmed(f.name.text), v.date = trimmed(f.exam_date.text), v.type = trimmed(f.exam_type.text);
    v.grade_s = trimmed(f.target_grade.text), v.cfu_s = trimmed(f.cfu.text);
    v.grade = std::atoi(v.grade_s.c_str()), v.cfu = std::atoi(v.cfu_s.c_str());
    v.exam_changed = v.date != meta.exam_date || v.type != meta.exam_type || v.grade != meta.target_grade || v.cfu != meta.cfu;
    v.material = !f.material.empty();
    // La data obiettivo di una partita rapida non cambia niente del world: all'Enigmista serve solo il materiale nuovo
    v.needs_demiurge = (v.exam_changed && !quick) || v.material;
    return v;
}

// Perché le modifiche non si possono applicare ("" se si può)
static std::string edit_error(const EditValues& v, const ai::WorldMeta& meta, const std::string& dir, bool busy) {
    bool this_run = run_active() && app->game.run.world_dir == dir;
    if (v.name.empty()) return "Il nome non può essere vuoto";
    if (!v.date.empty() && !valid_date(v.date)) return "Data non valida: scrivila come AAAA-MM-GG";
    if (!v.grade_s.empty() && (v.grade < 18 || v.grade > 30)) return "Il voto obiettivo va da 18 a 30";
    if (!v.cfu_s.empty() && (v.cfu < 1 || v.cfu > 30)) return "CFU non validi";
    if (!v.exam_changed && !v.material && v.name == meta.name) return "Nessuna modifica";
    if (v.needs_demiurge && app->claude_version.empty()) return std::string("Claude Code non trovato: serve ") + (meta.quick ? "all'Enigmista" : "al Demiurgo") + " (Settings)";
    if (v.material && this_run) return "C'è una run in corso su questo world: finiscila o abbandonala prima di aggiungere materiale";
    if (v.needs_demiurge && busy)
        return app->demiurge && app->demiurge->world_dir() != dir ? "Il Demiurgo sta costruendo un altro world: aspetta che finisca"
                                                                    : "Il Demiurgo sta già lavorando su questo world";
    return "";
}

// Scrive le modifiche nel meta del world e, se serve, le dà al Demiurgo. Ritorna false con f.error se non si salva
static bool apply_world_edit(const EditValues& v, ai::WorldMeta& meta, WorldEditForm& f, const std::string& dir, double now) {
    meta.name = v.name;
    meta.exam_date = v.date;
    meta.exam_type = v.type;
    meta.target_grade = v.grade;
    meta.cfu = v.cfu;
    if (v.needs_demiurge) {
        ai::WorldUpdate u;
        for (const auto& old : meta.updates) u.round = std::max(u.round, old.round);
        u.round++;
        u.material = f.material;
        u.at = now;
        meta.updates.push_back(u);
    }
    if (app->has_world && app->world.dir == dir) save_all(); // i progressi, prima di ricaricare il world
    if (!ai::save_meta(dir, meta, &f.error)) return false;
    append_log(app->log_path, now, "world_edited", {{"dir", dir}, {"exam_changed", v.exam_changed}, {"material", f.material.size()}});
    app->world_cache.erase(dir);
    if (app->has_world && app->world.dir == dir) app->has_world = false, open_world(dir);
    refresh_worlds(true);
    refresh_inflation();
    if (v.needs_demiurge) start_demiurge(dir);
    show_toast(v.needs_demiurge ? ai::agent_name(meta.quick) + " applica le modifiche: lo vedi lavorare qui" : "Modifiche salvate", 5);
    return true;
}

void draw_world_edit(double now) {
    float W = app_width(), H = float(GetScreenHeight());
    const std::string dir = app->detail_dir;
    WorldEditForm& f = app->edit;
    auto meta = ai::load_meta(dir);
    bool quick = meta && meta->quick; // partita rapida: nome, data obiettivo, materiale
    if (btn({W - 200, 36, 160, 50}, "INDIETRO", true, col::panel_hi) || back_pressed()) {
        app->edit = WorldEditForm{};
        go(quick ? Screen::QuickPlay : Screen::Worlds);
        return;
    }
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
    draw_title(quick ? "MODIFICA PARTITA RAPIDA" : "MODIFICA WORLD", meta->name);
    take_material_to_add(f);

    float x = 40, lw = 300, fx = x + lw, fw = std::min(700.f, W - fx - 60), y = 140, row = 72;
    auto label = [&](const std::string& l, const std::string& hint) {
        ui::text(l, x, y + 6, 22, col::text, true);
        if (!hint.empty()) ui::text(hint, x, y + 34, 15, col::dim);
    };
    label(quick ? "Nome" : "Materia", "il nome che vedi nell'app");
    ui::text_field({fx, y, fw, 50}, f.name, quick ? "Nome della partita" : "Nome della materia");
    y += row;
    label(quick ? "Data obiettivo" : "Data dell'esame", quick ? "entro quando vuoi finirla, AAAA-MM-GG" : "AAAA-MM-GG");
    ui::text_field({fx, y, 220, 50}, f.exam_date, "2027-01-20");
    if (!f.exam_date.text.empty() && !valid_date(trimmed(f.exam_date.text))) ui::text("scrivila come AAAA-MM-GG", fx + 236, y + 14, 17, col::orange);
    else if (int days = days_until(trimmed(f.exam_date.text)); days >= 0) ui::text("tra " + std::to_string(days) + " giorni", fx + 236, y + 14, 17, col::dim);
    y += row;
    if (!quick) { // l'esame: solo per i world
        label("Tipo d'esame", "decide cosa conta nel set essenziale");
        ui::text_field({fx, y, 300, 50}, f.exam_type, "scritto, orale, scritto e orale");
        y += row;
        label("Voto obiettivo", "da 18 a 30");
        ui::text_field({fx, y, 120, 50}, f.target_grade, "27");
        ui::text("CFU", fx + 160, y + 12, 22, col::text, true);
        ui::text_field({fx + 220, y, 120, 50}, f.cfu, "9");
        y += row;
    }
    label("Aggiungi materiale", "trascina qui file o cartelle");
    bool picking = app->picker.valid();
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
    y = draw_material_to_add(f, fx, fw, y, H - 210);

    auto pending = ai::pending_update(dir);
    bool busy = pending || (app->demiurge && app->demiurge->status().running) || ai::busy_elsewhere(dir) ||
                (app->forge && app->forge->status().running); // anche gli esercizi per le lacune scrivono world.json
    float by = H - 100;
    std::string info = pending ? ai::agent_name(quick) + " sta ancora applicando le modifiche precedenti: segui il lavoro nel world."
                     : quick ? "Nome e data obiettivo valgono subito. Se aggiungi materiale, l'Enigmista lo integra (argomenti, capacità, "
                               "esercizi) senza toccare ciò che c'è e i tuoi progressi."
                             : "Nome ed esame valgono subito. Se cambi l'esame o aggiungi materiale, il Demiurgo fa un nuovo controllo "
                               "generale: integra i file nuovi (argomenti, capacità, esercizi) senza toccare ciò che c'è e i tuoi "
                               "progressi, poi rifà la verifica del world (set essenziale, lacune, consigli) in base all'esame.";
    ui::text_wrapped(info, 40, by - 74, W - 80, 16, pending ? col::orange : col::dim, 3);
    if (btn({40, by, 380, 64}, "CONFERMA MODIFICHE", !pending, col::purple, 24)) {
        EditValues v = read_edit_values(f, *meta, quick);
        f.error = edit_error(v, *meta, dir, busy);
        if (f.error.empty() && apply_world_edit(v, *meta, f, dir, now)) {
            app->edit = WorldEditForm{};
            go(Screen::WorldDetail);
            return;
        }
    }
    if (!f.error.empty()) ui::text(f.error, 440, by + 22, 18, col::red);
}

} // namespace sapp
