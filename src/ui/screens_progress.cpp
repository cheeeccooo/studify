// I progressi di un world a mano (Monitoraggio > Progressi): pagine, esercizi, Padrone, switch delle run, sfida. Valgono sopra le
// schede delle stanze, finché una stanza non rifà quella pagina o quell'esercizio. Barre, stella e diamante sono calcolati.
#include <algorithm>

#include <chrono>
#include <future>

#include "ai/types.hpp"
#include "ui/app_state.hpp"
#include "ui/math.hpp"

namespace sapp {

namespace {

std::string& selected_topic() {
    static std::string s;
    return s;
}

// Dopo un ritocco: si rifà tutto dalle schede, con i ritocchi sopra
void touched() {
    replay_from_disk(app->world, app->progress);
    refresh_inflation();
    save_all();
}

bool check_box(Rectangle box, bool on, Color c) {
    bool hover = ui::input_enabled() && ui::mouse_in_clip() && CheckCollisionPointRec(GetMousePosition(), box);
    DrawRectangleRounded(box, 0.25f, 6, on ? c : col::panel_hi);
    DrawRectangleRoundedLinesEx(box, 0.25f, 6, 1.5f, hover ? col::text : col::line);
    if (on) ui::text_center("x", box.x + box.width / 2, box.y + 1, 17, col::bg, true);
    if (!hover) return false;
    ui::set_cursor(MOUSE_CURSOR_POINTING_HAND);
    if (!IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) return false;
    PlaySound(app->snd.click);
    return true;
}

void draw_title_line(const std::string& s, float x, float y, float w, float size, Color c) {
    if (ui::has_latex(s)) ui::rich_text(s, x, y, w, size, c, 1);
    else ui::text(ui::ellipsize(s, w, size), x, y, size, c);
}

void draw_topics(Rectangle r, const World& w, const WorldProgress& p) {
    ui::panel(r);
    static float content_h = 0;
    Rectangle area{r.x + 12, r.y + 10, r.width - 24, r.height - 20};
    ui::scroll_begin(area, app->detail_scroll[0], content_h);
    float x = r.x + 16, y = r.y + 14 - app->detail_scroll[0], y0 = y, bw = r.width - 32;
    for (const auto& t : w.topics) {
        TopicBars b = topic_bars(w, p, t.id);
        Rectangle row{x - 4, y - 4, bw + 8, 50};
        bool hover = ui::input_enabled() && ui::mouse_in_clip() && CheckCollisionPointRec(GetMousePosition(), row);
        if (selected_topic() == t.id || hover) DrawRectangleRounded(row, 0.2f, 6, col::panel_hi);
        if (hover) {
            ui::set_cursor(MOUSE_CURSOR_POINTING_HAND);
            if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) selected_topic() = t.id, app->detail_scroll[1] = 0, PlaySound(app->snd.click);
        }
        draw_title_line(t.title, x + 4, y, bw - 12, 16, b.badge() == kBadgeDiamond ? col::green : col::text);
        ui::progress_bar({x + 4, y + 28, bw * 0.6f, 8}, b.all(), b.all() >= 1 ? col::green : col::purple);
        std::string right = std::to_string(b.pages_read) + "/" + std::to_string(b.pages_total) + " pag  " + std::to_string(b.core_done) + "/" + std::to_string(b.core_total) + " es";
        ui::text_right(right, x + bw - 6, y + 24, 14, col::dim);
        y += 56;
    }
    content_h = y - y0 + 16;
    ui::scroll_end(area, app->detail_scroll[0], content_h);
}

void draw_topic_detail(Rectangle r, const World& w, WorldProgress& p, bool locked) {
    const std::string id = selected_topic();
    ui::panel(r);
    static float content_h = 0;
    Rectangle area{r.x + 12, r.y + 10, r.width - 24, r.height - 20};
    ui::scroll_begin(area, app->detail_scroll[1], content_h);
    float x = r.x + 24, y = r.y + 18 - app->detail_scroll[1], y0 = y, cw = r.width - 48;
    const Topic* topic = w.topic(id);
    draw_title_line(topic ? topic->title : id, x, y, cw, 20, col::gold);
    y += 34;
    TopicBars b = topic_bars(w, p, id);
    ui::text(b.badge() == kBadgeDiamond ? "Diamante" : b.stars() ? std::to_string(b.stars()) + (b.stars() == 1 ? " stellina" : " stelline") : std::string("Nessuna icona"), x, y, 16, col::dim);
    y += 30;

    // Padrone e switch delle run
    bool mastered = p.mastered.count(id) > 0;
    ui::text("Padrone", x, y + 4, 18, col::text, true);
    bool m = mastered;
    if (!locked && ui::toggle({x + 110, y, 56, 30}, m)) {
        p.manual_mastered[id] = m;
        touched();
        mastered = m;
    }
    if (mastered) {
        bool in_runs = p.mastered[id];
        ui::text("Nelle run", x + 200, y + 4, 18, col::text, true);
        if (!locked && ui::toggle({x + 310, y, 56, 30}, in_runs)) {
            p.mastered[id] = in_runs;
            touched();
        }
    }
    y += 46;

    ui::text("PAGINE", x, y, 16, col::gold, true);
    bool all_read = b.pages_read == b.pages_total && b.pages_total;
    if (btn({x + cw - 190, y - 6, 190, 30}, all_read ? "TUTTE NON LETTE" : "TUTTE LETTE", !locked && b.pages_total, col::panel_hi, 13)) {
        for (const auto& pg : w.pages)
            if (pg.topic == id) p.manual_pages[page_key(pg)] = !all_read;
        touched();
    }
    y += 32;
    float col_w = 92;
    float px = x;
    for (int i = 0; i < int(w.pages.size()); ++i) {
        const Page& pg = w.pages[size_t(i)];
        if (pg.topic != id) continue;
        if (px + col_w > x + cw) px = x, y += 32;
        bool read = page_read(w, p, i);
        if (check_box({px, y, 22, 22}, read, col::green) && !locked) {
            p.manual_pages[page_key(pg)] = !read;
            touched();
        }
        ui::text("p. " + std::to_string(pg.page), px + 28, y + 2, 15, col::text);
        px += col_w;
    }
    y += 44;

    ui::text("ESERCIZI", x, y, 16, col::gold, true);
    ui::text("essenziali prima", x + 92, y + 1, 14, col::dim);
    y += 30;
    std::vector<const Exercise*> list;
    for (const auto& e : w.exercises)
        if (!e.generated && exercise_topic(w, e) == id) list.push_back(&e);
    std::stable_sort(list.begin(), list.end(), [](const Exercise* a, const Exercise* b) { return a->core && !b->core; });
    if (list.empty()) ui::text("Nessun esercizio di questo argomento.", x, y, 16, col::dim), y += 24;
    Rectangle view = area;
    for (const Exercise* e : list) {
        if (y + 30 > view.y && y < view.y + view.height) { // sono centinaia: si disegnano solo quelle in vista
            ui::text(ui::ellipsize((e->core ? "* " : "   ") + (e->label.empty() ? e->id : e->label), cw - 330, 15), x, y + 4, 15, e->core ? col::text : col::dim);
            auto it = p.exercises.find(e->id);
            int state = it == p.exercises.end() ? 0 : it->second ? 1 : 2;
            static const char* names[3] = {"MAI", "GIUSTO", "SBAGLIATO"};
            static const Color colors[3] = {col::panel_hi, col::green, col::red};
            float bx = x + cw - 310;
            for (int k = 0; k < 3; ++k) {
                if (btn({bx, y, 100, 26}, names[k], !locked, state == k ? colors[k] : col::panel, 12) && state != k) {
                    if (k == 0) p.manual_exercises.erase(e->id), p.manual_untried.insert(e->id);
                    else p.manual_exercises[e->id] = k == 1, p.manual_untried.erase(e->id);
                    touched();
                }
                bx += 104;
            }
        }
        y += 32;
    }
    content_h = y - y0 + 24;
    ui::scroll_end(area, app->detail_scroll[1], content_h);
}

} // namespace

