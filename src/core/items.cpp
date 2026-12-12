#include "core/items.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>

#include <nlohmann/json.hpp>

#include "core/rng.hpp"

namespace st {

namespace {

std::vector<ItemDef> defs;

bool owned_has(const std::vector<std::string>& owned, const std::string& id) {
    return std::find(owned.begin(), owned.end(), id) != owned.end();
}

// Item a caso da un pool, pesati per rarità, senza quelli già posseduti o già scelti. Quelli già usciti nella run (seen)
// tornano solo quando nel pool non ne resta nessuno mai uscito
std::string random_item(Rng& rng, bool shop, int max_rarity, const std::vector<std::string>& exclude,
                        const std::vector<std::string>& seen) {
    std::vector<std::pair<const ItemDef*, double>> pool;
    double total = 0;
    for (bool fresh_only : {true, false}) {
        for (const auto& d : defs) {
            if (d.in_devil || d.in_angel || (shop ? !d.in_shop : !d.in_treasure) || d.rarity > max_rarity || owned_has(exclude, d.id)) continue;
            if (fresh_only && owned_has(seen, d.id)) continue;
            double w = d.rarity == 1 ? 3 : d.rarity == 2 ? 1.5 : 0.5;
            pool.emplace_back(&d, w);
            total += w;
        }
        if (!pool.empty()) break;
    }
    if (pool.empty()) return "";
    double x = rng.uniform() * total;
    for (const auto& [d, w] : pool) {
        if (x < w) return d->id;
        x -= w;
    }
    return pool.back().first->id;
}

Offer pickup(Rng& rng) {
    double x = rng.uniform();
    if (x < 0.30) return {Goods::Coins, "", rng.irange(2, 5)};
    if (x < 0.50) return {Goods::Heart, "", 1};
    if (x < 0.65) return {Goods::Key, "", 1};
    if (x < 0.80) return {Goods::Bomb, "", 1};
    return {Goods::Battery, "", 1};
}

} // namespace

bool load_item_defs(const std::string& path) {
    defs.clear();
    std::ifstream in(path);
    if (!in) return false;
    try {
        for (const auto& j : nlohmann::json::parse(in)) {
            ItemDef d;
            d.id = j.at("id").get<std::string>();
            d.name = j.value("name", d.id);
            d.desc = j.value("desc", "");
            d.active = j.value("active", false);
            d.charge = j.value("charge", 0);
            d.price = j.value("price", 20);
            d.rarity = j.value("rarity", 1);
            d.in_shop = j.value("shop", true);
            d.in_devil = j.value("devil", false);
            d.in_angel = j.value("angel", false);
            bool elsewhere = d.in_devil || d.in_angel; // i pool del diavolo e dell'angelo sono solo loro
            d.in_shop = elsewhere ? false : d.in_shop;
            d.in_treasure = elsewhere ? false : j.value("treasure", true);
            defs.push_back(d);
        }
    } catch (const nlohmann::json::exception&) {
        defs.clear();
        return false;
    }
    return true;
}


const ItemDef* item_def(const std::string& id) {
    for (const auto& d : defs)
        if (d.id == id) return &d;
    return nullptr;
}

std::string goods_name(const Offer& o) {
    auto n = [&](const char* one, const char* many) {
        return o.amount == 1 ? std::string(one) : std::to_string(o.amount) + " " + many;
    };
    switch (o.kind) {
    case Goods::Item: {
        const ItemDef* d = item_def(o.item);
        return d ? d->name : o.item;
    }
    case Goods::Heart: return n("Cuore", "cuori");
    case Goods::Key: return n("Chiave", "chiavi");
    case Goods::Bomb: return n("Bomba", "bombe");
    case Goods::Battery: return n("Batteria", "batterie");
    case Goods::Token: return n("Token", "token");
    case Goods::Score: return std::to_string(o.amount) + " score";
    case Goods::Sack: return "Sacchetto";
    case Goods::Chest: return "Cassa";
    case Goods::Vault: return "Forziere";
    case Goods::Coins: return std::to_string(o.amount) + " coins";
    case Goods::Megatoken: return n("MEGATOKEN", "MEGATOKEN");
    }
    return "";
}

std::vector<Offer> open_container(Goods kind, uint64_t seed, bool lucky, const std::vector<std::string>& owned,
                                  const std::vector<std::string>& seen) {
    Rng rng(seed, 77);
    std::vector<Offer> out;
    std::vector<std::string> taken = owned;
    auto add_item = [&](int max_rarity) {
        std::string id = random_item(rng, false, max_rarity, taken, seen);
        if (id.empty()) out.push_back({Goods::Coins, "", rng.irange(10, 20)});
        else out.push_back({Goods::Item, id, 1}), taken.push_back(id);
    };
    switch (kind) {
    case Goods::Sack: { // comune: un po' di pool base
        int n = rng.irange(2, 3);
        for (int i = 0; i < n; ++i) out.push_back(pickup(rng));
        break;
    }
    case Goods::Chest: { // rara: più roba, token, score, a volte un item
        int n = rng.irange(3, 4);
        for (int i = 0; i < n; ++i) out.push_back(pickup(rng));
        if (rng.chance(0.15)) out.push_back({Goods::Token, "", 1});
        if (rng.chance(0.5)) out.push_back({Goods::Score, "", rng.irange(5, 10)});
        if (rng.chance(lucky ? 0.45 : 0.3)) add_item(2);
        break;
    }
    case Goods::Vault: // leggendario: megatoken, item rari, tanta roba
        out.push_back({Goods::Megatoken, "", 1});
        add_item(3);
        out.push_back({Goods::Coins, "", rng.irange(15, 30)});
        out.push_back({Goods::Token, "", 1});
        if (rng.chance(0.5)) out.push_back({Goods::Score, "", rng.irange(10, 20)});
        break;
    default: break;
    }
    return out;
}

std::vector<Offer> shop_stock(uint64_t seed, const std::vector<std::string>& owned, bool has_active, bool discount,
                              const std::vector<std::string>& seen) {
    Rng rng(seed, 91);
    std::vector<Offer> out;
    std::vector<std::string> taken = owned;
    for (int i = 0; i < 2; ++i) {
        std::string id = random_item(rng, true, 2, taken, seen);
        if (id.empty()) continue;
        taken.push_back(id);
        out.push_back({Goods::Item, id, 1, item_def(id)->price});
    }
    out.push_back({Goods::Heart, "", 1, 10});
    out.push_back(rng.chance(0.5) ? Offer{Goods::Key, "", 1, 9} : Offer{Goods::Bomb, "", 1, 9});
    if (has_active) out.push_back({Goods::Battery, "", 1, 14});
    out.push_back({Goods::Token, "", 1, 20});
    size_t token_at = out.size();
    out.push_back({Goods::Score, "", 10, 30});
    out.push_back({Goods::Sack, "", 1, 16});
    if (rng.chance(0.45)) out.push_back({Goods::Chest, "", 1, 40});
    if (rng.chance(0.06)) out.push_back({Goods::Vault, "", 1, 110});
    // In un terzo scarso degli shop un secondo token, accanto al primo (tirato per ultimo: non sposta il resto)
    if (rng.chance(0.3)) out.insert(out.begin() + long(token_at), Offer{Goods::Token, "", 1, 20});
    if (discount)
        for (auto& o : out) o.price = std::max(1, int(std::lround(o.price * 0.85)));
    return out;
}

std::vector<std::string> devil_choice(uint64_t seed, const std::vector<std::string>& owned, const std::vector<std::string>& seen) {
    Rng rng(seed, 66);
    std::vector<std::string> fresh, again, out, taken = owned;
    // Prima quelli mai usciti; quelli già visti solo quando gli altri del pool sono usciti tutti
    for (const auto& d : defs)
        if (d.in_devil && !owned_has(owned, d.id)) (owned_has(seen, d.id) ? again : fresh).push_back(d.id);
    for (auto* pool : {&fresh, &again})
        while (out.size() < 3 && !pool->empty()) {
            size_t k = size_t(rng.irange(0, int(pool->size()) - 1));
            out.push_back((*pool)[k]);
            taken.push_back((*pool)[k]);
            pool->erase(pool->begin() + long(k));
        }
    while (out.size() < 3) { // pool esaurito: item rari
        std::string id = random_item(rng, false, 3, taken, seen);
        if (id.empty()) break;
        out.push_back(id);
        taken.push_back(id);
    }
    return out;
}

std::vector<Offer> angel_offers(uint64_t seed, const std::vector<std::string>& owned, const std::vector<std::string>& seen,
                                const std::vector<std::string>& offered, int count) {
    Rng rng(seed, 44);
    std::vector<Offer> out;
    std::vector<std::string> taken = owned;
    // Un item obbliga se non lo si ha ed è un passivo, o un attivo mai proposto in un'angel room
    auto obliges = [&](const ItemDef& d) { return !d.active || !owned_has(offered, d.id); };
    auto in_pool = [&](const ItemDef& d) { return d.in_angel && d.id != kPeaceItem && !owned_has(taken, d.id); };
    // Un item del pool, prima quelli mai usciti nella run; Redenzione pesa un decimo
    auto pick = [&](bool only_obliging) -> std::string {
        for (bool fresh_only : {true, false}) {
            std::vector<std::pair<const ItemDef*, double>> pool;
            double total = 0;
            for (const auto& d : defs) {
                if (!in_pool(d) || (only_obliging && !obliges(d)) || (fresh_only && owned_has(seen, d.id))) continue;
                double w = d.id == "redenzione" ? 0.1 : 1.0;
                pool.emplace_back(&d, w);
                total += w;
            }
            if (pool.empty()) continue;
            double x = rng.uniform() * total;
            std::string id = pool.back().first->id;
            for (const auto& [d, w] : pool) {
                if (x < w) {
                    id = d->id;
                    break;
                }
                x -= w;
            }
            taken.push_back(id);
            return id;
        }
        return "";
    };
    // Le ricompense, tutte diverse: 100 score e 3 token al 45%, un megatoken al 10%
    std::vector<std::pair<Offer, double>> rewards = {{{Goods::Score, "", 100}, 45}, {{Goods::Token, "", 3}, 45}, {{Goods::Megatoken, "", 1}, 10}};
    auto reward = [&]() -> bool {
        double total = 0;
        for (const auto& [o, w] : rewards) total += w;
        if (rewards.empty()) return false;
        double x = rng.uniform() * total;
        size_t k = rewards.size() - 1;
        for (size_t i = 0; i < rewards.size(); ++i) {
            if (x < rewards[i].second) {
                k = i;
                break;
            }
            x -= rewards[i].second;
        }
        out.push_back(rewards[k].first);
        rewards.erase(rewards.begin() + long(k));
        return true;
    };
    auto item = [&](const std::string& id) {
        if (id.empty()) return false;
        out.push_back({Goods::Item, id, 1});
        return true;
    };
    bool any_obliging = false;
    for (const auto& d : defs) any_obliging = any_obliging || (in_pool(d) && obliges(d));
    // Pace eterna: un tiro a parte, che la regola dei già usciti non forza mai
    bool peace = rng.chance(kPeaceChance) && item_def(kPeaceItem) && !owned_has(owned, kPeaceItem);
    if (peace) item(kPeaceItem);
    bool items_only = rng.chance(0.5);
    if (any_obliging) {
        // Almeno un item; nel 50% dei casi solo item, se ce ne sono abbastanza
        if (out.empty()) item(pick(true));
        while (int(out.size()) < count) {
            bool placed = items_only && (item(pick(true)) || item(pick(false)));
            if (!placed && !reward() && !item(pick(false))) break;
        }
    } else {
        // Nel 50% dei casi solo ricompense, se no un item rimasto e le ricompense
        if (!items_only && out.empty()) item(pick(false));
        while (int(out.size()) < count)
            if (!reward() && !item(pick(false))) break;
    }
    return out;
}

std::vector<std::string> treasure_choice(uint64_t seed, const std::vector<std::string>& owned, const std::vector<std::string>& seen) {
    Rng rng(seed, 53);
    std::vector<std::string> out, taken = owned;
    for (int i = 0; i < 3; ++i) {
        std::string id = random_item(rng, false, 3, taken, seen);
        if (id.empty()) break;
        out.push_back(id);
        taken.push_back(id);
    }
    return out;
}

} // namespace st
