// Schermate della run: HUD, stanze, break, emergenza, fine run, overlay.
#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <future>
#include <map>
#include <sstream>
#include <vector>

#include "ai/process.hpp"
#include "ui/app_state.hpp"
#include "ui/math.hpp"
#ifdef __APPLE__
#include "ui/macos.hpp"
#endif

namespace fs = std::filesystem;

namespace sapp {

// ---------------------------------------------------------------- run

// Quanto conta una stanza per le velocità personali: tre posizioni (CONTA, POCO, NO). always: anche quando l'input
// dell'interfaccia è sospeso (sopra il riepilogo). Ritorna true se si è cambiato.
constexpr float kRateSwitchW = 198;
bool rate_switch(float x, float y, double& weight, bool always = false) {
    static const char* labels[3] = {"CONTA", "POCO", "NO"};
    static const double values[3] = {kRateFull, kRateLow, kRateNone};
    static const Color colors[3] = {col::green, col::orange, col::red};
    const float sw = kRateSwitchW / 3, sh = 28;
    bool live = always || ui::input_enabled();
    Rectangle all{x, y, kRateSwitchW, sh};
    DrawRectangleRounded(all, 0.5f, 8, col::panel);
    bool changed = false;
    for (int i = 0; i < 3; ++i) {
        Rectangle b{x + float(i) * sw, y, sw, sh};
        bool on = std::fabs(weight - values[i]) < 1e-6;
        bool hover = live && CheckCollisionPointRec(GetMousePosition(), b);
        if (on) DrawRectangleRounded(b, 0.5f, 8, colors[i]);
        else if (hover) DrawRectangleRounded(b, 0.5f, 8, col::panel_hi);
        ui::text_center(labels[i], b.x + sw / 2, b.y + 7, 14, on ? Color{24, 18, 20, 255} : col::dim, true);
        if (hover) {
            ui::set_cursor(MOUSE_CURSOR_POINTING_HAND);
            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && !on) weight = values[i], changed = true;
        }
    }
    DrawRectangleRoundedLinesEx(all, 0.5f, 8, 1.5f, col::line);
    if (live && CheckCollisionPointRec(GetMousePosition(), all))
        ui::tooltip("Quanto conta questa stanza per le tue velocità (pagine, esercizi, correzione): CONTA per intero, POCO al 15%, "
                    "NO per niente. Il tempo studiato conta sempre.",
                    x, y + sh + 8, col::text, 15);
    return changed;
}

// Lo switch durante la stanza, con la sua etichetta sopra; lo cambia nella stanza in corso
void room_rate_switch(float x, float y) {
    Room& room = app->game.run.room;
    ui::text(room.review_topic.empty() ? "CONTA PER LE VELOCITÀ" : "RIPASSO: CONTA PER LE VELOCITÀ?", x, y - 2, 13, col::dim, true);
    if (rate_switch(x, y + 16, room.rate_weight)) save_all();
}

void draw_hud(double now) {
    const Run& r = app->game.run;
    float W = float(GetScreenWidth());
    ui::panel({16, 12, W - 32, 92});
    // La sfida al Demiurgo non è una run: niente cuori, coins, chiavi e bombe; solo score, token e megatoken
    bool exam = r.final_boss;
    float shake = now < app->hurt_until ? std::sin(float(now) * 80) * 4 : 0;
    if (!exam) ui::hearts_row(36 + shake, 28, 34, r.hearts, r.max_hearts);
    if (r.deaths && !exam) ui::text("Morti: " + std::to_string(r.deaths), 38, 70, 18, col::dim);

    float x = exam ? 40.f : std::max(230.f, 36 + float((r.max_hearts + 1) / 2) * 39 + 24);
    ui::text(exam ? "SCORE" : "SCORE RUN", x, 22, 16, col::dim, true);
    ui::text(ui::fmt_num(r.score(), 1), x, 40, 34, col::gold, true);
    if (r.score_locked > 0) ui::text("bloccati " + ui::fmt_num(r.score_locked, 1), x, 78, 15, col::dim);
    x += 170;
    ui::text("TOKEN", x, 22, 16, col::dim, true);
    ui::text(std::to_string(available_tokens(app->game)), x, 40, 34, col::blue, true);
    if (run_active() && r.phase != Phase::Checkpoint)
        ui::text("di cui run " + std::to_string(r.tokens_earned), x, 78, 15, col::dim);
    x += 140;
    ui::text("MEGATOKEN", x, 22, 16, col::dim, true);
    ui::text(std::to_string(available_megatokens(app->game)), x, 40, 34, col::purple, true);
    x += 140;
    if (!exam) {
        ui::text("COINS", x, 22, 16, col::dim, true);
        ui::text(std::to_string(r.coins), x, 40, 34, col::gold, true);
        if (r.keys || r.bombs) ui::text("chiavi " + std::to_string(r.keys) + "  ·  bombe " + std::to_string(r.bombs), x, 78, 15, col::dim);
        x += 150;
    }
    // Finestra stretta: lo switch delle velocità non sta accanto al cartellino della stanza, sta qui
    if (app->rate_switch_in_hud && x + kRateSwitchW < W - 300) {
        room_rate_switch(x, 24);
        x += kRateSwitchW + 20;
    }
    app->rate_switch_in_hud = false;
    // L'attivo si usa dentro le stanze: lì il tasto sta qui in alto
    if (!r.active.empty() && (r.phase == Phase::Room) && x + 180 < W - 200) draw_active_button({x, 26, 180, 60}, now);

    // Totale e run scattano insieme al cronometro della stanza: i secondi già salvati (con le loro frazioni) e quelli
    // della stanza aperta si contano interi, ciascuno per conto suo
    // In autocorrezione si conta anche il tempo per correggere, fino alla stima
    double open = std::floor(r.in_room ? room_elapsed(r, now) : 0) + std::floor(correction_study_elapsed(r, now));
    double total = std::floor(app->profile.total_study_seconds) + open;
    ui::text_right("TOTALE", W - 40, 22, 16, col::dim, true);
    ui::clock_right(ui::fmt_time(total), W - 40, 40, 34, col::text);
    // Accanto, il cronometro della run (victory lap compresi; nella partita rapida, di tutta la partita)
    float tw = std::max(ui::measure_clock(ui::fmt_time(total), 34), ui::measure("TOTALE", 16, true).x);
    ui::text_right("RUN", W - 40 - tw - 36, 22, 16, col::dim, true);
    ui::clock_right(ui::fmt_time(std::floor(r.study_seconds) + open), W - 40 - tw - 36, 40, 34, col::gold);
    std::string meta = "seed " + std::to_string(r.seed);
    if (r.quick) meta = "partita rapida  ·  incassati " + ui::fmt_num(r.cashed, 0) + "  ·  " + meta;
    if (r.lap) meta += "  ·  victory lap " + std::to_string(r.lap);
    ui::text_right(meta, W - 40, 78, 15, col::dim);
}

// Uscita di emergenza e megatoken: due tasti affiancati, o uno sotto l'altro larghi w se x >= 0.
void draw_secondary_actions(double now, float y, bool allow_megatoken, float x, float w) {
    Run& r = app->game.run;
    float W = float(GetScreenWidth());
    bool stacked = x >= 0;
    Rectangle a = stacked ? Rectangle{x, y, w, 44} : Rectangle{W / 2 - 330, y, 320, 48};
    Rectangle b = stacked ? Rectangle{x, y + 54, w, 44} : Rectangle{W / 2 + 10, y, 320, 48};
    // Finite le uscite di fila il tasto si spegne: a quel punto anche chiudere l'app fa perdere la run
    bool left = r.emergency_streak < kEmergencyStreakLimit;
    // Come l'uscita pasto: quante ne restano (3/3 all'inizio, 0/3 quando sono finite)
    std::string em = "USCITA DI EMERGENZA (" + std::to_string(kEmergencyStreakLimit - r.emergency_streak) + "/" +
                     std::to_string(kEmergencyStreakLimit) + ")";
    if (btn(a, em, left, col::orange, stacked ? 17 : 19)) {
        emergency(app->game, now);
        if (r.phase == Phase::Lost) PlaySound(app->snd.death);
        save_all();
    }
    int mt = available_megatokens(app->game);
    if (btn(b, "MEGATOKEN: BREAK 30 MIN (" + std::to_string(mt) + ")", allow_megatoken && mt > 0, col::purple,
            stacked ? 17 : 19)) {
        use_megatoken(app->game, now);
        save_all();
    }
    // Uscita pasto: si conferma con un secondo clic
    Rectangle c = stacked ? Rectangle{x, y + 108, w, 44} : Rectangle{W / 2 - 160, y + 58, 320, 48};
    int meals = meals_left(app->game, now);
    bool confirming = app->confirm_dir == "meal" && now < app->confirm_until;
    std::string label = confirming ? "SICURO? PAUSA DI 50 MIN" : "USCITA PASTO: 50 MIN (" + std::to_string(meals) + "/" + std::to_string(kMealsPerDay) + ")";
    if (btn(c, label, allow_megatoken && meals > 0, confirming ? col::red : col::blue, stacked ? 17 : 19)) {
        if (confirming) {
            app->confirm_dir.clear();
            use_meal(app->game, now);
            save_all();
        } else {
            app->confirm_dir = "meal";
            app->confirm_until = now + 4;
        }
    }
}


