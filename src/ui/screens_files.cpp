// Il menu principale (PLAY), la scelta tra i tre file di salvataggio, e gli archivi .zip: un file intero si esporta e
// si importa da qui, un world (o una partita rapida) dalle sue schede. Gli export e gli import vanno in sottofondo.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <functional>
#include <optional>

#include "ai/demiurge.hpp"
#include "ai/process.hpp"
#include "save/save.hpp"
#include "ui/app_state.hpp"

namespace fs = std::filesystem;

namespace sapp {

namespace {

// ---------------------------------------------------------------- i lavori in sottofondo

void start_job(ArchiveJob& j, const std::string& label, std::function<ArchiveResult(st::ArchiveProgress*)> work) {
    j.label = label;
    j.progress = std::make_shared<st::ArchiveProgress>();
    j.job = std::async(std::launch::async, [work, p = j.progress] { return work(p.get()); });
}

std::optional<ArchiveResult> job_done(ArchiveJob& j) {
    if (!j.job.valid() || j.job.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return std::nullopt;
    return j.job.get();
}

void draw_job(const ArchiveJob& j, Rectangle r) {
    ui::panel(r, col::panel_hi);
    int done = j.progress ? j.progress->done.load() : 0, total = j.progress ? j.progress->total.load() : 0;
    ui::text(j.label, r.x + 16, r.y + 10, 18, col::text, true);
    if (total > 0) ui::text_right(std::to_string(done) + " / " + std::to_string(total) + " file", r.x + r.width - 16, r.y + 10, 16, col::dim);
    ui::progress_bar({r.x + 16, r.y + r.height - 20, r.width - 32, 8}, total > 0 ? float(done) / float(total) : 0.f, col::blue);
}

std::string today() {
    std::time_t t = std::time(nullptr);
    char buf[16];
    std::strftime(buf, sizeof buf, "%Y-%m-%d", std::localtime(&t));
    return buf;
}

// Quando è stato toccato un file, in secondi dal 1970
double modified_at(const fs::path& p) {
    std::error_code ec;
    auto ft = fs::last_write_time(p, ec);
    if (ec) return 0;
    auto age = fs::file_time_type::clock::now() - ft;
    return now_s() - std::chrono::duration<double>(age).count();
}

// "oggi alle 14:02", "ieri alle 9:10", "il 03/12/2026"
std::string fmt_past(double t) {
    if (t <= 0) return "";
    std::time_t s = std::time_t(t), n = std::time(nullptr);
    std::tm when = *std::localtime(&s), now = *std::localtime(&n);
    char hm[16], date[24];
    std::snprintf(hm, sizeof hm, "%d:%02d", when.tm_hour, when.tm_min);
    std::strftime(date, sizeof date, "%d/%m/%Y", &when);
    std::tm y = now;
    y.tm_mday -= 1;
    std::mktime(&y);
    if (when.tm_year == now.tm_year && when.tm_yday == now.tm_yday) return std::string("oggi alle ") + hm;
    if (when.tm_year == y.tm_year && when.tm_yday == y.tm_yday) return std::string("ieri alle ") + hm;
    return std::string("il ") + date;
}

// ---------------------------------------------------------------- i tre file

SlotSummary summarize(int slot) {
    SlotSummary s;
    fs::path dir = st::slot_dir(app->data_dir, slot);
    s.empty = st::slot_is_empty(dir.string());
    if (s.empty) return s;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(dir / "worlds", ec))
        if (e.is_directory(ec)) s.worlds++;
    for (const auto& e : fs::directory_iterator(dir / "quick", ec))
        if (e.is_directory(ec)) s.quick++;
    Profile p = load_profile((dir / "save" / "profile.json").string());
    s.score = p.score;
    s.study_seconds = p.total_study_seconds;
    s.runs = p.runs_completed;
    s.last = modified_at(dir / "save" / "profile.json");
    return s;
}

std::string slot_name(int slot) { return "File " + std::to_string(slot); }

void export_slot_async(int slot) {
    SlotsState& ss = app->slots;
    std::string dir = st::slot_dir(app->data_dir, slot);
    std::string zip = st::unused_path(st::downloads_dir(), "Studify - " + slot_name(slot) + " - " + today(), ".zip");
    ss.job_slot = slot, ss.job_import = false;
    start_job(ss.job, "Esporto il " + slot_name(slot) + "...", [dir, zip](st::ArchiveProgress* p) {
        ArchiveResult r;
        r.ok = st::export_slot(dir, zip, STUDIFY_VERSION, p, &r.error);
        r.path = zip;
        return r;
    });
}

void import_slot_async(int slot, const std::string& zip) {
    SlotsState& ss = app->slots;
    std::string dir = st::slot_dir(app->data_dir, slot);
    ss.job_slot = slot, ss.job_import = true;
    start_job(ss.job, "Importo nel " + slot_name(slot) + "...", [dir, zip](st::ArchiveProgress* p) {
        ArchiveResult r;
        r.ok = st::import_slot(zip, dir, p, &r.error);
        r.path = dir;
        return r;
    });
}

// Un archivio scelto (o trascinato) per un file: un file intero lo sostituisce (chiedendo prima, se non è vuoto); un
// world si aggiunge ai suoi, come copia se ce n'è già uno con la stessa cartella
void slot_import(int slot, const std::string& zip) {
    SlotsState& ss = app->slots;
    std::string error;
    st::ArchiveInfo info = st::read_archive(zip, &error);
    if (info.kind == st::ArchiveKind::Unknown) {
        show_toast("Non è un archivio di Studify: " + error, 6);
        return;
    }
    if (info.kind == st::ArchiveKind::Slot) {
        if (ss.slots[slot - 1].empty) import_slot_async(slot, zip);
        else ss.replace_zip = zip, ss.replace_slot = slot;
        return;
    }
    std::string dir = st::slot_dir(app->data_dir, slot);
    bool quick = info.kind == st::ArchiveKind::Quick;
    ss.job_slot = slot, ss.job_import = true;
    start_job(ss.job, "Importo «" + info.name + "» nel " + slot_name(slot) + "...", [dir, zip](st::ArchiveProgress* p) {
        ArchiveResult r;
        std::error_code ec;
        fs::create_directories(fs::path(dir) / "save", ec);
        r.path = st::import_world(zip, dir, dir + "/save/log.jsonl", true, p, &r.error);
        r.ok = !r.path.empty();
        return r;
    });
    show_toast(std::string(quick ? "È una partita rapida" : "È un world") + ": si aggiunge a quelli del " + slot_name(slot), 5);
}

// Un file intero si toglie, con le conversazioni di Claude Code sui suoi world
bool delete_slot(int slot, std::string* error) {
    fs::path dir = st::slot_dir(app->data_dir, slot);
    std::error_code ec;
    std::vector<std::string> worlds;
    for (const char* sub : {"worlds", "quick"})
        for (const auto& e : fs::directory_iterator(dir / sub, ec))
            if (e.is_directory(ec)) worlds.push_back(e.path().string());
    for (const auto& w : worlds)
        if (ai::busy_elsewhere(w)) {
            *error = "Il Demiurgo sta lavorando a un world di questo file in un'altra finestra";
            return false;
        }
    fs::remove_all(dir, ec);
    if (ec) {
        *error = "Eliminazione incompleta: " + ec.message();
        return false;
    }
    for (const auto& w : worlds) forget_claude_sessions(claude_projects_dir(), w, true, {});
    return true;
}

void draw_replace_prompt(float W, float H) {
    SlotsState& ss = app->slots;
    DrawRectangle(0, 0, int(W), int(H), Color{0, 0, 0, 150});
    Rectangle r{W / 2 - 300, H / 2 - 120, 600, 240};
    ui::panel(r);
    ui::text_center("Sostituire il " + slot_name(ss.replace_slot) + "?", W / 2, r.y + 24, 30, col::text, true);
    ui::text_center(ui::ellipsize(fs::path(ss.replace_zip).filename().string(), r.width - 60, 18), W / 2, r.y + 72, 18, col::dim);
    ui::text_center("Quello che c'è adesso nel file si perde: esportalo prima, se vuoi tenerlo.", W / 2, r.y + 104, 17, col::orange);
    if (btn({r.x + 30, r.y + 160, 260, 54}, "SOSTITUISCI", true, col::red, 22)) {
        import_slot_async(ss.replace_slot, ss.replace_zip);
        ss.replace_zip.clear();
    }
    if (btn({r.x + r.width - 290, r.y + 160, 260, 54}, "ANNULLA", true, col::panel_hi, 22) || back_pressed()) ss.replace_zip.clear();
}

// ---------------------------------------------------------------- i world

void start_world_import(const std::string& zip, const std::string& label, bool as_copy) {
    std::string dir = app->slot_dir, log = app->log_path;
    app->world_job_import = true;
    start_job(app->world_job, label, [zip, dir, log, as_copy](st::ArchiveProgress* p) {
        ArchiveResult r;
        r.path = st::import_world(zip, dir, log, as_copy, p, &r.error);
        r.ok = !r.path.empty();
        return r;
    });
}

void draw_import_prompt(float W, float H) {
    bool was = ui::input_enabled();
    DrawRectangle(0, 0, int(W), int(H), Color{0, 0, 0, 150});
    Rectangle r{W / 2 - 330, H / 2 - 130, 660, 260};
    ui::panel(r);
    ui::text_center("«" + app->import_name + "» c'è già", W / 2, r.y + 24, 30, col::text, true);
    ui::text_wrapped("SOSTITUISCI toglie quello che hai adesso (progressi e storico compresi) e mette quello dell'archivio. "
                     "COME COPIA li tiene tutti e due: la copia riparte senza lo storico delle run.",
                     r.x + 30, r.y + 76, r.width - 60, 17, col::dim);
    std::string zip = app->import_zip, name = app->import_name, dir = app->import_dir;
    if (btn({r.x + 24, r.y + 180, 190, 54}, "SOSTITUISCI", true, col::red, 20)) {
        app->import_zip.clear();
        std::string error;
        if (delete_world(dir, &error)) start_world_import(zip, "Importo «" + name + "»...", false);
        else show_toast(error, 6);
    }
    if (btn({r.x + 235, r.y + 180, 190, 54}, "COME COPIA", true, col::blue, 20)) {
        app->import_zip.clear();
        start_world_import(zip, "Importo «" + name + "» come copia...", true);
    }
    if (btn({r.x + r.width - 214, r.y + 180, 190, 54}, "ANNULLA", true, col::panel_hi, 20) || back_pressed()) app->import_zip.clear();
    ui::set_input_enabled(was);
}

} // namespace

// ---------------------------------------------------------------- il menu principale

void draw_title_screen(double now) {
    float W = float(GetScreenWidth()), H = float(GetScreenHeight());
    // Qualche quadratino che sale piano, dietro al titolo
    for (int i = 0; i < 26; ++i) {
        float sx = std::fmod(float(i) * 137.5f, W);
        float sy = H - std::fmod(float(now) * (14.f + float(i % 5) * 6.f) + float(i) * 97.f, H + 40);
        float sz = 4.f + float(i % 4) * 3.f;
        Color c = i % 3 == 0 ? col::red : i % 3 == 1 ? col::gold : col::purple;
        DrawRectangleRec({sx, sy, sz, sz}, ColorAlpha(c, 0.18f));
    }
    float cy = H * 0.30f;
    ui::text_center("STUDIFY", W / 2, cy - 70, 140, col::gold, true);
    ui::text_center("studio roguelike", W / 2, cy + 90, 26, col::dim);
    float bw = 340, bh = 76, by = H * 0.56f;
    if (btn({W / 2 - bw / 2, by, bw, bh}, "PLAY", true, col::red, 40) || enter_pressed()) go(Screen::Slots);
    if (btn({W / 2 - bw / 2, by + bh + 18, bw, 56}, "ESCI", true, col::panel_hi, 24)) app->quit = true;
    ui::text_right(STUDIFY_VERSION, W - 24, H - 36, 16, col::dim);
}

// ---------------------------------------------------------------- la scelta del file

void draw_slots(double now) {
    float W = float(GetScreenWidth()), H = float(GetScreenHeight());
    SlotsState& ss = app->slots;
    if (!ss.loaded) {
        for (int s = 1; s <= st::kSaveSlots; ++s) ss.slots[s - 1] = summarize(s);
        ss.loaded = true;
    }
    bool busy = ss.job.running() || ss.picker.valid();
    bool modal = !ss.replace_zip.empty();
    bool was = ui::input_enabled();
    if (modal) ui::set_input_enabled(false);

    draw_title("SCEGLI IL FILE", "Ogni file ha i suoi world, le sue statistiche e le sue impostazioni  ·  trascina un .zip su un file per importarlo");
    if (btn({W - 200, 36, 160, 50}, "INDIETRO", !busy, col::panel_hi) || (!modal && back_pressed())) go(Screen::Title);

    // Un archivio trascinato sulla finestra va nel file sotto il mouse
    int drop_slot = 0;
    std::string dropped;
    if (IsFileDropped()) {
        FilePathList files = LoadDroppedFiles();
        if (files.count > 0) dropped = files.paths[0];
        UnloadDroppedFiles(files);
    }

    float gap = 24, top = 140, cw = (W - 80 - gap * (st::kSaveSlots - 1)) / st::kSaveSlots;
    float ch = std::min(360.f, H - top - 150);
    int last = st::last_slot(app->data_dir);
    for (int s = 1; s <= st::kSaveSlots; ++s) {
        const SlotSummary& sum = ss.slots[s - 1];
        Rectangle r{40 + float(s - 1) * (cw + gap), top, cw, ch};
        bool mine = ss.job.running() && ss.job_slot == s;
        bool hover = !busy && ui::input_enabled() && CheckCollisionPointRec(GetMousePosition(), r);
        if (!dropped.empty() && CheckCollisionPointRec(GetMousePosition(), r)) drop_slot = s;
        ui::panel(r, hover ? col::panel_hi : col::panel);
        if (s == last && !sum.empty) DrawRectangleRoundedLinesEx(r, 0.04f, 8, 2, ColorAlpha(col::gold, 0.6f));
        ui::text(slot_name(s), r.x + 24, r.y + 20, 34, s == last && !sum.empty ? col::gold : col::text, true);
        if (sum.empty) {
            ui::text_center("+", r.x + r.width / 2, r.y + r.height / 2 - 70, 90, hover ? col::text : col::dim, true);
            ui::text_center("NUOVO FILE", r.x + r.width / 2, r.y + r.height / 2 + 30, 22, hover ? col::text : col::dim, true);
        } else {
            float y = r.y + 82, x = r.x + 24, rx = r.x + r.width - 24;
            auto stat = [&](const std::string& k, const std::string& v, Color c) {
                ui::text(k, x, y, 19, col::dim);
                ui::text_right(v, rx, y, 21, c, true);
                y += 34;
            };
            stat("World", std::to_string(sum.worlds), col::text);
            stat("Partite rapide", std::to_string(sum.quick), col::orange);
            stat("Cronometro", ui::fmt_time(sum.study_seconds), col::text);
            stat("Score", ui::fmt_num(sum.score), col::gold);
            stat("Run completate", std::to_string(sum.runs), col::green);
            if (sum.last > 0) ui::text("Ultima volta " + fmt_past(sum.last), x, r.y + r.height - 40, 17, col::dim);
        }
        if (mine) draw_job(ss.job, {r.x + 12, r.y + r.height - 78, r.width - 24, 64});
        if (hover) {
            ui::set_cursor(MOUSE_CURSOR_POINTING_HAND);
            if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) {
                PlaySound(app->snd.click);
                open_slot(s, now);
                return;
            }
        }
        // Sotto la scheda: esporta, importa, elimina
        float bw = (cw - 16) / 3, by = r.y + r.height + 14;
        if (btn({r.x, by, bw, 46}, "ESPORTA", !busy && !sum.empty, col::blue, 17)) export_slot_async(s);
        if (btn({r.x + bw + 8, by, bw, 46}, "IMPORTA", !busy, col::panel_hi, 17)) {
            ss.picker_slot = s;
            ss.picker = open_picker(false, proc::Pick::Archive, &ss.picker_cancel);
        }
        std::string key = "slot:" + std::to_string(s);
        bool confirming = app->confirm_dir == key && now < app->confirm_until;
        if (btn({r.x + 2 * (bw + 8), by, bw, 46}, confirming ? "SICURO?" : "ELIMINA", !busy && !sum.empty, confirming ? col::red : col::panel_hi, 17)) {
            if (confirming) {
                app->confirm_dir.clear();
                std::string error;
                if (delete_slot(s, &error)) show_toast(slot_name(s) + " eliminato");
                else show_toast(error, 6);
                ss.loaded = false;
            } else {
                app->confirm_dir = key;
                app->confirm_until = now + 3;
            }
        }
        if (confirming) ui::text_center("world, progressi e impostazioni: non si recuperano", r.x + r.width / 2, by + 54, 14, col::red);
    }
    if (drop_slot && !busy && !modal) slot_import(drop_slot, dropped);