void draw_debug_progress(double /*now*/) {
    float W = app_width(), H = float(GetScreenHeight());
    draw_title("PROGRESSI", app->has_world ? app->world.name : "");
    if (btn({W - 280, 30, 250, 50}, "< MONITORAGGIO", true, col::panel_hi, 20) || back_pressed()) {
        go(Screen::Monitor);
        return;
    }
    float top = draw_world_picker(40, 124, W);
    if (!app->has_world) {
        ui::text_center("Scegli un world.", W / 2, top + 40, 22, col::orange);
        return;
    }
    const World& w = app->world;
    WorldProgress& p = app->progress;
    // Una run in corso sta usando questi dati
    bool locked = app->has_run && run_active() && app->game.run.world_dir == w.dir;
    if (locked) ui::text("C'è una run in corso su questo world: si può solo guardare.", W * 0.4f, 96, 16, col::orange);
    // La sfida
    bool won = p.demiurge_defeated;
    ui::text(w.quick ? "Enigmista finale battuto" : "Sfida al Demiurgo vinta", W * 0.4f, top + 4, 18, col::text, true);
    if (!locked && ui::toggle({W * 0.4f + 260, top, 56, 30}, won)) {
        p.manual_demiurge = won ? 1 : 0;
        touched();
    }
    // I tipi degli esercizi: il Demiurgo li assegna in sottofondo
    static std::future<ai::TypesResult> job;
    static std::string job_dir;
    float tx = 40, tw = W * 0.4f - 52;
    int missing = ai::exercises_without_type(w);
    if (job.valid()) {
        btn({tx, top, tw, 34}, "IL DEMIURGO ASSEGNA I TIPI...", false, col::purple, 14);
        if (job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            ai::TypesResult r = job.get();
            show_toast(r.ok ? "Tipi assegnati: " + std::to_string(r.types) : r.error, 6);
            if (r.ok && app->has_world && app->world.dir == job_dir && !run_active()) { // world.json è cambiato
                std::string dir = app->world.dir;
                app->has_world = false;
                open_world(dir);
                app->world_cache.erase(dir);
                return;
            }
        }
    } else if (missing > 0) {
        if (btn({tx, top, tw, 34}, "ASSEGNA I TIPI (" + std::to_string(missing) + " ESERCIZI)", !app->claude_version.empty() && !locked, col::purple, 14)) {
            job_dir = w.dir;
            job = std::async(std::launch::async, [root = app->root, dir = w.dir, settings = app->settings] { return ai::assign_exercise_types(root, dir, settings); });
        }
    } else {
        ui::text(std::to_string(w.types.size()) + " tipi di esercizi", tx, top + 8, 16, col::dim);
    }
    top += 44;
    float ph = H - top - 30;
    if (w.topics.empty()) return;
    if (!w.topic(selected_topic())) selected_topic() = w.topics.front().id;
    draw_topics({40, top, W * 0.4f - 52, ph}, w, p);
    draw_topic_detail({W * 0.4f + 12, top, W * 0.6f - 52, ph}, w, p, locked);
}

} // namespace sapp
