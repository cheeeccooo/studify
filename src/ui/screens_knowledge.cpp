// Il modello delle conoscenze nell'interfaccia (DESIGN.md §3.8): gli argomenti nel dettaglio del world, il
// pannello "già studiato" e la valutazione delle conoscenze preparata dal Demiurgo.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <future>

#include "save/save.hpp"
#include "ui/app_state.hpp"
#include "ui/math.hpp"

namespace sapp {

namespace {

PlacementState& pl() { return app->placement; }

void start_test(const std::string& topic, const ai::PlacementTest& t, double now) {
    PlacementState& s = pl();
    s.topic = topic;
    s.test = t;
    s.answers.assign(t.questions.size(), -1);
    s.marks.assign(t.questions.size(), -1);
    s.notes.assign(t.questions.size(), ui::TextField{});
    s.know.assign(t.questions.size(), -1);
    s.note_on.assign(t.questions.size(), 0);
    s.checked = false;
    s.done = false;
    s.scroll = 0;
    s.t0 = now;
    s.result.clear();
    app->topic_panel.clear();
    go(Screen::Placement);
}

std::string topic_title(const std::string& id) {
    const Topic* t = app->world.topic(id);
    return t ? t->title : id;
}

} // namespace

// Icona della valutazione: stella d'oro (superata) o diamante (tutto giusto)
void draw_eval_badge(Vector2 c, float r, int badge) {
    if (badge == kBadgeStar) {
        Vector2 pts[10];
        for (int k = 0; k < 10; ++k) {
            float a = -PI / 2 + float(k) * PI / 5, rr = k % 2 ? r * 0.45f : r;
            pts[k] = {c.x + rr * std::cos(a), c.y + rr * std::sin(a)};
        }
        for (int k = 0; k < 10; ++k) ui::triangle(c, pts[k], pts[(k + 1) % 10], col::gold);
    } else if (badge == kBadgeDiamond) {
        Color light{150, 230, 250, 255}, mid{70, 180, 230, 255}, dark{40, 120, 190, 255};
        Vector2 top{c.x, c.y - r}, bottom{c.x, c.y + r}, left{c.x - r * 0.8f, c.y - r * 0.15f}, right{c.x + r * 0.8f, c.y - r * 0.15f};
        ui::triangle(left, top, {c.x, c.y - r * 0.15f}, light);
        ui::triangle({c.x, c.y - r * 0.15f}, top, right, mid);
        ui::triangle(left, {c.x, c.y - r * 0.15f}, bottom, mid);
        ui::triangle({c.x, c.y - r * 0.15f}, right, bottom, dark);
    }
}

void placement_demo(const std::string& topic, bool checked, double now) {
    if (auto t = ai::load_placement(app->world.dir, topic)) {
        start_test(topic, *t, now - 300);
        if (checked) {
            PlacementState& s = pl();
            for (size_t i = 0; i < s.answers.size(); ++i) s.answers[i] = int(i % 2);
            s.checked = true;
            for (size_t i = 0; i < s.test.questions.size(); ++i)
                if (s.test.questions[i].vf) s.marks[i] = s.answers[i] == (s.test.questions[i].answer ? 1 : 0) ? 1 : 0;
        }
    }
}

// Riga di un argomento nel dettaglio del world: titolo, barra (tratteggiata se dichiarato), stato; clic = pannello
void draw_topic_row(Rectangle row, const TopicProgress& tp) {
    float t = tp.total ? float(tp.done) / float(tp.total) : 0;
    float bw = 140, bx = row.x + row.width - bw;
    bool hover = ui::input_enabled() && ui::mouse_in_clip() && CheckCollisionPointRec(GetMousePosition(), row);
    if (hover) {
        DrawRectangleRounded({row.x - 6, row.y - 3, row.width + 12, row.height}, 0.3f, 6, col::panel_hi);
        ui::set_cursor(MOUSE_CURSOR_POINTING_HAND);
        if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) app->topic_panel = tp.id, PlaySound(app->snd.click);
    }
    Color tc = tp.review ? col::orange : t >= 1 ? col::green : col::text;
    // L'icona della valutazione, se c'è, prima del titolo
    float tx = row.x;
    if (tp.badge != kBadgeNone) {
        draw_eval_badge({row.x + 8, row.y + 10}, 8, tp.badge);
        tx += 22;
    }
    // Quanto ci metti su questo argomento, alla tua velocità: minuti a pagina e a esercizio
    std::string rate;
    {
        const WorldProgress& pr = app->progress;
        double pages = 0, pmin = 0, exs = 0, emin = 0;
        for (const auto& pg : app->world.pages)
            if (pg.topic == tp.id) pages++, pmin += pg.est_minutes;
        for (const auto& e : app->world.exercises) {
            auto ts = exercise_topics(app->world, e);
            if (std::find(ts.begin(), ts.end(), tp.id) != ts.end()) exs++, emin += e.est_minutes;
        }
        auto mins = [](double m) { return std::to_string(std::max(1, int(std::lround(m)))) + "'"; };
        if (pages > 0) rate = mins(pmin / pages * theory_speed(pr, tp.id)) + "/pag";
        if (exs > 0) rate += (rate.empty() ? "" : "  ") + mins(emin / exs * pr.ex_speed) + "/es";
    }
    float rate_w = rate.empty() ? 0 : ui::measure(rate, 14).x + 16;
    if (!rate.empty()) ui::text(rate, bx - 96 - rate_w, row.y + 3, 14, col::dim);
    float room_w = bx - tx - 104 - rate_w;
    bool fits = (ui::has_latex(tp.title) ? ui::rich_width(tp.title, 18) : ui::measure(tp.title, 18).x) <= room_w;
    if (ui::has_latex(tp.title)) ui::rich_text(tp.title, tx, row.y, room_w, 18, tc, 1);
    else ui::text(ui::ellipsize(tp.title, room_w, 18), tx, row.y, 18, tc);
    if (hover && !fits) ui::tooltip(tp.title, row.x, row.y + row.height, tc);
    Rectangle bar{bx, row.y + 5, bw, 10};
    if (tp.mark == kMarkDeclared) { // dichiarato: tratteggiato
        DrawRectangleRounded(bar, 0.5f, 6, col::bg);
        for (float sx = bar.x; sx < bar.x + bar.width; sx += 10)
            DrawRectangleRec({sx, bar.y + 2, 6, bar.height - 4}, Fade(col::green, 0.7f));
    } else {
        ui::progress_bar(bar, t, t >= 1 ? col::green : col::orange);
    }
    std::string right = tp.review ? "ripasso" : tp.mark == kMarkVerified ? "superato" : tp.mark == kMarkDeclared ? "segnato"
                                                                                                                : std::to_string(int(t * 100)) + "%";
    ui::text_right(right, bx - 10, row.y, 16, tp.review ? col::orange : tp.mark ? col::green : col::dim);
    if (tp.mastery >= 0) { // padronanza delle sue capacità
        Color mc = tp.mastery >= 0.7 ? col::green : tp.mastery >= 0.4 ? col::gold : col::red;
        Vector2 dot{bx - 70 - 8, row.y + 10};
        DrawCircleV(dot, 5, mc);
        if (hover && CheckCollisionPointCircle(GetMousePosition(), dot, 9))
            ui::tooltip("Padronanza " + std::to_string(int(std::lround(tp.mastery * 100))) + "%: come vanno esercizi e valutazioni",
                        dot.x - 200, row.y + row.height, mc);
    }
}