    // Dove stanno: un clic apre la cartella
    std::string shown = app->data_dir;
    if (const char* home = std::getenv("HOME"); home && *home && shown.rfind(home, 0) == 0) shown = "~" + shown.substr(std::string(home).size());
    std::string where = ui::ellipsize("I file stanno in " + shown + "  (apri la cartella)", W - 80, 16);
    Rectangle wr{40, H - 46, ui::measure(where, 16).x, 22};
    bool hover_where = ui::input_enabled() && CheckCollisionPointRec(GetMousePosition(), wr);
    ui::text(where, wr.x, wr.y, 16, hover_where ? col::text : col::dim);
    if (hover_where) {
        ui::set_cursor(MOUSE_CURSOR_POINTING_HAND);
        if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) proc::open_with_system(app->data_dir);
    }

    ui::set_input_enabled(was);
    if (modal) draw_replace_prompt(W, H);
}

// ---------------------------------------------------------------- i world: export e import

void export_world_async(const std::string& dir) {
    if (app->world_job.running()) return;
    if (demiurge_status(dir).running) {
        show_toast("Il Demiurgo ci sta lavorando: esportalo quando ha finito", 5);
        return;
    }
    save_all(); // i progressi del world aperto sono in memoria
    std::string name = world_name(dir);
    std::string zip = st::unused_path(st::downloads_dir(), st::safe_file_name(name), ".zip");
    std::string log = app->log_path;
    app->world_job_import = false;
    start_job(app->world_job, "Esporto «" + name + "»...", [dir, log, zip](st::ArchiveProgress* p) {
        ArchiveResult r;
        r.ok = st::export_world(dir, log, STUDIFY_VERSION, zip, p, &r.error);
        r.path = zip;
        return r;
    });
}

