// Le run di un world (Monitoraggio > Gestisci run): tutte quelle che il log ricorda, con il loro esito e le loro stanze, in schede
// per tipo (run, run su argomento, sessioni, ripassi, Padrone, Demiurgo), per i world o per le partite rapide. Si eliminano stanze o run intere, con
// tutto ciò che ne è conseguito; nel cestino si recuperano o si tolgono per sempre.
#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <map>
#include <set>

#include "save/save.hpp"
#include "ui/app_state.hpp"

namespace sapp {

namespace {

// Le schede: le run per tipo; le sessioni (una voce sola nel log) divise in studio, ripassi e Test del Padrone
// Le run (con le partite rapide, che finiscono con l'Enigmista), le run su argomento, le sessioni per tipo
// (una voce sola nel log), il Test del Padrone e la sfida al Demiurgo
enum RunKind { kKindRuns, kKindTopic, kKindStudy, kKindReviewTheory, kKindExercise, kKindReviewExercises, kKindMaster, kKindDemiurge, kKindCount };
const char* kKindNames[kKindCount] = {"RUN", "RUN SU ARGOMENTO", "STUDIA ARGOMENTO", "RIPASSO TEORIA", "ESERCITATI", "RIPASSO ESERCIZI", "PADRONE", "DEMIURGO"};
const char* kKindLabels[kKindCount] = {"Run", "Run su argomento", "Studia argomento", "Ripasso teoria", "Esercitati", "Ripasso esercizi", "Test del Padrone", "Sfida al Demiurgo"};

struct RunsState {
    bool quick = false; // la scheda in alto: i world o le partite rapide
    int kind = std::getenv("STUDIFY_KIND") ? std::clamp(std::atoi(std::getenv("STUDIFY_KIND")), 0, kKindCount - 1) : kKindRuns; // la scheda (le demo la scelgono)
    std::string for_dir;
    double loaded_at = 0;
    std::vector<RunRecord> records;
    uint64_t selected = std::getenv("STUDIFY_SEED") ? std::strtoull(std::getenv("STUDIFY_SEED"), nullptr, 10) : 0; // la run scelta (le demo la scelgono)
    std::set<std::string> rooms; // le stanze spuntate
    std::set<std::string> open_days; // le giornate aperte nell'elenco
    std::string days_for;            // per quale world e scheda: cambiando si apre solo la più recente
    bool trash = false;
    bool trash_rooms_tab = false;
    uint64_t parked = 0;         // la partita rapida salvata a un checkpoint: è ancora in corso
};
RunsState& rs() {
    static RunsState s;
    return s;
}

std::string when(double t) {
    std::time_t s = std::time_t(t);
    char buf[32];
    std::strftime(buf, sizeof buf, "%d/%m %H:%M", std::localtime(&s));
    return buf;
}

// Il log si rilegge quando si cambia world, dopo una modifica, o ogni tanto: una run può essere in corso
void refresh_records(const std::string& dir, double now) {
    RunsState& s = rs();
    if (s.for_dir == dir && now - s.loaded_at < 5) return;
    if (s.for_dir != dir) s.rooms.clear();
    s.for_dir = dir;
    s.loaded_at = now;
    s.records = load_run_records(app->log_path, dir);
    s.parked = 0;
    if (auto parked = load_run(parked_run_path(dir))) s.parked = parked->seed;
}

bool run_live(const RunRecord& r) { return !r.sessions && ((app->has_run && !app->sandbox && app->game.run.seed == r.seed && run_active()) || rs().parked == r.seed); }

// Dopo ogni modifica: il tasso di cambio e il disco
void changed() {
    rs().loaded_at = 0;
    rs().rooms.clear();
    app->history.dirty = true;
    refresh_inflation();
    save_all();
}

void state_of(const RunRecord& r, std::string& label, Color& c) {
    if (r.sessions) {
        label = "FUORI DALLE RUN";
        c = col::blue;
        return;
    }
    switch (r.state) {
    case RunState::Completed:
        label = r.exam ? "VOTO " + ui::fmt_num(r.grade, 0) : "COMPLETATA";
        c = col::green;
        return;
    case RunState::Lost: label = "PERSA"; c = col::red; return;
    case RunState::Abandoned: label = "ABBANDONATA"; c = col::orange; return;
    case RunState::Left: label = "USCITA SUBITO"; c = col::dim; return;
    case RunState::Open: break;
    }
    label = run_live(r) ? "IN CORSO" : "SENZA FINE";
    c = run_live(r) ? col::blue : col::dim;
}

bool session_room(const RunRoom& room) { return room.id.rfind("sessione_", 0) == 0; }

const char* room_name(const RunRoom& room) {
    if (room.master) return "Test del Padrone";
    if (session_room(room)) {
        if (room.review) return room.kind == 0 ? "Ripassa teoria" : "Ripassa esercizi";
        return room.kind == 0 ? "Studia argomento" : "Esercitati";
    }
    if (room.boss) return "Boss";
    return room.kind == 0 ? "Teoria" : room.kind == 1 ? "Esercizi a tempo" : room.kind == 2 ? "Esercizi a vite" : room.kind == 3 ? "Lettura esercizi" : "Stanza";
}

std::string room_what(const RunRoom& room) {
    if (room.interrupted) return "non completata";
    if (room.master) return "voto " + ui::fmt_num(room.grade, 0) + "/30";
    if (session_room(room) && !room.topic.empty()) { // le sessioni: l'argomento
        const Topic* tp = app->world.topic(room.topic);
        return tp ? ui::plain_math(tp->title) : room.topic;
    }
    if (room.kind == 0) return "pagine " + std::to_string(room.from_page + 1) + "-" + std::to_string(room.to_page);
    if (room.kind == 3) return std::to_string(room.exercises) + (room.exercises == 1 ? " letto" : " letti");
    return std::to_string(room.correct) + " / " + std::to_string(room.exercises) + " giusti";
}

int live_rooms(const RunRecord& r) {
    int n = 0;
    for (const auto& room : r.rooms) n += !room.deleted && !room.interrupted;
    return n;
}

std::string run_summary(const RunRecord& r) {
    std::string kind = r.sessions ? kKindLabels[rs().kind]
                     : r.exam ? "Sfida al Demiurgo" : r.topic_run ? "Run su argomento"
                     : r.quick ? "Partita rapida" : r.lap > 0 ? "Victory lap " + std::to_string(r.lap) : "Run";
    int n = live_rooms(r);
    return kind + "  ·  " + std::to_string(n) + (n == 1 ? " stanza" : " stanze") + "  ·  " + ui::fmt_time(r.study_seconds);
}

// Un tasto a doppio clic: il primo chiede conferma, il secondo ritorna true
bool confirm_btn(Rectangle b, const std::string& key, const std::string& label, const std::string& sure, bool enabled, Color base, double now, float size = 15) {
    bool confirming = app->confirm_dir == key && now < app->confirm_until;
    if (!btn(b, confirming ? sure : label, enabled, confirming ? col::red : base, size)) return false;
    if (confirming) {
        app->confirm_dir.clear();
        return true;
    }
    app->confirm_dir = key;
    app->confirm_until = now + 3;
    return false;
}

void draw_run_list(Rectangle r, const std::vector<const RunRecord*>& runs) {
    RunsState& s = rs();
    ui::panel(r);
    static float content_h = 0;
    Rectangle area{r.x + 12, r.y + 10, r.width - 24, r.height - 20};
    ui::scroll_begin(area, app->detail_scroll[0], content_h);
    float x = r.x + 16, y = r.y + 16 - app->detail_scroll[0], y0 = y, w = r.width - 32;
    if (runs.empty()) ui::text("Niente di questo tipo su questo world.", x, y, 17, col::dim);
    // Per giornata, dalla più recente: all'inizio è aperta solo quella
    std::string key = app->world.dir + ":" + std::to_string(s.kind);
    if (s.days_for != key) {
        s.days_for = key;
        s.open_days.clear();
        if (!runs.empty()) s.open_days.insert(day_label(runs.front()->started));
    }
    std::map<std::string, int> per_day;
    for (const RunRecord* run : runs) per_day[day_label(run->started)]++;
    bool over = ui::input_enabled() && CheckCollisionPointRec(GetMousePosition(), r);
    std::string day;
    bool open = true;
    for (const RunRecord* run : runs) {
        if (day_label(run->started) != day) {
            day = day_label(run->started);
            open = fold_header(s.open_days, day, std::to_string(per_day[day]), col::dim, {x - 4, y - 4, w + 8, 36}, over);
            y += 44;
        }
        if (!open) continue;
        Rectangle row{x - 4, y - 6, w + 8, 56};
        bool hover = ui::input_enabled() && ui::mouse_in_clip() && CheckCollisionPointRec(GetMousePosition(), row);
        if (s.selected == run->seed || hover) DrawRectangleRounded(row, 0.2f, 6, col::panel_hi);
        if (hover) {
            ui::set_cursor(MOUSE_CURSOR_POINTING_HAND);
            if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) s.selected = run->seed, s.rooms.clear(), app->detail_scroll[1] = 0, PlaySound(app->snd.click);
        }
        std::string label;
        Color c = col::dim;
        state_of(*run, label, c);
        ui::text(when(run->started), x + 6, y, 18, col::text, true);
        ui::text_right(label, x + w - 6, y, 16, c, true);
        ui::text(run_summary(*run), x + 6, y + 25, 15, col::dim);
        y += 62;
    }
    content_h = y - y0 + 20;
    ui::scroll_end(area, app->detail_scroll[0], content_h);
}

void draw_run_detail(Rectangle r, const RunRecord& run, double now) {
    RunsState& s = rs();
    ui::panel(r);
    static float content_h = 0;
    bool live = run_live(run);
    constexpr float kFootH = 66;
    Rectangle area{r.x + 12, r.y + 10, r.width - 24, r.height - 20 - kFootH};
    ui::scroll_begin(area, app->detail_scroll[1], content_h);
    float x = r.x + 24, y = r.y + 20 - app->detail_scroll[1], y0 = y, w = r.width - 48;
    std::string label;
    Color c = col::dim;
    state_of(run, label, c);
    ui::text(when(run.started), x, y, 22, col::text, true);
    ui::text_right(label, x + w, y + 2, 20, c, true);
    y += 34;
    std::string line = "Seed " + std::to_string(run.seed) + "  ·  studio " + ui::fmt_time(run.study_seconds);
    if (run.sessions) line = "Studio " + ui::fmt_time(run.study_seconds);
    else if (run.state == RunState::Completed && !run.exam) line += "  ·  score incassato " + ui::fmt_num(run.score, 0);
    if (run.state == RunState::Lost || run.state == RunState::Abandoned) line += "  ·  score perso " + ui::fmt_num(run.score, 0);
    ui::text(line, x, y, 16, col::dim);
    y += 24;
    if (!run.reason.empty()) y += ui::text_wrapped(run.reason, x, y, w, 16, col::dim) + 4;
    y += 12;
    ui::text("STANZE", x, y, 18, col::gold, true);
    y += 30;
    if (live_rooms(run) == 0) ui::text("Nessuna stanza completata.", x, y, 17, col::dim);
    std::string room_day;
    for (const auto& room : run.rooms) {
        if (room.deleted) continue;
        if (day_label(room.t) != room_day) { // le stanze per giornata (le sessioni ne coprono tante)
            room_day = day_label(room.t);
            ui::text(room_day, x, y + 4, 15, col::dim, true);
            y += 28;
        }
        float tx = x;
        if (!room.interrupted && !live && !room.id.empty()) {
            bool on = s.rooms.count(room.id) > 0;
            Rectangle box{x, y, 22, 22};
            bool hover = ui::input_enabled() && ui::mouse_in_clip() && CheckCollisionPointRec(GetMousePosition(), box);
            DrawRectangleRounded(box, 0.25f, 6, on ? col::orange : col::panel_hi);
            DrawRectangleRoundedLinesEx(box, 0.25f, 6, 1.5f, hover ? col::text : col::line);
            if (on) ui::text_center("x", box.x + 11, box.y + 1, 17, col::bg, true);
            if (hover) {
                ui::set_cursor(MOUSE_CURSOR_POINTING_HAND);
                if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) {
                    if (on) s.rooms.erase(room.id);
                    else s.rooms.insert(room.id);
                    PlaySound(app->snd.click);
                }
            }
            tx += 34;
        }
        ui::text(room_name(room), tx, y, 18, room.interrupted ? col::orange : col::text, true);
        ui::text(ui::ellipsize(room_what(room), w * 0.27f, 16), x + w * 0.38f, y + 1, 16, col::dim);
        ui::text_right(when(room.t), x + w * 0.78f, y + 1, 16, col::dim);
        ui::text_right(ui::fmt_time(room.seconds), x + w, y, 18, col::text);
        y += 32;
    }
    content_h = y - y0 + 16;
    ui::scroll_end(area, app->detail_scroll[1], content_h);

