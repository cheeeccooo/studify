// Stanze di esercizi trascritti: le domande si fanno dentro l'app. Vero/falso con i loro tasti, risposte
// aperte scritte; alla conferma i vero/falso si correggono da soli e le aperte si autocorreggono sulla soluzione.
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>

#include "ai/forge.hpp"
#include "ui/app_state.hpp"
#include "ui/math.hpp"


namespace sapp {

void draw_secondary_actions(double now, float y, bool allow_megatoken, float x, float w);
void clear_current_room(double now);

namespace {


const Exercise* find_ex(const std::string& id) {
    for (const auto& e : app->world.exercises)
        if (e.id == id) return &e;
    return nullptr;
}

// I blocchi di un esercizio: i suoi (lotti AGGIUNTI) o quelli delle trascrizioni del world
std::string items_tex(const Exercise& e) { return app->world.resolve(e.items_tex.empty() ? app->world.items_tex : e.items_tex); }
std::string solutions_tex(const Exercise& e) {
    return app->world.resolve(e.solutions_tex.empty() ? app->world.solutions_tex : e.solutions_tex);
}

// I blocchi LaTeX delle trascrizioni (uno per parte): si disegnano con le formule dell'app. Si rileggono quando il
// file cambia (world ricostruito).
const std::vector<std::string>& tex_blocks(const std::string& file) {
    struct Cached {
        std::filesystem::file_time_type mtime;
        std::vector<std::string> blocks;
    };
    static std::map<std::string, Cached> cache;
    std::filesystem::path tex = file;
    std::error_code ec;
    auto mtime = std::filesystem::last_write_time(tex, ec);
    Cached& c = cache[tex.string()];
    if (ec) {
        c.blocks.clear();
        return c.blocks;
    }
    if (c.mtime == mtime && !c.blocks.empty()) return c.blocks;
    c.mtime = mtime;
    c.blocks.clear();
    std::ifstream in(tex);
    std::string s((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const std::string open = "\\begin{blk}", close = "\\end{blk}";
    for (size_t a = s.find(open); a != std::string::npos; a = s.find(open, a)) {
        size_t b = s.find(close, a);
        if (b == std::string::npos) break;
        c.blocks.push_back(s.substr(a + open.size(), b - a - open.size()));
        a = b + close.size();
    }
    return c.blocks;
}

// Da dove viene un esercizio: il titolo del file nella libreria ("Analisi vettoriale - Scheda 3"), o il nome del file.
// Il numero nell'etichetta ("Esercizio 15") è quello del file, non la posizione nella stanza.
std::string source_title(const Exercise& e) {
    for (const auto& l : app->world.library)
        if (l.path == e.source) return library_label(l);
    if (e.generated) return std::string(app->world.quick ? "Scritto dall'Enigmista" : "Scritto dal Demiurgo");
    return std::filesystem::path(e.source).stem().string();
}

// Una domanda o una soluzione, dal suo blocco LaTeX
std::string block(const std::string& file, int i) {
    const auto& blocks = tex_blocks(file);
    if (i >= 0 && i < int(blocks.size())) return ui::plain_math(blocks[size_t(i)]);
    return "\\emph{Trascrizione mancante: apri il PDF originale dalla libreria.}";
}

// Le risposte della stanza in corso (si azzerano a ogni stanza nuova)
QuizState& quiz() {
    Run& r = app->game.run;
    std::string key = room_key(r);
    QuizState& q = app->quiz;
    if (q.key != key) {
        if (!q.key.empty()) app->theory_topic.clear(); // stanza nuova: la teoria aperta accanto si chiude
        q = QuizState{};
        q.key = key;
        for (const auto& id : r.room.exercises)
            if (const Exercise* e = find_ex(id)) {
                q.vf[id].assign(e->parts.size(), -1);
                q.open[id].resize(e->parts.size());
                q.self[id].assign(e->parts.size(), -1);
                q.know[id].assign(e->parts.size(), -1);
                q.note_on[id].assign(e->parts.size(), 0);
            }
        // Stessa stanza di prima della chiusura: risposte, appunti e autocorrezione tornano com'erano
        const auto& saved = app->room_ui;
        if (saved.value("key", std::string()) == key && saved.contains("quiz")) {
            const auto& sq = saved["quiz"];
            q.current = std::clamp(sq.value("current", 0), 0, std::max(0, int(r.room.exercises.size()) - 1));
            for (auto& [id, v] : q.vf) {
                auto got = sq["vf"].value(id, std::vector<int>{});
                if (got.size() == v.size()) v = got;
            }
            for (auto& [id, v] : q.self) {
                auto got = sq["self"].value(id, std::vector<int>{});
                if (got.size() == v.size()) v = got;
            }
            for (auto& [id, v] : q.know) {
                auto got = sq.value("know", nlohmann::json::object()).value(id, std::vector<int>{});
                if (got.size() == v.size()) v = got;
            }
            for (auto& [id, fields] : q.open) {
                auto got = sq["open"].value(id, std::vector<std::string>{});
                if (got.size() == fields.size())
                    for (size_t i = 0; i < fields.size(); ++i) {
                        fields[i].text = got[i];
                        q.note_on[id][i] = !got[i].empty();
                    }
            }
        }
    }
    return q;
}

// Stato di un esercizio: quante parti hanno una risposta
int answered(QuizState& q, const Exercise& e) {
    int n = 0;
    for (size_t i = 0; i < e.parts.size(); ++i)
        n += e.parts[i].vf ? q.vf[e.id].size() > i && q.vf[e.id][i] >= 0
                           : (q.know[e.id].size() > i && q.know[e.id][i] >= 0) || (q.open[e.id].size() > i && !q.open[e.id][i].text.empty());
    return n;
}

// Giusto o sbagliato di una parte dopo la conferma (-1: aperta non ancora valutata)
// Una parte: giusta (1), sbagliata (0) o da autocorreggere (-1). Vero/falso senza risposta e aperte con "non la so" o
// senza risposta sono sbagliate, e non si cambiano: si autocorreggono solo le aperte a cui si è detto "la so"
int part_result(QuizState& q, const Exercise& e, size_t i) {
    // La sfida al Demiurgo si svolge su carta: ogni parte si corregge da sé (GIUSTA / HO SBAGLIATO), quelle non segnate
    // giuste contano come sbagliate
    if (app->game.run.final_boss) return q.self[e.id][i] == 1 ? 1 : 0;
    if (e.parts[i].vf) return q.vf[e.id][i] == (e.parts[i].answer ? 1 : 0) ? 1 : 0;
    if (q.know[e.id][i] != 1) return 0;
    return q.self[e.id][i];
}

int exercise_result(QuizState& q, const Exercise& e) {
    bool all = true;
    for (size_t i = 0; i < e.parts.size(); ++i) {
        int r = part_result(q, e, i);
        if (r < 0) return -1;
        all = all && r == 1;
    }
    return all ? 1 : 0;
}

// Colonna con l'elenco degli esercizi: clic per mostrarne uno
float draw_list(QuizState& q, float x, float y, float w, float max_h, bool correction) {
    Run& r = app->game.run;
    float row = 58, total = row * float(r.room.exercises.size());
    // Al più max_h (ma almeno una riga): il resto si scorre con la rotella, e l'esercizio aperto resta in vista
    float h = std::min(std::max(max_h, row), total);
    Rectangle area{x, y, w, h};
    bool over = ui::input_enabled() && CheckCollisionPointRec(GetMousePosition(), area);
    if (over) q.list_scroll -= GetMouseWheelMove() * row;
    if (q.current != q.list_follow) {
        q.list_follow = q.current;
        float cy = row * float(q.current);
        if (cy < q.list_scroll) q.list_scroll = cy;
        if (cy + row > q.list_scroll + h) q.list_scroll = cy + row - h;
    }
    q.list_scroll = std::clamp(q.list_scroll, 0.f, std::max(0.f, total - h));
    ui::clip_begin(int(x), int(y), int(w), int(h));
    for (size_t i = 0; i < r.room.exercises.size(); ++i) {
        float ry = y + float(i) * row - q.list_scroll;
        if (ry + row < y || ry > y + h) continue;
        const Exercise* e = find_ex(r.room.exercises[i]);
        if (!e) continue;
        Rectangle rr{x, ry, w, row - 6};
        bool sel = int(i) == q.current;
        bool hover = over && CheckCollisionPointRec(GetMousePosition(), rr);
        DrawRectangleRounded(rr, 0.2f, 6, sel ? col::panel_hi : hover ? Fade(col::panel_hi, 0.6f) : col::panel);
        if (sel) DrawRectangleRounded({rr.x, rr.y, 4, rr.height}, 1, 4, col::gold);
        ui::clip_begin(int(x + 12), int(std::max(ry, y)), int(w - 60), int(std::min(row, y + h - std::max(ry, y))));
        std::string label = std::to_string(i + 1) + ". " + (e->label.empty() ? "Esercizio" : e->label);
        ui::text(label, x + 14, ry + 7, 17, col::text, sel);
        ui::text(source_title(*e), x + 14, ry + 29, 13, col::dim);
        ui::clip_end();
        // A destra: risposte date, o l'esito dopo la correzione (spunta o croce)
        if (correction) {
            int res = exercise_result(q, *e);
            if (res < 0) ui::text_right("?", x + w - 14, ry + 15, 18, col::orange, true);
            else if (res) ui::draw_check(x + w - 22, ry + (row - 6) / 2, 18, col::green);
            else ui::draw_cross(x + w - 22, ry + (row - 6) / 2, 18, col::red);
        } else {
            std::string badge = std::to_string(answered(q, *e)) + "/" + std::to_string(e->parts.size());
            Color bc = answered(q, *e) == int(e->parts.size()) ? col::green : col::dim;
            ui::text_right(badge, x + w - 12, ry + 15, 17, bc, true);
        }
        if (hover) {
            ui::set_cursor(MOUSE_CURSOR_POINTING_HAND);
            if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) q.current = int(i), q.scroll = 0;
        }
    }
    ui::clip_end();
    // Barra di scorrimento, nello spazio tra la colonna e il pannello
    ui::scrollbar({x + w + 4, y, 5, h}, q.list_scroll, total, h);
    return h;
}

void start_figure(const Exercise& e) {
    app->figure_ex = e.id;
    if (app->figures.count(e.id) || (app->figure_job.valid() && app->figure_job_ex == e.id)) return;
    if (app->figure_job.valid()) return; // un disegno alla volta
    std::string source = app->world.resolve(e.source);
    std::string root = app->root, dir = app->world.dir, id = e.id, desc = e.figure_desc;
    Settings settings = app->settings;
    bool quick = app->world.quick;
    int page = e.figure_page;
    float bbox[4] = {e.figure_bbox[0], e.figure_bbox[1], e.figure_bbox[2], e.figure_bbox[3]};
    app->figure_job_ex = id;
    app->figure_job = std::async(std::launch::async, [=] {
        return ai::generate_figure(root, dir, settings, quick, id, source, page, bbox, desc);
    });
}

// Il pannello di un esercizio: testo comune, poi le parti con risposta (o con la correzione)
void draw_exercise(QuizState& q, const Exercise& e, Rectangle area, bool correction) {
    ui::panel(area, Color{30, 23, 25, 255});
    std::string qtex = items_tex(e), stex = solutions_tex(e);
    float pad = 22, x = area.x + pad, w = area.width - 2 * pad - 14;
    float hover_scroll = ui::input_enabled() && CheckCollisionPointRec(GetMousePosition(), area) ? GetMouseWheelMove() : 0;
    if (static bool once = false; !once && q.content_h > 0 && std::getenv("STUDIFY_QSCROLL")) // per le prove
        once = true, q.scroll = float(std::atof(std::getenv("STUDIFY_QSCROLL")));
    q.scroll = std::clamp(q.scroll - hover_scroll * 50, 0.f, std::max(0.f, q.content_h - area.height + 40));

    ui::clip_begin(int(area.x), int(area.y + 2), int(area.width), int(area.height - 4));
    float y0 = area.y + 18 - q.scroll, y = y0;
    std::string title = e.label.empty() ? "Esercizio" : e.label;
    ui::text(title, x, y, 24, col::gold, true);
    float tx = x + ui::measure(title, 24, true).x + 14;
    auto tag = [&](const std::string& t, Color c) {
        float tw = ui::measure(t, 14, true).x + 16;
        DrawRectangleRounded({tx, y + 5, tw, 22}, 0.5f, 6, Fade(c, 0.25f));
        ui::text(t, tx + 8, y + 9, 14, c, true);
        tx += tw + 8;
    };
    if (e.kind == "quesito_esame") tag("ESAME", col::purple);
    if (e.core) tag("ESSENZIALE", col::gold);
    if (e.generated) tag("AGGIUNTO", col::orange);
    if (e.crafted) tag("ENIGMISTA", col::blue);
    float rb = area.x + area.width - pad;
    if (e.figure_page > 0) {
        if (btn({rb - 200, y, 200, 34}, "GENERA GRAFICO", true, col::blue, 16)) start_figure(e);
        rb -= 210;
    }
    // Il capitolo di teoria dell'esercizio, accanto (o chiuso, se è già quello aperto)
    std::vector<std::string> topics;
    for (const auto& t : exercise_topics(app->world, e))
        for (const auto& p : app->world.pages)
            if (p.topic == t) {
                topics.push_back(t);
                break;
            }
    float ty = y + 36; // sulla riga della fonte, a destra
    if (!topics.empty()) {
        bool open = !app->theory_topic.empty();
        if (btn({area.x + area.width - pad - 14 - 200, ty - 4, 200, 30}, open ? "CHIUDI LA TEORIA" : "VAI AL CAPITOLO", true,
                open ? col::panel_hi : col::purple, 15)) {
            if (open) {
                app->theory_topic.clear();
            } else {
                app->theory_topics = topics;
                app->theory_topic = topics[0];
                app->theory_full = false;
            }
        }
    }
    y += 36;
    ui::text(ui::ellipsize("da: " + source_title(e), w - (topics.empty() ? 0 : 220), 15), x, y, 15, col::dim);
    y += 34;
    // Testo comune e domande su fogli color carta; risposte e appunti sotto, nello stile dell'app
    if (e.intro >= 0) y += ui::sheet(block(qtex, e.intro), x, y, w, 19, ui::Sheet::Question) + 16;
    for (size_t i = 0; i < e.parts.size(); ++i) {
        const ExercisePart& p = e.parts[i];
        std::string letter = e.parts.size() > 1 ? std::string(1, char('a' + i)) : "";
        y += ui::sheet(block(qtex, p.q), x, y, w, 19, ui::Sheet::Question, letter) + 12;
        if (p.vf) {
            int& v = q.vf[e.id][i];
            if (correction) { // al posto dei tasti: la risposta data, e l'esito (non nella sfida al Demiurgo, su carta)
                bool right = part_result(q, e, i) == 1;
                if (!app->game.run.final_boss) y += ui::answer_row(v < 0 ? "" : v ? "Vero" : "Falso", x, y, v < 0 ? -1 : int(right)) + 14;
            } else {
                if (btn({x, y, 130, 40}, "VERO", true, v == 1 ? col::gold : col::panel_hi, 18)) v = 1;
                if (btn({x + 140, y, 130, 40}, "FALSO", true, v == 0 ? col::gold : col::panel_hi, 18)) v = 0;
                y += 54;
            }
        } else {
            ui::TextField& f = q.open[e.id][i];
            int& k = q.know[e.id][i];
            int& note = q.note_on[e.id][i];
            if (!correction) {
                // Svolta sul quaderno: qui si dice se la si sa, e volendo si lascia un appunto
                // Larghi 150/170/200, o in proporzione se il pannello è stretto (teoria aperta accanto)
                float k1 = std::min(150.f, w * 0.27f), k2 = std::min(170.f, w * 0.31f), k3 = std::min(200.f, w * 0.36f);
                float fs = k3 < 180 ? 14.f : 16.f;
                if (btn({x, y, k1, 40}, "LA SO", true, k == 1 ? col::ok : col::panel_hi, fs + 1)) k = k == 1 ? -1 : 1;
                if (btn({x + k1 + 10, y, k2, 40}, "NON LA SO", true, k == 0 ? col::bad : col::panel_hi, fs + 1)) k = k == 0 ? -1 : 0;
                if (btn({x + k1 + k2 + 20, y, k3, 40}, note ? "TOGLI NOTA" : "AGGIUNGI NOTA", true, note ? col::blue : col::panel_hi, fs)) {
                    note = !note;
                    if (!note) f.text.clear();
                }
                y += 50;
                if (note) y += ui::text_area({x, y, w, 54}, f, "Nota: risultato, idea, dubbio...", 16) + 12;
            } else if (!app->game.run.final_boss) { // al posto dei tasti: la risposta data, e sotto la nota se c'è
                y += ui::answer_row(k == 1 ? "La so" : k == 0 ? "Non la so" : "", x, y) + 10;
                if (!f.text.empty()) y += ui::note_box(f.text, x, y, w) + 14;
                else y += 4;
            }
        }
        if (correction) {
            // La soluzione, su un foglio suo, un po' rientrato sotto la domanda
            float sx = x + 24;
            ui::SolutionOriginal orig = solution_original(e, i);
            y += ui::solution_sheet(block(stex, p.s), sx, y, w - 24, 18,
                                    "SOLUZIONE" + std::string(p.generated ? "  ·  scritta dall'AI" : ""), p.vf ? int(p.answer) : -1,
                                    &orig) + 12;
            bool final = app->game.run.final_boss;
            if (final || (!p.vf && q.know[e.id][i] == 1)) {
                int& s = q.self[e.id][i];
                // Sotto la soluzione: azzeccata o no (per chi aveva detto "la so"; nella sfida al Demiurgo ogni parte)
                ui::text(final ? "Com'è andata?" : "Azzeccata?", sx, y + 10, 18, col::text, true);
                if (btn({sx + 150, y, 190, 40}, final ? "GIUSTA" : "L'HO AZZECCATA", true, s == 1 ? col::ok : col::panel_hi, 16)) s = 1;
                if (btn({sx + 350, y, 190, 40}, final ? "HO SBAGLIATO" : "NON AZZECCATA", true, s == 0 ? col::bad : col::panel_hi, 16)) s = 0;
                y += 54;
            } else if (!p.vf) { // "non la so" o niente: sbagliata, non c'è niente da autocorreggere
                ui::text(q.know[e.id][i] == 0 ? "Hai detto \"non la so\": conta come sbagliata" : "Nessuna risposta: conta come sbagliata",
                         sx, y + 8, 17, col::orange, true);
                y += 40;
            }
        }
        y += 18;
    }
    // In fondo: frecce per passare al quesito precedente o successivo
    int n = int(app->game.run.room.exercises.size());
    if (n > 1) {
        float bw2 = 220;
        if (btn({x, y, bw2, 48}, "<  precedente", q.current > 0, col::panel_hi, 18)) q.current--, q.scroll = 0;
        if (btn({x + w - bw2, y, bw2, 48}, "successivo  >", q.current < n - 1, col::blue, 18)) q.current++, q.scroll = 0;
        ui::text_center(std::to_string(q.current + 1) + " / " + std::to_string(n), x + w / 2, y + 14, 18, col::dim, true);
        y += 64;
    }
    q.content_h = y - y0 + 20;
    ui::clip_end();
    // Barra di scorrimento (lo scroll arriva a content_h - altezza + 40)
    ui::scrollbar({area.x + area.width - 11, area.y + 8, 6, area.height - 16}, q.scroll, q.content_h, area.height - 40);
}

// Autocorrezione a colpo d'occhio: tutti gli esercizi, per ogni parte la risposta data, quella giusta e l'esito, senza
// soluzioni. Un clic su un esercizio lo apre con la sua soluzione
void draw_answers_overview(QuizState& q, Rectangle area) {
    const Room& room = app->game.run.room;
    ui::panel(area, Color{30, 23, 25, 255});
    bool over = ui::input_enabled() && CheckCollisionPointRec(GetMousePosition(), area);
    if (over) q.overview_scroll -= GetMouseWheelMove() * 50;
    q.overview_scroll = std::clamp(q.overview_scroll, 0.f, std::max(0.f, q.overview_h - area.height + 30));
    ui::clip_begin(int(area.x), int(area.y + 2), int(area.width), int(area.height - 4));
    float x = area.x + 22, w = area.width - 58, y = area.y + 16 - q.overview_scroll, y0 = y;
    const Color neutral{214, 208, 200, 255};
    auto pill = [&](const std::string& t, float px, float py, Color fill) { // risposta in una pillola piccola
        if (t.empty()) {
            Rectangle b{px, py, ui::measure("Assente", 14, true).x + 20, 24};
            DrawRectangleRounded(b, 0.5f, 8, Fade(neutral, 0.16f));
            ui::dashed_rounded(b, 12, 4, 3, 1.2f, Fade(neutral, 0.7f));
            ui::text("Assente", b.x + 10, b.y + 4, 14, Fade(neutral, 0.75f), true);
            return b.width;
        }
        return ui::verdict_pill(t, px, py, 14, fill);
    };
    auto mark = [&](int r, float px, float py) { // l'esito: spunta, croce, o da autocorreggere
        if (r < 0) {
            ui::text("da autocorreggere", px, py + 4, 14, col::orange, true);
            return;
        }
        Rectangle b{px, py, 36, 24};
        DrawRectangleRounded(b, 0.5f, 8, r ? col::ok : col::bad);
        if (r) ui::draw_check(b.x + 18, b.y + 12, 14, col::ink);
        else ui::draw_cross(b.x + 18, b.y + 12, 16, col::ink);
    };
    for (size_t i = 0; i < room.exercises.size(); ++i) {
        const Exercise* e = find_ex(room.exercises[i]);
        if (!e) continue;
        Rectangle head{x - 8, y - 4, w + 16, 34};
        bool hover = over && ui::mouse_in_clip() && CheckCollisionPointRec(GetMousePosition(), head);
        if (hover) DrawRectangleRounded(head, 0.3f, 6, Fade(col::panel_hi, 0.7f));
        std::string label = std::to_string(i + 1) + ".  " + (e->label.empty() ? "Esercizio" : e->label);
        ui::text(label, x, y, 19, col::gold, true);
        ui::text(ui::ellipsize(exercise_source(*e), w - ui::measure(label, 19, true).x - 140, 14), x + ui::measure(label, 19, true).x + 14,
                 y + 4, 14, col::dim);
        mark(exercise_result(q, *e), x + w - 36, y);
        if (hover) {
            ui::set_cursor(MOUSE_CURSOR_POINTING_HAND);
            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) q.current = int(i), q.overview = false, q.scroll = 0;
        }
        y += 36;
        for (size_t k = 0; k < e->parts.size(); ++k) {
            const ExercisePart& p = e->parts[k];
            float px = x + 18;
            if (e->parts.size() > 1) ui::text(std::string(1, char('a' + k)) + ")", px, y + 3, 16, col::dim, true);
            px += 34;
            bool paper = app->game.run.final_boss; // la sfida al Demiurgo: le risposte sono sul foglio
            if (!paper) {
                ui::text("La tua:", px, y + 3, 16, col::text);
                px += ui::measure("La tua:", 16).x + 10;
            }
            int r = part_result(q, *e, k);
            if (p.vf) {
                int v = q.vf[e->id][k];
                if (!paper) px += pill(v < 0 ? "" : v ? "Vero" : "Falso", px, y, neutral) + 18;
                ui::text("Giusta:", px, y + 3, 16, col::text);
                px += ui::measure("Giusta:", 16).x + 10;
                px += pill(p.answer ? "Vero" : "Falso", px, y, Color{232, 222, 250, 255}) + 18;
            } else if (!paper) {
                int kn = q.know[e->id][k];
                px += pill(kn < 0 ? "" : kn ? "La so" : "Non la so", px, y, neutral) + 18;
            }
            mark(r, px, y);
            y += 32;
        }
        y += 14;
        DrawLineEx({x, y - 8}, {x + w, y - 8}, 1, col::line);
    }
    q.overview_h = y - y0 + 10;
    ui::clip_end();
    ui::scrollbar({area.x + area.width - 11, area.y + 8, 6, area.height - 16}, q.overview_scroll, q.overview_h, area.height - 30);
}

void draw_nav(QuizState& q, Rectangle area) {
    Run& r = app->game.run;
    int n = int(r.room.exercises.size());
    // Tastiera: su e giù (W/S) scorrono l'esercizio, sinistra e destra (A/D) cambiano esercizio
    if (ui::input_enabled() && !ui::typing()) {
        if (IsKeyDown(KEY_DOWN) || IsKeyDown(KEY_S)) q.scroll = std::min(q.scroll + 14, std::max(0.f, q.content_h - area.height + 40));
        if (IsKeyDown(KEY_UP) || IsKeyDown(KEY_W)) q.scroll = std::max(0.f, q.scroll - 14);
    }
    if (ui::key_prev() && q.current > 0) q.current--, q.scroll = 0;
    if (ui::key_next() && q.current < n - 1) q.current++, q.scroll = 0;
    if (n <= 1) return;
    float y = area.y - 46;
    if (btn({area.x + area.width - 300, y, 140, 38}, "< precedente", q.current > 0, col::panel_hi, 16)) q.current--, q.scroll = 0;
    if (btn({area.x + area.width - 150, y, 140, 38}, "successivo >", q.current < n - 1, col::panel_hi, 16)) q.current++, q.scroll = 0;
}

} // namespace

std::string exercise_source(const Exercise& e) { return source_title(e); }

namespace {
// La fonte della soluzione di un esercizio: il PDF e le pagine (vuoto se non c'è o non è un PDF)
bool solution_source(const Exercise& e, std::string* pdf, int* first, int* last) {
    if (e.solution_source.empty() || e.solution_page <= 0) return false;
    *pdf = app->world.resolve(e.solution_source);
    if (std::filesystem::path(*pdf).extension() != ".pdf") return false;
    *first = e.solution_page;
    *last = e.solution_end_page > 0 ? e.solution_end_page : e.solution_page;
    return true;
}
bool needs_original(const Exercise& e) {
    if (e.faithful || !e.transcribed()) return false;
    std::string pdf;
    int first = 0, last = 0;
    if (!solution_source(e, &pdf, &first, &last)) return false;
    return std::any_of(e.parts.begin(), e.parts.end(), [](const ExercisePart& p) { return !p.generated; });
}
} // namespace

void want_original(const Exercise& e) {
    if (!needs_original(e) || app->originals.count(e.id) || app->original_error.count(e.id) || app->original_job_ex == e.id) return;
    if (auto cached = ai::load_original(app->world.dir, e.id)) {
        app->originals[e.id] = *cached;
        return;
    }
    if (std::find(app->original_queue.begin(), app->original_queue.end(), e.id) == app->original_queue.end())
        app->original_queue.push_back(e.id);
}

void pump_originals() {
    if (app->original_job.valid() && app->original_job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        ai::OriginalResult r = app->original_job.get();
        if (r.error.empty()) app->originals[app->original_job_ex] = r.parts;
        else app->original_error[app->original_job_ex] = r.error;
        app->original_job_ex.clear();
    }
    if (app->original_job.valid() || app->original_queue.empty() || app->claude_version.empty() || app->sandbox) return;
    std::string id = app->original_queue.front();
    app->original_queue.erase(app->original_queue.begin());
    const Exercise* e = nullptr;
    for (const auto& x : app->world.exercises)
        if (x.id == id) e = &x;
    std::string pdf;
    int first = 0, last = 0;
    if (!e || !solution_source(*e, &pdf, &first, &last)) return;
    std::vector<std::string> texts;
    for (const auto& p : e->parts) texts.push_back(exercise_block(*e, p.q, false));
    std::string root = app->root, dir = app->world.dir, label = e->label;
    Settings settings = app->settings;
    bool quick = app->world.quick;
    app->original_job_ex = id;
    app->original_job = std::async(std::launch::async, [=] {
        return ai::transcribe_original(root, dir, settings, quick, id, label, texts, pdf, first, last);
    });
}

ui::SolutionOriginal solution_original(const Exercise& e, size_t part) {
    ui::SolutionOriginal o;
    o.collapsed = sol_fold(e.id + "#" + std::to_string(part)); // la soluzione si chiude con un clic sulla testata
    // Soluzione scritta dall'AI: un esercizio AGGIUNTO o plasmato dall'Enigmista, o una parte senza soluzione nel materiale
    o.generated = e.crafted || e.generated || (part < e.parts.size() && e.parts[part].generated);
    if (o.generated || !solution_source(e, &o.pdf, &o.first, &o.last)) {
        o.pdf.clear();
        return o;
    }
    o.show_source = &app->sol_source[e.id + "#" + std::to_string(part)]; // parte per parte
    if (!needs_original(e)) return o; // il blocco è già la trascrizione 1:1
    // La trascrizione 1:1 (la si chiede da sé, in coda): finché non c'è si legge quella di prima
    want_original(e);
    pump_originals();
    auto it = app->originals.find(e.id);
    if (it != app->originals.end()) {
        if (part < it->second.size()) {
            o.original = &it->second[part].tex;
            o.errata = it->second[part].errata;
            o.brief = &it->second[part].brief;
            if (it->second[part].tex.empty()) o.status = "Nel testo questa parte non ha una soluzione.";
        }
        return o;
    }
    // Finché non c'è, la soluzione si legge dalla fonte (Vedi fonte)
    if (auto err = app->original_error.find(e.id); err != app->original_error.end())
        o.status = "Trascrizione non riuscita (" + err->second + "): la soluzione è nella fonte.";
    else if (app->claude_version.empty())
        o.status = "Serve Claude Code per trascrivere la soluzione: intanto è nella fonte.";
    else
        o.status = app->original_job_ex == e.id ? "Trascrivo la soluzione dal materiale (circa un minuto)..."
                                                 : "Trascrizione della soluzione in coda: intanto è nella fonte.";
    return o;
}

std::string exercise_block(const Exercise& e, int i, bool solution) { return block(solution ? solutions_tex(e) : items_tex(e), i); }

// Il capitolo di teoria accanto all'esercizio: divide l'area (metà ciascuno) e ritorna quella della teoria; a tutto
// schermo prende tutta la finestra sotto la barra in alto. Chiuso: area vuota, l'esercizio resta com'era.
Rectangle theory_split(Rectangle& area) {
    if (app->theory_topic.empty()) {
        app->theory_full = false;
        return {0, 0, 0, 0};
    }
    // Tutto schermo: sotto la barra in alto, sopra i tasti Menu e Abbandona
    if (app->theory_full) return {16, 112, float(GetScreenWidth()) - 32, float(GetScreenHeight()) - 112 - 132};
    float half = std::floor(area.width * 0.5f);
    Rectangle side{area.x + half + 6, area.y - 46, area.width - half - 6, area.height + 46};
    area.width = half - 6;
    return side;
}

// Il PDF dell'argomento con le sue pagine incorniciate e i tasti per andare all'inizio e alla fine, come nelle stanze
// di teoria; sopra, gli argomenti dell'esercizio (se più d'uno), tutto schermo e chiudi.
void draw_theory_side(Rectangle r) {
    if (app->theory_topic.empty() || r.width <= 0) return;
    ui::panel(r, Color{24, 19, 21, 255});
    // Le pagine dell'argomento, nel file che ne ha di più
    std::map<std::string, std::pair<int, int>> span; // file -> pagine fisiche (prima, ultima)
    std::map<std::string, int> count;
    for (const auto& p : app->world.pages)
        if (p.topic == app->theory_topic) {
            auto& s = span.try_emplace(p.source, p.page, p.page).first->second;
            s.first = std::min(s.first, p.page), s.second = std::max(s.second, p.page);
            count[p.source]++;
        }
    std::string source;
    for (const auto& [f, n] : count)
        if (source.empty() || n > count[source]) source = f;
    float x = r.x + 14, y = r.y + 10;
    // Intestazione: argomento (o i tasti per scegliere fra quelli dell'esercizio), tutto schermo, chiudi
    float bx = r.x + r.width - 14;
    if (btn({bx - 110, y, 110, 34}, "CHIUDI", true, col::panel_hi, 15) || IsKeyPressed(KEY_ESCAPE)) {
        app->theory_topic.clear();
        app->theory_full = false;
        return;
    }
    bx -= 120;
    if (btn({bx - 170, y, 170, 34}, app->theory_full ? "RIDUCI" : "TUTTO SCHERMO", true, col::blue, 15)) app->theory_full = !app->theory_full;
    bx -= 180;
    // Seconda riga: inizio e fine dell'argomento (come nelle stanze di teoria), poi gli argomenti dell'esercizio
    Rectangle go_first{r.x + 14, y + 42, 104, 32}, go_last{r.x + 124, y + 42, 100, 32};
    if (const Topic* tp = app->world.topic(app->theory_topic))
        ui::rich_text(tp->title, x, y + 6, bx - x - 10, 17, col::gold, 1);
    y += 42;
    x = r.x + 236;
    bx = r.x + r.width - 14;
    if (app->theory_topics.size() > 1) {
        for (size_t i = 0; i < app->theory_topics.size() && x + 140 < bx; ++i) {
            const std::string& t = app->theory_topics[i];
            const Topic* tp = app->world.topic(t);
            std::string name = "Argomento " + std::to_string(i + 1);
            if (btn({x, y, 130, 32}, name, true, t == app->theory_topic ? col::purple : col::panel_hi, 14)) app->theory_topic = t;
            if (tp && ui::input_enabled() && CheckCollisionPointRec(GetMousePosition(), {x, y, 130, 32}))
                ui::tooltip(tp->title, x, y + 40, col::text, 15);
            x += 138;
        }
    }
    y += 42;
    std::string pdf = source.empty() ? "" : app->world.resolve(source);
    if (pdf.empty() || std::filesystem::path(pdf).extension() != ".pdf") {
        ui::text_wrapped("La teoria di questo argomento è su carta: " + (source.empty() ? std::string("pagine non trovate") : source) + ".",
                         r.x + 14, y + 10, r.width - 28, 17, col::dim, 3);
        return;
    }
    auto [first, last] = span[source];
    std::string key = app->theory_topic + "|" + source;
    if (app->theory_key != key) {
        app->theory_key = key;
        ui::pdf_open(app->theory_view, pdf, first - 1, first - 1, last - 1);
    }
    app->theory_view.hl_from = first - 1;
    app->theory_view.hl_to = last - 1;
    Rectangle view{r.x + 4, y, r.width - 8, r.y + r.height - y - 4};
    ui::clip_begin(int(view.x), int(view.y), int(view.width), int(view.height)); // la barra del PDF non esce dal pannello
    ui::pdf_draw(app->theory_view, view);
    ui::clip_end();
    if (btn(go_first, "< INIZIO", true, col::green, 14)) ui::pdf_goto(app->theory_view, first - 1);
    if (btn(go_last, "FINE >", true, col::gold, 14)) ui::pdf_goto(app->theory_view, last - 1);
}

bool room_is_quiz() {
    Run& r = app->game.run;
    if (r.room.kind == RoomKind::Theory || r.room.exercises.empty()) return false;
    for (const auto& id : r.room.exercises) {
        const Exercise* e = find_ex(id);
        if (!e || !e->transcribed() || tex_blocks(items_tex(*e)).empty() || tex_blocks(solutions_tex(*e)).empty()) return false;
    }
    return true;
}

// La prova finta del boss finale (quella del Demiurgo non è ancora stata evocata): i testi degli esercizi, come su un
// compito, senza tasti per rispondere. Ritorna l'altezza
float draw_exam_text(float x, float y, float w) {
    const Room& room = app->game.run.room;
    float y0 = y;
    for (size_t i = 0; i < room.exercises.size(); ++i) {
        int pts = i < room.points.size() ? room.points[i] : 0;
        ui::text("Esercizio " + std::to_string(i + 1) + (pts ? "  (" + std::to_string(pts) + " punti)" : ""), x, y, 22, col::gold, true);
        y += 34;
        const Exercise* e = find_ex(room.exercises[i]);
        if (!e) continue;
        ui::text("da: " + source_title(*e), x, y - 6, 14, col::dim);
        y += 20;
        std::string qtex = items_tex(*e);
        if (e->intro >= 0) y += ui::sheet(block(qtex, e->intro), x, y, w, 19, ui::Sheet::Question) + 12;
        for (size_t k = 0; k < e->parts.size(); ++k)
            y += ui::sheet(block(qtex, e->parts[k].q), x, y, w, 19, ui::Sheet::Question,
                           e->parts.size() > 1 ? std::string(1, char('a' + k)) : "") + 12;
        y += 22;
    }
    return y - y0;
}

// La prova finta per chi la corregge (Claude): testo e soluzioni dei soli quesiti usati, in LaTeX, in dir. Le pagine
// intere delle fonti avrebbero dentro anche altri esercizi. Ritorna {prova, soluzioni}
std::pair<std::string, std::string> write_exam_tex(const std::string& dir) {
    const Room& room = app->game.run.room;
    std::string prova = "\\section*{" + std::string("Prova") + "}\n", sol = "\\section*{Soluzioni}\n";
    for (size_t i = 0; i < room.exercises.size(); ++i) {
        int pts = i < room.points.size() ? room.points[i] : 0;
        std::string head = "\n\\subsection*{Esercizio " + std::to_string(i + 1) + (pts ? " (" + std::to_string(pts) + " punti)" : "") + "}\n";
        prova += head;
        sol += head;
        const Exercise* e = find_ex(room.exercises[i]);
        if (!e) continue;
        std::string qtex = items_tex(*e), stex = solutions_tex(*e);
        if (e->intro >= 0) prova += block(qtex, e->intro) + "\n\n", sol += block(qtex, e->intro) + "\n\n";
        for (size_t k = 0; k < e->parts.size(); ++k) {
            const ExercisePart& p = e->parts[k];
            std::string letter = e->parts.size() > 1 ? "(" + std::string(1, char('a' + k)) + ") " : "";
            prova += letter + block(qtex, p.q) + "\n\n";
            ui::SolutionOriginal orig = solution_original(*e, k);
            std::string s = orig.original && !orig.original->empty() ? *orig.original : block(stex, p.s);
            sol += letter + block(qtex, p.q) + "\n\n\\textbf{Soluzione.} " + s + "\n\n";
        }
    }
    // Documenti completi: li legge chi corregge e li compila pdflatex (il PDF della prova finta). Le macro degli appunti
    // che l'app capisce da sé qui si definiscono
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
    std::filesystem::create_directories(dir, ec);
    std::string a = (std::filesystem::path(dir) / "prova_finta.tex").string(), b = (std::filesystem::path(dir) / "soluzioni_finte.tex").string();
    std::ofstream(a, std::ios::binary) << pre << prova << "\n\\end{document}\n";
    std::ofstream(b, std::ios::binary) << pre << sol << "\n\\end{document}\n";
    return {a, b};
}

bool* sol_fold(const std::string& key) { return &app->sol_collapsed.try_emplace(key, app->sol_fold_all).first->second; }

void fold_all_button(Rectangle r) {
    bool closed = app->sol_fold_all;
    if (btn(r, closed ? "APRI TUTTE" : "CHIUDI TUTTE", true, col::panel_hi, 15)) {
        app->sol_fold_all = !closed;
        for (auto& [k, v] : app->sol_collapsed) v = app->sol_fold_all;
    }
}

// Le soluzioni della prova finta, nell'app: per ogni esercizio le domande e sotto le soluzioni. Ritorna l'altezza
float draw_exam_solutions(float x, float y, float w) {
    const Room& room = app->game.run.room;
    float y0 = y;
    for (size_t i = 0; i < room.exercises.size(); ++i) {
        int pts = i < room.points.size() ? room.points[i] : 0;
        ui::text("Esercizio " + std::to_string(i + 1) + (pts ? "  (" + std::to_string(pts) + " punti)" : ""), x, y, 22, col::gold, true);
        y += 34;
        const Exercise* e = find_ex(room.exercises[i]);
        if (!e) continue;
        ui::text("da: " + source_title(*e), x, y - 6, 14, col::dim);
        y += 20;
        std::string qtex = items_tex(*e), stex = solutions_tex(*e);
        if (e->intro >= 0) y += ui::sheet(block(qtex, e->intro), x, y, w, 18, ui::Sheet::Question) + 10;
        for (size_t k = 0; k < e->parts.size(); ++k) {
            const ExercisePart& p = e->parts[k];
            y += ui::sheet(block(qtex, p.q), x, y, w, 18, ui::Sheet::Question, e->parts.size() > 1 ? std::string(1, char('a' + k)) : "") + 8;
            ui::SolutionOriginal orig = solution_original(*e, k);
            y += ui::solution_sheet(block(stex, p.s), x + 24, y, w - 24, 17, "SOLUZIONE", p.vf ? int(p.answer) : -1, &orig) + 14;
        }
        y += 22;
    }
    return y - y0;
}

void draw_quiz_room(double now) {
    Run& r = app->game.run;
    const Room& room = r.room;
    QuizState& q = quiz();
    q.current = std::clamp(q.current, 0, int(room.exercises.size()) - 1);
    float W = float(GetScreenWidth()), H = float(GetScreenHeight());
    float sw = 340, x = 24, top = 116, w = sw - 24;
    float ct = draw_room_banner(sw + 16, W - sw - 32);
    ui::text(std::to_string(room.exercises.size()) + (room.boss ? " quesiti d'esame" : " esercizi"), x, top + 28, 30,
             room.boss ? col::purple : col::gold, true);
    float y = top + 70;
    // Sotto l'elenco: cronometro (fino a 116, quello della prova finale), conferma (78), le tre uscite (152) e lo spazio sopra Menu e Abbandona (126)
    y += draw_list(q, x, y, w, std::max(58.f, H - y - (10 + 116 + 78 + 152 + 126)), false) + 10;

    double el = room_elapsed(r, now);
    if (room.exam) { // l'Enigmista: il tempo della consegna
        y += draw_exam_countdown(x, y, w, el, 56);
    } else if (room.kind == RoomKind::Lives) {
        ui::clock(ui::fmt_time(el), x, y, 56, col::text);
        y += 64;
        ui::text_wrapped("Nessun tempo da battere: ogni esercizio sbagliato costa mezzo cuore.", x, y, w, 16, col::orange, 2);
        y += 46;
    } else {
        bool revealed = time_revealed(r);
        ui::clock(ui::fmt_time(el), x, y, 56, revealed ? col::red : col::text);
        y += 64;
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
    std::string label = ok ? (room.exam ? "CONSEGNA" : "CONFERMA RISPOSTE")
                           : std::string(room.exam ? "CONSEGNA" : "CONFERMA") + " (tra " + ui::fmt_left(kMinRoomSeconds - el) + ")";
    if (btn({x, y, w, 64}, label, ok, col::green, 21) || (ok && enter_pressed())) {
        clear_room(app->game, now); // il tempo si ferma: si passa alla correzione
        for (auto& [id, ks] : q.know) // "non la so" o niente: sbagliata (non si cambia)
            for (size_t i = 0; i < ks.size(); ++i)
                if (ks[i] != 1 && i < q.self[id].size()) q.self[id][i] = 0;
        q.current = 0;
        q.scroll = 0;
        PlaySound(app->snd.click);
        save_all();
        return;
    }
    y += 78;
    draw_secondary_actions(now, y, true, x, w);

    Rectangle area{sw + 16, ct + 46, W - sw - 32, H - ct - 62};
    // Le trascrizioni 1:1 delle soluzioni si preparano mentre si fanno gli esercizi: in correzione sono pronte
    for (const auto& id : room.exercises)
        if (const Exercise* e = find_ex(id)) want_original(*e);
    pump_originals();
    Rectangle side = theory_split(area);
    if (!app->theory_full) {
        draw_nav(q, area);
        if (const Exercise* e = find_ex(room.exercises[size_t(q.current)])) draw_exercise(q, *e, area, false);
    }
    draw_theory_side(side);
}

void draw_quiz_correction(double now) {
    Run& r = app->game.run;
    const Room& room = r.room;
    QuizState& q = quiz();
    q.current = std::clamp(q.current, 0, int(room.exercises.size()) - 1);
    float W = float(GetScreenWidth()), H = float(GetScreenHeight());
    float sw = 340, x = 24, top = 116, w = sw - 24;
    float ct = draw_room_banner(sw + 16, W - sw - 32, "AUTOCORREZIONE");

    ui::text(room_title(room), x, top + 4, 18, col::dim, true);
    ui::text("Com'è andata?", x, top + 28, 30, col::gold, true);
    // La prova del Demiurgo corretta da sé: si può tornare alla consegna (e farla correggere a lui)
    if (r.final_boss && btn({x + w - 130, top, 130, 30}, "< CONSEGNA", true, col::panel_hi, 14)) app->self_grade = false;
    float y = top + 70;
    // Sotto l'elenco: tempo per correggere (54), esito e istruzioni (80, più 26 per il costo delle vite), CONCLUDI (80),
    // le tre uscite (152) e lo spazio sopra Menu e Abbandona (126)
    float below = 12 + 54 + 28 + 40 + (room.kind == RoomKind::Lives || room.exam || r.final_boss ? 26 : 0) + 80 + 152 + 126;
    y += draw_list(q, x, y, w, std::max(58.f, H - y - below), true) + 12;
    y += draw_correction_timer(x, y, w, now) + 10;

    int pending = 0, wrong = 0;
    // Per ogni esercizio la parte azzeccata (il voto dell'Enigmista conta anche le parti)
    std::vector<double> credit;
    for (const auto& id : room.exercises) {
        const Exercise* e = find_ex(id);
        double got = 0;
        if (e) {
            int res = exercise_result(q, *e);
            pending += res < 0;
            wrong += res == 0;
            for (size_t i = 0; i < e->parts.size(); ++i) got += part_result(q, *e, i) == 1;
            if (!e->parts.empty()) got /= double(e->parts.size());
        }
        credit.push_back(got);
    }
    std::string info = r.final_boss ? "Segna le parti giuste: le altre contano come sbagliate"
                     : pending      ? std::to_string(pending) + " esercizi con risposte aperte da valutare"
                                    : "Tutto valutato";
    y += std::max(30.f, ui::text_wrapped(info, x, y, w, 17, pending ? col::orange : col::green, 2) + 8);
    if (room.kind == RoomKind::Lives && wrong)
        ui::text("Costo: " + std::to_string(wrong * (room.hardcore ? 2 : 1)) + " mezzi cuori", x, y, 17, col::orange), y += 26;
    if (room.exam || r.final_boss) { // il voto, man mano che si corregge: ogni parte azzeccata vale
        double grade = exam_grade(room, credit), pass = r.final_boss ? r.final_target : kPassGrade;
        ui::text("Voto: " + ui::fmt_num(grade, grade == std::floor(grade) ? 0 : 1) + "/30" + (pending ? " finora" : ""), x, y, 19,
                 grade >= pass ? col::green : col::orange, true);
        y += 26;
    }
    y += 10;
    if (btn({x, y, w, 64}, "CONCLUDI", pending == 0, col::green, 24) || (pending == 0 && enter_pressed())) {
        std::vector<bool> ok;
        for (const auto& id : room.exercises) {
            const Exercise* e = find_ex(id);
            ok.push_back(e && exercise_result(q, *e) == 1);
        }
        std::vector<Event> events;
        nlohmann::json extra = nlohmann::json::object();
        if (room.exam) extra = {{"grade", exam_grade(room, credit)}, {"target", kPassGrade}, {"graded_by", "studente"}};
        if (r.final_boss) extra = {{"grade", exam_grade(room, credit)}, {"target", r.final_target}, {"graded_by", "studente"}};
        record_room_history(now, ok, extra);
        app->last_clear = submit_correction(app->game, now, ok, &events, &credit);
        announce_review(app->last_clear);
        handle_events(events);
        if (app->overlay != Overlay::Death) {
            app->overlay = Overlay::Clear;
            app->overlay_t0 = now;
        }
        play_clear_sound();
        save_all();
        return;
    }
    // Anche durante l'autocorrezione ci si può fermare: il tempo per correggere resta fermo
    if (r.phase == Phase::Correction) draw_secondary_actions(now, y + 80, true, x, w);


    Rectangle area{sw + 16, ct + 46, W - sw - 32, H - ct - 62};
    Rectangle side = theory_split(area);
    if (!app->theory_full) {
        // Le soluzioni si nascondono: tutte le risposte date e quelle giuste a colpo d'occhio
        if (static bool once = false; !once && std::getenv("STUDIFY_OVERVIEW")) once = true, q.overview = true; // per le prove
        if (btn({area.x, area.y - 46, 250, 38}, q.overview ? "MOSTRA LE SOLUZIONI" : "NASCONDI LE SOLUZIONI", true,
                q.overview ? col::blue : col::panel_hi, 15))
            q.overview = !q.overview;
        if (q.overview) {
            draw_answers_overview(q, area);
        } else {
            fold_all_button({area.x + 260, area.y - 46, 170, 38});
            draw_nav(q, area);
            if (const Exercise* e = find_ex(room.exercises[size_t(q.current)])) draw_exercise(q, *e, area, true);
        }
    }
    draw_theory_side(side);
}

void draw_figure_window() {
    if (app->figure_ex.empty()) return;
    if (app->figure_job.valid() && app->figure_job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        app->figures[app->figure_job_ex] = app->figure_job.get();
        app->figure_job_ex.clear();
    }
    const Exercise* e = find_ex(app->figure_ex);
    if (!e) {
        app->figure_ex.clear();
        return;
    }
    float W = float(GetScreenWidth()), H = float(GetScreenHeight());
    DrawRectangle(0, 0, int(W), int(H), Fade(BLACK, 0.7f));
    Rectangle box{60, 70, W - 120, H - 140};
    ui::panel(box);
    ui::text("Il grafico: originale e ridisegnato", box.x + 24, box.y + 18, 24, col::gold, true);
    if (btn({box.x + box.width - 164, box.y + 14, 140, 40}, "CHIUDI", true, col::panel_hi, 17) || IsKeyPressed(KEY_ESCAPE)) {
        app->figure_ex.clear();
        return;
    }
    float half = (box.width - 72) / 2, top = box.y + 70, ph = box.height - 100;
    // Sinistra: il ritaglio dalla pagina originale
    Rectangle left{box.x + 24, top, half, ph}, right{box.x + 48 + half, top, half, ph};
    DrawRectangleRec(left, WHITE);
    DrawRectangleRec(right, WHITE);
    ui::text("Originale", left.x, top - 22, 16, col::dim, true);
    ui::text(std::string("Ridisegnato da ") + (app->world.quick ? "l'Enigmista" : "il Demiurgo"), right.x, top - 22, 16, col::dim, true);
    std::string src = app->world.resolve(e->source);
    Vector2 ps = ui::pdf_page_size(src, e->figure_page - 1);
    const float* bb = e->figure_bbox;
    bool has_box = bb[2] > bb[0] && bb[3] > bb[1];
    if (ps.x > 0) {
        float bw = has_box ? bb[2] - bb[0] : 1, bh = has_box ? bb[3] - bb[1] : 1;
        float render_w = std::min(2400.f, half / bw * GetWindowScaleDPI().x);
        if (const Texture2D* t = ui::pdf_page_image(src, e->figure_page - 1, int(render_w))) {
            Rectangle srcr{has_box ? bb[0] * float(t->width) : 0, has_box ? bb[1] * float(t->height) : 0, bw * float(t->width),
                           bh * float(t->height)};
            float s = std::min(left.width / srcr.width, left.height / srcr.height);
            DrawTexturePro(*t, srcr, {left.x + (left.width - srcr.width * s) / 2, left.y + (left.height - srcr.height * s) / 2,
                                      srcr.width * s, srcr.height * s}, {0, 0}, 0, WHITE);
        }
    }
    // Destra: il disegno TikZ, quando è pronto
    auto it = app->figures.find(e->id);
    if (it == app->figures.end()) {
        ui::text_center(app->figure_job_ex == e->id ? "Disegno in corso (circa un minuto)..." : "In coda: un altro disegno è in corso",
                        right.x + right.width / 2, right.y + right.height / 2 - 10, 18, col::bg);
    } else if (!it->second.error.empty()) {
        ui::text_wrapped("Non riuscito: " + it->second.error, right.x + 20, right.y + 20, right.width - 40, 17, col::red, 6);
    } else {
        Vector2 fs_ = ui::pdf_page_size(it->second.pdf, 0);
        if (fs_.x > 0) {
            float s = std::min(right.width / fs_.x, right.height / fs_.y);
            float dw = fs_.x * s, dh = fs_.y * s;
            if (const Texture2D* t = ui::pdf_page_image(it->second.pdf, 0, int(dw * GetWindowScaleDPI().x)))
                DrawTexturePro(*t, {0, 0, float(t->width), float(t->height)},
                               {right.x + (right.width - dw) / 2, right.y + (right.height - dh) / 2, dw, dh}, {0, 0}, 0, WHITE);
        }
    }
}

} // namespace sapp
