#include "core/inflation.hpp"

#include <algorithm>
#include <string>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <set>
#include <filesystem>

#include <nlohmann/json.hpp>

namespace st {

double study_minutes_last_days(const std::string& log_path, double now, int days) {
    std::ifstream in(log_path);
    double from = now - days * 86400.0, minutes = 0;
    std::string line;
    while (std::getline(in, line)) {
        // Lettura veloce: si analizzano solo le righe delle stanze completate
        if (line.find("\"room_cleared\"") == std::string::npos) continue;
        try {
            auto j = nlohmann::json::parse(line);
            if (j.value("t", 0.0) < from) continue;
            // Studio: il tempo nella stanza più quello dell'autocorrezione
            minutes += (j["data"].value("actual_seconds", 0.0) + j["data"].value("correction_seconds", 0.0)) / 60.0;
        } catch (const nlohmann::json::exception&) {
        }
    }
    return minutes;
}

int days_until_date(const std::string& date, double now) {
    int y, m, d;
    if (std::sscanf(date.c_str(), "%d-%d-%d", &y, &m, &d) != 3) return -1;
    std::tm tm{};
    tm.tm_year = y - 1900;
    tm.tm_mon = m - 1;
    tm.tm_mday = d;
    tm.tm_hour = 12;
    tm.tm_isdst = -1;
    double diff = std::difftime(std::mktime(&tm), std::time_t(now));
    if (diff < 0) return -1;
    return std::max(1, int(std::ceil(diff / 86400.0)));
}

Pressure world_pressure(const World& w, const WorldProgress& p, double actual_per_day, double now) {
    Pressure pr;
    pr.world = w.name;
    pr.days_left = days_until_date(w.exam.date, now);
    // Quello che manca è lo stesso conto del tempo al platino: velocità misurate, tentativi attesi, autocorrezione
    pr.remaining_minutes = platinum_eta(w, p, StudyRate{}).minutes;
    pr.actual_per_day = actual_per_day;
    if (pr.days_left < 0) return pr; // senza data d'esame la pressione è neutra
    pr.needed_per_day = pr.remaining_minutes / pr.days_left;
    // Chi non ha ancora studiato non viene schiacciato: si parte da un ritmo minimo di 20 minuti al giorno
    pr.pressure = std::clamp(pr.needed_per_day / std::max(20.0, actual_per_day), 0.5, 4.0);
    return pr;
}

StudyRate world_study_rate(const std::string& log_path, const std::string& world_dir, double now) {
    std::ifstream in(log_path);
    constexpr double kWindow = 7 * 86400.0;
    double from = now - kWindow, mine = 0, all = 0, first_mine = now, first_all = now;
    bool tagged = false;
    std::string line;
    while (std::getline(in, line)) {
        if (line.find("\"room_cleared\"") == std::string::npos) continue;
        try {
            auto j = nlohmann::json::parse(line);
            // Studio: il tempo nella stanza più quello dell'autocorrezione
            double t = j.value("t", 0.0),
                   minutes = (j["data"].value("actual_seconds", 0.0) + j["data"].value("correction_seconds", 0.0)) / 60.0;
            std::string world = j["data"].value("world", std::string());
            bool here = !world.empty() && world == world_dir;
            tagged = tagged || here;
            if (here) first_mine = std::min(first_mine, t);
            first_all = std::min(first_all, t);
            if (t < from) continue;
            all += minutes;
            if (here) mine += minutes;
        } catch (const nlohmann::json::exception&) {
        }
    }
    // Giorni su cui dividere: la finestra di 7, o meno se si è cominciato da poco (almeno uno)
    auto days = [&](double first) { return std::clamp(std::ceil((now - first) / 86400.0), 1.0, 7.0); };
    StudyRate r;
    r.per_world = tagged;
    r.per_day = tagged ? mine / days(first_mine) : all / days(first_all);
    return r;
}

PlatinumEta platinum_eta(const World& w, const WorldProgress& p, const StudyRate& rate) {
    PlatinumEta eta;
    eta.rate = rate;
    if (p.demiurge_defeated) return eta;
    // Teoria: le pagine ancora da leggere, con la velocità misurata su ogni difficoltà. Gli argomenti segnati come già
    // studiati non si rileggono: per il platino basta il loro test d'ingresso (5-10 minuti).
    std::set<std::string> to_test;
    for (int i = 0; i < int(w.pages.size()); ++i) {
        if (page_counts(w, p, i)) continue;
        if (topic_mark(p, w.pages[size_t(i)].topic) == kMarkDeclared) to_test.insert(w.pages[size_t(i)].topic);
        else eta.theory += adjusted_minutes(w, p, i, i + 1);
    }
    eta.theory += 10.0 * double(to_test.size());
    // Esercizi: la velocità misurata, e i tentativi che servono in media a farne uno giusto, dalla padronanza delle sue
    // capacità (solo quelle già provate; senza dati, un tentativo)
    auto solved = [&](const Exercise& e) {
        auto it = p.exercises.find(e.id);
        return it != p.exercises.end() && it->second;
    };
    double tried = 0, sum = 0;
    for (const auto& [id, m] : p.mastery)
        if (m.attempts > 0) tried++, sum += m.score;
    double overall = tried > 0 ? sum / tried : 1.0;
    auto attempts = [&](const Exercise& e) {
        double s = 0, n = 0;
        for (const auto& c : e.capabilities) {
            auto it = p.mastery.find(c);
            if (it != p.mastery.end() && it->second.attempts > 0) s += it->second.score, n++;
        }
        return 1.0 / std::clamp(n > 0 ? s / n : overall, 0.35, 1.0);
    };
    // Ogni tentativo è svolgimento più autocorrezione, ciascuno alla sua velocità
    auto cost = [&](const Exercise& e) {
        double a = attempts(e);
        eta.correction += exercise_correction_minutes(e) * p.correction_speed * a;
        return e.est_minutes * p.ex_speed * a;
    };
    bool core = std::any_of(w.exercises.begin(), w.exercises.end(), [](const Exercise& e) { return e.core && !e.generated; });
    if (core) {
        for (const auto& e : w.exercises)
            if (e.core && !e.generated && !solved(e)) eta.exercises += cost(e);
    } else {
        // World senza set essenziale: per ogni capacità ancora da allenare, l'esercizio più breve che la allena
        for (const auto& c : w.capabilities) {
            const Exercise* best = nullptr;
            bool trained = false;
            for (const auto& e : w.exercises) {
                if (std::find(e.capabilities.begin(), e.capabilities.end(), c.id) == e.capabilities.end()) continue;
                if (solved(e)) trained = true;
                if (!best || e.est_minutes < best->est_minutes) best = &e;
            }
            if (!trained && best) eta.exercises += cost(*best);
        }
    }
    // Il boss finale: la durata della prova, se è già stata scritta (boss/boss.json), se no quella prevista
    eta.boss = w.quick ? 90 : 150;
    std::ifstream boss(std::filesystem::path(w.dir) / "boss" / "boss.json");
    try {
        if (boss) eta.boss = nlohmann::json::parse(boss).value("minutes", eta.boss);
    } catch (const nlohmann::json::exception&) {
    }
    eta.minutes = eta.theory + eta.exercises + eta.correction + eta.boss;
    double work = eta.theory + eta.exercises;
    eta.floors = work / kFloorRoomMinutes;
    eta.floor_minutes = kFloorRoomMinutes * (1 + (work > 0 ? eta.correction / work : 0));
    // Le prime stanze di teoria e di esercizi servono a misurare la velocità: prima la stima è ancora grezza
    eta.calibrated = p.rooms_cleared >= kCalibrationRooms && (eta.exercises <= 0 || p.ex_rooms >= kCalibrationRooms);
    if (rate.per_day >= 5) eta.days = eta.minutes / rate.per_day;
    return eta;
}

Inflation combine_pressures(std::vector<Pressure> worlds, double actual_per_day) {
    Inflation in;
    in.actual_per_day = actual_per_day;
    for (const auto& p : worlds)
        if (p.days_left >= 0) in.worlds.push_back(p), in.needed_per_day += p.needed_per_day;
    std::sort(in.worlds.begin(), in.worlds.end(), [](const Pressure& a, const Pressure& b) { return a.days_left < b.days_left; });
    if (in.worlds.empty()) return in;
    // Chi non ha ancora studiato non viene schiacciato: si parte da un ritmo minimo di 20 minuti al giorno
    in.pressure = std::clamp(in.needed_per_day / std::max(20.0, actual_per_day), 0.5, 4.0);
    // Il tasso tocca il massimo (5) a pressione (5/2)^(1/0,7): sotto, scende
    in.below_max_at = in.needed_per_day / std::pow(5.0 / kBaseExchangeRate, 1 / 0.7);
    return in;
}

double exchange_rate_for(double pressure) {
    return std::clamp(kBaseExchangeRate * std::pow(pressure, 0.7), 1.25, 5.0);
}

double coin_multiplier_for(double pressure) { return std::clamp(pressure, 1.0, 1.5); }

} // namespace st
