// Lo storico del world, in tre schede: la teoria (stanze e sessioni, con tempi, stime e velocità), gli esercizi (con i
// loro tentativi) e gli esami (boss, Padrone, Enigmista, Demiurgo). Ognuna si ordina per data o si raggruppa per
// argomento o per fonte. Ogni stanza si rivede sui fogli e si elimina: va nel cestino di Gestisci run con tutto ciò che
// ne è conseguito.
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

// La giornata, per gli elenchi per data: "sabato 1 novembre 2026", e la chiave per metterle dalla più recente
std::string day_label(double t) {
    static const char* days[7] = {"domenica", "lunedì", "martedì", "mercoledì", "giovedì", "venerdì", "sabato"};
    static const char* months[12] = {"gennaio", "febbraio", "marzo", "aprile", "maggio", "giugno", "luglio", "agosto", "settembre", "ottobre", "novembre", "dicembre"};
    std::time_t s = std::time_t(t);
    std::tm tm = *std::localtime(&s);
    return std::string(days[tm.tm_wday]) + " " + std::to_string(tm.tm_mday) + " " + months[tm.tm_mon] + " " + std::to_string(tm.tm_year + 1900);
}
std::string day_key(double t) {
    std::time_t s = std::time_t(t);
    std::tm tm = *std::localtime(&s);
    return "0" + std::to_string(99999999 - ((tm.tm_year + 1900) * 10000 + (tm.tm_mon + 1) * 100 + tm.tm_mday));
}

// La testata di un gruppo che si apre e si chiude con un clic: chevron, nome (anche con la matematica) e quanti
bool fold_header(std::set<std::string>& open_set, const std::string& group, const std::string& count, Color count_color, Rectangle hr, bool over) {
    bool open = open_set.count(group) > 0;
    bool hov = over && ui::mouse_in_clip() && CheckCollisionPointRec(GetMousePosition(), hr);
    DrawRectangleRounded(hr, 0.25f, 6, Fade(col::panel_hi, hov ? 0.9f : 0.5f));
    float cx = hr.x + 18, cy = hr.y + hr.height / 2;
    if (open) DrawLineEx({cx - 5, cy - 3}, {cx, cy + 3}, 2, col::dim), DrawLineEx({cx, cy + 3}, {cx + 5, cy - 3}, 2, col::dim);
    else DrawLineEx({cx - 2, cy - 6}, {cx + 4, cy}, 2, col::dim), DrawLineEx({cx + 4, cy}, {cx - 2, cy + 6}, 2, col::dim);
    float cw = ui::measure(count, 14, true).x;
    if (ui::has_latex(group)) ui::rich_text(group, hr.x + 34, cy - 10, hr.width - cw - 60, 15, col::text, 1); // i titoli con la matematica
    else ui::text(ui::ellipsize(group, hr.width - cw - 60, 15, true), hr.x + 34, cy - 9, 15, col::text, true);
    ui::text(count, hr.x + hr.width - cw - 12, cy - 8, 14, count_color, true);
    if (hov) {
        ui::set_cursor(MOUSE_CURSOR_POINTING_HAND);
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) open ? (void)open_set.erase(group) : (void)open_set.insert(group);
    }
    return open_set.count(group) > 0;
}

using nlohmann::json;

