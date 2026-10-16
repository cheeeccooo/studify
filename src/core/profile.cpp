#include "core/profile.hpp"

#include <cmath>
#include <fstream>
#include <numeric>
#include <stdexcept>

#include <nlohmann/json.hpp>

namespace st {

std::vector<RewardDef> load_meta_shop(const std::string& path) {
    std::ifstream in(path);
    if (!in) throw std::runtime_error("meta shop non trovato: " + path);
    auto j = nlohmann::json::parse(in);
    std::vector<RewardDef> out;
    for (const auto& r : j) {
        RewardDef d;
        d.id = r.at("id").get<std::string>();
        d.name = r.value("name", d.id);
        d.kind = r.value("kind", "session");
        d.default_minutes = r.value("default_minutes", 20.0);
        d.fixed = r.value("fixed", false);
        d.min_minutes = r.value("min_minutes", 0.0);
        out.push_back(d);
    }
    return out;
}

double average_minutes(const Profile& p, const RewardDef& r) {
    if (r.kind == "token") return kTokenMinutes;
    if (r.fixed) return r.default_minutes;
    auto it = p.leisure_history.find(r.id);
    if (it == p.leisure_history.end() || it->second.empty()) return std::max(r.default_minutes, r.min_minutes);
    const auto& h = it->second;
    size_t n = std::min<size_t>(h.size(), 10);
    double sum = 0;
    for (auto i = h.end() - long(n); i != h.end(); ++i) sum += std::max(*i, r.min_minutes);
    return sum / double(n);
}

double price(const Profile& p, const RewardDef& r) {
    return std::round(average_minutes(p, r) * p.exchange_rate);
}

bool buy(Profile& p, const RewardDef& r, double now) {
    double cost = price(p, r);
    if (p.score < cost) return false;
    if (r.kind == "session" && p.active_session) return false;
    p.score -= cost;
    if (r.kind == "token")
        p.tokens++;
    else
        p.active_session = LeisureSession{r.id, now, cost};
    return true;
}

double end_session(Profile& p, double now) {
    if (!p.active_session) return 0;
    double minutes = std::max(0.0, (now - p.active_session->start) / 60.0);
    p.leisure_history[p.active_session->reward_id].push_back(minutes);
    p.active_session.reset();
    return minutes;
}

} // namespace st