// Pannello di un argomento: già studiato, valuta conoscenze, azzera valutazione
// Lo stato dell'argomento: letto, dichiarato, verificato, da ripassare, la padronanza. Ritorna l'altezza
static float draw_topic_state(const std::string& id, const TopicProgress& tp, int mark, int badge, float x, float y, float w) {
    const WorldProgress& p = app->progress;
    float y0 = y;
    std::string state = mark == kMarkVerified ? "Valutazione superata: vale anche per il platino."
                      : mark == kMarkDeclared ? "Segnato come già studiato: sblocca gli esercizi, ma per il platino serve la valutazione."
                      : tp.done >= tp.total && tp.total ? "Studiato nelle stanze di teoria."
                                                        : "Pagine lette: " + std::to_string(tp.done) + " su " + std::to_string(tp.total) + ".";
    y += ui::text_wrapped(state, x, y, w, 17, mark ? col::green : col::dim, 3) + 6;
    if (badge != kBadgeNone)
        y += ui::text_wrapped(badge == kBadgeDiamond ? "Diamante: valutazione con tutte le risposte giuste."
                                                     : "Stella: valutazione superata. Con tutte le risposte giuste è un diamante (serve per il Dead God).",
                              x, y, w, 17, badge == kBadgeDiamond ? Color{120, 210, 245, 255} : col::gold, 2) + 6;
    if (p.review.count(id)) y += ui::text_wrapped("Da ripassare: la prossima stanza di teoria ripassa le pagine dove sei più debole.", x, y, w, 17, col::orange, 2) + 6;
    if (tp.mastery >= 0)
        y += ui::text_wrapped("Padronanza delle sue capacità: " + std::to_string(int(std::lround(tp.mastery * 100))) + "%", x, y, w, 17,
                              col::text, 1) + 6;
    return y - y0 + 14;
}