    float fy = r.y + r.height - kFootH + 8;
    if (live) {
        ui::text("Della run in corso non si elimina niente.", x, fy + 12, 16, col::dim);
        return;
    }
    std::string rooms = "ELIMINA " + std::to_string(s.rooms.size()) + (s.rooms.size() == 1 ? " STANZA" : " STANZE");
    if (confirm_btn({x, fy, 240, 44}, "runs:rooms", rooms, "SICURO?", !s.rooms.empty(), col::orange, now, 16)) {
        trash_rooms(app->log_path, app->world, app->progress, app->profile, run.seed, {s.rooms.begin(), s.rooms.end()}, now);
        changed();
        show_toast("Nel cestino, con tutto ciò che ne è conseguito", 4);
        return;
    }
    if (!run.sessions && confirm_btn({x + w - 240, fy, 240, 44}, "runs:run", "ELIMINA LA RUN", "SICURO?", true, col::panel_hi, now, 16)) {
        trash_run(app->log_path, app->world, app->progress, app->profile, run.seed, now);
        changed();
        show_toast("Run nel cestino, con tutto ciò che ne è conseguito", 4);
    }
}

// Il cestino: due tab, le run eliminate intere e le stanze eliminate da sole, raggruppate per run (non quelle delle run intere)
void draw_trash(Rectangle r, double now) {
    RunsState& s = rs();
    std::vector<const RunRecord*> runs, with_rooms;
    for (const auto& run : s.records) {
        if (run.deleted) runs.push_back(&run);
        else if (std::any_of(run.rooms.begin(), run.rooms.end(), [](const RunRoom& room) { return room.deleted; })) with_rooms.push_back(&run);
    }
    float tx = r.x, ty = r.y;
    if (btn({tx, ty, 220, 40}, "RUN  " + std::to_string(runs.size()), true, s.trash_rooms_tab ? col::panel_hi : col::purple, 16)) s.trash_rooms_tab = false, app->detail_scroll[0] = 0;
    if (btn({tx + 230, ty, 240, 40}, "STANZE SINGOLE  " + std::to_string(with_rooms.size()), true, s.trash_rooms_tab ? col::purple : col::panel_hi, 16)) s.trash_rooms_tab = true, app->detail_scroll[0] = 0;
    if (confirm_btn({r.x + r.width - 300, ty, 300, 40}, "runs:purgeall", "SVUOTA IL CESTINO", "SICURO? NON SI RECUPERA", !runs.empty() || !with_rooms.empty(), col::panel_hi, now, 15)) {
        purge_trash(app->log_path, app->world.dir);
        changed();
        show_toast("Cestino svuotato", 3);
        return;
    }
    Rectangle body{r.x, r.y + 52, r.width, r.height - 52};
    ui::panel(body);
    static float content_h = 0;
    Rectangle area{body.x + 12, body.y + 10, body.width - 24, body.height - 20};
    ui::scroll_begin(area, app->detail_scroll[0], content_h);
    float x = body.x + 24, y = body.y + 20 - app->detail_scroll[0], y0 = y, w = body.width - 48;
    constexpr float kBtnW = 130, kPurgeW = 190;
    auto actions = [&](float by, const std::string& key, bool& restored, bool& purged) {
        purged = confirm_btn({x + w - kPurgeW, by, kPurgeW, 34}, "purge:" + key, "ELIMINA PER SEMPRE", "SICURO?", true, col::panel_hi, now, 14);
        restored = btn({x + w - kPurgeW - kBtnW - 10, by, kBtnW, 34}, "RECUPERA", true, col::green, 15);
    };
    if (!s.trash_rooms_tab) {
        if (runs.empty()) ui::text("Nessuna run eliminata.", x, y, 17, col::dim);
        std::string day;
        for (const RunRecord* run : runs) {
            if (day_label(run->started) != day) { // per giornata
                day = day_label(run->started);
                ui::text(day, x, y + 2, 15, col::dim, true);
                y += 30;
            }
            std::string label;
            Color c = col::dim;
            state_of(*run, label, c);
            int rooms = int(run->rooms.size());
            ui::text(when(run->started), x, y, 18, col::text, true);
            ui::text(label + "  ·  " + std::to_string(rooms) + (rooms == 1 ? " stanza" : " stanze"), x, y + 25, 15, c);
            bool restored = false, purged = false;
            actions(y + 4, std::to_string(run->seed), restored, purged);
            if (restored) {
                restore_run(app->log_path, app->world, app->progress, app->profile, run->seed);
                changed();
                show_toast("Run recuperata: tornano i suoi progressi", 4);
                break;
            }
            if (purged) {
                purge_run(app->log_path, app->world.dir, run->seed);
                changed();
                break;
            }
            y += 62;
        }
    } else {
        if (with_rooms.empty()) ui::text("Nessuna stanza eliminata.", x, y, 17, col::dim);
        bool done = false;
        for (const RunRecord* run : with_rooms) {
            ui::text(run->sessions ? std::string("Sessioni di studio") : "Run del " + when(run->started), x, y, 18, col::gold, true);
            y += 30;
            for (const auto& room : run->rooms) {
                if (!room.deleted) continue;
                ui::text(room_name(room), x + 12, y + 6, 17, col::text, true);
                float tw = w - kPurgeW - kBtnW - 40 - 12 - w * 0.2f;
                ui::text(ui::ellipsize(room_what(room) + "  ·  " + when(room.t) + "  ·  " + ui::fmt_time(room.seconds), tw, 15), x + 12 + w * 0.2f, y + 7, 15, col::dim);
                bool restored = false, purged = false;
                actions(y, room.id, restored, purged);
                if (restored) {
                    restore_room(app->log_path, app->world, app->progress, app->profile, run->seed, room.id);
                    changed();
                    show_toast("Stanza recuperata: tornano i suoi progressi", 4);
                    done = true;
                    break;
                }
                if (purged) {
                    purge_room(app->log_path, app->world.dir, room.id);
                    changed();
                    done = true;
                    break;
                }
                y += 44;
            }
            if (done) break;
            y += 14;
        }
    }
    content_h = y - y0 + 26;
    ui::scroll_end(area, app->detail_scroll[0], content_h);
}

} // namespace

