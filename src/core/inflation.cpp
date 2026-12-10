#include "core/inflation.hpp"

#include <algorithm>
#include <array>
#include <string>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <set>
#include <filesystem>

#include <nlohmann/json.hpp>

namespace st {

namespace {

// Studio su un world negli ultimi kPaceDays giorni, ogni minuto pesato per quanto è recente: 5 adesso, 0 a kPaceDays
// giorni. *first: il primo studio registrato di quel world.
double weighted_minutes(const std::string& log_path, const std::string& world, double now, double* first) {
    double sum = 0;
    *first = now;
    std::ifstream in(log_path);
    std::string line;
    while (std::getline(in, line)) {
        // Lettura veloce: si analizzano solo le righe di studio
        bool cleared = line.find("\"room_cleared\"") != std::string::npos || line.find("\"study_session\"") != std::string::npos;
        if (!cleared && line.find("\"room_interrupted\"") == std::string::npos) continue;
        try {
            auto j = nlohmann::json::parse(line);
            const auto& d = j["data"];
            if (d.value("world", std::string()) != world || d.value("deleted", false)) continue;
            double t = j.value("t", 0.0), age = (now - t) / 86400.0, seconds = d.value("seconds", 0.0);
            *first = std::min(*first, t);
            if (age < 0 || age >= kPaceDays) continue;
            // L'autocorrezione conta quanto i cronometri (fino alla stima); le stanze di prima hanno solo il tempo vero
            if (cleared) seconds = d.value("actual_seconds", 0.0) + (d.contains("correction_study_seconds") ? d.value("correction_study_seconds", 0.0) : d.value("correction_seconds", 0.0));
            sum += (kPaceDays - age) * seconds / 60.0;
        } catch (const nlohmann::json::exception&) {
        }
    }
    return sum;
}

// Minuti al giorno: la somma pesata divisa il peso dei giorni della finestra (con un ritmo costante torna quello).
// Chi ha cominciato da poco conta solo i giorni da allora, almeno uno: la prima mezz'ora non fa un ritmo enorme.
double weighted_pace(double sum, double first, double now) {
    double n = std::clamp((now - first) / 86400.0, 1.0, double(kPaceDays));
    return sum / (kPaceDays * n - n * n / 2);
}

} // namespace

double distraction_average(const WorldProgress& p, double now) {
    double seconds = 0, distracted = 0, all = 0, all_distracted = 0;
    for (const auto& f : p.focus) {
        double age = (now - f.t) / 86400.0;
        if (age < 0) continue;
        all += f.seconds, all_distracted += f.distracted;
        if (age >= kPaceDays) continue;
        seconds += (kPaceDays - age) * f.seconds, distracted += (kPaceDays - age) * f.distracted;
    }
    if (seconds <= 0) seconds = all, distracted = all_distracted;
    return seconds > 0 ? std::clamp(distracted / seconds, 0.0, 0.9) : 0;
}

double distraction_dilation(const WorldProgress& p, double now) { return 1 / (1 - distraction_average(p, now)); }

int predicted_distraction(const WorldProgress& p, double seconds, double est_seconds, double now) {
    double average = distraction_average(p, now) / kDistractionPerHalf;
    if (p.focus.size() < 3) return std::clamp(int(std::lround(average)), 0, kDistractionHalves);
    double from_time = est_seconds > 0 && seconds > est_seconds ? (1 - est_seconds / seconds) / kDistractionPerHalf : 0;
    return std::clamp(int(std::lround((average + from_time) / 2)), 0, kDistractionHalves);
}

double world_distracted_seconds(const WorldProgress& p) {
    double sum = 0;
    for (const auto& f : p.focus) sum += f.distracted;
    return sum;
}

double world_studied_seconds(const std::string& log_path, const std::string& world_dir) {
    double sum = 0;
    std::ifstream in(log_path);
    std::string line;
    while (std::getline(in, line)) {
        bool cleared = line.find("\"room_cleared\"") != std::string::npos || line.find("\"study_session\"") != std::string::npos;
        if (!cleared && line.find("\"room_interrupted\"") == std::string::npos) continue;
        try {
            auto j = nlohmann::json::parse(line);
            const auto& d = j["data"];
            if (d.value("world", std::string()) != world_dir || d.value("deleted", false)) continue;
            sum += cleared ? d.value("actual_seconds", 0.0) + (d.contains("correction_study_seconds") ? d.value("correction_study_seconds", 0.0) : d.value("correction_seconds", 0.0))
                           : d.value("seconds", 0.0);
        } catch (const nlohmann::json::exception&) {
        }
    }
    return sum;
}

StudyRate world_study_rate(const std::string& log_path, const std::string& world_dir, double now) {
    double first;
    double sum = weighted_minutes(log_path, world_dir, now, &first);
    return {weighted_pace(sum, first, now)};
}

int days_until_date(const std::string& date, double now) {
    int y, m, d;
    if (std::sscanf(normalize_date(date).c_str(), "%d-%d-%d", &y, &m, &d) != 3) return -1;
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
    // Quello che manca è lo stesso conto di quanto manca al platino: velocità misurate, tentativi attesi, autocorrezione
    PlatinumEta eta = platinum_eta(w, p, StudyRate{}, now);
    pr.remaining_minutes = eta.diluted;
    pr.effective_minutes = eta.minutes;
    pr.actual_per_day = actual_per_day;
    if (pr.days_left < 0) return pr; // senza data d'esame la pressione è neutra
    pr.needed_per_day = pr.remaining_minutes / pr.days_left;
    pr.pressure = std::pow(pr.needed_per_day / std::max(20.0, actual_per_day), kRateExponent); // come lag_of
    return pr;
}

PlatinumEta platinum_eta(const World& w, const WorldProgress& p, const StudyRate& rate, double now) {
    PlatinumEta eta;
    eta.rate = rate;
    if (p.demiurge_defeated) return eta;
    // Teoria: le pagine ancora da leggere degli argomenti ancora nelle run, con la velocità misurata
    for (int i = 0; i < int(w.pages.size()); ++i)
        if (!page_read(w, p, i) && !topic_out_of_runs(p, w.pages[size_t(i)].topic)) eta.theory += adjusted_minutes(w, p, i, i + 1);
    // Esercizi: la velocità misurata, e i tentativi che servono in media a farne uno giusto, dalla padronanza delle sue
    // capacità (solo quelle già provate; senza dati, un tentativo)
    auto solved = [&](const Exercise& e) { return exercise_solved(p, e.id); };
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
            if (e.core && !e.generated && !solved(e) && !(!p.mastered.empty() && topic_out_of_runs(p, exercise_topic(w, e)))) eta.exercises += cost(e);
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
    // Il boss finale: la sfida al Demiurgo, quanto dura la prova se è già scritta (boss/boss.json); nella partita rapida
    // l'Enigmista, un boss della run
    eta.boss = w.quick ? 60 : 150;
    if (!w.quick) {
        std::ifstream boss(std::filesystem::path(w.dir) / "boss" / "boss.json");
        try {
            if (boss) eta.boss = nlohmann::json::parse(boss).value("minutes", eta.boss);
        } catch (const nlohmann::json::exception&) {
        }
    }
    eta.minutes = eta.theory + eta.exercises + eta.correction + eta.boss;
    eta.diluted = (eta.minutes - eta.boss) * distraction_dilation(p, now) + eta.boss;
    double work = eta.theory + eta.exercises;
    eta.floors = work / kFloorRoomMinutes;
    eta.floor_minutes = kFloorRoomMinutes * (1 + (work > 0 ? eta.correction / work : 0));
    // Le prime stanze di teoria e di esercizi servono a misurare la velocità: prima la stima è ancora grezza
    eta.calibrated = p.rooms_cleared >= kCalibrationRooms && (eta.exercises <= 0 || p.ex_rooms >= kCalibrationRooms);
    if (rate.per_day >= 5) eta.days = eta.diluted / rate.per_day; // il calendario è fatto di tempo vero, distrazioni comprese
    return eta;
}

namespace {

// Il ritardo su un world. Chi non ha ancora studiato non viene schiacciato: il ritmo conta almeno 20 minuti al giorno
double lag_of(double needed, double minutes) { return std::pow(needed / std::max(20.0, minutes), kRateExponent); }

// Il tempo libero che resta (almeno un'ora, se no il conto esplode)
double base_of(const Inflation& in) { return in.needed_per_day / std::max(60.0, in.awake_per_day - in.needed_per_day); }

} // namespace

Inflation combine_pressures(std::vector<Pressure> worlds, double awake_hours) {
    Inflation in;
    in.awake_per_day = awake_hours * 60;
    for (const auto& p : worlds)
        if (p.days_left >= 0) in.worlds.push_back(p), in.needed_per_day += p.needed_per_day, in.actual_per_day += p.actual_per_day;
    std::sort(in.worlds.begin(), in.worlds.end(), [](const Pressure& a, const Pressure& b) { return a.days_left < b.days_left; });
    if (in.worlds.empty()) return in;
    in.unrealistic = in.needed_per_day > 0.75 * in.awake_per_day;
    in.base = base_of(in);
    in.pressure = 0;
    // Ogni world pesa per quanto serve al giorno: quanto manca da fare, in quanto tempo
    for (auto& p : in.worlds) {
        p.weight = in.needed_per_day > 0 ? p.needed_per_day / in.needed_per_day : 0;
        p.pressure = lag_of(p.needed_per_day, p.actual_per_day);
        in.pressure += p.weight * p.pressure;
    }
    in.rate = std::clamp(in.base * in.pressure, kMinExchangeRate, kMaxExchangeRate);
    return in;
}

double rate_at_pace(const Inflation& in, double minutes) {
    if (in.worlds.empty()) return kBaseExchangeRate;
    double lag = 0;
    for (const auto& p : in.worlds) lag += p.weight * lag_of(p.needed_per_day, minutes * p.weight);
    return std::clamp(base_of(in) * lag, kMinExchangeRate, kMaxExchangeRate);
}

double coin_multiplier_for(double pressure) { return std::clamp(pressure, 1.0, 1.5); }

} // namespace st