// GIÀ STUDIATO e QUESTO E I PRECEDENTI: dichiarano l'argomento (e quelli prima) senza leggerlo. Ritorna l'altezza
static float draw_mark_buttons(const std::string& id, PlacementState& s, float x, float y, float w) {
    WorldProgress& p = app->progress;
    ui::text("Lo sai già?", x, y, 18, col::gold, true);
    y += 30;
    if (btn({x, y, 290, 46}, "GIÀ STUDIATO", true, col::green, 18)) {
        mark_topic(p, id, kMarkDeclared);
        s.offer_test = id;
        save_all();
    }
    if (btn({x + 302, y, w - 302, 46}, "QUESTO E I PRECEDENTI", true, col::panel_hi, 16)) {
        for (const auto& t : topic_progress(app->world, p)) {
            if (!(t.done >= t.total && t.total) && topic_mark(p, t.id) == kMarkNone) mark_topic(p, t.id, kMarkDeclared);
            if (t.id == id) break;
        }
        s.offer_test = id;
        save_all();
    }
    return 88;
}

// VALUTA CONOSCENZE: una valutazione pronta si usa, se no la prepara il Demiurgo in sottofondo. Ritorna true se la
// valutazione è cominciata (si cambia schermata); y avanza
static bool draw_evaluate_button(const std::string& id, PlacementState& s, double now, float x, float& y, float w) {
    bool preparing = app->placement_job.valid() && s.job_topic == id;
    if (app->placement_job.valid() && app->placement_job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        ai::PlacementTest t = app->placement_job.get();
        std::string topic = s.job_topic;
        s.job_topic.clear();
        preparing = false;
        if (t.ok && topic == id) {
            start_test(topic, t, now);
            return true;
        }
        s.error = t.ok ? "" : t.error;
    }
    auto cached = ai::load_placement(app->world.dir, id);
    std::string label = preparing ? std::string(app->world.quick ? "L'ENIGMISTA" : "IL DEMIURGO") + " PREPARA LA VALUTAZIONE..."
                                  : "VALUTA CONOSCENZE";
    bool ok = !preparing && (cached || !app->claude_version.empty()) && !app->placement_job.valid();
    if (btn({x, y, w, 50}, label, ok, col::purple, 19)) {
        if (cached) {
            start_test(id, *cached, now);
            return true;
        }
        s.error.clear();
        s.job_topic = id;
        app->placement_job = std::async(std::launch::async, [root = app->root, world = app->world, settings = app->settings, id] {
            return ai::generate_placement(root, world, settings, id);
        });
    }
    y += 58;
    if (!s.error.empty()) y += ui::text_wrapped("Errore: " + s.error, x, y, w, 15, col::red, 2) + 6;
    else if (!cached && app->claude_version.empty()) y += ui::text_wrapped("Serve Claude Code per preparare la valutazione.", x, y, w, 15, col::orange, 1) + 6;
    return false;
}