void draw_debug_runs(double now) {
    float W = app_width(), H = float(GetScreenHeight());
    RunsState& s = rs();
    draw_title(s.trash ? "CESTINO" : "GESTISCI RUN", app->has_world ? app->world.name : "");
    if (btn({W - 280, 30, 250, 50}, s.trash ? "< RUN" : "< MONITORAGGIO", true, col::panel_hi, 20) || back_pressed()) {
        if (s.trash) s.trash = false, app->detail_scroll[0] = 0;
        else go(Screen::Monitor);
        return;
    }
    if (!s.trash && btn({W - 390, 30, 160, 50}, "CESTINO", app->has_world, col::panel_hi, 20)) {
        s.trash = true;
        app->detail_scroll[0] = 0;
        s.loaded_at = 0;
    }
    // In alto i world o le partite rapide, e sotto quale
    const char* groups[2] = {"WORLD", "PARTITE RAPIDE"};
    float gx = 40;
    for (int q = 0; q < 2; ++q) {
        float gw = ui::measure(groups[q], 16, true).x + 40;
        if (btn({gx, 124, gw, 42}, groups[q], true, s.quick == bool(q) ? col::purple : col::panel_hi, 16) && s.quick != bool(q))
            s.quick = q, s.kind = kKindRuns, s.selected = 0, s.rooms.clear(), app->detail_scroll[0] = app->detail_scroll[1] = 0;
        gx += gw + 10;
    }
    float top = draw_world_picker(40, 178, W, s.quick ? 1 : 0);
    if (!app->has_world || app->world.quick != s.quick) {
        ui::text_center(s.quick ? "Scegli una partita rapida." : "Scegli un world.", W / 2, top + 40, 22, col::orange);
        return;
    }
    refresh_records(app->world.dir, now);
    float ph = H - top - 30;
    if (s.trash) {
        draw_trash({40, top, W - 80, ph}, now);
        return;
    }
    // Le schede per tipo, con quante voci (per le sessioni, quante stanze)
    static std::vector<RunRecord> by_kind[kKindCount];
    for (auto& v : by_kind) v.clear();
    for (const auto& r : s.records) {
        if (r.deleted) continue;
        if (!r.sessions) {
            by_kind[r.exam ? kKindDemiurge : r.topic_run ? kKindTopic : kKindRuns].push_back(r);
            continue;
        }
        RunRecord parts[kKindCount];
        for (auto& p : parts) p = r, p.rooms.clear(), p.study_seconds = 0;
        for (const auto& room : r.rooms) {
            int k = room.master ? kKindMaster : room.kind == 0 ? (room.review ? kKindReviewTheory : kKindStudy) : (room.review ? kKindReviewExercises : kKindExercise);
            parts[k].rooms.push_back(room);
            if (!room.deleted) parts[k].study_seconds += room.seconds;
        }
        for (int k = kKindStudy; k <= kKindMaster; ++k)
            if (live_rooms(parts[k]) > 0) by_kind[k].push_back(parts[k]); // le sessioni eliminate stanno solo nel cestino
    }
    float tx = 40;
    for (int k = 0; k < kKindCount; ++k) {
        if (k == kKindDemiurge && app->world.quick) continue; // nelle partite rapide la sfida è all'Enigmista, con le run
        size_t n = by_kind[k].size();
        if (k >= kKindStudy && k <= kKindMaster && n) n = size_t(live_rooms(by_kind[k][0]));
        std::string label = std::string(kKindNames[k]) + "  " + std::to_string(n);
        float tw = ui::measure(label, 15, true).x + 32;
        if (btn({tx, top, tw, 42}, label, true, s.kind == k ? col::purple : col::panel_hi, 15) && s.kind != k)
            s.kind = k, s.selected = 0, s.rooms.clear(), app->detail_scroll[0] = app->detail_scroll[1] = 0;
        tx += tw + 10;
    }
    top += 54, ph -= 54;
    std::vector<const RunRecord*> runs;
    for (const auto& r : by_kind[s.kind]) runs.push_back(&r);
    auto it = std::find_if(runs.begin(), runs.end(), [&](const RunRecord* r) { return r->seed == s.selected; });
    if (it == runs.end() && !runs.empty()) it = runs.begin(), s.selected = (*it)->seed, s.rooms.clear();
    draw_run_list({40, top, W * 0.4f - 52, ph}, runs);
    if (it != runs.end()) draw_run_detail({W * 0.4f + 12, top, W * 0.6f - 52, ph}, **it, now);
}

} // namespace sapp