void pick_world_archive(bool quick) {
    if (app->world_job.running() || app->archive_picker.valid()) return;
    app->archive_picker_quick = quick;
    app->archive_picker = open_picker(false, proc::Pick::Archive, &app->archive_picker_cancel);
}

void import_world_archive(const std::string& zip, bool quick) {
    if (app->world_job.running()) return;
    std::string error;
    st::ArchiveInfo info = st::read_archive(zip, &error);
    if (info.kind == st::ArchiveKind::Unknown) {
        show_toast("Non è un archivio di Studify: " + error, 6);
        return;
    }
    if (info.kind == st::ArchiveKind::Slot) {
        show_toast("È un file di salvataggio intero: si importa dal menu principale, nella scelta del file", 7);
        return;
    }
    bool is_quick = info.kind == st::ArchiveKind::Quick;
    if (is_quick != quick) show_toast(is_quick ? "È una partita rapida: va tra le partite rapide" : "È un world: va tra i world", 5);
    fs::path dst = fs::path(app->slot_dir) / (is_quick ? "quick" : "worlds") / fs::path(info.folder).filename();
    std::error_code ec;
    if (fs::exists(dst, ec)) {
        app->import_zip = zip;
        app->import_name = info.name;
        app->import_dir = dst.string();
        return;
    }
    start_world_import(zip, "Importo «" + info.name + "»...", false);
}

