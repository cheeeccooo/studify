// Lo storico del world: valutazioni (anche quelle da fare), stanze di esercizi ed esami fatti, da rivedere sui fogli
// come quando li si è fatti, o da togliere. Togliere una scheda non tocca progressi e tempo studiato.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>

#include "ai/process.hpp"
#include "save/save.hpp"
#include "ui/app_state.hpp"
#include "ui/math.hpp"

namespace sapp {

namespace fs = std::filesystem;
using nlohmann::json;

namespace {

HistoryState& hs() { return app->history; }

std::string when(double t) {
    std::time_t s = std::time_t(t);
    char buf[32];
    std::strftime(buf, sizeof buf, "%d/%m/%Y %H:%M", std::localtime(&s));
    return buf;
}

std::string minutes(double seconds) { return std::to_string(std::max(1, int(std::lround(seconds / 60)))) + " min"; }

// "20261023-192005" -> istante locale
double stamp_time(const std::string& stamp) {
    std::tm tm{};
    if (std::sscanf(stamp.c_str(), "%4d%2d%2d-%2d%2d%2d", &tm.tm_year, &tm.tm_mon, &tm.tm_mday, &tm.tm_hour, &tm.tm_min, &tm.tm_sec) != 6)
        return 0;
    tm.tm_year -= 1900;
    tm.tm_mon -= 1;
    tm.tm_isdst = -1;
    return double(std::mktime(&tm));
}

std::string topic_name(const std::string& id) {
    const Topic* t = app->world.topic(id);
    return t ? t->title : id;
}

json read_json_file(const fs::path& p) {
    try {
        std::ifstream in(p);
        return json::parse(in);
    } catch (const std::exception&) {
        return json();
    }
}

// --- Lettura dal disco

void load_evaluations(std::vector<HistoryItem>& out) {
    fs::path dir = fs::path(app->world.dir) / "tests";
    // Le valutazioni fatte prima che il file tenesse l'esito: punteggio e tempo dal registro, alla stessa ora
    std::vector<json> logged;
    {
        std::ifstream in(app->log_path);
        std::string line;
        while (std::getline(in, line))
            if (line.find("\"placement_test\"") != std::string::npos) try {
                    logged.push_back(json::parse(line));
                } catch (const json::exception&) {
                }
    }
    std::vector<bool> used(logged.size(), false);
    auto mtime_of = [](const fs::path& p) {
        std::error_code ec;
        auto m = fs::last_write_time(p, ec);
        return double(std::chrono::duration_cast<std::chrono::seconds>(m - fs::file_time_type::clock::now() +
                                                                       std::chrono::system_clock::now().time_since_epoch())
                          .count());
    };
    auto add = [&](const fs::path& p, const std::string& topic, bool pending, double t) {
        json j = read_json_file(p);
        if (!j.is_object() || j.value("questions", json::array()).empty()) return;
        HistoryItem it;
        it.group = topic;
        it.pending = pending;
        it.path = p.string();
        it.data = j;
        int n = int(j["questions"].size());
        it.t = t;
        if (pending) {
            it.title = "Da fare";
            it.subtitle = std::to_string(n) + " domande, pronta";
            it.status = "DA FARE";
            it.status_color = col::orange;
        } else {
            json r = j.value("result", json());
            // Senza esito nel file: quello del registro fra quando è stata scritta e quando è stata archiviata (una
            // valutazione si archivia quando la si conclude, o quando se ne scrive una nuova)
            if (r.is_null()) {
                double from = mtime_of(p) - 60, best = 1e18;
                int pick = -1;
                for (size_t k = 0; k < logged.size(); ++k) {
                    double lt = logged[k].value("t", 0.0);
                    if (used[k] || logged[k]["data"].value("topic", "") != topic || lt < from || lt > t + 300) continue;
                    if (std::fabs(t - lt) < best) best = std::fabs(t - lt), pick = int(k);
                }
                if (pick >= 0) r = logged[size_t(pick)]["data"], used[size_t(pick)] = true, t = logged[size_t(pick)].value("t", t);
            }
            if (!r.is_null()) it.data["result_summary"] = r;
            it.title = when(t);
            int right = r.is_null() ? -1 : r.value("right", 0), total = r.is_null() ? n : r.value("questions", n);
            it.subtitle = std::to_string(n) + " domande" + (r.is_null() ? "" : ", " + minutes(r.value("seconds", 0.0)));
            it.status = right < 0 ? "FATTA" : std::to_string(right) + "/" + std::to_string(total);
            double pct = right < 0 ? -1 : double(right) / std::max(1, total);
            it.status_color = pct < 0 ? col::dim : pct >= 1 - 1e-9 ? col::blue : pct >= kEvalPass ? col::green : col::red;
        }
        it.t = t; // fatta: quando la si è conclusa
        out.push_back(std::move(it));
    };
    std::error_code ec;
    for (const auto& f : fs::directory_iterator(dir, ec))
        if (f.path().extension() == ".json") add(f.path(), f.path().stem().string(), true, mtime_of(f.path()));
    for (const auto& f : fs::directory_iterator(dir / "fatte", ec)) {
        if (f.path().extension() != ".json") continue;
        std::string stem = f.path().stem().string();
        size_t us = stem.rfind('_', stem.size() - 16); // <argomento>_AAAAMMGG-HHMMSS
        if (us == std::string::npos) continue;
        add(f.path(), stem.substr(0, us), false, stamp_time(stem.substr(us + 1)));
    }
    // Per argomento, nell'ordine di studio; dentro, quella da fare prima e poi dalla più recente
    auto order = [](const std::string& topic) {
        for (size_t i = 0; i < app->world.topics.size(); ++i)
            if (app->world.topics[i].id == topic) return int(i);
        return 1 << 20;
    };
    std::sort(out.begin(), out.end(), [&](const HistoryItem& a, const HistoryItem& b) {
        if (order(a.group) != order(b.group)) return order(a.group) < order(b.group);
        if (a.pending != b.pending) return a.pending;
        return a.t > b.t;
    });
}

void load_rooms(std::vector<HistoryItem>& out, const char* kind) {
    for (auto& e : load_history(app->world.dir, kind)) {
        HistoryItem it;
        it.t = e.t;
        it.data = e.data;
        it.entry = e;
        it.path = e.path;
        const json& d = e.data;
        int n = int(d.value("exercises", json::array()).size()), right = 0;
        for (const auto& x : d.value("exercises", json::array())) right += x.value("ok", false);
        if (d.value("kind", std::string()) == kCardTheory) {
            std::string review = d.value("review_topic", std::string());
            it.title = when(e.t);
            bool session = d.value("id", std::string()).rfind("sessione_", 0) == 0;
            it.subtitle = std::string(session ? "Sessione, teoria" : review.empty() ? "Teoria" : "Ripasso") + ", pagine " + std::to_string(d.value("from_page", 0) + 1) + "-" +
                          std::to_string(d.value("to_page", 0)) + ", " + minutes(d.value("seconds", 0.0));
            it.status = "LETTA";
            it.status_color = col::green;
        } else if (d.value("final", false)) {
            double grade = d.value("grade", 0.0);
            it.title = std::string(d.value("enigmista", false) ? "Prova dell'Enigmista" : "Prova del Demiurgo") + ", " + when(e.t);
            it.subtitle = std::to_string(n) + " esercizi, " + minutes(d.value("seconds", 0.0));
            char g[16];
            std::snprintf(g, sizeof g, "%.0f/30", grade);
            it.status = g;
            it.status_color = grade >= 18 ? col::green : col::red;
        } else {
            it.title = when(e.t);
            std::string what = d.contains("grade") ? "l'Enigmista, piano " : d.value("boss", false) ? "boss del piano " : "piano ";
            bool session = d.value("id", std::string()).rfind("sessione_", 0) == 0;
            it.subtitle = std::to_string(n) + (d.value("boss", false) ? " quesiti d'esame, " : n == 1 ? " esercizio, " : " esercizi, ") + minutes(d.value("seconds", 0.0)) +
                          ", " + (session ? std::string("sessione di studio") : what + std::to_string(d.value("floor", 1))) + (d.value("lives", false) ? ", a vite" : "");
            it.status = std::to_string(right) + "/" + std::to_string(n);
            it.status_color = right == n ? col::green : right * 2 >= n ? col::orange : col::red;
            if (d.contains("grade")) { // l'Enigmista: il voto
                char g[16];
                std::snprintf(g, sizeof g, "%.0f/30", d.value("grade", 0.0));
                it.status = g;
                it.status_color = d.value("grade", 0.0) >= kPassGrade ? col::green : col::red;
            }
        }
        out.push_back(std::move(it));
    }
}

// L'ordine delle fonti nella libreria: le schede per numero, poi esoneri ed esami dal più recente, poi il resto
std::string source_order(const std::string& label) {
    auto natural = [](const std::string& t) { // i numeri a 6 cifre: "Scheda 2" prima di "Scheda 10"
        std::string out;
        for (size_t i = 0; i < t.size();) {
            if (std::isdigit(static_cast<unsigned char>(t[i]))) {
                size_t j = i;
                while (j < t.size() && std::isdigit(static_cast<unsigned char>(t[j]))) ++j;
                out += std::string(j - i < 6 ? 6 - (j - i) : 0, '0') + t.substr(i, j - i);
                i = j;
            } else {
                out += t[i++];
            }
        }
        return out;
    };
    if (label.rfind("Scheda", 0) == 0) { // per docente, poi per numero e anno ("Scheda 5 - Montefusco (2024/25)")
        size_t dash = label.find(" - "), par = label.find(" (");
        std::string who = dash == std::string::npos ? "" : label.substr(dash + 3, par == std::string::npos ? std::string::npos : par - dash - 3);
        std::string year = par == std::string::npos ? "" : label.substr(par);
        return "0" + who + "|" + natural(label.substr(0, std::min(dash, par))) + year;
    }
    if (label.rfind("Esonero", 0) == 0 || label.rfind("Esame", 0) == 0) {
        size_t d = label.find('/');
        if (d != std::string::npos && d >= 2 && d + 8 <= label.size()) { // GG/MM/AAAA: dal più recente
            int v = std::atoi(label.substr(d + 4, 4).c_str()) * 10000 + std::atoi(label.substr(d + 1, 2).c_str()) * 100 +
                    std::atoi(label.substr(d - 2, 2).c_str());
            return "1" + std::to_string(99999999 - v) + label;
        }
        return "1z" + label;
    }
    return "2" + natural(label);
}

// La libreria: ogni esercizio del world, raggruppato per fonte, con l'ultima risposta data (dalle stanze e dagli esami
// dello storico); senza: com'era andato prima dello storico, se lo si sa, o "non incontrato"
void load_exercises(std::vector<HistoryItem>& out) {
    std::map<std::string, std::pair<double, json>> last;
    for (const char* kind : {kHistoryRooms, kHistoryExams})
        for (const auto& e : load_history(app->world.dir, kind)) {
            if (e.data.value("final", false)) continue;
            for (const auto& x : e.data.value("exercises", json::array())) {
                std::string id = x.value("id", "");
                if (!last.count(id) || last[id].first < e.t) last[id] = {e.t, x};
            }
        }
    for (const auto& ex : app->world.exercises) {
        HistoryItem it;
        it.title = ex.label.empty() ? "Esercizio" : ex.label;
        it.group = exercise_source(ex);
        it.subtitle = it.group;
        auto f = last.find(ex.id);
        if (f != last.end()) {
            it.t = f->second.first;
            it.data = f->second.second;
            bool ok = it.data.value("ok", false);
            it.status = ok ? "GIUSTO" : "SBAGLIATO";
            it.status_color = ok ? col::green : col::red;
            it.subtitle += ", " + when(it.t);
        } else if (auto p = app->progress.exercises.find(ex.id); p != app->progress.exercises.end()) {
            it.data = {{"id", ex.id}, {"ok", p->second}, {"before", true}};
            it.status = p->second ? "GIUSTO" : "SBAGLIATO";
            it.status_color = p->second ? col::green : col::red;
        } else {
            it.data = {{"id", ex.id}};
            it.status = "NON INCONTRATO";
            it.status_color = col::dim;
        }
        it.path = "ex:" + ex.id;
        out.push_back(std::move(it));
    }
    std::stable_sort(out.begin(), out.end(),
                     [](const HistoryItem& a, const HistoryItem& b) { return source_order(a.group) < source_order(b.group); });
}

void load_items() {
    HistoryState& h = hs();
    for (auto& v : h.items) v.clear();
    load_evaluations(h.items[kListEvaluations]);
    load_rooms(h.items[kListRooms], kHistoryRooms);
    load_exercises(h.items[kListLibrary]);
    // La prova finale già scritta e non ancora fatta, prima degli esami fatti
    if (auto fb = ai::load_final_boss(app->world.dir)) {
        HistoryItem it;
        it.pending = true;
        it.path = fb->dir;
        it.title = std::string(fb->enigmista ? "Prova dell'Enigmista" : "Prova del Demiurgo") + ": pronta";
        it.subtitle = std::to_string(fb->labels.size()) + " esercizi, " + std::to_string(int(fb->minutes)) + " min";
        it.status = "DA FARE";
        it.status_color = col::orange;
        it.data = {{"title", fb->title}, {"labels", fb->labels}, {"points", fb->points}, {"minutes", fb->minutes}};
        h.items[kListExams].push_back(std::move(it));
    }
    load_rooms(h.items[kListExams], kHistoryExams);
    // Gli esami divisi: boss di fine piano, l'Enigmista (fine run e partita rapida), il Demiurgo (la sfida)
    for (const HistoryItem& it : h.items[kListExams]) {
        const json& d = it.data;
        bool enig = it.pending ? it.title.rfind("Prova dell'Enigmista", 0) == 0
                               : d.value("final", false) ? d.value("enigmista", false) : d.contains("grade");
        bool demi = (it.pending || d.value("final", false)) && !enig;
        h.items[demi ? kListExamsDemiurge : enig ? kListExamsEnigmista : kListExamsBoss].push_back(it);
    }
    h.dirty = false;
}

void remove_item(const HistoryItem& it) {
    std::error_code ec;
    if (hs().tab == HistoryTab::Evaluations) {
        // La valutazione non è di una run: se ne va con i progressi che aveva dato
        double t = it.data.value("result", json::object()).value("t", 0.0);
        fs::remove(it.path, ec);
        prune_empty_dirs(fs::path(it.path).parent_path(), app->world.dir);
        for (const auto& e : load_history(app->world.dir, kHistoryEvaluations))
            if (t > 0 && std::fabs(e.t - t) < 5) delete_history(e);
        replay_from_disk(app->world, app->progress);
        refresh_inflation();
        save_all();
    } else if (it.pending) { // la prova pronta: la prossima evocazione ne scrive una nuova
        ai::discard_final_boss(app->world.dir);
        for (const char* f : {"prova.pdf", "soluzioni.pdf", "prova.tex", "soluzioni.tex"}) fs::remove(fs::path(it.path) / f, ec);
        prune_empty_dirs(it.path, app->world.dir);
    } else if (it.entry.data.contains("id")) {
        trash_rooms(app->log_path, app->world, app->progress, app->profile, it.entry.data.value("seed", uint64_t(0)), {it.entry.data.value("id", std::string())}, now_s());
        refresh_inflation();
        save_all();
    } else {
        delete_history(it.entry); // una scheda di prima del registro: non ha progressi suoi
    }
    hs().dirty = true;
    hs().selected = -1;
    hs().detail_scroll = 0;
    show_toast(it.pending ? "Prova tolta" : hs().tab == HistoryTab::Evaluations ? "Valutazione eliminata, con i suoi progressi" : "Nel cestino di Gestisci run, con i suoi progressi", 4);
}

// --- Dettaglio

// L'esito, come nella stanza: pillola pastello
void verdict(const std::string& s, Color c, float x, float y) {
    Color fill = c.r == col::green.r && c.g == col::green.g ? col::ok : c.r == col::red.r && c.g == col::red.g ? col::bad : col::panel_hi;
    if (fill.r == col::panel_hi.r) {
        Vector2 m = ui::measure(s, 15, true);
        DrawRectangleRounded({x, y, m.x + 20, 26}, 0.5f, 6, fill);
        ui::text(s, x + 10, y + 5, 15, col::dim, true);
        return;
    }
    std::string t = s;
    for (size_t i = 1; i < t.size(); ++i) t[i] = char(std::tolower(static_cast<unsigned char>(t[i])));
    ui::verdict_pill(t, x, y, 15, fill);
}

// La risposta data come nella stanza: "La tua risposta:" e la pillola neutra, accanto l'esito; sotto la nota
float answer_line(int vf, int answer, int outcome, const std::string& note, float x, float y, float w) {
    std::string a = answer < 0 ? "" : vf ? (answer ? "Vero" : "Falso") : (answer ? "La so" : "Non la so");
    float h = ui::answer_row(a, x, y, outcome) + 10;
    if (!note.empty()) h += ui::note_box(note, x, y + h, w) + 10;
    return h;
}

float draw_evaluation(const HistoryItem& it, float x, float y, float w) {
    const json& q = it.data["questions"];
    json r = it.data.value("result", json());
    bool has_answers = r.is_object() && r.contains("answers");
    if (it.pending) {
        y += ui::text_wrapped("Le soluzioni si vedono dopo averla fatta, dal dettaglio dell'argomento.", x, y, w, 16, col::dim, 2) + 12;
    } else if (!has_answers) {
        y += ui::text_wrapped("Le risposte di questa valutazione non sono state salvate: lo storico le tiene per quelle concluse dal 23/10/2026. "
                             "Qui ci sono domande e soluzioni.", x, y, w, 16, col::orange, 3) + 12;
    }
    for (size_t i = 0; i < q.size(); ++i) {
        bool vf = q[i].value("vf", false), truth = q[i].value("answer", false);
        ui::text(std::to_string(i + 1) + (vf ? ".  Vero o falso?" : ".  Rispondi"), x, y, 16, col::purple, true);
        y += 24;
        y += ui::sheet(ui::plain_math(q[i].value("text", "")), x, y, w, 18, ui::Sheet::Question) + 10;
        if (has_answers) {
            auto at = [&](const char* key, int def) {
                const json& v = r.value(key, json::array());
                return i < v.size() && v[i].is_number() ? v[i].get<int>() : def;
            };
            std::string note;
            if (const json& n = r.value("notes", json::array()); i < n.size() && n[i].is_string()) note = n[i].get<std::string>();
            if (vf) {
                int a = at("answers", -1);
                y += answer_line(1, a, a < 0 ? -1 : a == (truth ? 1 : 0), "", x, y, w);
            } else {
                y += answer_line(0, at("know", -1), at("marks", -1), note, x, y, w);
            }
        }
        if (!it.pending) {
            ui::SolutionOriginal fold; // la soluzione si chiude con un clic sulla testata
            fold.collapsed = sol_fold("storico#" + it.path + "#" + std::to_string(i));
            y += ui::solution_sheet(ui::plain_math(q[i].value("solution", "")), x + 24, y, w - 24, 17, "SOLUZIONE", vf ? int(truth) : -1, &fold) + 8;
        }
        y += 18;
    }
    return y;
}

// Un esercizio di una stanza o di un esame, sui fogli, con le risposte date
float draw_room_exercise(const json& x, size_t idx, const HistoryItem& it, float px, float y, float w) {
    const Exercise* e = app->world.exercise(x.value("id", ""));
    bool ok = x.value("ok", false), met = x.contains("ok");
    std::string label = e ? (e->label.empty() ? "Esercizio" : e->label) : x.value("label", x.value("id", ""));
    std::string head = (idx == size_t(-1) ? "" : std::to_string(idx + 1) + ".  ") + label;
    ui::text(head, px, y + 3, 19, col::gold, true);
    if (e && idx != size_t(-1)) { // in una stanza o in un esame: il nome apre l'esercizio nella libreria
        Rectangle hit{px, y, ui::measure(head, 19, true).x, 28};
        if (ui::input_enabled() && ui::mouse_in_clip() && CheckCollisionPointRec(GetMousePosition(), hit)) {
            DrawLineEx({hit.x, hit.y + 26}, {hit.x + hit.width, hit.y + 26}, 1.5f, col::gold);
            ui::set_cursor(MOUSE_CURSOR_POINTING_HAND);
            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) hs().reveal = e->id;
        }
    }
    verdict(!met ? "NON INCONTRATO" : ok ? "GIUSTO" : "SBAGLIATO", !met ? col::dim : ok ? col::green : col::red,
            px + ui::measure(head, 19, true).x + 14, y);
    y += 36;
    if (e) {
        ui::text("da: " + exercise_source(*e), px, y - 4, 14, col::dim);
        y += 20;
    }
    // La prova finale: punti e commento di chi l'ha corretta
    if (it.data.value("final", false)) {
        const json& cm = it.data.value("comments", json::array());
        if (idx < cm.size()) {
            char pts[48];
            std::snprintf(pts, sizeof pts, "%.1f / %.0f punti", cm[idx].value("points", 0.0), cm[idx].value("max", 0.0));
            ui::text(pts, px, y, 16, col::text, true);
            y += 24;
            std::string c = cm[idx].value("comment", "");
            if (!c.empty()) y += ui::rich_text(c, px, y, w, 16, col::dim) + 8;
        } else if (x.contains("points")) {
            ui::text(std::to_string(x.value("points", 0)) + " punti", px, y, 16, col::dim);
            y += 24;
        }
        return y + 14;
    }
    if (!e) {
        ui::text("Esercizio non più nel world", px, y, 16, col::dim);
        return y + 40;
    }
    if (!e->transcribed()) {
        y += ui::text_wrapped(e->statement, px, y, w, 16, col::text) + 8;
        if (btn({px, y, 180, 36}, "APRI IL TESTO", true, col::panel_hi, 15)) proc::open_with_system(app->world.resolve(e->source));
        if (!e->solution_source.empty() && btn({px + 190, y, 200, 36}, "APRI LA SOLUZIONE", true, col::panel_hi, 15))
            proc::open_with_system(app->world.resolve(e->solution_source));
        if (x.contains("mark")) verdict(x.value("mark", -1) == 1 ? "SEGNATO GIUSTO" : "SEGNATO SBAGLIATO", col::dim, px + 410, y + 5);
        return y + 56;
    }
    if (e->intro >= 0) y += ui::sheet(exercise_block(*e, e->intro, false), px, y, w, 18, ui::Sheet::Question) + 12;
    for (size_t j = 0; j < e->parts.size(); ++j) {
        const ExercisePart& p = e->parts[j];
        std::string letter = e->parts.size() > 1 ? std::string(1, char('a' + j)) : "";
        y += ui::sheet(exercise_block(*e, p.q, false), px, y, w, 18, ui::Sheet::Question, letter) + 8;
        auto at = [&](const char* key, int def) {
            const json& a = x.value(key, json::array());
            return j < a.size() && a[j].is_number() ? a[j].get<int>() : def;
        };
        const json& notes = x.value("notes", json::array());
        std::string note = j < notes.size() && notes[j].is_string() ? notes[j].get<std::string>() : "";
        if (p.vf && x.contains("vf")) {
            int a = at("vf", -1);
            y += answer_line(1, a, a < 0 ? -1 : a == (p.answer ? 1 : 0), note, px, y, w);
        } else if (!p.vf && (x.contains("self") || x.contains("know"))) {
            y += answer_line(0, at("know", -1), at("self", -1), note, px, y, w);
        } else if (!note.empty()) {
            y += ui::note_box(note, px, y, w) + 10;
        }
        ui::SolutionOriginal orig = solution_original(*e, j);
        y += ui::solution_sheet(exercise_block(*e, p.s, true), px + 24, y, w - 24, 17,
                                "SOLUZIONE" + std::string(p.generated ? "  ·  scritta dall'AI" : ""), p.vf ? int(p.answer) : -1, &orig) + 12;
    }
    return y + 16;
}

float draw_room(const HistoryItem& it, float x, float y, float w) {
    const json& d = it.data;
    if (it.pending) { // la prova finale pronta
        ui::text(d.value("title", "La prova"), x, y, 20, col::text, true);
        y += 32;
        const json& labels = d.value("labels", json::array());
        const json& points = d.value("points", json::array());
        for (size_t i = 0; i < labels.size(); ++i) {
            std::string pts = i < points.size() ? "  (" + std::to_string(points[i].get<int>()) + " punti)" : "";
            ui::text(std::to_string(i + 1) + ". " + labels[i].get<std::string>() + pts, x, y, 17, col::text);
            y += 26;
        }
        y += 10;
        if (btn({x, y, 200, 40}, "APRI LA PROVA", true, col::blue, 16)) proc::open_with_system((fs::path(it.path) / "prova.pdf").string());
        return y + 60;
    }
    std::string info = "Durata " + minutes(d.value("seconds", 0.0));
    if (!d.value("final", false) && d.value("hidden_seconds", 0.0) > 0 && !d.value("lives", false))
        info += (d.contains("grade") ? ", tempo della prova " : ", tempo da battere ") + minutes(d.value("hidden_seconds", 0.0));
    if (d.value("hardcore", false)) info += ", hardcore";
    ui::text(info, x, y, 16, col::dim);
    y += 28;
    if (!d.value("final", false) && d.contains("grade")) { // l'Enigmista: il voto
        double g = d.value("grade", 0.0);
        ui::text("Voto " + ui::fmt_num(g, 0) + "/30" + (g >= kPassGrade ? "" : ": bocciato, niente premi"), x, y, 19,
                 g >= kPassGrade ? col::gold : col::orange, true);
        y += 32;
    }
    if (d.value("final", false)) {
        char g[96];
        std::snprintf(g, sizeof g, "Voto %.1f/30 (obiettivo %d), corretta %s", d.value("grade", 0.0), d.value("target", 0),
                      d.value("graded_by", "") == "studente" ? "da te" : d.value("graded_by", "") == "enigmista" ? "dall'Enigmista" : "dal Demiurgo");
        ui::text(g, x, y, 19, col::gold, true);
        y += 32;
        std::string fb = d.value("feedback", "");
        if (!fb.empty()) y += ui::rich_text(fb, x, y, w, 16, col::text) + 12;
        bool any = false;
        for (const char* f : {"prova.pdf", "soluzioni.pdf"}) {
            std::string p = history_attachment(it.entry, f);
            if (!fs::exists(p)) continue;
            any = true;
            float bx = x + (std::string(f) == "prova.pdf" ? 0 : 210);
            if (btn({bx, y, 200, 38}, std::string(f) == "prova.pdf" ? "APRI LA PROVA" : "APRI LE SOLUZIONI", true, col::blue, 15))
                proc::open_with_system(p);
        }
        y += any ? 54 : 12;
    }
    const json& exs = d.value("exercises", json::array());
    for (size_t i = 0; i < exs.size(); ++i) y = draw_room_exercise(exs[i], i, it, x, y, w);
    return y;
}

} // namespace