// AZZERA VALUTAZIONE: segno, icona e ripasso. Si conferma; con un'icona guadagnata, due volte
static void draw_reset_evaluation(const std::string& id, int badge, Rectangle b, double now) {
    WorldProgress& p = app->progress;
    int stages = badge != kBadgeNone ? 2 : 1;
    int stage = 0;
    for (int k = 1; k <= stages; ++k)
        if (app->confirm_dir == "eval" + std::to_string(k) + ":" + id && now < app->confirm_until) stage = k;
    std::string label = stage == 0 ? "AZZERA VALUTAZIONE"
                      : stage < stages ? "SICURO? PERDI " + std::string(badge == kBadgeDiamond ? "IL DIAMANTE" : "LA STELLA")
                                       : "CONFERMA: AZZERA";
    if (!btn(b, label, true, stage ? col::red : col::panel_hi, 16)) return;
    if (stage == stages) {
        reset_evaluation(app->world, p, id);
        app->confirm_dir.clear();
        save_all();
    } else {
        app->confirm_dir = "eval" + std::to_string(stage + 1) + ":" + id;
        app->confirm_until = now + 4;
    }
}

void draw_topic_panel(double now) {
    std::string id = app->topic_panel;
    if (id.empty()) return;
    PlacementState& s = pl();
    WorldProgress& p = app->progress;
    float W = app_width(), H = float(GetScreenHeight());
    DrawRectangle(0, 0, int(W), int(H), Fade(BLACK, 0.6f));
    Rectangle a{W / 2 - 330, H / 2 - 230, 660, 460};
    ui::panel(a, col::panel);
    DrawRectangleRoundedLinesEx(a, 0.06f, 8, 2, col::purple);
    float x = a.x + 28, w = a.width - 56, y = a.y + 22;
    int badge = eval_badge(p, id);
    if (badge != kBadgeNone) draw_eval_badge({a.x + a.width - 44, a.y + 38}, 16, badge);
    if (ui::has_latex(topic_title(id))) y += ui::rich_text(topic_title(id), x, y, w - (badge ? 40 : 0), 26, col::text, 2) + 10;
    else y += ui::text_wrapped(topic_title(id), x, y, w - (badge ? 40 : 0), 26, col::text, 2) + 10;

    int mark = topic_mark(p, id);
    TopicProgress tp;
    for (const auto& t : topic_progress(app->world, p))
        if (t.id == id) tp = t;
    y += draw_topic_state(id, tp, mark, badge, x, y, w);
    bool can_mark = mark == kMarkNone && !(tp.done >= tp.total && tp.total);
    if (can_mark) y += draw_mark_buttons(id, s, x, y, w);
    if (s.offer_test == id && mark == kMarkDeclared)
        y += ui::text_wrapped("Segnato. Vuoi verificarlo con una valutazione di 5-10 minuti? Serve per il platino, e dice al Demiurgo "
                              "da dove partire con gli esercizi.",
                              x, y, w, 16, col::purple, 3) + 8;
    // Valuta conoscenze: sempre, anche su un argomento già superato (per il diamante, o per controllare)
    if (draw_evaluate_button(id, s, now, x, y, w)) return;
    if (mark != kMarkNone || badge != kBadgeNone || p.review.count(id)) draw_reset_evaluation(id, badge, {x, a.y + a.height - 64, 300, 44}, now);
    if (btn({a.x + a.width - 28 - 180, a.y + a.height - 64, 180, 44}, "CHIUDI", true, col::panel_hi, 17) || back_pressed()) {
        app->topic_panel.clear();
        s.offer_test.clear();
    }
}