struct Segment {
    std::string source;
    int first = 0, last = 0; // pagine fisiche del PDF (1 = prima)
};

// Le pagine della stanza raggruppate per file (di solito uno solo).
std::vector<Segment> room_segments(const Room& room) {
    std::vector<Segment> out;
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

// Il suono della fine di una stanza; la sfida al Demiurgo e l'Enigmista ne hanno due, uno per la vittoria (o la
// promozione) e uno per la sconfitta, e i coriandoli solo se si vince
void play_clear_sound() {
    const RoomResult& res = app->last_clear;
    if (res.exam) { // l'Enigmista: promossi il suono felice e i coriandoli, bocciati quello triste
        bool pass = res.grade >= kPassGrade - 1e-9;
        PlaySound(pass ? app->snd.win : app->snd.lose);
        if (pass) spawn_confetti(160);
        return;
    }
    if (!app->game.run.final_boss) {
        PlaySound(app->snd.fanfare);
        spawn_confetti(res.correct * 40 + 40);
        return;
    }
    PlaySound(res.final_won ? app->snd.win : app->snd.lose);
    if (res.final_won) spawn_confetti(240);
}

void clear_current_room(double now) {
    app->last_clear = clear_room(app->game, now);
    app->overlay = Overlay::Clear;
    app->overlay_t0 = now;
    PlaySound(app->snd.fanfare);
    if (app->last_clear.megatoken) PlaySound(app->snd.coin);
    spawn_confetti(app->last_clear.beaten ? 180 : 70);
    save_all();
}

// Stanza con il PDF nell'app: colonna a sinistra, documento a destra.
bool draw_room_reader(double now) {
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
        if (saved.value("key", std::string()) == room_key(r) && saved.value("segment", 0) == app->room_segment)
            page = std::max(page, saved.value("page", page));
        ui::pdf_open(app->room_view, pdf, page, seg.first - 1, seg.last - 1);
    }
    // L'obiettivo può cambiare a stanza aperta (il Dado): cornice e traguardo lo seguono, la pagina letta resta
    app->room_view.hl_from = seg.first - 1;
    app->room_view.hl_to = seg.last - 1;

    float W = float(GetScreenWidth()), H = float(GetScreenHeight());
    float sw = 340, x = 24, top = 116, w = sw - 24;
    float ct = draw_room_banner(sw + 16, W - sw - 32);
    ui::pdf_draw(app->room_view, {sw + 16, ct, W - sw - 32, H - ct - 16});
    // Tasti rapidi, in alto a destra nella barra del PDF: inizio e traguardo della stanza
    {
        float bx = W - 16 - 8 - 2 * 142;
        if (btn({bx, ct + 6, 136, 34}, "< INIZIO", true, col::green, 15)) ui::pdf_goto(app->room_view, seg.first - 1);
        if (btn({bx + 142, ct + 6, 136, 34}, "TRAGUARDO >", true, col::gold, 15)) ui::pdf_goto(app->room_view, seg.last - 1);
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

    double el = room_elapsed(r, now);
    bool revealed = time_revealed(r);
    y += 12;
    ui::clock(ui::fmt_time(el), x, y, 72, revealed ? col::red : col::text);
    y += 86;
    if (revealed) {
        double next = room.hidden_seconds * (room.halves_lost + 1) - el;
        ui::text("Tempo da battere: " + ui::fmt_time(room.hidden_seconds), x, y, 18, col::red, true);
        ui::text("prossimo mezzo cuore tra " + ui::fmt_left(next), x, y + 24, 17, col::red);
    } else {
        ui::text("Tempo da battere: ???", x, y, 18, col::dim);
    }
    y += 60;

    bool ok = can_clear(app->game, now);
    std::string label = ok ? "CLEARED ROOM" : "CLEARED (tra " + ui::fmt_left(kMinRoomSeconds - el) + ")";
    if (btn({x, y, w, 72}, label, ok, col::green, 26) || (ok && enter_pressed())) clear_current_room(now);
    y += 90;
    draw_secondary_actions(now, y, true, x, w);
    return true;
}

const Exercise* exercise_by_id(const std::string& id) {
    for (const auto& e : app->world.exercises)
        if (e.id == id) return &e;
    return nullptr;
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
    app->exam_view = 1;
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
        const Exercise* e = exercise_by_id(id);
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
    if (app->room_ui.value("key", std::string()) == room_key(r)) {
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

std::string room_title(const Room& room) {
    if (app->game.run.final_boss) return app->game.run.final_enigmista ? "L'ENIGMISTA" : "IL DEMIURGO";
    if (room.exam) return "L'ENIGMISTA"; // simulazione d'esame: per forza a tempo
    if (room.boss) return room.kind == RoomKind::Lives ? "BOSS · A VITE" : "BOSS · A TEMPO";
    std::string big = room.size == RoomSize::Big ? " · GRANDE" : "";
    if (room.kind == RoomKind::Lives) return "ESERCIZI A VITE" + big;
    if (room.kind == RoomKind::Exercises) return "ESERCIZI A TEMPO" + big;
    if (!room.review_topic.empty()) return "RIPASSO";
    return "TEORIA" + big;
}

float draw_room_banner(float x, float w, const std::string& title_in) {
    const Run& r = app->game.run;
    const Room& room = r.room;
    std::string title = title_in.empty() ? room_title(room) : title_in;
    int sym = room.kind == RoomKind::Theory ? 1 : room.kind == RoomKind::Exercises ? 2 : 3;
    Color c = r.final_boss || room.boss ? col::purple : room.hardcore ? Color{235, 70, 60, 255} : col::gold;
    // Il Demiurgo (oro che scintilla) e l'Enigmista (verde): accanto al titolo il loro simbolo, non gli orologi
    bool demiurgo = r.final_boss && !r.final_enigmista, enigmista = room.exam || (r.final_boss && r.final_enigmista);
    float t = float(GetTime());
    if (enigmista) c = col::green;
    if (demiurgo) c = ColorLerp(col::gold, Color{255, 246, 200, 255}, 0.5f + 0.5f * std::sin(t * 2.6f));
    float y = 112, h = 46;
    Vector2 m = ui::measure(title, 30, true);
    float hc = room.hardcore ? ui::measure("HARDCORE", 16, true).x + 30 : 0;
    float bw = m.x + 112 + hc;
    float bx = x + (w - bw) / 2;
    DrawRectangleRounded({bx, y, bw, h}, 0.4f, 8, col::panel);
    DrawRectangleRoundedLinesEx({bx, y, bw, h}, 0.4f, 8, 2, Fade(c, 0.7f));
    auto symbol = [&](Vector2 p) {
        if (demiurgo) draw_demiurgo(p, 15, false);
        else if (enigmista) draw_enigmista({p.x, p.y + 3}, 13, false);
        else draw_room_symbol(sym, p, 10);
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
    if ((rr.phase == Phase::Room || rr.phase == Phase::Correction) && !rr.final_boss) {
        float need = kRateSwitchW + 24;
        if (bx - x >= need) room_rate_switch(x + 4, y);
        else if (x + w - (bx + bw) >= need) room_rate_switch(x + w - kRateSwitchW - 4, y);
        else app->rate_switch_in_hud = true;
    }
    return y + h + 10;
}

float draw_hardcore_badge(float x, float y) {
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

// Elenco degli esercizi nella colonna: clic per andare al testo (o alla soluzione)
float draw_exercise_list(float x, float y, float w, float max_h, bool correction, const st::pdf::Composed& c) {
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
        const Exercise* e = exercise_by_id(r.room.exercises[i]);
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

// Il corpo di un documento LaTeX della prova (prova.tex o soluzioni.tex), per disegnarlo nell'app: ciò che sta tra
// \begin{document} e \end{document}, con i titoli degli esercizi in grassetto su un paragrafo loro
std::string exam_tex_body(const std::string& path) {
    static std::map<std::string, std::string> cache;
    if (auto it = cache.find(path); it != cache.end()) return it->second;
    std::ifstream in(path, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    std::string t = ss.str();
    size_t a = t.find("\\begin{document}"), b = t.rfind("\\end{document}");
    if (a != std::string::npos) t = t.substr(a + 16, (b == std::string::npos || b < a ? t.size() : b) - a - 16);
    for (const char* sec : {"\\section*{", "\\subsection*{", "\\section{", "\\subsection{"}) {
        for (size_t k = t.find(sec); k != std::string::npos; k = t.find(sec, k)) {
            size_t open = k + std::strlen(sec) - 1, i = open;
            int depth = 0;
            for (; i < t.size(); ++i) {
                if (t[i] == '{') ++depth;
                else if (t[i] == '}' && --depth == 0) break;
            }
            std::string title = t.substr(open + 1, i - open - 1);
            std::string rep = "\n\n\\bigskip\\textbf{" + title + "}\n\n";
            t.replace(k, i + 1 - k, rep);
            k += rep.size();
        }
    }
    return cache.emplace(path, t).first->second;
}

// La prova (which 0) o le soluzioni (1) nell'app: quella del Demiurgo dal suo LaTeX, su un foglio; quella finta (i
// quesiti del world) con i testi e le soluzioni degli esercizi
void draw_exam_app_view(Rectangle area, int which) {
    static float scroll[2] = {0, 0}, content[2] = {0, 0};
    const Run& r = app->game.run;
    ui::panel(area, Color{30, 23, 25, 255});
    if (ui::input_enabled() && CheckCollisionPointRec(GetMousePosition(), area)) scroll[which] -= GetMouseWheelMove() * 50;
    scroll[which] = std::clamp(scroll[which], 0.f, std::max(0.f, content[which] - area.height + 40));
    ui::clip_begin(int(area.x), int(area.y + 2), int(area.width), int(area.height - 4));
    float x = area.x + 22, y = area.y + 18 - scroll[which], w = area.width - 58;
    if (!r.final_dir.empty()) {
        std::string tex = exam_tex_body((fs::path(r.final_dir) / (which ? "soluzioni.tex" : "prova.tex")).string());
        content[which] = ui::sheet(tex, x, y, w, 18, which ? ui::Sheet::Solution : ui::Sheet::Question) + 36;
    } else {
        content[which] = (which ? draw_exam_solutions(x, y, w) : draw_exam_text(x, y, w)) + 36;
    }
    ui::clip_end();
    ui::scrollbar({area.x + area.width - 11, area.y + 8, 6, area.height - 16}, scroll[which], content[which], area.height - 40);
}

// Il tasto APP | PDF sopra la prova del Demiurgo (anche quella finta, compilata con i soli quesiti usati); vale per
// la prova e per le soluzioni. Ritorna se usare il PDF
bool exam_view_switch(float x, float y) {
    bool compiling = app->fake_exam_job.valid() && app->fake_exam_job.wait_for(std::chrono::seconds(0)) != std::future_status::ready;
    bool has_pdf = !compiling && fs::exists(app->ex_pdf);
    if (btn({x, y, 90, 34}, "APP", true, !app->exam_pdf || !has_pdf ? col::purple : col::panel_hi, 15)) app->exam_pdf = false;
    if (btn({x + 96, y, 90, 34}, compiling ? "PDF..." : "PDF", has_pdf, app->exam_pdf && has_pdf ? col::purple : col::panel_hi, 15))
        app->exam_pdf = true, app->room_view.path.clear();
    return app->exam_pdf && has_pdf;
}

// La finestra per scegliere l'elaborato: i file scelti vanno alla consegna; uscendo dalla consegna (o dall'app) si
// chiude da sola; chiusa, torna lo schermo intero
void exam_picker_watch(bool closing) {
    if (!app->exam_picker.valid()) return;
    const Run& r = app->game.run;
    bool delivery = !closing && app->screen == Screen::Run && app->has_run && r.final_boss && r.phase == Phase::Correction && !app->self_grade;
    if (!delivery && app->exam_picker_cancel) *app->exam_picker_cancel = true;
    if (app->exam_picker.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
        if (!closing) return;
        app->exam_picker.wait();
    }
    std::vector<std::string> files = app->exam_picker.get();
    if (delivery) app->exam_files.insert(app->exam_files.end(), files.begin(), files.end());
}

std::future<std::vector<std::string>> open_picker(bool folder, bool exam, std::shared_ptr<std::atomic<bool>>* cancel) {
    *cancel = std::make_shared<std::atomic<bool>>(false);
#ifdef __APPLE__
    // Il pannello di sistema, modale sulla finestra: subito, sullo stesso desktop, e l'app non risponde finché è aperto
    std::promise<std::vector<std::string>> done;
    done.set_value(macos::pick_paths(GetWindowHandle(), folder, exam));
    return done.get_future();
#else
    // A schermo intero la finestra di sistema finirebbe sotto l'app: lo schermo intero si toglie finché è aperta
    if (app->settings.fullscreen && !app->picker_left_fullscreen) ToggleBorderlessWindowed(), app->picker_left_fullscreen = true;
    return std::async(std::launch::async, [folder, exam, c = *cancel] { return proc::pick_paths(folder, exam, c.get()); });
#endif
}

void set_fullscreen(bool on) {
    app->fullscreen_pending_until = GetTime() + 3; // l'animazione di macOS dura un attimo: fino ad allora lo stato è quello di prima
#ifdef __APPLE__
    macos::fullscreen(GetWindowHandle(), on); // lo schermo intero di macOS: un desktop suo, si cambia scorrendo
#else
    if (IsWindowState(FLAG_BORDERLESS_WINDOWED_MODE) != on) ToggleBorderlessWindowed();
#endif
}

void timer_sounds(double now) {
    // Ogni timer, scaduto adesso: false -> true suona (una volta). Il tempo da battere e la fine della prova suonano
    // dai loro eventi (TimeRevealed, ExamOver), il break con la sua sveglia
    static bool first = true, prev[3] = {false, false, false};
    const Run& r = app->game.run;
    bool on[3] = {false, false, false};
    if (app->has_run && run_active()) {
        if (r.phase == Phase::Intermezzo) on[0] = between_elapsed(r, now) >= kChooseGrace; // tra le stanze: finiti i reward pieni
        if (r.phase == Phase::Correction && r.room.correction_study > 0) // autocorrezione: finita la stima (cronometri fermi)
            on[1] = correction_study_elapsed(r, now) >= r.room.correction_study - 0.5;
        if (r.phase == Phase::Correction && r.room.correction_seconds > 0 && r.room.correction_paused <= 0) // e il tempo per correggere
            on[2] = now >= r.room.correction_start + r.room.correction_seconds;
    }
    bool ring = false;
    for (int i = 0; i < 3; ++i) ring = ring || (!first && on[i] && !prev[i]), prev[i] = on[i];
    first = false;
    if (ring) PlaySound(app->snd.timeup);
}

bool fullscreen_now() {
#ifdef __APPLE__
    return macos::is_fullscreen(GetWindowHandle());
#else
    return IsWindowState(FLAG_BORDERLESS_WINDOWED_MODE);
#endif
}

void fullscreen_sync() {
#ifndef __APPLE__
    // Su Windows e Linux il tasto per lo schermo intero è F11 (su macOS il tasto verde della finestra)
    if (IsKeyPressed(KEY_F11)) {
        app->settings.fullscreen = !app->settings.fullscreen;
        set_fullscreen(app->settings.fullscreen);
        save_settings_now();
        return;
    }
#endif
    if (app->picker_left_fullscreen) return; // tolto apposta per la finestra dei file: torna da solo
    bool now = fullscreen_now();
    if (now == app->settings.fullscreen) {
        app->fullscreen_pending_until = 0;
        return;
    }
    if (GetTime() < app->fullscreen_pending_until) return;
    app->settings.fullscreen = now; // cambiato da fuori (il tasto verde): l'impostazione lo segue
    save_settings_now();
}

void picker_watch(bool closing) {
    if (closing) { // con l'app si chiudono anche le finestre aperte
        if (app->picker_cancel) *app->picker_cancel = true;
        if (app->picker.valid()) app->picker.wait();
        exam_picker_watch(true);
        return;
    }
    exam_picker_watch(false);
    if (app->picker_left_fullscreen && !app->picker.valid() && !app->exam_picker.valid()) {
        set_fullscreen(true);
        app->picker_left_fullscreen = false;
    }
}

// Simulazione d'esame (Demiurgo o Enigmista): il tempo che resta, grande, una barra e la consegna allo scadere.
// Ritorna l'altezza
float draw_exam_countdown(float x, float y, float w, double el, float size) {
    const Room& room = app->game.run.room;
    double left = std::max(0.0, room.hidden_seconds - el);
    Color cc = left < 5 * 60 ? col::red : left < 15 * 60 ? col::orange : col::text;
    float y0 = y;
    ui::clock(ui::fmt_time(left), x, y, size, cc);
    y += size + 10;
    float frac = room.hidden_seconds > 0 ? float(std::clamp(left / room.hidden_seconds, 0.0, 1.0)) : 0.f;
    ui::progress_bar({x, y, w, 8}, frac, cc);
    y += 16;
    ui::text(ui::ellipsize("Allo scadere si consegna  ·  durata " + ui::fmt_time(room.hidden_seconds), w, 15), x, y, 15, col::dim);
    return y + 22 - y0;
}

// Il boss finale: la stanza della prova. Il tempo che resta, grande; accanto la prova (il PDF scritto dal Demiurgo, o i
// testi degli esercizi se la prova non è ancora stata evocata). Allo scadere suona la sveglia e si consegna (ExamOver)
void draw_final_room(double now) {
    Run& r = app->game.run;
    const Room& room = r.room;
    prepare_exercise_pdfs();
    float W = float(GetScreenWidth()), H = float(GetScreenHeight());
    float sw = 340, x = 24, top = 116, w = sw - 24;
    float ct = draw_room_banner(sw + 16, W - sw - 32);
    Rectangle area{sw + 16, ct + 42, W - sw - 32, H - ct - 58}; // sopra: APP | PDF
    if (exam_view_switch(sw + 16, ct)) draw_exercise_view(area, app->ex_pdf, composed_of(app->ex_pdf));
    else draw_exam_app_view(area, 0);

    ui::text("voto minimo " + std::to_string(r.final_target) + "/30", x, top + 28, 28, col::purple, true);
    float y = top + 78;
    double el = room_elapsed(r, now);
    // Lo spazio sotto: consegna (78), le tre uscite (152) e Menu e Abbandona (126); se è poco, tutto più compatto
    float room_left = H - y - (78 + 152 + 126);
    bool tight = room_left < 330;
    float big = tight ? 60.f : 76.f;
    ui::text("TEMPO RIMANENTE", x, y, 15, col::dim, true);
    y += 22;
    y += draw_exam_countdown(x, y, w, el, big) + (tight ? 6 : 18);
    // Gli esercizi della prova, con i punti, se ci stanno (i punti sono anche nella prova)
    bool list = H - y - (12 + 78 + 152 + 126) >= 26.f * float(room.exercises.size());
    for (size_t i = 0; list && i < room.exercises.size(); ++i) {
        const Exercise* e = exercise_by_id(room.exercises[i]);
        std::string label = e ? "Esercizio " + std::to_string(i + 1) : room.exercises[i];
        int pts = i < room.points.size() ? room.points[i] : 0;
        ui::text(label, x, y, 17, col::text);
        if (pts) ui::text_right(std::to_string(pts) + " punti", x + w, y, 17, col::dim);
        y += 26;
    }
    y += 12;
    bool ok = can_clear(app->game, now);
    std::string label = ok ? "CONSEGNA ORA" : "CONSEGNA (tra " + ui::fmt_left(kMinRoomSeconds - el) + ")";
    if (btn({x, y, w, 64}, label, ok, col::green, 22)) {
        clear_room(app->game, now);
        app->room_view.path.clear();
        PlaySound(app->snd.click);
        save_all();
    }
    y += 78;
    draw_secondary_actions(now, y, true, x, w);
}

void draw_exercise_room(double now) {
    if (app->game.run.final_boss) {
        draw_final_room(now);
        return;
    }
    if (room_is_quiz()) {
        draw_quiz_room(now);
        return;
    }
    Run& r = app->game.run;
    const Room& room = r.room;
    prepare_exercise_pdfs();
    auto* pr = ui::pdf_renderer();
    st::pdf::Composed c = composed_of(app->ex_pdf);
    (void)pr;
    float W = float(GetScreenWidth()), H = float(GetScreenHeight());
    float sw = 340, x = 24, top = 116, w = sw - 24;
    float ct = draw_room_banner(sw + 16, W - sw - 32);
    draw_exercise_view({sw + 16, ct, W - sw - 32, H - ct - 16}, app->ex_pdf, c);
    std::string head = std::to_string(room.exercises.size()) + (room.boss ? " quesiti d'esame" : " esercizi");
    ui::text(head, x, top + 28, 32, room.boss ? col::purple : col::gold, true);
    float y = top + 72;
    y += draw_exercise_list(x, y, w, H - y - 420, false, c) + 10;

    double el = room_elapsed(r, now);
    if (room.exam) {
        y += draw_exam_countdown(x, y, w, el, 60);
    } else if (room.kind == RoomKind::Lives) {
        ui::clock(ui::fmt_time(el), x, y, 60, col::text);
        y += 70;
        ui::text_wrapped("Nessun tempo da battere: ogni errore costa mezzo cuore.", x, y, w, 16, col::orange, 2);
        y += 46;
    } else {
        bool revealed = time_revealed(r);
        ui::clock(ui::fmt_time(el), x, y, 60, revealed ? col::red : col::text);
        y += 70;
        if (revealed) {
            ui::text("Tempo da battere: " + ui::fmt_time(room.hidden_seconds), x, y, 17, col::red, true);
            ui::text("prossimo mezzo cuore tra " + ui::fmt_left(room.hidden_seconds * (room.halves_lost + 1) - el), x, y + 22,
                     16, col::red);
        } else {
            ui::text("Tempo da battere: ???", x, y, 17, col::dim);
        }
        y += 46;
    }
    bool ok = can_clear(app->game, now);
    std::string label = ok ? (room.exam ? "CONSEGNA" : "FINITO: CORREGGI")
                           : std::string(room.exam ? "CONSEGNA" : "FINITO") + " (tra " + ui::fmt_left(kMinRoomSeconds - el) + ")";
    if (btn({x, y, w, 64}, label, ok, col::green, 22) || (ok && enter_pressed())) {
        clear_room(app->game, now);
        app->room_view.path.clear(); // passa alle soluzioni
        PlaySound(app->snd.click);
        save_all();
    }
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


// Boss finale: si consegna l'elaborato e il Demiurgo (o l'Enigmista) lo corregge con un voto in trentesimi
void draw_final_correction(double now) {
    Run& r = app->game.run;
    const Room& room = r.room;
    prepare_exercise_pdfs();
    float W = float(GetScreenWidth()), H = float(GetScreenHeight());
    float sw = 360, x = 24, top = 116, w = sw - 24;
    std::string who = r.final_enigmista ? "L'Enigmista" : "Il Demiurgo";
    float ct = draw_room_banner(sw + 16, W - sw - 32, "CONSEGNA");

    // L'elaborato: finestra di sistema (la segue exam_picker_watch) o trascinamento
    if (IsFileDropped()) {
        FilePathList dropped = LoadDroppedFiles();
        for (unsigned i = 0; i < dropped.count; ++i) app->exam_files.push_back(dropped.paths[i]);
        UnloadDroppedFiles(dropped);
    }
    bool grading = app->grade_job.valid();
    if (grading && app->grade_job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        app->grade = app->grade_job.get();
        grading = false;
        for (auto& e : app->grade->exercises)
            if (e.contains("comment") && e["comment"].is_string()) e["comment"] = ui::plain_math(e["comment"].get<std::string>());
        app->grade->feedback = ui::plain_math(app->grade->feedback);
        app->exam_view = app->grade->ok ? 0 : 1;
        PlaySound(app->grade->ok ? app->snd.fanfare : app->snd.click);
    }
    const ai::GradeResult* g = app->grade && app->grade->ok ? &*app->grade : nullptr;

    // Colonna sinistra
    double el = room.clock.elapsed(now);
    ui::text("Tempo della prova: " + ui::fmt_time(el) + " / " + ui::fmt_time(room.hidden_seconds), x, top + 4, 16,
             el > room.hidden_seconds ? col::orange : col::dim);
    float y = top + 30;
    if (g) {
        Color c = g->grade >= r.final_target ? col::green : col::red;
        ui::text(ui::fmt_num(g->grade, g->grade == std::floor(g->grade) ? 0 : 1) + "/30", x, y, 64, c, true);
        ui::text(g->grade >= r.final_target ? "promosso" : "serviva " + std::to_string(r.final_target), x + 200, y + 30, 20, c, true);
        y += 84;
        ui::text_wrapped(g->grade >= r.final_target ? "Score doppio, 5 token e il megatoken" : "Restano i minuti di studio: niente token",
                         x, y, w, 17, g->grade >= r.final_target ? col::green : col::orange, 2);
        y += 46;
        if (btn({x, y, w, 60}, "ACCETTA IL VOTO", true, col::green, 22) || enter_pressed()) {
            std::vector<Event> events;
            std::vector<bool> ok;
            for (const auto& x : g->exercises) ok.push_back(x.value("points", 0.0) >= x.value("max", 1.0) - 1e-9);
            record_room_history(now, ok,
                                {{"grade", g->grade},
                                 {"target", app->game.run.final_target},
                                 {"graded_by", app->game.run.final_enigmista ? "enigmista" : "demiurgo"},
                                 {"feedback", g->feedback},
                                 {"comments", g->exercises}});
            app->last_clear = submit_final_grade(app->game, now, g->grade, &events);
            handle_events(events);
            if (app->game.run.phase != Phase::Lost && app->overlay != Overlay::Death) {
                app->overlay = Overlay::Clear;
                app->overlay_t0 = now;
                play_clear_sound();
            }
            app->grade.reset();
            app->exam_files.clear();
            app->room_view.path.clear();
            save_all();
            return;
        }
        y += 70;
        if (btn({x, y, w, 40}, "RICARICA L'ELABORATO", true, col::panel_hi, 16)) app->grade.reset(), app->exam_view = 1;
        y += 50;
    } else {
        ui::text("Consegna l'elaborato", x, y, 28, col::purple, true);
        y += 40;
        y += ui::text_wrapped("Fotografa o scansiona i fogli e caricali (foto o PDF, anche trascinandoli qui). " + who +
                                  " corregge e ti dà un voto da 0 a 30: promosso, score doppio, 5 token e il megatoken.",
                              x, y, w, 15, col::dim, 5) +
             12;
        bool picking = app->exam_picker.valid();
        if (btn({x, y, w, 44}, picking ? "SCEGLI NELLA FINESTRA..." : "AGGIUNGI FOTO O PDF", !picking && !grading, col::blue, 17)) {
            app->exam_picker = open_picker(false, true, &app->exam_picker_cancel);
        }
        y += 54;
        for (size_t i = 0; i < app->exam_files.size() && y < H - 260; ++i) {
            std::string name = fs::path(app->exam_files[i]).filename().string();
            ui::clip_begin(int(x), int(y), int(w - 44), 30);
            ui::text(name, x + 4, y + 6, 16, col::text);
            ui::clip_end();
            if (btn({x + w - 36, y, 36, 30}, "x", !grading, col::panel_hi, 16)) {
                app->exam_files.erase(app->exam_files.begin() + long(i));
                break;
            }
            y += 34;
        }
        y += 8;
        if (grading) {
            int dots = int(now * 2) % 4;
            ui::text(who + " sta correggendo" + std::string(size_t(dots), '.'), x, y, 19, col::purple, true);
            ui::text("Può volerci qualche minuto.", x, y + 26, 15, col::dim);
            y += 56;
        } else {
            bool claude = !app->claude_version.empty();
            bool ok = claude && !app->exam_files.empty();
            if (btn({x, y, w, 60}, "CONSEGNA", ok, col::purple, 22)) {
                std::vector<std::string> labels;
                for (const auto& id : room.exercises) { // prova vera: etichette; prova di prova: id degli esercizi
                    std::string label = id;
                    for (const auto& e : app->world.exercises)
                        if (e.id == id && !e.label.empty()) label = e.label;
                    labels.push_back(label);
                }
                app->grade.reset();
                // La prova finta (quesiti del world): a chi corregge solo i quesiti usati, non le pagine intere delle fonti
                std::string prova_file = app->ex_pdf, sol_file = app->sol_pdf;
                if (r.final_dir.empty()) { // il LaTeX scritto all'inizio della prova (leggibile anche senza PDF)
                    fs::path dir = fs::path(app->world.dir) / "boss" / "prova_finta";
                    prova_file = (dir / "prova_finta.tex").string(), sol_file = (dir / "soluzioni_finte.tex").string();
                }
                app->grade_job = std::async(std::launch::async,
                                            [root = app->root, world = app->world.dir, settings = app->settings, quick = r.final_enigmista,
                                             prova = prova_file, sol = sol_file, labels, points = room.points,
                                             files = app->exam_files] {
                                                return ai::grade_exam(root, world, settings, quick, prova, sol, labels, points, files);
                                            });
                save_all();
            }
            y += 70;
            if (app->grade && !app->grade->ok) {
                y += ui::text_wrapped("Errore: " + app->grade->error, x, y, w, 15, col::red, 3) + 8;
            }
            if (!claude) ui::text_wrapped("Claude Code non è installato: puoi correggerti da solo.", x, y, w, 15, col::orange, 2), y += 40;
            if (btn({x, y, w, 36}, "CORREGGO DA SOLO", true, col::panel_hi, 15)) app->self_grade = true;
            y += 46;
        }
    }
    (void)y;

    // A destra: la correzione, la prova o le soluzioni
    Rectangle area{sw + 16, ct, W - sw - 32, H - ct - 16};
    const char* tabs[] = {"CORREZIONE", "PROVA", "SOLUZIONI"};
    for (int i = 0; i < 3; ++i) {
        bool en = i != 0 || g;
        if (btn({area.x + float(i) * 150, area.y, 140, 36}, tabs[i], en, app->exam_view == i ? col::purple : col::panel_hi, 15)) {
            app->exam_view = i;
            app->room_view.path.clear();
        }
    }
    if (!g && app->exam_view == 0) app->exam_view = 1;
    Rectangle body{area.x, area.y + 46, area.width, area.height - 46};
    if (app->exam_view == 0 && g) {
        ui::panel(body);
        // Il resoconto scorre con la rotella
        static float scroll = 0, content = 0;
        if (ui::input_enabled() && CheckCollisionPointRec(GetMousePosition(), body)) scroll -= GetMouseWheelMove() * 40;
        if (ui::key_down()) scroll += 40;
        if (ui::key_up()) scroll -= 40;
        scroll = std::clamp(scroll, 0.f, std::max(0.f, content - body.height + 30));
        float yy = body.y + 18 - scroll, bx = body.x + 22, bw = body.width - 44, y0 = yy;
        ui::clip_begin(int(body.x), int(body.y), int(body.width), int(body.height));
        for (const auto& ex : g->exercises) {
            double pts = ex.value("points", 0.0), mx = ex.value("max", 0.0);
            Color c = pts >= mx - 1e-9 ? col::green : pts <= 0 ? col::red : col::orange;
            ui::text(ex.value("label", std::string("Esercizio")), bx, yy, 20, col::text, true);
            ui::text_right(ui::fmt_num(pts, pts == std::floor(pts) ? 0 : 1) + " / " + ui::fmt_num(mx, 0), bx + bw, yy, 20, c, true);
            yy += 28;
            yy += ui::text_wrapped(ex.value("comment", std::string()), bx, yy, bw, 16, col::dim) + 14;
        }
        yy += 6;
        ui::text(who, bx, yy, 18, col::purple, true);
        yy += 26;
        yy += ui::text_wrapped(g->feedback, bx, yy, bw, 17, col::text);
        ui::clip_end();
        content = yy - y0;
    } else if (exam_view_switch(area.x + area.width - 186, area.y + 1)) {
        const std::string& pdf = app->exam_view == 2 ? app->sol_pdf : app->ex_pdf;
        draw_exercise_view(body, pdf, composed_of(pdf));
    } else { // nell'app: solo la prova usata (la prova finta non ha un PDF suo)
        draw_exam_app_view(body, app->exam_view == 2 ? 1 : 0);
    }
}

void draw_correction(double now) {
    if (app->game.run.final_boss && !app->self_grade) {
        draw_final_correction(now);
        return;
    }
    if (room_is_quiz()) {
        draw_quiz_correction(now);
        return;
    }
    Run& r = app->game.run;
    const Room& room = r.room;
    prepare_exercise_pdfs();
    auto* pr = ui::pdf_renderer();
    const std::string& pdf = app->show_solutions ? app->sol_pdf : app->ex_pdf;
    st::pdf::Composed c = composed_of(pdf);
    (void)pr;
    float W = float(GetScreenWidth()), H = float(GetScreenHeight());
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
        std::vector<Event> events;
        nlohmann::json extra = nlohmann::json::object();
        if (final) { // autocorrezione della prova finale: il voto sui punti presi in ogni quesito
            extra = {{"grade", exam_grade(room, credit)}, {"target", app->game.run.final_target}, {"graded_by", "studente"}};
        } else if (room.exam) { // l'Enigmista: il voto sui punti dei quesiti
            std::vector<double> credit(ok.begin(), ok.end());
            extra = {{"grade", exam_grade(room, credit)}, {"target", kPassGrade}, {"graded_by", "studente"}};
        }
        record_room_history(now, ok, extra);
        app->last_clear = submit_correction(app->game, now, ok, &events, final ? &credit : nullptr);
        announce_review(app->last_clear);
        handle_events(events);
        if (app->overlay != Overlay::Death) {
            app->overlay = Overlay::Clear;
            app->overlay_t0 = now;
        }
        play_clear_sound();
        app->room_view.path.clear();
        save_all();
    }
    // Anche durante l'autocorrezione ci si può fermare: il tempo per correggere resta fermo
    if (app->game.run.phase == Phase::Correction) draw_secondary_actions(now, y + 80, true, x, w);
}

void draw_room(double now, float top) {
    if (app->game.run.room.kind != RoomKind::Theory) {
        draw_exercise_room(now);
        return;
    }
    if (draw_room_reader(now)) return;
    Run& r = app->game.run;
    const Room& room = r.room;
    float W = float(GetScreenWidth()), cx = W / 2;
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

void draw_break(double now, float top) {
    Run& r = app->game.run;
    float W = float(GetScreenWidth()), cx = W / 2;
    double rem = break_remaining(r, now);
    std::string kind = r.break_kind == BreakKind::Megatoken ? "MEGATOKEN" : r.break_kind == BreakKind::Meal ? "PASTO" : "TOKEN";
    if (rem > 0) {
        ui::text_center("BREAK  ·  " + kind, cx, top + 10, 30, col::blue, true);
        ui::clock_center(ui::fmt_left(rem), cx, top + 56, 120, col::blue);
        ui::text_center("Il tempo della run è fermo. Allo scadere suona la sveglia.", cx, top + 190, 20, col::dim);
    } else {
        double over = overrun_elapsed(r, now);
        double m = penalty_multiplier(over, kOverrunGrace);
        bool blink = std::fmod(GetTime(), 1.0) < 0.5;
        ui::text_center("BREAK FINITO!", cx, top + 10, 40, blink ? col::red : col::orange, true);
        ui::text_center("+" + ui::fmt_time(over), cx, top + 64, 104, over < kOverrunGrace ? col::orange : col::red, true);
        std::string info = over < kOverrunGrace ? "Reward pieni ancora per " + ui::fmt_left(kOverrunGrace - over)
                         : over < kQuarterAt   ? "Reward al " + std::to_string(int(m * 100)) + "%  ·  un quarto tra " + ui::fmt_left(kQuarterAt - over)
                                               : "Reward a un quarto  ·  run persa tra " + ui::fmt_left(kLostAt - over);
        ui::text_center(info, cx, top + 190, 22, col::orange);
    }
    if (btn({cx - 200, top + 250, 400, 80}, "TORNA ALLO STUDIO", true, col::green, 28) || enter_pressed()) {
        end_break(app->game, now);
        StopSound(app->snd.alarm);
        save_all();
    }
}

void draw_emergency(double now, float top) {
    Run& r = app->game.run;
    float W = float(GetScreenWidth()), cx = W / 2;
    double left = kEmergencyMax - (now - r.emergency_start);
    ui::text_center("USCITA DI EMERGENZA", cx, top + 10, 34, col::orange, true);
    ui::clock_center(ui::fmt_left(left), cx, top + 56, 120, col::orange);
    ui::text_center("Tutto è in pausa. Se non torni entro il tempo, la run è persa.", cx, top + 190, 20, col::dim);
    ui::text_center("Uscite di emergenza rimaste: " + std::to_string(kEmergencyStreakLimit - r.emergency_streak) + "/" +
                        std::to_string(kEmergencyStreakLimit) +
                        (r.emergency_streak >= kEmergencyStreakLimit ? "  ·  finite: se chiudi l'app adesso la run è persa"
                                                                     : "  ·  anche chiudere l'app ne usa una"),
                    cx, top + 218, 20, r.emergency_streak >= kEmergencyStreakLimit ? col::red : col::dim);
    if (btn({cx - 200, top + 262, 400, 80}, "RIPRENDI", true, col::green, 30) || enter_pressed()) {
        resume_from_emergency(app->game, now);
        save_all();
    }
}

void draw_run_end(float top) {
    Run& r = app->game.run;
    float W = float(GetScreenWidth()), cx = W / 2;
    if (r.phase == Phase::Completed && r.final_boss) { // la sfida non è una run: hai vinto o hai perso
        bool won = app->last_clear.final_won;
        std::string who = r.final_enigmista ? "L'Enigmista" : "Il Demiurgo";
        ui::text_center(won ? "HAI VINTO!" : "HAI PERSO!", cx, top + 10, 64, won ? col::gold : col::orange, true);
        ui::text_center("Voto: " + ui::fmt_num(app->last_clear.grade, 0) + "/30", cx, top + 100, 30, col::text, true);
        ui::text_center("Score: +" + ui::fmt_num(r.score(), 1) + "   ·   Token: +" + std::to_string(r.tokens_earned) +
                            "   ·   Megatoken: +" + std::to_string(r.megatokens_earned),
                        cx, top + 146, 22, col::dim);
        ui::text_center(won ? who + " è caduto: PLATINO" : who + " ha vinto, per ora: puoi riaffrontarlo", cx, top + 190, 26,
                        won ? col::gold : col::orange, true);
        if (btn({cx - 160, top + 250, 320, 80}, "TORNA AL MENU", true, col::panel_hi, 26) || enter_pressed()) close_run();
        return;
    }
    if (r.phase == Phase::Completed) {
        ui::text_center("RUN COMPLETATA!", cx, top + 10, 64, col::gold, true);
        ui::text_center("Score incassato: " + ui::fmt_num(r.score(), 1), cx, top + 100, 30, col::text, true);
        ui::text_center("Token: +" + std::to_string(r.tokens_earned) + "   ·   Megatoken: +" +
                            std::to_string(r.megatokens_earned) + "   ·   Stanze: " + std::to_string(r.rooms_cleared) +
                            "   ·   Morti: " + std::to_string(r.deaths),
                        cx, top + 146, 22, col::dim);
        bool more = !world_exhausted(app->world, app->progress);
        if (btn({cx - 330, top + 210, 320, 80}, "VICTORY LAP", more, col::gold, 30) || (more && enter_pressed())) {
            Run old = r;
            start_new_run(r.lap + 1, false, &old, int(old.floors.size()));
            return;
        }
        if (btn({cx + 10, top + 210, 320, 80}, "TORNA AL MENU", true, col::panel_hi, 26)) close_run();
        ui::text_center("Il victory lap riparte subito, più difficile, e tiene oggetti e coins.", cx, top + 312, 18, col::dim);
    } else {
        ui::text_center("RUN PERSA", cx, top + 10, 64, col::red, true);
        ui::text_center(r.end_reason, cx, top + 100, 26, col::text, true);
        ui::text_center("Score perso: " + ui::fmt_num(r.score(), 1) + "   ·   Token persi: " +
                            std::to_string(r.tokens_earned),
                        cx, top + 146, 22, col::dim);
        if (btn({cx - 160, top + 210, 320, 80}, "TORNA AL MENU", true, col::panel_hi, 26) || enter_pressed()) close_run();
    }
}

void draw_checkpoint(float top) {
    Run& r = app->game.run;
    float W = float(GetScreenWidth()), cx = W / 2;
    bool lost = !r.end_reason.empty();
    if (lost) {
        ui::text_center("PIANO PERSO", cx, top + 10, 60, col::red, true);
        ui::text_center(r.end_reason, cx, top + 96, 24, col::text, true);
        ui::text_center("Lo score incassato ai checkpoint precedenti resta tuo. Il piano riparte dall'inizio.", cx,
                        top + 138, 20, col::dim);
    } else {
        ui::text_center("CHECKPOINT", cx, top + 10, 64, col::green, true);
        ui::text_center("Piano " + std::to_string(r.floor) + " completato: lo score è al sicuro.", cx, top + 96, 26,
                        col::text, true);
        ui::text_center("Totale incassato in questa partita: " + ui::fmt_num(r.cashed, 1) + "   ·   pagine fatte: " +
                            std::to_string(app->progress.next_page) + " / " + std::to_string(app->world.pages.size()),
                        cx, top + 138, 20, col::dim);
    }
    if (btn({cx - 330, top + 200, 320, 80}, lost ? "RIPROVA IL PIANO" : "CONTINUA", true, col::green, 28) || enter_pressed()) {
        resume_checkpoint(app->game, now_s());
        save_all();
    }
    if (btn({cx + 10, top + 200, 320, 80}, "SALVA ED ESCI", true, col::panel_hi, 26)) park_run();
    ui::text_center("Finché sei al checkpoint i tempi sono fermi.", cx, top + 300, 18, col::dim);
}

void draw_run(double now) {
    float W = float(GetScreenWidth()), H = float(GetScreenHeight());
    draw_hud(now);
    Run& r = app->game.run;
    bool reader = (r.phase == Phase::Room && (r.room.kind != RoomKind::Theory || room_has_reader(r.room))) ||
                  r.phase == Phase::Correction || r.phase == Phase::Intermezzo;
    float top = 190;
    draw_sandbox_banner(now);
    switch (r.phase) {
    case Phase::Intermezzo: draw_map_screen(now); break;
    case Phase::Room: draw_room(now, top); break;
    case Phase::Break: draw_break(now, top); break;
    case Phase::Emergency: draw_emergency(now, top); break;
    case Phase::Completed:
    case Phase::Lost: draw_run_end(top); break;
    case Phase::Checkpoint: draw_checkpoint(top); break;
    case Phase::Correction: draw_correction(now); break;
    }

    // Appena avviata, prima della prima stanza: si esce senza perdere niente, come se non fosse partita
    if (run_active() && can_leave_unstarted(r) && !app->sandbox) {
        Rectangle lb{24, H - 64, 240, 44};
        if (btn(lb, r.quick ? "Esci dalla partita" : "Esci dalla run", true, col::panel_hi, 18)) {
            leave_unstarted(app->game, now);
            show_toast("Run chiusa prima di cominciare: non conta come persa", 4);
            close_run();
            return;
        }
        if (ui::input_enabled() && CheckCollisionPointRec(GetMousePosition(), lb))
            ui::tooltip("Nessuna stanza ancora: uscire non conta come run persa", lb.x, lb.y - 40, col::text, 15);
    } else if (run_active() && r.phase != Phase::Checkpoint) {
        bool confirming = now < app->confirm_until;
        std::string sure = r.quick ? "SICURO? PERDI IL PIANO" : "SICURO? PERDI TUTTO";
        if (btn({24, H - 64, confirming ? 300.f : 200.f, 44}, confirming ? sure : (r.quick ? "Abbandona piano" : "Abbandona run"), true,
                confirming ? col::red : col::panel_hi, 18)) {
            if (confirming) {
                abandon(app->game, now);
                PlaySound(app->snd.death);
                save_all();
            } else {
                app->confirm_until = now + 3;
            }
        }
    }
    // Il menu non mette in pausa: i tempi della run continuano a scorrere.
    // Modalità debug: far passare il tempo della fase corrente
    if (app->game.debug && run_active()) {
        float bx = reader ? W - 420 : W - 620, by = H - 48; // a sinistra del tasto Menu, se è in basso a destra
        DrawRectangleRounded({bx - 10, by - 6, 412, 42}, 0.3f, 6, Fade(col::orange, 0.25f));
        ui::text("DEBUG", bx, by + 6, 15, col::orange, true);
        if (btn({bx + 60, by, 100, 30}, "+1 min", true, col::panel_hi, 15)) debug_skip(app->game, now, 60), save_all();
        if (btn({bx + 168, by, 100, 30}, "+5 min", true, col::panel_hi, 15)) debug_skip(app->game, now, 300), save_all();
        if (btn({bx + 276, by, 120, 30}, "+30 min", true, col::panel_hi, 15)) debug_skip(app->game, now, 1800), save_all();
        // Soldi della run
        DrawRectangleRounded({bx - 10, by - 48, 412, 42}, 0.3f, 6, Fade(col::orange, 0.25f));
        ui::text("SOLDI", bx, by - 36, 15, col::orange, true);
        for (int i = 0; i < 3; ++i) {
            int amount = i == 0 ? 10 : i == 1 ? 50 : 200;
            if (btn({bx + 60 + float(i) * 112, by - 42, 104, 30}, "+" + std::to_string(amount) + " coins", true, col::gold, 15)) {
                r.coins += amount;
                PlaySound(app->snd.coin);
                save_all();
            }
        }
    }
    Rectangle menu = reader ? Rectangle{24, H - 116, 160, 44} : Rectangle{W - 184, H - 64, 160, 44};
    if (btn(menu, "Menu", true, col::panel_hi, 18)) go(Screen::Start);
}

// ---------------------------------------------------------------- overlay

void update_particles(float dt) {
    float H = float(GetScreenHeight());
    for (auto& p : app->particles) {
        p.v.y += 260 * dt;
        p.p.x += p.v.x * dt;
        p.p.y += p.v.y * dt;
        p.rot += p.vr * dt;
    }
    std::erase_if(app->particles, [H](const Particle& p) { return p.p.y > H + 40; });
    for (const auto& p : app->particles)
        DrawRectanglePro({p.p.x, p.p.y, p.size, p.size * 0.6f}, {p.size / 2, p.size * 0.3f}, p.rot, p.c);
}

bool overlay_dismissed(double now) {
    if (now - app->overlay_t0 < 0.8) return false;
    bool click = IsMouseButtonReleased(MOUSE_BUTTON_LEFT);
    bool key = IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER) || IsKeyPressed(KEY_SPACE);
    if (key) app->enter_consumed = true;
    return click || key;
}

void draw_checkers(Rectangle r, float cell) {
    for (int i = 0; i * cell < r.width; ++i)
        for (int j = 0; j * cell < r.height; ++j)
            DrawRectangleRec({r.x + i * cell, r.y + j * cell, std::min(cell, r.width - i * cell), std::min(cell, r.height - j * cell)},
                             (i + j) % 2 ? col::text : Color{20, 20, 20, 255});
}

void draw_overlay(double now) {
    float W = float(GetScreenWidth()), H = float(GetScreenHeight()), cx = W / 2;
    if (app->overlay == Overlay::None) return;
    float t = float(now - app->overlay_t0);
    DrawRectangle(0, 0, int(W), int(H), Fade(BLACK, std::min(0.75f, t * 3)));
    const RoomResult& lc = app->last_clear;
    float extra = app->overlay == Overlay::Clear
                      ? 38.f * float(lc.megatoken + lc.checkpoint + (lc.questions > 0) + (lc.bonus > 0) + (lc.coins > 0) +
                                     (lc.kind == RoomKind::Lives ? -1 : 0)) +
                            (lc.loot.empty() ? 0.f : 30.f * float(std::min<size_t>(3, 1 + lc.loot.size() / 4)) + 8) +
                            (lc.measured && !lc.room.empty() ? 50.f : 0.f)
                      : 0.f;
    Rectangle box{cx - 330, H / 2 - 210 - extra / 2, 660, 420 + extra};

    if (app->overlay == Overlay::Clear) {
        const RoomResult& res = app->last_clear;
        ui::panel(box);
        draw_checkers({box.x + 20, box.y + 18, box.width - 40, 24}, 12);
        float s = std::min(1.f, t * 4);
        float pop = s < 1 ? s * 1.15f : 1.f + 0.03f * std::sin(t * 6);
        std::string title = res.boss ? "BOSS SCONFITTO!" : res.flawless ? "PERFETTO!" : "ROOM CLEARED!";
        if (res.exam) title = res.grade >= kPassGrade ? (res.grade >= 30 ? "30 E LODE!" : "PROMOSSO!") : "BOCCIATO";
        if (app->game.run.final_boss) title = res.final_won ? "HAI VINTO!" : "HAI PERSO!";
        ui::text_center(title, cx, box.y + 58, 54 * pop, res.exam && res.grade < kPassGrade ? col::orange : res.boss ? col::purple : col::gold,
                        true);
        float y = box.y + 140;
        auto line = [&](const std::string& k, const std::string& v, Color c) {
            ui::text(k, box.x + 70, y, 24, col::dim);
            ui::text_right(v, box.x + box.width - 70, y, 26, c, true);
            y += 38;
        };
        bool final = app->game.run.final_boss;
        line("Il tuo tempo", ui::fmt_time(res.actual_seconds), col::text);
        if (final) { // la sfida al Demiurgo: il tempo della prova e il voto (niente tempo da battere)
            line("Durata della prova", ui::fmt_time(res.hidden_seconds), col::text);
        } else if (res.exam) { // l'Enigmista: basta il voto
            line("Durata della prova", ui::fmt_time(res.hidden_seconds), col::text);
            line("Voto", ui::fmt_num(res.grade, 0) + "/30" + (res.grade < kPassGrade ? "  ·  niente premi" : ""),
                 res.grade >= kPassGrade ? col::green : col::orange);
        } else if (res.kind != RoomKind::Lives) {
            line("Tempo da battere", ui::fmt_time(res.hidden_seconds), col::text);
            line("Risultato", res.beaten ? "BATTUTO!" : "FUORI TEMPO", res.beaten ? col::green : col::orange);
        }
        if (final)
            line("Voto", ui::fmt_num(res.grade, 0) + "/30  (serviva " + std::to_string(app->game.run.final_target) + ")",
                 res.final_won ? col::green : col::orange);
        else if (res.questions > 0 && !res.exam)
            line("Giusti", std::to_string(res.correct) + " / " + std::to_string(res.questions),
                 res.correct == res.questions ? col::green : col::text);
        float count = std::min(1.f, std::max(0.f, (t - 0.4f) / 1.0f));
        if (res.bonus > 0) line(res.flawless ? "Bonus senza errori" : "Bonus", "+" + ui::fmt_num(res.bonus * count, 1), col::gold);
        line(res.correction_factor < 1 ? "Score (correzione lenta: " + std::to_string(int(std::lround(res.correction_factor * 100))) + "%)"
                                       : "Score",
             "+" + ui::fmt_num(res.score_gain * count, 1), col::gold);
        line("Token", "+" + std::to_string(res.tokens), col::blue);
        if (res.coins) line("Coins", "+" + std::to_string(res.coins), col::gold);
        if (res.megatoken) line("MEGATOKEN!", "+1", col::purple);
        if (res.checkpoint) line("CHECKPOINT: incassati", ui::fmt_num(res.cashed, 1), col::green);
        if (!res.loot.empty()) {
            y += 4;
            ui::text_wrapped("Trovato: " + loot_text(res.loot), box.x + 70, y, box.width - 140, 19, col::green, 3);
            y += 30.f * float(std::min<size_t>(3, 1 + res.loot.size() / 4)) + 8;
        }
        // Quanto conta la stanza per le velocità: si può ancora cambiare (le velocità si ricalcolano)
        Rectangle rate{box.x + box.width - 70 - kRateSwitchW, y + 6, kRateSwitchW, 28};
        if (res.measured && !res.room.empty()) {
            y += 6;
            ui::text("Conta per le velocità", box.x + 70, y + 2, 22, col::dim);
            double w = app->last_clear.rate_weight;
            if (rate_switch(rate.x, y, w, true)) {
                app->last_clear.rate_weight = w;
                set_room_rate_weight(app->progress, res.room, w);
                save_all();
            }
        }
        if (t > 0.8f)
            ui::text_center(res.run_completed ? "Clicca per vedere il riepilogo della run" : "Clicca o premi Invio per continuare",
                            cx, box.y + box.height - 36, 18, col::dim);
        bool on_switch = res.measured && CheckCollisionPointRec(GetMousePosition(), rate); // non chiude il riepilogo
        if (!on_switch && overlay_dismissed(now)) {
            app->overlay = Overlay::None;
            if (res.run_completed && !app->game.run.final_boss) { // la sfida ha già avuto il suo suono
                PlaySound(app->snd.complete);
                spawn_confetti(250);
            }
        }
    } else if (app->overlay == Overlay::Death) {
        ui::panel(box, Color{60, 18, 20, 255});
        ui::text_center("SEI MORTO", cx, box.y + 50, 64, col::red, true);
        const Run& r = app->game.run;
        ui::text_center("Hai perso " + ui::fmt_num(app->death_lost, 1) + " di score", cx, box.y + 160, 28, col::text, true);
        ui::text_center("Score bloccato: " + ui::fmt_num(r.score_locked, 1) + "  (non verrà più dimezzato)", cx,
                        box.y + 206, 20, col::dim);
        ui::text_center("Cuori ripristinati. La run continua.", cx, box.y + 240, 20, col::dim);
        if (t > 0.8f) ui::text_center("Clicca per continuare", cx, box.y + box.height - 36, 18, col::dim);
        if (overlay_dismissed(now)) app->overlay = Overlay::None;
    }
}

void draw_hurt_flash(double now) {
    if (now >= app->hurt_until) return;
    float a = float((app->hurt_until - now) / 0.7);
    int W = GetScreenWidth(), H = GetScreenHeight();
    Color c = Fade(col::red, 0.45f * a);
    for (int i = 0; i < 4; ++i) {
        int th = 10 + i * 10;
        Color ci = Fade(c, 1.0f - i * 0.22f);
        DrawRectangle(0, 0, W, th, ci);
        DrawRectangle(0, H - th, W, th, ci);
        DrawRectangle(0, 0, th, H, ci);
        DrawRectangle(W - th, 0, th, H, ci);
    }
}

void draw_toast(double now) {
    if (now >= app->toast_until || app->toast.empty()) return;
    float W = float(GetScreenWidth()), H = float(GetScreenHeight());
    if (ui::has_latex(app->toast)) { // nomi di argomenti con formule
        float w = ui::rich_width(app->toast, 20), h = ui::rich_text(app->toast, 0, 0, w + 2, 20, col::text, 1, false);
        Rectangle r{W / 2 - w / 2 - 20, H - 120, w + 40, std::max(44.f, h + 22)};
        DrawRectangleRounded(r, 0.4f, 8, Fade(col::panel_hi, 0.95f));
        ui::rich_text(app->toast, W / 2 - w / 2, r.y + (r.height - h) / 2, w + 2, 20, col::text, 1);
        return;
    }
    Vector2 m = ui::measure(app->toast, 20);
    Rectangle r{W / 2 - m.x / 2 - 20, H - 120, m.x + 40, 44};
    DrawRectangleRounded(r, 0.4f, 8, Fade(col::panel_hi, 0.95f));
    ui::text_center(app->toast, W / 2, r.y + 11, 20, col::text);
}

std::string window_title(double now) {
    if (!app->has_run) return "Studify";
    const Run& r = app->game.run;
    switch (r.phase) {
    case Phase::Room: return "Studify · stanza " + ui::fmt_time(room_elapsed(r, now));
    case Phase::Intermezzo: return "Studify · tra le stanze " + ui::fmt_time(between_elapsed(r, now));
    case Phase::Break: {
        double rem = break_remaining(r, now);
        return rem > 0 ? "Studify · break " + ui::fmt_left(rem) : "Studify · BREAK FINITO +" + ui::fmt_time(overrun_elapsed(r, now));
    }
    case Phase::Emergency: return "Studify · emergenza " + ui::fmt_left(kEmergencyMax - (now - r.emergency_start));
    case Phase::Checkpoint: return "Studify · checkpoint";
    case Phase::Correction: return "Studify · autocorrezione";
    default: return "Studify";
    }
}


} // namespace sapp