// Le schede in alto: VALUTAZIONI, ESERCIZI (con STANZE / LIBRERIA) ed ESAMI (con BOSS / ENIGMISTA / DEMIURGO)
static void draw_history_tabs(HistoryState& h) {
    const char* names[3] = {"VALUTAZIONI", "STANZE", "ESAMI"};
    float tx = 40;
    for (int i = 0; i < 3; ++i) {
        std::string label = std::string(names[i]) + "  " + std::to_string(h.items[i].size());
        if (HistoryTab(i) == HistoryTab::Rooms && h.by_exercise) label = std::string(names[i]) + "  " + std::to_string(h.items[kListLibrary].size());
        float tw = ui::measure(label, 17, true).x + 40;
        if (btn({tx, 130, tw, 44}, label, true, h.tab == HistoryTab(i) ? col::purple : col::panel_hi, 17) && h.tab != HistoryTab(i))
            h.tab = HistoryTab(i), h.selected = -1, h.list_scroll = h.detail_scroll = 0, h.confirm.clear();
        tx += tw + 10;
    }
    // Esercizi: le stanze fatte, o la libreria (tutti gli esercizi del world per fonte, con l'ultima risposta)
    if (h.tab == HistoryTab::Rooms) {
        if (btn({tx + 20, 130, 170, 44}, "FATTE", true, !h.by_exercise ? col::blue : col::panel_hi, 15) && h.by_exercise)
            h.by_exercise = false, h.selected = -1, h.list_scroll = h.detail_scroll = 0;
        if (btn({tx + 200, 130, 190, 44}, "LIBRERIA", true, h.by_exercise ? col::blue : col::panel_hi, 15) && !h.by_exercise)
            h.by_exercise = true, h.selected = -1, h.list_scroll = h.detail_scroll = 0;
    }
    // Esami: boss di fine piano, Enigmista, Demiurgo
    if (h.tab == HistoryTab::Exams) {
        const char* kinds[3] = {"BOSS", "ENIGMISTA", "DEMIURGO"};
        Color kc[3] = {col::blue, col::green, col::gold};
        float kx = tx + 20;
        for (int k = 0; k < 3; ++k) {
            std::string label = std::string(kinds[k]) + "  " + std::to_string(h.items[kListExamsBoss + k].size());
            float kw = ui::measure(label, 15, true).x + 36;
            if (btn({kx, 130, kw, 44}, label, true, h.exam_kind == k ? kc[k] : col::panel_hi, 15) && h.exam_kind != k)
                h.exam_kind = k, h.selected = -1, h.list_scroll = h.detail_scroll = 0, h.confirm.clear();
            kx += kw + 10;
        }
    }
}

