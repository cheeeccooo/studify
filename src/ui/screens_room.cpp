// Le stanze della run e la loro autocorrezione: teoria (il PDF nell'app, o la pagina a cui arrivare sul libro),
// esercizi sul PDF (testi e soluzioni composti dalle pagine delle fonti) e il cartellino, il cronometro e la conferma
// che hanno in comune. Gli esercizi trascritti sono in screens_quiz.cpp, la sfida al Demiurgo in screens_exam.cpp.
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <future>
#include <vector>

#include "ai/process.hpp"
#include "ui/app_state.hpp"

namespace fs = std::filesystem;

namespace sapp {

// Le pagine della stanza raggruppate per file (di solito uno solo).
std::vector<Segment> room_segments(const Room& room) {
    std::vector<Segment> out;
    if (!room.pages.empty()) { // una sessione: pagine scelte, un segmento per ogni tratto di fila
        for (int i : room.pages) {
            const Page& p = app->world.pages[size_t(i)];
            if (out.empty() || out.back().source != p.source || p.page != out.back().last + 1) out.push_back({p.source, p.page, p.page});
            else out.back().last = p.page;
        }
        return out;
    }
    for (int i = room.from_page; i < room.to_page && i < int(app->world.pages.size()); ++i) {
        const Page& p = app->world.pages[size_t(i)];
        if (out.empty() || out.back().source != p.source) out.push_back({p.source, p.page, p.page});
        else out.back().first = std::min(out.back().first, p.page), out.back().last = std::max(out.back().last, p.page);
    }
    return out;
}

bool room_has_reader(const Room& room) {
    auto segs = room_segments(room);
    if (segs.empty()) return false;
    std::string pdf = app->world.resolve(segs[0].source);
    return !pdf.empty() && fs::path(pdf).extension() == ".pdf";
}

std::string room_title(const Room& room) {
    if (app->game.run.final_boss) return app->game.run.real_exam.empty() ? "IL DEMIURGO" : "PROVA REALE";
    if (app->game.run.master) return "IL PADRONE";
    if (app->game.run.session) return app->game.run.session_review ? "RIPASSO" : "ESERCIZIO";
    if (room.exam) return "L'ENIGMISTA"; // simulazione d'esame: per forza a tempo
    if (room.boss) return room.kind == RoomKind::Theory ? "BOSS · TEORIA" : room.kind == RoomKind::Reading ? "BOSS · LETTURA ESERCIZI" : room.kind == RoomKind::Lives ? "BOSS · A VITE" : "BOSS · A TEMPO";
    std::string big = room.size == RoomSize::Big ? " · GRANDE" : "";
    if (room.kind == RoomKind::Lives) return "ESERCIZI A VITE" + big;
    if (room.kind == RoomKind::Exercises) return "ESERCIZI A TEMPO" + big;
    if (room.kind == RoomKind::Reading) return "LETTURA ESERCIZI" + big;
    return "TEORIA" + big;
}

// L'etichetta HARDCORE che pulsa, accanto al titolo della stanza. Ritorna la larghezza
static float draw_hardcore_badge(float x, float y) {
    if (!app->game.run.room.hardcore) return 0;
    float pulse = 0.5f + 0.5f * std::sin(float(GetTime()) * 6);
    Vector2 m = ui::measure("HARDCORE", 16, true);
    Rectangle b{x, y - 3, m.x + 18, 24};
    DrawRectangleRounded(b, 0.35f, 6, ColorLerp(Color{150, 20, 24, 255}, Color{220, 40, 40, 255}, pulse));
    DrawRectangleRoundedLinesEx(b, 0.35f, 6, 2, col::gold);
    ui::text("HARDCORE", x + 9, y, 16, col::text, true);
    if (ui::input_enabled() && CheckCollisionPointRec(GetMousePosition(), b))
        ui::tooltip(app->game.run.room.kind == RoomKind::Lives ? "Hardcore: ogni errore costa un cuore intero  ·  +50% score, +1 token"
                                                                : "Hardcore: 30% di tempo in meno  ·  +50% score, +1 token",
                    x, y + 28, Color{255, 120, 110, 255});
    return b.width + 8;
}

float draw_room_banner(float x, float w, const std::string& title_in) {
    const Run& r = app->game.run;
    const Room& room = r.room;
    std::string title = title_in.empty() ? room_title(room) : title_in;
    Color c = r.final_boss || room.boss ? col::purple : room.hardcore ? Color{235, 70, 60, 255} : col::gold;
    // Il Demiurgo (oro che scintilla) e l'Enigmista (verde): accanto al titolo il loro simbolo, non gli orologi
    bool master = r.master, demiurgo = r.final_boss, enigmista = room.exam && !master;
    float t = float(GetTime());
    if (enigmista) c = col::green;
    if (master) c = col::gold;
    if (demiurgo) c = ColorLerp(col::gold, Color{255, 246, 200, 255}, 0.5f + 0.5f * std::sin(t * 2.6f));
    float y = 112, h = 46;
    Vector2 m = ui::measure(title, 30, true);
    float hc = room.hardcore ? ui::measure("HARDCORE", 16, true).x + 30 : 0;
    float bw = m.x + 112 + hc;
    float bx = x + (w - bw) / 2;
    DrawRectangleRounded({bx, y, bw, h}, 0.4f, 8, col::panel);
    DrawRectangleRoundedLinesEx({bx, y, bw, h}, 0.4f, 8, 2, Fade(c, 0.7f));
    auto symbol = [&](Vector2 p) {
        if (master) draw_crown(p, 13, col::gold);
        else if (demiurgo) draw_demiurgo(p, 15, false);
        else if (enigmista) draw_enigmista({p.x, p.y + 3}, 13, false);
        else draw_room_symbol(room.kind, p, 10);
    };
    symbol({bx + 30, y + h / 2});
    ui::text(title, bx + 56, y + (h - m.y) / 2, 30, c, true);
    symbol({bx + 56 + m.x + 28, y + h / 2});
    if (demiurgo) // le scintille: stelline a quattro punte che si accendono e si spengono lungo il cartellino
        for (int k = 0; k < 6; ++k) {
            float a = std::sin(t * 1.7f + float(k) * 1.9f);
            if (a <= 0) continue;
            float s = 3 + 5 * a * a, sx = bx + 50 + std::fmod(float(k) * 97.f + 31.f, std::max(1.f, bw - 100)), sy = k % 2 ? y + 5 : y + h - 5;
            Color sc = Fade(Color{255, 248, 210, 255}, a);
            DrawTriangle({sx, sy - s}, {sx - s * 0.22f, sy}, {sx + s * 0.22f, sy}, sc);
            DrawTriangle({sx, sy + s}, {sx + s * 0.22f, sy}, {sx - s * 0.22f, sy}, sc);
            DrawTriangle({sx - s, sy}, {sx, sy + s * 0.22f}, {sx, sy - s * 0.22f}, sc);
            DrawTriangle({sx + s, sy}, {sx, sy - s * 0.22f}, {sx, sy + s * 0.22f}, sc);
        }
    if (room.hardcore) draw_hardcore_badge(bx + 56 + m.x + 56, y + 14);
    // Quanto conta la stanza per le velocità: accanto al cartellino, dove c'è posto (o in alto, dopo i coins)
    const Run& rr = app->game.run;
    if ((rr.phase == Phase::Room || rr.phase == Phase::Correction) && !rr.final_boss && !rr.session) {
        float need = kRateSwitchW + 24;
        if (bx - x >= need) room_rate_switch(x + 4, y);
        else if (x + w - (bx + bw) >= need) room_rate_switch(x + w - kRateSwitchW - 4, y);
        else app->rate_switch_in_hud = true;
    }
    return y + h + 10;
}

float draw_room_clock(float x, float y, float w, double now, float size) {
    const Run& r = app->game.run;
    const Room& room = r.room;
    double el = room_elapsed(r, now);
    if (room.exam) return draw_exam_countdown(x, y, w, el, size);
    float y0 = y;
    if (room.kind == RoomKind::Lives) {
        ui::clock(ui::fmt_time(el), x, y, size, col::text);
        y += size + 10;
        ui::text_wrapped("Nessun tempo da battere: ogni esercizio sbagliato costa mezzo cuore.", x, y, w, 16, col::orange, 2);
        return y + 46 - y0;
    }
    bool revealed = time_revealed(r);
    ui::clock(ui::fmt_time(el), x, y, size, revealed ? col::red : col::text);
    y += size + 10;
    if (r.master) {
        ui::text("Durata della prova: " + ui::fmt_time(room.hidden_seconds), x, y, 17, col::gold, true);
    } else if (revealed) {
        ui::text("Tempo da battere: " + ui::fmt_time(room.hidden_seconds), x, y, 17, col::red, true);
        ui::text("prossimo mezzo cuore tra " + ui::fmt_left(room.hidden_seconds * (room.halves_lost + 1) - el), x, y + 22, 16, col::red);
    } else {
        if (!app->game.run.session) ui::text("Tempo da battere: ???", x, y, 17, col::dim); // fuori dalle run non c'è
    }
    return y + 46 - y0;
}

void submit_exercise_room(double now) {
    clear_room(app->game, now); // il tempo si ferma: si passa all'autocorrezione
    app->room_view.path.clear(); // il PDF a destra passa alle soluzioni
    PlaySound(app->snd.click);
    save_all();
}

// Stanza di teoria o di lettura esercizi finita: i premi dal core, il riepilogo e la fanfara
void clear_current_room(double now) {
    ask_distraction(now, [](double at) {
        app->last_clear = clear_room(app->game, at);
        app->overlay = Overlay::Clear;
        app->overlay_t0 = at;
        if (!app->last_clear.not_studied) {
            PlaySound(app->snd.fanfare);
            if (app->last_clear.megatoken) PlaySound(app->snd.coin);
            spawn_confetti(app->last_clear.beaten ? 180 : 70);
        }
        save_all();
    });
}

// Stanza con il PDF nell'app: colonna a sinistra, documento a destra.
static bool draw_room_reader(double now) {
    Run& r = app->game.run;
    const Room& room = r.room;
    if (!room_has_reader(room)) return false;
    auto segs = room_segments(room);
    app->room_segment = std::clamp(app->room_segment, 0, int(segs.size()) - 1);
    const Segment& seg = segs[size_t(app->room_segment)];
    std::string pdf = app->world.resolve(seg.source);

    std::string key = std::to_string(r.seed) + ":" + std::to_string(room.from_page) + ":" + std::to_string(app->room_segment);
    if (app->room_view_key != key) {
        app->room_view_key = key;
        // Si riparte dalla pagina a cui si era arrivati, se l'app è stata chiusa a metà stanza
        int page = seg.first - 1;
        const auto& saved = app->room_ui;
        if (saved.value("key", std::string()) == room_id(r) && saved.value("segment", 0) == app->room_segment)
            page = std::max(page, saved.value("page", page));
        ui::pdf_open(app->room_view, pdf, page, seg.first - 1, seg.last - 1);
    }
    // L'obiettivo può cambiare a stanza aperta (il Dado): cornice e fine lo seguono, la pagina letta resta
    app->room_view.hl_from = seg.first - 1;
    app->room_view.hl_to = seg.last - 1;

    float W = app_width(), H = float(GetScreenHeight());
    float sw = 340, x = 24, top = 116, w = sw - 24;
    float ct = draw_room_banner(sw + 16, W - sw - 32);
    ui::pdf_draw(app->room_view, {sw + 16, ct, W - sw - 32, H - ct - 16});
    // Tasti rapidi, in alto a destra nella barra del PDF: inizio e fine della stanza (la fine a metà vista)
    {
        float bx = W - 16 - 8 - 2 * 142;
        if (btn({bx, ct + 6, 136, 34}, "< INIZIO", true, col::green, 15)) ui::pdf_goto(app->room_view, seg.first - 1);
        if (btn({bx + 142, ct + 6, 136, 34}, "FINE >", true, col::gold, 15)) ui::pdf_goto_end(app->room_view, seg.last - 1);
    }
    if (room.calibration) ui::text("calibrazione", x, top + 4, 18, col::dim, true);
    // Numeri come sono stampati sulle pagine (un capitolo estratto da un libro parte da più avanti)
    const Page& last = page_at(room.to_page - 1);
    const Page& first = page_at(room.from_page);
    ui::text("Arriva a pagina " + std::to_string(ui::pdf_printed_page(pdf, last.page)), x, top + 28, 34, col::gold, true);
    ui::text("da p. " + std::to_string(ui::pdf_printed_page(pdf, first.page)) + "  ·  " +
                 std::to_string(room.to_page - room.from_page) + " pagine",
             x, top + 70, 18, col::dim);
    float y = top + 98;
    if (const Topic* tp = app->world.topic(last.topic))
        y += ui::has_latex(tp->title) ? ui::rich_text(tp->title, x, y, w, 17, col::text, 2) : ui::text_wrapped(tp->title, x, y, w, 17, col::text, 2);
    if (segs.size() > 1) {
        y += 6;
        for (size_t i = 0; i < segs.size(); ++i) {
            std::string name = "file " + std::to_string(i + 1) + ": p. " + std::to_string(segs[i].first) + "-" +
                               std::to_string(segs[i].last);
            if (btn({x, y, w, 34}, name, int(i) != app->room_segment, col::panel_hi, 15)) app->room_segment = int(i);
            y += 40;
        }
    }

    y += 12 + draw_room_clock(x, y + 12, w, now, 72) + 14;
    double el = room_elapsed(r, now);

    bool ok = can_clear(app->game, now);
    std::string label = ok ? "CLEARED ROOM" : "CLEARED (tra " + ui::fmt_left(kMinRoomSeconds - el) + ")";
    if (btn({x, y, w, 72}, label, ok, col::green, 26) || (ok && enter_pressed())) clear_current_room(now);
    y += 90;
    draw_secondary_actions(now, y, true, x, w);
    return true;
}

// Stanza di teoria senza il PDF nell'app (libro di carta, o file che non è un PDF): la pagina a cui arrivare, grande
static void draw_theory_paper(double now) {
    const float top = kRunContentTop;
    Run& r = app->game.run;
    const Room& room = r.room;
    float W = app_width(), cx = W / 2;
    draw_room_banner(0, W);
    if (room.calibration) ui::text_center("calibrazione", cx, top, 22, col::dim, true);
    const Page& last = page_at(room.to_page - 1);
    const Page& first = page_at(room.from_page);
    std::string pdf = app->world.resolve(first.source);
    // Libro di carta: si legge sul libro, con i numeri di pagina stampati
    bool paper = first.source.rfind("cartaceo:", 0) == 0;
    ui::text_center((paper ? "Leggi sul libro fino a pagina " : "Arriva a pagina ") +
                        std::to_string(ui::pdf_printed_page(pdf, last.page)),
                    cx, top + 30, 50, col::gold, true);
    std::string sub = "da pagina " + std::to_string(ui::pdf_printed_page(pdf, first.page)) + "  ·  " +
                      std::to_string(room.to_page - room.from_page) + " pagine  ·  " +
                      (paper ? "«" + first.source.substr(9) + "»" : std::filesystem::path(first.source).filename().string());
    ui::text_center(sub, cx, top + 88, 20, col::dim);
    if (!pdf.empty() && btn({W - 210, top + 26, 180, 46}, "APRI FILE", true, col::blue, 20)) proc::open_with_system(pdf);
    if (const Topic* tp = app->world.topic(last.topic)) ui::rich_line(tp->title, cx - ui::rich_width(tp->title, 20) / 2, top + 114, 20, col::text);

    double el = room_elapsed(r, now);
    bool revealed = time_revealed(r);
    ui::clock_center(ui::fmt_time(el), cx, top + 148, 104, revealed ? col::red : col::text);
    if (revealed) {
        double next = room.hidden_seconds * (room.halves_lost + 1) - el;
        ui::text_center("Tempo da battere: " + ui::fmt_time(room.hidden_seconds) + "   ·   prossimo mezzo cuore tra " +
                            ui::fmt_left(next),
                        cx, top + 262, 22, col::red);
    } else {
        ui::text_center("Tempo da battere: ???", cx, top + 262, 22, col::dim);
    }

    bool ok = can_clear(app->game, now);
    std::string label = ok ? "CLEARED ROOM" : "CLEARED ROOM (tra " + ui::fmt_left(kMinRoomSeconds - el) + ")";
    if (btn({cx - 200, top + 306, 400, 84}, label, ok, col::green, 30) || (ok && enter_pressed())) clear_current_room(now);
    draw_secondary_actions(now, top + 410, true);
}

// Compone (una volta per stanza) il PDF dei testi e quello delle soluzioni.
void prepare_exercise_pdfs() {
    Run& r = app->game.run;
    std::string key = std::to_string(r.seed) + "_" + std::to_string(r.rooms_generated) + (r.final_boss ? "_final" : "");
    if (app->ex_key == key) return;
    app->ex_key = key;
    // Stanza nuova: niente elaborato o voto rimasti da quella prima
    app->exam_files.clear();
    app->grade.reset();
    app->self_grade = false;
    app->exam_view = ExamView::Exam;
    if (r.final_boss && r.final_dir.empty()) { // la prova finta: solo i quesiti usati, in LaTeX, compilati in PDF
        fs::path dir = fs::path(app->world.dir) / "boss" / "prova_finta";
        write_exam_tex(dir.string());
        app->ex_pdf = (dir / "prova_finta.pdf").string();
        app->sol_pdf = (dir / "soluzioni_finte.pdf").string();
        app->fake_exam_job = std::async(std::launch::async, [d = dir.string()] {
            bool a = ai::compile_tex(d, "prova_finta"), b = ai::compile_tex(d, "soluzioni_finte");
            return a && b;
        });
        app->marks.assign(r.room.exercises.size(), -1);
        app->self_points.assign(r.room.exercises.size(), -1);
        app->ex_scroll = 0;
        app->show_solutions = true;
        return;
    }
    if (r.final_boss && !r.final_dir.empty()) { // la prova è già scritta e compilata
        app->ex_pdf = (fs::path(r.final_dir) / "prova.pdf").string();
        app->sol_pdf = (fs::path(r.final_dir) / "soluzioni.pdf").string();
        app->marks.assign(r.room.exercises.size(), -1);
        app->self_points.assign(r.room.exercises.size(), -1);
        app->ex_scroll = 0;
        app->show_solutions = true;
        return;
    }
    fs::path dir = fs::path(app->world.dir) / "rooms";
    std::error_code ec;
    fs::create_directories(dir, ec);
    app->ex_pdf = (dir / (key + "_esercizi.pdf")).string();
    app->sol_pdf = (dir / (key + "_soluzioni.pdf")).string();
    std::vector<st::pdf::Part> ex, sol;
    for (const auto& id : r.room.exercises) {
        const Exercise* e = app->world.exercise(id);
        if (!e) continue;
        std::string src = app->world.resolve(e->source);
        // Un esercizio AGGIUNTO esiste solo in LaTeX, senza pagine: nel PDF della stanza non c'è (si fa dall'elenco)
        if (fs::path(src).extension() != ".pdf") continue;
        int span = std::max(0, e->end_page - e->page);
        ex.push_back({src, e->page, e->page + span});
        if (!e->solution_source.empty() && e->solution_page > 0)
            sol.push_back({app->world.resolve(e->solution_source), e->solution_page,
                           e->solution_end_page > 0 ? e->solution_end_page : e->solution_page + span + 1});
        else
            sol.push_back({src, e->page, e->page + span}); // senza soluzione: si rivede il testo
    }
    app->marks.assign(r.room.exercises.size(), -1);
    app->self_points.assign(r.room.exercises.size(), -1);
    // Autocorrezione già segnata prima di una chiusura: torna com'era
    if (app->room_ui.value("key", std::string()) == room_id(r)) {
        auto saved = app->room_ui.value("marks", std::vector<int>{});
        if (saved.size() == app->marks.size()) app->marks = saved;
    }
    app->ex_scroll = 0;
    app->show_solutions = true;
    if (auto* pr = ui::pdf_renderer()) {
        pr->compose(app->ex_pdf, ex);
        pr->compose(app->sol_pdf, sol);
    }
}

// Stato del PDF di una stanza: quelli del boss finale sono già pronti su disco.
st::pdf::Composed composed_of(const std::string& pdf) {
    if (app->game.run.final_boss) {
        st::pdf::Composed c;
        if (app->fake_exam_job.valid() && app->fake_exam_job.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return c; // la prova finta si sta compilando
        c.done = true;
        c.ok = fs::exists(pdf);
        if (!c.ok) c.error = "file mancante";
        return c;
    }
    auto* pr = ui::pdf_renderer();
    return pr ? pr->composed(pdf) : st::pdf::Composed{};
}

// Il PDF composto della stanza, o l'attesa (e l'errore) della composizione
void draw_exercise_view(Rectangle area, const std::string& pdf, const st::pdf::Composed& c) {
    if (!c.done) {
        DrawRectangleRec(area, Color{14, 11, 12, 255});
        ui::text_center("Preparo il PDF della stanza...", area.x + area.width / 2, area.y + 60, 20, col::dim);
        return;
    }
    if (!c.ok) {
        DrawRectangleRec(area, Color{14, 11, 12, 255});
        ui::text_center("PDF non disponibile: " + c.error, area.x + area.width / 2, area.y + 60, 20, col::red);
        return;
    }
    if (app->room_view.path != pdf) ui::pdf_open(app->room_view, pdf, 0);
    ui::pdf_draw(app->room_view, area);
}

// Elenco degli esercizi nella colonna: clic per andare al testo (o alla soluzione)
static float draw_exercise_list(float x, float y, float w, float max_h, bool correction, const st::pdf::Composed& c) {
    Run& r = app->game.run;
    float row = correction ? 60 : 50, h = std::min(std::max(row, max_h), row * float(r.room.exercises.size()));
    Rectangle area{x, y, w, h};
    bool hover_area = ui::input_enabled() && CheckCollisionPointRec(GetMousePosition(), area);
    if (hover_area) app->ex_scroll -= GetMouseWheelMove() * 30;
    app->ex_scroll = std::clamp(app->ex_scroll, 0.f, std::max(0.f, row * float(r.room.exercises.size()) - h));
    ui::clip_begin(int(x), int(y), int(w), int(h));
    for (size_t i = 0; i < r.room.exercises.size(); ++i) {
        float ry = y + float(i) * row - app->ex_scroll;
        if (ry + row < y || ry > y + h) continue;
        const Exercise* e = app->world.exercise(r.room.exercises[i]);
        Rectangle rr{x, ry, w, row - 6};
        bool hover = hover_area && CheckCollisionPointRec(GetMousePosition(), rr);
        DrawRectangleRounded(rr, 0.15f, 6, hover ? col::panel_hi : col::panel);
        bool points = correction && r.final_boss; // la prova del Demiurgo: i punti, anche a metà
        float bw = points ? 132 : correction ? 92 : 0;
        std::string label = e ? (e->label.empty() ? "Esercizio" : e->label) : r.room.exercises[i];
        // Ritaglio del testo dentro la riga (e dentro l'elenco, che lo contiene)
        ui::clip_begin(int(x + 10), int(ry), int(w - 20 - bw), int(row));
        ui::text(std::to_string(i + 1) + ". " + label, x + 10, ry + 6, 17, col::text, true);
        if (e) ui::text(exercise_source(*e), x + 10, ry + 28, 14, col::dim);
        else if (i < r.room.points.size()) ui::text(std::to_string(r.room.points[i]) + " punti", x + 10, ry + 28, 14, col::dim);
        ui::clip_end();
        if (points && i < app->self_points.size()) { // [-] 3,5 / 6 [+], a mezzi punti
            double& p = app->self_points[i];
            double mx = i < r.room.points.size() ? r.room.points[i] : 1;
            if (btn({x + w - 132, ry + 10, 36, 38}, "-", p > 0, col::panel_hi, 20)) p = std::max(0.0, p - 0.5);
            if (btn({x + w - 40, ry + 10, 36, 38}, "+", p < mx, col::panel_hi, 20)) p = p < 0 ? 0.5 : std::min(mx, p + 0.5);
            std::string v = p < 0 ? "?" : ui::fmt_num(p, p == std::floor(p) ? 0 : 1);
            ui::text_center(v + "/" + ui::fmt_num(mx, 0), x + w - 68, ry + 18, 17,
                            p < 0 ? col::orange : p >= mx ? col::green : p <= 0 ? col::red : col::text, true);
        } else if (correction) {
            int& m = app->marks[i];
            if (btn({x + w - 92, ry + 10, 40, 38}, "", true, m == 1 ? col::green : col::panel_hi, 18)) m = 1;
            if (btn({x + w - 46, ry + 10, 40, 38}, "", true, m == 0 ? col::red : col::panel_hi, 18)) m = 0;
            ui::draw_check(x + w - 72, ry + 29, 18, m == 1 ? col::text : col::green);
            ui::draw_cross(x + w - 26, ry + 29, 18, m == 0 ? col::text : col::red);
            if (e && (e->solution_source.empty() || e->solution_page <= 0))
                ui::text("senza soluzione", x + 10, ry + 44, 13, col::orange);
        }
        if (hover && IsMouseButtonReleased(MOUSE_BUTTON_LEFT) && GetMousePosition().x < x + w - bw - 4 && c.done && i < c.starts.size())
            ui::pdf_goto(app->room_view, c.starts[i]);
    }
    ui::clip_end();
    ui::scrollbar({x + w + 4, y, 5, h}, app->ex_scroll, row * float(r.room.exercises.size()), h);
    return h;
}

// Stanza di esercizi sul PDF: a sinistra l'elenco e il cronometro, a destra i testi composti
static void draw_pdf_exercise_room(double now) {
    Run& r = app->game.run;
    const Room& room = r.room;
    prepare_exercise_pdfs();
    st::pdf::Composed c = composed_of(app->ex_pdf);
    float W = app_width(), H = float(GetScreenHeight());
    float sw = 340, x = 24, top = 116, w = sw - 24;
    float ct = draw_room_banner(sw + 16, W - sw - 32);
    draw_exercise_view({sw + 16, ct, W - sw - 32, H - ct - 16}, app->ex_pdf, c);
    std::string head = std::to_string(room.exercises.size()) + (room.boss ? " quesiti d'esame" : room.exercises.size() == 1 ? " esercizio" : " esercizi");
    ui::text(head, x, top + 28, 32, room.boss ? col::purple : col::gold, true);
    float y = top + 72;
    y += draw_exercise_list(x, y, w, H - y - 420, false, c) + 10;

    y += draw_room_clock(x, y, w, now, 60);
    double el = room_elapsed(r, now);
    bool ok = can_clear(app->game, now);
    std::string label = ok ? (room.exam ? "CONSEGNA" : "FINITO: CORREGGI")
                           : std::string(room.exam ? "CONSEGNA" : "FINITO") + " (tra " + ui::fmt_left(kMinRoomSeconds - el) + ")";
    if (btn({x, y, w, 64}, label, ok, col::green, 22) || (ok && enter_pressed())) submit_exercise_room(now);
    y += 78;
    draw_secondary_actions(now, y, true, x, w);
}

float draw_correction_timer(float x, float y, float w, double now) {
    const Room& room = app->game.run.room;
    if (room.correction_seconds <= 0) return 0;
    double left = room.correction_start + room.correction_seconds - now;
    // Il tempo che conta come studio: finita la stima i cronometri si fermano, e lo si dice
    float extra = 0;
    if (room.correction_study > 0) {
        double cs = correction_study_elapsed(app->game.run, now);
        bool full = cs >= room.correction_study - 0.5;
        if (full) {
            DrawRectangleRounded({x, y - 3, w, 24}, 0.4f, 6, Fade(col::orange, 0.15f));
            ui::text("Stima finita: cronometri fermi", x + 10, y, 15, col::orange, true);
            if (!app->correction_full_told) app->correction_full_told = true, show_toast("Tempo stimato per l'autocorrezione finito: i cronometri si fermano", 5);
            extra = 28;
        } else {
            app->correction_full_told = false;
            ui::text("Conta come studio per ~" + std::to_string(std::max(1, int(std::ceil((room.correction_study - cs) / 60)))) + " min",
                     x, y, 15, col::dim);
            extra = 28;
        }
        y += extra;
    }
    // Niente conto alla rovescia: solo un'idea di quanto tempo c'è, senza fretta
    if (left > 0) {
        int mins = std::max(1, int(std::ceil(left / 60)));
        ui::text("Prenditi il tempo per capirle", x, y, 16, col::dim);
        ui::text_right("ancora ~" + std::to_string(mins) + " min", x + w, y - 2, 18, col::blue, true);
        float frac = float(std::clamp(left / room.correction_seconds, 0.0, 1.0));
        DrawRectangleRounded({x, y + 26, w, 5}, 1, 4, col::bg);
        DrawRectangleRounded({x, y + 26, w * frac, 5}, 1, 4, Fade(col::blue, 0.7f));
    } else {
        int pct = int(std::lround(correction_factor(app->game.run, now) * 100));
        ui::text("Tempo largo finito, con calma", x, y, 16, col::dim);
        ui::text_right("score " + std::to_string(pct) + "%", x + w, y - 2, 18, col::orange, true);
        ui::text("Lo score cala piano, al massimo di un quarto.", x, y + 22, 14, col::dim);
    }
    return 44 + extra;
}

// Autocorrezione sul PDF: a destra le soluzioni (o i testi), a sinistra l'elenco con giusto/sbagliato per esercizio
static void draw_pdf_correction(double now) {
    Run& r = app->game.run;
    const Room& room = r.room;
    prepare_exercise_pdfs();
    const std::string& pdf = app->show_solutions ? app->sol_pdf : app->ex_pdf;
    st::pdf::Composed c = composed_of(pdf);
    float W = app_width(), H = float(GetScreenHeight());
    float sw = 360, x = 24, top = 116, w = sw - 24;
    float ct = draw_room_banner(sw + 16, W - sw - 32, "AUTOCORREZIONE");
    draw_exercise_view({sw + 16, ct, W - sw - 32, H - ct - 16}, pdf, c);

    ui::text(room_title(room), x, top + 4, 18, col::dim, true);
    ui::text("Com'è andata?", x, top + 28, 30, col::gold, true);
    // La prova del Demiurgo corretta da sé: si può tornare alla consegna (e farla correggere a lui)
    if (r.final_boss && btn({x + w - 130, top, 130, 30}, "< CONSEGNA", true, col::panel_hi, 14)) app->self_grade = false;
    float y = top + 70;
    if (btn({x, y, w / 2 - 4, 36}, "SOLUZIONI", true, app->show_solutions ? col::gold : col::panel_hi, 16))
        app->show_solutions = true, app->room_view.path.clear();
    if (btn({x + w / 2 + 4, y, w / 2 - 4, 36}, "TESTI", true, app->show_solutions ? col::panel_hi : col::gold, 16))
        app->show_solutions = false, app->room_view.path.clear();
    y += 48;
    y += draw_exercise_list(x, y, w, H - y - 410, true, c) + 10; // sotto: tempo, conferma ed emergenza, megatoken, pasto

    y += draw_correction_timer(x, y, w, now) + 8;
    bool final = app->game.run.final_boss;
    int marked = final ? int(std::count_if(app->self_points.begin(), app->self_points.end(), [](double p) { return p >= 0; }))
                       : int(std::count_if(app->marks.begin(), app->marks.end(), [](int m) { return m >= 0; }));
    int wrong = int(std::count(app->marks.begin(), app->marks.end(), 0));
    // La prova del Demiurgo: per ogni quesito la parte dei punti presa, e il voto man mano
    std::vector<double> credit;
    for (size_t i = 0; final && i < room.exercises.size(); ++i) {
        double mx = i < room.points.size() ? room.points[i] : 1;
        credit.push_back(i < app->self_points.size() && app->self_points[i] > 0 ? app->self_points[i] / mx : 0);
    }
    std::string info = std::to_string(marked) + " / " + std::to_string(final ? app->self_points.size() : app->marks.size()) + " valutati";
    if (final) info += "  ·  voto " + ui::fmt_num(exam_grade(room, credit), 0) + "/30";
    if (room.kind == RoomKind::Lives && wrong)
        info += "  ·  costo: " + std::to_string(wrong * (room.hardcore ? 2 : 1)) + " mezzi cuori";
    ui::text(info, x, y, 17, room.kind == RoomKind::Lives && wrong ? col::orange : col::dim);
    y += 30;
    ui::text_wrapped("Sii onesto: il gioco si fida di te.", x, y, w, 15, col::dim, 1);
    y += 30;
    bool all = marked == int(final ? app->self_points.size() : app->marks.size());
    if (btn({x, y, w, 64}, "CONFERMA", all, col::green, 24) || (all && enter_pressed())) {
        std::vector<bool> ok;
        if (final) for (double c : credit) ok.push_back(c >= 1 - 1e-9);
        else for (int m : app->marks) ok.push_back(m == 1);
        nlohmann::json extra = nlohmann::json::object();
        if (final) { // autocorrezione della prova finale: il voto sui punti presi in ogni quesito
            extra = {{"grade", exam_grade(room, credit)}, {"target", app->game.run.final_target}, {"graded_by", "studente"}};
        } else if (room.exam) { // l'Enigmista: il voto sui punti dei quesiti
            std::vector<double> credit(ok.begin(), ok.end());
            extra = {{"grade", exam_grade(room, credit)}, {"target", kPassGrade}, {"graded_by", "studente"}};
        }
        finish_correction(now, ok, final ? &credit : nullptr, extra);
    }
    // Anche durante l'autocorrezione ci si può fermare: il tempo per correggere resta fermo
    if (app->game.run.phase == Phase::Correction) draw_secondary_actions(now, y + 80, true, x, w);
}

void draw_room(double now) {
    const Run& r = app->game.run;
    if (r.session && r.room.kind == RoomKind::Theory) {
        draw_session_reading(now);
    } else if (r.room.kind == RoomKind::Theory) {
        if (!draw_room_reader(now)) draw_theory_paper(now);
    } else if (r.room.kind == RoomKind::Reading) {
        draw_reading_room(now);
    } else if (r.final_boss) {
        draw_final_room(now);
    } else if (room_is_quiz()) {
        draw_quiz_room(now);
    } else {
        draw_pdf_exercise_room(now);
    }
}

void draw_correction(double now) {
    const Run& r = app->game.run;
    if (r.final_boss && !app->self_grade) draw_final_correction(now);
    else if (room_is_quiz()) draw_quiz_correction(now);
    else draw_pdf_correction(now);
}

} // namespace sapp
