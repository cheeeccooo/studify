// Il modello delle conoscenze (DESIGN.md §3.8): cosa lo studente sa, quanto bene e da quando, per argomento e
// per capacità. Lo usano la lettura della teoria, la scelta degli esercizi e il platino.
#include <algorithm>
#include <set>

#include "world/world.hpp"

namespace st {

namespace {

constexpr double kMasteryRate = 0.4;    // peso dell'ultimo esito nella media mobile
constexpr double kReviewBelow = 0.4;    // padronanza sotto cui un argomento torna da ripassare
constexpr int kReviewAfterAttempts = 3; // ...ma solo dopo qualche tentativo

} // namespace

int topic_mark(const WorldProgress& p, const std::string& topic) {
    auto it = p.topic_marks.find(topic);
    return it == p.topic_marks.end() ? kMarkNone : it->second;
}

bool page_skipped(const World& w, const WorldProgress& p, int i) {
    return i >= 0 && i < int(w.pages.size()) && topic_mark(p, w.pages[size_t(i)].topic) != kMarkNone;
}

int next_theory_page(const World& w, const WorldProgress& p) {
    int i = std::max(0, p.next_page), n = int(w.pages.size());
    while (i < n && page_skipped(w, p, i)) ++i;
    return i;
}

bool theory_left(const World& w, const WorldProgress& p) {
    return next_theory_page(w, p) < int(w.pages.size()) || !p.review.empty();
}

bool page_counts(const World& w, const WorldProgress& p, int i) {
    int mark = topic_mark(p, w.pages[size_t(i)].topic);
    if (mark == kMarkVerified) return true;
    return i < p.next_page && mark == kMarkNone;
}

std::vector<std::string> exercise_topics(const World& w, const Exercise& e) {
    std::vector<std::string> out;
    for (const auto& id : e.capabilities)
        for (const auto& c : w.capabilities)
            if (c.id == id && !c.topic.empty() && std::find(out.begin(), out.end(), c.topic) == out.end()) out.push_back(c.topic);
    if (out.empty() && !e.requires_.empty()) out.push_back(e.requires_.back()); // il più avanzato dei prerequisiti
    return out;
}

int eval_badge(const WorldProgress& p, const std::string& topic) {
    auto it = p.eval_badges.find(topic);
    return it == p.eval_badges.end() ? kBadgeNone : it->second;
}

bool topic_read(const World& w, const WorldProgress& p, const std::string& topic) {
    bool any = false;
    for (int i = 0; i < int(w.pages.size()); ++i) {
        if (w.pages[size_t(i)].topic != topic) continue;
        any = true;
        if (i >= p.next_page) return false;
    }
    return any;
}

EvalOutcome record_evaluation(const World& w, WorldProgress& p, const std::string& topic, double fraction, double now) {
    int mark = topic_mark(p, topic);
    if (fraction >= kEvalPass - 1e-9) {
        int badge = fraction >= 1 - 1e-9 ? kBadgeDiamond : kBadgeStar;
        p.eval_badges[topic] = std::max(eval_badge(p, topic), badge);
        if (mark != kMarkVerified) mark_topic(p, topic, kMarkVerified);
        p.review.erase(topic);
        return EvalOutcome::Passed;
    }
    if (topic_read(w, p, topic) || mark == kMarkVerified) {
        p.review[topic] = now;
        return EvalOutcome::Review;
    }
    if (mark == kMarkDeclared) {
        if (fraction >= 0.4 - 1e-9) {
            p.review[topic] = now; // niente lettura completa: solo le pagine di ciò che si è sbagliato
            return EvalOutcome::QuickReview;
        }
        mark_topic(p, topic, kMarkNone);
        return EvalOutcome::Unmarked;
    }
    return EvalOutcome::ToStudy;
}

std::vector<std::string> topics_without_exercises(const World& w, const WorldProgress& p) {
    std::set<std::string> covered;
    for (int i : available_exercises(w, p))
        for (const auto& t : exercise_topics(w, w.exercises[size_t(i)])) covered.insert(t);
    std::set<std::string> with_pages;
    for (const auto& pg : w.pages) with_pages.insert(pg.topic);
    std::vector<std::string> out;
    for (const auto& t : w.topics) {
        bool studied = unlocked_topics(w, p).count(t.id) > 0;
        if (studied && with_pages.count(t.id) && !covered.count(t.id) && !p.exercises_asked.count(t.id)) out.push_back(t.id);
    }
    return out;
}

void reset_evaluation(const World& w, WorldProgress& p, const std::string& topic) {
    mark_topic(p, topic, kMarkNone);
    p.eval_badges.erase(topic);
    p.review.erase(topic);
    // La padronanza delle sue capacità riparte da capo: viene anche dalle risposte delle valutazioni
    for (const auto& c : w.capabilities)
        if (c.topic == topic) p.mastery.erase(c.id);
}

double mastery_of(const WorldProgress& p, const std::string& capability) {
    auto it = p.mastery.find(capability);
    return it == p.mastery.end() ? 0.5 : it->second.score;
}

double exam_weight(const World& w, const std::string& capability) {
    std::map<std::string, int> count;
    int best = 0;
    for (const auto& e : w.exercises) {
        if (e.kind != "quesito_esame" || e.generated) continue;
        for (const auto& c : e.capabilities) best = std::max(best, ++count[c]);
    }
    if (best == 0) return 0.5; // senza prove d'esame non si sa cosa conta di più
    auto it = count.find(capability);
    return it == count.end() ? 0 : double(it->second) / best;
}

void record_capability(WorldProgress& p, const std::string& capability, bool ok, double now) {
    CapMastery& m = p.mastery[capability];
    m.score += kMasteryRate * ((ok ? 1.0 : 0.0) - m.score);
    m.attempts++;
    m.last = now;
}

std::vector<std::string> record_exercise(const World& w, WorldProgress& p, const Exercise& e, bool ok, double now) {
    p.exercises[e.id] = ok;
    ExStat& s = p.ex_stats[e.id];
    s.attempts++;
    s.streak = ok ? s.streak + 1 : 0;
    s.last = now;
    for (const auto& c : e.capabilities) record_capability(p, c, ok, now);

    // Rete di sicurezza: un argomento già studiato (o dichiarato) in cui gli esercizi vanno male torna da ripassare
    std::vector<std::string> flagged;
    if (ok) return flagged;
    std::set<std::string> unlocked = unlocked_topics(w, p);
    for (const auto& t : exercise_topics(w, e)) {
        if (p.review.count(t) || !unlocked.count(t)) continue;
        double sum = 0;
        int n = 0, attempts = 0;
        for (const auto& c : w.capabilities) {
            auto m = p.mastery.find(c.id);
            if (c.topic != t || m == p.mastery.end() || m->second.attempts == 0) continue;
            sum += m->second.score, n++, attempts += m->second.attempts;
        }
        if (n && attempts >= kReviewAfterAttempts && sum / n < kReviewBelow) {
            p.review[t] = now;
            flagged.push_back(t);
        }
    }
    return flagged;
}

void mark_topic(WorldProgress& p, const std::string& topic, int mark) {
    if (mark == kMarkNone) p.topic_marks.erase(topic);
    else p.topic_marks[topic] = std::max(mark, topic_mark(p, topic)); // verificato non torna dichiarato
}

std::vector<int> review_pages(const World& w, const WorldProgress& p, const std::string& topic) {
    std::vector<int> all, weak;
    for (int i = 0; i < int(w.pages.size()); ++i) {
        const Page& pg = w.pages[size_t(i)];
        if (pg.topic != topic) continue;
        all.push_back(i);
        for (const auto& c : pg.capabilities) {
            auto m = p.mastery.find(c);
            if (m != p.mastery.end() && m->second.attempts > 0 && m->second.score < 0.5) {
                weak.push_back(i);
                break;
            }
        }
    }
    return weak.empty() ? all : weak;
}

std::vector<std::string> weak_exam_capabilities(const World& w, const WorldProgress& p) {
    std::set<std::string> fresh; // capacità con almeno un esercizio disponibile mai provato
    for (int i : available_exercises(w, p)) {
        const Exercise& e = w.exercises[size_t(i)];
        if (p.exercises.count(e.id)) continue;
        for (const auto& c : e.capabilities) fresh.insert(c);
    }
    std::vector<std::string> out;
    for (const auto& c : w.capabilities) {
        auto m = p.mastery.find(c.id);
        if (m == p.mastery.end() || m->second.attempts < 3 || m->second.score >= kReviewBelow) continue;
        if (exam_weight(w, c.id) < 0.3 || fresh.count(c.id)) continue;
        out.push_back(c.id);
    }
    return out;
}

void review_done(const World& w, WorldProgress& p, const std::string& topic) {
    p.review.erase(topic);
    // Le capacità dell'argomento ripartono da capo: si giudicano sugli esercizi dopo il ripasso
    for (const auto& c : w.capabilities)
        if (c.topic == topic) p.mastery.erase(c.id);
}

} // namespace st