// La testata di una fonte nella libreria: si apre e si chiude con un clic, con quanti esercizi ha e quanti sono giusti
static void draw_source_header(HistoryState& h, const std::string& group, int n, int ok, Rectangle hr, bool over_list) {
    bool open = h.open_sources.count(group) > 0;
    bool hov = over_list && ui::mouse_in_clip() && CheckCollisionPointRec(GetMousePosition(), hr);
    DrawRectangleRounded(hr, 0.25f, 6, Fade(col::panel_hi, hov ? 0.9f : 0.5f));
    float cx = hr.x + 18, cy = hr.y + 20;
    if (open) DrawLineEx({cx - 5, cy - 3}, {cx, cy + 3}, 2, col::dim), DrawLineEx({cx, cy + 3}, {cx + 5, cy - 3}, 2, col::dim);
    else DrawLineEx({cx - 2, cy - 6}, {cx + 4, cy}, 2, col::dim), DrawLineEx({cx + 4, cy}, {cx - 2, cy + 6}, 2, col::dim);
    std::string count = std::to_string(ok) + "/" + std::to_string(n);
    float cw = ui::measure(count, 14, true).x;
    ui::text(ui::ellipsize(group, hr.width - cw - 60, 15, true), hr.x + 34, hr.y + 11, 15, col::text, true);
    ui::text(count, hr.x + hr.width - cw - 12, hr.y + 12, 14, ok == n ? col::green : col::dim, true);
    if (hov) {
        ui::set_cursor(MOUSE_CURSOR_POINTING_HAND);
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) open ? (void)h.open_sources.erase(group) : (void)h.open_sources.insert(group);
    }
}

