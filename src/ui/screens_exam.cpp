// La sfida al Demiurgo (o all'Enigmista): una simulazione d'esame fuori dalle run. La stanza della prova con il tempo
// che resta, la consegna dell'elaborato (foto o PDF) che Claude corregge con un voto in trentesimi, oppure
// l'autocorrezione da soli; la prova finta (i quesiti del world) quando quella del Demiurgo non è stata evocata.
#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <future>
#include <map>
#include <sstream>

#include "ui/app_state.hpp"

namespace fs = std::filesystem;

namespace sapp {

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

// La prova finta del boss finale (quella del Demiurgo non è ancora stata evocata): i testi degli esercizi come su un
// compito, senza tasti per rispondere; per la correzione, sotto ogni domanda la soluzione
float draw_fake_exam(float x, float y, float w, bool with_solutions) {
    const Room& room = app->game.run.room;
    float y0 = y;
    for (size_t i = 0; i < room.exercises.size(); ++i) {
        int pts = i < room.points.size() ? room.points[i] : 0;
        ui::text("Esercizio " + std::to_string(i + 1) + (pts ? "  (" + std::to_string(pts) + " punti)" : ""), x, y, 22, col::gold, true);
        y += 34;
        const Exercise* e = app->world.exercise(room.exercises[i]);
        if (!e) continue;
        ui::text("da: " + exercise_source(*e), x, y - 6, 14, col::dim);
        y += 20;
        if (e->intro >= 0) y += ui::sheet(exercise_block(*e, e->intro, false), x, y, w, 19, ui::Sheet::Question) + 12;
        for (size_t k = 0; k < e->parts.size(); ++k) {
            const ExercisePart& p = e->parts[k];
            std::string letter = e->parts.size() > 1 ? std::string(1, char('a' + k)) : "";
            y += ui::sheet(exercise_block(*e, p.q, false), x, y, w, 19, ui::Sheet::Question, letter) + 12;
            if (!with_solutions) continue;
            ui::SolutionOriginal orig = solution_original(*e, k);
            y += ui::solution_sheet(exercise_block(*e, p.s, true), x + 24, y, w - 24, 17, "SOLUZIONE", p.vf ? int(p.answer) : -1, &orig) + 14;
        }
        y += 22;
    }
    return y - y0;
}

// Le pagine intere delle fonti avrebbero dentro anche altri esercizi: a chi corregge vanno solo i quesiti usati. Le macro
// degli appunti che l'app capisce da sé qui si definiscono, così pdflatex compila la prova finta
void write_exam_tex(const std::string& dir) {
    const Room& room = app->game.run.room;
    std::string prova = "\\section*{Prova}\n", sol = "\\section*{Soluzioni}\n";
    for (size_t i = 0; i < room.exercises.size(); ++i) {
        int pts = i < room.points.size() ? room.points[i] : 0;
        std::string head = "\n\\subsection*{Esercizio " + std::to_string(i + 1) + (pts ? " (" + std::to_string(pts) + " punti)" : "") + "}\n";
        prova += head;
        sol += head;
        const Exercise* e = app->world.exercise(room.exercises[i]);
        if (!e) continue;
        if (e->intro >= 0) {
            std::string intro = exercise_block(*e, e->intro, false) + "\n\n";
            prova += intro, sol += intro;
        }
        for (size_t k = 0; k < e->parts.size(); ++k) {
            const ExercisePart& p = e->parts[k];
            std::string letter = e->parts.size() > 1 ? "(" + std::string(1, char('a' + k)) + ") " : "";
            std::string q = exercise_block(*e, p.q, false);
            prova += letter + q + "\n\n";
            ui::SolutionOriginal orig = solution_original(*e, k);
            std::string s = orig.original && !orig.original->empty() ? *orig.original : exercise_block(*e, p.s, true);
            sol += letter + q + "\n\n\\textbf{Soluzione.} " + s + "\n\n";
        }
    }
    const std::string pre =
        "\\documentclass[11pt]{article}\n\\usepackage[utf8]{inputenc}\n\\usepackage[T1]{fontenc}\n"
        "\\usepackage{amsmath,amssymb,amsthm}\n\\usepackage[margin=2.2cm]{geometry}\n\\usepackage{enumitem}\n"
        "\\providecommand{\\R}{\\mathbb{R}}\\providecommand{\\N}{\\mathbb{N}}\\providecommand{\\Z}{\\mathbb{Z}}\n"
        "\\providecommand{\\Q}{\\mathbb{Q}}\\providecommand{\\C}{\\mathbb{C}}\n"
        "\\providecommand{\\norm}[1]{\\left\\|#1\\right\\|}\\providecommand{\\abs}[1]{\\left|#1\\right|}\n"
        "\\providecommand{\\vv}[1]{\\boldsymbol{#1}}\\providecommand{\\bm}[1]{\\boldsymbol{#1}}\n"
        "\\providecommand{\\rot}{\\operatorname{rot}}\\providecommand{\\diver}{\\operatorname{div}}\n"
        "\\providecommand{\\errata}[1]{}\\providecommand{\\sentencebreak}{\\par}\n"
        "\\setlength{\\parindent}{0pt}\\setlength{\\parskip}{4pt}\n\\begin{document}\n";
    std::error_code ec;
    fs::create_directories(dir, ec);
    std::ofstream((fs::path(dir) / "prova_finta.tex").string(), std::ios::binary) << pre << prova << "\n\\end{document}\n";
    std::ofstream((fs::path(dir) / "soluzioni_finte.tex").string(), std::ios::binary) << pre << sol << "\n\\end{document}\n";
}

// Il corpo di un documento LaTeX della prova (prova.tex o soluzioni.tex), per disegnarlo nell'app: ciò che sta tra
// \begin{document} e \end{document}, con i titoli degli esercizi in grassetto su un paragrafo loro
static std::string exam_tex_body(const std::string& path) {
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

// La prova (o le soluzioni) nell'app: quella del Demiurgo dal suo LaTeX, su un foglio; quella finta (i quesiti del
// world) con i testi e le soluzioni degli esercizi
static void draw_exam_app_view(Rectangle area, bool solutions) {
    int which = solutions ? 1 : 0;
    static float scroll[2] = {0, 0}, content[2] = {0, 0};
    const Run& r = app->game.run;
    ui::panel(area, Color{30, 23, 25, 255});
    if (ui::input_enabled() && CheckCollisionPointRec(GetMousePosition(), area)) scroll[which] -= GetMouseWheelMove() * 50;
    scroll[which] = std::clamp(scroll[which], 0.f, std::max(0.f, content[which] - area.height + 40));
    ui::clip_begin(int(area.x), int(area.y + 2), int(area.width), int(area.height - 4));
    float x = area.x + 22, y = area.y + 18 - scroll[which], w = area.width - 58;
    if (!r.final_dir.empty()) {
        std::string tex = exam_tex_body((fs::path(r.final_dir) / (solutions ? "soluzioni.tex" : "prova.tex")).string());
        content[which] = ui::sheet(tex, x, y, w, 18, solutions ? ui::Sheet::Solution : ui::Sheet::Question) + 36;
    } else {
        content[which] = draw_fake_exam(x, y, w, solutions) + 36;
    }
    ui::clip_end();
    ui::scrollbar({area.x + area.width - 11, area.y + 8, 6, area.height - 16}, scroll[which], content[which], area.height - 40);
}

// Il tasto APP | PDF sopra la prova del Demiurgo (anche quella finta, compilata con i soli quesiti usati); vale per
// la prova e per le soluzioni. Ritorna se usare il PDF
static bool exam_view_switch(float x, float y) {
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
    else draw_exam_app_view(area, false);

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
        const Exercise* e = app->world.exercise(room.exercises[i]);
        std::string label = e ? "Esercizio " + std::to_string(i + 1) : room.exercises[i];
        int pts = i < room.points.size() ? room.points[i] : 0;
        ui::text(label, x, y, 17, col::text);
        if (pts) ui::text_right(std::to_string(pts) + " punti", x + w, y, 17, col::dim);
        y += 26;
    }
    y += 12;
    bool ok = can_clear(app->game, now);
    std::string label = ok ? "CONSEGNA ORA" : "CONSEGNA (tra " + ui::fmt_left(kMinRoomSeconds - el) + ")";
    if (btn({x, y, w, 64}, label, ok, col::green, 22)) submit_exercise_room(now);
    y += 78;
    draw_secondary_actions(now, y, true, x, w);
}

// Il voto arrivato da Claude: le formule in chiaro nei commenti, la scheda si apre sulla correzione
static void poll_grade_job() {
    if (!app->grade_job.valid() || app->grade_job.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    app->grade = app->grade_job.get();
    for (auto& e : app->grade->exercises)
        if (e.contains("comment") && e["comment"].is_string()) e["comment"] = ui::plain_math(e["comment"].get<std::string>());
    app->grade->feedback = ui::plain_math(app->grade->feedback);
    app->exam_view = app->grade->ok ? ExamView::Correction : ExamView::Exam;
    PlaySound(app->grade->ok ? app->snd.fanfare : app->snd.click);
}

static std::string grader_name() { return app->game.run.final_enigmista ? "L'Enigmista" : "Il Demiurgo"; }

// Manda l'elaborato a Claude con la prova e le soluzioni (per la prova finta il LaTeX dei soli quesiti usati, leggibile
// anche senza PDF), le etichette e i punti dei quesiti
static void start_grading() {
    const Run& r = app->game.run;
    const Room& room = r.room;
    std::vector<std::string> labels;
    for (const auto& id : room.exercises) {
        const Exercise* e = app->world.exercise(id);
        labels.push_back(e && !e->label.empty() ? e->label : id);
    }
    app->grade.reset();
    std::string prova = app->ex_pdf, sol = app->sol_pdf;
    if (r.final_dir.empty()) {
        fs::path dir = fs::path(app->world.dir) / "boss" / "prova_finta";
        prova = (dir / "prova_finta.tex").string(), sol = (dir / "soluzioni_finte.tex").string();
    }
    app->grade_job = std::async(std::launch::async,
                                [root = app->root, world = app->world.dir, settings = app->settings, quick = r.final_enigmista, prova, sol,
                                 labels, points = room.points, files = app->exam_files] {
                                    return ai::grade_exam(root, world, settings, quick, prova, sol, labels, points, files);
                                });
    save_all();
}

// Il voto è arrivato: si accetta (i premi, la fine della sfida) o si ricarica l'elaborato. Ritorna true se la sfida è finita
static bool draw_grade_verdict(const ai::GradeResult& g, float x, float y, float w, double now) {
    const Run& r = app->game.run;
    bool passed = g.grade >= r.final_target;
    Color c = passed ? col::green : col::red;
    ui::text(ui::fmt_num(g.grade, g.grade == std::floor(g.grade) ? 0 : 1) + "/30", x, y, 64, c, true);
    ui::text(passed ? "promosso" : "serviva " + std::to_string(r.final_target), x + 200, y + 30, 20, c, true);
    y += 84;
    ui::text_wrapped(passed ? "Score doppio, 5 token e il megatoken" : "Restano i minuti di studio: niente token", x, y, w, 17,
                     passed ? col::green : col::orange, 2);
    y += 46;
    if (btn({x, y, w, 60}, "ACCETTA IL VOTO", true, col::green, 22) || enter_pressed()) {
        std::vector<bool> ok;
        for (const auto& ex : g.exercises) ok.push_back(ex.value("points", 0.0) >= ex.value("max", 1.0) - 1e-9);
        record_room_history(now, ok,
                            {{"grade", g.grade},
                             {"target", r.final_target},
                             {"graded_by", r.final_enigmista ? "enigmista" : "demiurgo"},
                             {"feedback", g.feedback},
                             {"comments", g.exercises}});
        std::vector<Event> events;
        app->last_clear = submit_final_grade(app->game, now, g.grade, &events);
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
        return true;
    }
    y += 70;
    if (btn({x, y, w, 40}, "RICARICA L'ELABORATO", true, col::panel_hi, 16)) app->grade.reset(), app->exam_view = ExamView::Exam;
    return false;
}

// La consegna: i file dell'elaborato (dalla finestra di sistema o trascinati), CONSEGNA, o l'autocorrezione da soli
static void draw_delivery(float x, float y, float w, double now) {
    float H = float(GetScreenHeight());
    std::string who = grader_name();
    bool grading = app->grade_job.valid();
    ui::text("Consegna l'elaborato", x, y, 28, col::purple, true);
    y += 40;
    y += ui::text_wrapped("Fotografa o scansiona i fogli e caricali (foto o PDF, anche trascinandoli qui). " + who +
                              " corregge e ti dà un voto da 0 a 30: promosso, score doppio, 5 token e il megatoken.",
                          x, y, w, 15, col::dim, 5) +
         12;
    bool picking = app->exam_picker.valid();
    if (btn({x, y, w, 44}, picking ? "SCEGLI NELLA FINESTRA..." : "AGGIUNGI FOTO O PDF", !picking && !grading, col::blue, 17))
        app->exam_picker = open_picker(false, true, &app->exam_picker_cancel);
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
        return;
    }
    bool claude = !app->claude_version.empty();
    if (btn({x, y, w, 60}, "CONSEGNA", claude && !app->exam_files.empty(), col::purple, 22)) start_grading();
    y += 70;
    if (app->grade && !app->grade->ok) y += ui::text_wrapped("Errore: " + app->grade->error, x, y, w, 15, col::red, 3) + 8;
    if (!claude) ui::text_wrapped("Claude Code non è installato: puoi correggerti da solo.", x, y, w, 15, col::orange, 2), y += 40;
    if (btn({x, y, w, 36}, "CORREGGO DA SOLO", true, col::panel_hi, 15)) app->self_grade = true;
}

// Il resoconto di chi ha corretto: per ogni quesito i punti e il commento, poi il giudizio. Scorre con la rotella
static void draw_grade_report(Rectangle body, const ai::GradeResult& g) {
    ui::panel(body);
    static float scroll = 0, content = 0;
    if (ui::input_enabled() && CheckCollisionPointRec(GetMousePosition(), body)) scroll -= GetMouseWheelMove() * 40;
    if (ui::key_down()) scroll += 40;
    if (ui::key_up()) scroll -= 40;
    scroll = std::clamp(scroll, 0.f, std::max(0.f, content - body.height + 30));
    float yy = body.y + 18 - scroll, bx = body.x + 22, bw = body.width - 44, y0 = yy;
    ui::clip_begin(int(body.x), int(body.y), int(body.width), int(body.height));
    for (const auto& ex : g.exercises) {
        double pts = ex.value("points", 0.0), mx = ex.value("max", 0.0);
        Color c = pts >= mx - 1e-9 ? col::green : pts <= 0 ? col::red : col::orange;
        ui::text(ex.value("label", std::string("Esercizio")), bx, yy, 20, col::text, true);
        ui::text_right(ui::fmt_num(pts, pts == std::floor(pts) ? 0 : 1) + " / " + ui::fmt_num(mx, 0), bx + bw, yy, 20, c, true);
        yy += 28;
        yy += ui::text_wrapped(ex.value("comment", std::string()), bx, yy, bw, 16, col::dim) + 14;
    }
    yy += 6;
    ui::text(grader_name(), bx, yy, 18, col::purple, true);
    yy += 26;
    yy += ui::text_wrapped(g.feedback, bx, yy, bw, 17, col::text);
    ui::clip_end();
    content = yy - y0;
}

// A destra della consegna: la correzione (quando c'è il voto), la prova o le soluzioni, con le linguette sopra
static void draw_exam_tabs(Rectangle area, bool graded) {
    const char* tabs[] = {"CORREZIONE", "PROVA", "SOLUZIONI"};
    for (int i = 0; i < 3; ++i) {
        bool enabled = ExamView(i) != ExamView::Correction || graded;
        if (btn({area.x + float(i) * 150, area.y, 140, 36}, tabs[i], enabled, app->exam_view == ExamView(i) ? col::purple : col::panel_hi, 15)) {
            app->exam_view = ExamView(i);
            app->room_view.path.clear();
        }
    }
    if (!graded && app->exam_view == ExamView::Correction) app->exam_view = ExamView::Exam;
    Rectangle body{area.x, area.y + 46, area.width, area.height - 46};
    if (app->exam_view == ExamView::Correction) {
        draw_grade_report(body, *app->grade);
    } else if (exam_view_switch(area.x + area.width - 186, area.y + 1)) {
        const std::string& pdf = app->exam_view == ExamView::Solutions ? app->sol_pdf : app->ex_pdf;
        draw_exercise_view(body, pdf, composed_of(pdf));
    } else { // nell'app: solo la prova usata (la prova finta non ha un PDF suo)
        draw_exam_app_view(body, app->exam_view == ExamView::Solutions);
    }
}

// Boss finale: si consegna l'elaborato e il Demiurgo (o l'Enigmista) lo corregge con un voto in trentesimi
void draw_final_correction(double now) {
    const Room& room = app->game.run.room;
    prepare_exercise_pdfs();
    poll_grade_job();
    if (IsFileDropped()) { // l'elaborato trascinato sulla finestra
        FilePathList dropped = LoadDroppedFiles();
        for (unsigned i = 0; i < dropped.count; ++i) app->exam_files.push_back(dropped.paths[i]);
        UnloadDroppedFiles(dropped);
    }
    float W = float(GetScreenWidth()), H = float(GetScreenHeight());
    float sw = 360, x = 24, top = 116, w = sw - 24;
    float ct = draw_room_banner(sw + 16, W - sw - 32, "CONSEGNA");

    double el = room.clock.elapsed(now);
    ui::text("Tempo della prova: " + ui::fmt_time(el) + " / " + ui::fmt_time(room.hidden_seconds), x, top + 4, 16,
             el > room.hidden_seconds ? col::orange : col::dim);
    if (app->grade && app->grade->ok) {
        if (draw_grade_verdict(*app->grade, x, top + 30, w, now)) return;
    } else {
        draw_delivery(x, top + 30, w, now);
    }
    draw_exam_tabs({sw + 16, ct, W - sw - 32, H - ct - 16}, app->grade && app->grade->ok);
}

} // namespace sapp
