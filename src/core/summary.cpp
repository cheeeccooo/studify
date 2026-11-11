#include "core/summary.hpp"

#include <algorithm>
#include <ctime>
#include <fstream>

#include "world/world.hpp"

namespace st {

StudyItem study_item(const std::string& world_dir, const nlohmann::json& d) {
    StudyItem it;
    it.world = world_dir;
    it.t = d.value("t", 0.0);
    std::string kind = d.value("kind", std::string());
    it.kind = kind == kCardTheory ? StudyKind::Theory : kind == kCardReading ? StudyKind::Reading : kind == kCardNotStudied ? StudyKind::NotStudied
            : kind == kCardFinal || d.value("master", false) ? StudyKind::Exam : StudyKind::Exercises;
    it.seconds = d.value("seconds", 0.0);
    it.correction = d.contains("correction_study") ? d.value("correction_study", 0.0) : d.value("correction_seconds", 0.0);
    it.distracted = it.kind == StudyKind::NotStudied ? it.seconds + it.correction : it.seconds * distraction_share(d.value("distraction", 0));
    it.score = d.value("score", 0.0);
    if (d.contains("pages") && d["pages"].is_array()) it.pages = int(d["pages"].size());
    if (d.contains("topics") && d["topics"].is_object())
        for (auto& [k, v] : d["topics"].items())
            if (v.is_number()) it.topics[k] = v.get<double>();
    if (d.contains("exercises") && d["exercises"].is_array())
        for (const auto& e : d["exercises"]) {
            if (e.is_object()) {
                it.exercises.push_back(e.value("id", std::string()));
                it.questions++;
                it.correct += e.value("ok", false);
            } else if (e.is_string()) {
                it.exercises.push_back(e.get<std::string>());
            }
        }
    if (d.contains("read") && d["read"].is_array())
        for (const auto& e : d["read"])
            if (e.is_string()) it.exercises.push_back(e.get<std::string>());
    return it;
}

StudyEvents load_study_events(const std::string& log_path) {
    StudyEvents ev;
    std::ifstream in(log_path);
    std::string line;
    while (std::getline(in, line)) {
        bool wanted = false;
        for (const char* type : {"\"run_completed\"", "\"run_lost\"", "\"leisure_ended\"", "\"room_interrupted\""}) wanted = wanted || line.find(type) != std::string::npos;
        if (!wanted) continue;
        try {
            auto j = nlohmann::json::parse(line);
            std::string type = j.value("type", std::string());
            double t = j.value("t", 0.0);
            const auto& d = j["data"];
            if (d.value("deleted", false)) continue;
            if (type == "run_completed") ev.runs_completed.push_back(t);
            else if (type == "run_lost" && d.value("reason", std::string()).find("abbandonat") == std::string::npos) ev.runs_lost.push_back(t);
            else if (type == "leisure_ended") ev.leisure.push_back({t, d.value("minutes", 0.0)});
            else if (type == "room_interrupted") ev.interrupted.push_back({t, d.value("seconds", 0.0)});
        } catch (const nlohmann::json::exception&) {
        }
    }
    return ev;
}

Summary summarize(const std::vector<StudyItem>& items, const StudyEvents& ev, double from, double to) {
    Summary s;
    auto in = [&](double t) { return t >= from && t < to; };
    for (const auto& it : items) {
        if (!in(it.t)) continue;
        double all = it.seconds + it.correction;
        s.study += all;
        s.distracted += it.distracted;
        s.correction += it.kind == StudyKind::NotStudied ? 0 : it.correction;
        (it.kind == StudyKind::Theory ? s.theory : it.kind == StudyKind::Reading ? s.reading : it.kind == StudyKind::Exam ? s.exams
         : it.kind == StudyKind::NotStudied ? s.wasted : s.exercises) += it.kind == StudyKind::NotStudied ? all : it.seconds;
        s.rooms++;
        s.pages += it.pages;
        s.questions += it.questions;
        s.correct += it.correct;
        s.score += it.score;
        s.worlds[it.world] += all;
    }
    for (const auto& [t, seconds] : ev.interrupted)
        if (in(t)) s.interrupted += seconds, s.study += seconds;
    for (double t : ev.runs_completed) s.runs_completed += in(t);
    for (double t : ev.runs_lost) s.runs_lost += in(t);
    for (const auto& [t, minutes] : ev.leisure)
        if (in(t)) s.leisure_minutes += minutes;
    return s;
}

int streak_tier(int days) {
    int tier = 0;
    for (int i = 0; i < kStreakTierCount; ++i)
        if (days >= kStreakTiers[i].days) tier = i;
    return tier;
}

Streak study_streak(const std::vector<StudyItem>& items, const StudyEvents& events, double now) {
    // Lo studio di ogni giorno, contato dal giorno in cui la stanza è finita: giorni da oggi -> secondi
    std::map<int, double> days;
    auto day_of = [&](double t) {
        for (int back = 0;; ++back) { // quasi sempre pochi passi; i confini sono quelli del calendario (ora legale compresa)
            Span d = period_span(Period::Day, now, back);
            if (t >= d.from || back > 5000) return back;
        }
    };
    for (const auto& it : items)
        if (it.kind != StudyKind::NotStudied && it.t <= now) days[day_of(it.t)] += it.seconds + it.correction;
    for (const auto& [t, s] : events.interrupted)
        if (t <= now) days[day_of(t)] += s;
    auto done = [&](int back) {
        auto it = days.find(back);
        return it != days.end() && it->second >= kStreakMinSeconds;
    };
    Streak s;
    s.today = done(0);
    s.today_seconds = days.count(0) ? days[0] : 0;
    for (int back = s.today ? 0 : 1; done(back); ++back) s.current++;
    int run = 0, last = days.empty() ? 0 : days.rbegin()->first;
    for (int back = last; back >= 0; --back) {
        run = done(back) ? run + 1 : 0;
        s.best = std::max(s.best, run);
    }
    return s;
}

namespace {

const char* kDays[] = {"domenica", "lunedì", "martedì", "mercoledì", "giovedì", "venerdì", "sabato"};
const char* kDaysShort[] = {"dom", "lun", "mar", "mer", "gio", "ven", "sab"};
const char* kMonths[] = {"gennaio", "febbraio", "marzo", "aprile", "maggio", "giugno", "luglio", "agosto", "settembre", "ottobre", "novembre", "dicembre"};
const char* kMonthsShort[] = {"gen", "feb", "mar", "apr", "mag", "giu", "lug", "ago", "set", "ott", "nov", "dic"};

std::tm local(double t) {
    std::time_t s = std::time_t(t);
    return *std::localtime(&s);
}
// L'istante di una data locale (mktime rimette a posto giorni e mesi fuori scala, e l'ora legale)
double at(int year, int month, int day, int hour = 0) {
    std::tm tm{};
    tm.tm_year = year, tm.tm_mon = month, tm.tm_mday = day, tm.tm_hour = hour;
    tm.tm_isdst = -1;
    return double(std::mktime(&tm));
}

} // namespace

Span period_span(Period p, double now, int back, double first) {
    std::tm n = local(now);
    Span s;
    switch (p) {
    case Period::Day: {
        s.from = at(n.tm_year, n.tm_mon, n.tm_mday - back);
        s.to = at(n.tm_year, n.tm_mon, n.tm_mday - back + 1);
        std::tm d = local(s.from);
        s.label = back == 0 ? "oggi" : back == 1 ? "ieri" : std::string(kDays[d.tm_wday]) + " " + std::to_string(d.tm_mday) + " " + kMonths[d.tm_mon];
        s.tick = std::to_string(d.tm_mday);
        break;
    }
    case Period::Week: {
        int monday = n.tm_mday - (n.tm_wday + 6) % 7 - 7 * back;
        s.from = at(n.tm_year, n.tm_mon, monday);
        s.to = at(n.tm_year, n.tm_mon, monday + 7);
        std::tm a = local(s.from), b = local(s.to - 3600 * 12);
        s.label = back == 0 ? "questa settimana" : back == 1 ? "la settimana scorsa"
                : std::to_string(a.tm_mday) + (a.tm_mon == b.tm_mon ? "" : std::string(" ") + kMonths[a.tm_mon]) + " - " + std::to_string(b.tm_mday) + " " + kMonths[b.tm_mon];
        s.tick = std::to_string(a.tm_mday) + "/" + std::to_string(a.tm_mon + 1);
        break;
    }
    case Period::Month: {
        s.from = at(n.tm_year, n.tm_mon - back, 1);
        s.to = at(n.tm_year, n.tm_mon - back + 1, 1);
        std::tm d = local(s.from);
        s.label = std::string(kMonths[d.tm_mon]) + " " + std::to_string(d.tm_year + 1900);
        s.tick = kMonthsShort[d.tm_mon];
        break;
    }
    case Period::Year:
        s.from = at(n.tm_year - back, 0, 1);
        s.to = at(n.tm_year - back + 1, 0, 1);
        s.label = s.tick = std::to_string(n.tm_year - back + 1900);
        break;
    case Period::All:
        s.from = first > 0 ? std::min(first, now) : now;
        s.to = now + 1;
        s.label = "da sempre";
        break;
    }
    return s;
}

std::vector<Span> period_buckets(Period p, const Span& span) {
    std::vector<Span> out;
    std::tm a = local(span.from);
    auto push = [&](double from, double to, const std::string& tick) {
        Span s;
        s.from = from, s.to = to, s.tick = s.label = tick;
        out.push_back(s);
    };
    if (p == Period::Day) {
        for (int h = 0; h < 24; ++h) push(at(a.tm_year, a.tm_mon, a.tm_mday, h), at(a.tm_year, a.tm_mon, a.tm_mday, h + 1), std::to_string(h));
    } else if (p == Period::Week) {
        for (int d = 0; d < 7; ++d) {
            double from = at(a.tm_year, a.tm_mon, a.tm_mday + d);
            push(from, at(a.tm_year, a.tm_mon, a.tm_mday + d + 1), kDaysShort[local(from).tm_wday]);
        }
    } else if (p == Period::Month) {
        for (int d = 1; at(a.tm_year, a.tm_mon, d) < span.to; ++d) push(at(a.tm_year, a.tm_mon, d), at(a.tm_year, a.tm_mon, d + 1), std::to_string(d));
    } else if (p == Period::Year) {
        for (int m = 0; m < 12; ++m) push(at(a.tm_year, m, 1), at(a.tm_year, m + 1, 1), kMonthsShort[m]);
    } else {
        std::tm b = local(span.to - 1);
        int months = (b.tm_year - a.tm_year) * 12 + b.tm_mon - a.tm_mon + 1;
        if (months > 36) {
            for (int y = a.tm_year; y <= b.tm_year; ++y) push(at(y, 0, 1), at(y + 1, 0, 1), std::to_string(y + 1900));
        } else {
            for (int m = 0; m < months; ++m) {
                double from = at(a.tm_year, a.tm_mon + m, 1);
                std::tm d = local(from);
                push(from, at(a.tm_year, a.tm_mon + m + 1, 1), std::string(kMonthsShort[d.tm_mon]) + (d.tm_mon == 0 || m == 0 ? " " + std::to_string(d.tm_year % 100) : ""));
            }
        }
    }
    return out;
}

} // namespace st
