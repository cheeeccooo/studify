#include "core/inflation.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <fstream>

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
            minutes += j["data"].value("actual_seconds", 0.0) / 60.0;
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
    pr.remaining_minutes = adjusted_minutes(w, p, p.next_page, int(w.pages.size()));
    for (const auto& e : w.exercises) {
        auto it = p.exercises.find(e.id);
        if (it == p.exercises.end() || !it->second) pr.remaining_minutes += e.est_minutes * p.ex_speed;
    }
    if (!p.demiurge_defeated) pr.remaining_minutes += 150;
    pr.actual_per_day = actual_per_day;
    if (pr.days_left < 0) return pr; // senza data d'esame la pressione è neutra
    pr.needed_per_day = pr.remaining_minutes / pr.days_left;
    // Chi non ha ancora studiato non viene schiacciato: si parte da un ritmo minimo di 20 minuti al giorno
    pr.pressure = std::clamp(pr.needed_per_day / std::max(20.0, actual_per_day), 0.5, 4.0);
    return pr;
}

double exchange_rate_for(double pressure) {
    return std::clamp(kBaseExchangeRate * std::pow(pressure, 0.7), 1.25, 5.0);
}

double coin_multiplier_for(double pressure) { return std::clamp(pressure, 1.0, 1.5); }

} // namespace st