namespace {

HistoryState& hs() { return app->history; }

// Una prova dell'Enigmista (fine run o fine partita rapida): la stanza lo dice; le schede di prima, dal voto
bool enigmista_record(const json& d) {
    return !d.value("final", false) && !d.value("master", false) && (d.value("exam", false) || d.value("grade", 0.0) > 0);
}

std::string when(double t) {
    std::time_t s = std::time_t(t);
    char buf[32];
    std::strftime(buf, sizeof buf, "%d/%m/%Y %H:%M", std::localtime(&s));
    return buf;
}

std::string minutes(double seconds) { return std::to_string(std::max(1, int(std::lround(seconds / 60)))) + " min"; }

// --- Lettura dal disco

void load_rooms(std::vector<HistoryItem>& out, const char* kind) {
    for (auto& e : load_history(app->world.dir, kind)) {
        if (e.data.value("kind", std::string()) == kCardNotStudied) continue; // non salvata: conta solo il suo tempo
        HistoryItem it;
        it.t = e.t;
        it.data = e.data;
        it.entry = e;
        it.path = e.path;
        const json& d = e.data;
        int n = int(d.value("exercises", json::array()).size()), right = 0;
        for (const auto& x : d.value("exercises", json::array())) right += x.value("ok", false);
        if (d.value("master", false)) {
            const Topic* tp = app->world.topic(d.value("topic", std::string()));
            it.title = "Test del Padrone, " + when(e.t);
            it.subtitle = std::to_string(n) + " esercizi, " + minutes(d.value("seconds", 0.0)) + (tp ? ", " + ui::plain_math(tp->title) : "");
            char g[16];
            std::snprintf(g, sizeof g, "%.0f/30", d.value("grade", 0.0));
            it.status = g;
            it.status_color = d.value("won", false) ? col::green : col::red;
        } else if (d.value("kind", std::string()) == kCardTheory) {
            it.title = when(e.t);
            bool session = d.value("id", std::string()).rfind("sessione_", 0) == 0;
            it.subtitle = std::string(!session ? "Teoria" : d.value("review", false) ? "Ripassa teoria" : "Studia argomento") + ", pagine " + std::to_string(d.value("from_page", 0) + 1) + "-" +
                          std::to_string(d.value("to_page", 0)) + ", " + minutes(d.value("seconds", 0.0));
            it.status = "LETTA";
            it.status_color = col::green;
        } else if (d.value("final", false)) {
            double grade = d.value("grade", 0.0);
            std::string real = d.value("real_exam", std::string()), name;
            for (const auto& f : app->world.library)
                if (f.path == real) name = library_label(f);
            it.title = (real.empty() ? "Prova del Demiurgo, " : "Prova reale (" + (name.empty() ? real : name) + "), ") + when(e.t);
            it.subtitle = std::to_string(n) + " esercizi, " + minutes(d.value("seconds", 0.0));
            char g[16];
            std::snprintf(g, sizeof g, "%.0f/30", grade);
            it.status = g;
            it.status_color = grade >= 18 ? col::green : col::red;
        } else {
            it.title = when(e.t);
            std::string what = enigmista_record(d) ? "l'Enigmista, piano " : d.value("boss", false) ? "boss del piano " : "piano ";
            bool session = d.value("id", std::string()).rfind("sessione_", 0) == 0;
            it.subtitle = std::to_string(n) + (d.value("boss", false) ? " quesiti d'esame, " : n == 1 ? " esercizio, " : " esercizi, ") + minutes(d.value("seconds", 0.0)) +
                          ", " + (session ? std::string("sessione di studio") : what + std::to_string(d.value("floor", 1))) + (d.value("lives", false) ? ", a vite" : "");
            it.status = std::to_string(right) + "/" + std::to_string(n);
            it.status_color = right == n ? col::green : right * 2 >= n ? col::orange : col::red;
            if (enigmista_record(d)) { // l'Enigmista: il voto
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

// Gli esercizi del world, con i loro tentativi (dalle stanze e dagli esami dello storico, dal più recente): per data
// dell'ultimo tentativo (i mai fatti in fondo), o raggruppati per argomento o per fonte, e in ogni gruppo prima il set
// essenziale, poi gli altri sbiaditi, poi quelli scritti dall'AI
void load_exercises(std::vector<HistoryItem>& out, int order, bool only_core) {
    bool by_source = order == 2;
    std::map<std::string, std::vector<json>> tries;
    for (const char* kind : {kHistoryRooms, kHistoryExams})
        for (const auto& e : load_history(app->world.dir, kind)) {
            const json& d = e.data;
            if (d.value("final", false)) continue;
            std::string id = d.value("id", std::string());
            std::string where = d.value("master", false) ? "Test del Padrone"
                              : id.rfind("sessione_", 0) == 0 ? "Esercitati"
                              : d.value("boss", false) ? "boss del piano " + std::to_string(d.value("floor", 1))
                                                         : "piano " + std::to_string(d.value("floor", 1)) + (d.value("lives", false) ? ", a vite" : "");
            for (const auto& x : d.value("exercises", json::array()))
                tries[x.value("id", std::string())].push_back({{"t", e.t}, {"x", x}, {"seed", d.value("seed", uint64_t(0))}, {"room", id}, {"where", where}});
        }
    std::map<std::string, int> topic_index;
    for (size_t i = 0; i < app->world.topics.size(); ++i) topic_index[app->world.topics[i].id] = int(i);
    std::vector<std::pair<std::string, HistoryItem>> keyed;
    for (const auto& ex : app->world.exercises) {
        if (only_core && !ex.core) continue;
        HistoryItem it;
        it.section = ex.core ? 0 : ex.generated ? 2 : 1;
        it.title = ex.label.empty() ? "Esercizio" : ex.label;
        std::string source = exercise_source(ex), topic = exercise_topic(app->world, ex);
        const Topic* tp = app->world.topic(topic);
        std::string topic_title = tp ? ui::plain_math(tp->title) : "Senza argomento";
        it.group = by_source ? source : topic_title;
        it.subtitle = by_source ? topic_title : source;
        auto& list = tries[ex.id];
        std::sort(list.begin(), list.end(), [](const json& a, const json& b) { return a.value("t", 0.0) > b.value("t", 0.0); });
        it.data = {{"id", ex.id}, {"attempts", list}};
        auto p = app->progress.exercises.find(ex.id);
        if (p != app->progress.exercises.end()) {
            it.status = p->second ? "GIUSTO" : "SBAGLIATO";
            it.status_color = p->second ? col::green : col::red;
            if (!list.empty()) it.t = list.front().value("t", 0.0), it.subtitle += ", " + when(it.t);
        } else {
            bool read = app->progress.exercises_read.count(ex.id) > 0; // letto con la soluzione: non è un esito
            it.status = read ? "LETTO" : "MAI FATTO";
            it.status_color = read ? col::blue : col::dim;
        }
        it.path = "ex:" + ex.id;
        char group[16];
        std::snprintf(group, sizeof group, "%04d", tp ? topic_index[topic] : 9999);
        std::string key = (by_source ? source_order(source) : std::string(group)) + "|" + std::to_string(it.section) + "|" + source_order(source) + "|" + source_order(it.title);
        if (order == 0) { // per data: per giornata dell'ultimo tentativo, dal più recente; i mai fatti in fondo per argomento
            char t[32];
            std::snprintf(t, sizeof t, "%020.3f", 1e12 - it.t);
            it.group = list.empty() ? "Mai fatti" : day_label(it.t);
            key = (list.empty() ? "1" : day_key(it.t)) + "|" + std::string(t) + "|" + key;
        }
        keyed.emplace_back(key, std::move(it));
    }
    std::stable_sort(keyed.begin(), keyed.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (auto& [k, it] : keyed) out.push_back(std::move(it));
}

// La teoria: stanze delle run e sessioni di studio, dalla più recente
void load_theory(std::vector<HistoryItem>& out) {
    std::vector<HistoryItem> all;
    load_rooms(all, kHistoryRooms);
    for (auto& it : all) {
        const json& d = it.data;
        if (d.value("kind", std::string()) != kCardTheory) continue;
        double est = d.value("est_minutes", 0.0);
        if (est <= 0) est = d.value("est_raw", 0.0) * (d.value("speed_before", 0.0) > 0 ? d.value("speed_before", 0.0) : 1.0);
        double real = d.value("seconds", 0.0) / 60;
        if (d.value("review", false)) { // Ripassa teoria
            it.status = "RIPASSO";
            it.status_color = col::dim;
        } else if (est > 0) {
            int diff = int(std::lround((real / est - 1) * 100));
            it.status = (diff > 0 ? "+" : "") + std::to_string(diff) + "%";
            it.status_color = diff > 5 ? col::orange : diff < -5 ? col::green : col::dim;
        }
        out.push_back(std::move(it));
    }
}

// La fonte di una pagina: il nome del file nella libreria
std::string page_source(const std::string& source) {
    for (const auto& l : app->world.library)
        if (l.path == source) return library_label(l);
    return fs::path(source).stem().string();
}

// Argomento e fonte di una stanza o di un esame: quelli del suo argomento (Padrone, sessioni, ripassi), delle sue pagine
// o della maggior parte dei suoi esercizi; le prove finali sono su tutto
void group_room(HistoryItem& it, int order) {
    const json& d = it.data;
    std::map<std::string, int> topic_score;
    std::map<std::string, std::string> topic_name;
    std::map<std::string, int> sources;
    std::string topic = d.value("topic", std::string());
    if (it.pending || d.value("final", false)) {
        it.group = order == 1 ? "Tutti gli argomenti" : "Prova scritta per l'esame";
        it.group_key = "~";
        return;
    }
    if (d.value("kind", std::string()) == kCardTheory) {
        double best = -1;
        if (topic.empty())
            for (const auto& [t, share] : d.value("topics", std::map<std::string, double>{}))
                if (share > best) best = share, topic = t;
        int from = d.value("from_page", 0);
        if (from >= 0 && from < int(app->world.pages.size())) {
            sources[page_source(app->world.pages[size_t(from)].source)]++;
            if (topic.empty()) topic = app->world.pages[size_t(from)].topic;
        }
    } else {
        for (const auto& x : d.value("exercises", json::array()))
            if (const Exercise* e = app->world.exercise(x.value("id", std::string()))) {
                topic_score[exercise_topic(app->world, *e)]++;
                sources[exercise_source(*e)]++;
            }
        if (topic.empty() && !topic_score.empty())
            topic = std::max_element(topic_score.begin(), topic_score.end(), [](const auto& a, const auto& b) { return a.second < b.second; })->first;
    }
    if (order == 1) {
        const Topic* tp = app->world.topic(topic);
        it.group = tp ? ui::plain_math(tp->title) : "Senza argomento";
        int index = 9999;
        for (size_t i = 0; i < app->world.topics.size(); ++i)
            if (app->world.topics[i].id == topic) index = int(i);
        char k[16];
        std::snprintf(k, sizeof k, "%04d", index);
        it.group_key = k;
    } else {
        std::string source = sources.empty() ? std::string("Senza fonte")
                                             : std::max_element(sources.begin(), sources.end(), [](const auto& a, const auto& b) { return a.second < b.second; })->first;
        it.group = source;
        it.group_key = source_order(source);
    }
}

// Per data: per giornata; per argomento o per fonte: i gruppi nel loro ordine. In ogni gruppo dal più recente
void order_rooms(std::vector<HistoryItem>& items, int order) {
    for (auto& it : items) {
        if (order != 0) group_room(it, order);
        else if (it.pending) it.group = "Da fare", it.group_key = "";
        else it.group = day_label(it.t), it.group_key = day_key(it.t);
    }
    std::stable_sort(items.begin(), items.end(), [](const HistoryItem& a, const HistoryItem& b) {
        if (a.group_key != b.group_key) return a.group_key < b.group_key;
        if (a.group != b.group) return a.group < b.group;
        return a.pending != b.pending ? a.pending : a.t > b.t;
    });
}

void load_items() {
    HistoryState& h = hs();
    for (auto& v : h.items) v.clear();
    load_theory(h.items[kListTheory]);
    order_rooms(h.items[kListTheory], h.order);
    load_exercises(h.items[kListExercises], h.order, h.only_core);
    // La prova finale già scritta e non ancora fatta, prima degli esami fatti
    if (auto fb = ai::load_final_boss(app->world.dir)) {
        HistoryItem it;
        it.pending = true;
        it.path = fb->dir;
        it.title = "Prova del Demiurgo: pronta";
        it.subtitle = std::to_string(fb->labels.size()) + " esercizi, " + std::to_string(int(fb->minutes)) + " min";
        it.status = "DA FARE";
        it.status_color = col::orange;
        it.data = {{"title", fb->title}, {"labels", fb->labels}, {"points", fb->points}, {"minutes", fb->minutes}};
        h.items[kListExams].push_back(std::move(it));
    }
    load_rooms(h.items[kListExams], kHistoryExams);
    // Gli esami divisi: boss di fine piano, l'Enigmista (fine run e fine partita rapida), il Demiurgo (la sfida), il Padrone
    for (const HistoryItem& it : h.items[kListExams]) {
        const json& d = it.data;
        bool demi = it.pending || d.value("final", false);
        bool enig = !demi && enigmista_record(d);
        bool padrone = d.value("master", false);
        h.items[padrone ? kListExamsPadrone : demi ? kListExamsDemiurge : enig ? kListExamsEnigmista : kListExamsBoss].push_back(it);
    }
    for (int k = kListExamsBoss; k <= kListExamsDemiurge; ++k) order_rooms(h.items[k], h.order);
    // Per data, la prima giornata di ogni scheda è aperta
    if (h.order == 0)
        for (const auto& list : h.items)
            if (!list.empty() && !list.front().group.empty()) h.open_groups.insert(list.front().group);
    h.dirty = false;
}

// Elimina una stanza (tutta, con i suoi progressi): va nel cestino di Gestisci run
void trash_room(uint64_t seed, const std::string& id) {
    trash_rooms(app->log_path, app->world, app->progress, app->profile, seed, {id}, now_s());
    refresh_inflation();
    save_all();
    hs().dirty = true;
    show_toast("Nel cestino di Gestisci run, con i suoi progressi", 4);
}

void remove_item(const HistoryItem& it) {
    std::error_code ec;
    if (it.pending) { // la prova pronta: la prossima evocazione ne scrive una nuova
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
    show_toast(it.pending ? "Prova tolta" : "Nel cestino di Gestisci run, con i suoi progressi", 4);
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
    if (!x.value("example", false))
        verdict(!met ? "NON INCONTRATO" : ok ? "GIUSTO" : "SBAGLIATO", !met ? col::dim : ok ? col::green : col::red, px + ui::measure(head, 19, true).x + 14, y);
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
            ui::text(points_text(x.value("points", 0.0)) + " punti", px, y, 16, col::dim);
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
            std::string pts = i < points.size() ? "  (" + points_text(points[i].get<double>()) + " punti)" : "";
            ui::text(std::to_string(i + 1) + ". " + labels[i].get<std::string>() + pts, x, y, 17, col::text);
            y += 26;
        }
        y += 10;
        if (btn({x, y, 200, 40}, "APRI LA PROVA", true, col::blue, 16)) proc::open_with_system((fs::path(it.path) / "prova.pdf").string());
        return y + 60;
    }
    std::string info = "Durata " + minutes(d.value("seconds", 0.0));
    if (!d.value("final", false) && d.value("hidden_seconds", 0.0) > 0 && !d.value("lives", false))
        info += (enigmista_record(d) ? ", tempo della prova " : ", tempo da battere ") + minutes(d.value("hidden_seconds", 0.0));
    if (d.value("hardcore", false)) info += ", hardcore";
    ui::text(info, x, y, 16, col::dim);
    y += 28;
    if (enigmista_record(d)) { // l'Enigmista: il voto
        double g = d.value("grade", 0.0);
        ui::text("Voto " + ui::fmt_num(g, 0) + "/30" + (g >= kPassGrade ? "" : ": bocciato, niente premi"), x, y, 19,
                 g >= kPassGrade ? col::gold : col::orange, true);
        y += 32;
    }
    if (d.value("final", false)) {
        char g[96];
        std::snprintf(g, sizeof g, "Voto %.1f/30 (obiettivo %d), corretta %s", d.value("grade", 0.0), d.value("target", 0),
                      d.value("graded_by", "") == "studente" ? "da te" : "dal Demiurgo");
        ui::text(g, x, y, 19, col::gold, true);
        y += 32;
        std::string fb = d.value("feedback", "");
        if (!fb.empty()) y += ui::rich_text(fb, x, y, w, 16, col::text) + 12;
        bool any = false;
        for (const char* f : {"prova.pdf", "soluzioni.pdf"}) {
            std::string p = history_attachment(it.entry, f);
            // Una prova reale è nella libreria, testo e soluzioni in un file solo
            if (std::string real = d.value("real_exam", std::string()); !real.empty() && std::string(f) == "prova.pdf") p = app->world.resolve(real);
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

// Una stanza di teoria o una sessione: il tempo rispetto alla stima, le velocità prima e dopo, quanto conta
float draw_theory_card(const HistoryItem& it, float x, float y, float w) {
    const json& d = it.data;
    auto row = [&](const std::string& k, const std::string& v, Color c = col::text) {
        ui::text(k, x, y, 17, col::dim);
        ui::text(v, x + 300, y, 17, c, true);
        y += 30;
    };
    double est = d.value("est_minutes", 0.0), before = d.value("speed_before", 0.0), after = d.value("speed_after", 0.0);
    if (est <= 0) est = d.value("est_raw", 0.0) * (before > 0 ? before : 1.0);
    double real = d.value("seconds", 0.0) / 60;
    bool review = d.value("review", false);
    row("Pagine", std::to_string(d.value("from_page", 0) + 1) + "-" + std::to_string(d.value("to_page", 0)) +
                      (review ? "  (ripasso)" : "  (" + std::to_string(d.value("pages", json::array()).size()) + " lette)"));
    row("Tempo reale", ui::fmt_time(real * 60));
    if (est > 0) {
        int diff = int(std::lround((real / est - 1) * 100));
        row("Tempo stimato", ui::fmt_duration(est) + "   (" + (diff > 0 ? "+" : "") + std::to_string(diff) + "%)", diff > 5 ? col::orange : diff < -5 ? col::green : col::text);
    }
    if (d.value("distraction", -1) >= 0) row("Distrazione", ui::fmt_num(d.value("distraction", 0) / 2.0, 1) + " pallini su 5");
    row("Velocità per la stima", before > 0 ? ui::fmt_num(before, 2) : "non salvata (stanza di prima)");
    row("Velocità dopo", after > 0 ? ui::fmt_num(after, 2) : "non salvata (stanza di prima)",
        after > 0 && before > 0 ? (after > before + 0.005 ? col::orange : after < before - 0.005 ? col::green : col::text) : col::text);
    if (d.contains("score")) row("Score", ui::fmt_num(d.value("score", 0.0), 1));
    y += 6;
    ui::text("Conta per le velocità", x, y + 4, 17, col::dim);
    double weight = d.value("weight", 1.0);
    if (rate_switch(x + 300, y, weight, true)) {
        set_card_weight(app->world, app->progress, d.value("id", std::string()), weight);
        refresh_inflation();
        save_all();
        hs().dirty = true;
    }
    y += 44;
    if (review) y += ui::text_wrapped("Un ripasso non misura la velocità di lettura, se non lo si mette su CONTA.", x, y, w, 15, col::dim, 2) + 6;
    return y;
}

// Un esercizio del world: i suoi tentativi, uno si sceglie e si vede con le risposte date, e la sua stanza si elimina
float draw_exercise_item(HistoryState& h, const HistoryItem& it, float x, float y, float w, double now) {
    const json& tries = it.data.value("attempts", json::array());
    if (tries.empty()) {
        ui::text("Mai fatto in una stanza", x, y, 16, col::dim);
        y += 34;
        if (auto p = app->progress.exercises.find(it.data.value("id", std::string())); p != app->progress.exercises.end())
            y += ui::text_wrapped("L'esito viene da Monitoraggio > Progressi.", x, y - 6, w, 15, col::dim, 1) + 10;
        return draw_room_exercise({{"id", it.data.value("id", std::string())}, {"example", true}}, size_t(-1), it, x, y, w);
    }
    h.attempt = std::clamp(h.attempt, 0, int(tries.size()) - 1);
    ui::text(tries.size() == 1 ? "1 TENTATIVO" : std::to_string(tries.size()) + " TENTATIVI", x, y, 16, col::gold, true);
    y += 28;
    for (size_t k = 0; k < tries.size(); ++k) {
        const json& a = tries[k];
        bool ok = a["x"].value("ok", false), sel = int(k) == h.attempt;
        Rectangle row{x, y, w - 220, 34};
        bool hover = ui::input_enabled() && ui::mouse_in_clip() && CheckCollisionPointRec(GetMousePosition(), row);
        if (sel || hover) DrawRectangleRounded(row, 0.3f, 6, sel ? col::panel_hi : Fade(col::panel_hi, 0.5f));
        ui::text(when(a.value("t", 0.0)), x + 10, y + 8, 16, col::text, sel);
        ui::text(a.value("where", std::string()), x + 190, y + 8, 15, col::dim);
        ui::text_right(ok ? "GIUSTO" : "SBAGLIATO", x + w - 230, y + 8, 15, ok ? col::green : col::red, true);
        if (hover) {
            ui::set_cursor(MOUSE_CURSOR_POINTING_HAND);
            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) h.attempt = int(k);
        }
        // La stanza di questo tentativo, tutta: della run in corso non si elimina niente
        uint64_t seed = a.value("seed", uint64_t(0));
        std::string room = a.value("room", std::string()), key = "room:" + room;
        bool live = seed && app->has_run && run_active() && app->game.run.seed == seed;
        bool confirming = h.confirm == key && now < h.confirm_until;
        if (!room.empty() && btn({x + w - 210, y + 2, 210, 30}, confirming ? "SICURO? ELIMINA" : "ELIMINA LA STANZA", !live, confirming ? col::red : col::panel_hi, 13)) {
            if (confirming) {
                trash_room(seed, room);
                h.confirm.clear();
                return y;
            }
            h.confirm = key;
            h.confirm_until = now + 4;
        }
        y += 38;
    }
    y += 12;
    return draw_room_exercise(tries[size_t(h.attempt)]["x"], size_t(-1), it, x, y, w);
}

} // namespace

// Un esercizio mostrato con la soluzione, senza esito (Completa ora)
float draw_example_exercise(const std::string& id, float x, float y, float w) {
    static const HistoryItem none = [] {
        HistoryItem it;
        it.data = json::object();
        return it;
    }();
    return draw_room_exercise({{"id", id}, {"example", true}}, size_t(-1), none, x, y, w);
}

static int list_of(const HistoryState& h) {
    return h.tab == HistoryTab::Theory ? kListTheory : h.tab == HistoryTab::Exercises ? kListExercises : kListExamsBoss + h.exam_kind;
}

// Le schede in alto: TEORIA, ESERCIZI (solo il set essenziale) ed ESAMI (BOSS, PADRONE, ENIGMISTA, DEMIURGO); a destra
// l'ordine, uguale per tutte: per data, per argomento, per fonte
static void draw_history_tabs(HistoryState& h) {
    const char* names[3] = {"TEORIA", "ESERCIZI", "ESAMI"};
    const int lists[3] = {kListTheory, kListExercises, kListExams};
    float tx = 40;
    for (int i = 0; i < 3; ++i) {
        std::string label = std::string(names[i]) + "  " + std::to_string(h.items[lists[i]].size());
        float tw = ui::measure(label, 17, true).x + 40;
        if (btn({tx, 130, tw, 44}, label, true, h.tab == HistoryTab(i) ? col::purple : col::panel_hi, 17) && h.tab != HistoryTab(i))
            h.tab = HistoryTab(i), h.selected = -1, h.list_scroll = h.detail_scroll = 0, h.confirm.clear();
        tx += tw + 10;
    }
    float kx = tx + 20;
    // In ogni scheda: per data, per argomento o per fonte, a destra
    const char* orders[3] = {"PER DATA", "PER ARGOMENTO", "PER FONTE"};
    float ox = app_width() - 40;
    for (int o = 2; o >= 0; --o) {
        float ow = ui::measure(orders[o], 15, true).x + 32;
        ox -= ow;
        if (btn({ox, 130, ow, 44}, orders[o], true, h.order == o ? col::blue : col::panel_hi, 15) && h.order != o)
            h.order = o, h.dirty = true, h.selected = -1, h.list_scroll = h.detail_scroll = 0;
        ox -= 10;
    }
    if (h.tab == HistoryTab::Exercises) {
        if (btn({kx, 130, 210, 44}, "SOLO SET ESSENZIALE", true, h.only_core ? col::blue : col::panel_hi, 15))
            h.only_core = !h.only_core, h.dirty = true, h.selected = -1, h.list_scroll = h.detail_scroll = 0;
    }
    if (h.tab == HistoryTab::Exams) {
        const char* kinds[4] = {"BOSS", "PADRONE", "ENIGMISTA", "DEMIURGO"};
        Color kc[4] = {col::blue, col::orange, col::green, col::gold};
        for (int k = 0; k < 4; ++k) {
            std::string label = std::string(kinds[k]) + "  " + std::to_string(h.items[kListExamsBoss + k].size());
            float kw = ui::measure(label, 15, true).x + 36;
            if (btn({kx, 130, kw, 44}, label, true, h.exam_kind == k ? kc[k] : col::panel_hi, 15) && h.exam_kind != k)
                h.exam_kind = k, h.selected = -1, h.list_scroll = h.detail_scroll = 0, h.confirm.clear();
            kx += kw + 10;
        }
    }
}

// La testata di un gruppo: con quanti e, per gli esercizi, quanti giusti
static void draw_group_header(HistoryState& h, const std::string& group, int n, int ok, Rectangle hr, bool over_list) {
    std::string count = ok < 0 ? std::to_string(n) : std::to_string(ok) + "/" + std::to_string(n);
    fold_header(h.open_groups, group, count, ok == n ? col::green : col::dim, hr, over_list);
}

// L'elenco a sinistra: le voci della scheda; gli esercizi raggruppati, con i non essenziali sbiaditi in fondo e sotto
// quelli scritti dall'AI
static void draw_history_list(HistoryState& h, const std::vector<HistoryItem>& items, bool grouped, Rectangle list) {
    std::map<std::string, std::pair<int, int>> tally; // per gruppo: quanti e quanti giusti (solo per gli esercizi)
    bool exercises = h.tab == HistoryTab::Exercises;
    if (grouped)
        for (const auto& it : items) tally[it.group].first++, tally[it.group].second += it.status == "GIUSTO";
    if (!exercises)
        for (auto& [g, t] : tally) t.second = -1;

    ui::panel(list);
    bool over_list = ui::input_enabled() && CheckCollisionPointRec(GetMousePosition(), list);
    if (over_list) h.list_scroll -= GetMouseWheelMove() * 50;
    h.list_scroll = std::clamp(h.list_scroll, 0.f, std::max(0.f, h.list_h - list.height + 20));
    ui::clip_begin(int(list.x), int(list.y + 2), int(list.width), int(list.height - 4));
    float y = list.y + 12 - h.list_scroll, y0 = y, lx = list.x + 12, lw = list.width - 24;
    if (items.empty()) {
        const char* empty[3] = {"Nessuna stanza di teoria ancora.", "Nessun esercizio.", ""};
        const char* empty_exam[4] = {"Nessun boss di fine piano ancora.",
                                     "Nessun Test del Padrone ancora: si affronta dal pannello di un argomento.",
                                     "Nessuna prova dell'Enigmista ancora: lo si incontra alla fine delle run da due piani in su e alla fine della partita rapida.",
                                     "Nessuna sfida al Demiurgo ancora: si sblocca dal dettaglio del world."};
        y += ui::text_wrapped(h.tab == HistoryTab::Exams ? empty_exam[h.exam_kind] : empty[int(h.tab)], lx, y + 8, lw, 16, col::dim, 4) + 16;
    }
    std::string group;
    int section = -1;
    for (size_t i = 0; i < items.size(); ++i) {
        const HistoryItem& it = items[i];
        if (grouped && it.group != group) {
            group = it.group;
            section = 0;
            draw_group_header(h, group, tally[group].first, tally[group].second, {lx, y, lw, 40}, over_list);
            y += 46;
        }
        if (grouped && !h.open_groups.count(it.group)) continue; // gruppo chiuso
        if (grouped && exercises && h.order != 0 && it.section != section) {
            section = it.section;
            if (section > 0) {
                ui::text(section == 1 ? "Fuori dal set essenziale" : "Scritti dall'AI", lx + 6, y + 2, 14, col::dim, true);
                y += 24;
            }
        }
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
        float alpha = grouped && it.section > 0 && !sel ? 0.55f : 1.f;
        DrawRectangleRounded(row, 0.2f, 6, sel ? col::panel_hi : hover ? Fade(col::panel_hi, 0.6f) : Fade(col::bg, 0.5f));
        if (sel) DrawRectangleRounded({row.x, row.y + 8, 4, row.height - 16}, 1, 4, col::purple);
        float sw = ui::measure(it.status, 15, true).x + 20;
        ui::text(ui::ellipsize(it.title, lw - sw - 30, 17, true), row.x + 14, row.y + 8, 17, Fade(col::text, alpha), true);
        ui::text(ui::ellipsize(it.subtitle, lw - sw - 30, 14), row.x + 14, row.y + 32, 14, Fade(col::dim, alpha));
        DrawRectangleRounded({row.x + row.width - sw - 10, row.y + 16, sw, 26}, 0.4f, 6, Fade(it.status_color, 0.2f * alpha));
        ui::text(it.status, row.x + row.width - sw, row.y + 21, 15, Fade(it.status_color, alpha), true);
        if (hover) {
            ui::set_cursor(MOUSE_CURSOR_POINTING_HAND);
            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && !sel) h.selected = int(i), h.attempt = 0, h.detail_scroll = 0, h.confirm.clear();
        }
        y += 66;
    }
    h.list_h = y - y0 + 12;
    ui::clip_end();
    ui::scrollbar({list.x + list.width - 9, list.y + 6, 5, list.height - 12}, h.list_scroll, h.list_h, list.height - 20);
}

// Il dettaglio a destra: la voce scelta sui fogli, con APRI TUTTE ed ELIMINA (a doppio clic: va nel cestino)
static void draw_history_detail(HistoryState& h, const HistoryItem& it, Rectangle det, double now) {
    float dx = det.x + 24, dw = det.width - 48 - 14;
    bool exercise = h.tab == HistoryTab::Exercises, theory = h.tab == HistoryTab::Theory;
    ui::rich_text(it.title, dx, det.y + 16, dw - 450, 20, col::gold, 1);
    ui::text(ui::ellipsize(it.subtitle, dw - 450, 15), dx, det.y + 46, 15, col::dim);
    if (exercise) {
        fold_all_button({det.x + det.width - 190, det.y + 16, 170, 42});
    } else {
        bool confirming = h.confirm == it.path && now < h.confirm_until;
        // Della run in corso non si elimina niente
        // (la prova pronta non ha una scheda: i suoi dati sono vuoti, e value() su un json vuoto lancia un'eccezione)
        uint64_t seed = it.entry.data.is_object() ? it.entry.data.value("seed", uint64_t(0)) : 0;
        bool live = seed && app->has_run && run_active() && seed == app->game.run.seed;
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
        if (confirming) ui::text_right("va nel cestino di Gestisci run, con i suoi progressi", del.x + del.width, del.y + 48, 13, col::red);
        if (!it.pending && !theory) fold_all_button({del.x - 180, del.y, 170, 42}); // le soluzioni: tutte aperte o tutte chiuse
    }
    DrawLineEx({det.x + 12, det.y + 78}, {det.x + det.width - 12, det.y + 78}, 1, col::line);

    // Il corpo scorre con la rotella
    Rectangle body{det.x, det.y + 80, det.width, det.height - 82};
    if (ui::input_enabled() && CheckCollisionPointRec(GetMousePosition(), body)) h.detail_scroll -= GetMouseWheelMove() * 60;
    h.detail_scroll = std::clamp(h.detail_scroll, 0.f, std::max(0.f, h.detail_h - body.height + 30));
    ui::clip_begin(int(body.x), int(body.y), int(body.width), int(body.height));
    float by = body.y + 16 - h.detail_scroll, b0 = by;
    if (exercise) by = draw_exercise_item(h, it, dx, by, dw, now);
    else if (theory) by = draw_theory_card(it, dx, by, dw);
    else by = draw_room(it, dx, by, dw);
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
    // Un esercizio cliccato in una stanza o in un esame: si apre negli esercizi, con il suo gruppo aperto
    if (!h.reveal.empty()) {
        h.tab = HistoryTab::Exercises, h.detail_scroll = 0, h.attempt = 0, h.confirm.clear();
        const Exercise* e = app->world.exercise(h.reveal);
        if (h.only_core && e && !e->core) h.only_core = false, load_items();
        for (size_t i = 0; i < h.items[kListExercises].size(); ++i)
            if (h.items[kListExercises][i].path == "ex:" + h.reveal) {
                h.selected = int(i);
                h.open_groups.insert(h.items[kListExercises][i].group);
                h.scroll_to_selected = true;
            }
        h.reveal.clear();
    }
    draw_history_tabs(h);
    if (h.dirty) load_items();
    bool grouped = true; // per giornata, per argomento o per fonte
    std::vector<HistoryItem>& items = h.items[list_of(h)];
    if (h.selected >= int(items.size())) h.selected = -1;
    if (h.selected < 0 && !items.empty() && !grouped) h.selected = 0;

    Rectangle list{40, 190, std::min(460.f, W * 0.34f), H - 230};
    draw_history_list(h, items, grouped, list);
    Rectangle det{list.x + list.width + 20, 190, W - list.width - 100, H - 230};
    ui::panel(det, Color{30, 23, 25, 255});
    if (h.selected < 0) {
        if (grouped) ui::text_wrapped(h.tab == HistoryTab::Exercises ? "Apri un gruppo e scegli un esercizio: si vede con i suoi tentativi." : "Apri un gruppo e scegli una voce.", det.x + 24, det.y + 24, det.width - 48, 16, col::dim, 3);
        return;
    }
    draw_history_detail(h, items[size_t(h.selected)], det, now);
}

} // namespace sapp