// L'elenco a sinistra: le voci della scheda, raggruppate per argomento (valutazioni) o per fonte (libreria)
static void draw_history_list(HistoryState& h, const std::vector<HistoryItem>& items, bool per_ex, Rectangle list) {
    // Libreria: per ogni fonte quanti esercizi e quanti giusti
    std::map<std::string, std::pair<int, int>> tally;
    if (per_ex)
        for (const auto& it : items) tally[it.group].first++, tally[it.group].second += it.status == "GIUSTO";

    ui::panel(list);
    bool over_list = ui::input_enabled() && CheckCollisionPointRec(GetMousePosition(), list);
    if (over_list) h.list_scroll -= GetMouseWheelMove() * 50;
    h.list_scroll = std::clamp(h.list_scroll, 0.f, std::max(0.f, h.list_h - list.height + 20));
    ui::clip_begin(int(list.x), int(list.y + 2), int(list.width), int(list.height - 4));
    float y = list.y + 12 - h.list_scroll, y0 = y, lx = list.x + 12, lw = list.width - 24;
    if (items.empty()) {
        const char* empty[3] = {"Nessuna valutazione: si fanno dal pannello di un argomento.",
                                "Nessuna stanza di esercizi ancora: si registrano da quando c'è lo storico.",
                                "Nessun esame ancora: boss di fine piano e prove finali si registrano qui."};
        const char* empty_exam[3] = {"Nessun boss di fine piano ancora.",
                                     "Nessuna prova dell'Enigmista ancora: lo si incontra alla fine delle run da due piani in su.",
                                     "Nessuna sfida al Demiurgo ancora: si sblocca dal dettaglio del world."};
        y += ui::text_wrapped(h.tab == HistoryTab::Exams ? empty_exam[h.exam_kind] : empty[int(h.tab)], lx, y + 8, lw, 16, col::dim, 4) + 16;
    }
    std::string group;
    for (size_t i = 0; i < items.size(); ++i) {
        const HistoryItem& it = items[i];
        if (h.tab == HistoryTab::Evaluations && it.group != group) { // l'argomento, sopra le sue valutazioni
            group = it.group;
            y += 6;
            ui::rich_text(topic_name(group), lx, y, lw, 16, col::gold, 1);
            y += 30;
        }
        if (per_ex && it.group != group) {
            group = it.group;
            draw_source_header(h, group, tally[group].first, tally[group].second, {lx, y, lw, 40}, over_list);
            y += 46;
        }
        if (per_ex && !h.open_sources.count(it.group)) continue; // fonte chiusa
        if (h.scroll_to_selected && int(i) == h.selected) { // arrivati dall'esercizio di una stanza: in vista
            h.list_scroll = std::max(0.f, h.list_scroll + (y - list.y) - 80);
            h.scroll_to_selected = false;
        }
        Rectangle row{lx, y, lw, 58};
        if (y + 66 < list.y || y > list.y + list.height) { // fuori vista (centinaia di esercizi): solo lo spazio
            y += 66;
            continue;
        }
        bool hover = over_list && ui::mouse_in_clip() && CheckCollisionPointRec(GetMousePosition(), row);
        bool sel = int(i) == h.selected;
        DrawRectangleRounded(row, 0.2f, 6, sel ? col::panel_hi : hover ? Fade(col::panel_hi, 0.6f) : Fade(col::bg, 0.5f));
        if (sel) DrawRectangleRounded({row.x, row.y + 8, 4, row.height - 16}, 1, 4, col::purple);
        float sw = ui::measure(it.status, 15, true).x + 20;
        ui::text(ui::ellipsize(it.title, lw - sw - 30, 17, true), row.x + 14, row.y + 8, 17, col::text, true);
        ui::text(ui::ellipsize(it.subtitle, lw - sw - 30, 14), row.x + 14, row.y + 32, 14, col::dim);
        DrawRectangleRounded({row.x + row.width - sw - 10, row.y + 16, sw, 26}, 0.4f, 6, Fade(it.status_color, 0.2f));
        ui::text(it.status, row.x + row.width - sw, row.y + 21, 15, it.status_color, true);
        if (hover) {
            ui::set_cursor(MOUSE_CURSOR_POINTING_HAND);
            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && !sel) h.selected = int(i), h.detail_scroll = 0, h.confirm.clear();
        }
        y += 66;
    }
    h.list_h = y - y0 + 12;
    ui::clip_end();
    ui::scrollbar({list.x + list.width - 9, list.y + 6, 5, list.height - 12}, h.list_scroll, h.list_h, list.height - 20);
}

