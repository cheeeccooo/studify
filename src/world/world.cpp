// Caricamento del world e velocità personali (lettura, esercizi, autocorrezione): vedi world.hpp.
#include "world/world.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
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
        if (std::string d = normalize_date(w.exam.date); !d.empty()) w.exam.date = d;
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
    for (const auto& t : j.value("exercise_types", json::array()))
        w.types.push_back({t.value("id", ""), t.value("topic", ""), t.value("name", "")});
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
        e.type = x.value("type", "");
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
    if (std::ifstream real{std::filesystem::path(dir) / "prove_reali.json"}) {
        json exams = json::parse(real, nullptr, false);
        if (exams.is_object())
            for (auto& f : w.library)
                if (exams.contains(f.path)) {
                    f.exam_points = exams[f.path].value("points", std::vector<double>{});
                    f.exam_incomplete = exams[f.path].value("incomplete", false);
                }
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

constexpr size_t kTheorySamples = 200;  // stanze tenute: oltre pesano già niente
constexpr double kRecency = 0.75;       // ogni stanza più vecchia pesa il 75% della successiva
constexpr double kTopicPrior = 1.0;     // "stanze" di fiducia nella velocità generale, per il fattore di un argomento

// Peso di ogni campione: più recente pesa di più, e una stanza brevissima conta meno. Una stanza su NO resta nell'elenco
// ma pesa zero e non fa invecchiare le altre
std::vector<double> sample_weights(const WorldProgress& p) {
    std::vector<double> out(p.theory_samples.size(), 0.0);
    double recency = 1;
    for (size_t i = out.size(); i-- > 0;) {
        const TheorySample& s = p.theory_samples[i];
        if (s.weight <= 0) continue;
        out[i] = recency * std::clamp(s.minutes / 20.0, 0.25, 1.5) * s.weight;
        recency *= kRecency;
    }
    return out;
}

double general_speed(const WorldProgress& p) {
    double sum = 0, weights = 0;
    std::vector<double> w = sample_weights(p);
    for (size_t i = 0; i < w.size(); ++i) {
        sum += w[i] * std::log(p.theory_samples[i].ratio);
        weights += w[i];
    }
    return weights > 0 ? std::exp(sum / weights) : 1.0; // tutte le stanze escluse: niente da misurare
}

} // namespace