// La valutazione: vero/falso che si correggono da soli, domande aperte che si valutano sulla soluzione
// Una domanda della valutazione: il foglio, la risposta (o quella data), e dopo CORREGGI la soluzione. Ritorna l'altezza
static float draw_placement_question(PlacementState& s, size_t i, float x, float y, float w) {
    const auto& q = s.test.questions[i];
    float y0 = y;
    ui::text(std::to_string(i + 1) + (q.vf ? ".  Vero o falso?" : ".  Rispondi"), x, y, 16, col::purple, true);
    y += 24;
    // Domande e soluzioni in LaTeX, con le formule disegnate dall'app, su fogli color carta
    y += ui::sheet(ui::plain_math(q.text), x, y, w, 19, ui::Sheet::Question) + 12;
    if (q.vf) {
        int a = s.answers[i];
        if (s.checked) { // al posto dei tasti: la risposta data, e l'esito
            bool ok = a == (q.answer ? 1 : 0);
            y += ui::answer_row(a < 0 ? "" : a ? "Vero" : "Falso", x, y, a < 0 ? -1 : int(ok)) + 10;
        } else {
            if (btn({x, y, 130, 40}, "VERO", true, a == 1 ? col::blue : col::panel_hi, 17)) s.answers[i] = 1;
            if (btn({x + 140, y, 130, 40}, "FALSO", true, a == 0 ? col::blue : col::panel_hi, 17)) s.answers[i] = 0;
            y += 50;
        }
    } else if (!s.checked) { // si risponde sul quaderno: qui la so / non la so, e volendo una nota
        y += draw_know_row(x, y, w, s.know[i], s.note_on[i], s.notes[i]);
    } else { // al posto dei tasti: la risposta data, e sotto la nota se c'è
        int k = s.know[i];
        y += ui::answer_row(k == 1 ? "La so" : k == 0 ? "Non la so" : "", x, y) + 10;
        if (!s.notes[i].text.empty()) y += ui::note_box(s.notes[i].text, x, y, w) + 10;
    }
    if (s.checked) {
        ui::SolutionOriginal fold; // la soluzione si chiude con un clic sulla testata
        fold.collapsed = sol_fold("valutazione#" + s.topic + "#" + std::to_string(i));
        y += ui::solution_sheet(ui::plain_math(q.solution), x + 24, y, w - 24, 18, "SOLUZIONE", q.vf ? int(q.answer) : -1, &fold) + 8;
        if (!q.vf && s.know[i] == 1) y += draw_self_check_row(x + 24, y, s.marks[i], false);
        else if (!q.vf) y += draw_unanswered_note(x + 24, y, s.know[i]);
    }
    y += 18;
    DrawLineEx({x, y - 9}, {x + w, y - 9}, 1, col::line);
    return y - y0;
}

// CORREGGI: i vero/falso si correggono da soli; le aperte senza "la so" sono sbagliate, le altre le valuta lo studente
static void check_placement(PlacementState& s) {
    s.checked = true;
    for (size_t i = 0; i < s.test.questions.size(); ++i)
        if (s.test.questions[i].vf) s.marks[i] = s.answers[i] == (s.test.questions[i].answer ? 1 : 0) ? 1 : 0;
        else if (s.know[i] != 1) s.marks[i] = 0;
}

static std::string evaluation_result_text(EvalOutcome outcome, int before, double pct) {
    switch (outcome) {
    case EvalOutcome::Passed: {
        std::string r = pct >= 1 - 1e-9 ? "Tutto giusto: diamante! L'argomento conta come studiato, anche per il platino."
                                        : "Superata: stella! Con tutte le risposte giuste sarebbe un diamante.";
        if (before == kBadgeDiamond && pct < 1) r += " Il diamante che avevi resta.";
        return r;
    }
    case EvalOutcome::Review: {
        std::string r = "Non superata: la prossima stanza di teoria è un ripasso su quello che hai sbagliato.";
        if (before != kBadgeNone) r += before == kBadgeDiamond ? " Il diamante resta." : " La stella resta.";
        return r;
    }
    case EvalOutcome::QuickReview: return "Quasi: niente lettura completa, ma un ripasso veloce su quello che hai sbagliato.";
    case EvalOutcome::Unmarked:
    case EvalOutcome::ToStudy: break;
    }
    return "Meglio studiarlo: l'argomento resta da fare nelle stanze di teoria. Nessun problema.";
}

