#include "core/events.hpp"

#include <fstream>
#include <map>

#include <nlohmann/json.hpp>

namespace st {

namespace {

std::vector<EventDef> defs;

Goods goods_from(const std::string& s) {
    static const std::map<std::string, Goods> m = {
        {"coins", Goods::Coins},   {"heart", Goods::Heart}, {"key", Goods::Key},   {"bomb", Goods::Bomb},
        {"battery", Goods::Battery}, {"token", Goods::Token}, {"score", Goods::Score}, {"sack", Goods::Sack},
        {"chest", Goods::Chest},   {"vault", Goods::Vault}, {"megatoken", Goods::Megatoken}};
    auto it = m.find(s);
    return it == m.end() ? Goods::Coins : it->second;
}

} // namespace

bool load_event_defs(const std::string& path) {
    defs.clear();
    std::ifstream in(path);
    if (!in) return false;
    try {
        for (const auto& j : nlohmann::json::parse(in)) {
            EventDef d;
            d.id = j.at("id").get<std::string>();
            d.title = j.value("title", d.id);
            d.text = j.value("text", "");
            for (const auto& c : j.value("choices", nlohmann::json::array())) {
                EventChoice ch;
                ch.label = c.value("label", "?");
                if (c.contains("cost")) {
                    ch.keys = c["cost"].value("keys", 0);
                    ch.bombs = c["cost"].value("bombs", 0);
                    ch.coins = c["cost"].value("coins", 0);
                }
                for (const auto& o : c.value("outcomes", nlohmann::json::array())) {
                    EventOutcome out;
                    out.p = o.value("p", 1.0);
                    out.text = o.value("text", "");
                    out.hearts = o.value("hearts", 0);
                    out.secret = o.value("secret", false);
                    out.reveal = o.value("reveal", false);
                    for (const auto& gj : o.value("gain", nlohmann::json::array()))
                        out.gain.push_back({goods_from(gj.value("kind", "coins")), "", gj.value("amount", 1)});
                    ch.outcomes.push_back(out);
                }
                d.choices.push_back(ch);
            }
            defs.push_back(d);
        }
    } catch (const nlohmann::json::exception&) {
        defs.clear();
        return false;
    }
    return true;
}

const std::vector<EventDef>& event_defs() { return defs; }

const EventDef* event_def(const std::string& id) {
    for (const auto& d : defs)
        if (d.id == id) return &d;
    return nullptr;
}

} // namespace st