// Il dettaglio a destra: la scheda scelta sui fogli, con APRI TUTTE e (non nella libreria) ELIMINA, a doppio clic
static void draw_history_detail(HistoryState& h, const HistoryItem& it, bool per_ex, Rectangle det, double now) {
    float dx = det.x + 24, dw = det.width - 48 - 14;
    // Intestazione fissa: cosa è, e i tasti a destra
    std::string head = h.tab == HistoryTab::Evaluations ? topic_name(it.group) : it.title;
    ui::rich_text(head, dx, det.y + 16, dw - 450, 20, col::gold, 1);
    ui::text(h.tab == HistoryTab::Evaluations ? it.title + ", " + it.subtitle : it.subtitle, dx, det.y + 46, 15, col::dim);
    if (per_ex) { // un esercizio del world: niente da eliminare
        fold_all_button({det.x + det.width - 190, det.y + 16, 170, 42});
    } else {
        bool confirming = h.confirm == it.path && now < h.confirm_until;
        // Della run in corso non si elimina niente
        bool live = app->has_run && run_active() && it.entry.data.value("seed", uint64_t(0)) == app->game.run.seed;
        Rectangle del{det.x + det.width - (confirming ? 250.f : 170.f) - 20, det.y + 16, confirming ? 250.f : 170.f, 42};
        if (btn(del, confirming ? "SICURO? ELIMINA" : "ELIMINA", !live, confirming ? col::red : col::panel_hi, 16)) {
            if (confirming) {
                HistoryItem copy = it;
                remove_item(copy);
                return;
            }
            h.confirm = it.path;
            h.confirm_until = now + 4;
        }
        if (confirming) ui::text_right(h.tab == HistoryTab::Evaluations ? "toglie anche i suoi progressi, per sempre" : "va nel cestino di Gestisci run, con i suoi progressi", del.x + del.width, del.y + 48, 13, col::red);
        if (!it.pending) fold_all_button({del.x - 180, del.y, 170, 42}); // le soluzioni: tutte aperte o tutte chiuse
    }
    DrawLineEx({det.x + 12, det.y + 78}, {det.x + det.width - 12, det.y + 78}, 1, col::line);

    // Il corpo scorre con la rotella
    Rectangle body{det.x, det.y + 80, det.width, det.height - 82};
    if (ui::input_enabled() && CheckCollisionPointRec(GetMousePosition(), body)) h.detail_scroll -= GetMouseWheelMove() * 60;
    h.detail_scroll = std::clamp(h.detail_scroll, 0.f, std::max(0.f, h.detail_h - body.height + 30));
    ui::clip_begin(int(body.x), int(body.y), int(body.width), int(body.height));
    float by = body.y + 16 - h.detail_scroll, b0 = by;
    if (per_ex) {
        if (it.data.value("before", false))
            by += ui::text_wrapped("Fatto prima che lo storico tenesse le risposte: si sa solo com'è andato.", dx, by, dw, 15, col::orange, 2) + 10;
        by = draw_room_exercise(it.data, size_t(-1), it, dx, by, dw);
    } else {
        by = h.tab == HistoryTab::Evaluations ? draw_evaluation(it, dx, by, dw) : draw_room(it, dx, by, dw);
    }
    h.detail_h = by - b0 + 20;
    ui::clip_end();
    ui::scrollbar({body.x + body.width - 11, body.y + 6, 6, body.height - 12}, h.detail_scroll, h.detail_h, body.height - 30);
}