void draw_world_archive_status(float W, float H) {
    if (app->world_job.running()) draw_job(app->world_job, {40, H - 84, std::min(560.f, W - 80), 64});
    if (!app->import_zip.empty()) draw_import_prompt(W, H);
}

void archive_watch(bool closing) {
    SlotsState& ss = app->slots;
    if (closing) { // le finestre aperte si chiudono; gli archivi a metà si finiscono di scrivere
        for (auto* c : {&ss.picker_cancel, &app->archive_picker_cancel})
            if (*c) **c = true;
        if (ss.picker.valid()) ss.picker.wait();
        if (app->archive_picker.valid()) app->archive_picker.wait();
        if (ss.job.job.valid()) ss.job.job.wait();
        if (app->world_job.job.valid()) app->world_job.job.wait();
        return;
    }
    if (ss.picker.valid() && ss.picker.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        auto paths = ss.picker.get();
        if (!paths.empty()) slot_import(ss.picker_slot, paths.front());
    }
    if (app->archive_picker.valid() && app->archive_picker.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        auto paths = app->archive_picker.get();
        if (!paths.empty()) import_world_archive(paths.front(), app->archive_picker_quick);
    }
    if (auto r = job_done(ss.job)) {
        ss.loaded = false; // i riepiloghi si rileggono
        if (!r->ok) show_toast((ss.job_import ? "Importazione fallita: " : "Esportazione fallita: ") + r->error, 7);
        else if (ss.job_import) show_toast("Importato nel " + slot_name(ss.job_slot), 5);
        else {
            show_toast("Esportato in " + r->path, 6);
            proc::reveal_in_system(r->path);
        }
    }
    if (auto r = job_done(app->world_job)) {
        if (!r->ok) {
            show_toast((app->world_job_import ? "Importazione fallita: " : "Esportazione fallita: ") + r->error, 7);
        } else if (app->world_job_import) {
            app->world_cache.erase(r->path);
            refresh_worlds(true);
            refresh_inflation();
            show_toast("Importato: " + world_name(r->path), 5);
        } else {
            show_toast("Esportato in " + r->path, 6);
            proc::reveal_in_system(r->path);
        }
    }
}

} // namespace sapp
