// Le sessioni di studio su un argomento, fuori dalle run: la lettura (le pagine con il tasto LETTA, il cronometro) e, alla
// fine di ogni sessione, quanto ci si è distratti, che decide lo score.
#include <algorithm>
#include <cmath>
#include <filesystem>

#include "ui/app_state.hpp"
#include "ui/math.hpp"

namespace fs = std::filesystem;

namespace sapp {

namespace {

bool page_marked(const Room& room, int i) { return std::find(room.pages_read.begin(), room.pages_read.end(), i) != room.pages_read.end(); }

// Porta la vista su una pagina della sessione, cambiando tratto del PDF se serve
void show_page(const std::vector<Segment>& segs, int i) {
    const Page& pg = app->world.pages[size_t(i)];
    for (size_t k = 0; k < segs.size(); ++k)
        if (segs[k].source == pg.source && pg.page >= segs[k].first && pg.page <= segs[k].last) {
            if (int(k) != app->room_segment) app->room_segment = int(k), app->room_view_key.clear();
            if (app->room_view_key.empty()) {
                std::string pdf = app->world.resolve(pg.source);
                if (!pdf.empty() && fs::path(pdf).extension() == ".pdf") {
                    ui::pdf_open(app->room_view, pdf, pg.page - 1, segs[k].first - 1, segs[k].last - 1);
                    app->room_view_key = "sessione:" + std::to_string(app->room_segment);
                }
            } else {
                ui::pdf_goto(app->room_view, pg.page - 1);
            }
            return;
        }
}

} // namespace

void draw_session_reading(double now) {
    Run& r = app->game.run;
    Room& room = r.room;
    float W = app_width(), H = float(GetScreenHeight());
    float sw = 340, x = 24, top = 116, w = sw - 24;
    auto segs = room_segments(room);
    if (segs.empty()) return;
    app->room_segment = std::clamp(app->room_segment, 0, int(segs.size()) - 1);
    if (app->room_view_key.rfind("sessione:", 0) != 0) {
        app->room_view_key.clear();
        show_page(segs, room.pages.front());
    }
    const Segment& seg = segs[size_t(app->room_segment)];
    std::string pdf = app->world.resolve(seg.source);
    bool reader = !pdf.empty() && fs::path(pdf).extension() == ".pdf";

    // A destra il PDF, o il libro di carta
    float ct = top;
    if (reader) {
        app->room_view.hl_from = seg.first - 1;
        app->room_view.hl_to = seg.last - 1;
        ui::pdf_draw(app->room_view, {sw + 16, ct, W - sw - 32, H - ct - 16});
    } else {
        std::string book = seg.source.rfind("cartaceo:", 0) == 0 ? "«" + seg.source.substr(9) + "»" : fs::path(seg.source).filename().string();
        ui::text_center("Leggi sul libro", sw + (W - sw) / 2, H / 2 - 40, 34, col::gold, true);
        ui::text_center(book, sw + (W - sw) / 2, H / 2 + 6, 20, col::dim);
    }

    // A sinistra: l'argomento, il cronometro, le pagine
    float y = top;
    ui::text(r.session_review ? "RIPASSO" : "STUDIO", x, y, 18, col::gold, true);
    ui::text_right(std::to_string(room.pages_read.size()) + " / " + std::to_string(room.pages.size()), x + w, y, 18, col::text, true);
    y += 26;
    if (const Topic* tp = app->world.topic(r.session_topic))
        y += (ui::has_latex(tp->title) ? ui::rich_text(tp->title, x, y, w, 17, col::text, 2) : ui::text_wrapped(tp->title, x, y, w, 17, col::text, 2)) + 8;
    ui::clock(ui::fmt_time(room.clock.elapsed(now)), x, y, 56, col::text);
    y += 70;
    ui::text("stima " + ui::fmt_duration(room.est_minutes), x, y, 15, col::dim);
    y += 26;

    // Le pagine: si legge, si segna LETTA (RIPASSATA nel ripasso), si passa alla prossima
    constexpr float kFootH = 84;
    Rectangle list{x - 4, y, w + 8, H - y - kFootH - 124};
    static float content_h = 0;
    float& scroll = app->detail_scroll[0];
    ui::scroll_begin(list, scroll, content_h);
    float ly = list.y - scroll, y0 = ly;
    int in_view = reader ? app->room_view.current + 1 : -1;
    for (size_t k = 0; k < room.pages.size(); ++k) {
        int i = room.pages[k];
        const Page& pg = app->world.pages[size_t(i)];
        bool done = page_marked(room, i), here = pg.source == seg.source && pg.page == in_view;
        if (here) DrawRectangleRounded({list.x, ly - 3, list.width - 8, 38}, 0.25f, 6, col::panel_hi);
        std::string label = "p. " + std::to_string(ui::pdf_printed_page(app->world.resolve(pg.source), pg.page));
        Rectangle row{x, ly, w * 0.5f, 32};
        bool hover = ui::input_enabled() && ui::mouse_in_clip() && CheckCollisionPointRec(GetMousePosition(), row);
        ui::text(label, x + 6, ly + 6, 18, done ? col::green : col::text, here);
        if (hover) {
            ui::set_cursor(MOUSE_CURSOR_POINTING_HAND);
            if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) show_page(segs, i);
        }
        // Si leggono in ordine: il tasto è sbiadito finché non si è letta la precedente. Nel ripasso: RIPASSATA e quante volte
        bool can = session_page_can_toggle(room, i);
        std::string yes = "LETTA", ask = "LETTA?";
        if (r.session_review) {
            auto it = app->progress.page_reviews.find(page_key(pg));
            int before = it == app->progress.page_reviews.end() ? 0 : it->second;
            yes = "RIPASSATA " + std::to_string(before + 1);
            ask = "RIPASSATA ?";
        }
        float mw = r.session_review ? 150 : 110;
        Rectangle mark{x + w - mw - 8, ly, mw, 32};
        if (done && !can) { // letta, con altre lette dopo: resta verde e ferma
            DrawRectangleRounded(mark, 0.25f, 8, col::green);
            Vector2 m = ui::measure(yes, 15, true);
            ui::text(yes, mark.x + (mark.width - m.x) / 2, mark.y + (mark.height - m.y) / 2, 15, col::bg, true);
        } else if (btn(mark, done ? yes : ask, can, done ? col::green : col::blue, 15)) {
            toggle_session_page(r, i);
            if (!done && k + 1 < room.pages.size()) show_page(segs, room.pages[k + 1]); // appena letta, si va alla prossima
            save_all();
        }
        ly += 40;
    }
    content_h = ly - y0 + 8;
    ui::scroll_end(list, scroll, content_h);