void draw_history(double now) {
    HistoryState& h = hs();
    if (h.dirty) load_items();
    float W = app_width(), H = float(GetScreenHeight());
    draw_title("STORICO", app->world.name);
    if (btn({W - 200, 36, 160, 50}, "INDIETRO", true, col::panel_hi, 18) || back_pressed()) {
        go(Screen::WorldDetail);
        return;
    }
    // Un esercizio cliccato in una stanza o in un esame: si apre nella libreria, con la sua fonte aperta
    if (!h.reveal.empty()) {
        h.tab = HistoryTab::Rooms, h.by_exercise = true, h.detail_scroll = 0, h.confirm.clear();
        for (size_t i = 0; i < h.items[kListLibrary].size(); ++i)
            if (h.items[kListLibrary][i].path == "ex:" + h.reveal) {
                h.selected = int(i);
                h.open_sources.insert(h.items[kListLibrary][i].group);
                h.scroll_to_selected = true;
            }
        h.reveal.clear();
    }
    draw_history_tabs(h);
    bool per_ex = h.tab == HistoryTab::Rooms && h.by_exercise;
    std::vector<HistoryItem>& items = h.items[per_ex ? kListLibrary : h.tab == HistoryTab::Exams ? kListExamsBoss + h.exam_kind : int(h.tab)];
    if (h.selected >= int(items.size())) h.selected = -1;
    if (h.selected < 0 && !items.empty() && !per_ex) h.selected = 0;

    Rectangle list{40, 190, std::min(460.f, W * 0.34f), H - 230};
    draw_history_list(h, items, per_ex, list);
    Rectangle det{list.x + list.width + 20, 190, W - list.width - 100, H - 230};
    ui::panel(det, Color{30, 23, 25, 255});
    if (h.selected < 0) {
        if (per_ex) ui::text_wrapped("Apri una fonte e scegli un esercizio: si vede con l'ultima risposta che gli hai dato.", det.x + 24,
                                     det.y + 24, det.width - 48, 16, col::dim, 3);
        return;
    }
    draw_history_detail(h, items[size_t(h.selected)], per_ex, det, now);
}

} // namespace sapp