double theory_speed(const WorldProgress& p, const std::string& topic) {
    double g = general_speed(p);
    if (topic.empty()) return g;
    double sum = 0, weights = 0;
    std::vector<double> sw = sample_weights(p);
    for (size_t i = 0; i < sw.size(); ++i) {
        auto it = p.theory_samples[i].topics.find(topic);
        if (it == p.theory_samples[i].topics.end()) continue;
        double w = sw[i] * it->second;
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

namespace {

void add_theory_sample(WorldProgress& p, double raw, const std::map<std::string, double>& topics, double actual_minutes, double weight,
                       const std::string& room) {
    if (raw <= 0 || actual_minutes <= 0) return;
    TheorySample s;
    s.topics = topics;
    s.ratio = std::clamp(actual_minutes / raw, 0.25, 4.0);
    s.minutes = actual_minutes;
    s.weight = std::clamp(weight, 0.0, 1.0);
    s.room = room;
    p.theory_samples.push_back(s);
    if (p.theory_samples.size() > kTheorySamples) p.theory_samples.erase(p.theory_samples.begin());
}

} // namespace

void update_speed(const World& w, WorldProgress& p, int from, int to, double actual_minutes, double weight, const std::string& room) {
    RoomCard c = theory_card(w, from, to);
    add_theory_sample(p, c.est_raw, c.topics, actual_minutes, weight, room);
}

std::string page_key(const Page& page) { return page.source + "#" + std::to_string(page.page); }

RoomCard theory_card_of(const World& w, const std::vector<int>& pages, bool mark_read) {
    RoomCard c;
    c.kind = kCardTheory;
    for (int i : pages) {
        if (i < 0 || i >= int(w.pages.size())) continue;
        const Page& pg = w.pages[size_t(i)];
        c.est_raw += pg.est_minutes;
        c.topics[pg.topic] += pg.est_minutes;
        if (mark_read) c.pages.push_back(page_key(pg));
    }
    if (c.est_raw > 0)
        for (auto& [t, m] : c.topics) m /= c.est_raw;
    if (!pages.empty()) {
        c.from_page = *std::min_element(pages.begin(), pages.end());
        c.to_page = *std::max_element(pages.begin(), pages.end()) + 1;
    }
    return c;
}

RoomCard theory_card(const World& w, int from, int to) {
    std::vector<int> pages;
    for (int i = std::max(0, from); i < to && i < int(w.pages.size()); ++i) pages.push_back(i);
    RoomCard c = theory_card_of(w, pages, true);
    c.from_page = from;
    c.to_page = to;
    return c;
}

CardStudy card_study(const RoomCard& c) {
    CardStudy s;
    double keep = 1 - distraction_share(c.distraction);
    s.seconds = c.seconds * keep;
    s.correction_share = keep;
    s.weight = c.weight * keep;
    double least = std::min(c.seconds, c.est_net * 60 * kMinStudyOfEstimate);
    if (s.seconds < least) s.seconds = least, s.weight = 0;
    return s;
}

double card_distracted_seconds(const RoomCard& c) {
    if (c.kind == kCardNotStudied) return c.seconds + c.correction_study;
    CardStudy s = card_study(c);
    return c.seconds - s.seconds + c.correction_study * (1 - s.correction_share);
}

std::vector<std::string> apply_room_card(const World& w, WorldProgress& p, const RoomCard& c) {
    std::vector<std::string> flagged;
    if (c.kind != kCardFinal) p.focus.push_back({c.t, c.seconds + c.correction_study, card_distracted_seconds(c)});
    CardStudy study = card_study(c);
    if (c.kind == kCardTheory) {
        add_theory_sample(p, c.est_raw, c.topics, study.seconds / 60.0, study.weight, c.id);
        for (const auto& k : c.pages) {
            if (p.pages_read.insert(k).second) p.done_at[k] = c.t;
            if (c.review) p.page_reviews[k]++, p.page_reviewed_at[k] = c.t;
        }
        if (c.review && !c.topic.empty()) review_done(w, p, c.topic); // Ripassa teoria
        p.rooms_cleared++;
    } else if (c.kind == kCardExercises || c.kind == kCardLives) {
        bool all_right = !c.exercises.empty();
        for (const auto& [id, ok] : c.exercises) {
            if (ok && p.solved.insert(id).second) p.done_at[id] = c.t; // la prima volta giusto: la barra sale e non scende più
            all_right = all_right && ok;
            if (const Exercise* e = w.exercise(id))
                for (const auto& t : record_exercise(w, p, *e, ok, c.t)) flagged.push_back(t);
            else p.exercises[id] = ok;
        }
        if (c.master && c.won && !p.mastered.count(c.topic)) p.mastered[c.topic] = false; // Padrone: lo switch parte spento
        if (c.master && c.won && c.challenge) p.diamonds.insert(c.topic);
        if (c.platinum) p.demiurge_defeated = true; // la partita rapida: l'Enigmista è il suo boss finale
        if (c.review && !c.master && all_right && !c.topic.empty()) p.exercise_reviews[c.topic].push_back(c.t); // superato
        // Si tengono le velocità di prima e le misure: dal riepilogo si può cambiare quanto conta la stanza
        LastRate& lr = p.last_rate;
        lr = LastRate{};
        lr.room = c.id;
        double minutes = study.seconds / 60.0;
        if (c.est_raw > 0 && minutes > 0) {
            lr.ex = true;
            lr.ex_before = p.ex_speed;
            lr.ex_ratio = std::clamp(minutes / (c.est_raw * p.ex_speed), 0.25, 4.0);
            lr.ex_alpha = p.ex_rooms < kCalibrationRooms ? 0.6 : 0.3;
        }
        p.ex_rooms++;
        // Velocità di correzione: il tempo usato davvero rispetto a quello largo concesso
        if (c.correction_allowed > 0) {
            lr.corr = true;
            lr.corr_before = p.correction_speed;
            lr.corr_ratio = std::clamp(c.correction_seconds * study.correction_share / c.correction_allowed, 0.05, 3.0);
            lr.corr_alpha = p.ex_rooms <= kCalibrationRooms ? 0.6 : 0.3;
        }
        set_room_rate_weight(p, lr.room, study.weight);
    } else if (c.kind == kCardReading) {
        p.exercises_read.insert(c.read.begin(), c.read.end());
        double minutes = study.seconds / 60.0;
        if (c.est_raw > 0 && minutes > 0) {
            double ratio = std::clamp(minutes / (c.est_raw * p.read_speed), 0.25, 4.0);
            double alpha = p.read_rooms < kCalibrationRooms ? 0.6 : 0.3;
            p.read_speed = std::clamp(p.read_speed * (1 + alpha * std::clamp(study.weight, 0.0, 1.0) * (ratio - 1)), 0.3, 4.0);
        }
        p.read_rooms++;
    } else if (c.kind == kCardFinal) {
        if (c.won) p.demiurge_defeated = true;
    }
    return flagged;
}

void replay_progress(const World& w, WorldProgress& p, std::vector<RoomCard> cards) {
    WorldProgress fresh;
    fresh.manual_mastered = p.manual_mastered;
    fresh.exercises_asked = p.exercises_asked;
    fresh.auto_gaps_at = p.auto_gaps_at;
    fresh.base = p.base;
    fresh.manual_pages = p.manual_pages;
    fresh.manual_exercises = p.manual_exercises;
    fresh.manual_untried = p.manual_untried;
    fresh.manual_demiurge = p.manual_demiurge;
    fresh.theory_samples = p.base.theory_samples;
    fresh.ex_speed = p.base.ex_speed;
    fresh.correction_speed = p.base.correction_speed;
    fresh.ex_rooms = p.base.ex_rooms;
    fresh.rooms_cleared = p.base.rooms_cleared;
    std::stable_sort(cards.begin(), cards.end(), [](const RoomCard& a, const RoomCard& b) { return a.t < b.t; });
    for (const auto& c : cards) apply_room_card(w, fresh, c);
    for (const auto& [k, read] : fresh.manual_pages)
        if (read) fresh.pages_read.insert(k);
        else fresh.pages_read.erase(k);
    for (const auto& [id, ok] : fresh.manual_exercises) {
        fresh.exercises[id] = ok;
        if (ok) fresh.solved.insert(id);
        else fresh.solved.erase(id); // a mano sì: si toglie anche dalle barre
    }
    for (const auto& id : fresh.manual_untried) fresh.exercises.erase(id), fresh.ex_stats.erase(id), fresh.solved.erase(id);
    if (fresh.manual_demiurge >= 0) fresh.demiurge_defeated = fresh.manual_demiurge == 1;
    // Padrone dalle schede o a mano; lo switch delle run è quello scelto
    for (const auto& [t, on] : fresh.manual_mastered)
        if (!on) fresh.mastered.erase(t), fresh.diamonds.erase(t);
        else if (!fresh.mastered.count(t)) fresh.mastered[t] = false;
    for (auto& [t, in_runs] : fresh.mastered)
        if (auto old = p.mastered.find(t); old != p.mastered.end()) in_runs = old->second;
    p = std::move(fresh);
}

void clear_manual(WorldProgress& p, const RoomCard& c) {
    for (const auto& k : c.pages) p.manual_pages.erase(k);
    for (const auto& [id, ok] : c.exercises) p.manual_exercises.erase(id), p.manual_untried.erase(id);
    if (c.kind == kCardFinal) p.manual_demiurge = -1;
    if (c.master && c.won) p.manual_mastered.erase(c.topic);
}

int TopicBars::stars() const {
    bool theory_full = pages_total && pages_read == pages_total, exercises_full = core_total && core_done == core_total;
    if (!theory_full && !exercises_full) return 0;
    if (!full()) return 1;
    return pages_reviewed == pages_total && (exercise_review || core_total == 0) ? 3 : 2;
}

std::string exercise_topic(const World& w, const Exercise& e) {
    if (!e.type.empty())
        for (const auto& t : w.types)
            if (t.id == e.type) return t.topic;
    std::vector<std::string> topics = exercise_topics(w, e);
    for (auto it = e.requires_.rbegin(); it != e.requires_.rend(); ++it)
        if (std::find(topics.begin(), topics.end(), *it) != topics.end()) return *it;
    return topics.empty() ? std::string() : topics.front();
}

std::map<std::string, TopicBars> all_topic_bars(const World& w, const WorldProgress& p) {
    std::map<std::string, TopicBars> out;
    std::map<std::string, double> full_at; // quando l'ultima pagina o l'ultimo esercizio essenziale è diventato fatto
    auto done_at = [&](const std::string& key) {
        auto it = p.done_at.find(key);
        return it == p.done_at.end() ? 0.0 : it->second;
    };
    for (int i = 0; i < int(w.pages.size()); ++i) {
        const Page& pg = w.pages[size_t(i)];
        TopicBars& b = out[pg.topic];
        b.pages_total++;
        b.pages_read += page_read(w, p, i);
        full_at[pg.topic] = std::max(full_at[pg.topic], done_at(page_key(pg)));
    }
    std::map<std::string, std::string> topic_of_type;
    for (const auto& t : w.types) topic_of_type[t.id] = t.topic;
    for (const auto& e : w.exercises) {
        if (!e.core || e.generated) continue;
        auto type = topic_of_type.find(e.type);
        TopicBars& b = out[type != topic_of_type.end() ? type->second : exercise_topic(w, e)];
        b.core_total++;
        b.core_done += exercise_solved(p, e.id);
        std::string topic = type != topic_of_type.end() ? type->second : exercise_topic(w, e);
        full_at[topic] = std::max(full_at[topic], done_at(e.id));
    }
    // I ripassi valgono la terza stellina solo almeno 24 ore dopo la seconda
    for (auto& [topic, b] : out)
        if (b.full()) b.second_star_at = full_at[topic];
    for (const auto& pg : w.pages) {
        TopicBars& b = out[pg.topic];
        auto r = p.page_reviewed_at.find(page_key(pg));
        b.pages_reviewed += b.full() && r != p.page_reviewed_at.end() && r->second >= b.second_star_at + kStarReviewDelay;
    }
    for (auto& [topic, b] : out) {
        if (auto r = p.exercise_reviews.find(topic); b.full() && r != p.exercise_reviews.end())
            for (double t : r->second) b.exercise_review = b.exercise_review || t >= b.second_star_at + kStarReviewDelay;
        b.diamond = p.diamonds.count(topic) > 0;
        b.crown = p.mastered.count(topic) && !b.diamond;
    }
    return out;
}

TopicBars topic_bars(const World& w, const WorldProgress& p, const std::string& topic) {
    auto all = all_topic_bars(w, p);
    auto it = all.find(topic);
    return it == all.end() ? TopicBars{} : it->second;
}

void set_room_rate_weight(WorldProgress& p, const std::string& room, double weight) {
    if (room.empty()) return;
    weight = std::clamp(weight, 0.0, 1.0);
    for (auto& s : p.theory_samples)
        if (s.room == room) s.weight = weight;
    LastRate& l = p.last_rate;
    if (l.room != room) return;
    l.weight = weight;
    if (l.ex) p.ex_speed = std::clamp(l.ex_before * (1 + l.ex_alpha * weight * (l.ex_ratio - 1)), 0.3, 4.0);
    if (l.corr) p.correction_speed = std::clamp(l.corr_before + l.corr_alpha * weight * (l.corr_ratio - l.corr_before), 0.05, 3.0);
}

std::set<std::string> unlocked_topics(const World& w, const WorldProgress& p) {
    // Un argomento è studiato quando se ne è letto almeno l'80% delle pagine (o è segnato): il Demiurgo a volte assegna
    // a un argomento una pagina sparsa molto più avanti, e quella non deve bloccare gli esercizi
    std::map<std::string, std::pair<int, int>> count; // argomento -> pagine fatte (o saltate), pagine in tutto
    for (int i = 0; i < int(w.pages.size()); ++i) {
        auto& c = count[w.pages[size_t(i)].topic];
        c.second++;
        if (page_read(w, p, i) || page_skipped(w, p, i)) c.first++;
    }
    std::map<std::string, bool> pages_done;
    for (const auto& [t, c] : count) pages_done[t] = c.first >= int(std::ceil(kTopicStudied * c.second - 1e-9));
    std::set<std::string> out;
    // Un argomento già studiato è sbloccato anche se i prerequisiti non lo sono (chi lo sa, sa anche quelli)
    for (const auto& t : w.topics)
        if (p.mastered.count(t.id)) out.insert(t.id);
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
        if (!p.mastered.empty() && topic_out_of_runs(p, exercise_topic(w, e))) continue;
        bool ok = true;
        for (const auto& t : e.requires_)
            if (w.topic(t) && !unlocked.count(t)) ok = false; // argomenti sconosciuti non bloccano
        if (ok) out.push_back(i);
    }
    return out;
}

bool world_exhausted(const World& w, const WorldProgress& p) {
    if (theory_left(w, p)) return false;
    for (int i : available_exercises(w, p))
        if (!exercise_solved(p, w.exercises[size_t(i)].id)) return false; // fatti giusti almeno una volta, come per le barre
    return true;
}

double Platinum::platinum_progress() const {
    int done = plat_pages_done + core_done + (platinum ? 1 : 0);
    int all = plat_pages_total + core_total + 1;
    return double(done) / all;
}

double Platinum::total() const {
    // Il Demiurgo vale come un elemento: senza di lui non si arriva al 100%
    int done = pages_done + exercises_done + exams_done + (platinum ? 1 : 0);
    int all = pages_total + exercises_total + exams_total + 1;
    return double(done) / all;
}

Platinum platinum(const World& w, const WorldProgress& p) {
    Platinum pl;
    pl.pages_total = int(w.pages.size());
    for (int i = 0; i < pl.pages_total; ++i) {
        bool read = page_read(w, p, i);
        pl.pages_done += read;
        if (topic_out_of_runs(p, w.pages[size_t(i)].topic)) continue;
        pl.plat_pages_total++;
        pl.plat_pages_done += read;
    }
    for (const auto& e : w.exercises) {
        if (e.generated) continue;
        bool ok = exercise_solved(p, e.id);
        if (e.kind == "quesito_esame") pl.exams_total++, pl.exams_done += ok;
        else pl.exercises_total++, pl.exercises_done += ok;
        if (e.core && !(!p.mastered.empty() && topic_out_of_runs(p, exercise_topic(w, e)))) pl.core_total++, pl.core_done += ok;
    }
    // Una capacità è allenata quando un esercizio che la allena è stato risolto; se nessun esercizio la
    // allena basta averne studiato la teoria.
    for (const auto& c : w.capabilities) {
        bool has_exercises = false, trained = false;
        for (const auto& e : w.exercises) {
            if (std::find(e.capabilities.begin(), e.capabilities.end(), c.id) == e.capabilities.end()) continue;
            has_exercises = true;
            if (exercise_solved(p, e.id)) trained = true;
        }
        if (!has_exercises) trained = pl.pages_done == pl.pages_total;
        pl.caps_total++;
        pl.caps_trained += trained;
    }
    // La sfida al Demiurgo (la simulazione d'esame, fuori dalle run) si sblocca a una certa percentuale del platino. La
    // partita rapida non ce l'ha: il platino è battere l'Enigmista, il boss finale della sua run
    pl.demiurge_unlocked = !w.quick && pl.platinum_progress() >= kDemiurgeUnlock - 1e-9;
    auto bars = all_topic_bars(w, p);
    for (const auto& t : w.topics) pl.topics_total++, pl.diamonds += bars[t.id].diamond;
    pl.platinum = p.demiurge_defeated;
    pl.dead_god = pl.platinum && pl.exercises_done == pl.exercises_total && pl.exams_done == pl.exams_total &&
                  pl.pages_done == pl.pages_total;
    return pl;
}

std::vector<TopicProgress> topic_progress(const World& w, const WorldProgress& p) {
    std::vector<TopicProgress> out;
    auto bars = all_topic_bars(w, p);
    std::map<std::string, size_t> index;
    for (int i = 0; i < int(w.pages.size()); ++i) {
        const auto& page = w.pages[i];
        auto it = index.find(page.topic);
        if (it == index.end()) {
            const Topic* t = w.topic(page.topic);
            TopicProgress tp;
            tp.id = page.topic;
            tp.title = t ? t->title : (page.topic.empty() ? "Senza argomento" : page.topic);
            tp.badge = bars[page.topic].badge();
            tp.review = p.review.count(page.topic) > 0;
            out.push_back(tp);
            it = index.emplace(page.topic, out.size() - 1).first;
        }
        auto& tp = out[it->second];
        tp.total++;
        if (page_read(w, p, i)) tp.done++;
    }
    // Gli argomenti senza teoria: possono avere esercizi
    for (const auto& t : w.topics) {
        if (index.count(t.id)) continue;
        TopicProgress tp;
        tp.id = t.id;
        tp.title = t.title;
        tp.badge = bars[t.id].badge();
        tp.review = p.review.count(t.id) > 0;
        out.push_back(tp);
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

std::string normalize_date(const std::string& text) {
    size_t a = text.find_first_not_of(" \t\r\n"), b = text.find_last_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    std::string t = text.substr(a, b - a + 1);
    int n[3], len[3], k = 0;
    size_t i = 0;
    while (k < 3) {
        size_t start = i;
        while (i < t.size() && std::isdigit(static_cast<unsigned char>(t[i]))) ++i;
        if (i == start || i - start > 4) return "";
        n[k] = std::atoi(t.substr(start, i - start).c_str()), len[k] = int(i - start), ++k;
        if (k < 3) {
            if (i >= t.size() || (t[i] != '-' && t[i] != '/' && t[i] != '.')) return "";
            ++i;
        }
    }
    if (i != t.size()) return "";
    int y, m, d;
    if (len[0] == 4 && len[1] <= 2 && len[2] <= 2) y = n[0], m = n[1], d = n[2];      // 2026-12-15
    else if (len[2] == 4 && len[0] <= 2 && len[1] <= 2) y = n[2], m = n[1], d = n[0]; // 15/12/2026, all'italiana
    else return "";
    static const int days[] = {31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    bool leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
    if (y < 2000 || m < 1 || m > 12 || d < 1 || d > days[m - 1] || (m == 2 && d == 29 && !leap)) return "";
    char out[16];
    std::snprintf(out, sizeof out, "%04d-%02d-%02d", y, m, d);
    return out;
}

namespace {

// "2026-02-13_scritto.pdf" o "Esame - 13/02/2026 - Montefusco": la data in AAAA-MM-GG
std::string exam_date(const LibraryFile& f) {
    std::string name = std::filesystem::path(f.path).filename().string();
    int y, m, d;
    if (std::sscanf(name.c_str(), "%4d-%2d-%2d", &y, &m, &d) == 3) return name.substr(0, 10);
    for (size_t i = 0; i + 10 <= f.label.size(); ++i)
        if (std::sscanf(f.label.c_str() + i, "%2d/%2d/%4d", &d, &m, &y) == 3 && f.label[i + 2] == '/' && f.label[i + 5] == '/') {
            char out[16];
            std::snprintf(out, sizeof out, "%04d-%02d-%02d", y, m, d);
            return out;
        }
    return "";
}

// Il numero di "Esercizio 3" o "Scritto 24/01/2022 - Esercizio 3"; 0 se non è numerato così
int exercise_number(const std::string& label) {
    size_t at = label.rfind("sercizio ");
    return at == std::string::npos ? 0 : std::atoi(label.c_str() + at + 9);
}

} // namespace

std::vector<RealExam> real_exams(const World& w) {
    std::map<std::string, std::vector<const Exercise*>> by_source;
    for (const auto& e : w.exercises)
        if (e.kind == "quesito_esame" && !e.generated) by_source[e.source].push_back(&e);
    std::vector<RealExam> out;
    for (const auto& f : w.library) {
        if (f.role != "esame" || f.exam_incomplete) continue;
        std::string name = f.path + " " + f.label;
        for (char& c : name) c = char(std::tolower(static_cast<unsigned char>(c)));
        if (name.find("esonero") != std::string::npos) continue;
        auto it = by_source.find(f.path);
        if (it == by_source.end()) continue;
        RealExam x;
        x.path = f.path;
        x.label = library_label(f);
        x.date = exam_date(f);
        std::set<int> numbers;
        bool ok = true;
        std::vector<const Exercise*> in_order = it->second;
        std::stable_sort(in_order.begin(), in_order.end(), [](const Exercise* a, const Exercise* b) { return exercise_number(a->label) < exercise_number(b->label); });
        for (const Exercise* e : in_order) {
            ok = ok && e->transcribed() && !e->solution_source.empty();
            if (int n = exercise_number(e->label)) numbers.insert(n);
            x.exercises.push_back(e->id);
        }
        // Un compito con un esercizio che manca non è più quel compito
        if (!numbers.empty() && *numbers.rbegin() != int(numbers.size())) ok = false;
        if (!ok) continue;
        if (f.exam_points.size() == x.exercises.size()) x.points = f.exam_points;
        out.push_back(std::move(x));
    }
    std::stable_sort(out.begin(), out.end(), [](const RealExam& a, const RealExam& b) { return a.date > b.date; });
    return out;
}

const RealExam* next_real_exam(const std::vector<RealExam>& exams, const std::set<std::string>& done) {
    for (const auto& x : exams)
        if (!done.count(x.path)) return &x;
    return exams.empty() ? nullptr : &exams.front();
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
