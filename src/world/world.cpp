// Caricamento del world e velocità personali (lettura, esercizi, autocorrezione): vedi world.hpp.
#include "world/world.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <stdexcept>

#include <nlohmann/json.hpp>

namespace fs = std::filesystem;
using nlohmann::json;

namespace st {

const Topic* World::topic(const std::string& id) const {
    for (const auto& t : topics)
        if (t.id == id) return &t;
    return nullptr;
}

const Exercise* World::exercise(const std::string& id) const {
    for (const auto& e : exercises)
        if (e.id == id) return &e;
    return nullptr;
}

std::string World::resolve(const std::string& source) const {
    if (source.empty()) return "";
    fs::path p = fs::path(dir) / source;
    return fs::exists(p) ? p.string() : "";
}

World load_world(const std::string& dir) {
    std::ifstream in(fs::path(dir) / "world.json");
    if (!in) throw std::runtime_error("world.json non trovato in " + dir);
    json j = json::parse(in);

    World w;
    w.dir = dir;
    w.name = j.value("name", fs::path(dir).filename().string());
    if (j.contains("exam")) {
        const auto& e = j["exam"];
        w.exam.date = e.value("date", "");
        w.exam.cfu = e.value("cfu", 0);
        w.exam.target_grade = e.value("target_grade", 0);
        w.exam.type = e.value("type", "");
    }
    for (const auto& t : j.value("topics", json::array())) {
        Topic topic;
        topic.id = t.at("id").get<std::string>();
        topic.title = t.value("title", topic.id);
        topic.requires_ = t.value("requires", std::vector<std::string>{});
        w.topics.push_back(topic);
    }
    for (const auto& p : j.value("pages", json::array())) {
        Page page;
        page.source = p.value("source", "");
        page.page = p.at("page").get<int>();
        page.topic = p.value("topic", "");
        page.difficulty = std::clamp(p.value("difficulty", 3), 1, 5);
        page.est_minutes = p.value("est_minutes", 5.0);
        page.capabilities = p.value("capabilities", std::vector<std::string>{});
        page.summary = p.value("summary", "");
        w.pages.push_back(page);
    }
    for (const auto& c : j.value("capabilities", json::array()))
        w.capabilities.push_back({c.value("id", ""), c.value("topic", ""), c.value("text", "")});
    for (const auto& x : j.value("exercises", json::array())) {
        Exercise e;
        e.id = x.value("id", "");
        e.source = x.value("source", "");
        e.page = x.value("page", 0);
        e.end_page = x.value("end_page", e.page);
        e.label = x.value("label", "");
        e.kind = x.value("kind", "esercizio");
        e.statement = x.value("statement", "");
        e.requires_ = x.value("requires", std::vector<std::string>{});
        e.capabilities = x.value("capabilities", std::vector<std::string>{});
        e.difficulty = std::clamp(x.value("difficulty", 3), 1, 5);
        e.est_minutes = x.value("est_minutes", 10.0);
        e.generated = x.value("generated", false);
        e.crafted = x.value("crafted", false);
        e.core = x.value("core", false);
        if (x.contains("ui")) {
            const auto& ui = x["ui"];
            e.intro = ui.value("intro", -1);
            e.items_tex = ui.value("tex", "");
            e.faithful = ui.value("faithful", false);
            e.solutions_tex = ui.value("solutions_tex", "");
            for (const auto& p : ui.value("parts", json::array()))
                e.parts.push_back({p.value("type", "open") == "vf", p.value("answer", false), p.value("q", -1), p.value("s", -1),
                                   p.value("generated", false)});
            if (ui.contains("figure")) {
                e.figure_page = ui["figure"].value("page", 0);
                auto bb = ui["figure"].value("bbox", std::vector<float>{});
                for (size_t k = 0; k < 4 && k < bb.size(); ++k) e.figure_bbox[k] = bb[k];
                e.figure_desc = ui["figure"].value("description", "");
            }
        }
        if (x.contains("solution")) {
            e.solution_source = x["solution"].value("source", "");
            e.solution_page = x["solution"].value("page", 0);
            e.solution_end_page = x["solution"].value("end_page", 0);
        }
        w.exercises.push_back(e);
    }
    for (const auto& l : j.value("library", json::array())) {
        if (l.value("excluded", false) || !l.contains("path")) continue;
        w.library.push_back({l.value("path", ""), l.value("title", ""), l.value("role", "altro"), l.value("original", ""), l.value("label", "")});
    }
    w.report = j.value("report", "");
    // I world costruiti prima indicano i PDF compilati (items/testi.pdf): il sorgente è accanto
    auto tex = [&](const char* key, const char* old) {
        std::string v = j.value(key, "");
        if (v.empty()) v = j.value(old, "");
        if (v.size() > 4 && v.compare(v.size() - 4, 4, ".pdf") == 0) v.replace(v.size() - 4, 4, ".tex");
        return v;
    };
    w.items_tex = tex("items_tex", "items_pdf");
    w.solutions_tex = tex("solutions_tex", "solutions_pdf");
    w.quick = j.value("quick", false);
    w.by_demiurge = j.value("built_by", "") == "demiurge";
    // Intervalli di pagine con le stesse caratteristiche: { "source", "from", "to", "topic", "difficulty", "est_minutes" }
    for (const auto& r : j.value("page_ranges", json::array())) {
        int from = r.at("from").get<int>(), to = r.at("to").get<int>();
        for (int n = from; n <= to; ++n) {
            Page page;
            page.source = r.value("source", "");
            page.page = n;
            page.topic = r.value("topic", "");
            page.difficulty = std::clamp(r.value("difficulty", 3), 1, 5);
            page.est_minutes = r.value("est_minutes", 5.0);
            w.pages.push_back(page);
        }
    }
    if (w.pages.empty() && w.exercises.empty()) throw std::runtime_error("il world " + w.name + " è vuoto");
    return w;
}

double exercise_correction_minutes(const Exercise& e) {
    if (!e.transcribed()) return 12; // PDF delle soluzioni da leggere e capire
    double m = 0;
    for (const auto& part : e.parts) m += part.vf ? 5 : 8;
    return std::max(5.0, m);
}

namespace {

constexpr size_t kTheorySamples = 30;   // stanze tenute
constexpr double kRecency = 0.75;       // ogni stanza più vecchia pesa il 75% della successiva
constexpr double kTopicPrior = 1.0;     // "stanze" di fiducia nella velocità generale, per il fattore di un argomento

// Peso di un campione: più recente pesa di più, e una stanza brevissima conta meno
double sample_weight(const WorldProgress& p, size_t i) {
    double age = double(p.theory_samples.size() - 1 - i);
    return std::pow(kRecency, age) * std::clamp(p.theory_samples[i].minutes / 20.0, 0.25, 1.5) * p.theory_samples[i].weight;
}

double general_speed(const WorldProgress& p) {
    if (p.theory_samples.empty()) {
        // Salvataggi di prima: la media delle vecchie velocità per difficoltà, pesata sui minuti letti
        double minutes = 0, weighted = 0;
        for (size_t k = 0; k < 5; ++k) minutes += p.speed_minutes[k], weighted += p.speed_minutes[k] * p.speed[k];
        return minutes > 0 ? weighted / minutes : 1.0;
    }
    double sum = 0, weights = 0;
    for (size_t i = 0; i < p.theory_samples.size(); ++i) {
        double w = sample_weight(p, i);
        sum += w * std::log(p.theory_samples[i].ratio);
        weights += w;
    }
    return weights > 0 ? std::exp(sum / weights) : 1.0; // tutte le stanze escluse: niente da misurare
}

} // namespace

double theory_speed(const WorldProgress& p, const std::string& topic) {
    double g = general_speed(p);
    if (topic.empty()) return g;
    double sum = 0, weights = 0;
    for (size_t i = 0; i < p.theory_samples.size(); ++i) {
        auto it = p.theory_samples[i].topics.find(topic);
        if (it == p.theory_samples[i].topics.end()) continue;
        double w = sample_weight(p, i) * it->second;
        sum += w * std::log(p.theory_samples[i].ratio / g);
        weights += w;
    }
    return g * std::exp(sum / (weights + kTopicPrior));
}

double adjusted_minutes(const World& w, const WorldProgress& p, int from, int to) {
    double sum = 0;
    std::map<std::string, double> speed; // per argomento, calcolata una volta
    for (int i = std::max(0, from); i < to && i < int(w.pages.size()); ++i) {
        const Page& pg = w.pages[size_t(i)];
        auto it = speed.find(pg.topic);
        if (it == speed.end()) it = speed.emplace(pg.topic, theory_speed(p, pg.topic)).first;
        sum += pg.est_minutes * it->second;
    }
    return sum;
}

void update_speed(const World& w, WorldProgress& p, int from, int to, double actual_minutes, double weight, const std::string& room) {
    double raw = 0;
    TheorySample s;
    for (int i = std::max(0, from); i < to && i < int(w.pages.size()); ++i) {
        raw += w.pages[size_t(i)].est_minutes;
        s.topics[w.pages[size_t(i)].topic] += w.pages[size_t(i)].est_minutes;
    }
    if (raw <= 0 || actual_minutes <= 0) return;
    for (auto& [t, m] : s.topics) m /= raw;
    s.ratio = std::clamp(actual_minutes / raw, 0.25, 4.0);
    s.minutes = actual_minutes;
    s.weight = std::clamp(weight, 0.0, 1.0);
    s.room = room;
    // Una stanza esclusa resta solo finché è l'ultima (dal riepilogo si può ancora farla contare): poi non serve più
    p.theory_samples.erase(std::remove_if(p.theory_samples.begin(), p.theory_samples.end(), [](const TheorySample& t) { return t.weight <= 0; }),
                           p.theory_samples.end());
    p.theory_samples.push_back(s);
    if (p.theory_samples.size() > kTheorySamples) p.theory_samples.erase(p.theory_samples.begin());
}

void set_room_rate_weight(WorldProgress& p, const std::string& room, double weight) {
    if (room.empty()) return;
    weight = std::clamp(weight, 0.0, 1.0);
    for (auto& s : p.theory_samples)
        if (s.room == room) s.weight = weight;
    LastRate& l = p.last_rate;
    if (l.room != room) return;
    l.weight = weight;
    if (l.ex) p.ex_speed = std::clamp(l.ex_before * (1 + l.ex_alpha * weight * (l.ex_ratio - 1)), kExSpeedMin, kExSpeedMax);
    if (l.corr) p.correction_speed = std::clamp(l.corr_before + l.corr_alpha * weight * (l.corr_ratio - l.corr_before), kCorrectionSpeedMin, kCorrectionSpeedMax);
}

void set_ex_speed(WorldProgress& p, double speed) {
    p.ex_speed = std::clamp(speed, kExSpeedMin, kExSpeedMax);
    p.last_rate.ex = false;
}

void set_correction_speed(WorldProgress& p, double speed) {
    p.correction_speed = std::clamp(speed, kCorrectionSpeedMin, kCorrectionSpeedMax);
    p.last_rate.corr = false;
}

void delete_theory_sample(WorldProgress& p, size_t index) {
    if (index < p.theory_samples.size()) p.theory_samples.erase(p.theory_samples.begin() + std::ptrdiff_t(index));
}

void reset_speeds(WorldProgress& p) {
    WorldProgress fresh;
    p.theory_samples.clear();
    p.speed = fresh.speed;
    p.speed_minutes = fresh.speed_minutes;
    p.ex_speed = fresh.ex_speed;
    p.correction_speed = fresh.correction_speed;
    p.last_rate = fresh.last_rate;
    p.rooms_cleared = 0;
    p.ex_rooms = 0;
}

std::set<std::string> unlocked_topics(const World& w, const WorldProgress& p) {
    // Un argomento è studiato quando se ne è letto almeno l'80% delle pagine (o è segnato): il Demiurgo a volte assegna
    // a un argomento una pagina sparsa molto più avanti, e quella non deve bloccare gli esercizi
    std::map<std::string, std::pair<int, int>> count; // argomento -> pagine fatte (o saltate), pagine in tutto
    for (int i = 0; i < int(w.pages.size()); ++i) {
        auto& c = count[w.pages[size_t(i)].topic];
        c.second++;
        if (i < p.next_page || page_skipped(w, p, i)) c.first++;
    }
    std::map<std::string, bool> pages_done;
    for (const auto& [t, c] : count) pages_done[t] = c.first >= int(std::ceil(kTopicStudied * c.second - 1e-9));
    std::set<std::string> out;
    // Un argomento già studiato è sbloccato anche se i prerequisiti non lo sono (chi lo sa, sa anche quelli)
    for (const auto& t : w.topics)
        if (topic_mark(p, t.id) != kMarkNone) out.insert(t.id);
    // Punto fisso: i prerequisiti possono riferirsi ad argomenti che vengono dopo nell'elenco
    for (bool changed = true; changed;) {
        changed = false;
        for (const auto& t : w.topics) {
            if (out.count(t.id)) continue;
            auto pd = pages_done.find(t.id);
            if (pd != pages_done.end() && !pd->second) continue;
            bool ok = true;
            for (const auto& r : t.requires_)
                if (w.topic(r) && !out.count(r)) ok = false;
            if (ok) out.insert(t.id), changed = true;
        }
    }
    return out;
}

std::vector<int> available_exercises(const World& w, const WorldProgress& p, const std::string& kind) {
    std::set<std::string> unlocked = unlocked_topics(w, p);
    std::vector<int> out;
    for (int i = 0; i < int(w.exercises.size()); ++i) {
        const Exercise& e = w.exercises[size_t(i)];
        if (!kind.empty() && e.kind != kind) continue;
        bool ok = true;
        for (const auto& t : e.requires_)
            if (w.topic(t) && !unlocked.count(t)) ok = false; // argomenti sconosciuti non bloccano
        if (ok) out.push_back(i);
    }
    return out;
}

bool world_exhausted(const World& w, const WorldProgress& p) {
    if (theory_left(w, p)) return false;
    for (int i : available_exercises(w, p)) {
        auto it = p.exercises.find(w.exercises[size_t(i)].id);
        if (it == p.exercises.end() || !it->second) return false;
    }
    return true;
}

double Platinum::platinum_progress() const {
    int done = pages_done + core_done + (platinum ? 1 : 0);
    int all = pages_total + core_total + 1;
    return double(done) / all;
}

double Platinum::total() const {
    // Il Demiurgo vale come un elemento: senza di lui non si arriva al 100%
    int done = pages_done + exercises_done + exams_done + diamonds + (platinum ? 1 : 0);
    int all = pages_total + exercises_total + exams_total + topics_total + 1;
    return double(done) / all;
}

Platinum platinum(const World& w, const WorldProgress& p) {
    Platinum pl;
    pl.pages_total = int(w.pages.size());
    for (int i = 0; i < pl.pages_total; ++i) pl.pages_done += page_counts(w, p, i);
    for (const auto& e : w.exercises) {
        if (e.generated) continue;
        auto it = p.exercises.find(e.id);
        bool ok = it != p.exercises.end() && it->second;
        if (e.kind == "quesito_esame") pl.exams_total++, pl.exams_done += ok;
        else pl.exercises_total++, pl.exercises_done += ok;
        if (e.core) pl.core_total++, pl.core_done += ok;
    }
    // Una capacità è allenata quando un esercizio che la allena è stato risolto; se nessun esercizio la
    // allena basta averne studiato la teoria.
    for (const auto& c : w.capabilities) {
        bool has_exercises = false, trained = false;
        for (const auto& e : w.exercises) {
            if (std::find(e.capabilities.begin(), e.capabilities.end(), c.id) == e.capabilities.end()) continue;
            has_exercises = true;
            auto it = p.exercises.find(e.id);
            if (it != p.exercises.end() && it->second) trained = true;
        }
        if (!has_exercises) trained = pl.pages_done == pl.pages_total;
        pl.caps_total++;
        pl.caps_trained += trained;
    }
    // La sfida al Demiurgo (la simulazione d'esame, fuori dalle run) si sblocca a una certa percentuale del platino.
    // Nella partita rapida la sfida è all'Enigmista e si sblocca finendo il materiale: teoria e set essenziale (senza
    // set essenziale, ogni capacità allenata)
    if (w.quick)
        pl.demiurge_unlocked = pl.pages_done == pl.pages_total &&
                               (pl.core_total > 0 ? pl.core_done == pl.core_total : pl.caps_trained == pl.caps_total);
    else
        pl.demiurge_unlocked = pl.platinum_progress() >= kDemiurgeUnlock - 1e-9;
    // Dead God: anche il diamante su ogni argomento
    for (const auto& t : w.topics) pl.topics_total++, pl.diamonds += eval_badge(p, t.id) == kBadgeDiamond;
    pl.platinum = p.demiurge_defeated;
    pl.dead_god = pl.platinum && pl.exercises_done == pl.exercises_total && pl.exams_done == pl.exams_total &&
                  pl.pages_done == pl.pages_total && pl.diamonds == pl.topics_total;
    return pl;
}

std::vector<TopicProgress> topic_progress(const World& w, const WorldProgress& p) {
    std::vector<TopicProgress> out;
    std::map<std::string, size_t> index;
    for (int i = 0; i < int(w.pages.size()); ++i) {
        const auto& page = w.pages[i];
        auto it = index.find(page.topic);
        if (it == index.end()) {
            const Topic* t = w.topic(page.topic);
            TopicProgress tp;
            tp.id = page.topic;
            tp.title = t ? t->title : (page.topic.empty() ? "Senza argomento" : page.topic);
            tp.mark = topic_mark(p, page.topic);
            tp.badge = eval_badge(p, page.topic);
            tp.review = p.review.count(page.topic) > 0;
            out.push_back(tp);
            it = index.emplace(page.topic, out.size() - 1).first;
        }
        auto& tp = out[it->second];
        tp.total++;
        if ((i < p.next_page && !page_skipped(w, p, i)) || tp.mark != kMarkNone) tp.done++;
    }
    for (auto& tp : out) {
        double sum = 0;
        int n = 0;
        for (const auto& c : w.capabilities) {
            auto m = p.mastery.find(c.id);
            if (c.topic == tp.id && m != p.mastery.end() && m->second.attempts > 0) sum += m->second.score, n++;
        }
        if (n) tp.mastery = sum / n;
    }
    return out;
}

std::string library_label(const LibraryFile& f) {
    if (!f.label.empty()) return f.label;
    std::string name = std::filesystem::path(f.path).stem().string();
    // esami/2023-06-21_esonero_1.pdf, esami/2023-06-21_scritto.pdf
    if (name.size() > 11 && std::isdigit(static_cast<unsigned char>(name[0])) && name[4] == '-' && name[7] == '-' && name[10] == '_') {
        std::string date = name.substr(8, 2) + "/" + name.substr(5, 2) + "/" + name.substr(0, 4), kind = name.substr(11);
        if (kind.rfind("esonero", 0) == 0) {
            std::string n = kind.size() > 8 && std::isdigit(static_cast<unsigned char>(kind[8])) ? " " + kind.substr(8, 1) : "";
            return "Esonero" + n + " - " + date;
        }
        return "Esame - " + date;
    }
    // esercizi/schede/scheda_04.pdf: il primo numero
    if (f.role == "esercizi" || f.role == "soluzioni") {
        size_t d = name.find_first_of("0123456789");
        if (d != std::string::npos) return "Scheda " + std::to_string(std::atoi(name.c_str() + d));
    }
    std::string t = f.title;
    if (size_t p = t.find(" ("); p != std::string::npos) t.erase(p);
    return t.empty() ? name : t;
}

} // namespace st