// CONCLUDI: la padronanza delle capacità, l'esito dell'argomento, il registro; il tempo della valutazione è studio vero
static void conclude_placement(PlacementState& s, double now, int right, double pct, double el) {
    size_t n = s.test.questions.size();
    s.done = true;
    WorldProgress& p = app->progress;
    for (size_t i = 0; i < n; ++i) record_capability(p, s.test.questions[i].capability, s.marks[i] == 1, now);
    int before = eval_badge(p, s.topic);
    s.result = evaluation_result_text(record_evaluation(app->world, p, s.topic, pct, now), before, pct);
    std::vector<std::string> notes;
    for (const auto& f : s.notes) notes.push_back(f.text);
    ai::record_placement_result(app->world.dir, s.topic,
                                {{"t", now}, {"answers", s.answers}, {"marks", s.marks}, {"notes", notes}, {"know", s.know},
                                 {"right", right}, {"questions", n}, {"seconds", el}});
    ai::archive_placement(app->world.dir, s.topic); // la prossima valutazione avrà domande nuove
    app->profile.total_study_seconds += el;
    app->profile.score += el / 60.0;
    append_log(app->log_path, now, "placement_test", {{"world", app->world.dir}, {"topic", s.topic}, {"right", right}, {"questions", n}, {"seconds", el}});
    PlaySound(pct >= kEvalPass ? app->snd.fanfare : app->snd.click);
    if (pct >= kEvalPass) spawn_confetti(pct >= 1 ? 260 : 150);
    save_all();
}

void draw_placement(double now) {
    PlacementState& s = pl();
    float W = app_width(), H = float(GetScreenHeight());
    draw_title("VALUTA CONOSCENZE", topic_title(s.topic));
    size_t n = s.test.questions.size();
    if (n == 0) {
        go(Screen::WorldDetail);
        return;
    }
    double el = now - s.t0;
    ui::text_right("tempo " + ui::fmt_time(el) + "  ·  5-10 minuti, senza fretta", W - 40, 100, 17, col::dim);

    // Le domande, in un pannello che scorre
    Rectangle area{40, 136, W - 80, H - 136 - 110};
    ui::panel(area);
    static float content = 0;
    if (ui::input_enabled() && CheckCollisionPointRec(GetMousePosition(), area)) s.scroll -= GetMouseWheelMove() * 50;
    s.scroll = std::clamp(s.scroll, 0.f, std::max(0.f, content - area.height + 30));
    ui::clip_begin(int(area.x), int(area.y), int(area.width), int(area.height));
    float x = area.x + 24, w = area.width - 48, y = area.y + 18 - s.scroll, y0 = y;
    for (size_t i = 0; i < n; ++i) y += draw_placement_question(s, i, x, y, w);
    ui::clip_end();
    content = y - y0;

    // Comandi: CORREGGI, poi CONCLUDI, poi il risultato
    float by = H - 92;
    if (!s.checked) {
        if (btn({40, by, 300, 60}, "CORREGGI", true, col::purple, 22)) check_placement(s);
        if (btn({W - 260, by, 220, 60}, "LASCIA STARE", true, col::panel_hi, 18)) go(Screen::WorldDetail);
        return;
    }
    fold_all_button({W - 260, by, 220, 60}); // le soluzioni: tutte aperte o tutte chiuse
    int pending = int(std::count(s.marks.begin(), s.marks.end(), -1));
    int right = int(std::count(s.marks.begin(), s.marks.end(), 1));
    double pct = double(right) / double(n);
    if (!s.done) {
        std::string info = pending ? std::to_string(pending) + " domande aperte da valutare"
                                   : std::to_string(right) + " su " + std::to_string(n) + " (" + std::to_string(int(std::lround(pct * 100))) + "%)";
        ui::text(info, 360, by + 18, 20, pending ? col::orange : col::text, true);
        if (btn({40, by, 300, 60}, "CONCLUDI", pending == 0, col::green, 22) || (pending == 0 && enter_pressed())) conclude_placement(s, now, right, pct, el);
        return;
    }
    ui::text(s.result, 360, by + 18, 19, pct >= kEvalPass ? col::green : col::orange, true);
    if (btn({40, by, 300, 60}, "TORNA AL WORLD", true, col::panel_hi, 20) || enter_pressed()) go(Screen::WorldDetail);
}

} // namespace sapp
