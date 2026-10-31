// Le run di un world (Debug > Gestisci run): tutte quelle che il log ricorda, con il loro esito e le loro stanze.
#include <algorithm>
#include <ctime>

#include "ui/app_state.hpp"

namespace sapp {

namespace {

std::string when(double t) {
    std::time_t s = std::time_t(t);
    char buf[32];
    std::strftime(buf, sizeof buf, "%d/%m %H:%M", std::localtime(&s));
    return buf;
}

// Il log si rilegge quando si cambia world, o ogni tanto: una run può essere in corso
const std::vector<RunRecord>& run_records(const std::string& dir, double now) {
    static std::string for_dir;
    static double at = 0;
    static std::vector<RunRecord> records;
    if (for_dir != dir || now - at > 5) for_dir = dir, at = now, records = load_run_records(app->log_path, dir);
    return records;
}

void state_of(const RunRecord& r, std::string& label, Color& c) {
    bool live = app->has_run && !app->sandbox && app->game.run.seed == r.seed && run_active();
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
    label = live ? "IN CORSO" : "SENZA FINE";
    c = live ? col::blue : col::dim;
}

const char* room_name(const RunRoom& room) {
    if (room.boss) return "Boss";
    return room.kind == 0 ? "Teoria" : room.kind == 1 ? "Esercizi a tempo" : room.kind == 2 ? "Esercizi a vite" : "Stanza";
}

void draw_run_list(Rectangle r, const std::vector<RunRecord>& runs, uint64_t& selected) {
    ui::panel(r);
    static float content_h = 0;
    Rectangle area{r.x + 12, r.y + 10, r.width - 24, r.height - 20};
    ui::scroll_begin(area, app->detail_scroll[0], content_h);
    float x = r.x + 16, y = r.y + 16 - app->detail_scroll[0], y0 = y, w = r.width - 32;
    if (runs.empty()) ui::text("Nessuna run su questo world.", x, y, 17, col::dim);
    for (const auto& run : runs) {
        Rectangle row{x - 4, y - 6, w + 8, 56};
        bool hover = ui::input_enabled() && ui::mouse_in_clip() && CheckCollisionPointRec(GetMousePosition(), row);
        if (selected == run.seed || hover) DrawRectangleRounded(row, 0.2f, 6, col::panel_hi);
        if (hover) {
            ui::set_cursor(MOUSE_CURSOR_POINTING_HAND);
            if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) selected = run.seed, app->detail_scroll[1] = 0, PlaySound(app->snd.click);
        }
        std::string label;
        Color c = col::dim;
        state_of(run, label, c);
        ui::text(when(run.started), x + 6, y, 18, col::text, true);
        ui::text_right(label, x + w - 6, y, 16, c, true);
        std::string kind = run.exam ? "Sfida" : run.quick ? "Partita rapida" : run.lap > 0 ? "Victory lap " + std::to_string(run.lap) : "Run";
        ui::text(kind + "  ·  " + std::to_string(run.rooms.size()) + (run.rooms.size() == 1 ? " stanza" : " stanze") + "  ·  " + ui::fmt_time(run.study_seconds),
                 x + 6, y + 25, 15, col::dim);
        y += 62;
    }
    content_h = y - y0 + 20;
    ui::scroll_end(area, app->detail_scroll[0], content_h);
}

void draw_run_detail(Rectangle r, const RunRecord& run) {
    ui::panel(r);
    static float content_h = 0;
    Rectangle area{r.x + 12, r.y + 10, r.width - 24, r.height - 20};
    ui::scroll_begin(area, app->detail_scroll[1], content_h);
    float x = r.x + 24, y = r.y + 20 - app->detail_scroll[1], y0 = y, w = r.width - 48;
    std::string label;
    Color c = col::dim;
    state_of(run, label, c);
    ui::text(when(run.started), x, y, 22, col::text, true);
    ui::text_right(label, x + w, y + 2, 20, c, true);
    y += 34;
    std::string line = "Seed " + std::to_string(run.seed) + "  ·  studio " + ui::fmt_time(run.study_seconds);
    if (run.state == RunState::Completed && !run.exam) line += "  ·  score incassato " + ui::fmt_num(run.score, 0);
    if (run.state == RunState::Lost || run.state == RunState::Abandoned) line += "  ·  score perso " + ui::fmt_num(run.score, 0);
    ui::text(line, x, y, 16, col::dim);
    y += 24;
    if (!run.reason.empty()) y += ui::text_wrapped(run.reason, x, y, w, 16, col::dim) + 4;
    y += 12;
    ui::text("STANZE", x, y, 18, col::gold, true);
    y += 30;
    if (run.rooms.empty()) ui::text("Nessuna stanza completata.", x, y, 17, col::dim);
    for (const auto& room : run.rooms) {
        std::string what = room.interrupted ? "Non completata"
                         : room.kind == 0   ? "pagine " + std::to_string(room.from_page) + "-" + std::to_string(room.to_page)
                                            : std::to_string(room.correct) + " / " + std::to_string(room.exercises) + " giusti";
        ui::text(room_name(room), x, y, 18, room.interrupted ? col::orange : col::text, true);
        ui::text(what, x + w * 0.34f, y + 1, 16, col::dim);
        ui::text_right(when(room.t), x + w * 0.76f, y + 1, 16, col::dim);
        ui::text_right(ui::fmt_time(room.seconds), x + w, y, 18, col::text);
        y += 32;
    }
    content_h = y - y0 + 26;
    ui::scroll_end(area, app->detail_scroll[1], content_h);
}

} // namespace

void draw_debug_runs(double now) {
    float W = app_width(), H = float(GetScreenHeight());
    draw_title("GESTISCI RUN", app->has_world ? app->world.name : "");
    if (btn({W - 220, 30, 190, 50}, "< DEBUG", true, col::panel_hi, 20) || back_pressed()) {
        go(Screen::Debug);
        return;
    }
    float top = draw_world_picker(40, 124, W);
    if (!app->has_world) {
        ui::text_center("Scegli un world.", W / 2, top + 40, 22, col::orange);
        return;
    }
    const auto& runs = run_records(app->world.dir, now);
    static uint64_t selected = 0;
    auto it = std::find_if(runs.begin(), runs.end(), [](const RunRecord& r) { return r.seed == selected; });
    if (it == runs.end() && !runs.empty()) it = runs.begin(), selected = it->seed;
    float ph = H - top - 30;
    draw_run_list({40, top, W * 0.4f - 52, ph}, runs, selected);
    if (it != runs.end()) draw_run_detail({W * 0.4f + 12, top, W * 0.6f - 52, ph}, *it);
}

} // namespace sapp