    bool any = !room.pages_read.empty();
    if (btn({x, H - 116 - 84, w, 72}, any ? "FINE" : "ESCI", true, any ? col::green : col::panel_hi, 26)) {
        finish_theory_session(app->game, now);
        if (r.phase == Phase::Completed) end_topic_session();
        else save_all();
    }
}

// Cinque pallini: la metà sinistra di ognuno vale mezzo
void draw_session_end(double now) {
    Run& r = app->game.run;
    if (r.master) {
        draw_master_end(now);
        return;
    }
    static uint64_t for_seed = 0;
    static int chosen = 0;
    if (for_seed != r.seed) for_seed = r.seed, chosen = 0;
    float W = app_width(), H = float(GetScreenHeight()), cx = W / 2;
    Rectangle a{cx - 330, H / 2 - 220, 660, 440};
    ui::panel(a);
    float y = a.y + 30;
    ui::text_center("QUANTO TI SEI DISTRATTO?", cx, y, 34, col::gold, true);
    y += 56;
    const RoomCard& c = r.session_card;
    ui::text_center("Tempo " + ui::fmt_time(c.seconds) + "   ·   stima " + ui::fmt_duration(r.room.est_minutes), cx, y, 20, col::dim);
    y += 56;
    constexpr float kR = 30, kGap = 84;
    float x0 = cx - 2 * kGap;
    Vector2 mouse = GetMousePosition();
    int hovered = -1;
    for (int i = 0; i < 5; ++i) {
        Vector2 o{x0 + float(i) * kGap, y + kR};
        if (ui::input_enabled() && CheckCollisionPointCircle(mouse, o, kR + 4)) hovered = 2 * i + (mouse.x < o.x ? 1 : 2);
    }
    int shown = hovered >= 0 ? hovered : chosen;
    for (int i = 0; i < 5; ++i) {
        Vector2 o{x0 + float(i) * kGap, y + kR};
        DrawCircleV(o, kR, col::panel_hi);
        int fill = std::clamp(shown - 2 * i, 0, 2);
        Color dot = shown >= 7 ? col::red : shown >= 4 ? col::orange : col::gold;
        if (fill == 2) DrawCircleV(o, kR, dot);
        else if (fill == 1) DrawCircleSector(o, kR, 90, 270, 32, dot);
        DrawCircleLinesV(o, kR, col::line);
    }
    if (hovered >= 0) {
        ui::set_cursor(MOUSE_CURSOR_POINTING_HAND);
        if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) chosen = hovered, PlaySound(app->snd.click);
    }
    y += 2 * kR + 20;
    if (btn({cx - 110, y, 220, 40}, "NIENTE DISTRAZIONI", chosen != 0, col::panel_hi, 15)) chosen = 0;
    y += 62;
    ui::text_center("Score: +" + ui::fmt_num(session_score(r, shown), 1), cx, y, 30, col::gold, true);
    y += 54;
    if (btn({cx - 170, y, 340, 64}, "CONFERMA", true, col::green, 26) || enter_pressed()) {
        close_session(app->game, now_s(), chosen);
        PlaySound(app->snd.coin);
        show_toast(session_sandbox() ? "Modalità debug: la sessione non è salvata" : "Sessione salvata: +" + ui::fmt_num(c.score, 1) + " score", 4);
        end_topic_session();
    }
}

} // namespace sapp
